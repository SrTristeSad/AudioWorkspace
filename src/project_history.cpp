// SPDX-License-Identifier: GPL-3.0-or-later
#include "aw/project_history.hpp"
#include <stdexcept>
namespace aw {
ProjectHistory::ProjectHistory(Project& p,std::size_t capacity):project_(p),capacity_(capacity) {
    if (capacity==0 || capacity>256) throw std::invalid_argument("invalid history capacity");
}
void ProjectHistory::push(std::deque<ProjectState>& stack,ProjectState state) {
    stack.push_back(std::move(state));
    if (stack.size()>capacity_) stack.pop_front();
}
void ProjectHistory::begin() {
    if (before_) throw std::logic_error("history transaction already active");
    before_=project_.snapshot();
}
bool ProjectHistory::commit() {
    if (!before_) throw std::logic_error("no history transaction");
    auto after=project_.snapshot();
    if (after==*before_) { before_.reset(); return false; }
    push(undo_,*before_); before_.reset(); redo_.clear(); return true;
}
void ProjectHistory::cancel() {
    if (!before_) throw std::logic_error("no history transaction");
    project_.restore(*before_); before_.reset();
}
bool ProjectHistory::undo() {
    if (!canUndo() || project_.recording()) return false;
    auto current=project_.snapshot();
    auto target=undo_.back();
    push(redo_,std::move(current));
    try { project_.restore(std::move(target)); }
    catch (...) { redo_.pop_back(); throw; }
    undo_.pop_back(); return true;
}
bool ProjectHistory::redo() {
    if (!canRedo() || project_.recording()) return false;
    auto current=project_.snapshot();
    auto target=redo_.back();
    push(undo_,std::move(current));
    try { project_.restore(std::move(target)); }
    catch (...) { undo_.pop_back(); throw; }
    redo_.pop_back(); return true;
}
void ProjectHistory::clear() {
    if (before_) throw std::logic_error("finish history transaction first");
    undo_.clear(); redo_.clear();
}
}
