// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/project.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
    using namespace aw;
    try {
        Project p;
        auto base = p.importBacking("base.wav", 20);
        auto kick = p.addPad("Kick", "kick.wav", .5);
        auto bass = p.addPad("Bass", "bass.wav", 2, PadMode::loop);
        auto hold = p.addPad("Vocal", "voice.wav", 4, PadMode::hold);
        for (int i = 0; i < 100; ++i) p.addPad("Pad", "sample.wav", 1);
        check(p.pads().size() == 103, "unbounded pad model");
        check(p.tracks().size() == 104, "separate pad tracks plus base");
        check(!p.triggerPad(kick, 0), "idle taps must not record");
        p.configurePad(kick, .8, PadMode::oneShot, 0x123456);
        p.beginPerformance(0);
        auto a = *p.triggerPad(kick, .5);
        auto b = *p.triggerPad(bass, 1);
        auto c = *p.triggerPad(hold, 1.5);
        p.releasePad(hold, 2.25);
        p.triggerPad(bass, 5.25);
        p.finishPerformance(6);
        check(!p.recording(), "finish recording");
        check(p.tracks()[0].id == base && p.tracks()[0].clips.size() == 1, "base independent");
        check(p.tracks()[1].clips[0].id == a && p.tracks()[1].clips[0].gain == .8, "record gain");
        check(p.tracks()[2].clips[0].id == b && p.tracks()[2].clips[0].duration == 4.25, "loop toggle record");
        check(p.tracks()[3].clips[0].id == c && p.tracks()[3].clips[0].duration == .75, "hold release record");
        p.setTrackGain(base, .7); p.muteTrack(base, true); p.setClipGain(a, .6);
        p.moveClip(a, 7);
        auto duplicate = p.duplicateClip(a);
        auto right = p.splitClip(duplicate, 7.75);
        check(p.tracks()[1].clips.size() == 3, "split and duplicate");
        check(std::abs(p.tracks()[1].clips.back().sourceOffset - .25) < 1e-9, "split source offset");
        p.eraseClip(right);
        p.eraseTrack(p.tracks()[3].id);
        check(p.pads().size() == 102, "delete pad track");
        p.setBpm(90); p.setMasterGain(.9);
        bool rejected = false;
        try { p.setMasterGain(2); } catch(const std::invalid_argument&) { rejected = true; }
        check(rejected, "invalid gain rejected");
        auto eq=p.addTrackEffect(base,Equalizer{});
        auto delay=p.addTrackEffect(base,Delay{});
        auto comp=p.addTrackEffect(base,Compressor{});
        p.moveTrackEffect(base,comp,0);
        check(p.tracks()[0].effects[0].id==comp && p.tracks()[0].effects[1].id==eq,"effect ordering");
        p.configureTrackEffect(base,delay,Delay{500,-18,.5f},false);
        check(!p.trackEffect(base,delay).enabled && std::get<Delay>(p.trackEffect(base,delay).settings).milliseconds==500,
              "effect settings and bypass");
        p.eraseTrackEffect(base,eq);
        check(p.tracks()[0].effects.size()==2 && p.tracks()[1].effects.empty(),"effect track isolation");
        rejected=false;
        try { p.configureTrackEffect(base,delay,Pitch{},true); } catch(const std::invalid_argument&) { rejected=true; }
        check(rejected,"effect type mismatch rejected");
        rejected=false;
        try { p.addTrackEffect(base,Delay{0,-12,.5f}); } catch(const std::invalid_argument&) { rejected=true; }
        check(rejected,"invalid delay rejected");
        rejected=false;
        try { p.addTrackEffect(base,Pitch{25}); } catch(const std::invalid_argument&) { rejected=true; }
        check(rejected,"invalid pitch rejected");
        validateEffect(Reverb{});
        std::cout << "All project tests passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
