// Who looks at the pictures: the ESP32, or the phone itself.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "link/messages.h"
#include "media/picture.h"

namespace vigil::watch {

struct AnalyzedFrame {
    link::Report report;
    std::shared_ptr<const media::GrayPicture> picture;  // what was looked at
    uint32_t roundTrip = 0;  // milliseconds from handing it over to the answer
};

class Analyzer {
public:
    using Listener = std::function<void(const AnalyzedFrame&)>;

    virtual ~Analyzer() = default;
    // True when it can take a picture now. A slow one is asked less often, so nothing piles up.
    virtual bool isReady() const = 0;
    // `time` is any clock in milliseconds. The answer goes to the listener, on another thread.
    virtual void submit(std::shared_ptr<const media::GrayPicture> picture, uint32_t time) = 0;
    virtual void configure(const vision::DetectionSettings& settings) = 0;
};

}  // namespace vigil::watch
