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
#include <iterator>
#include <string>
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
    // Check quantized launch against real hosted output and the recorded clip.
    aw::Project quantized;
    auto shot = quantized.addPad("Shot",wav,.1,aw::PadMode::oneShot);
    auto loop = quantized.addPad("Loop",wav,.1,aw::PadMode::loop);
    session.preparePerformance(quantized,folder/"quantized.tracktionedit");
    session.setTempo(quantized,100);
    require(quantized.bpm()==100,"BPM not updated in project");
    session.setQuantization(aw::Quantization::quarter);
    session.beginPerformance(quantized);
    require(pump(20)<.001f,"unexpected playback before pad press");
    require(!session.pressPad(quantized,shot).has_value(),"quantized pad recorded before grid");
    require(session.pendingPadCount()==1,"launch not queued");
    session.pressPad(quantized,loop);
    session.pressPad(quantized,loop);
    require(session.pendingPadCount()==1,"opposite loop toggles did not cancel");
    require(pump(20)<.001f,"quantized pad launched too early");
    require(pump(100)>.005f,"quantized pad failed to reach output");
    require(session.pendingPadCount()==0,"dispatched launch still queued");
    const auto& clips = quantized.tracks().front().clips;
    require(clips.size()==1 && std::abs(clips.front().start-.6)<1e-6,
            "recorded pad not aligned to 100 BPM quarter grid");
    session.pressPad(quantized,shot);
    require(session.pendingPadCount()==1,"second quantized press not queued");
    session.finishPerformance(quantized);
    require(session.pendingPadCount()==0 && clips.size()==1,
            "stopping created a clip for a canceled launch");

    // Native Tracktion click track: audible during playback, silent when off.
    aw::Project click;
    click.addTrack("Empty");
    session.loadProject(click,folder/"click.tracktionedit");
    session.setMetronome(true,1.f);
    session.play();
    require(pump(220)>.01f,"native metronome did not reach output");
    session.setMetronome(false);
    pump(40);
    require(pump(150)<.001f,"metronome did not switch off");
    session.stop();
    // Real signal through native track effects, independent of other tracks.
    aw::Project fx;
    auto loopPad=fx.addPad("Compressor test",wav,.1,aw::PadMode::loop);
    auto fxTrack=fx.pads().front().track;
    aw::Compressor compressor{0,3,10,100,6};
    auto comp=fx.addTrackEffect(fxTrack,compressor,false);
    session.preparePerformance(fx,folder/"effects.tracktionedit");
    session.setQuantization(aw::Quantization::off);
    session.pressPad(fx,loopPad);
    pump(12);
    const auto dry=pump(16);
    require(dry>.005f,"effect test dry signal missing");
    session.setTrackEffect(fx,fxTrack,comp,compressor,true);
    pump(12);
    require(pump(16)>dry*1.5f,"native compressor makeup gain not audible");
    session.setTrackEffect(fx,fxTrack,comp,compressor,false);
    pump(12);
    require(std::abs(pump(16)-dry)<dry*.15f,"effect bypass did not restore dry signal");
    session.stop();

    aw::Project echo;
    auto echoPad=echo.addPad("Echo test",wav,.1);
    auto echoTrack=echo.pads().front().track;
    auto delay=echo.addTrackEffect(echoTrack,aw::Delay{250,-30,1});
    session.preparePerformance(echo,folder/"echo.tracktionedit");
    session.pressPad(echo,echoPad);
    require(pump(20)<.001f,"wet-only delay leaked dry signal");
    require(pump(70)>.005f,"native delay did not produce an echo");
    bool rejected=false;
    try { session.setTrackEffect(echo,echoTrack,delay,aw::Delay{500,-30,1},true); }
    catch(const std::logic_error&) { rejected=true; }
    require(rejected,"delay time change must rebuild safely");
    session.stop();

    // Load all five actual plugins into a Studio edit and save native states.
    aw::Project native;
    auto tid=native.importBacking(wav,.1);
    native.addTrackEffect(tid,aw::Equalizer{});
    native.addTrackEffect(tid,aw::Compressor{});
    native.addTrackEffect(tid,aw::Reverb{});
    native.addTrackEffect(tid,aw::Delay{});
    native.addTrackEffect(tid,aw::Pitch{3},false);
    auto effectFile=folder/"native-effects.tracktionedit";
    session.loadProject(native,effectFile);
    require(session.save(effectFile),"effect chain save failed");
    require(std::filesystem::file_size(effectFile)>0,"effect edit file empty");
    std::ifstream saved(effectFile,std::ios::binary);
    std::string xml((std::istreambuf_iterator<char>(saved)),{});
    std::size_t offset=0;
    for (auto type:{"4bandEq","compressor","reverb","delay","pitchShifter"}) {
        auto found=xml.find(std::string("type=\"")+type+"\"",offset);
        require(found!=std::string::npos,"native effect missing or out of order in saved edit");
        offset=found+1;
    }
    // Native clip mapping: unequal source/timeline units, fades and split loop phase.
    aw::Project edits;
    auto edTrack=edits.addTrack("Trimmed");
    auto edClip=edits.addAudio(edTrack,"Source",wav,0,.1);
    edits.trimClip(edClip,.02,.08);
    edits.setClipFades(edClip,.005,.01);
    edits.setClipPan(edClip,-.25);
    edits.setClipSpeed(edClip,2,true);
    auto edRight=edits.splitClip(edClip,.035);
    edits.moveClipToTrack(edRight,edits.addTrack("Moved"),.12);
    auto lp=edits.addPad("Loop",wav,.1,aw::PadMode::loop);
    edits.beginPerformance(.2);
    auto lc=*edits.triggerPad(lp,.2);
    edits.triggerPad(lp,3.2);
    edits.finishPerformance(3.2);
    edits.setClipSpeed(lc,.5,false);
    auto lr=edits.splitClip(lc,.47);
    require(std::abs(edits.clipInfo(lr).sourceOffset-.035)<1e-8,"loop source phase calculation");
    auto timelineFile=folder/"timeline.tracktionedit";
    session.loadProject(edits,timelineFile); // validates actual engine geometry for every clip
    require(session.save(timelineFile),"edited timeline save failed");
    session.seek(.5);
    session.play();
    float audible=0;
    for(int attempt=0;attempt<15 && audible<.005f;++attempt) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        audible=std::max(audible,pump(20));
    }
    require(audible>.005f,"edited loop playback did not reach output");
    session.stop();
    // Recovery timer uses the message thread and saves the editable model,
    // independent of the generated Tracktion edit file.
    const auto projectFile=folder/"timeline.awproj";
    aw::ProjectStore::save(edits,projectFile);
    session.enableAutosave(edits,projectFile,std::chrono::seconds(1));
    require(aw::ProjectStore::hasRecovery(projectFile),"initial recovery missing");
    edits.setClipGain(edClip,.42);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(2300);
    require(session.autosaveError().empty(),"automatic recovery failed");
    require(std::abs(aw::ProjectStore::recover(projectFile).clipInfo(edClip).gain-.42)<1e-9,
            "automatic recovery did not store change");
    require(std::abs(aw::ProjectStore::load(projectFile).clipInfo(edClip).gain-.42)>.01,
            "automatic recovery overwrote manual save");
    session.disableAutosave();
    const auto sourceInfo=session.inspectAudio(wav);
    require(sourceInfo.channels==1 && sourceInfo.sampleRate==48000 && std::abs(sourceInfo.seconds-.1)<1e-6,"source info incorrect");
    const auto peaks=session.waveform(wav,10);
    require(peaks.peaks.size()==10,"waveform bin count incorrect");
    for(const auto& peak:peaks.peaks)
        require(std::abs(peak.minimum-.125f)<1e-5 && std::abs(peak.maximum-.125f)<1e-5,"waveform peak incorrect");
    aw::Project mix;
    const auto mixTrack=mix.addTrack("Export");
    const auto mixClip=session.importAudio(mix,mixTrack,wav);
    session.importPad(mix,wav);
    const auto moved=folder/"moved.wav";
    fs::copy_file(wav,moved);
    require(session.relinkMedia(mix,wav,moved)==2,"media relink count mismatch");
    require(mix.clipInfo(mixClip).source==moved,"clip not relinked");
    session.loadProject(mix,folder/"mix.tracktionedit");
    session.setMetronome(false);
    aw::ExportOptions opts; opts.bitDepth=16;
    const auto output=folder/"mix.wav";
    session.exportAudio(output,opts);
    const auto rendered=session.inspectAudio(output);
    require(rendered.channels==2 && rendered.bitDepth==16 && rendered.sampleRate==48000
        && std::abs(rendered.seconds-.1)<.015,"rendered WAV metadata incorrect");
    const auto wave=session.waveform(output,10);
    require(std::any_of(wave.peaks.begin(),wave.peaks.end(),[](auto v){return std::abs(v.maximum)>.005f;}),
        "rendered WAV silent");
    bool overwriteRejected=false;
    try { session.exportAudio(output,opts); } catch(const std::exception&) { overwriteRejected=true; }
    require(overwriteRejected,"existing export overwritten");
    opts.format=aw::ExportFormat::flac; opts.bitDepth=24; opts.mono=true; opts.tailSeconds=.1;
    const auto flac=folder/"mix.flac";
    session.exportAudio(flac,opts);
    const auto compact=session.inspectAudio(flac);
    require(compact.channels==1 && compact.sampleRate==48000 && compact.bitDepth==24
        && std::abs(compact.seconds-.2)<.015,"rendered FLAC metadata incorrect");
    std::cout << "Hosted live pad playback, recording, quantization, metronome, track effects, timeline edits, recovery, media and export passed\n";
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
