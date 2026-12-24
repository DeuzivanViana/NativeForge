#include "app.h"

#include <nf/android.hpp>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>

#include "photo.h"

using ui::Align;
using ui::dp;
using ui::Font;
using ui::Icon;
using ui::theme;

namespace {

// Numbers given to Android with each request; the answer comes back with the same one.
// Notifications use the number of their note instead.
enum Request {
    kWrite = 1,
    kDictate,
    kEdit,
    kDelete,
    kPhoto,
    kMenu,
    kGoToDate,
    kExport,
    kPlace,
    kNotifications,
    kUnlock,
    kSpeak,
};

const std::vector<std::string> kMenuItems = {"Go to a date", "Save the journal as a file", "Share the journal", "This phone"};

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

// The start of a note, for notifications.
std::string firstLine(const std::string& text) { return text.substr(0, text.find('\n')); }

const char* explain(nf_result result) {
    switch (result) {
        case NF_UNAVAILABLE: return "This phone has no app for that";
        case NF_NO_PERMISSION: return "Permission is missing";
        case NF_DISABLED: return "It is turned off in the phone's settings";
        default: return "That did not work";
    }
}

// Says why a request could not even start; the user's own "cancel" is never an error.
bool started(nf_result result) {
    if (result != NF_OK) nf::toast(explain(result));
    return result == NF_OK;
}

}  // namespace

App::App(SDL_Window* w, SDL_Renderer* r, std::string folder) : window(w), renderer(r), journal(std::move(folder)) {
    if (journal.wasDamaged()) {
        nf::toast("The journal could not be read. It was kept as journal.json.damaged.", true);
    }
    followPlace();
}

void App::changed() {
    if (!journal.save()) nf::toast("Could not save the journal: is the storage full?", true);
}

// ------------------------------------------------------------------ Android

void App::followPlace() {
    if (nf::location::status() == NF_OK) nf::location::start(5000);
}

// Without this the GPS would keep running, and using the battery, behind other apps.
void App::sentToBackground() {
    nf::location::stop();
    unlocked = false;
}

void App::broughtBack() {
    lastCheck = 0;
    ui::setTheme(nf::device::darkTheme());
    followPlace();
}

void App::update() {
    while (auto event = nf::poll()) answered(*event);

    const Uint64 ticks = SDL_GetTicks();
    if (lastCheck != 0 && ticks - lastCheck < 2000) return;
    lastCheck = std::max<Uint64>(ticks, 1);
    if (const auto state = nf::device::battery()) {
        battery = state->percent;
        charging = state->charging;
    }
    switch (nf::location::status()) {
        case NF_OK:
            if (const auto position = nf::location::get()) {
                status = formatPlace({position->latitude, position->longitude, position->accuracy});
                if (!std::isnan(position->accuracy)) status += "  ±" + std::to_string(std::lround(position->accuracy)) + " m";
            } else {
                status = "Looking for your position...";
            }
            break;
        case NF_NO_PERMISSION: status = "Tap to add places to your notes"; break;
        case NF_DISABLED: status = "Location is off"; break;
        default: status = "No location on this phone"; break;
    }
}

void App::answered(const nf::Event& event) {
    // A tap on a pinned note, perhaps the one that started the app.
    if (event.type == NF_EVENT_NOTIFICATION) {
        open(event.id);
        return;
    }
    if (event.type == NF_EVENT_SPOKEN) {
        speaking = nf::speech::speaking();
        if (event.result == NF_UNAVAILABLE) nf::toast("This phone has no speech engine");
        return;
    }
    if (event.type == NF_EVENT_PERMISSION) {
        if (event.id == kPlace) {
            lastCheck = 0;
            followPlace();
            // Refused twice, Android no longer asks: only its settings page can grant it.
            if (!event.ok()) nf_open_app_settings();
        } else if (event.id == kNotifications) {
            Note* note = journal.find(shown);
            if (event.ok() && note != nullptr) pin(*note);
            if (!event.ok()) nf::toast("Pinned notes need notifications");
        }
        return;
    }
    if (event.result == NF_CANCELLED) return;
    if (!event.ok()) {
        nf::toast(explain(event.result));
        return;
    }

    switch (event.id) {
        case kWrite:
        case kDictate: write(event.text); break;
        case kEdit:
            if (Note* note = journal.find(shown); note != nullptr && !event.text.empty()) {
                note->text = event.text;
                changed();
                if (note->pinned) pin(*note);
            }
            break;
        case kDelete:
            nf::notify::cancel(shown);
            journal.remove(shown);
            forgetPhoto();
            changed();
            nf::haptics::play(NF_HAPTIC_HEAVY);
            close();
            break;
        case kPhoto: {
            const std::string name = std::to_string(now()) + ".jpg";
            if (!importPhoto(event.text, journal.photoPath(name))) {
                nf::toast("That picture could not be read");
                break;
            }
            if (journal.find(photoFor) == nullptr) {
                write("Photo");
                photoFor = journal.notes().front().id;
            }
            journal.find(photoFor)->photo = name;
            changed();
            open(photoFor);
            break;
        }
        case kMenu: menuChosen(event.value[0]); break;
        case kGoToDate: {
            // To the newest note of that day or before it.
            std::tm day{};
            day.tm_year = event.value[0] - 1900;
            day.tm_mon = event.value[1] - 1;
            day.tm_mday = event.value[2] + 1;
            day.tm_isdst = -1;
            const std::int64_t end = std::mktime(&day);
            for (const Note& note : journal.notes()) {
                if (note.time >= end) continue;
                open(note.id);
                return;
            }
            nf::toast("No notes that old");
            break;
        }
        case kExport: nf::toast("Journal saved"); break;
        case kUnlock:
            unlocked = true;
            nf::haptics::play(NF_HAPTIC_CLICK);
            if (openAfterUnlock != 0) open(openAfterUnlock);
            openAfterUnlock = 0;
            break;
        default: break;
    }
}

void App::menuChosen(int index) {
    if (index == 0) {
        const std::time_t time = std::time(nullptr);
        std::tm today{};
        localtime_r(&time, &today);
        started(nf::dialog::date(kGoToDate, today.tm_year + 1900, today.tm_mon + 1, today.tm_mday));
    } else if (index == 1 || index == 2) {
        exportJournal(index == 2);
    } else {
        std::string text = nf::device::info(NF_INFO_MANUFACTURER) + " " + nf::device::info(NF_INFO_MODEL) + "\nAndroid " +
                           nf::device::info(NF_INFO_ANDROID_VERSION) + "\nLanguage " + nf::device::info(NF_INFO_LANGUAGE);
        if (const auto state = nf::device::battery()) {
            text += "\nBattery " + std::to_string(state->percent) + "%, " + std::to_string(std::lround(state->temperature)) + " °C";
        }
        nf::dialog::message(0, "This phone", text);
    }
}

void App::exportJournal(bool share) {
    const auto path = journal.exportMarkdown(unlocked);
    if (!path) {
        nf::toast(explain(NF_FAILED));
        return;
    }
    started(share ? nf::shareFile(*path, "text/markdown") : nf::files::save(kExport, *path, "text/markdown", "fieldbook.md"));
}

// ------------------------------------------------------------------ notes

void App::write(const std::string& text) {
    if (text.empty()) return;
    Note& note = journal.add(text, now());
    if (const auto position = nf::location::get(); position && nf::location::status() == NF_OK) {
        note.place = Place{position->latitude, position->longitude, std::isnan(position->accuracy) ? -1.0 : position->accuracy};
    }
    if (const auto state = nf::device::battery()) note.battery = state->percent;
    changed();
    listScroll = 0;
    nf::haptics::play(NF_HAPTIC_CLICK);
}

void App::open(int id) {
    if (journal.find(id) == nullptr) return;
    if (id != shown) noteScroll = 0;
    shown = id;
}

void App::close() {
    if (speaking) nf::speech::stop();
    shown = 0;
    forgetPhoto();
}

bool App::back() {
    if (shown == 0) return false;
    close();
    return true;
}

void App::unlock(int then) {
    openAfterUnlock = then;
    const nf_result result = nf::biometric::ask(kUnlock, "Fieldbook", "Open your locked notes");
    if (result == NF_DISABLED) nf::toast("Set a screen lock on this phone first", true);
    else started(result);
}

void App::pin(Note& note) {
    const nf_result result = nf::notify::show(note.id, firstLine(note.text), note.text);
    if (result == NF_NO_PERMISSION) {
        nf::notify::request(kNotifications);
        return;
    }
    if (!started(result)) return;
    note.pinned = true;
    changed();
}

// ------------------------------------------------------------------ drawing

void App::draw() {
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(renderer, &w, &h);
    SDL_Rect safe{0, 0, w, h};  // the part without the camera hole and rounded corners
    SDL_GetWindowSafeArea(window, &safe);
    const SDL_FRect screen{0, 0, static_cast<float>(w), static_cast<float>(h)};
    ui::beginFrame();
    ui::rect(screen, theme.page);
    if (journal.find(shown) != nullptr) drawNote(screen, safe);
    else drawList(screen, safe);
    ui::endFrame();
    SDL_RenderPresent(renderer);
}

void App::drawHeader(const SDL_FRect& area, float top, float left, float right) {
    ui::contours(area);
    const float x = left + 20 * dp;
    ui::text(Font::Title, "Fieldbook", x, top + 14 * dp, theme.headerInk);

    // The torch, for finding the pencil in the dark, and the menu.
    const SDL_FRect menu{right - 56 * dp, top + 8 * dp, 48 * dp, 48 * dp}, light{menu.x - 48 * dp, menu.y, 48 * dp, 48 * dp};
    if (torch) ui::circle(light.x + 24 * dp, light.y + 24 * dp, 19 * dp, theme.accent);
    ui::icon(Icon::Torch, light.x + 24 * dp, light.y + 24 * dp, 24 * dp, torch ? theme.accentInk : theme.headerInk);
    ui::icon(Icon::Menu, menu.x + 24 * dp, menu.y + 24 * dp, 24 * dp, theme.headerInk);
    if (ui::tapped(light) && started(nf::device::torch(!torch))) torch = !torch;
    if (ui::tapped(menu)) started(nf::dialog::choose(kMenu, "Fieldbook", kMenuItems));

    const float line = area.y + area.h - 34 * dp;
    ui::text(Font::Mono, status, x, line, theme.headerInk);
    if (battery >= 0) {
        const std::string percent = std::to_string(battery) + (charging ? "%+" : "%");
        const float end = right - 20 * dp, middle = line + ui::lineHeight(Font::Mono) / 2;
        ui::text(Font::Mono, percent, end, line, theme.headerInk, Align::Right);
        const float x0 = end - ui::textWidth(Font::Mono, percent) - 17 * dp;
        ui::icon(Icon::Battery, x0, middle, 20 * dp, theme.headerInk);
        ui::rect({x0 - 6 * dp, middle - 2 * dp, 11.5f * dp * battery / 100, 4 * dp}, theme.headerInk);
    }
    const SDL_FRect strip{left, line - 12 * dp, right - left, 46 * dp};
    if (nf::location::status() == NF_NO_PERMISSION && ui::tapped(strip)) started(nf::permission::request(kPlace, NF_LOCATION));
}

void App::drawCard(const Note& note, const SDL_FRect& area) {
    const float x = area.x + 16 * dp, right = area.x + area.w - 16 * dp;
    float y = area.y + 13 * dp;
    ui::text(Font::Strong, formatTime(note.time), x, y, theme.accent);
    // Small icons say what else the note has.
    float mark = right - 8 * dp;
    const float middle = y + ui::lineHeight(Font::Strong) / 2;
    auto show = [&](bool has, Icon icon) {
        if (!has) return;
        ui::icon(icon, mark, middle, 17 * dp, theme.faint);
        mark -= 23 * dp;
    };
    show(note.locked, Icon::Lock);
    show(note.pinned, Icon::Pin);
    show(note.place.has_value(), Icon::Place);
    show(!note.photo.empty(), Icon::Camera);
    y += ui::lineHeight(Font::Strong) + 5 * dp;
    if (hidden(note)) {
        ui::text(Font::Body, "Locked note", x, y, theme.faint);
        return;
    }
    ui::paragraph(Font::Body, note.text, x, y, right - x, theme.ink);
}

void App::drawList(const SDL_FRect& screen, const SDL_Rect& safe) {
    const float left = static_cast<float>(safe.x), right = static_cast<float>(safe.x + safe.w), top = static_cast<float>(safe.y);
    const float bottom = static_cast<float>(safe.y + safe.h);
    const float headerHeight = top + 124 * dp, barHeight = 92 * dp + (screen.h - bottom);
    const SDL_FRect list{0, headerHeight, screen.w, screen.h - headerHeight - barHeight};

    // Buttons first: a tap on them must not reach the card below.
    const float middle = (left + right) / 2, buttonY = screen.h - barHeight + 46 * dp;
    const SDL_FRect bar{0, screen.h - barHeight, screen.w, barHeight};
    const SDL_FRect speak{middle - 32 * dp, buttonY - 32 * dp, 64 * dp, 64 * dp};
    const SDL_FRect pencil{middle - 128 * dp, buttonY - 30 * dp, 72 * dp, 60 * dp}, camera{middle + 56 * dp, buttonY - 30 * dp, 72 * dp, 60 * dp};
    const bool speakDown = ui::pressed(speak), pencilDown = ui::pressed(pencil), cameraDown = ui::pressed(camera);
    if (ui::tapped(speak)) started(nf::speech::listen(kDictate, "What do you see?"));
    if (ui::tapped(pencil)) started(nf::dialog::input(kWrite, "New note", "What do you see?", "", NF_INPUT_LINES));
    if (ui::tapped(camera)) {
        photoFor = 0;
        started(nf::files::pick(kPhoto, "image/*"));
    }
    ui::tapped(bar);
    const SDL_FRect header{0, 0, screen.w, headerHeight};
    drawHeader(header, top, left, right);
    ui::tapped(header);

    ui::clip(&list);
    const float x = left + 14 * dp, width = std::min(right - left - 28 * dp, 640 * dp), cardX = std::max(x, middle - width / 2);
    const float textWidth = width - 32 * dp, lines = 3 * ui::lineHeight(Font::Body);
    const float cardBase = 26 * dp + ui::lineHeight(Font::Strong) + 5 * dp, gap = 10 * dp;
    float y = list.y + 8 * dp - listScroll;
    std::string day;
    int chosen = 0;
    for (const Note& note : journal.notes()) {
        const std::string noteDay = formatDay(note.time);
        if (noteDay != day) {
            ui::text(Font::Strong, noteDay, cardX + 4 * dp, y + 10 * dp, theme.faint);
            y += ui::lineHeight(Font::Strong) + 18 * dp;
            day = noteDay;
        }
        // Up to three lines of the note; measuring lays the text out once and then costs nothing.
        const float wanted = hidden(note) ? ui::lineHeight(Font::Body) : ui::paragraph(Font::Body, note.text, 0, 0, textWidth, {0, 0, 0, 0});
        const SDL_FRect card{cardX, y, width, cardBase + std::min(wanted, lines)};
        if (card.y < list.y + list.h && card.y + card.h > list.y) {
            // The card's own clip cuts a long text after the third line.
            const float from = std::max(card.y, list.y), to = std::min(card.y + card.h - 13 * dp, list.y + list.h);
            const SDL_FRect visible{card.x, from, card.w, to - from};
            ui::rounded(card, 14 * dp, ui::pressed(card) ? theme.line : theme.card);
            if (visible.h > 0) {
                ui::clip(&visible);
                drawCard(note, card);
                ui::clip(&list);
            }
            if (ui::tapped(card)) chosen = note.id;
        }
        y += card.h + gap;
    }
    if (journal.notes().empty()) {
        const float centre = list.y + list.h * 0.42f;
        ui::text(Font::Title, "Nothing here yet", middle, centre - ui::lineHeight(Font::Title), theme.ink, Align::Center);
        ui::text(Font::Body, "Tap the microphone and say what you see.", middle, centre + 8 * dp, theme.faint, Align::Center);
    }
    listScroll = ui::takeScroll(y + listScroll - list.y - list.h + 8 * dp, listScroll);
    ui::clip(nullptr);

    ui::rect(bar, theme.card);
    ui::rect({0, bar.y, screen.w, std::max(1.0f, dp)}, theme.line);
    ui::circle(middle, buttonY, (speakDown ? 29 : 32) * dp, theme.accent);
    ui::icon(Icon::Microphone, middle, buttonY, 30 * dp, theme.accentInk);
    auto button = [&](const SDL_FRect& area, bool down, Icon icon, const char* label) {
        const float centre = area.x + area.w / 2;
        ui::icon(icon, centre, area.y + 20 * dp, 26 * dp, down ? theme.accent : theme.ink);
        ui::text(Font::Small, label, centre, area.y + 38 * dp, theme.faint, Align::Center);
    };
    button(pencil, pencilDown, Icon::Pencil, "Write");
    button(camera, cameraDown, Icon::Camera, "Photo");

    if (chosen != 0) {
        if (hidden(*journal.find(chosen))) unlock(chosen);
        else open(chosen);
    }
}

// A grid of buttons, three or six in a row. Returns its height.
float App::drawActions(Note& note, float x, float y, float width) {
    struct Action {
        Icon icon;
        const char* label;
        std::function<void()> run;
        bool danger = false;
    };
    const std::string text = note.text;
    std::vector<Action> actions = {
        {speaking ? Icon::Stop : Icon::Speaker, speaking ? "Stop" : "Read aloud",
         [&] {
             if (speaking) nf::speech::stop();
             else speaking = started(nf::speech::speak(kSpeak, text));
         }},
        {Icon::Pencil, "Edit", [&] { started(nf::dialog::input(kEdit, "Edit note", "", text, NF_INPUT_LINES)); }},
        {Icon::Camera, note.photo.empty() ? "Add photo" : "New photo",
         [&] {
             photoFor = note.id;
             started(nf::files::pick(kPhoto, "image/*"));
         }},
        {Icon::Copy, "Copy",
         [&] {
             if (started(nf::clipboard::set(text))) nf::toast("Copied");
         }},
        {Icon::Share, "Share", [&] { started(note.photo.empty() ? nf::shareText(text) : nf::shareFile(journal.photoPath(note.photo), "image/jpeg")); }},
        {Icon::Lock, note.locked ? "Remove lock" : "Lock",
         [&] {
             if (!note.locked && nf::biometric::status() != NF_OK) {
                 nf::toast("Set a screen lock on this phone first", true);
                 return;
             }
             note.locked = !note.locked;
             if (note.locked) {
                 // A pinned note would show its text on the lock screen.
                 nf::notify::cancel(note.id);
                 note.pinned = false;
                 unlocked = true;  // it was just open: hide it when the app leaves the screen
             }
             changed();
             nf::haptics::play(NF_HAPTIC_DOUBLE);
         }},
    };
    if (!note.locked) {
        actions.push_back({Icon::Pin, note.pinned ? "Unpin" : "Pin", [&] {
                               if (!note.pinned) {
                                   pin(note);
                                   return;
                               }
                               nf::notify::cancel(note.id);
                               note.pinned = false;
                               changed();
                           }});
    }
    if (note.place) {
        actions.push_back({Icon::Place, "Map", [&] {
                               char link[128];
                               SDL_snprintf(link, sizeof link, "geo:%.6f,%.6f?q=%.6f,%.6f", note.place->latitude, note.place->longitude,
                                            note.place->latitude, note.place->longitude);
                               started(nf::openUrl(link));
                           }});
    }
    actions.push_back({Icon::Trash, "Delete",
                       [&] { started(nf::dialog::message(kDelete, "Delete this note?", "It cannot be brought back.", "Delete", "Keep")); }, true});

    const int columns = width > 520 * dp ? 6 : 3;
    const float gap = 8 * dp, w = (width - gap * (columns - 1)) / columns, h = 76 * dp;
    const Action* chosen = nullptr;
    for (size_t i = 0; i < actions.size(); i++) {
        const SDL_FRect area{x + (i % columns) * (w + gap), y + (i / columns) * (h + gap), w, h};
        const SDL_Color color = actions[i].danger ? theme.danger : theme.ink;
        ui::rounded(area, 12 * dp, ui::pressed(area) ? theme.line : theme.card);
        ui::icon(actions[i].icon, area.x + w / 2, area.y + 29 * dp, 25 * dp, color);
        ui::text(Font::Small, actions[i].label, area.x + w / 2, area.y + 49 * dp, color, Align::Center);
        if (ui::tapped(area)) chosen = &actions[i];
    }
    if (chosen != nullptr) chosen->run();
    const size_t rows = (actions.size() + columns - 1) / columns;
    return rows * (h + gap);
}

void App::drawNote(const SDL_FRect& screen, const SDL_Rect& safe) {
    Note& note = *journal.find(shown);
    const float left = static_cast<float>(safe.x), right = static_cast<float>(safe.x + safe.w), top = static_cast<float>(safe.y);
    const float headerHeight = top + 64 * dp;
    const SDL_FRect back{left + 4 * dp, top + 8 * dp, 48 * dp, 48 * dp};
    const bool leave = ui::tapped(back);
    const SDL_FRect header{0, 0, screen.w, headerHeight};
    ui::tapped(header);

    const SDL_FRect page{0, headerHeight, screen.w, screen.h - headerHeight};
    const float width = std::min(right - left - 32 * dp, 640 * dp), x = (left + right) / 2 - width / 2;
    ui::clip(&page);
    float y = page.y + 18 * dp - noteScroll;
    if (hidden(note)) {
        // The app left the screen while the note was open.
        const float middle = (left + right) / 2, centre = page.y + page.h * 0.4f;
        const SDL_FRect button{middle - 80 * dp, centre + 20 * dp, 160 * dp, 50 * dp};
        ui::icon(Icon::Lock, middle, centre - 24 * dp, 52 * dp, theme.faint);
        ui::rounded(button, 25 * dp, theme.accent);
        ui::text(Font::Strong, "Unlock", middle, button.y + 25 * dp - ui::lineHeight(Font::Strong) / 2, theme.accentInk, Align::Center);
        if (ui::tapped(button)) unlock(note.id);
    } else {
        if (!note.photo.empty()) {
            if (SDL_Texture* photo = photoTexture(renderer, journal.photoPath(note.photo))) {
                float w = 0, h = 0;
                SDL_GetTextureSize(photo, &w, &h);
                const float scale = std::min(width / w, page.h * 0.55f / h);
                const SDL_FRect area{x + (width - w * scale) / 2, y, w * scale, h * scale};
                SDL_RenderTexture(renderer, photo, nullptr, &area);
                y += area.h + 16 * dp;
            }
        }
        y += ui::paragraph(Font::Body, note.text, x, y, width, theme.ink) + 18 * dp;
        ui::rect({x, y, width, std::max(1.0f, dp)}, theme.line);
        y += 14 * dp;
        auto fact = [&](Icon icon, const std::string& text, SDL_Color color) {
            ui::icon(icon, x + 9 * dp, y + ui::lineHeight(Font::Mono) / 2, 18 * dp, color);
            ui::text(Font::Mono, text, x + 28 * dp, y, color);
            y += ui::lineHeight(Font::Mono) + 10 * dp;
        };
        if (note.place) {
            std::string place = formatPlace(*note.place);
            if (note.place->accuracy >= 0) place += "  ±" + std::to_string(std::lround(note.place->accuracy)) + " m";
            fact(Icon::Place, place, theme.water);
        }
        if (note.battery >= 0) fact(Icon::Battery, std::to_string(note.battery) + "%", theme.faint);
        y += 10 * dp;
        y += drawActions(note, x, y, width);
        noteScroll = ui::takeScroll(y + noteScroll - screen.h + (screen.h - (safe.y + safe.h)) + 12 * dp, noteScroll);
    }
    ui::clip(nullptr);

    ui::rect(header, theme.header);
    ui::icon(Icon::Back, back.x + 24 * dp, back.y + 24 * dp, 24 * dp, theme.headerInk);
    ui::text(Font::Strong, formatDay(note.time) + ", " + formatTime(note.time), back.x + 56 * dp,
             back.y + 24 * dp - ui::lineHeight(Font::Strong) / 2, theme.headerInk);
    if (leave) close();
}
