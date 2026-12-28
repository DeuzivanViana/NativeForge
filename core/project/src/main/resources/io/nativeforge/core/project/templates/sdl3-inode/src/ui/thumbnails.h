#pragma once

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "browser/phone.h"
#include "browser/place.h"
#include "ui/canvas.h"

namespace inode::ui {

// Small pictures of images and app packages for the lists. A thread of its own makes them, those asked for last first, as
// they are the ones on the screen; the latest few hundred are kept.
class Thumbnails {
public:
    // `wake` is called from the thread when a picture is ready to be shown.
    Thumbnails(PictureLoader& pictures, const browser::Services& services, std::function<void()> wake);
    ~Thumbnails();
    Thumbnails(const Thumbnails&) = delete;
    Thumbnails& operator=(const Thumbnails&) = delete;

    // The picture of a row, a square of `side` pixels, or null when it has none or is not ready yet. Ask with every frame.
    const Picture* of(const browser::Place& place, const browser::Row& row, int side, float radius);

    // Takes what the thread has finished. Between frames, as it may let go of old pictures.
    void update();
    // The graphics chip lost its textures: everything is made again when it is asked for.
    void forgetAll();

private:
    enum class Source { Image, PackageFile, InstalledApp };
    struct Order {
        std::string key, subject;  // subject: a path or a package name
        Source source;
        int side;
        float radius;
    };
    struct Made {
        std::string key;
        Pixels pixels;
    };
    struct Entry {
        std::unique_ptr<Picture> picture;  // null while it is being made, and when it cannot be made
        uint64_t lastAsked = 0;
    };

    void work();
    Pixels make(const Order& order) const;
    void forgetOldest();

    PictureLoader& pictures_;
    const browser::Services services_;
    std::function<void()> wake_;

    std::unordered_map<std::string, Entry> entries_;
    uint64_t asked_ = 0;

    std::mutex mutex_;  // guards the three below
    std::condition_variable changed_;
    std::vector<Order> orders_;
    std::vector<Made> made_;
    bool stopping_ = false;

    std::thread thread_;  // last: starts after everything above exists
};

}  // namespace inode::ui
