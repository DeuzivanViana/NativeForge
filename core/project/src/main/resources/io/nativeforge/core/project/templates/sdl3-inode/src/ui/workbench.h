#pragma once

#include <functional>
#include <memory>
#include <string>

#include "base/job.h"
#include "browser/browser.h"
#include "browser/phone.h"
#include "ui/canvas.h"
#include "ui/layer.h"

namespace inode::ui {

struct Features;
class Thumbnails;

enum class Tone { Info, Problem };

// What the program offers to its screens, dialogs and actions. App implements it.
class Workbench {
public:
    virtual ~Workbench() = default;

    virtual browser::Browser& browser() = 0;
    virtual const browser::Services& services() const = 0;
    virtual const Features& features() const = 0;
    virtual PictureLoader& pictures() = 0;
    virtual Thumbnails& thumbnails() = 0;

    virtual void show(std::unique_ptr<Layer> layer) = 0;
    // Safe to call from the layer itself: it is destroyed later.
    virtual void close(const Layer& layer) = 0;
    virtual void notify(std::string message, Tone tone = Tone::Info) = 0;

    // Runs `work` on a worker thread behind a progress sheet, then `done` here. One at a time.
    virtual void run(std::string title, Job::Work work, Job::Done done) = 0;
};

// Shows what went wrong, if anything did.
void notifyFailure(Workbench& bench, const Status& status);

// The usual ending of a job that only matters when it works: shows the error, or goes on with `next`.
Job::Done onSuccess(Workbench& bench, std::function<void()> next);

// Runs work that changes files, then reports "<verb> 3 items (1.2 MB)", and reads both panes again.
using FileWork = std::function<Status(Progress&, Report&)>;
void runFileWork(Workbench& bench, std::string title, std::string verb, FileWork work, std::function<void()> then = nullptr);

}  // namespace inode::ui
