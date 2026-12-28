#include "security/access.h"

#include <algorithm>
#include <cctype>

#include "link/bytes.h"
#include "link/pairing.h"

namespace vigil::security {
namespace {

// 32 characters that nobody confuses: 8 of them are 40 random bits, against at most 5 guesses.
constexpr std::string_view kCodeCharacters = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
constexpr size_t kCodeLength = 8;
constexpr int kMostWrongCodes = 5;
constexpr size_t kMostSessions = 8;
constexpr int kFreeFailures = 2, kMostDoublings = 9;
constexpr int64_t kForgetFailures = 3600;

std::string clean(const std::string& typed) {
    std::string code;
    for (const char c : typed) {
        if (std::isalnum(static_cast<unsigned char>(c))) code += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return code;
}

// Through a hash, so the comparison takes the same time whatever the length and the first wrong character.
bool sameText(const std::string& a, const std::string& b) { return link::sameSecret(sha256(a), sha256(b)); }

}  // namespace

int64_t Throttle::waitFor(const std::string& who, int64_t now) const {
    const auto record = failures_.find(who);
    return record == failures_.end() ? 0 : std::max<int64_t>(record->second.blockedUntil - now, 0);
}

void Throttle::fail(const std::string& who, int64_t now) {
    std::erase_if(failures_, [now](const auto& entry) { return now - entry.second.last > kForgetFailures; });
    if (failures_.size() >= kMostRecords && !failures_.contains(who)) {
        failures_.erase(std::min_element(failures_.begin(), failures_.end(), [](const auto& a, const auto& b) { return a.second.last < b.second.last; }));
    }
    Record& record = failures_[who];
    record.count++;
    record.last = now;
    if (record.count > kFreeFailures) record.blockedUntil = now + (int64_t{2} << std::min(record.count - kFreeFailures, kMostDoublings));
}

std::string AccessControl::issueCode(int64_t now) {
    const std::lock_guard lock(mutex_);
    code_.clear();
    for (const uint8_t byte : randomArray<std::array<uint8_t, kCodeLength>>()) code_ += kCodeCharacters[byte % kCodeCharacters.size()];
    codeExpires_ = now + kCodeLifetime;
    wrongCodes_ = 0;
    return code_;
}

void AccessControl::withdrawCode() {
    const std::lock_guard lock(mutex_);
    code_.clear();
}

std::string AccessControl::code(int64_t now) const {
    const std::lock_guard lock(mutex_);
    return now < codeExpires_ ? code_ : std::string();
}

LoginResult AccessControl::login(const std::string& address, const std::string& typed, bool trusted, int64_t now) {
    LoginResult result;
    {
        const std::lock_guard lock(mutex_);
        result.waitSeconds = throttle_.waitFor(address, now);
        if (result.waitSeconds > 0) return result;
        const bool valid = !code_.empty() && now < codeExpires_;
        if (!sameText(clean(typed), code_) || !valid) {
            throttle_.fail(address, now);
            if (++wrongCodes_ >= kMostWrongCodes) code_.clear();
            return result;
        }
        code_.clear();
        throttle_.succeed(address);
        dropDeadSessions(now);
        if (sessions_.size() >= kMostSessions) {
            sessions_.erase(std::min_element(sessions_.begin(), sessions_.end(), [](const Session& a, const Session& b) { return a.lastUsed < b.lastUsed; }));
        }
        result.token = toHex(randomArray<Key>());
        sessions_.push_back({sha256(result.token), toHex(randomArray<Key>()), address, now, now, trusted});
    }
    if (changed_) changed_();
    return result;
}

bool AccessControl::isAlive(const Session& session, int64_t now) {
    if (session.trusted) return now - session.created < kTrustedTime;
    return now - session.created < kLongestSession && now - session.lastUsed < kIdleTime;
}

void AccessControl::dropDeadSessions(int64_t now) {
    std::erase_if(sessions_, [now](const Session& session) { return !isAlive(session, now); });
}

std::optional<Session> AccessControl::find(const std::string& token, int64_t now) {
    if (token.empty()) return std::nullopt;
    const Digest hash = sha256(token);
    const std::lock_guard lock(mutex_);
    dropDeadSessions(now);
    for (Session& session : sessions_) {
        if (!link::sameSecret(session.tokenHash, hash)) continue;
        session.lastUsed = now;
        return session;
    }
    return std::nullopt;
}

void AccessControl::logout(const std::string& token) {
    const Digest hash = sha256(token);
    {
        const std::lock_guard lock(mutex_);
        std::erase_if(sessions_, [&hash](const Session& session) { return session.tokenHash == hash; });
    }
    if (changed_) changed_();
}

void AccessControl::logoutEveryone() {
    {
        const std::lock_guard lock(mutex_);
        sessions_.clear();
        code_.clear();
    }
    if (changed_) changed_();
}

std::vector<Session> AccessControl::sessions(int64_t now) const {
    const std::lock_guard lock(mutex_);
    std::vector<Session> alive;
    std::copy_if(sessions_.begin(), sessions_.end(), std::back_inserter(alive), [now](const Session& session) { return isAlive(session, now); });
    return alive;
}

Bytes AccessControl::save() const {
    const std::lock_guard lock(mutex_);
    link::ByteWriter writer;
    for (const Session& session : sessions_) {
        if (!session.trusted) continue;
        writer.raw(session.tokenHash.data(), session.tokenHash.size()).text(session.guard).text(session.address).number(session.created);
    }
    return writer.take();
}

void AccessControl::restore(const Bytes& saved) {
    const std::lock_guard lock(mutex_);
    link::ByteReader reader(saved);
    while (!reader.finished() && sessions_.size() < kMostSessions) {
        Session session;
        reader.raw(session.tokenHash.data(), session.tokenHash.size());
        session.guard = reader.text();
        session.address = reader.text();
        session.created = session.lastUsed = reader.number<int64_t>();
        session.trusted = true;
        if (!reader.ok()) return;
        sessions_.push_back(std::move(session));
    }
}

std::string readableCode(const std::string& code) {
    return code.size() == kCodeLength ? code.substr(0, kCodeLength / 2) + "-" + code.substr(kCodeLength / 2) : code;
}

}  // namespace vigil::security
