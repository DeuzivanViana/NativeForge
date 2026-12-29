#pragma once

#include <memory>

#include "engine/exporter.h"
#include "studio/session.h"
#include "ui/screen.h"

namespace claquete::ui {

// Settings, the export itself, and what to do with the movie. Lies over the editor.
class ExportSheet {
public:
    ExportSheet(Host& host, studio::Session& session, std::function<void()> close) : host_(host), session_(session), close_(std::move(close)) {}
    ~ExportSheet();

    void draw(Painter& p, const Rect& safe);
    void update();
    // True when it should go away itself.
    bool onBack();

private:
    enum class Step { Settings, Running, Done };

    void drawSettings(Painter& p, Rect rest);
    void drawRunning(Painter& p, Rect rest);
    void drawDone(Painter& p, Rect rest);
    void start();
    void finished(const Status& status);
    std::shared_ptr<const Pixels> picture() const;

    Host& host_;
    studio::Session& session_;
    std::function<void()> close_;
    Step step_ = Step::Settings;
    engine::ExportSettings settings_;
    Scroll sizes_, rates_, codecs_;
    std::string path_, place_;
    std::shared_ptr<std::string> found_ = std::make_shared<std::string>();  // where the gallery has it; the job writes it
    double startedSeconds_ = 0;
    std::unique_ptr<Job> job_;
};

}  // namespace claquete::ui
