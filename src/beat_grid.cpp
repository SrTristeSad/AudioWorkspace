// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/beat_grid.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace aw {
double quantizedLaunchTime(double seconds, double bpm, Quantization q) {
    if (!std::isfinite(seconds) || seconds < 0 || !std::isfinite(bpm) || bpm < 20 || bpm > 400)
        throw std::invalid_argument("invalid beat grid");
    if (q == Quantization::off) return seconds;
    double beats{};
    switch (q) {
        case Quantization::bar: beats=4; break;
        case Quantization::quarter: beats=1; break;
        case Quantization::eighth: beats=.5; break;
        case Quantization::sixteenth: beats=.25; break;
        default: throw std::invalid_argument("invalid quantization division");
    }
    const auto step=60.0/bpm*beats;
    const auto index=seconds/step;
    // Preserve an already aligned boundary despite floating point rounding.
    const auto target=std::ceil(index-1e-10)*step;
    return std::max(seconds,target);
}
}
