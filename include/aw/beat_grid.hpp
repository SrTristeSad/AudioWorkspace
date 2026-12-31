// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
namespace aw {
enum class Quantization { off, bar, quarter, eighth, sixteenth };
// Constant tempo, 4/4, zero-based project timeline.
double quantizedLaunchTime(double seconds, double bpm, Quantization division);
}
