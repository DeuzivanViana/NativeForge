#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "base/progress.h"
#include "engine/exporter.h"

namespace kortavo::engine {

// Small copies of large videos, only for the preview. A phone decodes one with a tenth of the work, and as every picture
// in it stands for itself, the playhead can jump and run backwards. The export never sees them: it reads the originals.
//
// They are made one after the other on a thread of its own, in a folder that can be deleted at any time.
class LightCopies {
public:
    enum class Wanted { None, ForLargeOnes, ForAll };

    // `ready` is called from the thread when another copy can be used. Without a folder there are none.
    LightCopies(const ExportTools& tools, std::string folder, std::function<void()> ready);
    ~LightCopies();
    LightCopies(const LightCopies&) = delete;
    LightCopies& operator=(const LightCopies&) = delete;

    void want(Wanted wanted);
    // The file the preview reads: a copy when there is one, which is otherwise made if it is worth it.
    std::string fileOf(const timeline::Asset& asset);
    // Stands still while the movie plays: the decoders are needed.
    void hold(bool held);
    // Ends what is being made and waits for it, to leave everything to an export. The next fileOf() goes on.
    void stop();
    // How far the one being made is, from 0 to 1. Nothing: none is.
    std::optional<float> progress() const;

private:
    struct Copy {
        std::string path;
        bool isReady = false, isWished = false, hasFailed = false;
    };

    bool isWorthIt(const timeline::Asset& asset) const;
    void work();
    Status make(const timeline::Asset& asset, const std::string& path, Progress& progress) const;

    const ExportTools tools_;
    const std::string folder_;
    const std::function<void()> ready_;

    mutable std::mutex mutex_;  // of everything below
    std::condition_variable changed_;
    Wanted wanted_ = Wanted::None;
    std::map<std::string, Copy> copies_;  // by the path of the original
    std::deque<timeline::Asset> wishes_;
    std::shared_ptr<Progress> current_;
    bool held_ = false, ends_ = false;
    std::thread thread_;
};

}  // namespace kortavo::engine
