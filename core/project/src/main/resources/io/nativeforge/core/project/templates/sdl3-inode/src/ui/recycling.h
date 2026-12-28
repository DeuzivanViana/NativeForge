#pragma once

#include "files/recycle_bin.h"
#include "ui/workbench.h"

namespace inode::ui {

// The recycle bin over the volumes that are there now: an SD card may have come or gone.
files::RecycleBin recycleBinOf(const Workbench& bench);

}  // namespace inode::ui
