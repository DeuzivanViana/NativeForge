#include <algorithm>

#include "check.h"
#include "security/access.h"
#include "security/crypto.h"
#include "security/identity.h"

using namespace vigil::security;

namespace {

constexpr int64_t kNow = 1'700'000'000;
const Bytes kText{'s', 'e', 'c', 'r', 'e', 't'};

}  // namespace

TEST(encryptedDataCannotBeChangedOrMoved) {
    const Key key = randomArray<Key>();
    Bytes sealed = encrypt(key, 7, "clip", kText.data(), kText.size());
    CHECK(decrypt(key, 7, "clip", sealed.data(), sealed.size()) == kText);
    CHECK(!decrypt(key, 8, "clip", sealed.data(), sealed.size()));
    CHECK(!decrypt(key, 7, "other", sealed.data(), sealed.size()));
    CHECK(!decrypt(randomArray<Key>(), 7, "clip", sealed.data(), sealed.size()));
    CHECK(!decrypt(key, 7, "clip", sealed.data(), kTagSize - 1));
    sealed[0] ^= 1;
    CHECK(!decrypt(key, 7, "clip", sealed.data(), sealed.size()));
}

TEST(sealingTwiceLooksDifferent) {
    const Key key = randomArray<Key>();
    const Bytes first = seal(key, "a", kText), second = seal(key, "a", kText);
    CHECK(first != second);
    CHECK(unseal(key, "a", first) == kText && unseal(key, "a", second) == kText);
    CHECK(!unseal(key, "b", first));
}

TEST(aCodeWorksOnce) {
    AccessControl access;
    const std::string code = access.issueCode(kNow);
    const LoginResult first = access.login("a", code, false, kNow + 1);
    CHECK(!first.token.empty());
    CHECK(access.find(first.token, kNow + 2).has_value());
    CHECK(access.login("b", code, false, kNow + 3).token.empty());
}

TEST(aCodeGetsOld) {
    AccessControl access;
    const std::string code = access.issueCode(kNow);
    CHECK(access.login("a", code, false, kNow + AccessControl::kCodeLifetime + 1).token.empty());
    CHECK(access.code(kNow + AccessControl::kCodeLifetime + 1).empty());
}

TEST(guessingIsSlowedDownAndUsesTheCodeUp) {
    AccessControl access;
    const std::string code = access.issueCode(kNow);
    int64_t waited = 0;
    for (int i = 0; i < 40; i++) {
        const LoginResult result = access.login("a", "AAAAAAAA", false, kNow);
        CHECK(result.token.empty());
        waited = std::max(waited, result.waitSeconds);
    }
    CHECK(waited > 0);
    // Other addresses do not help either: the code itself is withdrawn after a few wrong ones.
    for (int i = 0; i < 40; i++) access.login("other" + std::to_string(i), "AAAAAAAA", false, kNow);
    CHECK(access.login("owner", code, false, kNow).token.empty());
}

TEST(sessionsEnd) {
    AccessControl access;
    const std::string token = access.login("a", access.issueCode(kNow), false, kNow).token;
    CHECK(!access.find(token, kNow + AccessControl::kIdleTime + 1));
    const std::string second = access.login("a", access.issueCode(kNow), false, kNow).token;
    access.logout(second);
    CHECK(!access.find(second, kNow));
    const std::string third = access.login("a", access.issueCode(kNow), true, kNow).token;
    access.logoutEveryone();
    CHECK(!access.find(third, kNow));
}

TEST(onlyRememberedBrowsersSurviveARestartAndTheFileHasNoToken) {
    AccessControl access;
    const std::string trusted = access.login("a", access.issueCode(kNow), true, kNow).token;
    const std::string other = access.login("b", access.issueCode(kNow), false, kNow).token;
    const Bytes saved = access.save();
    const std::string text(saved.begin(), saved.end());
    CHECK(text.find(trusted) == std::string::npos);
    AccessControl after;
    after.restore(saved);
    CHECK(after.find(trusted, kNow + 60).has_value());
    CHECK(!after.find(other, kNow + 60));
    CHECK(!after.find(trusted, kNow + AccessControl::kTrustedTime + 1));
}

TEST(anIdentitySurvivesSaving) {
    const Identity identity = Identity::create();
    const Bytes bytes = identity.toBytes();
    const auto restored = Identity::fromBytes(bytes);
    CHECK(restored && restored->fingerprint() == identity.fingerprint());
    CHECK(!Identity::fromBytes(Bytes(bytes.begin(), bytes.end() - 5)));
    CHECK(Identity::create().fingerprint() != identity.fingerprint());
    CHECK_EQ(size_t{32 * 3 - 1}, identity.readableFingerprint().size());
}
