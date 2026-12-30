// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/tracktion_session.hpp"
#include <juce_events/juce_events.h>
#include <iostream>
#include <array>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <chrono>
#include <string_view>
#include <stdexcept>

namespace {
void require(bool b, const char* msg) {
    if (!b) throw std::runtime_error(msg);
}
void livePadTest() {
    // Generated test fixture: constant PCM, not music.
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() / ("aw-pad-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); } } cleanup{folder};
    const auto wav = folder / "signal.wav";
    {
        std::ofstream out(wav,std::ios::binary);
        auto le = [&](unsigned n,int bytes){ for (int i=0;i<bytes;++i) out.put(static_cast<char>((n>>(8*i))&255)); };
        constexpr unsigned frames=4800;
        out.write("RIFF",4); le(36+frames*2,4); out.write("WAVEfmt ",8);
        le(16,4); le(1,2); le(1,2); le(48000,4); le(96000,4); le(2,2); le(16,2);
        out.write("data",4); le(frames*2,4);
        for (unsigned i=0;i<frames;++i) le(4096,2);
        require(static_cast<bool>(out),"cannot write test signal");
    }
    aw::Project project;
    auto id = project.addPad("Test",wav,.1,aw::PadMode::loop);
    auto track = project.pads().front().track;
    aw::TracktionSession session(aw::TracktionSession::AudioMode::hosted);
    session.preparePerformance(project,folder/"live.tracktionedit");
    std::array<float,256> l{},r{};
    auto pump = [&](int n) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        float peak=0;
        for (int i=0;i<n;++i) {
            l.fill(0); r.fill(0);
            session.processHostedBlock(l.data(),r.data(),256);
            for (auto x:l) peak=std::max(peak,std::abs(x));
            for (auto x:r) peak=std::max(peak,std::abs(x));
        }
        return peak;
    };
    pump(4);
    require(!session.pressPad(project,id).has_value(),"preview must not record");
    require(pump(32)>.005f,"live pad did not reach hosted audio output");
    require(pump(32)>.005f,"loop did not repeat");
    session.setTrackMute(track,true); pump(8);
    require(pump(8)<.001f,"muted track is audible");
    session.setTrackMute(track,false); pump(8);
    require(pump(8)>.005f,"unmuted track did not resume");
    session.pressPad(project,id); pump(8);
    require(pump(8)<.001f,"loop did not stop");
    session.beginPerformance(project);
    require(session.pressPad(project,id).has_value(),"recorded press missing clip");
    require(pump(30)>.005f,"recorded loop not audible");
    session.pressPad(project,id);
    session.finishPerformance(project);
    require(!project.recording() && project.tracks().front().clips.size()==1,"recording model mismatch");
    require(project.tracks().front().clips.front().duration>.05,"transport clock did not advance");
    session.loadProject(project,folder/"studio.tracktionedit");
    require(session.save(folder/"studio.tracktionedit"),"studio save failed");
    std::cout << "Hosted live pad playback and recording passed\n";
}
}

int main(int argc, char** argv) {
    if (argc==2 && std::string_view(argv[1])=="--self-test") {
        try { juce::ScopedJuceInitialiser_GUI init; livePadTest(); return 0; }
        catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    }
    if (argc < 3) {
        std::cout << "Usage: aw_engine_probe input.wav output.tracktionedit\n";
        return 0;
    }
    try {
        juce::ScopedJuceInitialiser_GUI init;
        aw::TracktionSession session;
        aw::Project project;
        const auto duration = session.audioDuration(argv[1]);
        auto base = project.importBacking(argv[1], duration);
        project.setTrackGain(base, .85);
        session.loadProject(project, argv[2]);
        if (!session.save(argv[2])) throw std::runtime_error("failed to save edit");
        std::cout << "Tracktion edit saved\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
