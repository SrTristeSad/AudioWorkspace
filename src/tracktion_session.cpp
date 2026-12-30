// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/tracktion_session.hpp"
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
}
struct TracktionSession::Impl {
    te::Engine engine{"Audio Workspace"};
    std::unique_ptr<te::Edit> edit;
    std::unordered_map<Id, te::AudioTrack*> tracks;
    std::unordered_map<Id, te::WaveAudioClip::Ptr> clips;
    te::Edit& getEdit() {
        if (!edit) throw std::logic_error("load a project first");
        return *edit;
    }
};
TracktionSession::TracktionSession() : impl_(std::make_unique<Impl>()) {}
TracktionSession::~TracktionSession() {
    if (impl_->edit) stop();
}
double TracktionSession::audioDuration(const std::filesystem::path& file) {
    te::AudioFile af(impl_->engine, fileFor(file));
    if (!af.isValid()) throw std::runtime_error("invalid or unsupported audio file");
    return af.getLength();
}
void TracktionSession::loadProject(const Project& project, const std::filesystem::path& file) {
    if (project.recording()) throw std::logic_error("finish performance before loading studio");
    // Validate sources before replacing the previous arrangement.
    for (const auto& t : project.tracks())
        for (const auto& c : t.clips) {
            const auto length = audioDuration(c.source);
            if (c.sourceOffset >= length || c.sourceDuration > length + 0.02)
                throw std::runtime_error("clip range outside source audio");
        }
    if (impl_->edit) stop();
    auto edit = te::createEmptyEdit(impl_->engine, fileFor(file));
    if (!edit) throw std::runtime_error("cannot create edit");
    edit->tempoSequence.getTempo(0)->setBpm(project.bpm());
    edit->ensureNumberOfAudioTracks(static_cast<int>(project.tracks().size()));

    std::unordered_map<Id, te::AudioTrack*> newTracks;
    std::unordered_map<Id, te::WaveAudioClip::Ptr> newClips;
    auto audioTracks = te::getAudioTracks(*edit);
    for (std::size_t i = 0; i < project.tracks().size(); ++i) {
        const auto& model = project.tracks()[i];
        auto* target = audioTracks[static_cast<int>(i)];
        target->setName(juce::String(model.name));
        target->setMute(model.muted);
        if (auto* v = target->getVolumePlugin()) v->setVolumeDb(gainDb(model.gain));
        newTracks.emplace(model.id, target);
        for (const auto& c : model.clips) {
            const double initialLength = c.loop ? c.sourceDuration : c.duration;
            auto wave = target->insertWaveClip(juce::String(c.name), fileFor(c.source),
                {{tp(c.start), tp(c.start + initialLength)}, td(c.sourceOffset)}, false);
            if (!wave) throw std::runtime_error("Tracktion failed to insert clip");
            if (c.loop) {
                wave->setLoopRange({tp(0), tp(c.sourceDuration)});
                wave->setLength(td(c.duration), false);
            }
            wave->setGainDB(gainDb(c.gain));
            wave->setPan(static_cast<float>(c.pan));
            wave->setFadeIn(td(c.fadeIn));
            wave->setFadeOut(td(c.fadeOut));
            newClips.emplace(c.id, wave);
        }
    }
    if (auto v = edit->getMasterVolumePlugin()) v->setVolumeDb(gainDb(project.masterGain()));
    impl_->clips.clear(); impl_->tracks.clear();
    impl_->edit = std::move(edit);
    impl_->tracks = std::move(newTracks); impl_->clips = std::move(newClips);
}
bool TracktionSession::save(const std::filesystem::path& file) {
    return te::EditFileOperations(impl_->getEdit()).writeToFile(fileFor(file), false);
}
void TracktionSession::play() { impl_->getEdit().getTransport().play(false); }
void TracktionSession::stop() { impl_->getEdit().getTransport().stop(false, true); }
void TracktionSession::seek(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0) throw std::invalid_argument("invalid position");
    impl_->getEdit().getTransport().setPosition(tp(seconds));
}
double TracktionSession::position() const {
    return impl_->getEdit().getTransport().getPosition().inSeconds();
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
