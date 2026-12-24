#include "journal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr const char* kFile = "/journal.json";

json toJson(const Note& note) {
    json out = {{"id", note.id}, {"time", note.time}, {"text", note.text}};
    if (!note.photo.empty()) out["photo"] = note.photo;
    if (note.battery >= 0) out["battery"] = note.battery;
    if (note.locked) out["locked"] = true;
    if (note.pinned) out["pinned"] = true;
    if (note.place) out["place"] = {note.place->latitude, note.place->longitude, note.place->accuracy};
    return out;
}

Note fromJson(const json& in) {
    Note note;
    note.id = in.at("id").get<int>();
    note.time = in.at("time").get<std::int64_t>();
    note.text = in.at("text").get<std::string>();
    // Only a name inside the journal's folder is a photo.
    note.photo = fs::path(in.value("photo", "")).filename().string();
    note.battery = in.value("battery", -1);
    note.locked = in.value("locked", false);
    note.pinned = in.value("pinned", false);
    if (in.contains("place")) {
        const auto place = in.at("place").get<std::vector<double>>();
        if (place.size() == 3) note.place = Place{place[0], place[1], place[2]};
    }
    return note;
}

std::tm local(std::int64_t time) {
    const std::time_t value = static_cast<std::time_t>(time);
    std::tm parts{};
    localtime_r(&value, &parts);
    return parts;
}

std::string format(const char* pattern, const std::tm& parts) {
    char out[64];
    return std::string(out, std::strftime(out, sizeof out, pattern, &parts));
}

}  // namespace

Journal::Journal(std::string where) : folder(std::move(where)) {
    std::error_code ignored;
    fs::create_directories(folder, ignored);
    std::ifstream in(folder + kFile);
    if (!in) return;  // the first run
    try {
        const json data = json::parse(in);
        for (const json& note : data.at("notes")) list.push_back(fromJson(note));
    } catch (const json::exception&) {
        list.clear();
        damaged = true;
        in.close();
        fs::rename(folder + kFile, folder + kFile + ".damaged", ignored);
    }
    std::stable_sort(list.begin(), list.end(), [](const Note& a, const Note& b) { return a.time > b.time; });
    for (const Note& note : list) nextId = std::max(nextId, note.id + 1);
}

Note* Journal::find(int id) {
    const auto found = std::find_if(list.begin(), list.end(), [id](const Note& note) { return note.id == id; });
    return found == list.end() ? nullptr : &*found;
}

Note& Journal::add(std::string text, std::int64_t time) {
    Note note;
    note.id = nextId++;
    note.time = time;
    note.text = std::move(text);
    return *list.insert(list.begin(), std::move(note));
}

void Journal::remove(int id) {
    const Note* note = find(id);
    if (note == nullptr) return;
    std::error_code ignored;
    if (!note->photo.empty()) fs::remove(photoPath(note->photo), ignored);
    list.erase(list.begin() + (note - list.data()));
}

// Written to a second file first: a phone that turns off half way leaves the old journal whole.
bool Journal::save() const {
    json data = {{"version", 1}, {"notes", json::array()}};
    for (const Note& note : list) data["notes"].push_back(toJson(note));
    const std::string target = folder + kFile, temporary = target + ".new";
    {
        std::ofstream out(temporary, std::ios::trunc);
        // Text from other apps may not be valid UTF-8: replace what is not instead of throwing.
        out << data.dump(1, ' ', false, json::error_handler_t::replace);
        if (!out.flush()) return false;
    }
    std::error_code error;
    fs::rename(temporary, target, error);
    return !error;
}

std::optional<std::string> Journal::exportMarkdown(bool withLocked) const {
    const std::string path = folder + "/fieldbook.md";
    std::ofstream out(path, std::ios::trunc);
    out << "# Fieldbook\n";
    std::string day;
    for (const Note& note : list) {
        if (note.locked && !withLocked) continue;
        const std::string today = format("%Y-%m-%d", local(note.time));
        if (today != day) out << "\n## " << today << "\n";
        day = today;
        out << "\n**" << formatTime(note.time) << "**";
        if (note.place) out << " · " << formatPlace(*note.place);
        out << "\n\n" << note.text << "\n";
    }
    if (!out.flush()) return std::nullopt;
    return path;
}

std::string formatPlace(const Place& place) {
    char out[96];
    std::snprintf(out, sizeof out, "%.5f° %c  %.5f° %c", std::fabs(place.latitude), place.latitude < 0 ? 'S' : 'N',
                  std::fabs(place.longitude), place.longitude < 0 ? 'W' : 'E');
    return out;
}

std::string formatTime(std::int64_t time) { return format("%H:%M", local(time)); }

std::string formatDay(std::int64_t time) {
    const std::tm then = local(time);
    std::tm day = local(std::time(nullptr));
    auto same = [&] { return day.tm_year == then.tm_year && day.tm_yday == then.tm_yday; };
    if (same()) return "Today";
    day.tm_mday--;
    day.tm_isdst = -1;
    std::mktime(&day);  // also right on the first day of a month
    return same() ? "Yesterday" : format("%d %b %Y", then);
}
