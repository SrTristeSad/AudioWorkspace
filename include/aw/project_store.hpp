// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include <chrono>

namespace aw {
// Versioned, checksummed metadata. Audio files remain external references.
class ProjectStore {
public:
    static void save(const Project&, const std::filesystem::path&);
    static Project load(const std::filesystem::path&);
    static std::filesystem::path recoveryPath(const std::filesystem::path&);
    static void writeRecovery(const Project&, const std::filesystem::path&);
    static bool hasRecovery(const std::filesystem::path&);
    static Project recover(const std::filesystem::path&);
    static void discardRecovery(const std::filesystem::path&);
};
// Control thread: call periodically (or use TracktionSession's automatic timer).
class ProjectAutosave {
public:
    using Clock=std::chrono::steady_clock;
    explicit ProjectAutosave(std::filesystem::path, std::chrono::seconds interval=std::chrono::seconds(30));
    bool tick(const Project&, Clock::time_point now=Clock::now(),
              std::optional<double> recordingTime=std::nullopt);
private:
    std::filesystem::path file_;
    std::chrono::seconds interval_;
    std::optional<Clock::time_point> lastCheck_;
    std::optional<ProjectState> last_;
};
}
