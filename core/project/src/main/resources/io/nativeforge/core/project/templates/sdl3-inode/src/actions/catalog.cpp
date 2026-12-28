#include "actions/catalog.h"

#include "actions/actions.h"

namespace inode::actions {

ui::Features builtInFeatures() {
    ui::Features features;
    features.forRows = {
        // the first ones that apply are the buttons of a selection
        copyToOther(), extractToOther(), restoreRows(), saveAppFiles(), moveToOther(), launchApp(), deleteRows(), eraseRows(), uninstallApp(),
        renameRow(), renameRows(), appSettings(), extractArchive(), installPackage(), compress(), shareRow(), openWith(), openAs(),
        bookmarkRow(), copyPaths(), checksums(), properties(),
    };
    features.forPane = {
        search(), sortRows(), toggleHidden(), emptyBin(), archiveFacts(), openHereInOther(), goToFolder(), refresh(), about(),
    };
    features.forNew = {newFolder(), newFile()};
    features.forDrawer = {installedApps()};
    features.handlers = {packageSheet(), archiveBrowser()};
    return features;
}

}  // namespace inode::actions
