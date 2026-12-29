#include "timeline/animated.h"

#include <algorithm>
#include <cstdlib>

namespace claquete::timeline {
namespace {

float eased(Easing easing, float t) {
    switch (easing) {
        case Easing::Smooth: return t * t * (3 - 2 * t);
        case Easing::Linear: return t;
        case Easing::Hold: return 0;
    }
    return t;
}

}  // namespace

float Animated::at(Micros time) const {
    if (keys_.empty()) return base_;
    if (time <= keys_.front().at) return keys_.front().value;
    if (time >= keys_.back().at) return keys_.back().value;
    const auto next = std::upper_bound(keys_.begin(), keys_.end(), time, [](Micros t, const Keyframe& key) { return t < key.at; });
    const Keyframe& from = *(next - 1);
    const auto t = static_cast<float>(static_cast<double>(time - from.at) / static_cast<double>(next->at - from.at));
    return from.value + (next->value - from.value) * eased(from.easing, t);
}

void Animated::set(Micros time, float value) {
    if (keys_.empty()) base_ = value;
    else addKey({time, value});
}

void Animated::addKey(Keyframe key) {
    if (const Keyframe* near = keyAt(key.at)) {
        Keyframe& kept = keys_[static_cast<size_t>(near - keys_.data())];
        kept.value = key.value;
        return;
    }
    const auto place = std::upper_bound(keys_.begin(), keys_.end(), key.at, [](Micros t, const Keyframe& k) { return t < k.at; });
    keys_.insert(place, key);
}

const Keyframe* Animated::keyAt(Micros time) const {
    const Keyframe* best = nullptr;
    for (const Keyframe& key : keys_) {
        const Micros distance = std::llabs(key.at - time);
        if (distance <= kKeyframeReach && (best == nullptr || distance < std::llabs(best->at - time))) best = &key;
    }
    return best;
}

void Animated::removeKey(Micros time) {
    const Keyframe* key = keyAt(time);
    if (key == nullptr) return;
    base_ = key->value;
    keys_.erase(keys_.begin() + (key - keys_.data()));
}

void Animated::clearKeys(Micros time) {
    base_ = at(time);
    keys_.clear();
}

Animated Animated::from(Micros time) const {
    Animated part(at(time));
    if (keys_.empty()) return part;
    const auto next = std::lower_bound(keys_.begin(), keys_.end(), time, [](const Keyframe& key, Micros t) { return key.at < t; });
    const bool between = next != keys_.begin() && next != keys_.end() && next->at > time;
    if (between) part.keys_.push_back({0, at(time), (next - 1)->easing});
    for (auto key = next; key != keys_.end(); ++key) part.keys_.push_back({key->at - time, key->value, key->easing});
    if (part.keys_.empty()) part.keys_.push_back({0, at(time)});
    return part;
}

Animated Animated::until(Micros time) const {
    Animated part(base_);
    if (keys_.empty()) return part;
    for (const Keyframe& key : keys_) {
        if (key.at < time) part.keys_.push_back(key);
    }
    if (part.keys_.size() < keys_.size()) part.keys_.push_back({time, at(time)});
    return part;
}

void Animated::stretch(double factor) {
    for (Keyframe& key : keys_) key.at = static_cast<Micros>(static_cast<double>(key.at) * factor);
}

}  // namespace claquete::timeline
