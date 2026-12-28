// The ways to look at a file without leaving the program. To add one, write a Viewer and a function here that
// describes it, and list it in builtInViewers().
#pragma once

#include <vector>

#include "ui/features.h"

namespace inode::viewers {

ui::FileHandler imageViewer();
ui::FileHandler textViewer();
ui::FileHandler hexViewer();
ui::FileHandler textEditor();

std::vector<ui::FileHandler> builtInViewers();

}  // namespace inode::viewers
