#pragma once

#include <functional>
#include <string>
#include <vector>

#include "base/color.h"
#include "base/pixels.h"
#include "base/progress.h"
#include "base/status.h"

namespace kortavo::studio {

// A file the user chose. `source` may be no path but an address only the phone understands.
struct PickedFile {
    std::string source, name;
};

enum class PickKind { Visuals, Sounds, Subtitles, Models };

// What the program asks of the phone around it. platform/ implements it.
class Phone {
public:
    virtual ~Phone() = default;

    // Lets the user choose files. `picked` runs later on the thread of the screen, or never when nothing was chosen.
    virtual void pick(PickKind kind, bool many, std::function<void(std::vector<PickedFile>)> picked) = 0;
    // Brings a chosen file into a folder of the program. From any thread.
    virtual Status copy(const std::string& source, const std::string& path, Progress& progress) = 0;

    // Puts a movie or a picture where the gallery finds it, and says where that is. From any thread.
    virtual Status publish(const std::string& path, Progress& progress, std::string& place) = 0;
    // Asks the user where to put a copy.
    virtual Status saveAs(const std::string& path) = 0;
    virtual Status share(const std::string& path) = 0;
    virtual Status savePicture(const Pixels& pixels, const std::string& path) = 0;

    // A tap of the vibration motor that a finger can feel, such as when a clip snaps.
    virtual void tick() = 0;
    virtual void keepAwake(bool awake) = 0;
    // The bars with the clock and with the navigation buttons, which lie on `behind`.
    virtual void showSystemBars(bool shown, Color behind) = 0;
    virtual bool prefersDark() const = 0;
    virtual std::string clipboard() const = 0;
    virtual void setClipboard(const std::string& text) = 0;
    // Of its texts, as in captions/languages.h.
    virtual std::string language() const = 0;
    // Brings a file from an https address. From any thread; nothing is left when it fails.
    virtual Status download(const std::string& address, const std::string& path, Progress& progress) = 0;
    virtual Status openPage(const std::string& address) = 0;  // in the browser
};

}  // namespace kortavo::studio
