// The notes and the file they are kept in. No Android and no drawing here.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct Place {
    double latitude = 0, longitude = 0;
    double accuracy = -1;  // metres; negative when unknown
};

struct Note {
    int id = 0;
    std::int64_t time = 0;  // seconds since 1970
    std::string text;
    std::string photo;  // file name in the journal's folder, or empty
    std::optional<Place> place;
    int battery = -1;  // percent when it was written, or -1
    bool locked = false;
    bool pinned = false;
};

class Journal {
public:
    // Reads the journal in `folder`. An unreadable file is set aside, never overwritten.
    explicit Journal(std::string folder);

    const std::vector<Note>& notes() const { return list; }  // newest first
    Note* find(int id);
    Note& add(std::string text, std::int64_t time);
    void remove(int id);
    bool save() const;

    std::string photoPath(const std::string& name) const { return folder + "/" + name; }

    // Writes the notes as a Markdown file and returns its path; locked ones only when `withLocked`.
    std::optional<std::string> exportMarkdown(bool withLocked) const;

    // True when the file could not be read at the start and was renamed.
    bool wasDamaged() const { return damaged; }

private:
    std::string folder;
    std::vector<Note> list;
    int nextId = 1;
    bool damaged = false;
};

std::string formatPlace(const Place& place);
std::string formatDay(std::int64_t time);   // "Today", "Yesterday", "12 Mar 2026"
std::string formatTime(std::int64_t time);  // "14:05"
