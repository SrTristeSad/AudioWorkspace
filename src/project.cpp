// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/project.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <unordered_set>
#include <limits>

namespace aw {
namespace {
void require(bool ok, const char* msg) { if (!ok) throw std::invalid_argument(msg); }
void nonnegative(double v) { require(std::isfinite(v) && v >= 0, "invalid time"); }
void positive(double v) { require(std::isfinite(v) && v > 0, "invalid duration"); }
double wrapped(double offset,double cycle) {
    auto phase=std::fmod(offset,cycle);
    return phase<0 ? phase+cycle : phase;
}
void fitFades(Clip& c) {
    c.fadeIn=std::min(c.fadeIn,c.duration);
    c.fadeOut=std::min(c.fadeOut,std::max(0.0,c.duration-c.fadeIn));
}
void validGain(double v) { require(std::isfinite(v) && v >= 0 && v <= 1.5, "gain outside [0, 1.5]"); }
}
Track& Project::track(Id id) {
    for (auto& t : tracks_) if (t.id == id) return t;
    throw std::out_of_range("unknown track");
}
Pad& Project::pad(Id id) {
    for (auto& p : pads_) if (p.id == id) return p;
    throw std::out_of_range("unknown pad");
}
Track& Project::containing(Id id) {
    for (auto& t : tracks_) for (const auto& c : t.clips) if (c.id == id) return t;
    throw std::out_of_range("unknown clip");
}
Clip& Project::clip(Id id) {
    for (auto& c : containing(id).clips) if (c.id == id) return c;
    throw std::out_of_range("unknown clip");
}
ProjectState Project::snapshot() const {
    require(!recording_,"finish recording before snapshot");
    return {nextId_,bpm_,masterGain_,tracks_,pads_};
}
ProjectState Project::recoverySnapshot(double projectTime) const {
    nonnegative(projectTime);
    if (!recording_) return snapshot();
    Project copy=*this;
    copy.finishPerformance(std::max(lastTime_,projectTime));
    return copy.snapshot();
}
void Project::restore(ProjectState s) {
    require(!recording_,"finish recording before restore");
    require(std::isfinite(s.bpm) && s.bpm>=20 && s.bpm<=400,"invalid project BPM");
    validGain(s.masterGain);
    std::unordered_set<Id> ids;
    std::unordered_map<Id,const Track*> tracks;
    std::unordered_map<Id,const Pad*> pads;
    auto unique=[&](Id id) {
        require(id!=0 && id<s.nextId && ids.insert(id).second,"invalid or duplicate project ID");
    };
    require(s.nextId>0 && s.nextId<std::numeric_limits<Id>::max(),"invalid next ID");
    for (const auto& t:s.tracks) {
        unique(t.id); tracks.emplace(t.id,&t); validGain(t.gain);
        for (const auto& c:t.clips) {
            unique(c.id); require(!c.source.empty(),"missing clip source");
            nonnegative(c.start); positive(c.duration); nonnegative(c.sourceOffset); positive(c.sourceDuration);
            validGain(c.gain); nonnegative(c.fadeIn); nonnegative(c.fadeOut);
            require(std::isfinite(c.start+c.duration) && std::isfinite(c.speed)
                && c.speed>=.25 && c.speed<=4 && std::isfinite(c.pan) && c.pan>=-1 && c.pan<=1
                && c.fadeIn+c.fadeOut<=c.duration+1e-9,"invalid clip geometry");
            require(c.sourceOffset<c.sourceDuration &&
                (c.loop || c.sourceOffset+c.duration*c.speed<=c.sourceDuration+1e-8),"clip outside source");
        }
        for (const auto& e:t.effects) { unique(e.id); validateEffect(e.settings); }
    }
    for (const auto& p:s.pads) {
        unique(p.id); pads.emplace(p.id,&p); positive(p.duration); validGain(p.gain);
        require(!p.source.empty() && p.colour<=0xffffff &&
            (p.mode==PadMode::oneShot || p.mode==PadMode::loop || p.mode==PadMode::hold),"invalid pad");
        auto t=tracks.find(p.track);
        require(t!=tracks.end() && t->second->pad==p.id,"invalid pad track link");
    }
    for (const auto& t:s.tracks) if (t.pad) {
        auto p=pads.find(*t.pad);
        require(p!=pads.end() && p->second->track==t.id,"invalid track pad link");
    }
    nextId_=s.nextId; bpm_=s.bpm; masterGain_=s.masterGain;
    tracks_=std::move(s.tracks); pads_=std::move(s.pads);
    active_.clear(); lastTime_=0;
}
void Project::setBpm(double v) {
    require(std::isfinite(v) && v >= 20 && v <= 400, "BPM outside [20, 400]");
    bpm_ = v;
}
void Project::setMasterGain(double v) { validGain(v); masterGain_ = v; }
Id Project::addTrack(std::string name) {
    auto id = newId();
    tracks_.push_back({id, std::move(name), std::nullopt, 1.0, false, {}, {}});
    return id;
}
Id Project::addPad(std::string name, std::filesystem::path source, double seconds, PadMode mode) {
    positive(seconds); require(!source.empty(), "missing pad sample");
    auto id = newId();
    auto t = addTrack(name);
    track(t).pad = id;
    pads_.push_back({id, t, std::move(name), std::move(source), seconds, 1.0, mode});
    return id;
}
void Project::configurePad(Id id, double gain, PadMode mode, std::uint32_t colour) {
    validGain(gain);
    auto& p = pad(id);
    require(!active_.contains(id), "cannot change an active pad");
    p.gain = gain; p.mode = mode; p.colour = colour & 0xffffffu;
}
Id Project::addAudio(Id tid, std::string name, std::filesystem::path file, double start, double duration) {
    nonnegative(start); positive(duration); require(!file.empty(), "missing audio source");
    auto& t = track(tid);
    auto id = newId();
    t.clips.push_back({id, std::move(name), std::move(file), start, duration, 0, duration});
    return id;
}
Id Project::importBacking(std::filesystem::path file, double seconds) {
    positive(seconds); require(!file.empty(), "missing backing audio");
    auto t = addTrack("Base musical");
    addAudio(t, "Base musical", std::move(file), 0, seconds);
    return t;
}
void Project::setTrackGain(Id id, double gain) { validGain(gain); track(id).gain = gain; }
void Project::muteTrack(Id id, bool mute) { track(id).muted = mute; }
void Project::eraseTrack(Id id) {
    require(!recording_, "stop recording before deleting tracks");
    (void) track(id);
    std::erase_if(pads_, [id](auto& p) { return p.track == id; });
    std::erase_if(tracks_, [id](auto& t) { return t.id == id; });
}
Id Project::addTrackEffect(Id tid, EffectSettings settings, bool enabled) {
    require(!recording_, "finish recording before changing effect chain");
    validateEffect(settings);
    auto& t=track(tid);
    auto id=newId();
    t.effects.push_back({id,std::move(settings),enabled});
    return id;
}
const TrackEffect& Project::trackEffect(Id tid, Id eid) const {
    for (const auto& t:tracks_) if (t.id==tid)
        for (const auto& e:t.effects) if (e.id==eid) return e;
    throw std::out_of_range("unknown track effect");
}
void Project::configureTrackEffect(Id tid, Id eid, EffectSettings settings, bool enabled) {
    validateEffect(settings);
    for (auto& e:track(tid).effects) if (e.id==eid) {
        require(e.settings.index()==settings.index(),"effect type cannot change");
        e.settings=std::move(settings); e.enabled=enabled; return;
    }
    throw std::out_of_range("unknown track effect");
}
void Project::moveTrackEffect(Id tid, Id eid, std::size_t index) {
    require(!recording_, "finish recording before changing effect chain");
    auto& chain=track(tid).effects;
    require(index<chain.size(),"effect index outside chain");
    auto it=std::find_if(chain.begin(),chain.end(),[&](const auto& e){return e.id==eid;});
    if (it==chain.end()) throw std::out_of_range("unknown track effect");
    auto from=static_cast<std::size_t>(it-chain.begin());
    if (from<index) std::rotate(it,it+1,chain.begin()+index+1);
    else if (from>index) std::rotate(chain.begin()+index,it,it+1);
}
void Project::eraseTrackEffect(Id tid, Id eid) {
    require(!recording_, "finish recording before changing effect chain");
    (void)trackEffect(tid,eid);
    std::erase_if(track(tid).effects,[&](const auto& e){return e.id==eid;});
}
void Project::setClipGain(Id id, double gain) { validGain(gain); clip(id).gain = gain; }
const Clip& Project::clipInfo(Id id) const {
    for (const auto& t:tracks_) for (const auto& c:t.clips) if (c.id==id) return c;
    throw std::out_of_range("unknown clip");
}
void Project::setClipPan(Id id,double pan) {
    require(std::isfinite(pan) && pan>=-1 && pan<=1,"pan outside [-1, 1]");
    clip(id).pan=std::abs(static_cast<float>(pan))<.01 ? 0.0 : pan;
}
void Project::setClipFades(Id id,double in,double out) {
    require(!recording_,"stop recording before editing clips");
    nonnegative(in); nonnegative(out);
    auto& c=clip(id);
    require(in+out<=c.duration+1e-9,"fades overlap or exceed clip");
    c.fadeIn=in; c.fadeOut=out; fitFades(c);
}
void Project::trimClip(Id id,double start,double end) {
    require(!recording_,"stop recording before editing clips");
    nonnegative(start); nonnegative(end); positive(end-start);
    auto& original=clip(id);
    auto c=original;
    double nextOffset=c.sourceOffset+(start-c.start)*c.speed;
    double nextDuration=end-start;
    require(std::isfinite(nextOffset),"invalid source offset");
    if (c.loop) nextOffset=wrapped(nextOffset,c.sourceDuration);
    else {
        require(nextOffset>=-1e-9 && nextOffset+nextDuration*c.speed<=c.sourceDuration+1e-9,
                "clip trim outside available source");
        nextOffset=std::max(0.0,nextOffset);
    }
    // Keep only surviving portions of the original edge fades.
    c.fadeIn=std::max(0.0,c.fadeIn-std::max(0.0,start-c.start));
    c.fadeOut=std::max(0.0,c.fadeOut-std::max(0.0,c.start+c.duration-end));
    c.start=start; c.duration=nextDuration; c.sourceOffset=nextOffset;
    fitFades(c);
    original=std::move(c);
}
void Project::setClipSpeed(Id id,double speed,bool preservePitch) {
    require(!recording_,"stop recording before editing clips");
    require(std::isfinite(speed) && speed>=.25 && speed<=4,"speed outside [0.25, 4]");
    auto& c=clip(id);
    const auto scale=c.speed/speed;
    positive(c.duration*scale);
    require(std::isfinite(c.start+c.duration*scale),"clip end outside timeline");
    c.duration*=scale; c.fadeIn*=scale; c.fadeOut*=scale;
    c.speed=speed; c.preservePitch=preservePitch;
}
void Project::moveClipToTrack(Id id,Id destination,double start) {
    require(!recording_,"stop recording before editing clips");
    nonnegative(start);
    auto& origin=containing(id);
    auto& target=track(destination);
    if (&origin==&target) { moveClip(id,start); return; }
    auto c=clip(id);
    require(std::isfinite(start+c.duration),"invalid clip end");
    c.start=start;
    target.clips.push_back(std::move(c));
    std::erase_if(origin.clips,[&](const auto& v){return v.id==id;});
}
void Project::moveClip(Id id, double start) {
    require(!recording_, "stop recording before editing clips");
    nonnegative(start); auto& c=clip(id); require(std::isfinite(start+c.duration),"invalid clip end"); c.start = start;
}
Id Project::duplicateClip(Id id) {
    require(!recording_, "stop recording before editing clips");
    auto& t = containing(id);
    auto c = clip(id); require(std::isfinite(c.start+2*c.duration),"invalid duplicate end"); c.id = newId(); c.start += c.duration;
    t.clips.push_back(c); return c.id;
}
Id Project::splitClip(Id id, double at) {
    require(!recording_, "stop recording before editing clips");
    nonnegative(at);
    auto& t = containing(id);
    auto firstClip = clip(id);
    require(at > firstClip.start && at < firstClip.start + firstClip.duration, "split must be inside clip");
    auto right = firstClip; right.id = newId();
    const double first = at - firstClip.start;
    right.start=at; right.duration-=first;
    right.sourceOffset+=first*firstClip.speed;
    if (right.loop) right.sourceOffset=wrapped(right.sourceOffset,right.sourceDuration);
    right.fadeIn=0; firstClip.fadeOut=0; firstClip.duration=first;
    fitFades(firstClip); fitFades(right);
    // Append before changing the left clip, so allocation failure cannot trim it.
    t.clips.push_back(right);
    clip(id)=std::move(firstClip);
    return right.id;
}
void Project::eraseClip(Id id) {
    require(!recording_, "stop recording before editing clips");
    auto& t = containing(id); std::erase_if(t.clips, [id](auto& c){ return c.id == id; });
}
void Project::checkTime(double time) {
    nonnegative(time);
    require(time >= lastTime_, "transport clock moved backwards");
    lastTime_ = time;
}
void Project::beginPerformance(double t) {
    require(!recording_, "already recording");
    nonnegative(t); lastTime_ = t; active_.clear(); recording_ = true;
}
std::optional<Id> Project::triggerPad(Id id, double time) {
    auto& p = pad(id);
    if (!recording_) return std::nullopt;
    checkTime(time);
    if (active_.contains(id)) {
        if (p.mode == PadMode::loop) finishActive(id, time);
        return std::nullopt;
    }
    auto cid = addAudio(p.track, p.name, p.source, time, p.duration);
    auto& c = clip(cid); c.gain = p.gain;
    c.loop = p.mode == PadMode::loop;
    if (p.mode != PadMode::oneShot) active_.emplace(id, cid);
    return cid;
}
void Project::finishActive(Id id, double time) {
    const auto it = active_.find(id);
    if (it == active_.end()) return;
    auto& c = clip(it->second);
    const auto elapsed = std::max(0.001, time - c.start);
    c.duration = c.loop ? elapsed : std::min(elapsed, c.sourceDuration);
    active_.erase(it);
}
void Project::releasePad(Id id, double time) {
    auto& p = pad(id);
    if (!recording_) return;
    checkTime(time);
    if (p.mode == PadMode::hold) finishActive(id, time);
}
void Project::finishPerformance(double time) {
    require(recording_, "no recording in progress");
    checkTime(time);
    while (!active_.empty()) finishActive(active_.begin()->first, time);
    recording_ = false;
}
}
