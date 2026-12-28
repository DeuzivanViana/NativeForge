// Small things that several actions share.
#pragma once

#include <string>
#include <vector>

#include "ui/features.h"
#include "ui/workbench.h"

namespace inode::actions {

using ui::Icon;
using ui::Target;
using ui::Tone;
using ui::Workbench;

// "photo.jpg", or "3 items".
std::string nameOf(const Target& target);
// Rows that are files or folders of the user's: not in the recycle bin, nor the APK of an installed app.
bool areOnDisk(const Target& target);
bool isOneOnDisk(const Target& target);
bool isOneFileOnDisk(const Target& target);
// The folder that holds the first row, also in search results.
std::string folderOf(const Target& target);

// Shows a new or changed file in the panes, and tells the phone's gallery about it.
void showChanged(Workbench& bench, const std::string& path);

}  // namespace inode::actions
