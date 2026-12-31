// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "aw/project.hpp"
#include <deque>

namespace aw {
// One control-thread history per open document. Transactions group gestures;
// a whole Performance recording can be grouped by begin/commit around it.
class ProjectHistory {
public:
    explicit ProjectHistory(Project&, std::size_t capacity=32);
    void begin();
    bool commit();
    void cancel();
    bool undo();
    bool redo();
    void clear();
    bool canUndo() const noexcept { return !before_ && !undo_.empty(); }
    bool canRedo() const noexcept { return !before_ && !redo_.empty(); }
private:
    Project& project_;
    std::size_t capacity_;
    std::optional<ProjectState> before_;
    std::deque<ProjectState> undo_,redo_;
    void push(std::deque<ProjectState>&, ProjectState);
};
}
