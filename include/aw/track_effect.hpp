// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <variant>

namespace aw {
struct EqBand { float frequency, gainDb{}, q{.707f}; };
struct Equalizer {
    std::array<EqBand,4> bands{{{100},{500},{2000},{8000}}};
};
struct Compressor {
    float thresholdDb{-18}, ratio{3}, attackMs{10}, releaseMs{100}, makeupDb{};
};
struct Reverb { float room{.35f}, damping{.5f}, mix{.25f}, width{1}; };
struct Delay { int milliseconds{250}; float feedbackDb{-12}, mix{.3f}; };
struct Pitch { float semitones{}; };
using EffectSettings = std::variant<Equalizer,Compressor,Reverb,Delay,Pitch>;
struct TrackEffect {
    std::uint64_t id{};
    EffectSettings settings;
    bool enabled{true};
};
// Reject unsupported settings rather than silently clamping.
void validateEffect(const EffectSettings&);
}
