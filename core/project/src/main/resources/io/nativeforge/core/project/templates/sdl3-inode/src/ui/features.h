// What can be done with files, as data. Screens show whatever is listed here, so a new feature is a new Action (or
// FileHandler) in actions/ or viewers/ and a line where main.cpp collects them. No screen has to change.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "browser/place.h"
#include "ui/icon.h"
#include "ui/workbench.h"

namespace inode::ui {

// What an action works on: rows of a place, or the place itself when there are none.
struct Target {
    browser::PlacePtr place;
    std::vector<browser::Row> rows;

    bool in(browser::Place::Kind kind) const { return place->kind() == kind; }
    bool isOne() const { return rows.size() == 1; }
    bool isOneFile() const { return isOne() && !rows.front().directory; }
    // Every row is a file or folder on disk, not packed in an archive.
    bool isReal() const;
    std::vector<std::string> paths() const;
};

struct Action {
    std::string label;
    Icon icon = Icon::More;
    std::function<void(Workbench&, const Target&)> run;
    std::function<bool(const Target&)> isOffered = [](const Target&) { return true; };
    bool isDangerous = false;
    // The state of a switch, or where something goes: shown next to the label.
    std::function<std::string(Workbench&)> detail = nullptr;
};

struct OpenRequest {
    std::string path;
    std::vector<std::string> neighbors;  // the files listed with it, to step through
};

// A way to look at a file inside the program.
struct FileHandler {
    std::string label;
    Icon icon = Icon::File;
    std::function<bool(files::Kind)> isDefaultFor;  // a tap on such a file opens it here
    std::function<void(Workbench&, const OpenRequest&)> open;
};

struct Features {
    std::vector<Action> forRows;  // the first ones offered also get a button while selecting
    std::vector<Action> forPane;
    std::vector<Action> forNew;
    std::vector<Action> forDrawer;  // places to go to, in the side panel
    std::vector<FileHandler> handlers;  // the first that is the default for a file wins
};

// The actions of `all` that apply to `target`, as menu entries.
struct Choice;
std::vector<Choice> choicesFor(Workbench& bench, const std::vector<Action>& all, const Target& target);

}  // namespace inode::ui
