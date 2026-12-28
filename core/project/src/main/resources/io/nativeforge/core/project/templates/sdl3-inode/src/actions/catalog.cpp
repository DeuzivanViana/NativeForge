#include "actions/catalog.h"

#include "actions/actions.h"

namespace inode::actions {

ui::Features builtInFeatures() {
    ui::Features features;
    features.forRows = {
        copyToOther(), extractToOther(), restoreRows(), moveToOther(), deleteRows(),    eraseRows(),  renameRow(),  extractArchive(), installPackage(),
        compress(),    shareRow(),       openWith(),    openAs(),      bookmarkRow(), copyPaths(), checksums(), properties(),
    };
    features.forPane = {
        search(), sortRows(), toggleHidden(), emptyBin(), archiveFacts(), openHereInOther(), goToFolder(), refresh(), about(),
    };
    features.forNew = {newFolder(), newFile()};
    features.handlers = {packageSheet(), archiveBrowser()};
    return features;
}

}  // namespace inode::actions
