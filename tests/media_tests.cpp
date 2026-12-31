// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/media.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main() {
    namespace fs=std::filesystem;
    auto folder=fs::temp_directory_path()/("aw-media-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    struct Cleanup {fs::path dir; ~Cleanup(){std::error_code ec;fs::remove_all(dir,ec);}} cleanup{folder};
    try {
        auto require=[](bool ok){if(!ok) throw std::runtime_error("media invariant failed");};
        auto old=folder/"missing.wav", replacement=folder/"new.wav";
        // The model receives a decoder-verified duration; this fixture tests only references.
        std::ofstream(replacement).put('x');
        aw::Project p;
        auto clip=p.addAudio(p.addTrack("Audio"),"Clip",old,0,2);
        p.addPad("Pad",old,1);
        auto refs=aw::ProjectMedia::list(p);
        require(refs.size()==1 && refs[0].clips==1 && refs[0].pads==1 && !refs[0].available && refs[0].requiredSeconds==2);
        bool rejected=false;
        try { aw::ProjectMedia::relink(p,old,replacement,1.5); } catch(const std::invalid_argument&) { rejected=true; }
        require(rejected && p.clipInfo(clip).source==old && p.pads()[0].source==old);
        require(aw::ProjectMedia::relink(p,old,replacement,2)==2);
        refs=aw::ProjectMedia::list(p);
        require(refs.size()==1 && refs[0].available && refs[0].source==replacement);
        require(p.clipInfo(clip).source==replacement && p.pads()[0].source==replacement);
        std::cout<<"Media references passed\n";
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
