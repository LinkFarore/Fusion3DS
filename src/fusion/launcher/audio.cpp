// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "audio_core/sink.h"
#include "audio_core/sink_details.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "common/thread.h"
#include "fusion/launcher/audio.h"

#ifdef _WIN32
#include <objbase.h>
#endif

namespace Fusion::Launcher {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::size_t MaxVoices = 8;
/// Voices that had to make room for a new one need a moment to fade out.
constexpr std::size_t VoiceSlots = MaxVoices + 4;
/// More than two for someone who looks through the themes quickly.
constexpr std::size_t NumDecks = 3;
/// The volumes change from block to block, and in a straight line within one.
constexpr std::size_t BlockFrames = 64;
/// How many sounds the callback can hand back before the worker has to look after them.
constexpr std::size_t GarbageRoom = 64;

constexpr float FadeInSeconds = 0.8f;
constexpr float FadeOutSeconds = 0.35f;
constexpr float HurriedFadeSeconds = 0.012f;
constexpr float LastSoundFadeSeconds = 0.15f; ///< For the sound of a launch, which is still playing
constexpr float CrossfadeSeconds = 0.6f;
constexpr float DuckedVolume = 0.56f; ///< -5 dB
constexpr float LimiterCeiling = 0.89f;

/// What is in the buffers of the device and of the system has to be silence before it is closed.
constexpr float FlushSeconds = 0.1f;
constexpr float HurriedFlushSeconds = 0.04f;
/// The device is given back after this long without a sound.
constexpr float IdleSeconds = 4.0f;

/// An effect that waits for the callback.
struct Request {
    std::shared_ptr<const Sound> sound;
    float volume = 0;
    bool ducks_music = false;
};

/// What the threads tell each other. The mutex over it is only held for a few copies.
struct Shared {
    // From the user interface
    bool playing = false; ///< Between Start and Stop
    bool hurry = false;   ///< Stop without the slow fade
    bool quit = false;
    float music_volume = 1.0f;
    float effect_volume = 1.0f;
    bool music_changed = false; ///< The next three are news
    std::shared_ptr<const Sound> music;
    float track_volume = 0;
    std::array<Request, MaxVoices> requests;
    std::size_t num_requests = 0;
    AudioCore::SinkType sink_type{};
    std::string device;
    bool start_over = false; ///< Try a device again that did not work

    // From the worker
    bool device_open = false; ///< Also while it opens or closes
    bool closing = false;
    u32 sample_rate = 0;

    // From the callback
    u64 callbacks = 0;
    u64 quiet_frames = 0; ///< Since something could be heard

    /// Sounds to free, which only the worker does.
    std::vector<std::shared_ptr<const void>> garbage;
};

/// Weights to read a sound between its samples, from a windowed sinc. The ones for sounds with a
/// higher rate than the device's also take away what the device cannot play.
class Kernels {
public:
    static constexpr std::size_t Taps = 32;
    static constexpr std::size_t Phases = 128;

    Kernels() {
        for (std::size_t i = 0; i < Cutoffs.size(); ++i) {
            for (std::size_t phase = 0; phase <= Phases; ++phase) {
                Fill(&tables[i][phase * Taps], Cutoffs[i],
                     static_cast<double>(phase) / static_cast<double>(Phases));
            }
        }
    }

    /// `step`: how many samples of the sound go into one of the device
    const float* For(double step) const {
        std::size_t i = 0;
        while (i + 1 < Cutoffs.size() && Cutoffs[i] * step > 1.03) {
            ++i;
        }
        return tables[i].data();
    }

private:
    static constexpr std::array<double, 5> Cutoffs{1.0, 0.75, 0.667, 0.5, 0.333};

    static void Fill(float* weights, double cutoff, double fraction) {
        constexpr double pi = std::numbers::pi;
        std::array<double, Taps> exact;
        double sum = 0;
        for (std::size_t i = 0; i < Taps; ++i) {
            const double x = static_cast<double>(i) - static_cast<double>(Taps / 2 - 1) - fraction;
            const double angle = pi * x * cutoff;
            const double sinc = std::abs(angle) < 1e-9 ? 1.0 : std::sin(angle) / angle;
            const double turn = pi * x / (Taps / 2);
            const double window = 0.42 + 0.5 * std::cos(turn) + 0.08 * std::cos(2 * turn);
            exact[i] = sinc * window;
            sum += exact[i];
        }
        for (std::size_t i = 0; i < Taps; ++i) {
            weights[i] = static_cast<float>(exact[i] / sum);
        }
    }

    std::array<std::array<float, (Phases + 1) * Taps>, Cutoffs.size()> tables;
};

/// Reads a sound at the rate of the device.
struct Playhead {
    std::shared_ptr<const Sound> sound;
    std::size_t frame = 0;
    double fraction = 0;
    bool went_back = false; ///< The loop's end is what came before its start
    bool ended = false;

    std::size_t LoopStart() const {
        return sound->loop_start < sound->Frames() ? sound->loop_start : 0;
    }

    /// Copies the frames around a place near an end of the sound.
    void Gather(s16* out, std::ptrdiff_t first, bool loops) const {
        const auto frames = static_cast<std::ptrdiff_t>(sound->Frames());
        const auto start = static_cast<std::ptrdiff_t>(LoopStart());
        const std::ptrdiff_t length = frames - start;
        for (std::size_t i = 0; i < Kernels::Taps; ++i) {
            std::ptrdiff_t from = first + static_cast<std::ptrdiff_t>(i);
            if (loops && from >= frames) {
                from = start + (from - frames) % length;
            } else if (loops && went_back && from < start) {
                from = frames - 1 - (start - 1 - from) % length;
            }
            const bool inside = from >= 0 && from < frames;
            for (std::size_t channel = 0; channel < sound->channels; ++channel) {
                const std::size_t at = static_cast<std::size_t>(from) * sound->channels + channel;
                out[i * sound->channels + channel] = inside ? sound->samples[at] : s16{0};
            }
        }
    }

    /// Adds a block to `out`. The volume goes from `from` to `to`.
    void Mix(std::array<float, BlockFrames * 2>& out, const Kernels& kernels, u32 rate, bool loops,
             float from, float to) {
        constexpr std::size_t Taps = Kernels::Taps;
        const std::size_t frames = sound->Frames();
        const std::size_t channels = sound->channels;
        const std::size_t loop_start = LoopStart();
        constexpr auto Before = static_cast<std::ptrdiff_t>(Taps / 2 - 1);
        const double step = static_cast<double>(sound->sample_rate) / rate;
        const float* const table = kernels.For(step);
        std::array<s16, Taps * 2> edge;
        for (std::size_t i = 0; i < BlockFrames && !ended; ++i) {
            const s16* in = edge.data();
            const std::size_t lowest = loops && went_back ? loop_start : 0;
            if (frame >= lowest + Taps / 2 - 1 && frame + Taps / 2 < frames) {
                in = &sound->samples[(frame - (Taps / 2 - 1)) * channels];
            } else {
                Gather(edge.data(), static_cast<std::ptrdiff_t>(frame) - Before, loops);
            }
            const double place = fraction * static_cast<double>(Kernels::Phases);
            const auto phase = static_cast<std::size_t>(place);
            const auto between = static_cast<float>(place - static_cast<double>(phase));
            const float* const weights = table + phase * Taps;
            float left = 0;
            float right = 0;
            for (std::size_t tap = 0; tap < Taps; ++tap) {
                const float weight = weights[tap] + (weights[tap + Taps] - weights[tap]) * between;
                left += weight * static_cast<float>(in[tap * channels]);
                right += weight * static_cast<float>(in[tap * channels + channels - 1]);
            }
            const float volume =
                (from + (to - from) * static_cast<float>(i) / BlockFrames) / 32768.0f;
            out[i * 2] += left * volume;
            out[i * 2 + 1] += right * volume;

            fraction += step;
            const auto whole = static_cast<std::size_t>(fraction);
            fraction -= static_cast<double>(whole);
            frame += whole;
            if (frame >= frames) {
                if (loops) {
                    frame = loop_start + (frame - frames) % (frames - loop_start);
                    went_back = true;
                } else {
                    ended = true;
                }
            }
        }
    }
};

/// Moves a value towards another by at most a step.
float Approach(float value, float target, float step) {
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

/// Goes a part of the way to another value, and there when it is close.
float Smooth(float value, float target, float part) {
    const float next = value + (target - value) * std::min(part, 1.0f);
    return std::abs(target - next) < 1e-4f ? target : next;
}

/// A line from 0 to 1 without its corners.
float Ease(float x) {
    return x * x * (3.0f - 2.0f * x);
}

/// Makes the samples. Belongs to the callback while a device is open, otherwise to the worker.
class Mixer {
public:
    /// Takes what is new and reports. Called with the mutex held, so it only moves things around.
    void Exchange(Shared& shared) {
        rate = shared.sample_rate;
        running = shared.playing && !shared.closing;
        const bool launches = std::any_of(voices.begin(), voices.end(), [](const Voice& voice) {
            return voice.head.sound && !voice.head.ended && voice.ducks_music;
        });
        fade_seconds = shared.closing  ? HurriedFadeSeconds
                       : !shared.hurry ? FadeOutSeconds
                       : launches      ? LastSoundFadeSeconds
                                       : HurriedFadeSeconds;
        music_target = shared.music_volume;
        effect_target = shared.effect_volume;
        for (auto& deck : decks) {
            GiveBack(shared, deck.head, deck.leaving && deck.fade <= 0);
        }
        for (auto& voice : voices) {
            GiveBack(shared, voice.head, false);
        }
        if (shared.music_changed) {
            TakeMusic(shared);
        }
        TakeRequests(shared);
        ++shared.callbacks;
        shared.quiet_frames = quiet_frames;
    }

    void Render(s16* out, std::size_t frames) {
        if (rate == 0) {
            std::fill_n(out, frames * 2, s16{0});
            return;
        }
        for (std::size_t i = 0; i < frames; ++i) {
            if (next_ready == BlockFrames) {
                MakeBlock();
                next_ready = 0;
            }
            out[i * 2] = ready[next_ready * 2];
            out[i * 2 + 1] = ready[next_ready * 2 + 1];
            ++next_ready;
        }
    }

    /// Called when the device is closed. The next one starts with a fade.
    void Rest(bool drop_voices) {
        music_in = 0;
        effects_in = 1.0f;
        music_volume = 0;
        duck = 1.0f;
        quiet_frames = 0;
        rate = 0;
        waiting.fill(0);
        next_ready = BlockFrames;
        limiter = 1.0f;
        for (auto& deck : decks) {
            deck.volume = 0;
            if (deck.leaving) {
                deck = {};
            }
        }
        for (auto& voice : voices) {
            if (drop_voices) {
                voice = {};
            }
            voice.gain = std::min(voice.gain, 0.0f);
        }
    }

    bool HasMusic() const {
        return std::any_of(decks.begin(), decks.end(), [](const Deck& deck) {
            return deck.head.sound && !deck.head.ended && !deck.leaving;
        });
    }

    bool HasVoices() const {
        return std::any_of(voices.begin(), voices.end(), [](const Voice& voice) {
            return voice.head.sound && !voice.head.ended;
        });
    }

private:
    /// A piece of music. There is more than one while the music changes.
    struct Deck {
        Playhead head;
        float volume_target = 0;
        float volume = 0; ///< 0 after a rest, so that a new one starts with the right volume
        float fade = 0;   ///< 0 to 1, how much of it there is while the music changes
        float gain = 0;   ///< At the end of the last block
        bool leaving = false;
    };

    struct Voice {
        Playhead head;
        float volume = 0;
        float fade = 1.0f;
        float gain = 0; ///< At the end of the last block, below 0 if it did not start yet
        bool leaving = false;
        bool ducks_music = false;
        u64 number = 0;
    };

    static void GiveBack(Shared& shared, Playhead& head, bool unheard) {
        if (head.sound && (head.ended || unheard) &&
            shared.garbage.size() < shared.garbage.capacity()) {
            shared.garbage.push_back(std::move(head.sound));
            head = {};
        }
    }

    void TakeMusic(Shared& shared) {
        const bool audible = music_in > 0 && music_volume > 0;
        for (auto& deck : decks) {
            deck.leaving = true;
            if (!audible) {
                deck.fade = 0;
            }
        }
        if (!shared.music) {
            shared.music_changed = false;
            return;
        }
        // Another colour of a theme may have the same music. It just plays on.
        auto deck = std::find_if(decks.begin(), decks.end(), [&](const Deck& other) {
            return other.head.sound == shared.music && !other.head.ended;
        });
        if (deck == decks.end()) {
            deck = std::find_if(decks.begin(), decks.end(),
                                [](const Deck& other) { return !other.head.sound; });
            if (deck == decks.end()) {
                return; // The next callback tries again. One of the fades ends soon.
            }
            *deck = {};
            deck->volume = shared.track_volume;
        }
        deck->head.sound = std::move(shared.music);
        deck->volume_target = shared.track_volume;
        deck->leaving = false;
        if (!audible) {
            deck->fade = 1.0f;
        }
        shared.music_changed = false;
    }

    void TakeRequests(Shared& shared) {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < shared.num_requests; ++i) {
            auto& request = shared.requests[i];
            const auto slot = std::find_if(voices.begin(), voices.end(),
                                           [](const Voice& voice) { return !voice.head.sound; });
            if (slot == voices.end()) {
                std::swap(shared.requests[kept++], request);
                continue;
            }
            MakeRoom();
            *slot = {};
            slot->head.sound = std::move(request.sound);
            slot->volume = request.volume;
            slot->ducks_music = request.ducks_music;
            slot->number = ++last_number;
            slot->gain = -1.0f;
        }
        shared.num_requests = kept;
    }

    /// Lets the oldest effect fade out if there are too many.
    void MakeRoom() {
        Voice* oldest = nullptr;
        std::size_t count = 0;
        for (auto& voice : voices) {
            if (!voice.head.sound || voice.head.ended || voice.leaving) {
                continue;
            }
            ++count;
            if (!oldest || voice.number < oldest->number) {
                oldest = &voice;
            }
        }
        if (oldest && count >= MaxVoices) {
            oldest->leaving = true;
        }
    }

    /// Mixes a block into `mix`.
    void MixBlock(std::array<float, BlockFrames * 2>& mix) {
        mix.fill(0);
        const float seconds = static_cast<float>(BlockFrames) / static_cast<float>(rate);
        const float target = running ? 1.0f : 0.0f;
        bool heard = false;

        music_in = Approach(music_in, target, seconds / (running ? FadeInSeconds : fade_seconds));
        // A new effect does not have to wait for a fade when there is nothing that could click.
        effects_in = running && !HasVoices()
                         ? 1.0f
                         : Approach(effects_in, target, seconds / (running ? 0.05f : fade_seconds));
        music_volume = Smooth(music_volume, music_target, seconds / 0.04f);
        effect_volume = Smooth(effect_volume, effect_target, seconds / 0.04f);
        const bool ducked = std::any_of(voices.begin(), voices.end(), [](const Voice& voice) {
            return voice.head.sound && !voice.head.ended && voice.ducks_music && !voice.leaving;
        });
        duck = Smooth(duck, ducked ? DuckedVolume : 1.0f, seconds / (ducked ? 0.08f : 0.5f));

        for (auto& deck : decks) {
            if (!deck.head.sound) {
                continue;
            }
            deck.fade = Approach(deck.fade, deck.leaving ? 0.0f : 1.0f, seconds / CrossfadeSeconds);
            deck.volume = Smooth(deck.volume, deck.volume_target, seconds / 0.04f);
            // Sine and cosine: two pieces of music together are as loud as one.
            const float gain = std::sin(deck.fade * std::numbers::pi_v<float> / 2) *
                               Ease(music_in) * music_volume * deck.volume * duck;
            if ((gain > 0 || deck.gain > 0) && !deck.head.ended) {
                deck.head.Mix(mix, kernels, rate, deck.head.sound->looped, deck.gain, gain);
                heard = true;
            }
            deck.gain = gain;
        }

        for (auto& voice : voices) {
            if (!voice.head.sound || voice.head.ended) {
                continue;
            }
            if (voice.leaving) {
                voice.fade = Approach(voice.fade, 0, seconds / 0.006f);
            }
            // Some effects are cut off in the middle of a wave.
            const auto& sound = *voice.head.sound;
            const float left = static_cast<float>(sound.Frames() - voice.head.frame) /
                               static_cast<float>(sound.sample_rate);
            const float tail = std::clamp((left - seconds) / 0.003f, 0.0f, 1.0f);
            const float gain = voice.volume * effect_volume * Ease(effects_in) * voice.fade * tail;
            // The start of an effect is not faded, it would sound dull.
            voice.head.Mix(mix, kernels, rate, false, voice.gain < 0 ? gain : voice.gain, gain);
            voice.gain = gain;
            voice.head.ended |= voice.leaving && voice.fade <= 0;
            heard = true;
        }
        quiet_frames = heard ? 0 : quiet_frames + BlockFrames;
    }

    /// Makes the next block for the device. It is mixed one block ahead, so that the limiter can
    /// turn the volume down before a peak comes, not when it is there.
    void MakeBlock() {
        std::array<float, BlockFrames * 2> fresh;
        MixBlock(fresh);
        const auto room = [](const std::array<float, BlockFrames * 2>& block) {
            float peak = 0;
            for (const float sample : block) {
                peak = std::max(peak, std::abs(sample));
            }
            return peak > LimiterCeiling ? LimiterCeiling / peak : 1.0f;
        };
        const float recovered = limiter + (1.0f - limiter) * 0.01f;
        const float end = std::min({room(waiting), room(fresh), recovered});
        for (std::size_t i = 0; i < BlockFrames; ++i) {
            const float gain =
                limiter + (end - limiter) * static_cast<float>(i) / static_cast<float>(BlockFrames);
            for (std::size_t j = i * 2; j < i * 2 + 2; ++j) {
                ready[j] = static_cast<s16>(std::lrint(waiting[j] * gain * 32767.0f));
            }
        }
        limiter = end;
        waiting = fresh;
    }

    const Kernels kernels;
    std::array<Deck, NumDecks> decks;
    std::array<Voice, VoiceSlots> voices;
    u64 last_number = 0;

    u32 rate = 0; ///< 0 until the worker told
    bool running = false;
    float fade_seconds = FadeOutSeconds;
    float music_in = 0; ///< The fades of Start and Stop, 0 to 1
    float effects_in = 1.0f;
    float music_target = 1.0f;
    float music_volume = 0;
    float effect_target = 1.0f;
    float effect_volume = 1.0f;
    float duck = 1.0f;
    u64 quiet_frames = 0;

    std::array<float, BlockFrames * 2> waiting{};
    std::array<s16, BlockFrames * 2> ready{};
    std::size_t next_ready = BlockFrames;
    float limiter = 1.0f;
};

bool IsPlayable(const std::shared_ptr<const Sound>& sound, float volume) {
    return sound && volume > 0 && sound->sample_rate > 0 &&
           (sound->channels == 1 || sound->channels == 2) && sound->Frames() > 0;
}

} // Anonymous namespace

struct AudioPlayer::Impl {
    Impl() {
        shared.garbage.reserve(GarbageRoom);
        ReadSettings();
        worker = std::thread([this] { Work(); });
    }

    ~Impl() {
        {
            std::scoped_lock lock{mutex};
            shared.quit = true;
            shared.playing = false;
            shared.hurry = true;
        }
        wake.notify_one();
        worker.join();
    }

    /// The settings belong to the thread of the user interface, so the worker gets a copy.
    void ReadSettings() {
        const auto type = Settings::values.output_type.GetValue();
        const auto& device = Settings::values.output_device.GetValue();
        std::scoped_lock lock{mutex};
        if (shared.sink_type != type || shared.device != device) {
            shared.sink_type = type;
            shared.device = device;
            shared.start_over = true;
        }
    }

    void DropRequests() {
        for (std::size_t i = 0; i < shared.num_requests; ++i) {
            shared.garbage.push_back(std::move(shared.requests[i].sound));
        }
        shared.num_requests = 0;
    }

    /// Whether there is something to play. Only while no device is open.
    bool NeedsDevice() const {
        const bool music = shared.music_volume > 0 &&
                           (shared.music_changed ? shared.music != nullptr : mixer.HasMusic());
        return shared.playing && !shared.quit && shared.sink_type != AudioCore::SinkType::Null &&
               (music || shared.num_requests > 0 || mixer.HasVoices());
    }

    void Callback(s16* out, std::size_t frames) {
        {
            // Nobody holds the mutex for long, but not even that is worth a gap in the sound.
            std::unique_lock lock{mutex, std::try_to_lock};
            if (lock) {
                mixer.Exchange(shared);
            }
        }
        mixer.Render(out, frames);
    }

    void Open(std::unique_lock<std::mutex>& lock);
    void Close(std::unique_lock<std::mutex>& lock, bool drop_voices);
    void Work();

    SoundBank bank; ///< Only for the thread of the user interface

    std::mutex mutex;
    std::condition_variable wake;   ///< There is something to do for the worker
    std::condition_variable closed; ///< The device was given back
    Shared shared;
    Mixer mixer;

    // Only for the worker
    std::unique_ptr<AudioCore::Sink> sink;
    AudioCore::SinkType open_type{};
    std::string open_device;
    Clock::time_point retry_at{};
    std::chrono::seconds retry_after{0};

    std::thread worker;
};

void AudioPlayer::Impl::Open(std::unique_lock<std::mutex>& lock) {
    shared.device_open = true;
    shared.closing = false;
    shared.start_over = false;
    shared.sample_rate = 0;
    shared.callbacks = 0;
    shared.quiet_frames = 0;
    open_type = shared.sink_type;
    open_device = shared.device;
    lock.unlock();
    sink = AudioCore::GetSinkDetails(open_type).create_sink(open_device);
    const u32 rate = sink->GetNativeSampleRate();
    sink->SetCallback([this](s16* out, std::size_t frames) { Callback(out, frames); });
    lock.lock();
    shared.sample_rate = rate;
}

void AudioPlayer::Impl::Close(std::unique_lock<std::mutex>& lock, bool drop_voices) {
    lock.unlock();
    sink.reset();
    lock.lock();
    mixer.Rest(drop_voices || !shared.playing);
    shared.device_open = false;
    shared.closing = false;
    closed.notify_all();
}

/// The worker. Opening and closing a device can take long, so nobody else does it.
void AudioPlayer::Impl::Work() {
    Common::SetCurrentThreadName("LauncherAudio");
#ifdef _WIN32
    // Cubeb ends the program when a thread uses it without COM.
    struct Com {
        Com() : started{SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))} {}
        ~Com() {
            if (started) {
                CoUninitialize();
            }
        }
        bool started;
    };
    const Com com;
#endif

    constexpr auto Poll = 100ms;
    constexpr u32 PatientPolls = 30; ///< Some devices take their time to start
    std::vector<std::shared_ptr<const void>> garbage;
    garbage.reserve(GarbageRoom);
    u64 seen_callbacks = 0;
    u32 polls_without_callback = 0;
    Clock::time_point give_up{}; ///< When to close the device even if the fade is not through

    std::unique_lock lock{mutex};
    while (true) {
        if (!shared.garbage.empty()) {
            std::swap(garbage, shared.garbage);
            lock.unlock();
            garbage.clear();
            lock.lock();
            continue;
        }

        if (!shared.device_open) {
            if (shared.quit) {
                return;
            }
            if (shared.start_over) {
                shared.start_over = false;
                retry_after = 0s;
                retry_at = {};
            }
            if (!NeedsDevice()) {
                wake.wait(lock);
            } else if (Clock::now() < retry_at) {
                // No device: an effect is not worth keeping until there is one.
                DropRequests();
                if (NeedsDevice()) {
                    wake.wait_until(lock, retry_at);
                }
            } else {
                Open(lock);
                seen_callbacks = 0;
                polls_without_callback = 0;
            }
            continue;
        }

        const bool other_device = shared.sink_type != open_type || shared.device != open_device;
        if (!shared.playing || other_device) {
            const bool hurry = shared.hurry || other_device;
            if (give_up == Clock::time_point{}) {
                give_up = Clock::now() + 1s;
            }
            if (hurry) {
                give_up = std::min(give_up, Clock::now() + 250ms);
            }
            shared.closing = other_device;
            const float flush = hurry ? HurriedFlushSeconds : FlushSeconds;
            const bool quiet = static_cast<float>(shared.quiet_frames) >=
                               flush * static_cast<float>(shared.sample_rate);
            if (quiet || shared.callbacks == 0 || Clock::now() >= give_up) {
                Close(lock, true);
                give_up = {};
            } else {
                wake.wait_for(lock, 5ms);
            }
            continue;
        }
        give_up = {};
        shared.closing = false;

        if (static_cast<float>(shared.quiet_frames) >
                IdleSeconds * static_cast<float>(shared.sample_rate) &&
            shared.num_requests == 0) {
            // An effect may come at this very moment. It is kept for the next device.
            Close(lock, false);
            continue;
        }

        if (wake.wait_for(lock, Poll) == std::cv_status::no_timeout) {
            continue;
        }
        if (shared.callbacks != seen_callbacks) {
            seen_callbacks = shared.callbacks;
            polls_without_callback = 0;
            retry_after = 0s;
        } else if (++polls_without_callback >= PatientPolls) {
            // It could not be opened, or it is gone. Maybe there is another one later.
            retry_after = std::clamp<std::chrono::seconds>(retry_after * 2, 5s, 120s);
            retry_at = Clock::now() + retry_after;
            LOG_WARNING(Audio,
                        "No sound on the home screen, the device does not play. Next try in "
                        "{} s",
                        retry_after.count());
            Close(lock, true);
        }
    }
}

AudioPlayer::AudioPlayer() : impl{std::make_unique<Impl>()} {}

AudioPlayer::~AudioPlayer() = default;

void AudioPlayer::SetSounds(SoundBank bank) {
    impl->ReadSettings();
    std::swap(impl->bank, bank);
    {
        std::scoped_lock lock{impl->mutex};
        auto& shared = impl->shared;
        shared.garbage.push_back(std::move(shared.music));
        for (auto& effect : bank.effects) {
            shared.garbage.push_back(std::move(effect));
        }
        shared.garbage.push_back(std::move(bank.music));
        const auto& now = impl->bank;
        shared.music = IsPlayable(now.music, now.music_volume) ? now.music : nullptr;
        shared.track_volume = std::clamp(now.music_volume, 0.0f, 1.0f);
        shared.music_changed = true;
    }
    impl->wake.notify_one();
}

void AudioPlayer::Play(Effect effect) {
    const auto index = static_cast<std::size_t>(effect);
    if (index >= NUM_EFFECTS) {
        return;
    }
    const auto& sound = impl->bank.effects[index];
    const float volume = std::clamp(impl->bank.effect_volumes[index], 0.0f, 1.0f);
    if (!IsPlayable(sound, volume)) {
        return;
    }
    impl->ReadSettings();
    {
        std::scoped_lock lock{impl->mutex};
        auto& shared = impl->shared;
        const auto end = shared.requests.begin() + shared.num_requests;
        // While a device opens, the same effect may come more than once.
        if (!shared.playing || shared.sink_type == AudioCore::SinkType::Null ||
            shared.effect_volume <= 0 || shared.num_requests == shared.requests.size() ||
            std::any_of(shared.requests.begin(), end,
                        [&](const Request& request) { return request.sound == sound; })) {
            return;
        }
        shared.requests[shared.num_requests++] = {
            sound, volume, effect == Effect::Launch || effect == Effect::Welcome};
        if (shared.device_open) {
            return; // The callback finds it.
        }
    }
    impl->wake.notify_one();
}

void AudioPlayer::SetVolumes(float music, float effects) {
    impl->ReadSettings();
    {
        std::scoped_lock lock{impl->mutex};
        impl->shared.music_volume = std::clamp(music, 0.0f, 1.0f);
        impl->shared.effect_volume = std::clamp(effects, 0.0f, 1.0f);
        if (effects <= 0) {
            impl->DropRequests();
        }
    }
    impl->wake.notify_one();
}

void AudioPlayer::Start() {
    impl->ReadSettings();
    {
        std::scoped_lock lock{impl->mutex};
        impl->shared.playing = true;
        impl->shared.hurry = false;
        impl->shared.start_over = true;
    }
    impl->wake.notify_one();
}

void AudioPlayer::Stop(bool now) {
    std::unique_lock lock{impl->mutex};
    auto& shared = impl->shared;
    shared.playing = false;
    shared.hurry |= now;
    impl->DropRequests();
    impl->wake.notify_one();
    if (now) {
        impl->closed.wait(lock, [&] { return !shared.device_open; });
    }
}

} // namespace Fusion::Launcher
