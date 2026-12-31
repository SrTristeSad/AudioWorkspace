// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/tracktion_session.hpp"
#include "aw/pad_voice.hpp"
#include <algorithm>
#include <limits>
#include <exception>
#include <utility>
#include <type_traits>
#include <tracktion_engine/tracktion_engine.h>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace aw {
namespace te = tracktion;
namespace {
juce::File fileFor(const std::filesystem::path& p) {
#ifdef _WIN32
    return juce::File(juce::String(std::filesystem::absolute(p).wstring().c_str()));
#else
    return juce::File(juce::String(std::filesystem::absolute(p).string()));
#endif
}
float gainDb(double gain) {
    if (!std::isfinite(gain) || gain < 0 || gain > 1.5)
        throw std::invalid_argument("gain outside [0, 1.5]");
    return gain == 0 ? -100.0f : static_cast<float>(20 * std::log10(gain));
}
auto tp(double seconds) { return te::TimePosition::fromSeconds(seconds); }
auto td(double seconds) { return te::TimeDuration::fromSeconds(seconds); }

const char* effectType(const EffectSettings& settings) {
    return std::visit([](const auto& v) {
        using T=std::decay_t<decltype(v)>;
        if constexpr(std::is_same_v<T,Equalizer>) return te::EqualiserPlugin::xmlTypeName;
        else if constexpr(std::is_same_v<T,Compressor>) return te::CompressorPlugin::xmlTypeName;
        else if constexpr(std::is_same_v<T,Reverb>) return te::ReverbPlugin::xmlTypeName;
        else if constexpr(std::is_same_v<T,Delay>) return te::DelayPlugin::xmlTypeName;
        else return te::PitchShiftPlugin::xmlTypeName;
    },settings);
}
void applyEffect(te::Plugin& plugin,const EffectSettings& settings,bool enabled) {
    validateEffect(settings);
    std::visit([&](const auto& v) {
        using T=std::decay_t<decltype(v)>;
        if constexpr(std::is_same_v<T,Equalizer>) {
            auto& p=dynamic_cast<te::EqualiserPlugin&>(plugin);
            const auto& b=v.bands;
            p.setLowFreq(b[0].frequency); p.setLowGain(b[0].gainDb); p.setLowQ(b[0].q);
            p.setMidFreq1(b[1].frequency); p.setMidGain1(b[1].gainDb); p.setMidQ1(b[1].q);
            p.setMidFreq2(b[2].frequency); p.setMidGain2(b[2].gainDb); p.setMidQ2(b[2].q);
            p.setHighFreq(b[3].frequency); p.setHighGain(b[3].gainDb); p.setHighQ(b[3].q);
        } else if constexpr(std::is_same_v<T,Compressor>) {
            auto& p=dynamic_cast<te::CompressorPlugin&>(plugin);
            p.setThreshold(std::pow(10.f,v.thresholdDb/20.f));
            p.setRatio(1.f/v.ratio); // Tracktion uses the inverse slope.
            p.attackMs.setParameter(v.attackMs,juce::sendNotification);
            p.releaseMs.setParameter(v.releaseMs,juce::sendNotification);
            p.outputDb.setParameter(v.makeupDb,juce::sendNotification);
        } else if constexpr(std::is_same_v<T,Reverb>) {
            auto& p=dynamic_cast<te::ReverbPlugin&>(plugin);
            p.setRoomSize(v.room); p.setDamp(v.damping); p.setWidth(v.width);
            // JUCE's internal wet/dry scaling is 3 and 2.
            p.setWet(v.mix/3.f); p.setDry((1.f-v.mix)/2.f);
        } else if constexpr(std::is_same_v<T,Delay>) {
            auto& p=dynamic_cast<te::DelayPlugin&>(plugin);
            if (p.lengthMs.get()!=v.milliseconds) p.lengthMs=v.milliseconds;
            p.feedbackDb->setParameter(v.feedbackDb,juce::sendNotification);
            p.mixProportion->setParameter(v.mix,juce::sendNotification);
        } else if constexpr(std::is_same_v<T,Pitch>) {
            auto& p=dynamic_cast<te::PitchShiftPlugin&>(plugin);
            const auto mode=te::TimeStretcher::checkModeIsAvailable(te::TimeStretcher::soundtouchBetter);
            if (mode==te::TimeStretcher::disabled) throw std::runtime_error("pitch backend unavailable");
            if (p.mode.get()!=static_cast<int>(mode)) p.mode=static_cast<int>(mode);
            p.semitones->setParameter(v.semitones,juce::sendNotification);
        }
    },settings);
    plugin.setEnabled(enabled);
}

class SessionUIBehaviour final : public te::UIBehaviour {
public:
    void runTaskWithProgressBar(te::ThreadPoolJobWithProgress& task) override {
        while (task.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}
    }
};
std::unique_ptr<juce::AudioFormatReader> readAudio(te::Engine& engine,const std::filesystem::path& file) {
    std::unique_ptr<juce::AudioFormatReader> r(
        engine.getAudioFileFormatManager().readFormatManager.createReaderFor(fileFor(file)));
    if (!r || !std::isfinite(r->sampleRate) || r->sampleRate<=0 || r->lengthInSamples<=0
        || r->numChannels==0 || r->numChannels>64)
        throw std::runtime_error("invalid or unsupported audio file");
    return r;
}
AudioInfo audioInfo(const juce::AudioFormatReader& r) {
    return {r.lengthInSamples/r.sampleRate,r.sampleRate,r.numChannels,r.bitsPerSample};
}
std::string mediaName(const std::filesystem::path& file) {
    auto name=file.stem().u8string();
    return {name.begin(),name.end()};
}
class SessionBehaviour final : public te::EngineBehaviour {
public:
    bool shouldProcessMutedTracks() override { return true; }
};

class PadPlaybackPlugin final : public te::Plugin {
public:
    static constexpr const char* xmlTypeName = "aw_live_pad";
    static const char* getPluginName() { return "Live Pad"; }
    explicit PadPlaybackPlugin(te::PluginCreationInfo info) : Plugin(info) {}
    ~PadPlaybackPlugin() override { notifyListenersOfDeletion(); }
    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getName(); }
    BusLayout getBusses() const override { return BusLayout::singleStereoInOut(); }
    int getNumOutputChannelsGivenInputs(int n) override { return std::max(2,n); }
    bool producesAudioWhenNoAudioInput() override { return true; }
    bool noTail() override { return false; }
    void initialise(const te::PluginInitialisationInfo& info) override {
        if (voice) voice->prepare(info.sampleRate);
    }
    void deinitialise() override {}
    void applyToBuffer(const te::PluginRenderContext& ctx) override {
        if (!voice || ctx.isRendering || !ctx.destBuffer || ctx.destBuffer->getNumChannels() == 0) return;
        auto* b = ctx.destBuffer;
        voice->render(b->getWritePointer(0, ctx.bufferStartSample),
            b->getNumChannels() > 1 ? b->getWritePointer(1, ctx.bufferStartSample) : nullptr,
            ctx.bufferNumSamples);
    }
    std::unique_ptr<PadVoicePlayer> voice;
};

std::unique_ptr<PadVoicePlayer> decodePad(te::Engine& engine, const Pad& pad) {
    std::unique_ptr<juce::AudioFormatReader> r(
        engine.getAudioFileFormatManager().readFormatManager.createReaderFor(fileFor(pad.source)));
    if (!r || !std::isfinite(r->sampleRate) || r->sampleRate <= 0 || r->lengthInSamples <= 0)
        throw std::runtime_error("cannot decode pad audio: " + pad.name);
    const auto requested = pad.duration * r->sampleRate;
    // Bound individual memory usage, not the number of pads.
    constexpr double maxFrames = 32.0 * 1024 * 1024;
    if (!std::isfinite(requested) || requested <= 0 || requested > maxFrames
        || requested > static_cast<double>(r->lengthInSamples) + r->sampleRate * .02)
        throw std::runtime_error("pad audio range exceeds source or preload limit: " + pad.name);
    const int frames = static_cast<int>(std::min<double>(r->lengthInSamples, std::max(1.0, std::round(requested))));
    juce::AudioBuffer<float> b(2, frames);
    if (!r->read(&b, 0, frames, 0, true, true))
        throw std::runtime_error("pad audio decode failed: " + pad.name);
    return std::make_unique<PadVoicePlayer>(
        std::vector<float>(b.getReadPointer(0), b.getReadPointer(0) + frames),
        std::vector<float>(b.getReadPointer(1), b.getReadPointer(1) + frames), r->sampleRate);
}

}
struct TracktionSession::Impl : private juce::Timer {
    te::Engine engine{"Audio Workspace", std::make_unique<SessionUIBehaviour>(), std::make_unique<SessionBehaviour>()};
    struct WaveCache { std::filesystem::path path; std::uintmax_t bytes; std::filesystem::file_time_type stamp; std::size_t bins; Waveform waveform; };
    std::vector<WaveCache> waveCache;
    std::unique_ptr<te::Edit> edit;
    std::unordered_map<Id, te::AudioTrack*> tracks;
    std::unordered_map<Id, te::WaveAudioClip::Ptr> clips;
    struct BoundEffect { Id track; te::Plugin::Ptr plugin; EffectSettings settings; };
    std::unordered_map<Id, BoundEffect> effects;
    const Project* loadedProject{};
    struct RecoveryTimer : juce::Timer {
        Impl& owner;
        explicit RecoveryTimer(Impl& impl):owner(impl){}
        void timerCallback() override { owner.runAutosave(); }
    } recoveryTimer{*this};
    std::unique_ptr<ProjectAutosave> autosave;
    Project* autosaveProject{};
    std::string recoveryError;
    void disableAutosave() {
        recoveryTimer.stopTimer(); autosave.reset(); autosaveProject=nullptr;
    }
    void runAutosave() {
        if (!autosave || !autosaveProject) return;
        try {
            std::optional<double> time;
            if (autosaveProject->recording()) time=clock();
            autosave->tick(*autosaveProject,ProjectAutosave::Clock::now(),time);
            recoveryError.clear();
        } catch (const std::exception& e) { recoveryError=e.what(); }
    }
    struct LivePad {
        Pad snapshot;
        PadPlaybackPlugin* plugin{};
    };
    std::unordered_map<Id, LivePad> pads;
    const Project* preparedProject{};
    Project* recordingProject{};
    double lastTime{};
    double tempo{120};
    Quantization grid{Quantization::off};
    struct Launch { Id pad; PadMode mode; float gain; double time; };
    std::vector<Launch> pending;
    bool metronome{};
    float metronomeGain{.6f};
    std::exception_ptr dispatchError;
    bool hosted{};
    explicit Impl(AudioMode mode) : hosted(mode == AudioMode::hosted) {
        engine.getPluginManager().createBuiltInType<PadPlaybackPlugin>();
        if (hosted) {
            auto& dm = engine.getDeviceManager();
            auto& io = dm.getHostedAudioDeviceInterface();
            te::HostedAudioDeviceInterface::Parameters p;
            p.sampleRate = 48000; p.blockSize = 256;
            dm.setCpuLimitBeforeMuting(1000.0);
            io.initialise(p); io.prepareToPlay(p.sampleRate, p.blockSize);
            dm.dispatchPendingUpdates();
        }
    }
    ~Impl() override { stopTimer(); disableAutosave(); }
    void startDispatch() { if (!hosted) startTimer(5); }
    void stopDispatch() { stopTimer(); }
    void timerCallback() override {
        try { dispatch(); }
        catch (...) { dispatchError = std::current_exception(); pending.clear(); stopTimer(); }
    }
    void checkDispatch() {
        if (!dispatchError) return;
        auto error = std::exchange(dispatchError, {});
        startDispatch();
        std::rethrow_exception(error);
    }
    double clock() {
        auto& transport = getEdit().getTransport();
        auto* context = transport.getCurrentPlaybackContext();
        const auto time = context && context->isPlaying() ? context->getPosition() : transport.getPosition();
        return std::max(0.0,time.inSeconds());
    }
    void dispatch() {
        if (pending.empty()) return;
        if (!getEdit().getTransport().isPlaying()) { pending.clear(); return; }
        const double now = clock();
        while (!pending.empty() && pending.front().time <= now) {
            const auto launch = pending.front();
            auto& p = pads.at(launch.pad);
            float gain = launch.gain;
            if (recordingProject) {
                auto it = std::find_if(recordingProject->pads().begin(),recordingProject->pads().end(),
                    [&](const auto& model){return model.id == launch.pad;});
                if (it == recordingProject->pads().end() || it->mode != launch.mode
                    || recordingProject->bpm() != tempo)
                    throw std::logic_error("pad or BPM changed while a launch was pending");
                gain = static_cast<float>(it->gain);
            }
            if (!p.plugin->voice->press(launch.mode, gain))
                throw std::runtime_error("pad command queue full during quantized launch");
            pending.erase(pending.begin());
            if (recordingProject) {
                lastTime = std::max(lastTime,launch.time);
                recordingProject->triggerPad(launch.pad,lastTime);
            }
        }
    }
    void requireProject(Project& p) {
        checkDispatch();
        if (preparedProject != &p || (recordingProject && recordingProject != &p)
            || (p.recording() != (recordingProject != nullptr)))
            throw std::logic_error("prepare the same project and use the session recording API");
    }
    LivePad& live(Project& project, Id id) {
        requireProject(project);
        auto& entry = pads.at(id);
        auto it = std::find_if(project.pads().begin(),project.pads().end(),[&](const auto& p){return p.id == id;});
        if (it == project.pads().end() || it->source != entry.snapshot.source
            || it->mode != entry.snapshot.mode || it->duration != entry.snapshot.duration)
            throw std::logic_error("reprepare performance after pad changes");
        return entry;
    }
    void stopPads() {
        for (auto& [id,p] : pads)
            if (!p.plugin->voice->stop()) throw std::runtime_error("pad command queue full; retry stop");
    }
    double eventTime() {
        lastTime = std::max(lastTime,clock());
        return lastTime;
    }
    te::Edit& getEdit() {
        if (!edit) throw std::logic_error("load a project first");
        return *edit;
    }
};
TracktionSession::TracktionSession(AudioMode mode) : impl_(std::make_unique<Impl>(mode)) {}
TracktionSession::~TracktionSession() {
    impl_->stopDispatch();
    impl_->disableAutosave();
    if (impl_->edit) impl_->edit->getTransport().stop(false, true);
    impl_->clips.clear(); impl_->effects.clear(); impl_->pads.clear(); impl_->edit.reset();
    if (impl_->hosted) {
        auto& dm = impl_->engine.getDeviceManager();
        dm.deviceManager.closeAudioDevice();
        dm.removeHostedAudioDeviceInterface();
    }
}
double TracktionSession::audioDuration(const std::filesystem::path& file) {
    te::AudioFile af(impl_->engine, fileFor(file));
    if (!af.isValid()) throw std::runtime_error("invalid or unsupported audio file");
    return af.getLength();
}
AudioInfo TracktionSession::inspectAudio(const std::filesystem::path& file) {
    return audioInfo(*readAudio(impl_->engine,file));
}
Waveform TracktionSession::waveform(const std::filesystem::path& file,std::size_t bins) {
    namespace fs=std::filesystem;
    if(bins==0 || bins>8192) throw std::invalid_argument("waveform bins outside [1,8192]");
    const auto path=fs::absolute(file).lexically_normal();
    const auto bytes=fs::file_size(path);
    const auto stamp=fs::last_write_time(path);
    auto& cache=impl_->waveCache;
    for(const auto& item:cache)
        if(item.path==path && item.bins==bins && item.bytes==bytes && item.stamp==stamp) return item.waveform;
    auto r=readAudio(impl_->engine,path);
    Waveform result; result.info=audioInfo(*r);
    const auto total=r->lengthInSamples;
    const auto count=std::min<juce::int64>(total,static_cast<juce::int64>(bins));
    result.peaks.reserve(static_cast<std::size_t>(count));
    constexpr int blockSize=8192;
    juce::AudioBuffer<float> buffer(static_cast<int>(r->numChannels),blockSize);
    auto boundary=[&](juce::int64 i){return (total/count)*i+(total%count)*i/count;};
    for(juce::int64 i=0;i<count;++i) {
        float lo=std::numeric_limits<float>::infinity(),hi=-lo;
        const auto end=boundary(i+1);
        for(auto at=boundary(i);at<end;) {
            const int n=static_cast<int>(std::min<juce::int64>(blockSize,end-at));
            if(!r->read(&buffer,0,n,at,true,true)) throw std::runtime_error("waveform decode failed");
            for(int c=0;c<buffer.getNumChannels();++c) {
                const auto* data=buffer.getReadPointer(c);
                for(int j=0;j<n;++j) {
                    if(!std::isfinite(data[j])) throw std::runtime_error("non-finite audio sample");
                    lo=std::min(lo,data[j]); hi=std::max(hi,data[j]);
                }
            }
            at+=n;
        }
        result.peaks.push_back({lo,hi});
    }
    if(fs::file_size(path)!=bytes || fs::last_write_time(path)!=stamp)
        throw std::runtime_error("audio changed during waveform read");
    std::erase_if(cache,[&](const auto& item){return item.path==path && item.bins==bins;});
    if(cache.size()>=16) cache.erase(cache.begin());
    cache.push_back({path,bytes,stamp,bins,result});
    return result;
}
Id TracktionSession::importAudio(Project& p,Id track,const std::filesystem::path& file,double start) {
    if(p.recording() || impl_->recordingProject) throw std::logic_error("finish recording before importing");
    auto path=std::filesystem::absolute(file).lexically_normal();
    return p.addAudio(track,mediaName(path),path,start,inspectAudio(path).seconds);
}
Id TracktionSession::importPad(Project& p,const std::filesystem::path& file,PadMode mode) {
    if(p.recording() || impl_->recordingProject) throw std::logic_error("finish recording before importing");
    auto path=std::filesystem::absolute(file).lexically_normal();
    return p.addPad(mediaName(path),path,inspectAudio(path).seconds,mode);
}
std::size_t TracktionSession::relinkMedia(Project& p,const std::filesystem::path& previous,const std::filesystem::path& replacement) {
    if(p.recording() || impl_->recordingProject) throw std::logic_error("finish recording before relinking");
    return ProjectMedia::relink(p,previous,replacement,inspectAudio(replacement).seconds);
}
void TracktionSession::exportAudio(const std::filesystem::path& output,const ExportOptions& o) {
    namespace fs=std::filesystem;
    auto& edit=impl_->getEdit();
    if(impl_->preparedProject || impl_->recordingProject || edit.getTransport().isPlaying())
        throw std::logic_error("load and stop Studio before exporting");
    if((o.format!=ExportFormat::wav && o.format!=ExportFormat::flac)
        || (o.sampleRate!=44100 && o.sampleRate!=48000 && o.sampleRate!=96000)
        || (o.bitDepth!=16 && o.bitDepth!=24)
        || !std::isfinite(o.tailSeconds) || o.tailSeconds<0 || o.tailSeconds>30)
        throw std::invalid_argument("invalid export options");
    const auto destination=fs::absolute(output).lexically_normal();
    auto dest=fileFor(destination);
    if(!dest.hasFileExtension(o.format==ExportFormat::wav?"wav":"flac"))
        throw std::invalid_argument("export file extension does not match format");
    if(fs::exists(fs::symlink_status(destination))) throw std::runtime_error("export destination already exists");
    if(impl_->clips.empty()) throw std::logic_error("nothing to export");
    double end=0;
    for(const auto& [id,clip]:impl_->clips) end=std::max(end,clip->getPosition().getEnd().inSeconds());
    if(end<=0 || tp(end+o.tailSeconds)>te::Edit::getMaximumEditEnd()) throw std::invalid_argument("invalid export time range");
    juce::TemporaryFile temp(dest);
    te::Renderer::Parameters params(edit);
    params.destFile=temp.getFile();
    auto& formats=impl_->engine.getAudioFileFormatManager();
    params.audioFormat=o.format==ExportFormat::wav?formats.getWavFormat():formats.getFlacFormat();
    if(!params.audioFormat) throw std::runtime_error("export format unavailable");
    params.tracksToDo=te::toBitSet(te::getAllTracks(edit));
    params.time={tp(0),tp(end+o.tailSeconds)};
    params.sampleRateForAudio=o.sampleRate; params.bitDepth=o.bitDepth;
    params.canRenderInMono=o.mono; params.mustRenderInMono=o.mono;
    params.usePlugins=true; params.useMasterPlugins=true;
    params.shouldNormalise=o.normalize; params.normaliseToLevelDb=-1.f;
    params.quality=o.format==ExportFormat::flac?5:0;
    params.checkNodesForAudio=false;
    auto rendered=te::Renderer::renderToFile("Export",params);
    if(!rendered.existsAsFile()) throw std::runtime_error("audio export failed");
    #ifdef _WIN32
    const fs::path renderedPath(rendered.getFullPathName().toWideCharPointer());
#else
    const fs::path renderedPath(rendered.getFullPathName().toStdString());
#endif
    const auto info=inspectAudio(renderedPath);
    if(info.sampleRate!=o.sampleRate || info.channels!=(o.mono?1u:2u) || info.bitDepth!=static_cast<unsigned>(o.bitDepth))
        throw std::runtime_error("export format verification failed");
    // Publish without clobbering an existing path, including a concurrent export.
    fs::copy_file(renderedPath,destination,fs::copy_options::none);
}
void TracktionSession::loadProject(const Project& project, const std::filesystem::path& file) {
    if (project.recording() || impl_->recordingProject) throw std::logic_error("finish performance before loading studio");
    // Validate sources before replacing the previous arrangement.
    for (const auto& t : project.tracks())
        for (const auto& c : t.clips) {
            const auto length = audioDuration(c.source);
            if (c.sourceOffset < 0 || c.sourceOffset >= length || c.sourceDuration > length + 0.02
                || (!c.loop && c.sourceOffset+c.duration*c.speed > length+0.02)
                || !std::isfinite(c.start+c.duration)
                || tp(c.start+c.duration)>te::Edit::getMaximumEditEnd())
                throw std::runtime_error("clip range outside source audio or edit timeline");
        }
    impl_->stopDispatch();
    impl_->pending.clear(); impl_->dispatchError = nullptr;
    if (impl_->edit) impl_->edit->getTransport().stop(false, true);
    auto edit = te::createEmptyEdit(impl_->engine, fileFor(file));
    if (!edit) throw std::runtime_error("cannot create edit");
    edit->tempoSequence.getTempo(0)->setBpm(project.bpm());
    edit->clickTrackEnabled = impl_->metronome;
    edit->clickTrackRecordingOnly = false;
    edit->setClickTrackVolume(impl_->metronomeGain);
    edit->ensureNumberOfAudioTracks(static_cast<int>(project.tracks().size()));

    std::unordered_map<Id, te::AudioTrack*> newTracks;
    std::unordered_map<Id, te::WaveAudioClip::Ptr> newClips;
    std::unordered_map<Id, Impl::BoundEffect> newEffects;
    auto audioTracks = te::getAudioTracks(*edit);
    for (std::size_t i = 0; i < project.tracks().size(); ++i) {
        const auto& model = project.tracks()[i];
        auto* target = audioTracks[static_cast<int>(i)];
        target->setName(juce::String(model.name));
        target->setMute(model.muted);
        if (auto* v = target->getVolumePlugin()) v->setVolumeDb(gainDb(model.gain));
        newTracks.emplace(model.id, target);
        int effectIndex=0;
        for (const auto& effect:model.effects) {
            auto plugin=edit->getPluginCache().createNewPlugin(effectType(effect.settings),{});
            if (!plugin) throw std::runtime_error("cannot create native track effect");
            applyEffect(*plugin,effect.settings,effect.enabled);
            target->pluginList.insertPlugin(plugin,effectIndex++,nullptr);
            if (!target->pluginList.contains(plugin.get()))
                throw std::runtime_error("cannot insert native track effect");
            newEffects.emplace(effect.id,Impl::BoundEffect{model.id,plugin,effect.settings});
        }
        for (const auto& c : model.clips) {
            const double initialLength = c.loop ? c.sourceDuration : c.duration*c.speed;
            auto wave = target->insertWaveClip(juce::String(c.name), fileFor(c.source),
                {{tp(c.start), tp(c.start + initialLength)}, td(0)}, false);
            if (!wave) throw std::runtime_error("Tracktion failed to insert clip");
            wave->setAutoTempo(false);
            wave->setAutoPitch(false);
            wave->setAutoCrossfade(false);
            const auto mode = c.preservePitch && c.speed!=1.0
                ? te::TimeStretcher::soundtouchBetter : te::TimeStretcher::disabled;
            if (mode!=te::TimeStretcher::disabled
                && te::TimeStretcher::checkModeIsAvailable(mode)==te::TimeStretcher::disabled)
                throw std::runtime_error("clip time stretch backend unavailable");
            wave->setTimeStretchMode(mode);
            wave->setSpeedRatio(c.speed);
            if (c.loop) {
                // Tracktion stores loop range in playback seconds, not raw source seconds.
                wave->setLoopRange({tp(0),tp(c.sourceDuration/c.speed)});
                if (!wave->isLooping()) throw std::runtime_error("native clip loop could not be set");
            }
            // Set all geometry together; setLength(false) shifts the offset.
            wave->setPosition({{tp(c.start),tp(c.start+c.duration)},td(c.sourceOffset/c.speed)});
            const auto native=wave->getPosition();
            auto near=[](double a,double b){return std::abs(a-b)<1e-6;};
            if (c.loop && (!near(wave->getLoopStart().inSeconds(),0)
                           || !near(wave->getLoopLength().inSeconds(),c.sourceDuration/c.speed)))
                throw std::runtime_error("native loop range differs from project");
            if (wave->getTimeStretchMode()!=mode)
                throw std::runtime_error("native clip stretch mode differs from project");
            if (!near(native.getStart().inSeconds(),c.start)
                || !near(native.getLength().inSeconds(),c.duration)
                || !near(native.getOffset().inSeconds(),c.sourceOffset/c.speed)
                || !near(wave->getSpeedRatio(),c.speed))
                throw std::runtime_error("native clip geometry differs from project");
            wave->setGainDB(gainDb(c.gain));
            wave->setPan(static_cast<float>(c.pan));
            wave->setFadeIn(td(0)); wave->setFadeOut(td(0));
            wave->setFadeIn(td(c.fadeIn)); wave->setFadeOut(td(c.fadeOut));
            if (!near(wave->getFadeIn().inSeconds(),c.fadeIn)
                || !near(wave->getFadeOut().inSeconds(),c.fadeOut)
                || !near(wave->getPan(),c.pan))
                throw std::runtime_error("native clip mix differs from project");
            newClips.emplace(c.id, wave);
        }
    }
    if (auto v = edit->getMasterVolumePlugin()) v->setVolumeDb(gainDb(project.masterGain()));
    impl_->clips.clear(); impl_->effects.clear(); impl_->tracks.clear(); impl_->pads.clear(); impl_->preparedProject = nullptr;
    impl_->edit = std::move(edit);
    impl_->tracks = std::move(newTracks); impl_->clips = std::move(newClips);
    impl_->effects = std::move(newEffects);
    if (impl_->autosaveProject && impl_->autosaveProject!=&project) impl_->disableAutosave();
    impl_->loadedProject = &project;
    impl_->tempo = project.bpm();
}
void TracktionSession::preparePerformance(const Project& project, const std::filesystem::path& file) {
    if (project.recording() || impl_->recordingProject) throw std::logic_error("finish recording before preparing");
    std::vector<std::unique_ptr<PadVoicePlayer>> samples;
    samples.reserve(project.pads().size());
    for (const auto& pad : project.pads()) samples.push_back(decodePad(impl_->engine, pad));
    loadProject(project, file);
    for (std::size_t i=0; i<project.pads().size(); ++i) {
        const auto& pad = project.pads()[i];
        auto plugin = impl_->getEdit().getPluginCache().createNewPlugin(PadPlaybackPlugin::xmlTypeName, {});
        auto* live = dynamic_cast<PadPlaybackPlugin*>(plugin.get());
        if (!live) throw std::runtime_error("cannot create live pad processor");
        live->voice = std::move(samples[i]);
        impl_->tracks.at(pad.track)->pluginList.insertPlugin(plugin, 0, nullptr);
        impl_->pads.emplace(pad.id, Impl::LivePad{pad,live});
    }
    impl_->getEdit().getTransport().ensureContextAllocated(true);
    impl_->preparedProject = &project;
    impl_->startDispatch();
}
std::optional<Id> TracktionSession::pressPad(Project& project, Id id) {
    auto& live = impl_->live(project,id);
    const auto it = std::find_if(project.pads().begin(),project.pads().end(),[&](const auto& p){return p.id==id;});
    impl_->dispatch();
    if (project.bpm() != impl_->tempo) throw std::logic_error("use setTempo or reprepare after BPM changes");
    const double now = impl_->clock();
    if (impl_->grid != Quantization::off && it->mode != PadMode::hold
        && impl_->getEdit().getTransport().isPlaying()) {
        const auto when = quantizedLaunchTime(now,impl_->tempo,impl_->grid);
        if (when > now + 1e-8) {
            // Two loop toggles on the same boundary cancel one another.
            if (it->mode == PadMode::loop) {
                auto prior = std::find_if(impl_->pending.begin(),impl_->pending.end(),[&](const auto& e) {
                    return e.pad == id && std::abs(e.time-when)<1e-8;
                });
                if (prior != impl_->pending.end()) {
                    impl_->pending.erase(prior); return std::nullopt;
                }
            }
            if (impl_->pending.size() >= 1024) throw std::runtime_error("too many pending pad launches");
            Impl::Launch launch{id,it->mode,static_cast<float>(it->gain),when};
            auto pos = std::upper_bound(impl_->pending.begin(),impl_->pending.end(),when,
                [](double time,const auto& entry){return time < entry.time;});
            impl_->pending.insert(pos,launch);
            return std::nullopt;
        }
    }
    const auto time = impl_->recordingProject ? impl_->eventTime() : now;
    if (!live.plugin->voice->press(it->mode, static_cast<float>(it->gain)))
        throw std::runtime_error("pad command queue full; retry press");
    return project.triggerPad(id,time);
}
void TracktionSession::releasePad(Project& project, Id id) {
    auto& live = impl_->live(project,id);
    if (live.snapshot.mode != PadMode::hold) return;
    impl_->dispatch();
    const auto time = impl_->recordingProject ? impl_->eventTime() : position();
    if (!live.plugin->voice->release()) throw std::runtime_error("pad command queue full; retry release");
    project.releasePad(id,time);
}
void TracktionSession::beginPerformance(Project& project) {
    impl_->requireProject(project);
    if (impl_->recordingProject) throw std::logic_error("already recording");
    impl_->pending.clear();
    impl_->stopPads();
    if (project.bpm() != impl_->tempo) throw std::logic_error("use setTempo before recording");
    impl_->lastTime = impl_->clock();
    project.beginPerformance(impl_->lastTime);
    impl_->recordingProject = &project;
    play();
}
void TracktionSession::finishPerformance(Project& project) {
    impl_->requireProject(project);
    if (!impl_->recordingProject) throw std::logic_error("no recording in progress");
    impl_->pending.clear();
    impl_->stopPads();
    project.finishPerformance(impl_->eventTime());
    impl_->recordingProject = nullptr;
    impl_->getEdit().getTransport().stop(false, false);
}
void TracktionSession::processHostedBlock(float* left, float* right, int frames) {
    if (!impl_->hosted || !left || !right || frames != 256)
        throw std::invalid_argument("hosted mode requires a stereo 256-frame block");
    dispatchPendingPads();
    float* channels[] = {left,right};
    juce::AudioBuffer<float> buffer(channels,2,frames);
    juce::MidiBuffer midi;
    impl_->engine.getDeviceManager().getHostedAudioDeviceInterface().processBlock(buffer,midi);
}
void TracktionSession::enableAutosave(Project& project,const std::filesystem::path& file,std::chrono::seconds interval) {
    if (impl_->loadedProject!=&project) throw std::logic_error("load the same project first");
    if (ProjectStore::hasRecovery(file)) throw std::logic_error("resolve existing recovery before enabling autosave");
    auto service=std::make_unique<ProjectAutosave>(file,interval);
    impl_->disableAutosave();
    impl_->autosave=std::move(service); impl_->autosaveProject=&project;
    impl_->recoveryError.clear();
    impl_->runAutosave();
    impl_->recoveryTimer.startTimer(1000);
}
void TracktionSession::disableAutosave() { impl_->disableAutosave(); }
std::string TracktionSession::autosaveError() const { return impl_->recoveryError; }
bool TracktionSession::save(const std::filesystem::path& file) {
    if (impl_->preparedProject) throw std::logic_error("load studio arrangement before saving");
    return te::EditFileOperations(impl_->getEdit()).writeToFile(fileFor(file), false);
}
void TracktionSession::play() { impl_->getEdit().getTransport().play(false); }
void TracktionSession::stop() {
    if (impl_->recordingProject) throw std::logic_error("finish recording before stopping");
    impl_->pending.clear();
    impl_->stopPads();
    impl_->getEdit().getTransport().stop(false, !impl_->preparedProject);
}
void TracktionSession::seek(double seconds) {
    if (impl_->recordingProject) throw std::logic_error("finish recording before seeking");
    if (!std::isfinite(seconds) || seconds < 0) throw std::invalid_argument("invalid position");
    impl_->pending.clear();
    impl_->getEdit().getTransport().setPosition(tp(seconds));
}
double TracktionSession::position() const {
    return impl_->getEdit().getTransport().getPosition().inSeconds();
}
void TracktionSession::setQuantization(Quantization q) {
    (void)quantizedLaunchTime(0,impl_->tempo,q);
    impl_->checkDispatch();
    if (impl_->grid != q) { impl_->dispatch(); impl_->pending.clear(); impl_->grid = q; }
}
Quantization TracktionSession::quantization() const { return impl_->grid; }
std::size_t TracktionSession::pendingPadCount() const { return impl_->pending.size(); }
void TracktionSession::dispatchPendingPads() { impl_->checkDispatch(); impl_->dispatch(); }
void TracktionSession::setTempo(Project& project, double bpm) {
    impl_->requireProject(project);
    if (impl_->recordingProject || impl_->getEdit().getTransport().isPlaying())
        throw std::logic_error("stop playback before changing tempo");
    project.setBpm(bpm);
    impl_->pending.clear();
    impl_->getEdit().tempoSequence.getTempo(0)->setBpm(bpm);
    impl_->tempo = bpm;
}
void TracktionSession::setMetronome(bool enabled, float gain) {
    if (!std::isfinite(gain) || gain < .2f || gain > 1.0f)
        throw std::invalid_argument("metronome gain outside [0.2, 1]");
    impl_->metronome = enabled;
    impl_->metronomeGain = gain;
    if (impl_->edit) {
        impl_->edit->clickTrackEnabled = enabled;
        impl_->edit->clickTrackRecordingOnly = false;
        impl_->edit->setClickTrackVolume(gain);
    }
}
void TracktionSession::setTrackEffect(Project& project, Id track, Id id, EffectSettings settings, bool enabled) {
    if (impl_->loadedProject!=&project) throw std::logic_error("load the same project first");
    validateEffect(settings);
    const auto& model=project.trackEffect(track,id);
    auto& bound=impl_->effects.at(id);
    if (bound.track!=track || model.settings.index()!=settings.index()
        || bound.settings.index()!=settings.index())
        throw std::invalid_argument("effect type or track mismatch");
    if (const auto* delay=std::get_if<Delay>(&settings))
        if (delay->milliseconds!=std::get<Delay>(bound.settings).milliseconds)
            throw std::logic_error("change delay time in project, then reload the stopped arrangement");
    applyEffect(*bound.plugin,settings,enabled);
    project.configureTrackEffect(track,id,settings,enabled);
    bound.settings=std::move(settings);
}
void TracktionSession::setTrackGain(Id id, double gain) {
    if (auto* v = impl_->tracks.at(id)->getVolumePlugin()) v->setVolumeDb(gainDb(gain));
}
void TracktionSession::setTrackMute(Id id, bool mute) { impl_->tracks.at(id)->setMute(mute); }
void TracktionSession::setClipGain(Id id, double gain) { impl_->clips.at(id)->setGainDB(gainDb(gain)); }
void TracktionSession::setMasterGain(double gain) {
    if (auto v = impl_->getEdit().getMasterVolumePlugin()) v->setVolumeDb(gainDb(gain));
}
}
