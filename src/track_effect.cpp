// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/track_effect.hpp"
#include <cmath>
#include <stdexcept>
#include <type_traits>

namespace aw {
namespace {
void range(float v,float low,float high) {
    if (!std::isfinite(v) || v<low || v>high) throw std::invalid_argument("effect parameter out of range");
}
}
void validateEffect(const EffectSettings& settings) {
    std::visit([](const auto& s) {
        using T=std::decay_t<decltype(s)>;
        if constexpr(std::is_same_v<T,Equalizer>) {
            for (const auto& b:s.bands) { range(b.frequency,20,20000); range(b.gainDb,-20,20); range(b.q,.1f,4); }
        } else if constexpr(std::is_same_v<T,Compressor>) {
            range(s.thresholdDb,-40,0); range(s.ratio,1.1f,20); range(s.attackMs,.3f,200);
            range(s.releaseMs,10,300); range(s.makeupDb,-10,24);
        } else if constexpr(std::is_same_v<T,Reverb>) {
            range(s.room,0,1); range(s.damping,0,1); range(s.mix,0,1); range(s.width,0,1);
        } else if constexpr(std::is_same_v<T,Delay>) {
            range(static_cast<float>(s.milliseconds),1,2000); range(s.feedbackDb,-30,-1); range(s.mix,0,1);
        } else if constexpr(std::is_same_v<T,Pitch>) {
            range(s.semitones,-24,24);
        }
    },settings);
}
}
