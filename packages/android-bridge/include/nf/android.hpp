/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_ANDROID_HPP
#define NF_ANDROID_HPP

/*
 * C++17 face of the library: std::string, std::optional and an Event that owns its text.
 * It only wraps the C functions, so both can be mixed. The C headers explain each call.
 *
 *     nf::dialog::input(1, "Your name");
 *     while (auto event = nf::poll()) {
 *         if (event->type == NF_EVENT_DIALOG && event->id == 1 && event->ok()) greet(event->text);
 *     }
 */

#include <array>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "android.h"

namespace nf {

struct Event {
    nf_event_type type = NF_EVENT_NONE;
    int id = 0;
    nf_result result = NF_FAILED;
    std::array<int, 5> value{};
    std::string text;

    bool ok() const { return result == NF_OK; }
};

inline std::optional<Event> poll() {
    nf_event raw;
    if (!nf_poll_event(&raw)) return std::nullopt;
    Event event;
    event.type = raw.type;
    event.id = raw.id;
    event.result = raw.result;
    for (std::size_t i = 0; i < event.value.size(); i++) event.value[i] = raw.value[i];
    event.text = raw.text;
    return event;
}

inline bool available() { return nf_available(); }

inline nf_result toast(const std::string& text, bool longTime = false) { return nf_toast(text.c_str(), longTime); }
inline nf_result openUrl(const std::string& url) { return nf_open_url(url.c_str()); }
inline nf_result shareText(const std::string& text, const std::string& title = "") {
    return nf_share_text(title.empty() ? nullptr : title.c_str(), text.c_str());
}
inline nf_result shareFile(const std::string& path, const char* mimeType = nullptr) { return nf_share_file(path.c_str(), mimeType); }
inline nf_result openFile(const std::string& path, const char* mimeType = nullptr) { return nf_open_file(path.c_str(), mimeType); }

namespace permission {
inline nf_result status(const std::string& name) { return nf_permission_status(name.c_str()); }
inline nf_result request(int id, const std::string& names) { return nf_permission_request(id, names.c_str()); }
}  // namespace permission

namespace device {
inline nf_result systemBars(bool shown, std::uint32_t color) { return nf_system_bars(shown, color); }
inline int keyboardHeight() { return nf_keyboard_height(); }
inline std::optional<nf_battery> battery() {
    nf_battery battery;
    if (nf_battery_read(&battery) != NF_OK) return std::nullopt;
    return battery;
}
inline std::optional<nf_network> network() {
    nf_network network;
    if (nf_network_read(&network, nullptr) != NF_OK) return std::nullopt;
    return network;
}
inline std::string info(nf_info what) {
    char text[256];
    return nf_device_info(what, text, sizeof text) == NF_OK ? text : "";
}
inline bool darkTheme() { return nf_dark_theme(); }
inline nf_result torch(bool on) { return nf_torch(on); }
inline nf_result brightness(float level) { return nf_brightness(level); }
inline nf_result keepScreenOn(bool on) { return nf_keep_screen_on(on); }
}  // namespace device

namespace haptics {
inline nf_result play(nf_haptic effect) { return nf_haptic_play(effect); }
inline nf_result vibrate(int milliseconds, int strength = 0) { return nf_vibrate(milliseconds, strength); }
inline nf_result pattern(const std::vector<int>& timings, int repeat = -1) {
    return nf_vibrate_pattern(timings.data(), nullptr, static_cast<int>(timings.size()), repeat);
}
inline nf_result stop() { return nf_vibrate_stop(); }
}  // namespace haptics

namespace clipboard {
inline nf_result set(const std::string& text) { return nf_clipboard_set(text.c_str()); }
inline std::optional<std::string> get() {
    char* raw = nf_clipboard_get();
    if (raw == nullptr) return std::nullopt;
    std::string text = raw;
    std::free(raw);
    return text;
}
}  // namespace clipboard

namespace dialog {
/* An empty `cancel` shows one button only. */
inline nf_result message(int id, const std::string& title, const std::string& text, const char* ok = nullptr, const std::string& cancel = "") {
    return nf_dialog_message(id, title.c_str(), text.c_str(), ok, cancel.empty() ? nullptr : cancel.c_str());
}
inline nf_result input(int id, const std::string& title, const std::string& hint = "", const std::string& initial = "",
                       nf_input kind = NF_INPUT_TEXT) {
    return nf_dialog_input(id, title.c_str(), hint.c_str(), initial.c_str(), kind);
}
inline nf_result choose(int id, const std::string& title, const std::vector<std::string>& items) {
    std::vector<const char*> raw;
    for (const std::string& item : items) raw.push_back(item.c_str());
    return nf_dialog_choose(id, title.c_str(), raw.data(), static_cast<int>(raw.size()));
}
inline nf_result date(int id, int year, int month, int day) { return nf_dialog_date(id, year, month, day); }
inline nf_result time(int id, int hour, int minute) { return nf_dialog_time(id, hour, minute); }
}  // namespace dialog

namespace files {
inline nf_result pick(int id, const char* mimeType = nullptr) { return nf_file_pick(id, mimeType); }
inline nf_result save(int id, const std::string& path, const char* mimeType = nullptr, const char* name = nullptr) {
    return nf_file_save(id, path.c_str(), mimeType, name);
}
}  // namespace files

namespace speech {
inline nf_result speak(int id, const std::string& text, bool interrupt = true) { return nf_speak(id, text.c_str(), interrupt); }
inline nf_result voice(const char* language, float rate = 1.0f, float pitch = 1.0f) { return nf_speech_voice(language, rate, pitch); }
inline nf_result stop() { return nf_speech_stop(); }
inline bool speaking() { return nf_speaking(); }
inline nf_result listen(int id, const char* prompt = nullptr, const char* language = nullptr) { return nf_listen(id, prompt, language); }
}  // namespace speech

namespace notify {
inline nf_result status() { return nf_notify_status(); }
inline nf_result request(int id) { return nf_notify_request(id); }
inline nf_result show(int id, const std::string& title, const std::string& text) { return nf_notify(id, title.c_str(), text.c_str()); }
inline nf_result progress(int id, const std::string& title, const std::string& text, int percent) {
    return nf_notify_progress(id, title.c_str(), text.c_str(), percent);
}
inline nf_result cancel(int id) { return nf_notify_cancel(id); }
}  // namespace notify

namespace location {
inline nf_result status() { return nf_location_status(); }
inline nf_result start(int intervalMs = 1000) { return nf_location_start(intervalMs); }
inline nf_result stop() { return nf_location_stop(); }
inline std::optional<nf_position> get() {
    nf_position position;
    if (!nf_location_get(&position)) return std::nullopt;
    return position;
}
}  // namespace location

namespace biometric {
inline nf_result status(bool allowScreenLock = true) { return nf_biometric_status(allowScreenLock); }
inline nf_result ask(int id, const std::string& title, const std::string& text = "", bool allowScreenLock = true) {
    return nf_biometric_ask(id, title.c_str(), text.c_str(), allowScreenLock);
}
}  // namespace biometric

namespace storage {
struct Volume {
    std::string name, path;
    bool primary = false, removable = false, readOnly = false;
};
inline nf_result access() { return nf_storage_access(); }
inline nf_result requestAccess(int id) { return nf_storage_request_access(id); }
inline std::vector<Volume> volumes() {
    std::vector<nf_volume> raw(16);
    const int count = nf_storage_volumes(raw.data(), static_cast<int>(raw.size()));
    std::vector<Volume> volumes;
    for (int i = 0; i < count && i < static_cast<int>(raw.size()); i++) {
        const nf_volume& volume = raw[static_cast<std::size_t>(i)];
        volumes.push_back({volume.name, volume.path, volume.primary, volume.removable, volume.read_only});
    }
    return volumes;
}
inline nf_result scan(const std::string& path) { return nf_storage_scan(path.c_str()); }
}  // namespace storage

namespace package {
struct Info {
    std::string label, id, version;
    std::int64_t versionCode = 0;
    int minSdk = 0, targetSdk = 0;
};
inline std::optional<Info> read(const std::string& path) {
    nf_package raw;
    if (nf_package_read(path.c_str(), &raw) != NF_OK) return std::nullopt;
    return Info{raw.label, raw.id, raw.version, raw.version_code, raw.min_sdk, raw.target_sdk};
}
inline nf_result saveIcon(const std::string& path, const std::string& png, int size) { return nf_package_icon(path.c_str(), png.c_str(), size); }
inline nf_result install(const std::string& path) { return nf_package_install(path.c_str()); }

struct Installed {
    Info info;
    std::string path;
    int parts = 1;
    bool system = false;
    std::int64_t updated = 0;
};
inline std::vector<Installed> installed() {
    std::vector<nf_installed> raw(1024);
    int count = nf_package_installed(raw.data(), static_cast<int>(raw.size()));
    if (count > static_cast<int>(raw.size())) {
        raw.resize(static_cast<std::size_t>(count));
        const int again = nf_package_installed(raw.data(), count);
        if (again < count) count = again;
    }
    std::vector<Installed> apps;
    for (int i = 0; i < count; i++) {
        const nf_installed& app = raw[static_cast<std::size_t>(i)];
        const nf_package& package = app.package;
        apps.push_back({Info{package.label, package.id, package.version, package.version_code, package.min_sdk, package.target_sdk}, app.path,
                        app.parts, app.system, app.updated});
    }
    return apps;
}
// Every APK file of an installed app, the main one first.
inline std::vector<std::string> parts(const std::string& id) {
    std::vector<std::string> paths;
    char path[512];
    while (nf_package_part(id.c_str(), static_cast<int>(paths.size()), path, sizeof path) == NF_OK) paths.emplace_back(path);
    return paths;
}
inline nf_result saveInstalledIcon(const std::string& id, const std::string& png, int size) {
    return nf_package_installed_icon(id.c_str(), png.c_str(), size);
}
inline nf_result open(const std::string& id) { return nf_package_open(id.c_str()); }
inline nf_result details(const std::string& id) { return nf_package_details(id.c_str()); }
inline nf_result uninstall(const std::string& id) { return nf_package_uninstall(id.c_str()); }
}  // namespace package

namespace secret {  // small secrets encrypted by the Android Keystore; empty when it refuses
inline std::optional<std::vector<std::uint8_t>> seal(const std::string& name, const std::vector<std::uint8_t>& data) {
    std::vector<std::uint8_t> sealed(data.size() + NF_SECRET_OVERHEAD);
    std::size_t size = 0;
    if (nf_secret_seal(name.c_str(), data.data(), data.size(), sealed.data(), sealed.size(), &size) != NF_OK) return std::nullopt;
    sealed.resize(size);
    return sealed;
}
inline std::optional<std::vector<std::uint8_t>> open(const std::string& name, const std::vector<std::uint8_t>& sealed) {
    std::vector<std::uint8_t> data(sealed.size());
    std::size_t size = 0;
    if (nf_secret_open(name.c_str(), sealed.data(), sealed.size(), data.data(), data.size(), &size) != NF_OK) return std::nullopt;
    data.resize(size);
    return data;
}
}  // namespace secret

namespace net {
// Runs on the thread that calls it until the file is complete. `progress(done, total)` returns false to stop.
inline nf_result download(const std::string& url, const std::string& path, std::function<bool(std::int64_t, std::int64_t)> progress = {}) {
    const auto told = [](std::int64_t done, std::int64_t total, void* user) { return (*static_cast<std::function<bool(std::int64_t, std::int64_t)>*>(user))(done, total); };
    return nf_download(url.c_str(), path.c_str(), progress ? +told : nullptr, &progress);
}
}  // namespace net

}  // namespace nf

#endif
