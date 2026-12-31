// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/project_store.hpp"
#include <bit>
#include <algorithm>
#include <iterator>
#include <cmath>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace aw {
namespace fs=std::filesystem;
namespace {
using Bytes=std::vector<unsigned char>;
constexpr std::size_t maxBytes=64*1024*1024, maxString=1024*1024, maxItems=1000000;
constexpr unsigned char magic[]={'A','W','P','R','O','J',1,0};
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
std::uint64_t checksum(const Bytes& b,std::size_t count) {
    std::uint64_t hash=14695981039346656037ull;
    for(std::size_t i=0;i<count;++i) { hash^=b[i]; hash*=1099511628211ull; }
    return hash;
}
struct Writer {
    Bytes b{std::begin(magic),std::end(magic)};
    void room(std::size_t n) { require(n<=maxBytes-b.size(),"project metadata too large"); }
    void u(std::uint64_t v) { room(8); for(int i=0;i<8;++i) b.push_back(static_cast<unsigned char>(v>>(8*i))); }
    void f(double v) { u(std::bit_cast<std::uint64_t>(v)); }
    void str(const std::string& v) {
        require(v.size()<=maxString,"project string too long"); u(v.size()); room(v.size()); b.insert(b.end(),v.begin(),v.end());
    }
    void path(const fs::path& p) {
        auto utf=fs::absolute(p).lexically_normal().u8string();
        str(std::string(utf.begin(),utf.end()));
    }
    void count(std::size_t n) { require(n<=maxItems,"too many project objects"); u(n); }
};
struct Reader {
    const Bytes& b;
    std::size_t pos=sizeof(magic), end;
    std::uint64_t u() {
        require(end-pos>=8,"truncated project");
        std::uint64_t v=0; for(int i=0;i<8;++i) v|=static_cast<std::uint64_t>(b[pos++])<<(8*i);
        return v;
    }
    double f() { return std::bit_cast<double>(u()); }
    float number() {
        auto v=f(); require(std::isfinite(v) && std::abs(v)<=std::numeric_limits<float>::max(),"invalid effect number");
        return static_cast<float>(v);
    }
    bool flag() { auto v=u(); require(v<=1,"invalid boolean"); return v!=0; }
    std::size_t count() {
        auto n=u(); require(n<=maxItems && n<=(end-pos)/8,"invalid object count"); return static_cast<std::size_t>(n);
    }
    std::string str() {
        auto n=u(); require(n<=maxString && n<=end-pos,"invalid project string");
        std::string s(b.begin()+pos,b.begin()+pos+static_cast<std::size_t>(n)); pos+=static_cast<std::size_t>(n); return s;
    }
    fs::path path() {
        auto s=str(); require(!s.empty() && s.find('\0')==std::string::npos,"invalid source path");
        // Native filesystem conversion from UTF-8, including Windows Unicode paths.
        return fs::path(std::u8string(s.begin(),s.end()));
    }
};
void writeEffect(Writer& w,const TrackEffect& e) {
    w.u(e.id); w.u(e.enabled); w.u(e.settings.index());
    std::visit([&](const auto& v) {
        using T=std::decay_t<decltype(v)>;
        if constexpr(std::is_same_v<T,Equalizer>)
            for(const auto& band:v.bands) { w.f(band.frequency); w.f(band.gainDb); w.f(band.q); }
        else if constexpr(std::is_same_v<T,Compressor>) {
            w.f(v.thresholdDb); w.f(v.ratio); w.f(v.attackMs); w.f(v.releaseMs); w.f(v.makeupDb);
        } else if constexpr(std::is_same_v<T,Reverb>) {
            w.f(v.room); w.f(v.damping); w.f(v.mix); w.f(v.width);
        } else if constexpr(std::is_same_v<T,Delay>) {
            w.u(v.milliseconds); w.f(v.feedbackDb); w.f(v.mix);
        } else w.f(v.semitones);
    },e.settings);
}
TrackEffect readEffect(Reader& r) {
    TrackEffect e; e.id=r.u(); e.enabled=r.flag();
    switch(r.u()) {
        case 0: { Equalizer v; for(auto& band:v.bands) { band.frequency=r.number(); band.gainDb=r.number(); band.q=r.number(); } e.settings=v; break; }
        case 1: e.settings=Compressor{r.number(),r.number(),r.number(),r.number(),r.number()}; break;
        case 2: e.settings=Reverb{r.number(),r.number(),r.number(),r.number()}; break;
        case 3: { auto n=r.u(); require(n<=2000,"invalid delay"); e.settings=Delay{static_cast<int>(n),r.number(),r.number()}; break; }
        case 4: e.settings=Pitch{r.number()}; break;
        default: throw std::runtime_error("unknown effect type");
    }
    return e;
}
Bytes encodeState(ProjectState s) {
    // Validate all metadata before writing; no source files are opened here.
    Project check; check.restore(s);
    Writer w; w.u(s.nextId); w.f(s.bpm); w.f(s.masterGain); w.count(s.tracks.size());
    for(const auto& t:s.tracks) {
        w.u(t.id); w.str(t.name); w.u(t.pad.value_or(0)); w.f(t.gain); w.u(t.muted); w.count(t.clips.size());
        for(const auto& c:t.clips) {
            w.u(c.id); w.str(c.name); w.path(c.source);
            w.f(c.start); w.f(c.duration); w.f(c.sourceOffset); w.f(c.sourceDuration);
            w.f(c.gain); w.f(c.pan); w.f(c.fadeIn); w.f(c.fadeOut); w.u(c.loop); w.f(c.speed); w.u(c.preservePitch);
        }
        w.count(t.effects.size()); for(const auto& e:t.effects) writeEffect(w,e);
    }
    w.count(s.pads.size());
    for(const auto& p:s.pads) {
        w.u(p.id); w.u(p.track); w.str(p.name); w.path(p.source); w.f(p.duration); w.f(p.gain);
        w.u(static_cast<unsigned>(p.mode)); w.u(p.colour);
    }
    w.u(checksum(w.b,w.b.size())); return std::move(w.b);
}
Project decode(const Bytes& b) {
    require(b.size()>=sizeof(magic)+8 && std::equal(std::begin(magic),std::end(magic),b.begin()),"invalid or unsupported project format");
    Reader tail{b,b.size()-8,b.size()};
    require(tail.u()==checksum(b,b.size()-8),"project checksum mismatch");
    Reader r{b,sizeof(magic),b.size()-8};
    ProjectState s; s.nextId=r.u(); s.bpm=r.f(); s.masterGain=r.f();
    auto nt=r.count();
    for(std::size_t i=0;i<nt;++i) {
        Track t; t.id=r.u(); t.name=r.str(); auto pad=r.u(); if(pad) t.pad=pad;
        t.gain=r.f(); t.muted=r.flag();
        auto nc=r.count();
        for(std::size_t j=0;j<nc;++j) {
            Clip c; c.id=r.u(); c.name=r.str(); c.source=r.path();
            c.start=r.f(); c.duration=r.f(); c.sourceOffset=r.f(); c.sourceDuration=r.f();
            c.gain=r.f(); c.pan=r.f(); c.fadeIn=r.f(); c.fadeOut=r.f(); c.loop=r.flag(); c.speed=r.f(); c.preservePitch=r.flag();
            t.clips.push_back(std::move(c));
        }
        auto ne=r.count(); for(std::size_t j=0;j<ne;++j) t.effects.push_back(readEffect(r));
        s.tracks.push_back(std::move(t));
    }
    auto np=r.count();
    for(std::size_t i=0;i<np;++i) {
        Pad p; p.id=r.u(); p.track=r.u(); p.name=r.str(); p.source=r.path(); p.duration=r.f(); p.gain=r.f();
        auto mode=r.u(), colour=r.u(); require(mode<=2 && colour<=0xffffff,"invalid pad properties");
        p.mode=static_cast<PadMode>(mode); p.colour=static_cast<std::uint32_t>(colour); s.pads.push_back(std::move(p));
    }
    require(r.pos==r.end,"unexpected project trailing data"); Project result; result.restore(std::move(s)); return result;
}
void syncFile(const fs::path& file) {
#ifdef _WIN32
    auto h=CreateFileW(file.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(h!=INVALID_HANDLE_VALUE,"cannot open temporary project for flush");
    auto ok=FlushFileBuffers(h); CloseHandle(h); require(ok,"cannot flush temporary project");
#else
    auto fd=::open(file.c_str(),O_WRONLY); require(fd>=0,"cannot open temporary project for flush");
    auto ok=::fsync(fd); ::close(fd); require(ok==0,"cannot flush temporary project");
#endif
}
void atomicWrite(const fs::path& path,const Bytes& b) {
    auto dest=fs::absolute(path); auto temp=dest;
    temp+= ".tmp-"+std::to_string(std::random_device{}())+"-"+std::to_string(std::random_device{}());
    require(!fs::exists(temp),"temporary project already exists");
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec; fs::remove(path,ec);} } cleanup{temp};
    { std::ofstream out(temp,std::ios::binary|std::ios::trunc);
      require(static_cast<bool>(out),"cannot open temporary project");
      out.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));
      out.close(); require(static_cast<bool>(out),"cannot write project"); }
    syncFile(temp);
#ifdef _WIN32
    require(MoveFileExW(temp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH),"cannot replace project");
#else
    fs::rename(temp,dest);
    auto fd=::open(dest.parent_path().c_str(),O_RDONLY|O_DIRECTORY);
    if(fd>=0) { (void)::fsync(fd); ::close(fd); }
#endif
}
}
void ProjectStore::save(const Project& p,const fs::path& file) {
    require(file.extension()==".awproj","project file must use .awproj extension");
    atomicWrite(file,encodeState(p.snapshot()));
    // A successfully saved manual project supersedes the recovery copy.
    std::error_code ec; fs::remove(recoveryPath(file),ec);
}
Project ProjectStore::load(const fs::path& file) {
    auto n=fs::file_size(file); require(n<=maxBytes,"project metadata too large");
    Bytes b(static_cast<std::size_t>(n));
    std::ifstream in(file,std::ios::binary);
    require(static_cast<bool>(in),"cannot open project");
    in.read(reinterpret_cast<char*>(b.data()),static_cast<std::streamsize>(b.size()));
    require(static_cast<bool>(in) && in.peek()==std::char_traits<char>::eof(),"cannot read complete project");
    return decode(b);
}
fs::path ProjectStore::recoveryPath(const fs::path& file) { auto p=file; p+=".autosave"; return p; }
void ProjectStore::writeRecovery(const Project& p,const fs::path& file) { require(file.extension()==".awproj","project file must use .awproj extension"); atomicWrite(recoveryPath(file),encodeState(p.snapshot())); }
bool ProjectStore::hasRecovery(const fs::path& file) { return fs::is_regular_file(recoveryPath(file)); }
Project ProjectStore::recover(const fs::path& file) { return load(recoveryPath(file)); }
void ProjectStore::discardRecovery(const fs::path& file) { fs::remove(recoveryPath(file)); }
ProjectAutosave::ProjectAutosave(fs::path file,std::chrono::seconds interval):file_(fs::absolute(file)),interval_(interval) {
    if(file_.extension()!=".awproj") throw std::invalid_argument("project file must use .awproj extension");
    if(interval.count()<=0) throw std::invalid_argument("invalid autosave interval");
}
bool ProjectAutosave::tick(const Project& project,Clock::time_point now,std::optional<double> recordingTime) {
    if((project.recording() && !recordingTime) || (lastCheck_ && now-*lastCheck_<interval_)) return false;
    auto current=project.recording()?project.recoverySnapshot(*recordingTime):project.snapshot();
    if(last_ && *last_==current) { lastCheck_=now; return false; }
    atomicWrite(ProjectStore::recoveryPath(file_),encodeState(current)); last_=std::move(current); lastCheck_=now; return true;
}
}
