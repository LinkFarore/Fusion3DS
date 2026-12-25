// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <span>
#include <string_view>
#include <utility>
#include <vector>
#include "fusion/launcher/synth.h"

namespace Fusion::Launcher {

namespace {

// Tools

constexpr u32 SampleRate = 32000;
constexpr float Rate = static_cast<float>(SampleRate);
constexpr float Pi = std::numbers::pi_v<float>;
/// Volumes and other slow things are worked out once per block, with a straight line in between.
constexpr std::size_t Block = 64;

std::size_t Frames(float seconds) {
    return static_cast<std::size_t>(std::max(seconds, 0.0f) * Rate);
}

float FromDecibels(float decibels) {
    return std::pow(10.0f, decibels / 20.0f);
}

/// Goes from 0 to 1 without corners.
float Ease(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

/// Numbers that look random and are the same each time.
class Random {
public:
    explicit Random(u32 seed) : state{seed * 2654435761u + 1u} {}

    u32 Bits() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    float Between(float low, float high) {
        return low + (high - low) * static_cast<float>(Bits() >> 8) / 16777216.0f;
    }

private:
    u32 state;
};

/// Noise that can be read from any place, so that it goes on over the end of a loop.
float NoiseAt(u32 place) {
    u32 x = place * 2654435761u;
    x = (x ^ (x >> 15)) * 2246822519u;
    x ^= x >> 13;
    return static_cast<float>(static_cast<s32>(x)) / 2147483648.0f;
}

/// One period of a wave made of partials. A full turn of the phase is the range of a u32.
class Wave {
public:
    explicit Wave(std::initializer_list<float> partials) {
        for (std::size_t i = 0; i <= Size; ++i) {
            const double turn = 2 * std::numbers::pi * static_cast<double>(i) / Size;
            double sum = 0;
            double number = 1;
            for (const float partial : partials) {
                sum += partial * std::sin(turn * number);
                ++number;
            }
            table[i] = static_cast<float>(sum);
        }
    }

    float operator()(u32 phase) const {
        const u32 index = phase >> Shift;
        const float part =
            static_cast<float>(phase & ((1u << Shift) - 1)) / static_cast<float>(1u << Shift);
        return table[index] + (table[index + 1] - table[index]) * part;
    }

private:
    static constexpr u32 Shift = 21;
    static constexpr std::size_t Size = std::size_t{1} << (32 - Shift);
    std::array<float, Size + 1> table;
};

const Wave& Sine() {
    static const Wave wave{1.0f};
    return wave;
}

/// How far the phase of a Wave moves per sample.
u32 StepOf(float frequency) {
    return static_cast<u32>(static_cast<double>(frequency) / SampleRate * 4294967296.0);
}

/// For adding to a phase what another wave gives. 1 is a radian.
u32 PhaseOf(float radians) {
    return static_cast<u32>(static_cast<s64>(radians * (4294967296.0f / (2 * Pi))));
}

/// Takes away what is above a frequency, gently.
struct LowPass {
    explicit LowPass(float frequency) : part{1.0f - std::exp(-2 * Pi * frequency / Rate)} {}

    float operator()(float in) {
        state += (in - state) * part;
        return state;
    }

    float part;
    float state = 0;
};

/// Leaves what is around a frequency.
struct BandPass {
    void Tune(float frequency, float width) {
        const float g = std::tan(Pi * std::min(frequency / Rate, 0.45f));
        k = width;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    float operator()(float in) {
        const float v3 = in - second;
        const float v1 = a1 * first + a2 * v3;
        const float v2 = second + a2 * first + a3 * v3;
        first = 2 * v1 - first;
        second = 2 * v2 - second;
        return v1 * k;
    }

    float k = 1.0f;
    float a1 = 0;
    float a2 = 0;
    float a3 = 0;
    float first = 0;
    float second = 0;
};

/// A filter with two poles and two zeros, for the measuring of the loudness and the low cut.
struct Biquad {
    double b0, b1, b2, a1, a2;
    double z1 = 0;
    double z2 = 0;

    double operator()(double in) {
        const double out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        return out;
    }
};

Biquad HighPass(double frequency, double q) {
    const double k = std::tan(std::numbers::pi * frequency / SampleRate);
    const double a0 = 1 + k / q + k * k;
    return {1 / a0, -2 / a0, 1 / a0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0};
}

// Where the notes come together

/// The picture that all notes are painted on. In a loop, what goes over the end comes back at the
/// start.
struct Canvas {
    Canvas(std::size_t frames_, bool loops_)
        : frames{frames_}, loops{loops_}, samples(frames_ * 4) {}

    void Add(const std::vector<float>& note, std::ptrdiff_t at, float left, float right,
             float send) {
        const std::array<float, 4> gains{left, right, left * send, right * send};
        std::size_t from = 0;
        if (at < 0) {
            if (loops) {
                at += static_cast<std::ptrdiff_t>(frames);
            } else {
                from = static_cast<std::size_t>(-at);
                at = 0;
            }
        }
        auto to = static_cast<std::size_t>(at);
        if (loops) {
            to %= frames;
        }
        while (from < note.size() && to < frames) {
            const std::size_t count = std::min(note.size() - from, frames - to);
            const float* in = &note[from];
            float* out = &samples[to * 4];
            for (std::size_t i = 0; i < count; ++i) {
                for (std::size_t lane = 0; lane < 4; ++lane) {
                    out[i * 4 + lane] += in[i] * gains[lane];
                }
            }
            from += count;
            to = loops ? 0 : frames;
        }
    }

    std::size_t frames;
    bool loops;
    std::vector<float> samples; ///< Left, right, and both again as they go to the reverb
};

struct Room {
    float seconds;        ///< Until an echo is 60 dB down
    float size;           ///< 1 is a small hall
    float high_cut;       ///< In Hz. Walls swallow the high tones.
    float level;          ///< Of what is sent
    float delay = 0.015f; ///< Before the first echo
};

/// A reverb: eight delay lines that feed each other. In a loop it starts with what the end of the
/// loop left in it.
void AddReverb(Canvas& canvas, const Room& room) {
    constexpr std::size_t Lines = 8;
    constexpr std::size_t Mask = 8191;
    constexpr std::array<float, Lines> Lengths{1031, 1327, 1523, 1787, 2053, 2341, 2647, 2999};
    constexpr std::array<std::array<std::size_t, 3>, 2> Diffusers{
        {{113, 337, 797}, {127, 359, 853}}};

    std::vector<std::array<float, Lines>> ring(Mask + 1);
    std::array<std::array<std::vector<float>, 3>, 2> blur;
    for (std::size_t side = 0; side < 2; ++side) {
        for (std::size_t i = 0; i < 3; ++i) {
            blur[side][i].resize(Diffusers[side][i]);
        }
    }
    std::array<std::array<std::size_t, 3>, 2> blur_at{};
    std::array<float, Lines> gains;
    std::array<float, Lines> state{};
    for (std::size_t i = 0; i < Lines; ++i) {
        gains[i] = std::pow(10.0f, -3.0f * Lengths[i] * room.size / (room.seconds * Rate)) *
                   std::numbers::sqrt2_v<float> / 4;
    }
    const LowPass damping{room.high_cut};
    std::array<LowPass, 2> low_cut{LowPass{180}, LowPass{180}};

    const auto frames = static_cast<std::ptrdiff_t>(canvas.frames);
    const std::ptrdiff_t lead =
        canvas.loops ? std::min(frames, static_cast<std::ptrdiff_t>(Frames(room.seconds * 1.4f)))
                     : 0;
    const auto delay = static_cast<std::ptrdiff_t>(Frames(room.delay));
    std::array<float, Lines> reach{};
    std::array<float, Lines> reach_step{};
    for (std::ptrdiff_t i = -lead; i < frames; ++i) {
        const auto place = static_cast<std::size_t>(i + lead);
        if (place % Block == 0) {
            // The lines breathe a little, otherwise they ring like metal. They come back to where
            // they were at the end of a loop.
            const float turn = 2 * Pi * static_cast<float>(i + static_cast<std::ptrdiff_t>(Block)) /
                               static_cast<float>(frames);
            for (std::size_t line = 0; line < Lines; ++line) {
                const float cycles = canvas.loops ? static_cast<float>(17 + line * 3) : 1.0f;
                const float next = Lengths[line] * room.size +
                                   6.0f * std::sin(turn * cycles + static_cast<float>(line));
                reach_step[line] =
                    place == 0 ? 0.0f : (next - reach[line]) / static_cast<float>(Block);
                if (place == 0) {
                    reach[line] = next;
                }
            }
        }

        std::array<float, 2> in{};
        std::ptrdiff_t from = i - delay;
        if (canvas.loops && from < 0) {
            from += frames;
        }
        for (std::size_t side = 0; side < 2; ++side) {
            float x =
                from < 0 ? 0.0f : canvas.samples[static_cast<std::size_t>(from) * 4 + 2 + side];
            x -= low_cut[side](x);
            for (std::size_t step = 0; step < 3; ++step) {
                auto& at = blur_at[side][step];
                float& stored = blur[side][step][at];
                const float out = stored - 0.6f * x;
                stored = x + 0.6f * out;
                x = out;
                at = at + 1 == Diffusers[side][step] ? 0 : at + 1;
            }
            in[side] = x;
        }

        std::array<float, Lines> x;
        for (std::size_t line = 0; line < Lines; ++line) {
            reach[line] += reach_step[line];
            const auto whole = static_cast<std::size_t>(reach[line]);
            const float part = reach[line] - static_cast<float>(whole);
            const float newer = ring[(place - whole) & Mask][line];
            const float older = ring[(place - whole - 1) & Mask][line];
            state[line] += (newer + (older - newer) * part - state[line]) * damping.part;
            x[line] = state[line] * gains[line];
        }
        if (i >= 0) {
            float* out = &canvas.samples[static_cast<std::size_t>(i) * 4];
            out[0] += (x[0] - x[2] + x[4] - x[6]) * room.level;
            out[1] += (x[1] - x[3] + x[5] - x[7]) * room.level;
        }
        for (const std::size_t half : {4, 2, 1}) {
            for (std::size_t line = 0; line < Lines; ++line) {
                if ((line & half) == 0) {
                    const float a = x[line];
                    const float b = x[line + half];
                    x[line] = a + b;
                    x[line + half] = a - b;
                }
            }
        }
        auto& out = ring[place & Mask];
        for (std::size_t line = 0; line < Lines; ++line) {
            out[line] = x[line] + in[line & 1];
        }
    }
}

// Instruments

/// What an instrument is asked to play.
struct Tone {
    float frequency;
    float seconds;  ///< Until it is let go. Things that were struck ring on.
    float velocity; ///< About 1
    Random& random;
};

using Instrument = void (*)(std::vector<float>& out, const Tone& tone);

/// Fades out what is left at the end of a note.
void FadeEnd(std::vector<float>& out, float seconds) {
    const std::size_t count = std::min(out.size(), Frames(seconds));
    for (std::size_t i = 0; i < count; ++i) {
        out[out.size() - 1 - i] *= Ease(static_cast<float>(i) / static_cast<float>(count));
    }
}

void FadeStart(std::vector<float>& out, float seconds) {
    const std::size_t count = std::min(out.size(), Frames(seconds));
    for (std::size_t i = 0; i < count; ++i) {
        out[i] *= Ease(static_cast<float>(i) / static_cast<float>(count));
    }
}

/// One way in which something struck vibrates.
struct Mode {
    float ratio; ///< To the frequency of the tone
    float level;
    float seconds; ///< Until it is 60 dB down
};

/// Something struck: tones that die away, each with its own speed.
void Strike(std::vector<float>& out, const Tone& tone, std::span<const Mode> modes, float length,
            float attack) {
    constexpr std::size_t Lanes = 4;
    float longest = 0;
    for (const Mode& mode : modes) {
        longest = std::max(longest, mode.seconds * length);
    }
    out.assign(Frames(longest), 0.0f);
    for (std::size_t first = 0; first < modes.size(); first += Lanes) {
        // y[n] = c y[n - 1] - d y[n - 2] is a sine that dies away.
        std::array<double, Lanes> c{};
        std::array<double, Lanes> d{};
        std::array<double, Lanes> y1{};
        std::array<double, Lanes> y2{};
        float seconds = 0;
        for (std::size_t i = first; i < std::min(first + Lanes, modes.size()); ++i) {
            const float frequency = tone.frequency * modes[i].ratio;
            if (frequency > 12000) {
                continue;
            }
            // A soft hit wakes fewer of the high tones, and those between 2.5 and 6 kHz hurt.
            const float bright = i == 0 ? 1.0f : tone.velocity;
            const float softer = 1.0f + (frequency / 3500) * (frequency / 3500);
            const double level = modes[i].level * tone.velocity * bright / softer;
            const double angle = 2 * std::numbers::pi * frequency / SampleRate;
            const double decay = std::pow(10.0, -3.0 / (modes[i].seconds * length * SampleRate));
            const std::size_t lane = i - first;
            c[lane] = 2 * decay * std::cos(angle);
            d[lane] = decay * decay;
            y1[lane] = -level * std::sin(angle) / decay;
            y2[lane] = -level * std::sin(2 * angle) / (decay * decay);
            seconds = std::max(seconds, modes[i].seconds * length);
        }
        const std::size_t count = std::min(out.size(), Frames(seconds));
        for (std::size_t n = 0; n < count; ++n) {
            double sum = 0;
            for (std::size_t lane = 0; lane < Lanes; ++lane) {
                const double y = c[lane] * y1[lane] - d[lane] * y2[lane];
                y2[lane] = y1[lane];
                y1[lane] = y;
                sum += y;
            }
            out[n] += static_cast<float>(sum);
        }
    }
    FadeStart(out, attack);
    FadeEnd(out, 0.01f);
}

/// High bars and strings die away faster than low ones. 1 at middle C.
float RingLength(const Tone& tone, float power) {
    return std::pow(261.6f / tone.frequency, power);
}

/// A short burst of noise around a frequency.
void Hiss(std::vector<float>& out, const Tone& tone, float frequency, float width, float seconds,
          float attack) {
    out.resize(Frames(seconds));
    BandPass filter;
    filter.Tune(frequency, width);
    const float decay = std::pow(10.0f, -3.0f / (seconds * Rate));
    float level = 4 * tone.velocity; // The filter leaves little of the noise
    for (float& sample : out) {
        sample = filter(tone.random.Between(-1, 1)) * level;
        level *= decay;
    }
    FadeStart(out, attack);
    FadeEnd(out, 0.005f);
}

/// Something that is held: a wave that wanders between a dark and a bright form.
void Hold(std::vector<float>& out, const Tone& tone, const Wave& dark, const Wave& bright,
          float attack, float release) {
    // The old note is half gone when the next one starts, otherwise neighbours would rub.
    const float seconds = tone.seconds + release * 0.4f;
    out.resize(Frames(seconds));
    auto phase = tone.random.Bits();
    const float drift = tone.random.Between(0.09f, 0.19f);
    const float start = tone.random.Between(0, 2 * Pi);
    float level = 0;
    float light = 0.4f;
    for (std::size_t i = 0; i < out.size(); i += Block) {
        const float time = static_cast<float>(i + Block) / Rate;
        const float turn = 2 * Pi * drift * time + start;
        const float next_level =
            Ease(time / attack) * Ease((seconds - time) / release) * tone.velocity;
        const float next_light = 0.4f + 0.3f * std::sin(turn);
        const u32 step = StepOf(tone.frequency * (1.0f + 0.0011f * std::sin(turn * 2.7f)));
        const float level_step = (next_level - level) / static_cast<float>(Block);
        const float light_step = (next_light - light) / static_cast<float>(Block);
        const std::size_t end = std::min(out.size(), i + Block);
        for (std::size_t j = i; j < end; ++j) {
            const float low = dark(phase);
            out[j] = (low + (bright(phase) - low) * light) * level;
            phase += step;
            level += level_step;
            light += light_step;
        }
    }
}

void WarmPad(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.22f, 0.10f, 0.03f};
    static const Wave bright{1.0f, 0.45f, 0.26f, 0.14f, 0.09f, 0.05f, 0.03f, 0.02f};
    Hold(out, tone, dark, bright, 0.7f, 1.3f);
}

void AirPad(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.30f, 0.05f, 0.10f};
    static const Wave bright{1.0f, 0.50f, 0.14f, 0.28f, 0.04f, 0.08f, 0.0f, 0.12f, 0.0f, 0.03f};
    Hold(out, tone, dark, bright, 1.2f, 2.0f);
}

void ReedPad(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.05f, 0.18f, 0.02f, 0.05f};
    static const Wave bright{1.0f, 0.12f, 0.36f, 0.05f, 0.14f, 0.02f, 0.05f};
    Hold(out, tone, dark, bright, 0.9f, 1.2f);
}

void DarkPad(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.30f, 0.12f, 0.05f};
    static const Wave bright{1.0f, 0.55f, 0.38f, 0.24f, 0.18f, 0.12f, 0.08f, 0.06f, 0.04f, 0.03f};
    Hold(out, tone, dark, bright, 1.6f, 2.4f);
}

void RoundBass(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.24f, 0.06f};
    static const Wave bright{1.0f, 0.42f, 0.16f, 0.05f};
    Hold(out, tone, dark, bright, 0.018f, 0.25f);
    const float decay = std::pow(10.0f, -3.0f / (3.5f * Rate));
    float level = 1.0f;
    for (float& sample : out) {
        sample *= level;
        level *= decay;
    }
}

void SubBass(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.18f, 0.04f};
    static const Wave bright{1.0f, 0.34f, 0.12f, 0.03f};
    Hold(out, tone, dark, bright, 0.05f, 0.4f);
}

void SoftMallet(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 4> modes{
        {{1.0f, 1.0f, 1.9f}, {2.0f, 0.18f, 1.1f}, {3.98f, 0.34f, 0.6f}, {9.1f, 0.12f, 0.12f}}};
    Strike(out, tone, modes, RingLength(tone, 0.45f), 0.003f);
}

void Marimba(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 4> modes{
        {{1.0f, 1.0f, 0.95f}, {3.93f, 0.36f, 0.26f}, {9.4f, 0.14f, 0.08f}, {0.5f, 0.10f, 0.15f}}};
    Strike(out, tone, modes, RingLength(tone, 0.6f), 0.002f);
}

void GlassBell(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 7> modes{{{1.0f, 1.0f, 3.4f},
                                                {1.003f, 0.35f, 3.0f},
                                                {2.0f, 0.36f, 2.2f},
                                                {2.76f, 0.16f, 1.3f},
                                                {4.01f, 0.34f, 1.1f},
                                                {5.40f, 0.20f, 0.7f},
                                                {8.93f, 0.12f, 0.3f}}};
    Strike(out, tone, modes, RingLength(tone, 0.35f), 0.004f);
}

void Kalimba(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 5> modes{{{1.0f, 1.0f, 1.7f},
                                                {2.0f, 0.24f, 0.7f},
                                                {3.0f, 0.14f, 0.4f},
                                                {5.95f, 0.30f, 0.18f},
                                                {0.42f, 0.10f, 0.07f}}};
    Strike(out, tone, modes, RingLength(tone, 0.4f), 0.0015f);
}

void StoneBar(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 5> modes{{{1.0f, 1.0f, 0.75f},
                                                {1.006f, 0.4f, 0.6f},
                                                {2.76f, 0.40f, 0.25f},
                                                {5.40f, 0.22f, 0.10f},
                                                {7.8f, 0.06f, 0.04f}}};
    Strike(out, tone, modes, RingLength(tone, 0.5f), 0.0012f);
}

/// The pairs lie close together, which makes the slow beating of a singing bowl.
void Bowl(std::vector<float>& out, const Tone& tone) {
    const float beat = 0.45f / tone.frequency;
    const std::array<Mode, 7> modes{{{1.0f, 1.0f, 9.0f},
                                     {1.0f + beat, 0.7f, 8.0f},
                                     {2.0f, 0.22f, 5.0f},
                                     {2.71f, 0.20f, 5.5f},
                                     {2.71f + beat * 1.7f, 0.15f, 5.0f},
                                     {5.15f, 0.06f, 2.5f},
                                     {8.3f, 0.02f, 1.0f}}};
    Strike(out, tone, modes, 1.0f, 0.09f);
}

void MetalBell(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 8> modes{{{1.0f, 1.0f, 2.8f},
                                                {1.004f, 0.6f, 2.4f},
                                                {0.5f, 0.22f, 2.0f},
                                                {1.5f, 0.16f, 1.6f},
                                                {2.51f, 0.16f, 1.2f},
                                                {3.98f, 0.11f, 0.8f},
                                                {5.43f, 0.07f, 0.5f},
                                                {7.7f, 0.04f, 0.25f}}};
    Strike(out, tone, modes, RingLength(tone, 0.4f), 0.005f);
}

/// A plucked string: a wave that runs around in a delay line and loses its high tones on the way.
void NylonString(std::vector<float>& out, const Tone& tone) {
    constexpr float Loss = 0.42f; ///< Of the filter in the loop, and its delay in samples
    const float period = Rate / tone.frequency;
    const float seconds = 2.6f * RingLength(tone, 0.5f);
    const auto whole = static_cast<std::size_t>(period - Loss - 0.3f);
    const float rest = period - Loss - static_cast<float>(whole);
    const float fraction = (1.0f - rest) / (1.0f + rest);
    const float gain = std::pow(10.0f, -3.0f * period / (seconds * Rate));

    // The finger pulls the string into a triangle, with a round corner because it is soft.
    std::vector<float> line(whole);
    LowPass finger{2600.0f * tone.velocity};
    float mean = 0;
    for (int round = 0; round < 2; ++round) {
        mean = 0;
        for (std::size_t i = 0; i < whole; ++i) {
            constexpr float Place = 0.22f;
            const float x = static_cast<float>(i) / static_cast<float>(whole);
            line[i] = finger(x < Place ? x / Place : (1.0f - x) / (1.0f - Place));
            mean += line[i] / static_cast<float>(whole);
        }
    }
    for (float& sample : line) {
        sample = (sample - mean) * 2.2f * tone.velocity;
    }

    out.resize(Frames(std::min(seconds, tone.seconds + 0.25f)));
    std::size_t at = 0;
    float last = 0;
    float last_in = 0;
    float last_out = 0;
    for (float& sample : out) {
        const float x = line[at];
        const float filtered = (x + (last - x) * Loss) * gain;
        last = x;
        const float tuned = fraction * (filtered - last_out) + last_in;
        last_in = filtered;
        last_out = tuned;
        line[at] = tuned;
        at = at + 1 == whole ? 0 : at + 1;
        sample = x;
    }
    FadeStart(out, 0.003f);
    FadeEnd(out, 0.2f);
}

/// Two sines, of which one bends the other, and a short bright one for the hammer.
void ElectricPiano(std::vector<float>& out, const Tone& tone) {
    const Wave& sine = Sine();
    const float ring = 3.2f * RingLength(tone, 0.4f);
    const float release = 0.35f;
    const float seconds = std::min(ring, tone.seconds + release);
    out.resize(Frames(seconds));
    const u32 step = StepOf(tone.frequency);
    const u32 second_step = StepOf(tone.frequency * 1.0017f);
    const u32 hammer_step = StepOf(tone.frequency * 14.0f);
    const float level_decay = std::pow(10.0f, -3.0f / (ring * Rate));
    const float bend_decay = std::pow(10.0f, -3.0f / (ring * 0.55f * Rate));
    const float hammer_decay = std::pow(10.0f, -3.0f / (0.12f * Rate));
    const bool hammer_fits = tone.frequency * 14 < 9000;
    float level = 0.75f * tone.velocity;
    float bend = 1.1f * tone.velocity;
    float hammer = hammer_fits ? 0.10f * tone.velocity : 0.0f;
    u32 phase = 0;
    u32 second = 0;
    u32 hammer_phase = 0;
    for (float& sample : out) {
        const float wave = sine(phase + PhaseOf(bend * sine(phase)));
        const float twin = sine(second + PhaseOf(hammer * sine(hammer_phase)));
        sample = (wave + 0.6f * twin) * level;
        phase += step;
        second += second_step;
        hammer_phase += hammer_step;
        level *= level_decay;
        bend *= bend_decay;
        hammer *= hammer_decay;
    }
    FadeStart(out, 0.003f);
    FadeEnd(out, release);
}

/// A soft voice with a little vibrato that comes in late.
void SoftLead(std::vector<float>& out, const Tone& tone) {
    static const Wave wave{1.0f, 0.30f, 0.18f, 0.06f, 0.03f};
    const float release = 0.5f;
    const float seconds = tone.seconds + release;
    out.resize(Frames(seconds));
    u32 phase = 0;
    float level = 0;
    for (std::size_t i = 0; i < out.size(); i += Block) {
        const float time = static_cast<float>(i + Block) / Rate;
        const float next = Ease(time / 0.06f) * Ease((seconds - time) / release) *
                           (0.6f + 0.4f * std::exp(-time * 2.5f)) * tone.velocity;
        const float vibrato =
            0.0035f * Ease((time - 0.25f) / 0.5f) * std::sin(2 * Pi * 4.6f * time);
        const u32 step = StepOf(tone.frequency * (1.0f + vibrato));
        const std::size_t end = std::min(out.size(), i + Block);
        for (std::size_t j = i; j < end; ++j) {
            out[j] = wave(phase) * level;
            phase += step;
            level += (next - level) * (1.0f / 32);
        }
    }
}

/// A short tone that gets darker, like a filter that closes.
void SynthPluck(std::vector<float>& out, const Tone& tone) {
    static const Wave dark{1.0f, 0.12f};
    static const Wave bright{1.0f, 0.55f, 0.36f, 0.25f, 0.18f, 0.12f, 0.08f, 0.05f};
    out.resize(Frames(0.55f));
    const float decay = std::pow(10.0f, -3.0f / (0.55f * Rate));
    const float light_decay = std::pow(10.0f, -3.0f / (0.28f * Rate));
    const u32 step = StepOf(tone.frequency);
    float level = tone.velocity;
    float light = std::min(0.75f * tone.velocity, 1.0f);
    u32 phase = 0;
    for (float& sample : out) {
        const float low = dark(phase);
        sample = (low + (bright(phase) - low) * light) * level;
        phase += step;
        level *= decay;
        light *= light_decay;
    }
    FadeStart(out, 0.004f);
    FadeEnd(out, 0.01f);
}

/// A sine whose pitch slides. Bubbles go up, drums go down.
void Slide(std::vector<float>& out, const Tone& tone, float from, float to, float slide,
           float seconds, float attack) {
    const Wave& sine = Sine();
    out.resize(Frames(seconds));
    const float decay = std::pow(10.0f, -3.0f / (seconds * Rate));
    float level = tone.velocity;
    u32 phase = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const float time = static_cast<float>(i) / Rate;
        out[i] = sine(phase) * level;
        level *= decay;
        // Close enough to an exponential, and much faster
        const float left = 1.0f / (1.0f + time / slide * (1.0f + time / slide));
        phase += StepOf(to + (from - to) * left);
    }
    FadeStart(out, attack);
    FadeEnd(out, 0.01f);
}

void Bubble(std::vector<float>& out, const Tone& tone) {
    Slide(out, tone, tone.frequency * 0.62f, tone.frequency * 1.12f, 0.03f, 0.14f, 0.012f);
}

void WaterDrop(std::vector<float>& out, const Tone& tone) {
    Slide(out, tone, tone.frequency * 0.8f, tone.frequency * 1.03f, 0.012f, 0.12f, 0.004f);
}

void Blip(std::vector<float>& out, const Tone& tone) {
    Slide(out, tone, tone.frequency * 1.02f, tone.frequency, 0.004f, 0.075f, 0.003f);
}

void SoftKick(std::vector<float>& out, const Tone& tone) {
    Slide(out, tone, 130, 52, 0.022f, 0.30f, 0.004f);
}

void HeavyKick(std::vector<float>& out, const Tone& tone) {
    Slide(out, tone, 120, 47, 0.035f, 0.55f, 0.006f);
}

void Shaker(std::vector<float>& out, const Tone& tone) {
    Hiss(out, tone, 6800, 0.8f, 0.09f, 0.012f);
}

void Hat(std::vector<float>& out, const Tone& tone) {
    Hiss(out, tone, 8200, 0.7f, 0.06f, 0.002f);
}

void Snare(std::vector<float>& out, const Tone& tone) {
    std::vector<float> body;
    Slide(body, tone, 230, 175, 0.02f, 0.16f, 0.002f);
    Hiss(out, tone, 1500, 1.4f, 0.24f, 0.004f);
    for (std::size_t i = 0; i < std::min(body.size(), out.size()); ++i) {
        out[i] = out[i] * 0.9f + body[i] * 0.5f;
    }
}

void Knock(std::vector<float>& out, const Tone& tone) {
    static constexpr std::array<Mode, 4> modes{
        {{1.0f, 1.0f, 0.09f}, {1.62f, 0.6f, 0.07f}, {2.7f, 0.3f, 0.04f}, {4.3f, 0.1f, 0.02f}}};
    Strike(out, tone, modes, 1.0f, 0.001f);
}

/// Air that goes past.
void Swish(std::vector<float>& out, const Tone& tone) {
    out.resize(Frames(tone.seconds));
    BandPass filter;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const float x = static_cast<float>(i) / static_cast<float>(out.size());
        if (i % Block == 0) {
            filter.Tune(tone.frequency * (0.7f + 0.9f * x), 0.9f);
        }
        out[i] =
            filter(tone.random.Between(-1, 1)) * Ease(x * 3) * Ease((1 - x) * 1.6f) * tone.velocity;
    }
}

// Scores. Notes are written as text: "c4", "f#3", "bb2". A dot is a rest, a dash holds the note
// before it. A comma after a note makes it softer, an exclamation mark louder, and an apostrophe
// an octave higher.

struct Note {
    float beat;
    float beats;
    int pitch; ///< Semitones, 60 is c4
    float velocity;
};
using Notes = std::vector<Note>;

template <typename Function>
void ForEachWord(std::string_view text, char separator, Function&& function) {
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(separator), text.size());
        if (end > 0) {
            function(text.substr(0, end));
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
}

int PitchOf(std::string_view name) {
    constexpr std::array<int, 7> Letters{9, 11, 0, 2, 4, 5, 7};
    int pitch = Letters[static_cast<std::size_t>(name[0] - 'a')];
    std::size_t at = 1;
    if (name[at] == '#') {
        ++pitch;
        ++at;
    } else if (name[at] == 'b') {
        --pitch;
        ++at;
    }
    return pitch + 12 * (name[at] - '0' + 1);
}

/// Takes the marks off the end of a word.
struct Marks {
    explicit Marks(std::string_view& word) {
        while (!word.empty()) {
            if (word.back() == ',') {
                velocity = 0.6f;
            } else if (word.back() == '!') {
                velocity = 1.25f;
            } else if (word.back() == '\'') {
                octave = 12;
            } else {
                break;
            }
            word.remove_suffix(1);
        }
    }

    float velocity = 1.0f;
    int octave = 0;
};

struct Chord {
    float beats;
    std::string_view voices; ///< From low to high
    std::string_view bass;
};

struct Harmony {
    struct Part {
        float beat;
        float beats;
        std::vector<int> voices;
        int bass;
    };

    Harmony(float bar_, std::initializer_list<Chord> chords) : bar{bar_} {
        for (const Chord& chord : chords) {
            Part part{beats, chord.beats, {}, PitchOf(chord.bass)};
            ForEachWord(chord.voices, ' ',
                        [&](std::string_view name) { part.voices.push_back(PitchOf(name)); });
            parts.push_back(std::move(part));
            beats += chord.beats;
        }
    }

    const Part& At(float beat) const {
        auto part = parts.end() - 1;
        while (part != parts.begin() && part->beat > beat + 0.001f) {
            --part;
        }
        return *part;
    }

    float bar; ///< In beats
    float beats = 0;
    std::vector<Part> parts;
};

/// Reads bars, each with any number of steps. `read` turns a word into pitches.
template <typename Read>
Notes ReadBars(float bar, int count, std::span<const std::string_view> bars, Read&& read) {
    Notes notes;
    for (int i = 0; i < count; ++i) {
        const std::string_view text = bars[static_cast<std::size_t>(i) % bars.size()];
        int steps = 0;
        ForEachWord(text, ' ', [&](std::string_view) { ++steps; });
        const float step = bar / static_cast<float>(steps);
        float beat = static_cast<float>(i) * bar;
        std::size_t held = notes.size();
        ForEachWord(text, ' ', [&](std::string_view word) {
            if (word == "-") {
                for (std::size_t j = held; j < notes.size(); ++j) {
                    notes[j].beats += step;
                }
            } else if (word != ".") {
                held = notes.size();
                const Marks marks{word};
                read(word, beat, [&](int pitch) {
                    notes.push_back({beat, step, pitch + marks.octave, marks.velocity});
                });
            }
            beat += step;
        });
    }
    return notes;
}

/// Notes by name, "c5/e5" is two at once.
Notes Melody(const Harmony& harmony, std::initializer_list<std::string_view> bars) {
    return ReadBars(harmony.bar, static_cast<int>(bars.size()), {bars.begin(), bars.size()},
                    [](std::string_view word, float, auto&& add) {
                        ForEachWord(word, '/', [&](std::string_view name) { add(PitchOf(name)); });
                    });
}

/// Notes by their number in the chord of the moment: "13" is the lowest and the third voice, 0 the
/// bass and q the fifth above it. The bars are repeated to the end.
Notes Figure(const Harmony& harmony, std::initializer_list<std::string_view> bars) {
    const int count = static_cast<int>(std::lround(harmony.beats / harmony.bar));
    return ReadBars(harmony.bar, count, {bars.begin(), bars.size()},
                    [&](std::string_view word, float beat, auto&& add) {
                        const auto& chord = harmony.At(beat);
                        for (const char voice : word) {
                            if (voice == 'q') {
                                add(chord.bass + 7);
                            } else if (voice == '0') {
                                add(chord.bass);
                            } else {
                                add(chord.voices[static_cast<std::size_t>(voice - '1')]);
                            }
                        }
                    });
}

/// Drums: x is a hit, o a soft one. The bars are repeated from the bar `from` to before `to`.
Notes Beat(const Harmony& harmony, int from, int to, std::initializer_list<std::string_view> bars) {
    Notes notes;
    for (int i = from; i < to; ++i) {
        const std::string_view text = bars.begin()[static_cast<std::size_t>(i) % bars.size()];
        const float step = harmony.bar / static_cast<float>(text.size());
        for (std::size_t j = 0; j < text.size(); ++j) {
            if (text[j] != '.') {
                notes.push_back({static_cast<float>(i) * harmony.bar + static_cast<float>(j) * step,
                                 step, 60, text[j] == 'x' ? 1.0f : 0.55f});
            }
        }
    }
    return notes;
}

/// The chords, held. A voice that stays where it is is not played again.
Notes Held(const Harmony& harmony) {
    Notes notes;
    for (const auto& chord : harmony.parts) {
        for (const int pitch : chord.voices) {
            const auto tied = std::find_if(notes.begin(), notes.end(), [&](const Note& note) {
                return note.pitch == pitch && std::abs(note.beat + note.beats - chord.beat) < 0.01f;
            });
            if (tied != notes.end()) {
                tied->beats += chord.beats;
            } else {
                notes.push_back({chord.beat, chord.beats, pitch, 1.0f});
            }
        }
    }
    return notes;
}

/// Single notes here and there, about `density` in a bar.
Notes Scatter(const Harmony& harmony, u32 seed, float density, std::string_view names) {
    std::vector<int> pitches;
    ForEachWord(names, ' ', [&](std::string_view name) { pitches.push_back(PitchOf(name)); });
    Random random{seed};
    Notes notes;
    const float step = 0.25f;
    std::size_t last = 0;
    for (float beat = 0; beat < harmony.beats; beat += step) {
        if (random.Between(0, 1) < density * step / harmony.bar) {
            std::size_t next = random.Bits() % pitches.size();
            next = next == last ? (next + 1) % pitches.size() : next;
            last = next;
            notes.push_back({beat, step, pitches[next], random.Between(0.5f, 1.0f)});
        }
    }
    return notes;
}

/// What one instrument plays.
struct Part {
    Instrument instrument;
    float level;       ///< In dB
    float send = 0.3f; ///< How much of it goes to the reverb
    float pan = 0;     ///< -1 to 1
    float spread = 0;  ///< How far each note may be from there
    int strands = 1;   ///< The same more than once, a little out of tune, side by side
    float detune = 0;  ///< In cents
    float echo = 0;    ///< Level of an echo from the other side
    float echo_beats = 0;
    float swells = 0; ///< How often it comes and goes in the loop
    Notes notes;
};

/// Sounds without notes that fill a whole loop.
using Ambience = void (*)(Canvas& canvas);

struct Piece {
    float tempo; ///< Beats in a minute
    float beats;
    float swing; ///< How late every other step comes, in beats
    float swing_step;
    Room room;
    float high_cut; ///< In Hz
    float wobble;   ///< How far the pitch wanders like on an old tape, in samples
    Ambience ambience;
    std::vector<Part> parts;
};

/// A sound of an effect. `at` and `seconds` are in seconds.
struct Cue {
    Instrument instrument;
    std::string_view note;
    float at = 0;
    float level = 0; ///< In dB
    float seconds = 0.2f;
    float pan = 0;
    float send = 0.3f;
};

struct EffectScore {
    float seconds;
    float peak; ///< In dBFS
    std::vector<Cue> cues;
};

struct Style {
    Piece piece;
    Room effect_room;
    EffectScore cursor;
    EffectScore launch;
    EffectScore open;
    EffectScore back;
    EffectScore scroll;
    EffectScore welcome;
};

/// The crackle of an old record.
void Dust(Canvas& canvas) {
    Random random{77};
    std::vector<float> crackle;
    for (std::size_t at = 0; at < canvas.frames; at += random.Bits() % 9000 + 300) {
        const float level = random.Between(0.1f, 1.0f);
        Hiss(crackle, {0, 0, level * level * 0.06f, random}, random.Between(900, 3500), 0.7f,
             0.004f, 0.0005f);
        const float pan = random.Between(0.25f, 0.75f);
        canvas.Add(crackle, static_cast<std::ptrdiff_t>(at), 1.0f - pan, pan, 0);
    }
}

/// Wind: noise through a filter that moves slowly. All of it comes back to its start at the end.
void Wind(Canvas& canvas) {
    const auto frames = static_cast<std::ptrdiff_t>(canvas.frames);
    for (std::size_t side = 0; side < 2; ++side) {
        BandPass filter;
        const float shift = static_cast<float>(side) * 0.9f;
        float level = 0;
        float next = 0;
        for (std::ptrdiff_t i = -static_cast<std::ptrdiff_t>(SampleRate / 2); i < frames; ++i) {
            const auto step = static_cast<std::size_t>(i + frames) % Block;
            if (step == 0) {
                const float turn = 2 * Pi * static_cast<float>(i) / static_cast<float>(frames);
                const float gust = 0.5f + 0.28f * std::sin(turn * 5 + shift) +
                                   0.22f * std::sin(turn * 13 + shift * 2 + 1.0f);
                filter.Tune(260 + 420 * gust + 60 * std::sin(turn * 31 + shift), 0.5f);
                level = next;
                next = 0.13f * (0.15f + gust * gust);
            }
            const u32 place = static_cast<u32>((i + frames) % frames) * 2 + static_cast<u32>(side);
            const float now = level + (next - level) * static_cast<float>(step) / Block;
            const float sample = filter(NoiseAt(place)) * now;
            if (i >= 0) {
                canvas.samples[static_cast<std::size_t>(i) * 4 + side] += sample;
            }
        }
    }
}

float FrequencyOf(int pitch) {
    return 440.0f * std::pow(2.0f, static_cast<float>(pitch - 69) / 12.0f);
}

/// Brings a stereo sound into 16 bits.
std::vector<s16> ToSamples(const std::vector<float>& in, float gain) {
    std::vector<s16> out(in.size());
    std::transform(in.begin(), in.end(), out.begin(), [&](float sample) {
        return static_cast<s16>(std::lrint(std::clamp(sample * gain, -1.0f, 1.0f) * 32767.0f));
    });
    return out;
}

float PeakOf(const std::vector<float>& samples) {
    float peak = 1e-6f;
    for (const float sample : samples) {
        peak = std::max(peak, std::abs(sample));
    }
    return peak;
}

/// The loudness of a stereo sound in LUFS (ITU-R BS.1770). There are no pauses in the music, so it
/// does not look for them.
float LoudnessOf(const std::vector<float>& samples) {
    const double k = std::tan(std::numbers::pi * 1681.974450955533 / SampleRate);
    const double high = std::pow(10.0, 3.999843853973347 / 20);
    const double band = std::pow(high, 0.4996667741545416);
    constexpr double q = 0.7071752369554196;
    const double a0 = 1 + k / q + k * k;
    double sum = 0;
    for (std::size_t side = 0; side < 2; ++side) {
        Biquad shelf{(high + band * k / q + k * k) / a0, 2 * (k * k - high) / a0,
                     (high - band * k / q + k * k) / a0, 2 * (k * k - 1) / a0,
                     (1 - k / q + k * k) / a0};
        Biquad low_cut = HighPass(38.13547087602444, 0.5003270373238773);
        for (std::size_t i = side; i < samples.size(); i += 2) {
            const double y = low_cut(shelf(samples[i]));
            sum += y * y;
        }
    }
    return static_cast<float>(
        -0.691 + 10 * std::log10(2 * sum / static_cast<double>(samples.size()) + 1e-12));
}

/// Plays a note on an instrument and paints it.
void Paint(Canvas& canvas, std::vector<float>& buffer, Instrument instrument, const Tone& tone,
           float at, float level, float pan, float send) {
    instrument(buffer, tone);
    const float angle = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * Pi / 4;
    canvas.Add(buffer, static_cast<std::ptrdiff_t>(std::lround(at * Rate)), level * std::cos(angle),
               level * std::sin(angle), send);
}

void PaintPart(Canvas& canvas, const Piece& piece, const Part& part, int key, Random& random) {
    std::vector<float> buffer;
    const float beat = 60.0f / piece.tempo;
    const float level = FromDecibels(part.level);
    for (const Note& note : part.notes) {
        float at = note.beat;
        // Every other step comes late.
        const float steps = at / piece.swing_step;
        const long step = std::lround(steps);
        if (step % 2 == 1 && std::abs(steps - static_cast<float>(step)) < 0.01f) {
            at += piece.swing;
        }
        // Nobody plays like a machine.
        const float time = at * beat + random.Between(-0.004f, 0.007f);
        float velocity = note.velocity * random.Between(0.88f, 1.1f);
        if (part.swells > 0) {
            velocity *= 0.72f - 0.33f * std::cos(2 * Pi * part.swells * note.beat / piece.beats);
        }
        float frequency = FrequencyOf(note.pitch + key);
        if (frequency < 46) {
            frequency *= 2; // Small speakers have nothing down there, and big ones too much.
        }
        const float spread = random.Between(-part.spread, part.spread);
        for (int strand = 0; strand < part.strands; ++strand) {
            const float side = part.strands == 1 ? 0.0f
                                                 : 2.0f * static_cast<float>(strand) /
                                                           static_cast<float>(part.strands - 1) -
                                                       1.0f;
            const float tuned = frequency * std::pow(2.0f, side * part.detune / 1200.0f);
            const float pan = part.pan + spread + side * 0.8f;
            Paint(canvas, buffer, part.instrument, {tuned, note.beats * beat, velocity, random},
                  time, level, pan, part.send);
            if (part.echo > 0) {
                const float angle = (std::clamp(-pan, -1.0f, 1.0f) + 1.0f) * Pi / 4;
                float echo = level * part.echo;
                for (int i = 1; i <= 3; ++i, echo *= part.echo) {
                    const float later = time + static_cast<float>(i) * part.echo_beats * beat;
                    const bool other = i % 2 == 1;
                    canvas.Add(buffer, static_cast<std::ptrdiff_t>(std::lround(later * Rate)),
                               echo * (other ? std::cos(angle) : std::sin(angle)),
                               echo * (other ? std::sin(angle) : std::cos(angle)), part.send);
                }
            }
        }
    }
}

/// Takes the stereo sound out of the canvas: old tape, a cut at the top and one at the bottom.
std::vector<float> Finish(const Canvas& canvas, float high_cut, float wobble) {
    const auto frames = static_cast<std::ptrdiff_t>(canvas.frames);
    const std::ptrdiff_t lead = canvas.loops ? std::min<std::ptrdiff_t>(frames, SampleRate / 2) : 0;
    std::vector<float> out(canvas.frames * 2);
    const float reach = std::ceil(wobble) + 2;
    const double turn = 2 * std::numbers::pi / static_cast<double>(frames);
    std::array<LowPass, 2> dull{LowPass{high_cut}, LowPass{high_cut}};
    std::array<Biquad, 2> low_cut{HighPass(38, 0.7), HighPass(38, 0.7)};
    // Slow and fast wandering, both whole periods in a loop
    const double slow = std::round(static_cast<double>(frames) / SampleRate * 0.45);
    const double fast = std::round(static_cast<double>(frames) / SampleRate * 5.7);
    float delay = 0;
    float delay_step = 0;
    for (std::ptrdiff_t i = -lead; i < frames; ++i) {
        const auto block = static_cast<std::size_t>(i + lead) % Block;
        if (wobble > 0 && block == 0) {
            const auto delay_at = [&](std::ptrdiff_t place) {
                const double angle = turn * static_cast<double>(place);
                return reach + wobble * static_cast<float>(std::sin(angle * slow) +
                                                           0.016 * std::sin(angle * fast));
            };
            delay = delay_at(i);
            delay_step = (delay_at(i + static_cast<std::ptrdiff_t>(Block)) - delay) / Block;
        }
        const auto whole = static_cast<std::ptrdiff_t>(delay);
        const float part = delay - static_cast<float>(whole);
        std::ptrdiff_t from = i - whole;
        from += from < 0 ? frames : 0;
        const std::ptrdiff_t before = from == 0 ? frames - 1 : from - 1;
        for (std::size_t side = 0; side < 2; ++side) {
            const float newer = canvas.samples[static_cast<std::size_t>(from) * 4 + side];
            const float older = canvas.samples[static_cast<std::size_t>(before) * 4 + side];
            const float sample = dull[side](newer + (older - newer) * part);
            const auto clean = static_cast<float>(low_cut[side](sample));
            if (i >= 0) {
                out[static_cast<std::size_t>(i) * 2 + side] = clean;
            }
        }
        delay += delay_step;
    }
    return out;
}

std::shared_ptr<const Sound> MakeMusic(const Piece& piece, int key) {
    constexpr float Loudness = -23.0f; ///< In LUFS
    constexpr float Peak = -4.0f;      ///< In dBFS, never louder than this
    const auto frames = static_cast<std::size_t>(piece.beats * 60.0f / piece.tempo * Rate);
    Canvas canvas{frames, true};
    Random random{2026};
    for (const Part& part : piece.parts) {
        PaintPart(canvas, piece, part, key, random);
    }
    if (piece.ambience) {
        piece.ambience(canvas);
    }
    AddReverb(canvas, piece.room);
    const auto mix = Finish(canvas, piece.high_cut, piece.wobble);

    auto sound = std::make_shared<Sound>();
    sound->sample_rate = SampleRate;
    sound->channels = 2;
    sound->looped = true;
    sound->samples = ToSamples(
        mix, std::min(FromDecibels(Loudness - LoudnessOf(mix)), FromDecibels(Peak) / PeakOf(mix)));
    return sound;
}

std::shared_ptr<const Sound> MakeEffect(const EffectScore& score, const Room& room, int key) {
    Canvas canvas{Frames(score.seconds), false};
    Random random{7};
    std::vector<float> buffer;
    for (const Cue& cue : score.cues) {
        Paint(canvas, buffer, cue.instrument,
              {FrequencyOf(PitchOf(cue.note) + key), cue.seconds, 1.0f, random}, cue.at,
              FromDecibels(cue.level), cue.pan, cue.send);
    }
    AddReverb(canvas, room);
    auto mix = Finish(canvas, 9000, 0);
    // The end of the reverb goes to nothing.
    const std::size_t tail = canvas.frames / 3;
    for (std::size_t i = 0; i < tail; ++i) {
        const float level = Ease(static_cast<float>(i) / static_cast<float>(tail));
        mix[mix.size() - 1 - i * 2] *= level;
        mix[mix.size() - 2 - i * 2] *= level;
    }

    auto sound = std::make_shared<Sound>();
    sound->sample_rate = SampleRate;
    sound->channels = 2;
    sound->samples = ToSamples(mix, FromDecibels(score.peak) / PeakOf(mix));
    return sound;
}

// The styles

/// F major with a light bounce: soft mallets over a warm pad.
Style Soft() {
    const Harmony harmony{
        4, {{4, "e3 a3 c4 g4", "f2"},  {4, "e3 g3 c4 g4", "a2"},  {4, "f3 a3 d4 f4", "bb2"},
            {4, "f3 bb3 d4 g4", "c3"}, {4, "f3 a3 c4 e4", "d3"},  {4, "e3 g3 c4 e4", "a2"},
            {4, "f3 bb3 d4 f4", "g2"}, {2, "f3 bb3 d4 g4", "c3"}, {2, "e3 bb3 d4 g4", "c3"},
            {4, "f3 a3 d4 f4", "bb2"}, {4, "e3 g3 c4 g4", "bb2"}, {4, "e3 g3 c4 e4", "a2"},
            {4, "f3 a3 c4 e4", "d3"},  {4, "f3 bb3 d4 f4", "g2"}, {4, "f3 bb3 d4 a4", "c3"},
            {4, "e3 a3 c4 g4", "f2"},  {4, "d3 a3 c4 g4", "f2"},  {4, "f3 a3 c4 e4", "d3"},
            {4, "f3 bb3 d4 f4", "g2"}, {4, "f3 bb3 d4 g4", "c3"}, {4, "e3 a3 c4 e4", "f2"},
            {4, "f3 a3 d4 f4", "bb2"}, {4, "e3 g3 c4 e4", "a2"},  {4, "f3 bb3 d4 a4", "g2"},
            {2, "f3 bb3 d4 g4", "c3"}, {2, "e3 bb3 d4 g4", "c3"}}};
    const Notes tune = Melody(
        harmony,
        {"a4 . . c5 . . g5 .", ". . e5 . . . . .",   ". . d5 . f5 . . .",  "d5 . . . . . c5 .",
         "a4 . . c5 . . e5 .", ". . d5, . c5 . . .", ". . bb4 . . . d5 .", "g4 . . . . . . .",
         ". . . . f5 . . a5",  ". . g5 . . . . .",   ". . e5 . . c5 . .",  "e5, . . . . . . .",
         ". . d5 . bb4 . . .", ". . . . d5 . . g5",  ". . . . c5 . . .",   ". . . . . . . .",
         "a4 . c5 . . . g5 .", ". . d5 . . . . .",   ". . . . g5 . d5 .",  "c5 . . . . . . .",
         ". . . f5 . . d5 .",  "e5 . . . c5 . . .",  ". . d5 . a4 . . .",  ". . . . . . g4, ."});
    return {
        .piece = {.tempo = 92,
                  .beats = harmony.beats,
                  .swing = 0.09f,
                  .swing_step = 0.5f,
                  .room = {.seconds = 1.9f, .size = 0.9f, .high_cut = 4200, .level = 0.5f},
                  .high_cut = 9000,
                  .wobble = 0,
                  .ambience = nullptr,
                  .parts = {{.instrument = WarmPad,
                             .level = -27,
                             .send = 0.4f,
                             .strands = 3,
                             .detune = 5,
                             .notes = Held(harmony)},
                            {.instrument = SoftMallet,
                             .level = -6,
                             .send = 0.6f,
                             .pan = 0.15f,
                             .spread = 0.15f,
                             .notes = tune},
                            {.instrument = Marimba,
                             .level = -11,
                             .send = 0.4f,
                             .pan = -0.25f,
                             .spread = 0.1f,
                             .notes = Figure(harmony, {". 23 . . 34 . . 23,", ". . 23 . . 34, . .",
                                                       ". 24 . 3, . . 34 .", ". . 23 . 4, . . .",
                                                       ". 34 . . 23 . 4, .", ". . 34, . . 23 . .",
                                                       ". 23 . 4 . . 23, .", ". . . . 34, . . .",
                                                       ". . 24 . . 3 . 4,"})},
                            {.instrument = RoundBass,
                             .level = -10,
                             .send = 0.05f,
                             .notes = Figure(harmony, {"0 - - . . . 0, -", "0 - - - . . q, -",
                                                       "0 - - . . 0, - .", "0 - - - - - . .",
                                                       "0 - . . 0, - - ."})},
                            {.instrument = SoftKick,
                             .level = -11,
                             .send = 0.05f,
                             .notes = Beat(
                                 harmony, 4, 22,
                                 {"x.......", "x....o..", "x.......", "x..o....", "x.....o."})},
                            {.instrument = Shaker,
                             .level = -25,
                             .send = 0.2f,
                             .pan = 0.35f,
                             .notes = Beat(harmony, 8, 23,
                                           {"..x...x.", "..x..ox.", "..x...xo", ".ox...x."})}}},
        .effect_room = {.seconds = 1.0f, .size = 0.7f, .high_cut = 5000, .level = 0.5f},
        .cursor = {0.06f, -14, {{SoftMallet, "c6", 0, 0, 0.1f, 0, 0}}},
        .launch = {1.3f,
                   -8,
                   {{SoftMallet, "a4", 0.00f, -4},
                    {SoftMallet, "c5", 0.09f, -3, 0.2f, -0.2f},
                    {SoftMallet, "e5", 0.18f, -2, 0.2f, 0.2f},
                    {SoftMallet, "g5", 0.27f, -1, 0.2f, -0.1f},
                    {SoftMallet, "c6", 0.38f, 0, 0.2f, 0.1f, 0.5f},
                    {WarmPad, "f4", 0.0f, -14, 0.1f},
                    {WarmPad, "c5", 0.1f, -16, 0.1f}}},
        .open = {0.34f, -11, {{SoftMallet, "c5", 0, -2}, {SoftMallet, "f5", 0.07f, 0}}},
        .back = {0.34f, -11.5f, {{SoftMallet, "f5", 0, -1}, {SoftMallet, "c5", 0.07f, -1}}},
        .scroll = {0.18f, -13.5f, {{Swish, "e6", 0, 0, 0.17f}}},
        .welcome = {2.0f,
                    -9,
                    {{SoftMallet, "a4", 0.00f, -3, 0.2f, -0.2f},
                     {SoftMallet, "c5", 0.17f, -2, 0.2f, 0.0f},
                     {SoftMallet, "g5", 0.51f, 0, 0.2f, 0.2f, 0.5f},
                     {SoftMallet, "e5", 0.85f, -2, 0.2f, 0.0f, 0.5f},
                     {WarmPad, "c4", 0.0f, -12, 0.3f}}},
    };
}

/// D major with added ninths: glass bells, bubbles and a lot of air.
Style Aero() {
    const Harmony harmony{4,
                          {{8, "d3 a3 f#4 e5", "d2"},
                           {8, "d3 b3 f#4 e5", "b2"},
                           {8, "d3 b3 a4 d5", "g2"},
                           {8, "e3 b3 a4 c#5", "a2"},
                           {8, "e3 a3 f#4 c#5", "f#2"},
                           {8, "d3 b3 f#4 d5", "g2"},
                           {8, "d3 b3 g4 d5", "e2"},
                           {8, "e3 b3 g4 d5", "a2"},
                           {8, "d3 a3 f#4 e5", "d3"},
                           {8, "d3 b3 a4 e5", "g2"}}};
    const Notes bells = Melody(
        harmony,
        {". . a5 . . . e6 .",   ". . . . f#5 . . .", ". . . b5 . . . d6",  ". . . . . . . .",
         ". . a5 . . d6 . .",   "b5 . . . . . . .",  ". . . e6 . . c#6 .", ". . b5 . . . . .",
         ". . . a5 . . . c#6",  ". . . . f#5 . . .", ". . d6 . . b5 . .",  ". . . . . a5, . .",
         ". . . g5 . . b5 .",   ". . . . . . d6 .",  ". e6 . . . . b5 .",  ". . . . a5 . . .",
         ". . e6 . f#6, . . .", ". . . . . d6 . .",  ". . . b5 . . a5 .",  ". . e6 . . . . ."});
    return {
        .piece = {.tempo = 80,
                  .beats = harmony.beats,
                  .swing = 0,
                  .swing_step = 0.5f,
                  .room = {.seconds = 3.4f,
                           .size = 1.2f,
                           .high_cut = 5200,
                           .level = 0.5f,
                           .delay = 0.025f},
                  .high_cut = 10000,
                  .wobble = 0,
                  .ambience = nullptr,
                  .parts = {{.instrument = AirPad,
                             .level = -26,
                             .send = 0.5f,
                             .strands = 3,
                             .detune = 6,
                             .notes = Held(harmony)},
                            {.instrument = GlassBell,
                             .level = -8,
                             .send = 0.7f,
                             .spread = 0.45f,
                             .echo = 0.4f,
                             .echo_beats = 0.75f,
                             .notes = bells},
                            {.instrument = SoftMallet,
                             .level = -9,
                             .send = 0.5f,
                             .spread = 0.3f,
                             .swells = 2,
                             .notes = Figure(harmony, {"2 . 3 . 4 . 3, .", ". 2 . 3 . . 4, .",
                                                       "2 . . 3 . 4 . .", ". . 3 . 2 . 4, .",
                                                       "3 . 2 . . 4 . 3,", ". 2, . . 3 . 4 .",
                                                       "2 . 3 . . . 2 ."})},
                            {.instrument = RoundBass,
                             .level = -9,
                             .send = 0.1f,
                             .notes = Figure(harmony, {"0 - - - - - - .", "0 - - . . q, - ."})},
                            {.instrument = Bubble,
                             .level = -7,
                             .send = 0.6f,
                             .spread = 0.8f,
                             .echo = 0.3f,
                             .echo_beats = 0.5f,
                             .notes = Scatter(harmony, 5, 1.6f, "a5 b5 d6 e6 f#6 a6")}}},
        .effect_room = {.seconds = 1.6f, .size = 1.0f, .high_cut = 6000, .level = 0.5f},
        .cursor = {0.07f, -14, {{Bubble, "a5", 0, 0, 0.1f, 0, 0}}},
        .launch = {1.4f,
                   -8,
                   {{Bubble, "d5", 0.00f, -6},
                    {GlassBell, "d5", 0.03f, -4, 0.2f, -0.3f},
                    {GlassBell, "f#5", 0.12f, -3, 0.2f, 0.3f},
                    {GlassBell, "a5", 0.21f, -2, 0.2f, -0.2f},
                    {GlassBell, "e6", 0.33f, 0, 0.2f, 0.2f, 0.6f},
                    {Bubble, "a6", 0.42f, -10, 0.2f, 0.4f, 0.6f},
                    {AirPad, "d4", 0.0f, -10, 0.1f}}},
        .open = {0.38f, -11, {{Bubble, "d6", 0, -5}, {GlassBell, "a5", 0.03f, 0}}},
        .back = {0.38f, -11.5f, {{Bubble, "a5", 0, -5}, {GlassBell, "d5", 0.03f, 0}}},
        .scroll = {0.22f, -13.5f, {{Swish, "a5", 0, 0, 0.21f}, {Bubble, "e6", 0.05f, -14}}},
        .welcome = {2.4f,
                    -9,
                    {{GlassBell, "a5", 0.00f, -2, 0.2f, -0.3f, 0.5f},
                     {GlassBell, "e6", 0.38f, 0, 0.2f, 0.3f, 0.6f},
                     {GlassBell, "f#5", 0.76f, -2, 0.2f, 0.0f, 0.6f},
                     {AirPad, "d4", 0.0f, -10, 0.2f},
                     {AirPad, "a4", 0.0f, -12, 0.2f}}},
    };
}

/// D flat major, slow, on a worn tape: electric piano, soft drums and a sleepy lead.
Style Vaporwave() {
    const Harmony harmony{4, {{4, "f3 ab3 bb3 db4", "gb2"},  {4, "eb3 ab3 c4 eb4", "f2"},
                              {4, "db3 gb3 bb3 f4", "eb2"},  {4, "db3 gb3 bb3 f4", "ab2"},
                              {4, "eb3 ab3 c4 f4", "db2"},   {4, "db3 ab3 c4 f4", "bb2"},
                              {4, "db3 gb3 bb3 f4", "eb2"},  {2, "db3 gb3 bb3 eb4", "ab2"},
                              {2, "c3 gb3 bb3 eb4", "ab2"},  {4, "f3 ab3 bb3 db4", "gb2"},
                              {4, "eb3 ab3 c4 eb4", "gb2"},  {4, "c3 eb3 ab3 eb4", "f2"},
                              {4, "db3 ab3 c4 f4", "bb2"},   {4, "db3 gb3 bb3 f4", "eb2"},
                              {4, "eb3 ab3 c4 eb4", "f2"},   {4, "f3 ab3 bb3 db4", "gb2"},
                              {4, "gb3 bb3 db4 eb4", "ab2"}, {4, "f3 ab3 c4 eb4", "db2"},
                              {4, "f3 ab3 c4 eb4", "f2"},    {4, "f3 ab3 bb3 db4", "gb2"},
                              {4, "gb3 bb3 db4 eb4", "ab2"}}};
    const Notes lead = Melody(
        harmony,
        {". . . . . . . .",   ". . . . . . . .",     ". . f5 - - - ab5 -",  "bb5 - - - - - . .",
         ". . . . . . . .",   ". . . . ab5 - f5 -",  ". . bb5 - - - ab5 -", "eb5 - - - - - . .",
         ". . . . . . . .",   ". . c6 - - - bb5 -",  "ab5 - - - - . . .",   ". . . . f5 - ab5 -",
         "bb5 - - - - . . .", ". . ab5 - eb5 - - -", ". . . . . . . .",     ". . . . . . db5 eb5",
         "f5 - - - - - - .",  ". . . . c5 - eb5 -",  ". . bb4 - - - db5 -", "eb5 - - - - . . ."});
    return {
        .piece = {.tempo = 74,
                  .beats = harmony.beats,
                  .swing = 0.04f,
                  .swing_step = 0.25f,
                  .room = {.seconds = 2.4f, .size = 1.0f, .high_cut = 3000, .level = 0.5f},
                  .high_cut = 4200,
                  .wobble = 48,
                  .ambience = Dust,
                  .parts = {{.instrument = WarmPad,
                             .level = -34,
                             .send = 0.4f,
                             .strands = 3,
                             .detune = 9,
                             .notes = Held(harmony)},
                            {.instrument = ElectricPiano,
                             .level = -14,
                             .send = 0.4f,
                             .spread = 0.6f,
                             .notes =
                                 Figure(harmony, {"1234 - - . . 234, - .", "1234 - - - . . . 4",
                                                  "1234 - - . . . 234, -", "12 . 34 - - . . .",
                                                  "1234 - - - . 34, - ."})},
                            {.instrument = SoftLead,
                             .level = -18,
                             .send = 0.7f,
                             .pan = 0.1f,
                             .echo = 0.35f,
                             .echo_beats = 0.75f,
                             .notes = lead},
                            {.instrument = RoundBass,
                             .level = -12,
                             .send = 0.05f,
                             .notes = Figure(harmony, {"0 - - . . 0, - .", "0 - - - . . . 0,",
                                                       "0 - - . 0, - . .", "0 - - - - . q, ."})},
                            {.instrument = SoftKick,
                             .level = -10,
                             .send = 0.05f,
                             .notes = Beat(harmony, 0, 20,
                                           {"x.........o.....", "x......o..x.....",
                                            "x.........x.....", "x..o......o....."})},
                            {.instrument = Snare,
                             .level = -16,
                             .send = 0.6f,
                             .notes = Beat(
                                 harmony, 2, 19,
                                 {"....x.......x...", "....x.......x..o", "....x.......x..."})},
                            {.instrument = Hat,
                             .level = -25,
                             .send = 0.2f,
                             .pan = -0.3f,
                             .notes = Beat(
                                 harmony, 4, 20,
                                 {"..x...x...x...x.", "..x..ox...x...xo", "..x...x..ox...x."})}}},
        .effect_room = {.seconds = 1.2f, .size = 0.9f, .high_cut = 3500, .level = 0.5f},
        .cursor = {0.07f, -14, {{ElectricPiano, "ab5", 0, 0, 0.05f, 0, 0}}},
        .launch = {1.4f,
                   -8,
                   {{ElectricPiano, "db4", 0.00f, -3, 1.0f, -0.2f},
                    {ElectricPiano, "ab4", 0.10f, -3, 1.0f, 0.2f},
                    {ElectricPiano, "c5", 0.20f, -2, 1.0f, -0.1f},
                    {ElectricPiano, "eb5", 0.30f, -1, 1.0f, 0.1f},
                    {ElectricPiano, "ab5", 0.42f, 0, 0.9f, 0.0f, 0.6f}}},
        .open = {0.40f, -11, {{ElectricPiano, "ab4", 0, -2}, {ElectricPiano, "eb5", 0.08f, 0}}},
        .back = {0.40f, -11.5f, {{ElectricPiano, "eb5", 0, -1}, {ElectricPiano, "ab4", 0.08f, 0}}},
        .scroll = {0.22f, -13.5f, {{Swish, "c6", 0, 0, 0.21f}}},
        .welcome = {2.4f,
                    -9,
                    {{ElectricPiano, "db4", 0.0f, -4, 1.6f, -0.3f},
                     {ElectricPiano, "f4", 0.03f, -5, 1.6f, 0.0f},
                     {ElectricPiano, "ab4", 0.06f, -5, 1.6f, 0.2f},
                     {ElectricPiano, "eb5", 0.09f, -3, 1.6f, 0.0f, 0.5f},
                     {SoftLead, "ab5", 0.55f, -7, 0.5f, 0.0f, 0.7f}}},
    };
}

/// G major in six eighths: thumb piano, a plucked string and a soft marimba.
Style Wood() {
    const Harmony harmony{6,
                          {{12, "d3 b3 d4 a4", "g2"},
                           {12, "d3 b3 e4 g4", "e2"},
                           {12, "e3 b3 d4 g4", "c3"},
                           {6, "d3 a3 d4 g4", "d3"},
                           {6, "d3 a3 d4 f#4", "d3"},
                           {12, "d3 g3 d4 a4", "b2"},
                           {12, "e3 g3 d4 g4", "c3"},
                           {12, "e3 g3 c4 g4", "a2"},
                           {12, "d3 g3 c4 a4", "d3"},
                           {12, "e3 b3 d4 g4", "e2"},
                           {12, "d3 a3 b3 f#4", "b2"},
                           {12, "e3 g3 b3 e4", "c3"},
                           {12, "d3 g3 b3 d4", "b2"},
                           {12, "e3 g3 c4 e4", "a2"},
                           {12, "e3 g3 c4 e4", "d3"},
                           {12, "d3 a3 b3 e4", "g2"},
                           {12, "d3 a3 c4 g4", "d3"}}};
    const Notes answers =
        Melody(harmony, {". . . . . .",   ". . . a4 . b4", "d5 . . . . .",   ". . . b4 . g4",
                         "e5 . . d5 . .", ". . . . . .",   ". . a4 . . d5",  ". . . a4 . .",
                         "b4 . . d5 . .", ". . . . . a4",  "g4 . . e5 . .",  ". . . d5 . .",
                         "e5 . . c5 . .", ". . . . . .",   "d5 . . . . a4",  ". . c5 . . .",
                         "b4 . . . . .",  ". . . d5 . e5", "f#5 . . d5 . .", ". . . . . .",
                         "e5 . . . . g5", ". . . e5 . .",  "d5 . . b4 . .",  ". . . . . .",
                         "c5 . . e5 . .", ". . . . a5, .", "g5 . . . . .",   ". . . e5 . d5",
                         ". . . b4 . .",  ". . . . . .",   "a4 . . c5 . .",  ". . . . . ."});
    return {
        .piece = {.tempo = 174,
                  .beats = harmony.beats,
                  .swing = 0,
                  .swing_step = 1,
                  .room = {.seconds = 1.3f,
                           .size = 0.7f,
                           .high_cut = 4000,
                           .level = 0.45f,
                           .delay = 0.01f},
                  .high_cut = 9000,
                  .wobble = 0,
                  .ambience = nullptr,
                  .parts = {{.instrument = ReedPad,
                             .level = -38,
                             .send = 0.4f,
                             .strands = 3,
                             .detune = 4,
                             .notes = Held(harmony)},
                            {.instrument = Kalimba,
                             .level = -8,
                             .send = 0.4f,
                             .pan = 0.2f,
                             .spread = 0.55f,
                             .swells = 3,
                             .notes = Figure(harmony,
                                             {"1' . 2' 3' . 4'", ". 3' . 2' . .", "1' . 3' . 4' .",
                                              "3' . . 2' . .", ". 2' 3' 4' . 3'", "4' . . . 2' .",
                                              "1' 2' . 4' . .", ". . 3' . 2' .", ". 4' . 3' . 2'",
                                              "1' . . 3' . ."})},
                            {.instrument = Marimba,
                             .level = -7,
                             .send = 0.45f,
                             .pan = -0.4f,
                             .spread = 0.2f,
                             .notes = answers},
                            {.instrument = NylonString,
                             .level = -14,
                             .send = 0.25f,
                             .pan = -0.05f,
                             .spread = 0.08f,
                             .notes = Figure(harmony, {"0 - - 2 - -", "0 - 1 - 2 -", "0 - - - - -",
                                                       "0 - - 1 - 2", "0 - - 3 - -", "0 - 2 - - -",
                                                       "0 - - - 1, -"})},
                            {.instrument = Knock,
                             .level = -13,
                             .send = 0.5f,
                             .spread = 0.3f,
                             .notes = Beat(harmony, 4, 31,
                                           {"x.....", "...o..", "x..o.o", "...x..", "x....o",
                                            "...o..", "x..o.."})},
                            {.instrument = Shaker,
                             .level = -30,
                             .send = 0.2f,
                             .pan = 0.4f,
                             .notes = Beat(harmony, 8, 28, {"x..x..", "x..x.o", "x..xo."})}}},
        .effect_room = {.seconds = 0.8f, .size = 0.5f, .high_cut = 4500, .level = 0.45f},
        .cursor = {0.06f,
                   -14,
                   {{Marimba, "d5", 0, 0, 0.1f, 0, 0}, {Knock, "d5", 0, -8, 0.1f, 0, 0}}},
        .launch = {1.2f,
                   -8,
                   {{Knock, "g4", 0.00f, -6},
                    {Kalimba, "g4", 0.00f, -3, 0.2f, -0.2f},
                    {Kalimba, "b4", 0.09f, -3, 0.2f, 0.2f},
                    {Kalimba, "d5", 0.18f, -2, 0.2f, -0.1f},
                    {Kalimba, "a5", 0.27f, -1, 0.2f, 0.1f},
                    {Kalimba, "d6", 0.39f, 0, 0.2f, 0.0f, 0.5f},
                    {NylonString, "g3", 0.00f, -5, 1.0f}}},
        .open = {0.32f, -11, {{Kalimba, "d5", 0, -2}, {Kalimba, "g5", 0.07f, 0}}},
        .back = {0.32f, -11.5f, {{Kalimba, "g5", 0, -1}, {Kalimba, "d5", 0.07f, 0}}},
        .scroll = {0.16f, -13.5f, {{Swish, "g5", 0, 0, 0.15f}, {Knock, "d5", 0.1f, -12}}},
        .welcome = {2.0f,
                    -9,
                    {{NylonString, "g3", 0.00f, -4, 1.4f},
                     {Kalimba, "a4", 0.04f, -3, 0.2f, -0.2f},
                     {Kalimba, "b4", 0.24f, -3, 0.2f, 0.1f},
                     {Kalimba, "d5", 0.44f, 0, 0.2f, 0.2f, 0.5f},
                     {Marimba, "g5", 0.84f, -4, 0.2f, 0.0f, 0.5f}}},
    };
}

/// D dorian in a cave: singing bowls, bars of stone, wind and drops of water.
Style Stone() {
    const Harmony harmony{4,
                          {{8, "f3 a3 c4 e4", "d2"},
                           {8, "e3 g3 c4 e4", "a2"},
                           {8, "d3 a3 b3 d4", "g2"},
                           {8, "e3 g3 b3 d4", "c3"},
                           {8, "e3 a3 c4 g4", "f2"},
                           {8, "e3 g3 b3 d4", "e2"},
                           {8, "f3 a3 c4 d4", "d2"},
                           {8, "e3 a3 d4 g4", "a2"}}};
    const Notes bars = Melody(
        harmony, {". . . . a4 . c5 .", ". . . . . . . .", "e4 . g4 . . . . .", ". . . . . a4 . .",
                  ". . b4 . . d5 . .", ". . . . a4 . . .", ". . g4 . . . e5 .", ". . . d5 . . . .",
                  ". . . . c5 . . a4", ". . . . . . . .", "b4 . . g4 . . . .", ". . . . d5 . . .",
                  ". . f5 . . d5 . .", ". . . . . . a4 .", ". . . . g4 . . .", ". . d4 . . . . ."});
    return {
        .piece = {.tempo = 60,
                  .beats = harmony.beats,
                  .swing = 0,
                  .swing_step = 0.5f,
                  .room = {.seconds = 5.5f,
                           .size = 1.6f,
                           .high_cut = 2600,
                           .level = 0.5f,
                           .delay = 0.04f},
                  .high_cut = 7000,
                  .wobble = 0,
                  .ambience = Wind,
                  .parts = {{.instrument = DarkPad,
                             .level = -33,
                             .send = 0.5f,
                             .strands = 3,
                             .detune = 5,
                             .notes = Held(harmony)},
                            {.instrument = Bowl,
                             .level = -13,
                             .send = 0.4f,
                             .spread = 0.25f,
                             .notes = Figure(harmony, {"0 . . .", ". . q, .", "0 . . .", ". q, . .",
                                                       "0 . . q,", ". . . ."})},
                            {.instrument = StoneBar,
                             .level = -8,
                             .send = 0.8f,
                             .spread = 0.35f,
                             .echo = 0.35f,
                             .echo_beats = 0.75f,
                             .notes = bars},
                            {.instrument = WaterDrop,
                             .level = -5,
                             .send = 1.2f,
                             .spread = 0.8f,
                             .echo = 0.3f,
                             .echo_beats = 0.5f,
                             .notes = Scatter(harmony, 11, 0.7f, "a5 c6 d6 g5 e6")}}},
        .effect_room = {.seconds = 1.8f, .size = 1.3f, .high_cut = 3000, .level = 0.6f},
        .cursor = {0.06f, -14, {{StoneBar, "d5", 0, 0, 0.1f, 0, 0}}},
        .launch = {1.4f,
                   -8,
                   {{Bowl, "d3", 0.00f, -9},
                    {StoneBar, "d4", 0.00f, -3, 0.2f, -0.3f},
                    {StoneBar, "a4", 0.13f, -2, 0.2f, 0.3f},
                    {StoneBar, "d5", 0.26f, -1, 0.2f, -0.1f},
                    {StoneBar, "e5", 0.40f, 0, 0.2f, 0.1f, 0.7f}}},
        .open = {0.38f, -9, {{StoneBar, "a4", 0, -2}, {StoneBar, "d5", 0.09f, 0}}},
        .back = {0.38f, -9.5f, {{StoneBar, "d5", 0, -1}, {StoneBar, "a4", 0.09f, 0}}},
        .scroll = {0.24f, -13.5f, {{Swish, "d5", 0, 0, 0.23f}}},
        .welcome = {2.5f,
                    -9,
                    {{Bowl, "d3", 0.00f, -6, 0.2f, 0.0f, 0.5f},
                     {StoneBar, "a4", 0.10f, -3, 0.2f, -0.3f, 0.7f},
                     {StoneBar, "c5", 0.60f, -4, 0.2f, 0.3f, 0.7f},
                     {StoneBar, "e5", 1.00f, -5, 0.2f, 0.0f, 0.9f}}},
    };
}

/// F sharp minor, quick but quiet: an arpeggio behind a filter, blips and a deep bass.
Style Cybercore() {
    const Harmony harmony{4,
                          {{8, "e3 a3 c#4 f#4", "f#2"},
                           {8, "e3 a3 c#4 f#4", "d2"},
                           {8, "d3 a3 e4 f#4", "b2"},
                           {8, "e3 b3 c#4 f#4", "e2"},
                           {8, "e3 b3 c#4 g#4", "f#2"},
                           {8, "c#3 a3 b3 e4", "a2"},
                           {8, "e3 a3 c#4 f#4", "d2"},
                           {8, "e3 b3 c#4 g#4", "c#2"},
                           {8, "d3 a3 e4 f#4", "b2"},
                           {8, "c#3 b3 e4 g#4", "c#2"},
                           {8, "e3 a3 d4 f#4", "d2"},
                           {8, "e3 b3 c#4 f#4", "e2"},
                           {8, "c#3 a3 e4 f#4", "f#2"},
                           {8, "e3 a3 c#4 f#4", "d2"},
                           {8, "c#3 a3 b3 e4", "a2"},
                           {8, "d3 a3 b3 f#4", "e2"}}};
    return {
        .piece = {.tempo = 110,
                  .beats = harmony.beats,
                  .swing = 0.03f,
                  .swing_step = 0.25f,
                  .room = {.seconds = 2.6f, .size = 1.1f, .high_cut = 4200, .level = 0.45f},
                  .high_cut = 8000,
                  .wobble = 0,
                  .ambience = nullptr,
                  .parts = {{.instrument = AirPad,
                             .level = -30,
                             .send = 0.5f,
                             .strands = 3,
                             .detune = 8,
                             .notes = Held(harmony)},
                            {.instrument = SynthPluck,
                             .level = -11,
                             .send = 0.4f,
                             .spread = 0.4f,
                             .echo = 0.4f,
                             .echo_beats = 0.75f,
                             .swells = 3,
                             .notes = Figure(harmony, {"1' . 3' 2' . 4' . 3' 1' . 2' . 4' . 3' .",
                                                       "1' . 2' . 3' . 4' 2' . 3' . 1' . 4' . .",
                                                       ". 3' . 1' . 4' 2' . 3' . . 1' . 2' . 4'",
                                                       "1' . 4' . 2' . 3' . . 1' . 4' . 2' . .",
                                                       ". 2' . 3' 1' . . 4' . 3' . 2' . . 1' ."})},
                            {.instrument = SynthPluck,
                             .level = -9,
                             .send = 0.5f,
                             .spread = 0.2f,
                             .swells = 2,
                             .notes = Figure(harmony, {". . . 234, . . . .", ". . . 234, . . 34, .",
                                                       ". 34, . . . 234, . ."})},
                            {.instrument = SubBass,
                             .level = -17,
                             .send = 0.02f,
                             .notes = Figure(harmony, {"0 - - - - . . .", "0, - . . 0 - - .",
                                                       "0 - - . . . 0, -"})},
                            {.instrument = Blip,
                             .level = -5,
                             .send = 0.5f,
                             .spread = 0.9f,
                             .echo = 0.35f,
                             .echo_beats = 0.75f,
                             .notes = Scatter(harmony, 21, 1.3f, "f#5 a5 b5 c#6 e6 f#6")},
                            {.instrument = SoftKick,
                             .level = -11,
                             .send = 0.03f,
                             .notes = Beat(harmony, 4, 30,
                                           {"x.....x...o.....", "x.........x..o..",
                                            "x.....o...x.....", "x..o......x....."})},
                            {.instrument = Snare,
                             .level = -21,
                             .send = 0.5f,
                             .pan = 0.1f,
                             .notes = Beat(
                                 harmony, 8, 28,
                                 {"....x.......x...", "....x..o....x...", "....x.......x..o"})},
                            {.instrument = Hat,
                             .level = -29,
                             .send = 0.15f,
                             .pan = -0.25f,
                             .spread = 0.2f,
                             .notes = Beat(
                                 harmony, 4, 31,
                                 {"..x.o.x..ox...xo", "..x...xo..x.o.x.", "o.x...x.o.x..ox."})}}},
        .effect_room = {.seconds = 1.1f, .size = 0.8f, .high_cut = 5000, .level = 0.45f},
        .cursor = {0.06f,
                   -14,
                   {{Blip, "f#5", 0, 0, 0.1f, 0, 0}, {Blip, "c#6", 0.014f, -3, 0.1f, 0, 0}}},
        .launch = {1.2f,
                   -8,
                   {{SynthPluck, "f#4", 0.00f, -4, 0.2f, -0.4f},
                    {SynthPluck, "a4", 0.07f, -3, 0.2f, 0.4f},
                    {SynthPluck, "c#5", 0.14f, -3, 0.2f, -0.3f},
                    {SynthPluck, "e5", 0.21f, -2, 0.2f, 0.3f},
                    {SynthPluck, "g#5", 0.28f, -2, 0.2f, -0.2f, 0.5f},
                    {SynthPluck, "c#6", 0.38f, 0, 0.2f, 0.0f, 0.7f},
                    {SubBass, "f#2", 0.00f, -9, 0.4f}}},
        .open = {0.28f,
                 -8.5f,
                 {{Blip, "c#5", 0, -2}, {Blip, "f#5", 0.05f, 0}, {Blip, "c#6", 0.1f, -5}}},
        .back = {0.28f,
                 -9,
                 {{Blip, "c#6", 0, -5}, {Blip, "f#5", 0.05f, 0}, {Blip, "c#5", 0.1f, -1}}},
        .scroll = {0.16f, -13.5f, {{Swish, "e6", 0, 0, 0.15f}, {Blip, "f#5", 0.02f, -12}}},
        .welcome = {2.0f,
                    -9,
                    {{SubBass, "f#2", 0.00f, -10, 0.8f},
                     {SynthPluck, "a4", 0.00f, -2, 0.2f, -0.3f, 0.5f},
                     {SynthPluck, "e5", 0.14f, -2, 0.2f, 0.3f, 0.5f},
                     {SynthPluck, "c#5", 0.41f, -2, 0.2f, -0.2f, 0.6f},
                     {SynthPluck, "g#5", 0.55f, 0, 0.2f, 0.2f, 0.7f},
                     {AirPad, "c#4", 0.0f, -10, 0.1f}}},
    };
}

/// C minor in a machine hall: a deep pad, a slow soft beat and metal that rings far away.
Style Metalheart() {
    const Harmony harmony{4,
                          {{8, "eb3 g3 bb3 d4", "c2"},
                           {8, "eb3 g3 bb3 c4", "ab2"},
                           {8, "eb3 ab3 c4 g4", "f2"},
                           {8, "d3 f3 bb3 d4", "g2"},
                           {8, "eb3 g3 bb3 d4", "c2"},
                           {8, "d3 g3 bb3 f4", "eb2"},
                           {8, "c3 g3 c4 eb4", "ab2"},
                           {8, "d3 f3 bb3 c4", "bb2"},
                           {8, "eb3 ab3 c4 g4", "f2"},
                           {8, "d3 g3 c4 f4", "g2"}}};
    const Harmony hum{4, {{40, "c2 c3", "c2"}, {40, "c2 c3", "c2"}}};
    const Notes bells = Melody(
        harmony,
        {". . . . g4 . . .",   ". . . d5 . . . .",  ". . c5 . . . g4 .",  ". . . . . . . .",
         ". . . . eb5 . . c5", ". . . . . . . .",   ". . bb4 . . f5 . .", ". . . d5 . . . .",
         ". . . . c5 . . .",   ". . g4 . . . . .",  ". . . . bb4 . . .",  ". . . f5 . . . .",
         ". . eb5 . . . c5 .", ". . . . . . . .",   ". . . f5 . . d5 .",  ". . . . . . . .",
         ". . c5 . . . . g5",  ". . . . . eb5 . .", ". . d5 . . . . .",   ". . . . g4 . . ."});
    return {
        .piece = {.tempo = 76,
                  .beats = harmony.beats,
                  .swing = 0.03f,
                  .swing_step = 0.25f,
                  .room = {.seconds = 4.2f,
                           .size = 1.4f,
                           .high_cut = 2800,
                           .level = 0.5f,
                           .delay = 0.03f},
                  .high_cut = 6500,
                  .wobble = 0,
                  .ambience = nullptr,
                  .parts = {{.instrument = DarkPad,
                             .level = -27,
                             .send = 0.4f,
                             .strands = 3,
                             .detune = 8,
                             .notes = Held(harmony)},
                            {.instrument = DarkPad,
                             .level = -24,
                             .send = 0.2f,
                             .strands = 2,
                             .detune = 3,
                             .swells = 5,
                             .notes = Held(hum)},
                            {.instrument = MetalBell,
                             .level = -8,
                             .send = 0.9f,
                             .spread = 0.4f,
                             .echo = 0.35f,
                             .echo_beats = 0.75f,
                             .notes = bells},
                            {.instrument = SubBass,
                             .level = -15,
                             .send = 0.02f,
                             .notes = Figure(harmony, {"0 - - - - . . 0,", "0 - - . . 0, - .",
                                                       "0 - - - . . . .", "0 - - . 0, - - ."})},
                            {.instrument = HeavyKick,
                             .level = -7,
                             .send = 0.08f,
                             .notes = Beat(harmony, 2, 20,
                                           {"x.........x.....", "x......o........",
                                            "x.........x..o..", "x......o..o....."})},
                            {.instrument = Snare,
                             .level = -10,
                             .send = 0.7f,
                             .notes = Beat(
                                 harmony, 4, 19,
                                 {"........x.......", "........x.....o.", "........x......."})},
                            {.instrument = Hat,
                             .level = -25,
                             .send = 0.3f,
                             .pan = 0.3f,
                             .notes = Beat(
                                 harmony, 4, 18,
                                 {"x...x.o.x...x...", "x...x...x..ox...", "x.o.x...x...x.o."})}}},
        .effect_room = {.seconds = 2.0f, .size = 1.3f, .high_cut = 3200, .level = 0.55f},
        .cursor = {0.06f, -14, {{MetalBell, "g5", 0, 0, 0.1f, 0, 0}}},
        .launch = {1.4f,
                   -8,
                   {{HeavyKick, "c4", 0.00f, -5},
                    {MetalBell, "c4", 0.00f, -3, 0.2f, -0.3f},
                    {MetalBell, "g4", 0.12f, -3, 0.2f, 0.3f},
                    {MetalBell, "bb4", 0.24f, -3, 0.2f, -0.2f},
                    {MetalBell, "d5", 0.36f, -1, 0.2f, 0.2f, 0.6f},
                    {MetalBell, "g5", 0.50f, -1, 0.2f, 0.0f, 0.8f}}},
        .open = {0.40f, -11, {{MetalBell, "g4", 0, -2}, {MetalBell, "c5", 0.09f, 0}}},
        .back = {0.40f, -11.5f, {{MetalBell, "c5", 0, -1}, {MetalBell, "g4", 0.09f, 0}}},
        .scroll = {0.24f, -13.5f, {{Swish, "g5", 0, 0, 0.23f}, {Hat, "c5", 0.02f, -10}}},
        .welcome = {2.5f,
                    -9,
                    {{SubBass, "c2", 0.00f, -9, 1.0f},
                     {MetalBell, "g4", 0.05f, -2, 0.2f, -0.3f, 0.6f},
                     {MetalBell, "d5", 0.52f, -2, 0.2f, 0.3f, 0.7f},
                     {MetalBell, "c5", 1.00f, -3, 0.2f, 0.0f, 0.8f}}},
    };
}

Style StyleOf(SoundStyle style) {
    switch (style) {
    case SoundStyle::Soft:
        return Soft();
    case SoundStyle::Aero:
        return Aero();
    case SoundStyle::Vaporwave:
        return Vaporwave();
    case SoundStyle::Wood:
        return Wood();
    case SoundStyle::Stone:
        return Stone();
    case SoundStyle::Cybercore:
        return Cybercore();
    case SoundStyle::Metalheart:
        return Metalheart();
    }
    return Soft();
}

} // Anonymous namespace

SoundBank MakeSounds(SoundStyle style, int key) {
    key = std::clamp(key, -6, 6);
    const Style score = StyleOf(style);
    SoundBank bank;
    const auto add = [&](Effect effect, const EffectScore& what, float volume) {
        const auto index = static_cast<std::size_t>(effect);
        bank.effects[index] = MakeEffect(what, score.effect_room, key);
        bank.effect_volumes[index] = volume;
    };
    add(Effect::Cursor, score.cursor, 0.7f);
    add(Effect::Launch, score.launch, 1.0f);
    add(Effect::Open, score.open, 0.85f);
    add(Effect::Back, score.back, 0.85f);
    add(Effect::Scroll, score.scroll, 0.7f);
    add(Effect::Welcome, score.welcome, 0.9f);
    bank.music = MakeMusic(score.piece, key);
    bank.music_volume = 1.0f;
    return bank;
}

} // namespace Fusion::Launcher
