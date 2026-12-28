#pragma once

#include "browser/phone.h"
#include "browser/place.h"

namespace inode::browser {

// The apps on the phone, each shown as its main APK file. Refreshing drops the ones that are gone.
class AppsPlace final : public Place {
public:
    AppsPlace(std::vector<InstalledApp> apps, bool complete, PlacePtr from) : apps_(std::move(apps)), complete_(complete), from_(std::move(from)) {}

    Kind kind() const override { return Kind::Apps; }
    std::string path() const override { return "Installed apps"; }
    std::string title() const override { return "Apps"; }
    Listing list(const ListOptions& options) const override;
    // The system uninstalls an app some time after the user agreed.
    bool changesByItself() const override { return true; }
    PlacePtr enter(const Row&) const override { return nullptr; }
    Exit parent() const override { return {from_, {}}; }
    std::string realPath(const Row& row) const override;
    Facts describe(const Row& row) const override;

    // Null when the row is not one of these apps. The id of a row is the app's package name.
    const InstalledApp* find(const Row& row) const;

private:
    std::vector<InstalledApp> apps_;
    bool complete_;
    PlacePtr from_;
};

}  // namespace inode::browser
