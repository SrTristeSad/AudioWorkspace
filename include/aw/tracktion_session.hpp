// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include "aw/beat_grid.hpp"
#include "aw/project_store.hpp"
#include "aw/media.hpp"
#include <memory>

namespace aw {
// The only project-facing adapter that knows about Tracktion/JUCE.
// Construct and call on the JUCE message thread. Project remains independent.
class TracktionSession {
public:
    enum class AudioMode { device, hosted };
    explicit TracktionSession(AudioMode = AudioMode::device);
    ~TracktionSession();
    TracktionSession(const TracktionSession&) = delete;
    TracktionSession& operator=(const TracktionSession&) = delete;

    double audioDuration(const std::filesystem::path& file);
    AudioInfo inspectAudio(const std::filesystem::path&);
    // Synchronous, bounded source peak cache; call outside the audio callback.
    Waveform waveform(const std::filesystem::path&, std::size_t bins=1024);
    Id importAudio(Project&, Id track, const std::filesystem::path&, double start=0);
    Id importPad(Project&, const std::filesystem::path&, PadMode=PadMode::oneShot);
    std::size_t relinkMedia(Project&, const std::filesystem::path& previous, const std::filesystem::path& replacement);
    // Offline export of the loaded Studio arrangement; never overwrites a file.
    void exportAudio(const std::filesystem::path&, const ExportOptions& = {});
    // Rebuilds a stopped arrangement from the shared project. Not a live update API.
    void loadProject(const Project&, const std::filesystem::path& editFile);
    // Load sample buffers and attach live processors to each pad track.
    // Reprepare after changing pad sources/modes or track structure.
    void preparePerformance(const Project&, const std::filesystem::path& editFile);
    std::optional<Id> pressPad(Project&, Id);
    void releasePad(Project&, Id);
    // Quantizes one-shots and loop toggles while transport runs; hold is immediate.
    // A queued press returns no clip ID until dispatched on the control thread.
    void setQuantization(Quantization);
    Quantization quantization() const;
    std::size_t pendingPadCount() const;
    void setTempo(Project&, double bpm);
    void setMetronome(bool enabled, float gain = .6f);
    // Dispatch already-due launches. Normally automatic (message-thread timer).
    void dispatchPendingPads();
    // The same project must outlive an active recording.
    void beginPerformance(Project&);
    void finishPerformance(Project&);
    // Hosted mode uses stereo 48 kHz, 256-frame blocks (no hardware).
    void processHostedBlock(float* left, float* right, int frames);
    bool save(const std::filesystem::path& editFile);
    // Metadata recovery (separate from the native Tracktion edit). The project
    // must outlive the timer; disable before destroying or replacing it.
    void enableAutosave(Project&, const std::filesystem::path&, std::chrono::seconds interval=std::chrono::seconds(30));
    void disableAutosave();
    std::string autosaveError() const;
    void play();
    void stop();
    void seek(double seconds);
    double position() const;
    // Update an existing effect and model together; structural edits (and delay
    // time changes) require rebuilding the stopped arrangement.
    void setTrackEffect(Project&, Id track, Id effect, EffectSettings, bool enabled);
    void setTrackGain(Id, double gain);
    void setTrackMute(Id, bool mute);
    void setClipGain(Id, double gain);
    void setMasterGain(double gain);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
