// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "audio_core/dsp_interface.h"
#include "audio_core/sink_details.h"
#include "common/settings.h"
#include "core/core.h"

namespace {

constexpr double Rate = AudioCore::native_sample_rate;
constexpr double Pitch = 440;
constexpr double Loudness = 10000;

/// A game that only plays a tone, and a sound card that asks for it. Time is counted, not waited
/// for.
class Tone final : public AudioCore::DspInterface {
public:
    explicit Tone(Core::System& system) : DspInterface(system) {
        SetSink(AudioCore::SinkType::Null, "");
    }

    u16 RecvData(u32) override {
        return 0;
    }
    bool RecvDataIsReady(u32) const override {
        return false;
    }
    void SetSemaphore(u16) override {}
    std::vector<u8> PipeRead(AudioCore::DspPipe, std::size_t) override {
        return {};
    }
    std::size_t GetPipeReadableSize(AudioCore::DspPipe) const override {
        return 0;
    }
    void PipeWrite(AudioCore::DspPipe, std::span<const u8>) override {}
    void SetInterruptHandler(
        std::function<void(Service::DSP::InterruptType, AudioCore::DspPipe)>) override {}
    void LoadComponent(std::span<const u8>) override {}
    void UnloadComponent() override {}

    /// Plays for some seconds and returns what the sound card got
    std::vector<double> Play(double seconds, double speed, std::size_t ask_for) {
        std::vector<double> heard;
        while (heard.size() < seconds * Rate) {
            // The sound of a picture comes all at once, when the picture is done
            while (next_picture <= clock) {
                for (samples_due += Rate / 60; samples_due >= 160; samples_due -= 160) {
                    AudioCore::StereoFrame16 frame;
                    for (auto& sample : frame) {
                        phase += 2 * std::numbers::pi * Pitch / Rate;
                        sample.fill(static_cast<s16>(std::lround(loudness * std::sin(phase))));
                    }
                    OutputFrame(frame);
                }
                next_picture += Rate / 60 / speed;
            }
            std::vector<s16> buffer(2 * ask_for);
            OutputCallback(buffer.data(), ask_for);
            for (std::size_t i = 0; i < ask_for; ++i) {
                heard.push_back(buffer[2 * i]);
            }
            clock += static_cast<double>(ask_for);
        }
        return heard;
    }

    double loudness = Loudness;

private:
    double clock = 0;
    double next_picture = 0;
    double samples_due = 0;
    double phase = 0;
};

struct Heard {
    int gaps = 0;     ///< Times that nothing new came, for four samples or more
    int jumps = 0;    ///< Places where the tone does not go on where it was
    double pitch = 0; ///< In Hz, of all of it
};

Heard Listen(std::span<const double> sound) {
    Heard heard;
    const double bend = Loudness * std::pow(2 * std::numbers::pi * Pitch / Rate, 2);
    double first = 0;
    double last = 0;
    int waves = -1;
    int same = 0;
    for (std::size_t i = 2; i < sound.size(); ++i) {
        same = sound[i] == sound[i - 1] ? same + 1 : 0;
        heard.gaps += same == 3;
        heard.jumps += std::abs(sound[i] - 2 * sound[i - 1] + sound[i - 2]) > 3 * bend;
        if (sound[i - 1] < 0 && sound[i] >= 0) {
            last = i - sound[i] / (sound[i] - sound[i - 1]);
            first = ++waves == 0 ? last : first;
        }
    }
    heard.pitch = waves > 0 ? waves * Rate / (last - first) : 0;
    return heard;
}

/// What the player's key does to the settings, for as long as this lives
struct Held {
    explicit Held(double limit) {
        Settings::is_temporary_frame_limit = true;
        Settings::temporary_frame_limit = limit;
        Settings::is_fast_forward = true;
    }
    ~Held() {
        Settings::ResetTemporaryFrameLimit();
    }
};

} // namespace

TEST_CASE("Only the player's fast forward counts as fast forward", "[audio_core]") {
    CHECK_FALSE(Settings::IsFastForwarding());
    for (const auto& [limit, fast] :
         {std::pair{0.0, true}, {50.0, false}, {100.0, false}, {101.0, true}, {200.0, true}}) {
        const Held held{limit};
        CHECK(Settings::IsFastForwarding() == fast);
        // A plugin sets the limit without the player's key
        Settings::is_fast_forward = false;
        CHECK_FALSE(Settings::IsFastForwarding());
    }
    CHECK_FALSE(Settings::IsFastForwarding());
}

TEST_CASE("Fast sound is torn without stretching", "[audio_core]") {
    Core::System system;
    Tone tone{system};
    tone.Play(1, 1, 512);
    const Held held{200};
    Settings::is_fast_forward = false;
    CHECK(Listen(tone.Play(4, 2, 512)).jumps > 100);
}

TEST_CASE("Fast forward sounds clean", "[audio_core]") {
    Core::System system;
    Tone tone{system};
    const std::size_t ask_for = GENERATE(256, 512, 720);
    const bool always_stretched = GENERATE(false, true);
    tone.EnableStretching(always_stretched);
    tone.Play(2, 1, ask_for);
    // The second speed must not suffer from the first
    for (const double speed : {8.0, 1.5, 2.0, 4.0, 1.05}) {
        CAPTURE(ask_for, always_stretched, speed);
        std::vector<double> sound;
        {
            const Held held{speed == 8 ? 0 : speed * 100};
            sound = tone.Play(5, speed, ask_for);
        }
        const Heard heard = Listen(sound);
        CHECK(heard.gaps == 0);
        CHECK(heard.jumps == 0);
        CHECK(std::abs(heard.pitch - Pitch) < Pitch / 100);

        // Nor may the sound click when the key is let go. Left out: players who always stretch keep
        // the stretcher, and a sound card with tiny requests may run dry for 1 ms, as at any time.
        const std::vector<double> after = tone.Play(0.5, 1, ask_for);
        sound.erase(sound.begin(), sound.end() - 100);
        sound.insert(sound.end(), after.begin(), after.end());
        if (!always_stretched && ask_for >= 512) {
            CHECK(Listen(sound).jumps == 0);
        }
        tone.Play(2, 1, ask_for);
    }
    CHECK_FALSE(Settings::values.enable_audio_stretching.GetValue());
}

TEST_CASE("The sound is on time again after fast forward", "[audio_core]") {
    Core::System system;
    Tone tone{system};
    const auto delay = [&tone] {
        tone.loudness = 0;
        const std::vector<double> sound = tone.Play(1, 1, 512);
        tone.loudness = Loudness;
        const auto last = std::find_if(sound.rbegin(), sound.rend(),
                                       [](double sample) { return std::abs(sample) > 10; });
        return static_cast<double>(sound.rend() - last) / Rate;
    };
    tone.Play(3, 1, 512);
    const double before = delay();
    CHECK(before < 0.1);
    for (const double speed : {2.0, 8.0}) {
        CAPTURE(speed, before);
        tone.Play(2, 1, 512);
        {
            const Held held{0};
            tone.Play(5, speed, 512);
        }
        tone.Play(1, 1, 512);
        // Give or take the picture that the sound comes with
        CHECK(std::abs(delay() - before) < 0.02);
    }
}
