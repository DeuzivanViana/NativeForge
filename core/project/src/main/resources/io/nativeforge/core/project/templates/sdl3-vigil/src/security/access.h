// Who may use the web panel. There is no password to guess, steal or reuse: the phone's screen shows a code that works once
// and only for a few minutes, and the browser gets a random session in exchange.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "security/crypto.h"

namespace vigil::security {

// Slows down whoever fails, twice as much each time.
class Throttle {
public:
    // Seconds that `who` has to wait before trying again, 0 when it may.
    int64_t waitFor(const std::string& who, int64_t now) const;
    void fail(const std::string& who, int64_t now);
    void succeed(const std::string& who) { failures_.erase(who); }

private:
    struct Record {
        int count = 0;
        int64_t blockedUntil = 0, last = 0;
    };
    static constexpr size_t kMostRecords = 256;

    std::map<std::string, Record> failures_;
};

struct Session {
    Digest tokenHash{};     // the browser has the token, the phone only this
    std::string guard;      // must come with everything that changes something, against forged requests
    std::string address;
    int64_t created = 0, lastUsed = 0;
    bool trusted = false;   // "Remember this browser"
};

struct LoginResult {
    std::string token;        // empty when it failed
    int64_t waitSeconds = 0;  // more than 0: too many failures
};

// Times are seconds since 1970. Every function may be called from any thread.
class AccessControl {
public:
    static constexpr int64_t kCodeLifetime = 5 * 60;
    static constexpr int64_t kIdleTime = 30 * 60, kLongestSession = 12 * 3600, kTrustedTime = 30LL * 24 * 3600;

    // Makes a new code for the screen. It replaces the one before.
    std::string issueCode(int64_t now);
    void withdrawCode();
    // Empty once it was used, replaced, guessed at too often or is too old.
    std::string code(int64_t now) const;

    LoginResult login(const std::string& address, const std::string& code, bool trusted, int64_t now);
    // The session of a token, marked as used now.
    std::optional<Session> find(const std::string& token, int64_t now);
    void logout(const std::string& token);
    void logoutEveryone();
    std::vector<Session> sessions(int64_t now) const;

    // Trusted sessions survive a restart. `changed` is called when they should be saved again.
    Bytes save() const;
    void restore(const Bytes& saved);
    void onChange(std::function<void()> changed) { changed_ = std::move(changed); }

private:
    static bool isAlive(const Session& session, int64_t now);
    void dropDeadSessions(int64_t now);

    mutable std::mutex mutex_;
    std::string code_;
    int64_t codeExpires_ = 0;
    int wrongCodes_ = 0;
    Throttle throttle_;
    std::vector<Session> sessions_;
    std::function<void()> changed_;
};

// "ABCD-EFGH" for the screen.
std::string readableCode(const std::string& code);

}  // namespace vigil::security
