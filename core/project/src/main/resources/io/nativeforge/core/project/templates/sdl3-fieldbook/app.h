// The two screens and everything they ask Android for through <nf/android.hpp>.
#pragma once

#include <SDL3/SDL.h>

#include <string>

#include "journal.h"
#include "ui.h"

namespace nf {
struct Event;
}

class App {
public:
    App(SDL_Window* window, SDL_Renderer* renderer, std::string folder);

    void update();  // answers from Android, position, battery
    void draw();
    bool back();    // false when there is nowhere to go back to
    void sentToBackground();
    void broughtBack();
    bool busy() const { return speaking || ui::moving(); }

private:
    void answered(const nf::Event& event);
    void menuChosen(int index);

    void drawList(const SDL_FRect& screen, const SDL_Rect& safe);
    void drawHeader(const SDL_FRect& area, float top, float left, float right);
    void drawCard(const Note& note, const SDL_FRect& area);
    void drawNote(const SDL_FRect& screen, const SDL_Rect& safe);
    float drawActions(Note& note, float x, float y, float width);

    void write(const std::string& text);
    void open(int id);
    void close();
    void changed();  // saves and says so if it fails
    void unlock(int then);
    bool hidden(const Note& note) const { return note.locked && !unlocked; }
    void pin(Note& note);
    void exportJournal(bool share);
    void followPlace();

    SDL_Window* window;
    SDL_Renderer* renderer;
    Journal journal;

    int shown = 0;          // id of the open note, 0 for the list
    int photoFor = 0;       // the note a picked photo goes to, 0 for a new one
    int openAfterUnlock = 0;
    float listScroll = 0, noteScroll = 0;
    bool unlocked = false;  // locked notes are readable until the app leaves the screen
    bool torch = false;
    bool speaking = false;

    // Shown in the header.
    int battery = -1;
    bool charging = false;
    std::string status;
    Uint64 lastCheck = 0;
};
