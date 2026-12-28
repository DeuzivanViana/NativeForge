#pragma once

#include "base/job.h"
#include "ui/layer.h"

namespace inode::ui {

// The progress of the running job, with Cancel. Nothing else reacts meanwhile.
class JobSheet final : public Layer {
public:
    explicit JobSheet(Job& job) : job_(job) {}

    void draw(Painter& painter) override;
    bool isOverlay() const override { return true; }
    bool onBack() override;
    bool isAnimating() const override { return true; }

private:
    Job& job_;
};

}  // namespace inode::ui
