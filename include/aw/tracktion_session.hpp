// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include <memory>

namespace aw {
// The only project-facing adapter that knows about Tracktion/JUCE.
// Construct and call on the JUCE message thread. Project remains independent.
class TracktionSession {
public:
    TracktionSession();
    ~TracktionSession();
    TracktionSession(const TracktionSession&) = delete;
    TracktionSession& operator=(const TracktionSession&) = delete;

    double audioDuration(const std::filesystem::path& file);
    // Rebuilds a stopped arrangement from the shared project. Not a live update API.
    void loadProject(const Project&, const std::filesystem::path& editFile);
    bool save(const std::filesystem::path& editFile);
    void play();
    void stop();
    void seek(double seconds);
    double position() const;
    void setTrackGain(Id, double gain);
    void setTrackMute(Id, bool mute);
    void setClipGain(Id, double gain);
    void setMasterGain(double gain);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
