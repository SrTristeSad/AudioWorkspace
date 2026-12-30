// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/pad_voice.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace aw {
PadVoicePlayer::PadVoicePlayer(std::vector<float> left, std::vector<float> right, double rate)
    : left_(std::move(left)), right_(std::move(right)), sourceRate_(rate) {
    if (left_.empty() || (!right_.empty() && right_.size() != left_.size())
        || !std::isfinite(rate) || rate <= 0)
        throw std::invalid_argument("invalid pad sample");
}
void PadVoicePlayer::prepare(double rate) noexcept {
    if (std::isfinite(rate) && rate > 0) step_ = sourceRate_ / rate;
}
bool PadVoicePlayer::enqueue(Command cmd) noexcept {
    auto w = write_.load(std::memory_order_relaxed);
    auto r = read_.load(std::memory_order_acquire);
    // Reserve room for releases and stops even after a burst of presses.
    const unsigned used = (w + queueSize - r) % queueSize;
    if (used >= queueSize - (cmd.action == Action::press ? 8u : 1u)) return false;
    queue_[w] = cmd;
    write_.store((w + 1) % queueSize, std::memory_order_release);
    return true;
}
bool PadVoicePlayer::press(PadMode mode, float gain) noexcept {
    return std::isfinite(gain) && gain >= 0 && gain <= 1.5f
        && enqueue({Action::press, mode, gain});
}
bool PadVoicePlayer::release() noexcept { return enqueue({Action::release}); }
bool PadVoicePlayer::stop() noexcept { return enqueue({Action::stop}); }
void PadVoicePlayer::apply(Command cmd) noexcept {
    if (cmd.action != Action::press) {
        holdPressed_ = false;
        for (auto& v : voices_)
            if (cmd.action == Action::stop || v.mode == PadMode::hold) v.active = false;
        return;
    }
    if (cmd.mode == PadMode::hold) {
        if (holdPressed_) return;
        holdPressed_ = true;
    }
    if (cmd.mode != PadMode::oneShot) {
        for (auto& v : voices_) {
            if (v.active && v.mode == cmd.mode) {
                if (cmd.mode == PadMode::loop) v.active = false;
                return;
            }
        }
    }
    auto it = std::find_if(voices_.begin(), voices_.end(), [](auto& v) { return !v.active; });
    if (it == voices_.end()) it = voices_.begin() + (nextVoice_++ % voices_.size());
    *it = {0, cmd.gain, cmd.mode, true};
}
void PadVoicePlayer::render(float* left, float* right, int frames) noexcept {
    auto r = read_.load(std::memory_order_relaxed);
    const auto w = write_.load(std::memory_order_acquire);
    while (r != w) {
        apply(queue_[r]);
        r = (r + 1) % queueSize;
    }
    read_.store(r, std::memory_order_release);
    if (!left || frames <= 0) return;
    const auto size = left_.size();
    for (auto& v : voices_) {
        if (!v.active) continue;
        for (int i = 0; i < frames && v.active; ++i) {
            auto a = static_cast<std::size_t>(v.cursor);
            auto b = a + 1 < size ? a + 1 : (v.mode == PadMode::loop ? 0 : a);
            auto f = static_cast<float>(v.cursor - a);
            auto interpolate = [&](const std::vector<float>& s) { return (s[a] + (s[b] - s[a])*f)*v.gain; };
            left[i] += interpolate(left_);
            if (right) right[i] += interpolate(right_.empty() ? left_ : right_);
            v.cursor += step_;
            if (v.cursor >= static_cast<double>(size)) {
                if (v.mode == PadMode::loop) v.cursor = std::fmod(v.cursor, static_cast<double>(size));
                else v.active = false;
            }
        }
    }
}
}
