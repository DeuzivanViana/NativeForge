#pragma once

#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "engine/devices.h"

namespace kortavo::engine {

enum class SampleKind { Filter, Effect, Transition, Shape, Backdrop, Font, TextPreset };

// Small pictures that show what each entry of the catalogs does, painted by the same code as the movie, on a thread of
// their own.
class Samples {
public:
    static constexpr int kSide = 144;

    Samples(Graphics& graphics, std::function<void()> wake);
    ~Samples();

    // The picture that filters, effects and transitions are tried on.
    void setBase(std::shared_ptr<const Pixels> base);
    // Null until it is there.
    std::shared_ptr<const Pixels> get(SampleKind kind, std::string_view id);

private:
    struct Key {
        SampleKind kind;
        std::string id;
        auto operator<=>(const Key&) const = default;
    };

    void work();

    Graphics& graphics_;
    std::function<void()> wake_;
    std::mutex mutex_;  // of everything below
    std::condition_variable wished_;
    std::shared_ptr<const Pixels> base_;
    std::vector<Key> wishes_;
    std::map<Key, std::shared_ptr<const Pixels>> done_;
    bool ends_ = false;
    std::thread thread_;
};

}  // namespace kortavo::engine
