// The phone doing the ESP32's work, with the same code: a replacement while there is none.
#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>

#include "vision/watcher.h"
#include "watch/analyzer.h"

namespace vigil::watch {

class LocalAnalyzer final : public Analyzer {
public:
    explicit LocalAnalyzer(Listener listener);
    ~LocalAnalyzer() override;

    bool isReady() const override;
    void submit(std::shared_ptr<const media::GrayPicture> picture, uint32_t time) override;
    void configure(const vision::DetectionSettings& settings) override;

private:
    void work();

    Listener listener_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    vision::DetectionSettings settings_;
    std::shared_ptr<const media::GrayPicture> waiting_;
    uint32_t time_ = 0;
    bool busy_ = false, stopping_ = false;
    std::thread thread_;
};

}  // namespace vigil::watch
