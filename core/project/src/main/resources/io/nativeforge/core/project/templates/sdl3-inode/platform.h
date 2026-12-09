// What only the phone can answer or do, through SDL and JNI: where storage is, whether this app
// may read it, and handing a file to another app. On a computer the same calls have simple
// fallbacks, so the rest of the program does not care where it runs.
#pragma once

#include <string>
#include <vector>

namespace inode::platform {

// A place for the "Places" menu: internal storage, its well-known folders, SD cards, the app's
// own folders and the root of the file system.
struct Place {
    std::string label;
    std::string path;
};
std::vector<Place> places();

std::string storageRoot();     // /storage/emulated/0 on most phones, the home folder elsewhere
std::string scratchFolder();   // where archive entries are unpacked to be viewed or opened

// Reading shared storage needs permission, and which one depends on the Android version and
// on the app's target SDK (28 inside NativeForge, 35 when exported):
//  - classic: READ/WRITE_EXTERNAL_STORAGE, asked with a dialog (Android 10 and older, and the IDE);
//  - "All files access" (MANAGE_EXTERNAL_STORAGE): a switch in the system settings (exported apps on 11+).
enum class Access { Granted, Asking, Denied };

class StorageAccess {
public:
    void begin();    // at start: asks for the permission where a dialog applies
    void update();   // every frame: picks up the answer to the dialog
    void request();  // the "Allow" button: ask again, or open the settings page
    void refresh();  // back in the foreground: the switch may have changed
    void openAppSettings();

    Access state() const { return state_; }
    bool allFilesMode() const { return allFiles_; }
    // One sentence for the banner shown while access is missing.
    const char* explanation() const;

private:
    void ask(int step);

    Access state_ = Access::Granted;
    bool allFiles_ = false;
    int step_ = 0;  // classic mode: 0 while asking for READ, 1 for WRITE
};

// Handing a file to another app (Android: the host's FileOpener, a content:// URI).
enum class Handoff { Shown, NoApp, Failed, Unavailable };
Handoff openWith(const std::string& path);
Handoff share(const std::string& path);
const char* describe(Handoff result);

void copyToClipboard(const std::string& text);

}  // namespace inode::platform
