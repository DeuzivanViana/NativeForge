// What only the phone can answer or do. Each interface is one service, so a part of the program depends only on
// the ones it uses, and tests can stand in for them.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "base/status.h"

namespace inode::browser {

// Storage the user knows by name: the internal storage, an SD card, a USB drive.
struct Volume {
    std::string name, path;
    bool removable = false;
};

class Storage {
public:
    virtual ~Storage() = default;
    virtual std::vector<Volume> volumes() const = 0;  // the first is the main one; never empty
    // Folders outside the volumes worth a shortcut, such as this program's own.
    virtual std::vector<Volume> shortcuts() const = 0;
    virtual std::string scratchFolder() const = 0;  // for files unpacked to be looked at

    // Whether this program may read the volumes. Android asks the user first.
    enum class Access { Granted, Asking, Denied };
    virtual Access access() const = 0;
    virtual std::string accessHint() const = 0;  // one sentence for the screen while access is missing
    virtual Status requestAccess() = 0;  // a failure when the question cannot even be asked
    virtual Status openAppSettings() = 0;
    // Tells the gallery and other apps about files that appeared, changed or went away.
    virtual void announceChanges(const std::vector<std::string>& paths) = 0;
};

class OtherApps {
public:
    virtual ~OtherApps() = default;
    virtual Status open(const std::string& path) = 0;
    virtual Status share(const std::string& path) = 0;
    virtual void copyText(const std::string& text) = 0;
    virtual std::string copiedText() const = 0;
};

struct PackageInfo {
    std::string label, id, version;
    int64_t versionCode = 0;
    int minSdk = 0, targetSdk = 0;
};

struct InstalledApp {
    PackageInfo info;
    std::string path;  // its main APK
    int parts = 1;     // how many APK files it is made of
    bool system = false;
    int64_t updated = 0;
};

class Packages {
public:
    virtual ~Packages() = default;
    // Nothing when the file is not a package Android can read, or there is no Android.
    virtual std::optional<PackageInfo> read(const std::string& path) const = 0;
    // Writes the app's icon to a PNG file.
    virtual Status saveIcon(const std::string& path, const std::string& png, int size) const = 0;
    virtual Status install(const std::string& path) = 0;

    // Slow enough to need a worker. Android may only show some of the apps: see seesAll().
    virtual std::vector<InstalledApp> installed() const = 0;
    virtual bool seesAll() const = 0;
    // Every APK file of an installed app, the main one first.
    virtual std::vector<std::string> parts(const std::string& id) const = 0;
    virtual Status saveInstalledIcon(const std::string& id, const std::string& png, int size) const = 0;
    virtual Status launch(const std::string& id) = 0;
    virtual Status showSettings(const std::string& id) = 0;
    // Has the system ask the user; the program is in front again after the answer.
    virtual Status uninstall(const std::string& id) = 0;
};

// The services handed to the parts of the program that need the phone.
struct Services {
    Storage& storage;
    OtherApps& apps;
    Packages& packages;
};

}  // namespace inode::browser
