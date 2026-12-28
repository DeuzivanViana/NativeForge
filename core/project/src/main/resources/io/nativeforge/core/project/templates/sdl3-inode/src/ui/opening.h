// Looking at what a row holds, wherever it is stored.
#pragma once

#include <functional>
#include <string>

#include "browser/pane.h"
#include "ui/workbench.h"

namespace inode::ui {

// Goes on with the path of a real file: the row's own, or a copy unpacked to the scratch folder first.
void withRealFile(Workbench& bench, const browser::PlacePtr& place, const browser::Row& row, std::function<void(const std::string&)> then);

// What a tap does: enters a folder, or opens a file with the handler for its kind.
void openRow(Workbench& bench, browser::Pane& pane, const browser::Row& row);

// Every way to look at a file, for when none is the obvious one.
void showHandlers(Workbench& bench, const browser::PlacePtr& place, const browser::Row& row);

// Hands a real file to another app: to open it, or to send it somewhere.
void openInOtherApp(Workbench& bench, const std::string& path);
void share(Workbench& bench, const std::string& path);

}  // namespace inode::ui
