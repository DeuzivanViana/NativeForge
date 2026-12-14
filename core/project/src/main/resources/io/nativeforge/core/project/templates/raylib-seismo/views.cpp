// The six screens: Sensors (the list with specifications), Scope (live traces, recording),
// FFT (spectrum and its peak), Stats (per channel and the sampling itself), Level and Compass.
// Immediate mode: each frame lays out and draws the screen and reacts to taps on what it drew.
#include "seismo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace seismo {

const int kRatesUs[4] = {200000, 66667, 20000, 0};  // Android's NORMAL, UI and GAME delays, then the fastest
const char* const kRateNames[4] = {"5 Hz", "15 Hz", "50 Hz", "Max"};
const float kWindows[4] = {1, 2, 5, 10};

namespace {

constexpr float kPi = 3.14159265f;
constexpr int kLevelPeriodUs = 20000;
const char* const kTabNames[] = {"Sensors", "Scope", "FFT", "Stats", "Level", "Compass"};

Scroll statsScroll;

const SensorInfo* scopeInfo(const App& app) {
    const auto& list = app.hub.list();
    return app.scopeSensor >= 0 && app.scopeSensor < static_cast<int>(list.size()) ? &list[app.scopeSensor] : nullptr;
}

bool hasMagnitude(const SensorInfo& info) { return info.channels >= 3 && info.type != 11 && info.type != 15 && info.type != 20; }

float channelValue(const std::array<float, kMaxChannels>& v, int channel) {
    if (channel != kMaxChannels) return v[channel];
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

const char* channelName(const SensorInfo& info, int channel) { return channel == kMaxChannels ? "|v|" : info.labels[channel]; }

std::vector<float> channelSeries(const History& h, size_t first, int channel) {
    std::vector<float> out;
    out.reserve(h.size() - first);
    for (size_t i = first; i < h.size(); i++) out.push_back(channelValue(h.values(i), channel));
    return out;
}

std::vector<int64_t> timeSeries(const History& h, size_t first) {
    std::vector<int64_t> out;
    out.reserve(h.size() - first);
    for (size_t i = first; i < h.size(); i++) out.push_back(h.time(i));
    return out;
}

// A round step (1, 2 or 5 times a power of ten) that cuts `range` into about `parts`.
double niceStep(double range, int parts) {
    if (range <= 0) return 1;
    const double raw = range / parts;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    const double f = raw / power;
    return (f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10) * power;
}

void emptyMessage(Rectangle area, const char* title, const char* detail) {
    drawText(title, area.x + area.width / 2, area.y + area.height * 0.4f, U(17), pal::text, Align::Center);
    drawText(detail, area.x + area.width / 2, area.y + area.height * 0.4f + U(28), U(13), pal::dim, Align::Center);
}

// ---------------------------------------------------------------- header, tabs, toast

void drawHeader(App& app, Rectangle bar) {
    DrawRectangleRec(bar, pal::panel);
    DrawRectangle(static_cast<int>(bar.x), static_cast<int>(bar.y + bar.height - 1), static_cast<int>(bar.width), 1, pal::line);
    const SensorInfo* info = scopeInfo(app);
    drawText("SEISMO", bar.x + U(14), bar.y + U(8), U(11), pal::accent);
    const Recording rec = app.hub.recording();
    float right = bar.x + bar.width - U(12);
    if (rec.active) {
        const bool blink = std::fmod(GetTime(), 1.0) < 0.6;
        std::string label = "REC  " + formatCount(rec.rows);
        drawText(label.c_str(), right, bar.y + U(17), U(13), pal::rec, Align::Right, true);
        right -= textWidth(label.c_str(), U(13), true) + U(14);
        if (blink) DrawCircleV({right + U(5), bar.y + U(24)}, U(5), pal::rec);
        right -= U(10);
    }
    std::string title = info != nullptr ? info->name : "Pick a sensor";
    if (app.tab == Tab::Sensors) title = "Sensors";
    else if (app.tab == Tab::Level) title = "Spirit level";
    else if (app.tab == Tab::Compass) title = "Compass";
    drawTextFit(title, bar.x + U(14), bar.y + U(22), U(15), pal::text, right - bar.x - U(24));
}

void drawTabs(App& app, Rectangle bar) {
    DrawRectangleRec(bar, pal::panel);
    DrawRectangle(static_cast<int>(bar.x), static_cast<int>(bar.y), static_cast<int>(bar.width), 1, pal::line);
    const int count = static_cast<int>(Tab::Count);
    const float w = bar.width / count;
    for (int i = 0; i < count; i++) {
        Rectangle r{bar.x + w * i, bar.y, w, bar.height};
        const bool on = static_cast<int>(app.tab) == i;
        drawText(kTabNames[i], r.x + w / 2, r.y + (r.height - U(12.5f)) / 2, U(12.5f), on ? pal::text : pal::dim, Align::Center);
        if (on) DrawRectangleRec({r.x + U(10), r.y + 1, r.width - U(20), U(3)}, pal::accent);
        if (tapped(r) && !on) {
            app.tab = static_cast<Tab>(i);
            applyWanted(app);
        }
    }
}

void drawToast(App& app, float bottom) {
    if (GetTime() > app.toastUntil || app.toast.empty()) return;
    const float size = U(13);
    const float w = std::min(ui.width - U(24), textWidth(app.toast.c_str(), size) + U(28));
    Rectangle r{(ui.width - w) / 2, bottom - U(52), w, U(36)};
    DrawRectangleRounded(r, 1.0f, 12, Color{38, 46, 60, 245});
    drawTextFit(app.toast, r.x + U(14), r.y + (r.height - size) / 2, size, pal::text, r.width - U(28));
}

// ---------------------------------------------------------------- Sensors

void drawSensors(App& app, Rectangle area) {
    const auto& list = app.hub.list();
    if (list.empty()) {
        emptyMessage(area, "No sensors", "This device reports no sensors to apps.");
        return;
    }
    const float row = U(74);
    Rectangle content{area.x, area.y, area.width, area.height};
    app.listScroll.content = row * list.size() + U(44);
    app.listScroll.update(content);
    beginClip(content);
    float y = area.y - app.listScroll.offset;
    std::string count = std::to_string(list.size()) + " sensors on this device. Tap one to watch it.";
    drawText(count.c_str(), area.x + U(14), y + U(14), U(13), pal::dim);
    y += U(44);
    for (const SensorInfo& s : list) {
        Rectangle r{area.x + U(10), y, area.width - U(20), row - U(8)};
        y += row;
        if (r.y > area.y + area.height || r.y + r.height < area.y) continue;
        const bool selected = s.index == app.scopeSensor;
        panel(r, selected ? Color{20, 40, 52, 255} : pal::panel, 10);
        if (selected) DrawRectangleRoundedLinesEx(r, 0.25f, 8, std::max(1.0f, U(1)), fade(pal::accent, 0.6f));
        drawTextFit(s.name, r.x + U(12), r.y + U(8), U(14.5f), s.streamable() ? pal::text : pal::dim, r.width - U(24));
        drawTextFit(s.typeName + (s.vendor.empty() ? "" : "  \xc2\xb7  " + s.vendor), r.x + U(12), r.y + U(28), U(12), pal::dim, r.width - U(24));
        // Specification chips.
        std::vector<std::string> chips;
        if (s.reporting == Reporting::OneShot) chips.push_back("trigger only");
        else if (s.reporting == Reporting::OnChange) chips.push_back("on change");
        else if (s.maxRateHz() > 0) chips.push_back("max " + formatValue(s.maxRateHz(), 3) + " Hz");
        if (s.resolution > 0) chips.push_back("res " + formatValue(s.resolution, 2) + (*s.unit ? std::string(" ") + s.unit : ""));
        if (s.fifoMax > 0) chips.push_back("FIFO " + formatCount(static_cast<uint64_t>(s.fifoMax)));
        if (s.wakeUp) chips.push_back("wake-up");
        float x = r.x + U(12);
        for (const std::string& c : chips) {
            const float w = textWidth(c.c_str(), U(11), true) + U(12);
            if (x + w > r.x + r.width - U(8)) break;
            DrawRectangleRounded({x, r.y + U(47), w, U(18)}, 1.0f, 8, pal::raised);
            drawText(c.c_str(), x + U(6), r.y + U(50), U(11), pal::dim, Align::Left, true);
            x += w + U(6);
        }
        if (tapped(r)) {
            if (!s.streamable()) {
                showToast(app, "A trigger sensor fires once; it cannot be streamed");
            } else {
                selectScopeSensor(app, s.index);
                app.tab = Tab::Scope;
                applyWanted(app);
            }
        }
    }
    endClip();
}

// ---------------------------------------------------------------- Scope

struct Range {
    double low, high;
};

Range valueRange(const App& app, const SensorInfo& info, size_t first) {
    double low = INFINITY, high = -INFINITY;
    for (int c = 0; c <= kMaxChannels; c++) {
        if (!app.visible[c] || (c < kMaxChannels && c >= info.channels) || (c == kMaxChannels && !hasMagnitude(info))) continue;
        for (size_t i = first; i < app.history.size(); i++) {
            const double v = channelValue(app.history.values(i), c);
            low = std::min(low, v);
            high = std::max(high, v);
        }
    }
    if (!std::isfinite(low)) return {-1, 1};
    // A flat signal still gets a readable scale: at least a few steps of the sensor's resolution.
    const double minimum = std::max(4.0 * info.resolution, 1e-6 * std::max(std::fabs(low), std::fabs(high)) + 1e-9);
    if (high - low < minimum) {
        const double mid = (high + low) / 2;
        low = mid - minimum / 2;
        high = mid + minimum / 2;
    }
    const double margin = (high - low) * 0.08;
    return {low - margin, high + margin};
}

void drawScopePlot(const App& app, const SensorInfo& info, Rectangle area, size_t first) {
    DrawRectangleRec(area, pal::panel);
    const double window = kWindows[app.windowChoice];
    const History& h = app.history;
    if (first >= h.size()) {
        emptyMessage(area, "Waiting for readings", info.reporting == Reporting::OnChange ? "This sensor reports only when its value changes." : "Readings appear here as they arrive.");
        return;
    }
    const Range range = valueRange(app, info, first);
    const float left = area.x + U(52), right = area.x + area.width - U(8);
    const float top = area.y + U(8), bottom = area.y + area.height - U(22);
    auto yOf = [&](double v) { return static_cast<float>(bottom - (v - range.low) / (range.high - range.low) * (bottom - top)); };
    const int64_t newest = h.time(h.size() - 1);
    auto xOf = [&](int64_t t) { return static_cast<float>(right - (static_cast<double>(newest - t) / 1e9) / window * (right - left)); };

    // Grid: values on round steps, time in seconds before now.
    const double step = niceStep(range.high - range.low, 4);
    for (double v = std::ceil(range.low / step) * step; v <= range.high; v += step) {
        const float y = yOf(v);
        DrawLineEx({left, y}, {right, y}, 1, std::fabs(v) < step / 2 ? pal::line : pal::grid);
        drawText(formatValue(std::fabs(v) < step / 1e6 ? 0 : v, 3).c_str(), left - U(6), y - U(6), U(11), pal::dim, Align::Right, true);
    }
    const double tick = window <= 1 ? 0.25 : window <= 2 ? 0.5 : window <= 5 ? 1 : 2;
    for (double s = 0; s <= window + 1e-9; s += tick) {
        const float x = static_cast<float>(right - s / window * (right - left));
        DrawLineEx({x, top}, {x, bottom}, 1, pal::grid);
        char label[16];
        std::snprintf(label, sizeof label, s == 0 ? "now" : "-%g s", s);
        drawText(label, x, bottom + U(5), U(11), pal::dim, Align::Center, true);
    }

    // Traces: a polyline while there are few readings per pixel, else a min/max band per column.
    BeginScissorMode(static_cast<int>(left), static_cast<int>(top) - 2, static_cast<int>(right - left) + 1, static_cast<int>(bottom - top) + 4);
    const size_t count = h.size() - first;
    const int columns = std::max(1, static_cast<int>(right - left));
    const float thick = std::max(1.5f, U(1.4f));
    for (int c : {kMaxChannels, 0, 1, 2, 3, 4, 5}) {  // the magnitude underneath
        if (!app.visible[c] || (c < kMaxChannels && c >= info.channels) || (c == kMaxChannels && !hasMagnitude(info))) continue;
        const Color color = channelColor(c);
        if (count <= static_cast<size_t>(columns) * 2) {
            std::vector<Vector2> points;
            points.reserve(count + 1);
            for (size_t i = first; i < h.size(); i++) {
                const Vector2 p{xOf(h.time(i)), yOf(channelValue(h.values(i), c))};
                // On-change sensors hold their value until the next reading: draw steps.
                if (info.reporting == Reporting::OnChange && !points.empty()) points.push_back({p.x, points.back().y});
                points.push_back(p);
            }
            if (info.reporting == Reporting::OnChange && !points.empty()) points.push_back({right, points.back().y});
            if (points.size() >= 2) DrawSplineLinear(points.data(), static_cast<int>(points.size()), thick, color);
            if (count < 60)
                for (const Vector2& p : points) DrawCircleV(p, thick * 1.3f, color);
        } else {
            std::vector<float> low(columns, INFINITY), high(columns, -INFINITY);
            for (size_t i = first; i < h.size(); i++) {
                const int col = std::clamp(static_cast<int>(xOf(h.time(i)) - left), 0, columns - 1);
                const float v = channelValue(h.values(i), c);
                low[col] = std::min(low[col], v);
                high[col] = std::max(high[col], v);
            }
            float lastY = NAN;
            for (int col = 0; col < columns; col++) {
                if (!std::isfinite(low[col])) continue;
                const float x = left + col;
                float y0 = yOf(high[col]), y1 = yOf(low[col]);
                if (!std::isnan(lastY)) {  // join to the previous column
                    y0 = std::min(y0, lastY);
                    y1 = std::max(y1, lastY);
                }
                DrawRectangleRec({x, y0 - thick / 2, 1.5f, y1 - y0 + thick}, color);
                lastY = (yOf(high[col]) + yOf(low[col])) / 2;
            }
        }
    }
    EndScissorMode();
    if (*info.unit) drawText(info.unit, area.x + U(6), area.y + U(6), U(11), pal::dim, Align::Left, true);
}

void drawChannelChips(App& app, const SensorInfo& info, Rectangle row, bool live) {
    std::vector<int> channels;
    for (int c = 0; c < info.channels; c++) channels.push_back(c);
    if (hasMagnitude(info)) channels.push_back(kMaxChannels);
    const float gap = U(6);
    const float w = (row.width - gap * (channels.size() - 1)) / channels.size();
    const History& h = app.history;
    for (size_t i = 0; i < channels.size(); i++) {
        const int c = channels[i];
        Rectangle r{row.x + (w + gap) * i, row.y, w, row.height};
        const bool on = live ? app.visible[c] : app.spectrumChannel == c;
        const Color color = channelColor(c);
        panel(r, on ? fade(color, 0.16f) : pal::panel, 8);
        DrawRectangleRec({r.x, r.y + U(6), U(3), r.height - U(12)}, on ? color : pal::line);
        drawText(channelName(info, c), r.x + U(10), r.y + U(5), U(11), on ? color : pal::dim);
        if (h.size() > 0) {
            const std::string value = formatValue(channelValue(h.values(h.size() - 1), c), 4);
            drawTextFit(value, r.x + U(10), r.y + U(20), U(13), on ? pal::text : pal::dim, r.width - U(14), true);
        }
        if (tapped(r)) {
            if (live) app.visible[c] = !app.visible[c];
            else app.spectrumChannel = c;
        }
    }
}

// Chips in a row; returns the index tapped, or -1.
int chipRow(Rectangle row, const char* const* labels, int count, int selected, Color color) {
    const float gap = U(6);
    const float w = (row.width - gap * (count - 1)) / count;
    int hit = -1;
    for (int i = 0; i < count; i++)
        if (chip({row.x + (w + gap) * i, row.y, w, row.height}, labels[i], i == selected, color)) hit = i;
    return hit;
}

void drawRateLine(const App& app, const SensorInfo& info, float x, float y, float width) {
    const IntervalStats is = computeIntervals(timeSeries(app.history, app.history.firstWithin(2.0)));
    std::string text = info.typeName;
    if (is.count > 0) text += "   " + formatValue(is.rateHz, 4) + " Hz   \xcf\x83 " + formatValue(is.jitterMs, 2) + " ms";
    if (app.hold) text += "   HOLD";
    drawTextFit(text, x, y, U(12), app.hold ? pal::warn : pal::dim, width, true);
}

void drawScope(App& app, Rectangle area) {
    const SensorInfo* info = scopeInfo(app);
    if (info == nullptr) {
        emptyMessage(area, "No sensor selected", "Pick one in the Sensors tab.");
        return;
    }
    const float pad = U(10);
    const size_t first = app.history.firstWithin(kWindows[app.windowChoice]);
    drawRateLine(app, *info, area.x + pad, area.y + U(8), area.width - pad * 2);
    const float controls = U(44) + U(38) * 2 + U(40) + U(8);
    Rectangle plot{area.x + pad, area.y + U(28), area.width - pad * 2, area.height - U(28) - controls};
    drawScopePlot(app, *info, plot, first);
    float y = plot.y + plot.height + U(8);
    drawChannelChips(app, *info, {area.x + pad, y, area.width - pad * 2, U(38)}, true);
    y += U(44);
    static const char* const kWindowNames[] = {"1 s", "2 s", "5 s", "10 s"};
    const float half = (area.width - pad * 3) / 2;
    int hit = chipRow({area.x + pad, y, half, U(30)}, kWindowNames, 4, app.windowChoice, pal::accent);
    if (hit >= 0) app.windowChoice = hit;
    std::string fastest = info->maxRateHz() > 0 ? formatValue(info->maxRateHz(), 3) + " Hz" : "Max";
    const char* rates[] = {kRateNames[0], kRateNames[1], kRateNames[2], fastest.c_str()};
    hit = chipRow({area.x + pad * 2 + half, y, half, U(30)}, rates, 4, app.rateChoice, pal::accent);
    if (hit >= 0 && hit != app.rateChoice) {
        app.rateChoice = hit;
        app.history.clear();
        applyWanted(app);
    }
    y += U(38);
    const Recording rec = app.hub.recording();
    const float bw = (area.width - pad * 4) / 3;
    if (button({area.x + pad, y, bw, U(38)}, app.hold ? "Run" : "Hold", app.hold ? pal::warn : pal::raised, app.hold ? pal::bg : pal::text)) app.hold = !app.hold;
    if (button({area.x + pad * 2 + bw, y, bw, U(38)}, rec.active ? "Stop" : "Record", rec.active ? pal::rec : pal::raised, pal::text)) {
        if (rec.active) {
            app.hub.stopRecording();
            const Recording done = app.hub.recording();
            app.lastFile = done.path;
            showToast(app, "Saved " + formatCount(done.rows) + " rows to " + done.path.substr(done.path.rfind('/') + 1));
        } else {
            std::string error;
            if (app.hub.startRecording(app.scopeSensor, app.dataFolder, error)) showToast(app, "Recording to " + app.dataFolder);
            else showToast(app, "Cannot record: " + error);
        }
    }
    const bool canShare = !app.lastFile.empty() && !rec.active;
    if (button({area.x + pad * 3 + bw * 2, y, bw, U(38)}, "Share CSV", pal::raised, pal::text, canShare)) {
        if (!shareFile(app.lastFile)) showToast(app, "Sharing is not available here: the file is " + app.lastFile);
    }
    if (!rec.error.empty() && !rec.active && app.lastFile != rec.path) {  // the worker stopped it
        app.lastFile = rec.path;
        showToast(app, "Recording stopped: " + rec.error);
    }
}

// ---------------------------------------------------------------- FFT

void drawSpectrum(App& app, Rectangle area) {
    const SensorInfo* info = scopeInfo(app);
    if (info == nullptr) {
        emptyMessage(area, "No sensor selected", "Pick one in the Sensors tab.");
        return;
    }
    const float pad = U(10);
    drawChannelChips(app, *info, {area.x + pad, area.y + U(8), area.width - pad * 2, U(38)}, false);
    if (app.spectrumChannel < kMaxChannels && app.spectrumChannel >= info->channels) app.spectrumChannel = 0;
    if (app.spectrumChannel == kMaxChannels && !hasMagnitude(*info)) app.spectrumChannel = 0;

    const size_t first = app.history.firstWithin(kWindows[app.windowChoice]);
    const size_t count = app.history.size() - first;
    Rectangle plot{area.x + pad, area.y + U(130), area.width - pad * 2, area.height - U(130) - U(48)};
    if (count < 64) {
        DrawRectangleRec(plot, pal::panel);
        const std::string detail = formatCount(count) + " of 64 readings in the window: wait, or pick a longer window or a faster rate.";
        emptyMessage(plot, "Not enough readings yet", detail.c_str());
        return;
    }
    std::vector<double> times;
    times.reserve(count);
    for (size_t i = first; i < app.history.size(); i++) times.push_back(static_cast<double>(app.history.time(i) - app.history.time(first)) / 1e9);
    const double rate = times.back() > 0 ? static_cast<double>(count - 1) / times.back() : 0;
    const size_t n = fftSizeFor(count, 64, 4096);
    const Spectrum s = computeSpectrum(resampleUniform(times, channelSeries(app.history, first, app.spectrumChannel), rate, n), rate);
    if (s.amplitude.empty()) return;

    // The peak, large.
    char big[48], detail[160];
    std::snprintf(big, sizeof big, "%s Hz", formatValue(s.peakHz, 4).c_str());
    drawText(big, area.x + pad, area.y + U(54), U(34), pal::text);
    std::snprintf(detail, sizeof detail, "%s rpm   amplitude %s %s", formatValue(s.peakHz * 60, 4).c_str(), formatValue(s.peakAmplitude, 3).c_str(), info->unit);
    drawText(detail, area.x + pad, area.y + U(96), U(12.5f), pal::dim, Align::Left, true);
    std::snprintf(detail, sizeof detail, "N %zu  \xce\x94" "f %s Hz  Hann  at %s Hz", s.size, formatValue(s.binHz, 3).c_str(), formatValue(rate, 4).c_str());
    drawTextFit(detail, area.x + pad, area.y + U(112), U(11.5f), pal::dim, area.width - pad * 2 - U(70), true);
    if (chip({area.x + area.width - pad - U(60), area.y + U(60), U(60), U(28)}, "dB", app.spectrumDb, pal::accent)) app.spectrumDb = !app.spectrumDb;

    DrawRectangleRec(plot, pal::panel);
    const float left = plot.x + U(46), right = plot.x + plot.width - U(8), top = plot.y + U(8), bottom = plot.y + plot.height - U(22);
    const double nyquist = rate / 2;
    float peak = 1e-12f;
    for (size_t k = 1; k < s.amplitude.size(); k++) peak = std::max(peak, s.amplitude[k]);
    auto level = [&](float a) -> double { return app.spectrumDb ? 20 * std::log10(std::max(a, peak * 1e-5f) / peak) : a / peak; };
    const double low = app.spectrumDb ? -100 : 0, high = app.spectrumDb ? 0 : 1.05;
    auto yOf = [&](double v) { return static_cast<float>(bottom - (std::clamp(v, low, high) - low) / (high - low) * (bottom - top)); };
    auto xOf = [&](double hz) { return static_cast<float>(left + hz / nyquist * (right - left)); };
    // Grid.
    const double fStep = niceStep(nyquist, 5);
    for (double f = 0; f <= nyquist + 1e-9; f += fStep) {
        DrawLineEx({xOf(f), top}, {xOf(f), bottom}, 1, pal::grid);
        drawText(formatValue(f, 3).c_str(), xOf(f), bottom + U(5), U(11), pal::dim, Align::Center, true);
    }
    for (int i = 0; i <= 4; i++) {
        const double v = low + (high - low) * i / 4;
        DrawLineEx({left, yOf(v)}, {right, yOf(v)}, 1, pal::grid);
        const std::string label = app.spectrumDb ? formatValue(v, 3) + " dB" : formatValue(v * peak, 2);
        drawText(label.c_str(), left - U(5), yOf(v) - U(6), U(10.5f), pal::dim, Align::Right, true);
    }
    // Bars (or a line when there are more bins than pixels).
    const Color color = channelColor(app.spectrumChannel);
    std::vector<Vector2> points;
    for (size_t k = 0; k < s.amplitude.size(); k++) points.push_back({xOf(k * s.binHz), yOf(level(s.amplitude[k]))});
    for (const Vector2& p : points) DrawLineEx({p.x, bottom}, p, 1, fade(color, 0.25f));
    DrawSplineLinear(points.data(), static_cast<int>(points.size()), std::max(1.5f, U(1.3f)), color);
    const float px = xOf(s.peakHz), py = yOf(level(s.peakAmplitude));
    DrawTriangle({px, py - U(4)}, {px - U(6), py - U(14)}, {px + U(6), py - U(14)}, pal::text);
    drawText("Hz", right - U(4), top + U(4), U(11), pal::dim, Align::Right, true);
}

// ---------------------------------------------------------------- Stats

void drawStats(App& app, Rectangle area) {
    const SensorInfo* info = scopeInfo(app);
    if (info == nullptr) {
        emptyMessage(area, "No sensor selected", "Pick one in the Sensors tab.");
        return;
    }
    const float pad = U(12);
    const size_t first = app.history.firstWithin(kWindows[app.windowChoice]);
    statsScroll.content = U(560);
    statsScroll.update(area);
    beginClip(area);
    float y = area.y + U(10) - statsScroll.offset;
    char line[160];
    std::snprintf(line, sizeof line, "Last %g s of readings, in %s", kWindows[app.windowChoice], *info->unit ? info->unit : "the sensor's unit");
    drawText(line, area.x + pad, y, U(12.5f), pal::dim);
    y += U(26);

    // Per channel: mean, standard deviation, min, max, RMS.
    static const char* const kHeads[] = {"channel", "mean", "\xcf\x83", "min", "max", "rms"};
    const float labelW = U(48);
    const float col = (area.width - pad * 2 - labelW) / 5;
    for (int i = 1; i < 6; i++) drawText(kHeads[i], area.x + pad + labelW + col * (i - 1) + col / 2, y, U(11.5f), pal::dim, Align::Center);
    y += U(20);
    std::vector<int> channels;
    for (int c = 0; c < info->channels; c++) channels.push_back(c);
    if (hasMagnitude(*info)) channels.push_back(kMaxChannels);
    for (int c : channels) {
        const Stats st = computeStats(channelSeries(app.history, first, c));
        DrawRectangleRec({area.x + pad, y - U(4), area.width - pad * 2, U(26)}, pal::panel);
        DrawRectangleRec({area.x + pad, y - U(4), U(3), U(26)}, channelColor(c));
        drawText(channelName(*info, c), area.x + pad + U(10), y + U(2), U(12.5f), channelColor(c));
        const double values[] = {st.mean, st.stddev, st.min, st.max, st.rms};
        for (int i = 0; i < 5; i++) {
            const std::string text = st.count ? formatValue(values[i], 4) : "-";
            drawText(text.c_str(), area.x + pad + labelW + col * i + col / 2, y + U(2), U(12), pal::text, Align::Center, true);
        }
        y += U(30);
    }

    // The sampling itself: rate, interval and jitter, against the sensor's specification.
    y += U(14);
    drawText("Sampling", area.x + pad, y, U(14.5f), pal::text);
    y += U(26);
    const std::vector<int64_t> times = timeSeries(app.history, first);
    const IntervalStats is = computeIntervals(times);
    const std::string specified = info->maxRateHz() > 0 ? formatValue(info->maxRateHz(), 4) + " Hz" : "on change";
    const std::string requested = kRatesUs[app.rateChoice] > 0 ? formatValue(1e6 / kRatesUs[app.rateChoice], 3) + " Hz" : "fastest";
    const std::pair<const char*, std::string> facts[] = {
        {"Readings", formatCount(times.size())},
        {"Measured rate", is.count ? formatValue(is.rateHz, 5) + " Hz" : "-"},
        {"Asked for", requested},
        {"Sensor maximum", specified},
        {"Mean interval", is.count ? formatValue(is.meanMs, 4) + " ms" : "-"},
        {"Jitter (\xcf\x83)", is.count ? formatValue(is.jitterMs, 3) + " ms" : "-"},
        {"Longest gap", is.count ? formatValue(is.maxGapMs, 4) + " ms" : "-"},
    };
    for (const auto& f : facts) {
        drawText(f.first, area.x + pad, y, U(12.5f), pal::dim);
        drawText(f.second.c_str(), area.x + area.width - pad, y, U(12.5f), pal::text, Align::Right, true);
        y += U(21);
    }

    // Histogram of intervals: batching (FIFO) and missed readings show as extra bars.
    if (is.count >= 10) {
        y += U(10);
        drawText("Intervals between readings", area.x + pad, y, U(12.5f), pal::dim);
        y += U(20);
        Rectangle box{area.x + pad, y, area.width - pad * 2, U(110)};
        DrawRectangleRec(box, pal::panel);
        const int bins = 40;
        const double top = std::max(is.meanMs * 3, is.meanMs + 1e-3);
        std::vector<int> counts(bins, 0);
        int over = 0;
        for (size_t i = 1; i < times.size(); i++) {
            const double ms = static_cast<double>(times[i] - times[i - 1]) / 1e6;
            const int b = static_cast<int>(ms / top * bins);
            if (b >= bins) over++;
            else counts[std::max(b, 0)]++;
        }
        const int most = std::max(1, *std::max_element(counts.begin(), counts.end()));
        const float bw = (box.width - U(8)) / bins;
        for (int b = 0; b < bins; b++) {
            const float h = (box.height - U(26)) * counts[b] / most;
            DrawRectangleRec({box.x + U(4) + bw * b + 1, box.y + box.height - U(18) - h, bw - 2, h}, pal::accent);
        }
        drawText("0", box.x + U(4), box.y + box.height - U(15), U(10.5f), pal::dim, Align::Left, true);
        const std::string topLabel = formatValue(top, 3) + " ms" + (over ? "  +" + std::to_string(over) + " longer" : "");
        drawText(topLabel.c_str(), box.x + box.width - U(4), box.y + box.height - U(15), U(10.5f), pal::dim, Align::Right, true);
    }
    endClip();
}

// ---------------------------------------------------------------- Level

void drawLevel(App& app, Rectangle area) {
    if (app.levelSensor < 0) {
        emptyMessage(area, "No accelerometer", "A level needs the direction of gravity.");
        return;
    }
    if (!app.haveGravity) {
        emptyMessage(area, "Waiting for the sensor", app.hub.list()[app.levelSensor].name.c_str());
        return;
    }
    const LevelAngles a = levelAngles(app.gravity);
    const float cx = area.x + area.width / 2;
    const float radius = std::min(area.width * 0.4f, area.height * 0.3f);
    const float cy = area.y + U(24) + radius;
    char text[64];
    if (a.tilt > 60) {
        // Standing on an edge: a line level, how far the edge is from level.
        const float deviation = a.edge - std::round(a.edge / 90) * 90;
        const bool level = std::fabs(deviation) < 0.5f;
        const float angle = -deviation * kPi / 180;
        const Vector2 d{std::cos(angle) * radius, std::sin(angle) * radius};
        DrawLineEx({cx - radius, cy}, {cx + radius, cy}, 1, pal::line);
        DrawLineEx({cx - d.x, cy - d.y}, {cx + d.x, cy + d.y}, U(4), level ? pal::ok : pal::warn);
        std::snprintf(text, sizeof text, "%.1f\xc2\xb0", deviation);
        drawText(text, cx, cy + radius * 0.35f, U(40), level ? pal::ok : pal::text, Align::Center);
        drawText("Edge mode: hold the phone on one of its sides", cx, cy + radius * 0.35f + U(52), U(12.5f), pal::dim, Align::Center);
    } else {
        const float x = a.x - app.levelZero[0], y = a.y - app.levelZero[1];
        const bool level = std::hypot(x, y) < 0.5f;
        const float full = 15;  // degrees at the rim
        DrawCircleV({cx, cy}, radius, pal::panel);
        for (float ring : {1.0f, 5.0f, 10.0f, 15.0f}) DrawRingLines({cx, cy}, radius * ring / full - 1, radius * ring / full, 0, 360, 72, ring == 1 ? fade(pal::ok, 0.6f) : pal::line);
        DrawLineEx({cx - radius, cy}, {cx + radius, cy}, 1, pal::line);
        DrawLineEx({cx, cy - radius}, {cx, cy + radius}, 1, pal::line);
        // The bubble rises to the high side: +x when the right edge is up, and screen y is down.
        float bx = x / full * radius, by = -y / full * radius;
        const float distance = std::hypot(bx, by), limit = radius - U(18);
        if (distance > limit) {
            bx *= limit / distance;
            by *= limit / distance;
        }
        DrawCircleV({cx + bx, cy + by}, U(18), fade(level ? pal::ok : pal::warn, 0.85f));
        DrawCircleLinesV({cx + bx, cy + by}, U(18), pal::text);
        std::snprintf(text, sizeof text, "%.1f\xc2\xb0", std::hypot(x, y));
        drawText(text, cx, cy + radius + U(14), U(40), level ? pal::ok : pal::text, Align::Center);
        std::snprintf(text, sizeof text, "x %+.1f\xc2\xb0   y %+.1f\xc2\xb0", x, y);
        drawText(text, cx, cy + radius + U(66), U(14), pal::dim, Align::Center, true);
    }
    const float by = area.y + area.height - U(54);
    const float bw = (area.width - U(36)) / 2;
    if (button({area.x + U(12), by, bw, U(42)}, "Set zero here", pal::raised, pal::text)) {
        app.levelZero[0] = a.x;
        app.levelZero[1] = a.y;
        showToast(app, "Zero set: the level now measures from this surface");
    }
    if (button({area.x + U(24) + bw, by, bw, U(42)}, "Reset zero", pal::raised, pal::text, app.levelZero[0] != 0 || app.levelZero[1] != 0)) {
        app.levelZero[0] = app.levelZero[1] = 0;
    }
    const std::string source = "Using " + app.hub.list()[app.levelSensor].name;
    drawTextFit(source, area.x + U(12), by - U(22), U(11.5f), pal::dim, area.width - U(24));
}

// ---------------------------------------------------------------- Compass

void drawCompass(App& app, Rectangle area) {
    if (app.compassMagnet < 0 || app.compassGravity < 0) {
        emptyMessage(area, "No magnetometer", "A compass needs a magnetic field sensor.");
        return;
    }
    float heading = 0, dip = 0;
    if (!app.haveGravity || !app.haveMagnet || !compassHeading(app.gravity, app.magnet, heading, dip)) {
        emptyMessage(area, "Waiting for the sensors", "Hold the phone still for a moment.");
        return;
    }
    const float cx = area.x + area.width / 2;
    const float radius = std::min(area.width * 0.42f, area.height * 0.32f);
    const float cy = area.y + U(30) + radius;
    DrawCircleV({cx, cy}, radius, pal::panel);
    DrawRingLines({cx, cy}, radius - 1, radius, 0, 360, 96, pal::line);
    // The dial turns so that north on it points to north; the top edge marker stays.
    for (int d = 0; d < 360; d += 5) {
        const float angle = (d - heading - 90) * kPi / 180;
        const float inner = radius - (d % 30 == 0 ? U(18) : d % 10 == 0 ? U(11) : U(6));
        const Vector2 dir{std::cos(angle), std::sin(angle)};
        DrawLineEx({cx + dir.x * inner, cy + dir.y * inner}, {cx + dir.x * (radius - U(2)), cy + dir.y * (radius - U(2))}, d % 30 == 0 ? U(2) : 1, d == 0 ? pal::rec : pal::dim);
        if (d % 30 == 0) {
            static const char* const kCardinal[] = {"N", "E", "S", "W"};
            const char* label = d % 90 == 0 ? kCardinal[d / 90] : nullptr;
            char number[12];
            std::snprintf(number, sizeof number, "%d", d);
            const float size = label ? U(18) : U(11.5f);
            const float r = radius - U(36);
            drawText(label ? label : number, cx + dir.x * r, cy + dir.y * r - size / 2, size, d == 0 ? pal::rec : label ? pal::text : pal::dim, Align::Center);
        }
    }
    DrawTriangle({cx, cy - radius - U(2)}, {cx - U(9), cy - radius - U(18)}, {cx + U(9), cy - radius - U(18)}, pal::accent);
    char text[64];
    std::snprintf(text, sizeof text, "%.0f\xc2\xb0", heading);
    drawText(text, cx, cy - U(26), U(40), pal::text, Align::Center);
    drawText(compassPoint(heading), cx, cy + U(18), U(16), pal::accent, Align::Center);

    const float field = std::sqrt(app.magnet[0] * app.magnet[0] + app.magnet[1] * app.magnet[1] + app.magnet[2] * app.magnet[2]);
    float y = cy + radius + U(16);
    std::snprintf(text, sizeof text, "Field %.1f \xc2\xb5T   dip %.0f\xc2\xb0", field, dip);
    drawText(text, cx, y, U(14), pal::text, Align::Center, true);
    y += U(24);
    // Earth's field is 25 to 65 µT; much more or less means metal, a magnet or a bad calibration.
    if (field < 20 || field > 70) {
        drawText("Magnetic interference: move away from metal,", cx, y, U(12.5f), pal::warn, Align::Center);
        drawText("or wave the phone in a figure 8 to calibrate.", cx, y + U(17), U(12.5f), pal::warn, Align::Center);
    } else {
        drawText("Magnetic north, tilt compensated", cx, y, U(12.5f), pal::dim, Align::Center);
    }
}

}  // namespace

// ---------------------------------------------------------------- shared

void History::push(const Sample& s) {
    times_[head_] = s.time;
    values_[head_] = s.v;
    head_ = (head_ + 1) % times_.size();
    size_ = std::min(size_ + 1, times_.size());
}

size_t History::firstWithin(double seconds) const {
    if (size_ == 0) return 0;
    const int64_t limit = time(size_ - 1) - static_cast<int64_t>(seconds * 1e9);
    size_t low = 0, high = size_ - 1;  // binary search: times only grow
    while (low < high) {
        const size_t mid = (low + high) / 2;
        if (time(mid) < limit) low = mid + 1;
        else high = mid;
    }
    return low;
}

void showToast(App& app, std::string text) {
    app.toast = std::move(text);
    app.toastUntil = GetTime() + 3.5;
}

void selectScopeSensor(App& app, int index) {
    app.scopeSensor = index;
    app.history.clear();
    app.hold = false;
    const SensorInfo* info = scopeInfo(app);
    app.visible.fill(true);
    app.spectrumChannel = info != nullptr && hasMagnitude(*info) ? kMaxChannels : 0;
}

void applyWanted(App& app) {
    std::vector<std::pair<int, int>> wanted;
    const bool recording = app.hub.recording().active;
    switch (app.tab) {
        case Tab::Scope:
        case Tab::Spectrum:
        case Tab::Stats:
            wanted.push_back({app.scopeSensor, kRatesUs[app.rateChoice]});
            break;
        case Tab::Level:
            if (recording) wanted.push_back({app.scopeSensor, kRatesUs[app.rateChoice]});
            wanted.push_back({app.levelSensor, kLevelPeriodUs});
            break;
        case Tab::Compass:
            if (recording) wanted.push_back({app.scopeSensor, kRatesUs[app.rateChoice]});
            wanted.push_back({app.compassGravity, kLevelPeriodUs});
            wanted.push_back({app.compassMagnet, kLevelPeriodUs});
            break;
        default:
            if (recording) wanted.push_back({app.scopeSensor, kRatesUs[app.rateChoice]});
            break;
    }
    app.hub.want(wanted);
}

void absorb(App& app) {
    app.hub.drain(app.incoming);
    const auto& list = app.hub.list();
    const int gravityType = app.tab == Tab::Compass ? (app.compassGravity >= 0 ? list[app.compassGravity].type : -1)
                                                    : (app.levelSensor >= 0 ? list[app.levelSensor].type : -1);
    const int magnetType = app.compassMagnet >= 0 ? list[app.compassMagnet].type : -1;
    for (const Sample& s : app.incoming) {
        if (s.sensor < 0 || s.sensor >= static_cast<int>(list.size())) continue;
        if (s.sensor == app.scopeSensor && !app.hold) app.history.push(s);
        const int type = list[s.sensor].type;
        if (type == gravityType) {
            // The gravity sensor is already filtered; raw acceleration needs a low-pass.
            const float k = type == 9 ? 0.3f : 0.12f;
            for (int i = 0; i < 3; i++) app.gravity[i] = app.haveGravity ? app.gravity[i] + (s.v[i] - app.gravity[i]) * k : s.v[i];
            app.haveGravity = true;
        }
        if (type == magnetType) {
            for (int i = 0; i < 3; i++) app.magnet[i] = app.haveMagnet ? app.magnet[i] + (s.v[i] - app.magnet[i]) * 0.15f : s.v[i];
            app.haveMagnet = true;
        }
    }
}

void drawApp(App& app) {
    ClearBackground(pal::bg);
    const float header = U(50), tabs = U(52);
    drawHeader(app, {0, 0, ui.width, header});
    Rectangle content{0, header, ui.width, ui.height - header - tabs};
    switch (app.tab) {
        case Tab::Sensors: drawSensors(app, content); break;
        case Tab::Scope: drawScope(app, content); break;
        case Tab::Spectrum: drawSpectrum(app, content); break;
        case Tab::Stats: drawStats(app, content); break;
        case Tab::Level: drawLevel(app, content); break;
        case Tab::Compass: drawCompass(app, content); break;
        default: break;
    }
    drawTabs(app, {0, ui.height - tabs, ui.width, tabs});
    drawToast(app, ui.height - tabs);
}

}  // namespace seismo
