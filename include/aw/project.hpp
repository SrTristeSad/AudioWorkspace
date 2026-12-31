#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/track_effect.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace aw {
using Id = std::uint64_t;
enum class PadMode { oneShot, loop, hold };

struct Clip {
    Id id{};
    std::string name;
    std::filesystem::path source;
    double start{}, duration{}, sourceOffset{}, sourceDuration{};
    double gain{1.0}, pan{}, fadeIn{}, fadeOut{};
    bool loop{};
    // Timeline times are seconds; sourceOffset/sourceDuration use original-file seconds.
    double speed{1.0};
    bool preservePitch{false};
    bool operator==(const Clip&) const = default;
};

struct Track {
    Id id{};
    std::string name;
    std::optional<Id> pad;
    double gain{1.0};
    bool muted{};
    std::vector<Clip> clips;
    std::vector<TrackEffect> effects;
    bool operator==(const Track&) const = default;
};

struct Pad {
    Id id{}, track{};
    std::string name;
    std::filesystem::path source;
    double duration{};
    double gain{1.0};
    PadMode mode{PadMode::oneShot};
    std::uint32_t colour{0x516a87};
    bool operator==(const Pad&) const = default;
};

struct ProjectState {
    Id nextId{1};
    double bpm{120}, masterGain{1};
    std::vector<Track> tracks;
    std::vector<Pad> pads;
    bool operator==(const ProjectState&) const = default;
};

// Single editable project: Performance and Studio share these objects.
// Call on the application's control thread, never from a real-time audio callback.
class Project {
public:
    const std::vector<Track>& tracks() const noexcept { return tracks_; }
    const std::vector<Pad>& pads() const noexcept { return pads_; }
    double bpm() const noexcept { return bpm_; }
    double masterGain() const noexcept { return masterGain_; }
    bool recording() const noexcept { return recording_; }

    // Snapshot is an editable document, never an audio buffer.
    ProjectState snapshot() const;
    // Finalise active clips on a copy; never stop the original recording.
    ProjectState recoverySnapshot(double projectTime) const;
    // Validate before replacing this document, and never replace active recording.
    void restore(ProjectState);
    void setBpm(double bpm);
    void setMasterGain(double gain);
    Id addTrack(std::string name);
    Id addPad(std::string name, std::filesystem::path source, double seconds,
              PadMode mode = PadMode::oneShot);
    void configurePad(Id, double gain, PadMode, std::uint32_t colour);
    Id addAudio(Id track, std::string name, std::filesystem::path source,
                double start, double duration);
    Id importBacking(std::filesystem::path source, double duration);
    void setTrackGain(Id track, double gain);
    void muteTrack(Id track, bool mute);
    void eraseTrack(Id track);
    Id addTrackEffect(Id track, EffectSettings, bool enabled = true);
    const TrackEffect& trackEffect(Id track, Id effect) const;
    void configureTrackEffect(Id track, Id effect, EffectSettings, bool enabled);
    void moveTrackEffect(Id track, Id effect, std::size_t newIndex);
    void eraseTrackEffect(Id track, Id effect);
    void setClipGain(Id clip, double gain);
    const Clip& clipInfo(Id clip) const;
    void setClipPan(Id clip, double pan);
    void setClipFades(Id clip, double fadeIn, double fadeOut);
    // New boundaries are timeline seconds. Extension is limited by the source
    // range for non-loop clips. Loop trims preserve the original cycle/phase.
    void trimClip(Id clip, double newStart, double newEnd);
    // Keep the same source material and start; resize timeline duration/fades.
    void setClipSpeed(Id clip, double speed, bool preservePitch = true);
    void moveClip(Id clip, double start);
    void moveClipToTrack(Id clip, Id destination, double start);
    Id duplicateClip(Id clip);
    Id splitClip(Id clip, double projectTime);
    void eraseClip(Id clip);

    // Values are project timeline seconds supplied by one transport clock.
    // Returns a recorded clip ID when recording. No audio is emitted by this class.
    void beginPerformance(double projectTime);
    std::optional<Id> triggerPad(Id pad, double projectTime);
    void releasePad(Id pad, double projectTime);
    void finishPerformance(double projectTime);

private:
    Id newId() noexcept { return nextId_++; }
    Track& track(Id);
    Pad& pad(Id);
    Clip& clip(Id);
    Track& containing(Id clip);
    void finishActive(Id pad, double time);
    void checkTime(double time);
    Id nextId_{1};
    double bpm_{120}, masterGain_{1}, lastTime_{};
    bool recording_{};
    std::vector<Track> tracks_;
    std::vector<Pad> pads_;
    std::unordered_map<Id, Id> active_; // pad -> recording clip
};
}
