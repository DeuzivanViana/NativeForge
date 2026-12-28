// Everything the program can do with files, one function per action and one file per subject. To add one, write a
// function that returns a ui::Action, declare it here and list it in catalog.cpp where it should appear.
#pragma once

#include "ui/features.h"

namespace inode::actions {

// transfer.cpp: from the active pane to the folder of the other one
ui::Action copyToOther();
ui::Action moveToOther();
ui::Action extractToOther();

// removal.cpp
ui::Action deleteRows();
ui::Action restoreRows();
ui::Action eraseRows();
ui::Action emptyBin();

// naming.cpp
ui::Action renameRow();
ui::Action renameRows();
ui::Action newFolder();
ui::Action newFile();

// handing_over.cpp
ui::Action openAs();
ui::Action openWith();
ui::Action shareRow();
ui::Action copyPaths();

// archiving.cpp
ui::Action compress();
ui::Action extractArchive();
ui::Action archiveFacts();
ui::FileHandler archiveBrowser();

// inspection.cpp
ui::Action properties();
ui::Action checksums();

// packages.cpp
ui::Action installPackage();
ui::FileHandler packageSheet();

// apps.cpp
ui::Action installedApps();
ui::Action saveAppFiles();
ui::Action launchApp();
ui::Action appSettings();
ui::Action uninstallApp();

// searching.cpp
ui::Action search();

// view_options.cpp
ui::Action sortRows();
ui::Action toggleHidden();
ui::Action refresh();

// places.cpp
ui::Action goToFolder();
ui::Action openHereInOther();
ui::Action bookmarkRow();
ui::Action about();

}  // namespace inode::actions
