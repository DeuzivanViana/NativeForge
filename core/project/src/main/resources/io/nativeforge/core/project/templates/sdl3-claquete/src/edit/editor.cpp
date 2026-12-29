#include "edit/editor.h"

#include <algorithm>
#include <utility>

namespace claquete::edit {
namespace {

constexpr size_t kMostSteps = 200;
constexpr char kDrag[] = "\1drag";  // no label looks like this

}  // namespace

Status Editor::change(const Change& change) {
    release();
    return apply(project_, change, false);
}

Status Editor::drag(const Change& change) {
    if (open_ == kDrag) return apply(timeline::Project(undo_.back()), change, true);
    release();
    undo_.push_back(project_);  // the base of the calls to come; release() takes it back when nothing changed
    open_ = kDrag;
    return apply(timeline::Project(undo_.back()), change, true);
}

void Editor::release() {
    if (open_ == kDrag) {
        if (undo_.back() == project_) undo_.pop_back();
        else redo_.clear();
    }
    open_.clear();
}

Status Editor::adjust(const std::string& what, const Change& change) {
    const bool sameStep = open_ == what;
    if (!sameStep) release();
    const uint64_t before = revision_;
    Status status = apply(project_, change, sameStep);
    if (revision_ != before) open_ = what;
    return status;
}

Status Editor::apply(const timeline::Project& base, const Change& change, bool sameStep) {
    timeline::Project next = base;
    if (Status status = change(next); !status.ok()) return status;
    if (next == project_) return Status::success();
    if (!sameStep) {
        undo_.push_back(std::move(project_));
        if (undo_.size() > kMostSteps) undo_.erase(undo_.begin());
        redo_.clear();
    }
    project_ = std::move(next);
    revision_++;
    return Status::success();
}

void Editor::undo() { step(undo_, redo_); }
void Editor::redo() { step(redo_, undo_); }

void Editor::step(std::vector<timeline::Project>& from, std::vector<timeline::Project>& to) {
    release();
    if (from.empty()) return;
    // Ids never come back: a new clip must not get the one of a clip that a redo would bring again.
    const uint32_t nextId = std::max(project_.nextId, from.back().nextId);
    to.push_back(std::exchange(project_, std::move(from.back())));
    from.pop_back();
    project_.nextId = nextId;
    revision_++;
}

}  // namespace claquete::edit
