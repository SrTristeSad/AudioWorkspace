// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/project_store.hpp"
#include "aw/project_history.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace aw;
namespace fs=std::filesystem;
void check(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }
int main() {
    try {
        const auto root=fs::temp_directory_path()/("aw-store-"+std::to_string(ProjectAutosave::Clock::now().time_since_epoch().count()));
        fs::create_directories(root);
        struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{root};
        const auto file=root/"project.awproj";
        auto audio=root/fs::path(u8"áudio.wav");
        Project p;
        auto pad=p.addPad("Pad",audio,2,PadMode::loop);
        p.configurePad(pad,.7,PadMode::loop,0x123456);
        auto base=p.importBacking(audio,10);
        auto c=p.tracks()[1].clips.front().id;
        p.setBpm(96); p.setMasterGain(.8); p.setTrackGain(base,.6); p.muteTrack(base,true);
        p.trimClip(c,1,9); p.setClipSpeed(c,2,true); p.setClipFades(c,.1,.2); p.setClipPan(c,-.5);
        p.addTrackEffect(base,Equalizer{}); p.addTrackEffect(base,Compressor{});
        p.addTrackEffect(base,Reverb{}); p.addTrackEffect(base,Delay{500,-15,.2f},false); p.addTrackEffect(base,Pitch{-3});
        ProjectHistory history(p,2);
        auto before=p.snapshot();
        history.begin(); p.setTrackGain(base,.9); p.setClipGain(c,.5); check(history.commit(),"commit failed");
        auto after=p.snapshot();
        check(history.undo() && p.snapshot()==before,"undo failed");
        check(history.redo() && p.snapshot()==after,"redo failed");
        history.begin(); p.eraseClip(c); history.cancel(); check(p.snapshot()==after,"cancel failed");
        history.begin(); check(!history.commit(),"no-op transaction recorded");
        check(history.undo(),"undo after no-op failed");
        history.begin(); p.setBpm(120); history.commit(); check(!history.canRedo(),"redo branch not cleared");
        history.begin(); p.beginPerformance(0); auto recorded=*p.triggerPad(pad,0); p.finishPerformance(3); history.commit();
        auto recording=p.snapshot();
        check(history.undo() && p.tracks()[0].clips.empty(),"recording undo failed");
        check(history.redo() && p.snapshot()==recording,"recording redo failed");
        ProjectStore::save(p,file);
        auto loaded=ProjectStore::load(file);
        check(loaded.snapshot()==p.snapshot(),"full project round-trip mismatch");
        auto created=loaded.addTrack("next");
        check(created==p.snapshot().nextId,"next stable ID wrong");
        ProjectAutosave service(file,std::chrono::seconds(1));
        auto now=ProjectAutosave::Clock::now();
        check(service.tick(p,now),"initial autosave missing");
        p.setClipGain(c,.25);
        check(!service.tick(p,now+std::chrono::milliseconds(500)),"interval not respected");
        check(service.tick(p,now+std::chrono::seconds(2)),"modified autosave missing");
        check(ProjectStore::recover(file).snapshot()==p.snapshot(),"recovered project mismatch");
        check(ProjectStore::load(file).snapshot()==recording,"manual save overwritten");
        p.beginPerformance(4); auto active=*p.triggerPad(pad,4);
        check(service.tick(p,now+std::chrono::seconds(4),6.5),"recording autosave missing");
        auto recovery=ProjectStore::recover(file);
        check(p.recording() && !recovery.recording() && std::abs(recovery.clipInfo(active).duration-2.5)<1e-9,
              "active recording recovery incorrect");
        p.finishPerformance(7);
        ProjectStore::save(p,file);
        check(!ProjectStore::hasRecovery(file),"manual save did not clear recovery");
        // Invalid restore leaves current model untouched.
        auto intact=p.snapshot(), bad=intact; bad.tracks[1].id=bad.tracks[0].id;
        bool rejected=false; try {p.restore(bad);} catch(const std::invalid_argument&) {rejected=true;}
        check(rejected && p.snapshot()==intact,"invalid restore changed project");
        // Corrupted file must fail before it can replace the current document.
        {std::fstream f(file,std::ios::in|std::ios::out|std::ios::binary);f.seekp(16);f.put('X');}
        rejected=false; try {(void)ProjectStore::load(file);} catch(const std::exception&){rejected=true;}
        check(rejected,"checksum corruption accepted");
        // File names cannot accidentally overwrite original sound files.
        rejected=false; try {ProjectStore::save(p,audio);} catch(const std::exception&){rejected=true;}
        check(rejected && !fs::exists(audio),"source path overwritten");
        std::cout<<"Project history, save and recovery tests passed\n";return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
