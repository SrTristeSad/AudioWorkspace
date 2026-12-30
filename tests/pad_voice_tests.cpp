// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/pad_voice.hpp"
#include <array>
#include <cmath>
#include <stdexcept>
#include <iostream>
using namespace aw;
void check(bool b) { if (!b) throw std::runtime_error("pad voice test failed"); }
int main() {
    try {
        PadVoicePlayer p({1,2,3,4}, {4,3,2,1}, 48000);
        p.prepare(48000);
        std::array<float,8> l{},r{};
        auto block = [&] { l.fill(0); r.fill(0); p.render(l.data(),r.data(),8); };
        check(p.press(PadMode::oneShot,.5f)); block();
        check(l[0]==.5f && l[3]==2 && l[4]==0 && r[0]==2);
        check(p.press(PadMode::oneShot,.5f)); check(p.press(PadMode::oneShot,.5f));
        block(); check(l[0]==1 && l[3]==4);
        check(p.press(PadMode::loop,1)); block(); check(l[0]==1 && l[4]==1);
        check(p.release()); block(); check(l[0]==1);
        check(p.press(PadMode::loop,1)); block(); check(l[0]==0);
        check(p.press(PadMode::hold,1)); check(p.release()); block(); check(l[0]==0);
        check(p.press(PadMode::hold,1)); block(); check(l[0]==1 && l[4]==0);
        check(p.press(PadMode::hold,1)); block(); check(l[0]==0);
        check(p.release()); block();
        p.prepare(96000);
        check(p.press(PadMode::oneShot,1)); block();
        check(l[0]==1 && l[1]==1.5f && l[6]==4 && l[7]==4);
        check(p.press(PadMode::loop,1)); check(p.stop()); block(); check(l[0]==0);
        unsigned accepted=0;
        while (p.press(PadMode::oneShot,1)) ++accepted;
        check(accepted>16 && accepted<256 && p.stop());
        block(); check(l[0]==0);
        check(p.press(PadMode::oneShot,1)); block(); check(l[0]==1);
        PadVoicePlayer mono({.5f}, {}, 48000);
        check(mono.press(PadMode::loop,1)); l.fill(.25f); r.fill(.25f);
        mono.render(l.data(),r.data(),8);
        check(l[7]==.75f && r[7]==.75f);
        std::cout << "Pad voice tests passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
