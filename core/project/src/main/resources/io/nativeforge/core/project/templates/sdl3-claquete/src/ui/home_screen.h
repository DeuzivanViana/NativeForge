#pragma once

#include <map>
#include <memory>

#include "storage/project_store.h"
#include "ui/screen.h"

namespace claquete::ui {

// The list of projects.
class HomeScreen final : public Screen {
public:
    explicit HomeScreen(Host& host);

    void update() override;
    void draw(Painter& p, const Rect& safe) override;

private:
    void reload();
    void create();
    void showMenu(const storage::ProjectSummary& project);
    void run(const Status& status);
    void drawCard(Painter& p, const Rect& rect, const storage::ProjectSummary& project);
    std::shared_ptr<const Pixels> coverOf(const storage::ProjectSummary& project);

    Host& host_;
    std::vector<storage::ProjectSummary> projects_;
    std::map<std::string, std::shared_ptr<const Pixels>> covers_;
    bool coversWereBusy_ = true;
    Scroll scroll_;
};

}  // namespace claquete::ui
