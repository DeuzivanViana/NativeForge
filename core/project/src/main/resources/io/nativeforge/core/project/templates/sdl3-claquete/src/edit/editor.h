#pragma once

#include <functional>
#include <string>
#include <vector>

#include "base/status.h"
#include "timeline/project.h"

namespace claquete::edit {

// The project being edited, with undo. Every change goes through change() or drag(), so nothing can forget the history.
class Editor {
public:
    using Change = std::function<Status(timeline::Project&)>;

    explicit Editor(timeline::Project project) : project_(std::move(project)) {}

    const timeline::Project& project() const { return project_; }
    // Grows with every change, undo included: what shows the project knows when to look again.
    uint64_t revision() const { return revision_; }

    // Runs `change` on a copy and keeps the copy when it succeeds and differs.
    Status change(const Change& change);

    // A change that follows a finger: each call starts again from the project as it was at the first one, and all of
    // them together are one step to undo. release() ends it.
    Status drag(const Change& change);
    // The same for sliders, whose calls build on each other. A different `what` begins a new step.
    Status adjust(const std::string& what, const Change& change);
    void release();

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

private:
    Status apply(const timeline::Project& base, const Change& change, bool sameStep);
    void step(std::vector<timeline::Project>& from, std::vector<timeline::Project>& to);

    timeline::Project project_;
    std::vector<timeline::Project> undo_, redo_;
    std::string open_;  // the step that still takes changes; empty: none
    uint64_t revision_ = 1;
};

}  // namespace claquete::edit
