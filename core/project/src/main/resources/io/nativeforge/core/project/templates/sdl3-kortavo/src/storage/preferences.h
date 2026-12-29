#pragma once

#include <string>

namespace kortavo::storage {

// What the user sets once for all projects.
struct Preferences {
    enum class Look { System, Dark, Light };
    enum class Preview { Auto, Sharp, Smooth };

    Look look = Look::System;
    Preview preview = Preview::Auto;
    bool vibration = true, snapping = true;
    bool thirds = false, safeAreas = false, scopes = false;  // over the preview, never in the movie

    int ratioWidth = 9, ratioHeight = 16;  // of new projects
    bool formatOfFirst = true;             // they take the one of the first video instead

    // What the export begins with: the last choice.
    int shortSide = 1080, framesPerSecond = 30, codec = 0;
    float quality = 0.5f;

    std::string speechModel;  // a file; empty: none yet
    std::string speechLanguage;  // "auto": found out by listening; empty: the one of the phone
    bool speechToEnglish = false;  // a translation besides

    bool operator==(const Preferences&) const = default;
};

// Keeps them in a file. A file that is damaged or missing gives the defaults.
class PreferencesFile {
public:
    explicit PreferencesFile(std::string path);

    const Preferences& get() const { return now_; }
    // The path of another file that belongs to no project, in the same folder.
    std::string beside(const std::string& name) const;
    // Writes the file at once.
    template <typename Change>
    void change(Change change) {
        Preferences next = now_;
        change(next);
        if (next == now_) return;
        now_ = next;
        save();
    }

private:
    void save() const;

    std::string path_;
    Preferences now_;
};

}  // namespace kortavo::storage
