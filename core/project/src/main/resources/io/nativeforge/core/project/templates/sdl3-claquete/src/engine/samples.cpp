#include "engine/samples.h"

#include <algorithm>

namespace claquete::engine {
namespace {

constexpr Color kGround = Color::fromHex(0x222529), kInk = Color::fromHex(0xE8EAED), kFirst = Color::fromHex(0x3B2A66), kWarm = Color::fromHex(0xFF9A5A);
constexpr float kMoment = 0.4f;  // of what moves

bool needsBase(SampleKind kind) { return kind == SampleKind::Filter || kind == SampleKind::Effect || kind == SampleKind::Transition; }

class OnePicture final : public media::FrameProvider {
public:
    explicit OnePicture(const std::shared_ptr<const Pixels>& pixels) {
        if (pixels && !pixels->empty()) frame_ = std::make_shared<media::PixelFrame>(*pixels);
    }
    media::FramePtr frame(timeline::ClipId, timeline::AssetId, Micros) override { return frame_; }
    float aspect() const { return static_cast<float>(frame_->width) / static_cast<float>(frame_->height); }
    bool empty() const { return frame_ == nullptr; }

private:
    media::FramePtr frame_;
};

render::Layer patternLayer(std::string_view pattern) {
    render::Layer layer;
    layer.source = render::PatternSource{std::string(pattern), kFirst, kWarm, kMoment};
    layer.width = layer.height = 1;
    layer.seconds = kMoment;
    return layer;
}

// The picture filling the square, or a gradient while there is none.
render::Layer baseLayer(const OnePicture& picture) {
    if (picture.empty()) return patternLayer("gradient");
    render::Layer layer;
    layer.source = render::MediaSource{timeline::AssetId{1}, 0};
    layer.height = std::max(1.0f, 1 / picture.aspect());
    layer.width = layer.height * picture.aspect();
    layer.seconds = kMoment;
    return layer;
}

render::FramePlan planFor(SampleKind kind, const std::string& id, const OnePicture& picture) {
    render::FramePlan plan;
    plan.background = kGround;
    switch (kind) {
        case SampleKind::Filter: {
            render::Layer layer = baseLayer(picture);
            layer.filter = {id, 1};
            plan.steps.push_back(render::DrawLayer{layer});
            break;
        }
        case SampleKind::Effect: {
            plan.steps.push_back(render::DrawLayer{baseLayer(picture)});
            render::ApplyEffect effect;
            effect.effect = {id, 0.8f};
            effect.seconds = kMoment;
            plan.steps.push_back(effect);
            break;
        }
        case SampleKind::Transition: plan.steps.push_back(render::DrawTransition{baseLayer(picture), patternLayer("glow"), id, 0.42f}); break;
        case SampleKind::Shape: {
            render::Layer layer;
            layer.source = render::ShapeSource{id, kInk};
            layer.width = layer.height = 0.6f;
            plan.steps.push_back(render::DrawLayer{layer});
            break;
        }
        case SampleKind::Backdrop: plan.steps.push_back(render::DrawLayer{patternLayer(id)}); break;
        case SampleKind::Font: {
            render::TextSource text;
            text.text = "Ag";
            text.style.font = id;
            text.style.size = 0.5f;
            text.style.bold = false;
            text.maxWidth = 2;
            render::Layer layer;
            layer.source = text;
            plan.steps.push_back(render::DrawLayer{layer});
            break;
        }
    }
    return plan;
}

}  // namespace

Samples::Samples(Graphics& graphics, std::function<void()> wake) : graphics_(graphics), wake_(std::move(wake)), thread_([this] { work(); }) {}

Samples::~Samples() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
    }
    wished_.notify_one();
    thread_.join();
}

void Samples::setBase(std::shared_ptr<const Pixels> base) {
    const std::lock_guard lock(mutex_);
    if (base == base_ || !base) return;
    base_ = std::move(base);
    std::erase_if(done_, [](const auto& entry) { return needsBase(entry.first.kind); });
    std::erase_if(wishes_, [](const Key& key) { return needsBase(key.kind); });
}

std::shared_ptr<const Pixels> Samples::get(SampleKind kind, std::string_view id) {
    const std::lock_guard lock(mutex_);
    const auto [slot, isNew] = done_.try_emplace(Key{kind, std::string(id)});
    if (isNew) {
        wishes_.push_back(slot->first);
        wished_.notify_one();
    }
    return slot->second;
}

void Samples::work() {
    std::unique_ptr<OffscreenPainter> painter;
    std::shared_ptr<const Pixels> base;
    OnePicture picture(nullptr);
    std::unique_lock lock(mutex_);
    while (true) {
        wished_.wait(lock, [this] { return ends_ || !wishes_.empty(); });
        if (ends_) return;
        const Key key = wishes_.front();
        wishes_.erase(wishes_.begin());
        const bool changed = base != base_;
        base = base_;
        lock.unlock();
        if (changed) picture = OnePicture(base);
        if (!painter) painter = graphics_.makeOffscreen();
        auto pixels = painter ? std::make_shared<const Pixels>(painter->paint(planFor(key.kind, key.id, picture), picture, kSide, kSide)) : nullptr;
        lock.lock();
        // Of an old picture by now: it was asked for again.
        const auto slot = done_.find(key);
        if (slot != done_.end() && (base == base_ || !needsBase(key.kind))) slot->second = std::move(pixels);
        lock.unlock();
        if (wake_) wake_();
        lock.lock();
    }
}

}  // namespace claquete::engine
