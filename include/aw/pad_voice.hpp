// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include <array>
#include <atomic>
#include <cstddef>

namespace aw {
// One predecoded stereo sample; single control-thread producer, single
// audio-thread consumer. The render path never allocates or locks.
class PadVoicePlayer {
public:
    PadVoicePlayer(std::vector<float> left, std::vector<float> right, double sourceRate);
    void prepare(double outputRate) noexcept;
    bool press(PadMode mode, float gain) noexcept;
    bool release() noexcept;
    bool stop() noexcept;
    void render(float* left, float* right, int frames) noexcept;
private:
    enum class Action { press, release, stop };
    struct Command { Action action{}; PadMode mode{}; float gain{}; };
    struct Voice { double cursor{}; float gain{}; PadMode mode{}; bool active{}; };
    bool enqueue(Command) noexcept;
    void apply(Command) noexcept;
    static constexpr unsigned queueSize = 256;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<Command, queueSize> queue_{};
    std::atomic<unsigned> write_{0}, read_{0};
    std::array<Voice, 16> voices_{};
    unsigned nextVoice_{};
    bool holdPressed_{};
    std::vector<float> left_, right_;
    double sourceRate_, step_{1};
};
}
