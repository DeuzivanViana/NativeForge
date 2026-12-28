#pragma once

#include <memory>
#include <string>
#include <vector>

#include "base/progress.h"
#include "browser/row.h"
#include "files/operations.h"

namespace inode::browser {

class Place;
using PlacePtr = std::shared_ptr<const Place>;

struct ListOptions {
    bool showHidden = false;
};

struct Listing {
    std::vector<Row> rows;
    std::string error;    // why it could not be read
    std::string summary;  // free space, the format of an archive...
    bool ordered = false;  // the order says something: sorting must not change it
};

// Something a pane can show: a folder, the inside of an archive, search results, the recycle bin. Panes, actions
// and viewers only know this interface, so a new kind of place (a server, the installed apps...) needs a new
// subclass and a way to open it, and nothing else changes.
//
// Places never change once made, so worker threads can use them while the pane goes elsewhere.
class Place : public std::enable_shared_from_this<Place> {
public:
    enum class Kind { Folder, Archive, Search, RecycleBin, Apps };

    struct Exit {
        PlacePtr place;
        std::string reveal;  // the row that leads back in, to keep it on screen
    };

    virtual ~Place() = default;

    virtual Kind kind() const = 0;
    virtual std::string path() const = 0;   // "/sdcard/app.apk!/res/drawable", as JAR URLs write it
    virtual std::string title() const = 0;  // a short name for a tab
    virtual Listing list(const ListOptions& options) const = 0;

    // True when the system changes it without telling and listing it again costs little: panes keep looking.
    virtual bool changesByItself() const { return false; }

    // The place a folder row opens; null when it cannot be looked into.
    virtual PlacePtr enter(const Row& row) const = 0;
    // Where "up" goes; no place when there is nothing above.
    virtual Exit parent() const = 0;

    // The folder where new and copied files land; empty when the place is read-only.
    virtual std::string writableFolder() const { return {}; }

    // The path of a row that is a real file or folder; empty when it has to be unpacked first.
    virtual std::string realPath(const Row& row) const = 0;
    // Makes a real file out of a row without a realPath(): writes its contents to `target`.
    virtual Status unpack(const Row& row, const std::string& target, Progress& progress) const;

    // Names of the rows that exist in `destination` already.
    std::vector<std::string> conflicts(const std::vector<Row>& rows, const std::string& destination) const;
    // Copies rows, with everything inside them, to a real folder.
    virtual Status copyTo(const std::string& destination, const std::vector<Row>& rows, files::Conflict conflict, Progress& progress,
                          Report& report) const;

    // What the place knows about a row.
    virtual Facts describe(const Row& row) const = 0;
};

// The places from `place` up to the root, without `place` itself.
std::vector<PlacePtr> ancestorsOf(const Place& place);

}  // namespace inode::browser
