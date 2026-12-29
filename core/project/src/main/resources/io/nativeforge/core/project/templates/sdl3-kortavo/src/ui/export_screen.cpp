#include "ui/export_screen.h"

#include <array>
#include <cstdio>

#include "base/files.h"
#include "edit/operations.h"
#include "ui/export_choices.h"

namespace kortavo::ui {
namespace {

std::string sizeText(int64_t bytes) {
    char text[32];
    const double megabytes = static_cast<double>(bytes) / 1e6;
    std::snprintf(text, sizeof text, megabytes >= 1000 ? "%.1f GB" : megabytes >= 10 ? "%.0f MB" : "%.1f MB", megabytes >= 1000 ? megabytes / 1000 : megabytes);
    return text;
}

}  // namespace

ExportSheet::ExportSheet(Host& host, studio::Session& session, std::function<void()> close) : host_(host), session_(session), close_(std::move(close)) {
    const storage::Preferences& last = host_.tools().preferences.get();
    settings_ = {last.shortSide, last.framesPerSecond, last.quality, static_cast<media::VideoCodec>(last.codec)};
}

ExportSheet::~ExportSheet() {
    if (step_ != Step::Running) return;
    job_.reset();  // cancels it and waits
    session_.tools().phone.keepAwake(false);
}

void ExportSheet::update() {
    if (!job_ || !job_->finished()) return;
    const std::unique_ptr<Job> job = std::move(job_);
    job->complete();
}

bool ExportSheet::onBack() {
    if (step_ == Step::Running) {
        job_->progress().cancel();
        return false;
    }
    return true;
}

void ExportSheet::start() {
    host_.tools().preferences.change([this](storage::Preferences& last) {
        last.shortSide = settings_.shortSide;
        last.framesPerSecond = settings_.framesPerSecond;
        last.quality = settings_.quality;
        last.codec = static_cast<int>(settings_.codec);
    });
    session_.pause();
    session_.save();
    session_.stage().rest();
    const media::MovieFormat format = engine::formatFor(session_.project(), settings_);
    studio::Tools& tools = session_.tools();
    const std::string name = session_.project().name.empty() ? "Movie" : session_.project().name;
    path_ = files::freePath(tools.store.exportFolder(), files::nameOf(name) + ".mp4");
    tools.phone.keepAwake(true);
    step_ = Step::Running;
    startedSeconds_ = 0;
    found_->clear();
    job_ = std::make_unique<Job>(
        "Exporting",
        [&tools, project = session_.project(), format, path = path_, found = found_](Progress& progress) {
            Status status = engine::exportMovie(project, format, path, {tools.library, tools.writers, tools.graphics}, progress);
            // A movie the gallery refuses is still there: the user can keep it another way.
            if (status.ok() && !tools.phone.publish(path, progress, *found).ok()) found->clear();
            return status;
        },
        [this](const Status& status) { finished(status); }, tools.wake);
}

void ExportSheet::finished(const Status& status) {
    session_.tools().phone.keepAwake(false);
    step_ = status.ok() ? Step::Done : Step::Settings;
    place_ = *found_;
    if (!status.ok() && !status.wasCancelled()) host_.say(status.message());
}

std::shared_ptr<const Pixels> ExportSheet::picture() const {
    for (const timeline::Clip& clip : session_.project().main().clips) {
        const auto* media = clip.as<timeline::MediaContent>();
        const timeline::Asset* asset = media == nullptr ? nullptr : session_.project().asset(media->asset);
        if (asset != nullptr) return session_.previews().thumbnail(*asset, media->sourceStart);
    }
    return nullptr;
}

// ---------------------------------------------------------------- drawing

void ExportSheet::draw(Painter& p, const Rect& safe) {
    p.touch.cover();
    p.canvas.fill(p.view.screen, color::background, 0);
    p.onTap(p.view.screen, {});
    Rect rest = safe;
    Rect bar = rest.cutTop(p.u(size::bar));
    if (step_ != Step::Running) p.iconButton(bar.cutLeft(p.u(size::bar)), step_ == Step::Done ? Icon::Close : Icon::Back, close_);
    else bar.cutLeft(p.u(size::gutter));
    p.label(bar, step_ == Step::Settings ? "Export" : step_ == Step::Running ? "Exporting" : "Your movie is ready", Font::Title);
    const float width = std::min(rest.w, p.u(480));
    rest = Rect{rest.x + (rest.w - width) / 2, rest.y, width, rest.h}.inset(p.u(size::gutter), 0);
    rest.cutBottom(p.u(size::gutter));
    switch (step_) {
        case Step::Settings: drawSettings(p, rest); break;
        case Step::Running: drawRunning(p, rest); break;
        case Step::Done: drawDone(p, rest); break;
    }
}

void ExportSheet::drawSettings(Painter& p, Rect rest) {
    const media::MovieFormat format = engine::formatFor(session_.project(), settings_);
    const auto heading = [&](std::string_view text) { p.label(rest.cutTop(p.u(38)), text, Font::Small, color::muted); };
    heading("Resolution");
    p.chips(rest.cutTop(p.u(36)), kSideNames, placeOf(kSides, settings_.shortSide), sizes_, [this](int i) { settings_.shortSide = kSides[static_cast<size_t>(i)]; });
    heading("Frames per second");
    p.chips(rest.cutTop(p.u(36)), kRateNames, placeOf(kRates, settings_.framesPerSecond), rates_, [this](int i) { settings_.framesPerSecond = kRates[static_cast<size_t>(i)]; });
    heading("Format");
    p.chips(rest.cutTop(p.u(36)), kCodecNames, static_cast<int>(settings_.codec), codecs_, [this](int i) { settings_.codec = static_cast<media::VideoCodec>(i); });
    rest.cutTop(p.u(12));
    p.slider(rest.cutTop(p.u(44)), "Quality", settings_.quality, {0, 1, 0.5f}, percent(settings_.quality), [this](float to) { settings_.quality = to; }, [] {});

    p.button(rest.cutBottom(p.u(50)), "Export", [this] { start(); }, ButtonStyle::Accent, Icon::Export);
    rest.cutBottom(p.u(8));
    const std::string about = std::to_string(format.width) + " x " + std::to_string(format.height) + "  ·  " + clockText(session_.project().duration()) + "  ·  about " +
                              sizeText(engine::expectedSize(format, session_.project().duration()));
    p.label(rest.cutBottom(p.u(26)), about, Font::Body, color::muted, Side::Center);
    const std::string encoder = host_.tools().writers.encoderName(settings_.codec);
    if (!encoder.empty()) p.label(rest.cutBottom(p.u(22)), "Drawn by " + host_.tools().graphics.name() + ", written by " + encoder, Font::Small, color::faint, Side::Center);
}

void ExportSheet::drawRunning(Painter& p, Rect rest) {
    if (startedSeconds_ == 0) startedSeconds_ = p.seconds;
    const float part = job_ ? job_->progress().fraction() : 1;
    rest.cutTop(p.u(20));
    const float aspect = session_.project().canvas.aspect();
    const float height = std::min(rest.h * 0.5f, rest.w * 0.8f / aspect), width = height * aspect;
    const Rect shown = rest.cutTop(height);
    const Rect frame{shown.center().x - width / 2, shown.y, width, height};
    p.canvas.fill(frame, color::surface, p.u(radius::medium));
    if (const auto image = picture()) p.canvas.picture(image, frame, p.u(radius::medium));
    // The curtain rises as the movie gets done.
    p.canvas.fill({frame.x, frame.y, frame.w, frame.h * (1 - part)}, color::dim, p.u(radius::medium));
    p.label(rest.cutTop(p.u(56)), percent(part), Font::Title, color::text, Side::Center);
    const Rect bar = rest.cutTop(p.u(6));
    p.canvas.fill(bar, color::line, bar.h / 2);
    p.canvas.fill({bar.x, bar.y, std::max(bar.w * part, bar.h), bar.h}, color::accent, bar.h / 2);
    const double spent = p.seconds - startedSeconds_;
    const std::string left = part > 0.03f && spent > 2 ? "About " + clockText(fromSeconds(spent / part * (1 - part)) + kSecond) + " left" : "Keep the program open";
    p.label(rest.cutTop(p.u(38)), left, Font::Body, color::muted, Side::Center);
    p.button(rest.cutBottom(p.u(46)), job_ && job_->progress().cancelled() ? "Stopping…" : "Cancel", [this] {
        if (job_) job_->progress().cancel();
    });
    p.lookAgainIn(0.1f);  // the phone has better things to do
}

void ExportSheet::drawDone(Painter& p, Rect rest) {
    const Rect mark = rest.cutTop(p.u(150)).centered(p.u(84));
    p.canvas.fill(mark, color::accent, mark.w / 2);
    p.icon(mark, Icon::Check, color::onAccent, 44);
    p.label(rest.cutTop(p.u(30)), files::nameOf(path_), Font::Body, color::text, Side::Center);
    p.label(rest.cutTop(p.u(24)), place_.empty() ? "Not in the gallery yet: save it to a folder" : "Saved in " + place_, Font::Small, color::muted, Side::Center);
    p.button(rest.cutBottom(p.u(48)), "Back to the editor", close_);
    rest.cutBottom(p.u(10));
    Rect row = rest.cutBottom(p.u(48));
    const float half = (row.w - p.u(10)) / 2;
    p.button(row.cutLeft(half), "Save to…", [this] { host_.say(session_.tools().phone.saveAs(path_).message()); }, ButtonStyle::Plain, Icon::Save);
    p.button(row.cutRight(half), "Share", [this] { host_.say(session_.tools().phone.share(path_).message()); }, ButtonStyle::Accent, Icon::Share);
}

}  // namespace kortavo::ui
