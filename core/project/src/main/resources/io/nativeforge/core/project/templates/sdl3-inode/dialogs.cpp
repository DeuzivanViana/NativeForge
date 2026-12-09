// Menus, questions, text input, information sheets and the progress sheet of a running job.
#include <algorithm>
#include <cmath>

#include "app.h"

namespace inode {

using ui::Elide;
using ui::Font;
using ui::Rect;
namespace color = ui::color;

// ---------------------------------------------------------------- opening and closing

void App::showMenu(std::string title, std::vector<Choice> choices) {
    auto dialog = std::make_unique<Dialog>();
    dialog->kind = Dialog::Kind::Menu;
    dialog->title = std::move(title);
    dialog->choices = std::move(choices);
    closeDialog();
    dialog_ = std::move(dialog);
}

void App::showConfirm(std::string title, std::string message, std::string yes, std::function<void()> action, bool danger) {
    auto dialog = std::make_unique<Dialog>();
    dialog->kind = Dialog::Kind::Confirm;
    dialog->title = std::move(title);
    dialog->message = std::move(message);
    dialog->choices = {{"Cancel", nullptr}, {std::move(yes), std::move(action), danger}};
    closeDialog();
    dialog_ = std::move(dialog);
}

void App::showPrompt(std::string title, std::string initial, std::function<Status(const std::string&)> submit) {
    auto dialog = std::make_unique<Dialog>();
    dialog->kind = Dialog::Kind::Prompt;
    dialog->title = std::move(title);
    dialog->input = std::move(initial);
    dialog->submit = std::move(submit);
    closeDialog();
    dialog_ = std::move(dialog);
    SDL_StartTextInput(window_);  // shows the on-screen keyboard
}

void App::showInfo(std::string title, std::vector<std::pair<std::string, std::string>> facts) {
    auto dialog = std::make_unique<Dialog>();
    dialog->kind = Dialog::Kind::Info;
    dialog->title = std::move(title);
    dialog->facts = std::move(facts);
    std::string all;
    for (const auto& [label, value] : dialog->facts) all += label + ": " + value + "\n";
    dialog->choices = {{"Copy", [this, all] {
                            platform::copyToClipboard(all);
                            toast("Copied to the clipboard");
                        }},
                       {"Close", nullptr}};
    closeDialog();
    dialog_ = std::move(dialog);
}

void App::closeDialog() {
    if (dialog_ && dialog_->kind == Dialog::Kind::Prompt) SDL_StopTextInput(window_);
    dialog_.reset();
    // A fling may have been scrolling the dialog that just went away.
    dragOffset_ = nullptr;
    flingVelocity_ = 0;
}

namespace {

// Runs a prompt's submit; the dialog stays open with the error when it fails.
Status submitPrompt(Dialog& dialog) {
    auto submit = dialog.submit;
    std::string input = dialog.input;
    Status status = submit ? submit(input) : Status::success();
    if (!status.ok()) dialog.error = status.message();
    return status;
}

}  // namespace

void App::key(SDL_Keycode code) {
    if (!dialog_) return;
    switch (code) {
        case SDLK_AC_BACK:
        case SDLK_ESCAPE:
            closeDialog();
            return;
        default:
            break;
    }
    if (dialog_->kind != Dialog::Kind::Prompt) return;
    if (code == SDLK_BACKSPACE) {
        popUtf8(dialog_->input);
        dialog_->error.clear();
    } else if (code == SDLK_RETURN || code == SDLK_KP_ENTER) {
        if (submitPrompt(*dialog_).ok()) closeDialog();
    }
}

void App::typed(const char* text) {
    if (!dialog_ || dialog_->kind != Dialog::Kind::Prompt) return;
    if (dialog_->input.size() + SDL_strlen(text) <= 255) dialog_->input += text;
    dialog_->error.clear();
}

// ---------------------------------------------------------------- menus

void App::itemMenu(int panelIndex, const Row& row) {
    active_ = panelIndex;
    Panel& panel = panels_[static_cast<size_t>(panelIndex)];
    size_t index = static_cast<size_t>(panelIndex);
    bool otherWritable = !other().location.inArchive();
    std::string otherName = otherWritable ? std::string(files::nameOf(other().location.folder)) : "archive";
    auto selectOnly = [this, index, name = row.name] { panels_[index].selected = {name}; };
    std::vector<Choice> choices;

    if (panel.location.inArchive()) {
        if (row.directory) {
            choices.push_back({"Open", [this, index, row] {
                                   Location inside = panels_[index].location;
                                   inside.inner = inside.inner.empty() ? row.name : inside.inner + "/" + row.name;
                                   open(panels_[index], std::move(inside));
                               }});
        } else {
            choices.push_back({"Open", [this, index, row] { openEntry(panels_[index], row); }});
            choices.push_back({"View as text", [this, index, row] { unpackThen(panels_[index], row, [this](const std::string& path) { viewText(path); }); }});
            choices.push_back({"View as hex", [this, index, row] { unpackThen(panels_[index], row, [this](const std::string& path) { viewHex(path); }); }});
            choices.push_back({"Open with...", [this, index, row] { unpackThen(panels_[index], row, [this](const std::string& path) { handOff(path, false); }); }});
            choices.push_back({"Share", [this, index, row] { unpackThen(panels_[index], row, [this](const std::string& path) { handOff(path, true); }); }});
        }
        choices.push_back({"Extract to other panel", [this, selectOnly] {
                               selectOnly();
                               copyOrMove(false);
                           }, false, otherWritable, otherName});
    } else {
        std::string path = files::join(panel.location.folder, row.name);
        if (row.directory) {
            choices.push_back({"Open", [this, index, path] { open(panels_[index], Location{path, nullptr, {}, nullptr}); }});
            choices.push_back({"Open in other panel", [this, path] {
                                   active_ = 1 - active_;
                                   open(active(), Location{path, nullptr, {}, nullptr});
                               }});
        } else {
            choices.push_back({"Open", [this, index, path, kind = row.kind] { openFile(panels_[index], path, kind); }});
            choices.push_back({"Open with...", [this, path] { handOff(path, false); }});
            choices.push_back({"Share", [this, path] { handOff(path, true); }});
            choices.push_back({"View as text", [this, path] { viewText(path); }});
            choices.push_back({"View as hex", [this, path] { viewHex(path); }});
            choices.push_back({"Browse as archive", [this, index, path] { openArchive(panels_[index], path); }});
            if (row.kind == files::Kind::Archive || row.kind == files::Kind::Package) {
                std::string here = panel.location.folder;
                choices.push_back({"Extract here", [this, path, here] { extractArchive(path, here); }});
                choices.push_back({"Extract to other panel", [this, path] { extractArchive(path, other().location.folder); },
                                   false, otherWritable, otherName});
            }
        }
        choices.push_back({"Copy to other panel", [this, selectOnly] {
                               selectOnly();
                               copyOrMove(false);
                           }, false, otherWritable, otherName});
        choices.push_back({"Move to other panel", [this, selectOnly] {
                               selectOnly();
                               copyOrMove(true);
                           }, false, otherWritable, otherName});
        choices.push_back({"Rename", [this, name = row.name] { renameRow(name); }});
        choices.push_back({"Delete", [this, selectOnly] {
                               selectOnly();
                               deleteSelection();
                           }, true});
    }
    choices.push_back({"Select", [this, index, name = row.name] { toggle(panels_[index], name); }});
    choices.push_back({"Properties", [this, index, row] { properties(panels_[index], row); }});
    std::string fullPath = pathOf(panel, row);
    choices.push_back({"Copy path", [this, fullPath] {
                           platform::copyToClipboard(fullPath);
                           toast("Path copied");
                       }});
    showMenu(row.name, std::move(choices));
}

void App::openAsMenu(Panel& panel, const std::string& path) {
    size_t index = static_cast<size_t>(&panel - panels_.data());
    showMenu(std::string(files::nameOf(path)),
             {{"Open with...", [this, path] { handOff(path, false); }},
              {"View as hex", [this, path] { viewHex(path); }},
              {"View as text", [this, path] { viewText(path); }},
              {"Browse as archive", [this, index, path] { openArchive(panels_[index], path); }},
              {"Share", [this, path] { handOff(path, true); }}});
    dialog_->message = "No built-in viewer for this kind of file.";
}

void App::placesMenu() {
    std::vector<Choice> choices;
    for (const auto& place : platform::places()) {
        choices.push_back({place.label, [this, path = place.path] { open(active(), Location{path, nullptr, {}, nullptr}); }, false, true, place.path});
    }
    if (!other().location.inArchive()) {
        choices.push_back({"Same as other panel", [this] { open(active(), Location{other().location.folder, nullptr, {}, nullptr}); },
                           false, true, other().location.folder});
    }
    showMenu("Places", std::move(choices));
}

void App::sortMenu() {
    static const char* const names[] = {"Name", "Size", "Date", "Type"};
    std::vector<Choice> choices;
    for (int i = 0; i < 4; i++) {
        auto key = static_cast<files::SortKey>(i);
        choices.push_back({names[i], [this, key] {
                               sortKey_ = key;
                               reloadAll();
                           }, false, true, key == sortKey_ ? "current" : ""});
    }
    choices.push_back({"Descending", [this] {
                           sortDescending_ = !sortDescending_;
                           reloadAll();
                       }, false, true, sortDescending_ ? "on" : "off"});
    showMenu("Sort by", std::move(choices));
}

void App::moreMenu() {
    std::vector<Choice> choices;
    Panel& panel = active();
    if (!panel.selected.empty() && !panel.location.inArchive()) {
        std::vector<std::string> paths = selectedPaths(panel);
        bool single = paths.size() == 1;
        bool singleFile = false;
        const Row* first = nullptr;
        for (const auto& row : panel.rows) {
            if (panel.selected.count(row.name) != 0) {
                first = &row;
                break;
            }
        }
        if (single && first != nullptr) singleFile = !first->directory;
        choices.push_back({"Select all", [this] { for (const auto& row : active().rows) active().selected.insert(row.name); }});
        choices.push_back({"Invert selection", [this] {
                               std::set<std::string> inverted;
                               for (const auto& row : active().rows) {
                                   if (active().selected.count(row.name) == 0) inverted.insert(row.name);
                               }
                               active().selected = std::move(inverted);
                           }});
        if (single && first != nullptr) {
            choices.push_back({"Rename", [this, name = first->name] { renameRow(name); }});
            choices.push_back({"Properties", [this, row = *first] { properties(active(), row); }});
        }
        if (singleFile) {
            choices.push_back({"Open with...", [this, path = paths[0]] { handOff(path, false); }});
            choices.push_back({"Share", [this, path = paths[0]] { handOff(path, true); }});
        }
        choices.push_back({"Clear selection", [this] { active().selected.clear(); }});
        showMenu(format("%zu selected", paths.size()), std::move(choices));
        return;
    }
    choices.push_back({"Hidden files", [this] {
                           showHidden_ = !showHidden_;
                           reloadAll();
                       }, false, true, showHidden_ ? "shown" : "hidden"});
    choices.push_back({"Refresh", [this] { reloadAll(); }});
    choices.push_back({"Swap panels", [this] {
                           std::swap(panels_[0], panels_[1]);
                       }});
    choices.push_back({"Other panel to this folder", [this] {
                           Location here = active().location;
                           open(other(), std::move(here));
                       }});
    choices.push_back({"Go to folder...", [this] { goToPath(); }});
    if (panel.location.inArchive()) {
        choices.push_back({"Archive info", [this] { archiveInfo(active()); }});
        choices.push_back({"Extract whole archive to other panel", [this] { extractArchive(active().location.folder, other().location.folder); },
                           false, !other().location.inArchive()});
    }
    choices.push_back({"About", [this] {
                           int version = SDL_GetVersion();
                           showInfo("About", {
                               {"App", "Inode, an expert file manager: a NativeForge example in C++20 on SDL3"},
                               {"Font", text_.fontName()},
                               {"Renderer", SDL_GetRendererName(renderer_) ? SDL_GetRendererName(renderer_) : "?"},
                               {"SDL", format("%d.%d.%d", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version))},
                               {"Screen", format("%.0f x %.0f px, 1 unit = %.2f px", width_, height_, unit_)},
                               {"Storage", access_.allFilesMode() ? "All files access (Android 11+)" : "Files and media permission"},
                               {"Scratch", platform::scratchFolder()},
                           });
                       }});
    showMenu("", std::move(choices));
}

void App::pathMenu(int panelIndex) {
    Panel& panel = panels_[static_cast<size_t>(panelIndex)];
    size_t index = static_cast<size_t>(panelIndex);
    std::vector<Choice> choices;
    const Location& here = panel.location;
    if (here.inArchive()) {
        // Folders inside the archive, then the way out.
        std::string inner = here.inner;
        while (!inner.empty()) {
            size_t slash = inner.find_last_of('/');
            inner = slash == std::string::npos ? std::string() : inner.substr(0, slash);
            Location up = here;
            up.inner = inner;
            choices.push_back({inner.empty() ? std::string(files::nameOf(here.folder)) + "!/" : inner,
                               [this, index, up] { open(panels_[index], up); }});
        }
        if (here.outer) {
            choices.push_back({"Leave the archive", [this, index, outer = *here.outer] { open(panels_[index], outer); },
                               false, true, here.outer->display()});
        }
    } else {
        std::string folder = here.folder;
        while (folder != "/") {
            folder = files::parentOf(folder);
            choices.push_back({folder, [this, index, folder] { open(panels_[index], Location{folder, nullptr, {}, nullptr}); }});
        }
    }
    std::string display = here.display();
    choices.push_back({"Copy path", [this, display] {
                           platform::copyToClipboard(display);
                           toast("Path copied");
                       }});
    choices.push_back({"Go to folder...", [this] { goToPath(); }});
    showMenu(display, std::move(choices));
}

void App::askConflict(std::vector<std::string> names, std::function<void(Conflict)> then) {
    std::string list;
    for (size_t i = 0; i < names.size() && i < 4; i++) list += (i ? ", " : "") + names[i];
    if (names.size() > 4) list += format(" and %zu more", names.size() - 4);
    showMenu(names.size() == 1 ? "Already there" : format("%zu already there", names.size()),
             {{"Overwrite", [then] { then(Conflict::Overwrite); }, true},
              {"Keep both", [then] { then(Conflict::KeepBoth); }, false, true, "adds (2)"},
              {"Skip these", [then] { then(Conflict::Skip); }},
              {"Cancel", nullptr}});
    dialog_->message = list;
}

// ---------------------------------------------------------------- drawing

void App::drawDialog() {
    Dialog& dialog = *dialog_;
    canvas_.fill({0, 0, width_, height_}, ui::withAlpha(color::background, 0.65f));
    float pad = canvas_.u(16), line = std::max(1.0f, std::round(unit_ * 0.6f));

    if (dialog.kind == Dialog::Kind::Menu) {
        // A sheet from the bottom of the screen.
        float sheetW = std::min(safe_.w, canvas_.u(460)), itemH = canvas_.u(48);
        float titleH = dialog.title.empty() ? canvas_.u(8) : canvas_.u(44);
        float messageH = dialog.message.empty() ? 0 : canvas_.paragraph(Font::Small, dialog.message, 0, 0, sheetW - 2 * pad, color::muted, false) + canvas_.u(10);
        float listH = static_cast<float>(dialog.choices.size()) * itemH;
        float sheetH = std::min(titleH + messageH + listH + canvas_.u(8), safe_.h * 0.85f);
        Rect sheet{safe_.x + (safe_.w - sheetW) / 2, safe_.bottom() - sheetH, sheetW, sheetH};
        canvas_.modal(sheet, [this] { closeDialog(); });
        canvas_.fill(sheet, color::raised);
        canvas_.fill({sheet.x, sheet.y, sheet.w, canvas_.u(2)}, color::accent);
        if (!dialog.title.empty()) {
            canvas_.label(Font::Body, dialog.title, sheet.x + pad, sheet.y + (titleH - text_.height(Font::Body)) / 2 + canvas_.u(1),
                          color::bright, sheet.w - 2 * pad, Elide::Middle);
        }
        if (messageH > 0) canvas_.paragraph(Font::Small, dialog.message, sheet.x + pad, sheet.y + titleH, sheet.w - 2 * pad, color::muted);
        Rect list{sheet.x, sheet.y + titleH + messageH, sheet.w, sheet.bottom() - sheet.y - titleH - messageH};
        canvas_.scrollArea(list, &dialog.scroll, listH + canvas_.u(8) - list.h);
        SDL_Rect clip{static_cast<int>(list.x), static_cast<int>(list.y), static_cast<int>(list.w), static_cast<int>(list.h)};
        SDL_SetRenderClipRect(renderer_, &clip);
        float y = list.y - dialog.scroll;
        for (const auto& choice : dialog.choices) {
            Rect item{list.x, y, list.w, itemH};
            y += itemH;
            if (item.bottom() < list.y || item.y > list.bottom()) continue;
            canvas_.hline(item.x + pad, item.y, item.w - 2 * pad, color::line);
            SDL_Color ink = !choice.enabled ? color::faint : choice.danger ? color::danger : color::text;
            float detailW = choice.detail.empty() ? 0 : std::min(text_.width(Font::Small, choice.detail), item.w * 0.45f);
            canvas_.label(Font::Body, choice.label, item.x + pad, item.y + (itemH - text_.height(Font::Body)) / 2, ink,
                          item.w - 2 * pad - detailW - canvas_.u(8));
            if (detailW > 0) {
                canvas_.label(Font::Small, choice.detail, item.right() - pad - detailW, item.y + (itemH - text_.height(Font::Small)) / 2,
                              color::muted, detailW, Elide::Middle);
            }
            if (choice.enabled) {
                Rect visible{item.x, std::max(item.y, list.y), item.w, std::min(item.bottom(), list.bottom()) - std::max(item.y, list.y)};
                canvas_.onTap(visible, [this, action = choice.action] {
                    closeDialog();
                    if (action) action();
                });
            }
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
        return;
    }

    // A card: Confirm, Prompt or Info.
    float cardW = std::min(safe_.w - canvas_.u(32), canvas_.u(420)), inner = cardW - 2 * pad;
    float titleH = text_.height(Font::Title) + canvas_.u(12);
    float bodyH = 0;
    float labelW = std::min(canvas_.u(96), inner * 0.34f);
    if (dialog.kind == Dialog::Kind::Confirm) {
        bodyH = canvas_.paragraph(Font::Body, dialog.message, 0, 0, inner, color::text, false);
    } else if (dialog.kind == Dialog::Kind::Prompt) {
        bodyH = canvas_.u(44) + (dialog.error.empty() ? 0 : canvas_.paragraph(Font::Small, dialog.error, 0, 0, inner, color::accent, false) + canvas_.u(6));
    } else {
        for (const auto& [label, value] : dialog.facts) {
            bodyH += std::max(text_.height(Font::Small), canvas_.paragraph(Font::Small, value, 0, 0, inner - labelW, color::text, false)) + canvas_.u(6);
        }
    }
    float buttonsH = canvas_.u(40);
    float maxBody = safe_.h * 0.7f - titleH - buttonsH - 3 * pad;
    float shownBody = std::min(bodyH, maxBody);
    float cardH = pad + titleH + shownBody + pad + buttonsH + pad;
    // Prompts sit high, above the on-screen keyboard.
    float cardY = dialog.kind == Dialog::Kind::Prompt ? safe_.y + canvas_.u(48) : safe_.y + (safe_.h - cardH) / 2;
    Rect card{safe_.x + (safe_.w - cardW) / 2, cardY, cardW, cardH};
    // Tapping outside closes a card, except a text field, where it would lose what was typed.
    canvas_.modal(card, dialog.kind == Dialog::Kind::Prompt ? ui::Canvas::Action([] {}) : ui::Canvas::Action([this] { closeDialog(); }));
    canvas_.fill(card, color::raised);
    canvas_.outline(card, color::line, line);
    canvas_.fill({card.x, card.y, card.w, canvas_.u(2)}, color::accent);
    canvas_.label(Font::Title, dialog.title, card.x + pad, card.y + pad, color::bright, inner);

    Rect body{card.x + pad, card.y + pad + titleH, inner, shownBody};
    if (dialog.kind == Dialog::Kind::Confirm) {
        canvas_.paragraph(Font::Body, dialog.message, body.x, body.y, inner, color::text);
    } else if (dialog.kind == Dialog::Kind::Prompt) {
        Rect field{body.x, body.y, inner, canvas_.u(40)};
        canvas_.fill(field, color::background);
        canvas_.outline(field, color::accent, line);
        float textW = canvas_.label(Font::Body, dialog.input, field.x + canvas_.u(10), field.y + (field.h - text_.height(Font::Body)) / 2,
                                    color::bright, field.w - canvas_.u(24), Elide::Middle);
        // The caret: a block cursor, like a terminal.
        canvas_.fill({field.x + canvas_.u(11) + textW, field.y + canvas_.u(9), canvas_.u(8), field.h - canvas_.u(18)},
                     ui::withAlpha(color::accent, 0.8f));
        canvas_.onTap(field, [this] { SDL_StartTextInput(window_); });
        if (!dialog.error.empty()) canvas_.paragraph(Font::Small, dialog.error, body.x, field.bottom() + canvas_.u(6), inner, color::accent);
    } else {
        canvas_.scrollArea(body, &dialog.scroll, bodyH - shownBody);
        SDL_Rect clip{static_cast<int>(body.x), static_cast<int>(body.y), static_cast<int>(body.w), static_cast<int>(body.h)};
        SDL_SetRenderClipRect(renderer_, &clip);
        float y = body.y - dialog.scroll;
        for (const auto& [label, value] : dialog.facts) {
            canvas_.label(Font::Small, label, body.x, y, color::muted, labelW - canvas_.u(6));
            float h = canvas_.paragraph(Font::Small, value, body.x + labelW, y, inner - labelW, color::text);
            y += std::max(text_.height(Font::Small), h) + canvas_.u(6);
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
    }

    // Buttons, right-aligned; the last one is the main action.
    float x = card.right() - pad, y = card.bottom() - pad - buttonsH;
    std::vector<Choice> buttons = dialog.choices;
    if (dialog.kind == Dialog::Kind::Prompt) buttons = {{"Cancel", nullptr}, {"OK", nullptr}};
    for (size_t i = buttons.size(); i-- > 0;) {
        const Choice& choice = buttons[i];
        float w = canvas_.buttonWidth(choice.label);
        x -= w;
        bool main = i + 1 == buttons.size();
        std::function<void()> action;
        if (dialog.kind == Dialog::Kind::Prompt && main) {
            action = [this] {
                if (dialog_ && submitPrompt(*dialog_).ok()) closeDialog();
            };
        } else {
            action = [this, act = choice.action] {
                closeDialog();
                if (act) act();
            };
        }
        canvas_.button({x, y, w, buttonsH}, choice.label, std::move(action), main && !choice.danger, true,
                       choice.danger ? color::danger : color::text);
        x -= canvas_.u(8);
    }
}

void App::drawJob() {
    Progress::Snapshot progress = job_->progress().snapshot();
    float cardW = std::min(safe_.w - canvas_.u(32), canvas_.u(400)), pad = canvas_.u(16), inner = cardW - 2 * pad;
    float cardH = canvas_.u(170);
    Rect card{safe_.x + (safe_.w - cardW) / 2, safe_.y + (safe_.h - cardH) / 2, cardW, cardH};
    canvas_.modal(card, nullptr);  // nothing else reacts while a job runs
    if (job_->elapsed() < 0.25) return;  // quick jobs finish before a sheet would only flash

    canvas_.fill({0, 0, width_, height_}, ui::withAlpha(color::background, 0.65f));
    canvas_.fill(card, color::raised);
    canvas_.outline(card, color::line, std::max(1.0f, std::round(unit_ * 0.6f)));
    canvas_.fill({card.x, card.y, card.w, canvas_.u(2)}, color::accent);
    float y = card.y + pad;
    canvas_.label(Font::Title, job_->title(), card.x + pad, y, color::bright, inner, Elide::Middle);
    y += text_.height(Font::Title) + canvas_.u(6);
    canvas_.label(Font::Small, progress.current.empty() ? " " : progress.current, card.x + pad, y, color::muted, inner, Elide::Middle);
    y += text_.height(Font::Small) + canvas_.u(12);

    // The bar: bytes when the total is known, else items, else a sweep.
    Rect bar{card.x + pad, y, inner, canvas_.u(10)};
    canvas_.outline(bar, color::line, 1);
    double fraction = -1;
    if (progress.totalBytes > 0) fraction = static_cast<double>(progress.bytes) / static_cast<double>(progress.totalBytes);
    else if (progress.totalItems > 0) fraction = static_cast<double>(progress.items) / static_cast<double>(progress.totalItems);
    if (fraction >= 0) {
        canvas_.fill({bar.x, bar.y, bar.w * static_cast<float>(std::min(1.0, fraction)), bar.h}, color::accent);
    } else {
        float t = static_cast<float>(std::fmod(job_->elapsed(), 1.2) / 1.2);
        canvas_.fill({bar.x + (bar.w - bar.w * 0.25f) * t, bar.y, bar.w * 0.25f, bar.h}, color::accent);
    }
    y += bar.h + canvas_.u(10);
    double speed = static_cast<double>(progress.bytes) / std::max(0.1, job_->elapsed());
    std::string numbers;
    if (progress.totalBytes > 0) {
        numbers = format("%.0f%%  %s of %s  %s/s", 100.0 * std::min(1.0, fraction), formatSize(progress.bytes).c_str(),
                         formatSize(progress.totalBytes).c_str(), formatSize(static_cast<uint64_t>(speed)).c_str());
    } else if (progress.totalItems > 0) {
        numbers = formatCount(progress.items) + " of " + formatCount(progress.totalItems) + " items";
    } else {
        numbers = formatSize(progress.bytes) + "  " + formatDuration(job_->elapsed());
    }
    canvas_.label(Font::Small, numbers, card.x + pad, y, color::text, inner);

    bool cancelling = job_->progress().cancelled();
    const char* label = cancelling ? "Cancelling..." : "Cancel";
    float w = canvas_.buttonWidth(label), h = canvas_.u(38);
    canvas_.button({card.right() - pad - w, card.bottom() - pad - h, w, h}, label, [this] {
        if (job_) job_->progress().cancel();
    }, false, !cancelling);
}

}  // namespace inode
