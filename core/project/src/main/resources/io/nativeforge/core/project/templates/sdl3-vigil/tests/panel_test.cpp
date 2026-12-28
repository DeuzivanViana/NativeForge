// The web panel from the point of view of a browser, and of a page that should not get in.
#include <algorithm>

#include "base/clock.h"
#include "check.h"
#include "panel/web_files.h"
#include "station/station.h"
#include "support.h"
#include "watch/drawn_camera.h"

using namespace vigil;
using net::Request;
using net::Response;

namespace {

class TestVault final : public security::KeyVault {
public:
    std::optional<security::Bytes> wrap(const security::Bytes& secret) override { return flip(secret); }
    std::optional<security::Bytes> unwrap(const security::Bytes& wrapped) override { return flip(wrapped); }
    std::string name() const override { return "test vault"; }

private:
    static security::Bytes flip(security::Bytes bytes) {
        for (uint8_t& byte : bytes) byte ^= 0x5A;
        return bytes;
    }
};

struct House {
    House() { restart(); }
    void restart() {
        station.reset();
        // Any free port will do.
        station = std::make_unique<station::Station>(folder.file(), std::make_unique<TestVault>(), std::make_unique<watch::DrawnCamera>(), station::Ports{0, 0});
        host = "127.0.0.1:" + std::to_string(station->panel().port());
    }

    support::TemporaryFolder folder;
    std::unique_ptr<station::Station> station;
    std::string host;
};

std::string headerOf(const Response& response, const std::string& name) {
    const auto found = std::find_if(response.headers.begin(), response.headers.end(), [&name](const auto& header) { return header.first == name; });
    return found == response.headers.end() ? "" : found->second;
}

class Browser {
public:
    explicit Browser(House& house) : house_(house) {}

    Request request(const std::string& method, const std::string& path, const std::string& body = "") const {
        Request request;
        request.method = method;
        request.path = path;
        request.body = body;
        request.address = "192.168.0.9";
        request.headers = {{"host", house_.host}, {"cookie", cookie}};
        if (method == "POST") request.headers.insert({{"origin", "https://" + house_.host}, {"x-vigil", "1"}, {"x-vigil-guard", guard}});
        return request;
    }
    Response get(const std::string& path) const { return send(request("GET", path)); }
    Response post(const std::string& path, const std::string& body = "") const { return send(request("POST", path, body)); }
    Response send(const Request& request) const { return house_.station->panel().answer(request); }

    Response login(const std::string& code, bool trust = false) {
        Response response = post("/api/login", "code=" + code + (trust ? "&trust=1" : ""));
        const std::string set = headerOf(response, "Set-Cookie");
        cookie = set.substr(0, set.find(';'));
        constexpr std::string_view kBefore = "{\"guard\":\"";
        if (response.status == 200) guard = response.body.substr(kBefore.size(), response.body.size() - kBefore.size() - 2);
        return response;
    }
    void loginWithNewCode(bool trust = false) { login(house_.station->access().issueCode(wallSeconds()), trust); }

    std::string cookie, guard;

private:
    House& house_;
};

}  // namespace

TEST(strangersSeeOnlyTheLoginPage) {
    House house;
    const Browser browser(house);
    CHECK_EQ(200, browser.get("/").status);
    CHECK_EQ(200, browser.get("/js/app.js").status);
    for (const char* path : {"/api/status", "/api/live", "/api/clips", "/api/journal", "/api/pairing", "/api/sessions", "/api/activity", "/api/unknown",
                             "/api/clips/20260101-120000-abcd/video"}) {
        CHECK_EQ(401, browser.get(path).status);
    }
    CHECK_EQ(401, browser.post("/api/settings", "armed=0").status);
    CHECK(house.station->guard().settings().armed);
}

TEST(theCodeOpensThePanelOnce) {
    House house;
    Browser browser(house);
    CHECK_EQ(403, browser.login("WRONGONE").status);
    const std::string code = house.station->access().issueCode(wallSeconds());
    const Response response = browser.login(code);
    CHECK_EQ(200, response.status);
    const std::string cookie = headerOf(response, "Set-Cookie");
    for (const char* rule : {"__Host-", "Secure", "HttpOnly", "SameSite=Strict", "Path=/"}) CHECK(cookie.find(rule) != std::string::npos);
    CHECK_EQ(200, browser.get("/api/status").status);
    CHECK_EQ(404, browser.get("/api/unknown").status);
    CHECK_EQ(403, Browser(house).login(code).status);
}

TEST(otherSitesCannotUseTheSession) {
    House house;
    Browser browser(house);
    browser.loginWithNewCode();
    const auto refused = [&](const std::string& header, const std::string& value) {
        Request request = browser.request("POST", "/api/settings", "armed=0");
        request.headers[header] = value;
        const int status = browser.send(request).status;
        return status == 403 || status == 421;
    };
    CHECK(refused("origin", "https://evil.example"));
    CHECK(refused("origin", ""));
    CHECK(refused("x-vigil", ""));
    CHECK(refused("x-vigil-guard", "guess"));
    CHECK(refused("sec-fetch-site", "cross-site"));
    CHECK(refused("host", "evil.example:8443"));  // a foreign name that points here
    CHECK(house.station->guard().settings().armed);
    CHECK_EQ(200, browser.post("/api/settings", "armed=0").status);
    CHECK(!house.station->guard().settings().armed);
}

TEST(everyAnswerDefendsThePage) {
    House house;
    const Browser browser(house);
    for (const char* path : {"/", "/api/status", "/nothing"}) {
        const Response response = browser.get(path);
        const std::string policy = headerOf(response, "Content-Security-Policy");
        CHECK(policy.find("default-src 'none'") != std::string::npos && policy.find("unsafe") == std::string::npos);
        CHECK_EQ("nosniff", headerOf(response, "X-Content-Type-Options"));
        CHECK_EQ("no-store", headerOf(response, "Cache-Control"));
        CHECK_EQ("DENY", headerOf(response, "X-Frame-Options"));
    }
}

TEST(theSiteLoadsNothingFromOutside) {
    CHECK(!panel::webFiles().empty());
    for (const panel::WebFile& file : panel::webFiles()) {
        for (size_t at = file.content.find("http"); at != std::string_view::npos; at = file.content.find("http", at + 1)) {
            const std::string_view address = file.content.substr(at, 30);
            CHECK(!address.starts_with("http") || address.starts_with("http://www.w3.org/2000/svg") || address.find("://") == std::string_view::npos);
        }
        CHECK(file.content.find("innerHTML") == std::string_view::npos);
    }
}

TEST(settingsHaveToMakeSense) {
    House house;
    Browser browser(house);
    browser.loginWithNewCode();
    for (const char* form : {"stream=3", "armed=2", "quiet=1", "kinds=255", "storage=1", "unknown=1", "armed=x", "armed=0&video=9"}) {
        CHECK_EQ(400, browser.post("/api/settings", form).status);
    }
    CHECK(house.station->guard().settings() == storage::Settings());
    CHECK_EQ(200, browser.post("/api/settings", "stream=0&quiet=30").status);
    CHECK_EQ(30, static_cast<int>(house.station->guard().settings().detection.quietSeconds));
}

TEST(thePairingLineIsHiddenUntilThePhoneShowsIt) {
    House house;
    Browser browser(house);
    browser.loginWithNewCode();
    CHECK(browser.get("/api/pairing").body.find("VIGIL1") == std::string::npos);
    if (house.station->pairing().open(wallSeconds())) {  // needs a network
        CHECK(browser.get("/api/pairing").body.find("VIGIL1") != std::string::npos);
        house.station->pairing().close();
    }
    CHECK(browser.get("/api/pairing").body.find("VIGIL1") == std::string::npos);
}

TEST(aRestartKeepsWhatItShould) {
    House house;
    Browser browser(house);
    browser.loginWithNewCode(true);
    browser.post("/api/settings", "stream=2");
    const std::string fingerprint = house.station->identity().readableFingerprint();
    house.restart();
    CHECK_EQ(fingerprint, house.station->identity().readableFingerprint());
    CHECK(house.station->guard().settings().stream == storage::StreamQuality::Sharp);
    CHECK_EQ(200, browser.get("/api/status").status);
    CHECK_EQ("test vault", house.station->keyPlace());
    house.station->resetSecurity();
    house.host = "127.0.0.1:" + std::to_string(house.station->panel().port());
    CHECK(fingerprint != house.station->identity().readableFingerprint());
    CHECK_EQ(401, browser.get("/api/status").status);
}

TEST(theLivePictureComesWithItsDetections) {
    House house;
    Browser browser(house);
    browser.loginWithNewCode();
    CHECK(support::eventually([&] { return browser.get("/api/live").status == 200; }));
    const Response live = browser.get("/api/live");
    CHECK_EQ("image/jpeg", live.type);
    CHECK(live.body.starts_with("\xFF\xD8"));
    CHECK(headerOf(live, "X-Vigil-Detections").starts_with("["));
}
