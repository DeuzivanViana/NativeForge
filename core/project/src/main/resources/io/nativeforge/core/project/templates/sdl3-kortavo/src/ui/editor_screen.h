#pragma once

#include <memory>

#include "ui/desk.h"
#include "ui/export_screen.h"
#include "ui/panel.h"
#include "ui/preview_view.h"
#include "ui/settings_view.h"
#include "ui/timeline_view.h"
#include "ui/tool_bar.h"

namespace kortavo::ui {

// The editor: the movie above, the timeline and the tools below, a panel in their place while one is open.
class EditorScreen final : public Screen, private Desk {
public:
    EditorScreen(Host& host, std::string id, timeline::Project project);

    void update() override;
    void draw(Painter& p, const Rect& safe) override;
    bool onKey(Key key) override;
    void onText(std::string_view text) override;
    bool wantsKeyboard() const override;
    bool wantsWholeScreen() const override { return wide_ && !export_; }
    void onPause() override;
    void onGraphicsLost() override;

private:
    // Desk
    studio::Session& session() override { return session_; }
    Host& host() override { return host_; }
    void open(std::unique_ptr<Panel> panel) override;
    void closePanel() override;

    void drawBar(Painter& p, Rect rect);
    void jumpButton(Painter& p, const Rect& rect, Icon icon, int direction);
    void drawTransport(Painter& p, Rect rect);
    void drawPanel(Painter& p, Rect rect);
    void leave();
    void togglePlay();
    void toggleKeyframe();
    void openTransition(timeline::ClipId clip);
    void showSettings() override;
    void closeSettings();
    void drawSettings(Painter& p, Rect rect);

    Host& host_;
    studio::Session session_;
    PreviewView preview_;
    TimelineView timeline_;
    ToolBar tools_;
    std::unique_ptr<Panel> panel_;
    std::unique_ptr<ExportSheet> export_;
    std::unique_ptr<SettingsView> settings_;
    // Closed, but a finger that is still down may point at them.
    std::vector<std::unique_ptr<Panel>> oldPanels_;
    std::unique_ptr<ExportSheet> oldExport_;
    std::unique_ptr<SettingsView> oldSettings_;
    bool wide_ = false;  // only the movie
    std::shared_ptr<const Pixels> sampled_;
};

}  // namespace kortavo::ui
