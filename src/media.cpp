// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/media.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
namespace aw {
namespace fs=std::filesystem;
namespace {
fs::path key(const fs::path& p) {
    if(p.empty()) throw std::invalid_argument("empty media path");
    return fs::absolute(p).lexically_normal();
}
}
std::vector<MediaReference> ProjectMedia::list(const Project& p) {
    std::map<fs::path,MediaReference> refs;
    auto get=[&](const fs::path& path)->MediaReference& {
        auto name=key(path);
        auto& r=refs[name]; r.source=name;
        return r;
    };
    for(const auto& t:p.tracks()) for(const auto& c:t.clips) {
        auto& r=get(c.source); ++r.clips;
        r.requiredSeconds=std::max(r.requiredSeconds,c.sourceDuration);
    }
    for(const auto& pad:p.pads()) {
        auto& r=get(pad.source); ++r.pads; r.requiredSeconds=std::max(r.requiredSeconds,pad.duration);
    }
    std::vector<MediaReference> result;
    for(auto& [path,r]:refs) {
        std::error_code ec; r.available=fs::is_regular_file(path,ec) && !ec;
        result.push_back(std::move(r));
    }
    return result;
}
std::size_t ProjectMedia::relink(Project& project,const fs::path& oldSource,
                                const fs::path& replacement,double duration) {
    if(project.recording()) throw std::logic_error("finish recording before relinking media");
    if(!std::isfinite(duration) || duration<=0) throw std::invalid_argument("invalid replacement duration");
    auto old=key(oldSource),next=key(replacement);
    if(!fs::is_regular_file(next)) throw std::runtime_error("replacement file missing");
    auto state=project.snapshot(); std::size_t count=0;
    for(auto& t:state.tracks) for(auto& c:t.clips) if(key(c.source)==old) {
        if(c.sourceDuration>duration+1e-9) throw std::invalid_argument("replacement shorter than clip source");
        c.source=next; ++count;
    }
    for(auto& pad:state.pads) if(key(pad.source)==old) {
        if(pad.duration>duration+1e-9) throw std::invalid_argument("replacement shorter than pad sample");
        pad.source=next; ++count;
    }
    if(count==0) throw std::out_of_range("source not referenced by project");
    project.restore(std::move(state)); return count;
}
}
