// The viewers: pictures (SDL3_image, with pinch zoom), text (wrapped, with line numbers) and
// any file as a hex dump (read on demand, so even a 4 GB file opens at once).
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>

#include "app.h"

namespace inode {

using ui::Elide;
using ui::Font;
using ui::Rect;
namespace color = ui::color;

namespace {

constexpr float kViewerBar = 52;     // layout units
constexpr float kViewerButtons = 54;
constexpr size_t kTextLimit = 4u << 20;  // the text viewer shows the first 4 MB

}  // namespace

// ---------------------------------------------------------------- shared

Rect App::viewerArea() const {
    float top = safe_.y + kViewerBar * unit_, bottom = safe_.bottom() - kViewerButtons * unit_;
    return {safe_.x, top, safe_.w, bottom - top};
}

void App::drawViewerBar(const std::string& title, const std::string& details) {
    Rect bar{safe_.x, safe_.y, safe_.w, kViewerBar * unit_};
    canvas_.fill({0, 0, width_, bar.bottom()}, ui::withAlpha(color::surface, 0.92f));
    canvas_.hline(bar.x, bar.bottom() - 1, bar.w, color::line);
    Rect back{bar.x, bar.y, canvas_.u(48), bar.h};
    canvas_.labelIn(back, Font::Title, "\xE2\x80\xB9", color::text);  // ‹
    canvas_.onTap(back, [this] { closeViewer(); });
    float x = back.right(), room = bar.right() - x - canvas_.u(12);
    canvas_.label(Font::Body, title, x, bar.y + canvas_.u(8), color::bright, room, Elide::Middle);
    canvas_.label(Font::Small, details, x, bar.y + canvas_.u(10) + text_.height(Font::Body), color::muted, room);
}

void App::drawViewerButtons(std::vector<Choice> buttons) {
    Rect bar{safe_.x, safe_.bottom() - kViewerButtons * unit_, safe_.w, kViewerButtons * unit_};
    canvas_.fill({0, bar.y, width_, height_ - bar.y}, ui::withAlpha(color::surface, 0.92f));
    canvas_.hline(bar.x, bar.y, bar.w, color::line);
    if (buttons.empty()) return;
    float gap = canvas_.u(6), pad = canvas_.u(8);
    float w = (bar.w - 2 * pad - gap * static_cast<float>(buttons.size() - 1)) / static_cast<float>(buttons.size());
    float x = bar.x + pad;
    for (auto& button : buttons) {
        canvas_.button({x, bar.y + canvas_.u(8), w, bar.h - canvas_.u(16)}, button.label, std::move(button.action), false, button.enabled);
        x += w + gap;
    }
}

void App::closeViewer() {
    if (image_.texture != nullptr) SDL_DestroyTexture(image_.texture);
    image_ = Image{};
    textView_ = TextView{};
    hex_ = HexView{};
    screen_ = Screen::Browser;
    dragOffset_ = nullptr;
    flingVelocity_ = 0;
}

void App::viewerKey(SDL_Keycode code) {
    float* scroll = screen_ == Screen::Text ? &textView_.scroll : screen_ == Screen::Hex ? &hex_.scroll : nullptr;
    float page = viewerArea().h * 0.9f, line = text_.height(Font::Small) * 1.3f;
    switch (code) {
        case SDLK_AC_BACK:
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE: closeViewer(); return;
        case SDLK_LEFT: if (screen_ == Screen::Image) stepImage(-1); return;
        case SDLK_RIGHT: if (screen_ == Screen::Image) stepImage(1); return;
        case SDLK_UP: if (scroll) *scroll = std::max(0.0f, *scroll - line); return;
        case SDLK_DOWN: if (scroll) *scroll += line; return;
        case SDLK_PAGEUP: if (scroll) *scroll = std::max(0.0f, *scroll - page); return;
        case SDLK_PAGEDOWN: if (scroll) *scroll += page; return;
        case SDLK_HOME: if (scroll) *scroll = 0; return;
        case SDLK_END: if (scroll) *scroll = 1e30f; return;  // clamped by the next frame's scroll area
        default: return;
    }
}

// ---------------------------------------------------------------- pictures

void App::viewImage(const std::string& path, std::vector<std::string> siblings) {
    closeViewer();
    if (siblings.empty()) siblings.push_back(path);
    auto at = std::find(siblings.begin(), siblings.end(), path);
    if (at == siblings.end()) {
        siblings = {path};
        at = siblings.begin();
    }
    image_.index = static_cast<size_t>(at - siblings.begin());
    image_.siblings = std::move(siblings);
    viewPath_ = path;
    screen_ = Screen::Image;
    loadImage();
}

void App::loadImage() {
    if (image_.texture != nullptr) SDL_DestroyTexture(image_.texture);
    image_.texture = nullptr;
    image_.error.clear();
    files::Item item;
    image_.bytes = files::stat(viewPath_, item).ok() ? item.size : 0;
    SDL_Surface* surface = IMG_Load(viewPath_.c_str());
    if (surface == nullptr) {
        image_.error = std::string("Cannot decode this picture: ") + SDL_GetError();
        return;
    }
    image_.originalW = surface->w;
    image_.originalH = surface->h;
    // GPUs limit texture sizes (often 4096 or 8192 pixels): scale bigger photos down to fit.
    auto limit = static_cast<int>(SDL_GetNumberProperty(SDL_GetRendererProperties(renderer_), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 4096));
    if (surface->w > limit || surface->h > limit) {
        double scale = static_cast<double>(limit) / std::max(surface->w, surface->h);
        SDL_Surface* scaled = SDL_ScaleSurface(surface, std::max(1, static_cast<int>(surface->w * scale)),
                                               std::max(1, static_cast<int>(surface->h * scale)), SDL_SCALEMODE_LINEAR);
        if (scaled != nullptr) {
            SDL_DestroySurface(surface);
            surface = scaled;
        }
    }
    image_.texture = SDL_CreateTextureFromSurface(renderer_, surface);
    SDL_DestroySurface(surface);
    if (image_.texture == nullptr) {
        image_.error = std::string("Cannot show this picture: ") + SDL_GetError();
        return;
    }
    SDL_GetTextureSize(image_.texture, &image_.w, &image_.h);
    fitImage();
}

void App::fitImage() {
    if (image_.texture == nullptr || image_.w <= 0 || image_.h <= 0) return;
    Rect area = viewerArea();
    image_.fitZoom = std::min(area.w / image_.w, area.h / image_.h);
    image_.zoom = image_.fitZoom;
    image_.x = area.x + (area.w - image_.w * image_.zoom) / 2;
    image_.y = area.y + (area.h - image_.h * image_.zoom) / 2;
}

void App::clampImage() {
    Rect area = viewerArea();
    if (image_.fingerCount < 2) image_.zoom = std::clamp(image_.zoom, image_.fitZoom, std::max(image_.fitZoom * 24, 16.0f));
    float w = image_.w * image_.zoom, h = image_.h * image_.zoom;
    // Smaller than the screen: centred. Bigger: no empty gap at the edges.
    image_.x = w <= area.w ? area.x + (area.w - w) / 2 : std::clamp(image_.x, area.right() - w, area.x);
    image_.y = h <= area.h ? area.y + (area.h - h) / 2 : std::clamp(image_.y, area.bottom() - h, area.y);
}

void App::stepImage(int delta) {
    size_t count = image_.siblings.size();
    if (count < 2) return;
    image_.index = (image_.index + (delta < 0 ? count - 1 : 1)) % count;
    viewPath_ = image_.siblings[image_.index];
    loadImage();
}

void App::imageFinger(const SDL_Event& event) {
    Image& im = image_;
    SDL_FingerID id = event.tfinger.fingerID;
    SDL_FPoint point{event.tfinger.x, event.tfinger.y};
    int slot = -1;
    for (int i = 0; i < im.fingerCount; i++) {
        if (im.fingers[i] == id) slot = i;
    }
    switch (event.type) {
        case SDL_EVENT_FINGER_DOWN:
            if (im.fingerCount < 2) {
                im.fingers[im.fingerCount] = id;
                im.points[im.fingerCount] = point;
                im.fingerCount++;
            }
            if (im.fingerCount == 2) {
                im.pinched = true;  // from now until every finger is up, the mouse emulation is ignored
                pointer_.cancel();
            }
            break;
        case SDL_EVENT_FINGER_MOTION: {
            if (slot < 0) break;
            if (im.fingerCount < 2) {
                im.points[slot] = point;
                break;
            }
            SDL_FPoint a = im.points[0], b = im.points[1];
            float before = std::hypot(a.x - b.x, a.y - b.y);
            SDL_FPoint centre{(a.x + b.x) / 2, (a.y + b.y) / 2};
            im.points[slot] = point;
            a = im.points[0];
            b = im.points[1];
            float after = std::hypot(a.x - b.x, a.y - b.y);
            SDL_FPoint moved{(a.x + b.x) / 2, (a.y + b.y) / 2};
            if (before < 1) break;
            // Zoom around the point between the fingers, and follow it as it moves.
            float scale = after / before;
            im.x = moved.x - (centre.x - im.x) * scale;
            im.y = moved.y - (centre.y - im.y) * scale;
            im.zoom *= scale;
            break;
        }
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (slot < 0) break;
            for (int i = slot; i + 1 < im.fingerCount; i++) {
                im.fingers[i] = im.fingers[i + 1];
                im.points[i] = im.points[i + 1];
            }
            im.fingerCount--;
            if (im.fingerCount == 0 && im.pinched) {
                im.pinched = false;
                if (im.zoom < im.fitZoom) fitImage();
            }
            break;
        default:
            break;
    }
}

void App::drawImage() {
    Rect area = viewerArea();
    if (image_.texture != nullptr) {
        clampImage();
        // Zoomed in far: sharp pixels, to inspect them. Otherwise smooth.
        SDL_SetTextureScaleMode(image_.texture, image_.zoom >= 3 ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        SDL_FRect target{image_.x, image_.y, image_.w * image_.zoom, image_.h * image_.zoom};
        SDL_RenderTexture(renderer_, image_.texture, nullptr, &target);
    } else {
        canvas_.paragraph(Font::Small, image_.error, area.x + canvas_.u(16), area.y + canvas_.u(24), area.w - canvas_.u(32), color::accent);
    }
    std::string details = format("%d x %d  %s  %s", image_.originalW, image_.originalH, files::badgeOf(viewPath_).c_str(),
                                 formatSize(image_.bytes).c_str());
    if (image_.texture != nullptr) {
        // Zoom against the picture's own pixels, as a percentage.
        float actual = image_.zoom * image_.w / static_cast<float>(std::max(1, image_.originalW));
        details += format("  %.0f%%", actual * 100);
    }
    if (image_.siblings.size() > 1) details += format("  %zu/%zu", image_.index + 1, image_.siblings.size());
    drawViewerBar(std::string(files::nameOf(viewPath_)), details);

    bool several = image_.siblings.size() > 1;
    std::string path = viewPath_;
    drawViewerButtons({
        {"\xE2\x80\xB9 Prev", [this] { stepImage(-1); }, false, several},
        {"Open with", [this, path] { handOff(path, false); }},
        {"Share", [this, path] { handOff(path, true); }},
        {"Info", [this, path] {
             showInfo("Picture", {{"File", path},
                                  {"Size", format("%d x %d pixels", image_.originalW, image_.originalH)},
                                  {"Shown", format("%.0f x %.0f texture", image_.w, image_.h)},
                                  {"Bytes", formatSize(image_.bytes) + "  (" + formatCount(image_.bytes) + ")"},
                                  {"Megapixels", format("%.1f", image_.originalW * static_cast<double>(image_.originalH) / 1e6)}});
         }},
        {"Next \xE2\x80\xBA", [this] { stepImage(1); }, false, several},
    });
}

// ---------------------------------------------------------------- text

void App::viewText(const std::string& path) {
    Status status;
    files::File file = files::File::openRead(path, status);
    if (!file.isOpen()) {
        toast(status.message(), true);
        return;
    }
    uint64_t size = file.size();
    std::string raw(static_cast<size_t>(std::min<uint64_t>(size, kTextLimit)), '\0');
    long count = file.readAt(0, raw.data(), raw.size());
    if (count < 0) {
        toast(Status::fromErrno("Read " + path, errno).message(), true);
        return;
    }
    raw.resize(static_cast<size_t>(count));
    closeViewer();
    TextView& view = textView_;
    view.bytes = size;
    view.truncated = size > raw.size();
    if (view.truncated) raw.resize(utf8Start(raw, raw.size() - 1));  // do not cut a character in two
    view.binary = raw.find('\0') != std::string::npos;
    // Not UTF-8: read the bytes as Latin-1 (every byte is a character there).
    view.latin1 = !isValidUtf8(raw);
    view.data.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == '\r') continue;
        if (c == '\t') {
            view.data += "    ";
        } else if (c < 0x20 && c != '\n') {
            view.data += '.';  // control characters, NUL in binary files
        } else if (view.latin1 && c >= 0x80) {
            view.data += static_cast<char>(0xC0 | (c >> 6));
            view.data += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            view.data += static_cast<char>(c);
        }
    }
    view.columns = 0;
    viewPath_ = path;
    screen_ = Screen::Text;
}

void App::wrapText() {
    TextView& view = textView_;
    view.lines.clear();
    view.sourceLines = static_cast<size_t>(std::count(view.data.begin(), view.data.end(), '\n')) + 1;
    float digitW = std::max(1.0f, text_.width(Font::Small, "0"));
    float gutter = digitW * static_cast<float>(std::to_string(view.sourceLines).size() + 1);
    view.columns = std::max(8, static_cast<int>((viewerArea().w - gutter - canvas_.u(24)) / digitW));
    size_t number = 0, at = 0;
    const std::string& data = view.data;
    while (at <= data.size()) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        number++;
        size_t start = at;
        bool firstPiece = true;
        do {
            // Up to `columns` characters (not bytes) per piece.
            size_t cut = start;
            for (int n = 0; cut < end && n < view.columns; n++) {
                do cut++;
                while (cut < end && (static_cast<unsigned char>(data[cut]) & 0xC0) == 0x80);
            }
            view.lines.push_back({start, cut - start, firstPiece ? number : 0});
            firstPiece = false;
            start = cut;
        } while (start < end);
        at = end + 1;
    }
}

void App::drawTextView() {
    TextView& view = textView_;
    if (view.columns == 0) wrapText();
    Rect area = viewerArea();
    float lineH = std::round(text_.height(Font::Small) * 1.25f), pad = canvas_.u(12);
    float digitW = std::max(1.0f, text_.width(Font::Small, "0"));
    float gutter = digitW * static_cast<float>(std::to_string(view.sourceLines).size() + 1);
    float contentH = static_cast<float>(view.lines.size()) * lineH + pad * 2;
    canvas_.scrollArea(area, &view.scroll, contentH - area.h);

    SDL_Rect clip{static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.w), static_cast<int>(area.h)};
    SDL_SetRenderClipRect(renderer_, &clip);
    canvas_.fill({area.x, area.y, gutter + pad, area.h}, color::surface);
    size_t first = static_cast<size_t>(std::max(0.0f, (view.scroll - pad) / lineH));
    for (size_t i = first; i < view.lines.size(); i++) {
        float y = area.y + pad + static_cast<float>(i) * lineH - view.scroll;
        if (y > area.bottom()) break;
        const auto& line = view.lines[i];
        if (line.number != 0) {
            std::string number = std::to_string(line.number);
            canvas_.label(Font::Small, number, area.x + pad + gutter - digitW - text_.width(Font::Small, number) + digitW * 0.5f, y, color::faint);
        }
        canvas_.label(Font::Small, std::string_view(view.data).substr(line.start, line.length), area.x + gutter + pad * 1.5f, y,
                      color::text, area.right() - (area.x + gutter + pad * 1.5f) - canvas_.u(4));
    }
    SDL_SetRenderClipRect(renderer_, nullptr);

    std::string details = formatCount(view.sourceLines) + " lines  " + formatSize(view.bytes) + "  " +
                          (view.latin1 ? "Latin-1" : "UTF-8") + (view.binary ? "  binary" : "") +
                          (view.truncated ? "  first " + formatSize(kTextLimit) : "");
    drawViewerBar(std::string(files::nameOf(viewPath_)), details);
    std::string path = viewPath_;
    drawViewerButtons({
        {"Top", [this] { textView_.scroll = 0; }},
        {"End", [this] { textView_.scroll = 1e30f; }},
        {"Hex", [this, path] { viewHex(path); }},
        {"Open with", [this, path] { handOff(path, false); }},
    });
}

// ---------------------------------------------------------------- hex

void App::viewHex(const std::string& path) {
    Status status;
    files::File file = files::File::openRead(path, status);
    if (!file.isOpen()) {
        toast(status.message(), true);
        return;
    }
    closeViewer();
    hex_.size = file.size();
    hex_.file = std::move(file);
    viewPath_ = path;
    screen_ = Screen::Hex;
}

void App::drawHex() {
    HexView& view = hex_;
    Rect area = viewerArea();
    float pad = canvas_.u(12), lineH = std::round(text_.height(Font::Small) * 1.3f);
    float charW = std::max(1.0f, text_.width(Font::Small, "0"));
    // "00000000  00 11 22 ... FF  0123456789abcdef": 16 bytes a row when 75 columns fit, else 8.
    view.bytesPerRow = (area.w - 2 * pad) / charW >= 75 ? 16 : 8;
    auto perRow = static_cast<uint64_t>(view.bytesPerRow);
    uint64_t rows = (view.size + perRow - 1) / perRow;
    canvas_.scrollArea(area, &view.scroll, static_cast<float>(rows) * lineH + 2 * pad - area.h);

    auto first = static_cast<uint64_t>(std::max(0.0f, (view.scroll - pad) / lineH));
    auto visible = static_cast<uint64_t>(area.h / lineH) + 2;
    std::vector<uint8_t> bytes(static_cast<size_t>(visible * perRow));
    long count = view.file.readAt(first * perRow, bytes.data(), bytes.size());
    bytes.resize(count > 0 ? static_cast<size_t>(count) : 0);

    SDL_Rect clip{static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.w), static_cast<int>(area.h)};
    SDL_SetRenderClipRect(renderer_, &clip);
    float x = area.x + pad;
    float hexX = x + charW * 10, asciiX = hexX + charW * static_cast<float>(view.bytesPerRow * 3 + 1);
    for (uint64_t row = 0; row < visible && row * perRow < bytes.size(); row++) {
        float y = area.y + pad + static_cast<float>(first + row) * lineH - view.scroll;
        size_t start = static_cast<size_t>(row * perRow), end = std::min(bytes.size(), start + view.bytesPerRow);
        std::string hex, ascii;
        for (size_t i = start; i < end; i++) {
            hex += format("%02X ", bytes[i]);
            ascii += (bytes[i] >= 0x20 && bytes[i] < 0x7F) ? static_cast<char>(bytes[i]) : '.';
        }
        canvas_.label(Font::Small, format("%08llX", static_cast<unsigned long long>((first + row) * perRow)), x, y, color::faint);
        canvas_.label(Font::Small, hex, hexX, y, color::text);
        canvas_.label(Font::Small, ascii, asciiX, y, color::accent);
    }
    SDL_SetRenderClipRect(renderer_, nullptr);

    drawViewerBar(std::string(files::nameOf(viewPath_)),
                  formatSize(view.size) + "  (" + formatCount(view.size) + " bytes)  " + std::to_string(view.bytesPerRow) + " per row");
    std::string path = viewPath_;
    drawViewerButtons({
        {"Top", [this] { hex_.scroll = 0; }},
        {"End", [this] { hex_.scroll = 1e30f; }},
        {"Go to", [this] {
             showPrompt("Go to offset (hex)", "0", [this](const std::string& text) {
                 char* end = nullptr;
                 unsigned long long offset = std::strtoull(text.c_str(), &end, 16);
                 if (text.empty() || end == nullptr || *end != '\0') return Status::failure("Type a hexadecimal offset, such as 1F40");
                 if (offset >= hex_.size) return Status::failure("Past the end of the file");
                 float lineHeight = std::round(text_.height(Font::Small) * 1.3f);
                 hex_.scroll = static_cast<float>(offset / static_cast<uint64_t>(hex_.bytesPerRow)) * lineHeight;
                 return Status::success();
             });
         }},
        {"Text", [this, path] { viewText(path); }},
    });
}

}  // namespace inode
