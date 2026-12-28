#include "panel/web_panel.h"

#include <algorithm>
#include <memory>

#include "base/clock.h"
#include "base/json.h"
#include "media/picture.h"
#include "panel/request_guard.h"
#include "panel/views.h"
#include "panel/web_files.h"

namespace vigil::panel {
namespace {

using net::Request;
using net::Response;
using security::Session;

// The "__Host-" makes browsers insist on HTTPS and on this exact address.
constexpr const char* kCookie = "__Host-vigil";
constexpr const char* kCookieRules = "; Path=/; Secure; HttpOnly; SameSite=Strict";
constexpr const char* kClips = "/api/clips/";
constexpr int kLiveQuality = 75;

Response done() { return Response::json("{}"); }

Response jpeg(const std::vector<uint8_t>& data) {
    if (data.empty()) return Response::error(404, "There is no picture.");
    Response response;
    response.type = "image/jpeg";
    response.body.assign(data.begin(), data.end());
    return response;
}

std::string guardOf(const Session& session) { return Json().beginObject().field("guard", session.guard).endObject().text(); }

std::optional<Response> staticFile(const std::string& path) {
    const std::string wanted = path == "/" ? "/index.html" : path;
    for (const WebFile& file : webFiles()) {
        if (file.path != wanted) continue;
        Response response;
        response.type = file.type;
        response.body = file.content;
        return response;
    }
    return std::nullopt;
}

}  // namespace

WebPanel::WebPanel(const security::Identity& identity, PanelServices services) : services_(services), reads_(makeReads()), writes_(makeWrites()), server_(identity, {}) {}

bool WebPanel::start(uint16_t port) {
    return server_.start(port, [this](net::TlsConnection& connection) {
        net::serveHttp(connection, [this](const Request& request) { return answer(request); });
    });
}

WebPanel::Routes WebPanel::makeReads() {
    const auto view = [](auto text) { return [text](const Request&, const Session&) { return Response::json(text()); }; };
    return {
        {"/api/session", [](const Request&, const Session& session) { return Response::json(guardOf(session)); }},
        {"/api/sessions", [this](const Request&, const Session& session) { return Response::json(sessionsView(services_.access, session)); }},
        {"/api/status", view([this] { return statusView(services_.guard, services_.clips, services_.pairing); })},
        {"/api/activity", view([this] { return activityView(services_.guard); })},
        {"/api/clips", view([this] { return clipsView(services_.clips); })},
        {"/api/journal", view([this] { return journalView(services_.journal); })},
        {"/api/pairing", view([this] { return pairingView(services_.pairing); })},
        {"/api/live", [this](const Request& request, const Session&) { return showLive(request); }},
    };
}

WebPanel::Routes WebPanel::makeWrites() {
    const auto action = [this](Response (WebPanel::*method)(const Request&)) {
        return [this, method](const Request& request, const Session&) { return (this->*method)(request); };
    };
    return {
        {"/api/settings", action(&WebPanel::changeSettings)},
        {"/api/logout", action(&WebPanel::logout)},
        {"/api/logout-all", action(&WebPanel::logoutEveryone)},
        {"/api/clear-clips", action(&WebPanel::clearClips)},
    };
}

Response WebPanel::answer(const Request& request) {
    auto refused = refuse(request, ownHosts(server_.port()));
    Response response = refused ? std::move(*refused) : dispatch(request);
    addSecurityHeaders(response);
    return response;
}

Response WebPanel::dispatch(const Request& request) {
    const bool writes = request.method == "POST";
    if (!writes) {
        if (auto file = staticFile(request.path)) return std::move(*file);
    }
    if (writes && request.path == "/api/login") return login(request);

    // Everything below is for people who are logged in, and nothing says whether it exists to anybody else.
    const auto session = services_.access.find(request.cookie(kCookie), wallSeconds());
    if (!session) return Response::error(401, "Log in first.");
    if (writes && request.header("x-vigil-guard") != session->guard) return Response::error(403, "This page is too old. Load it again.");

    if (request.path.starts_with(kClips)) return answerClip(request);
    const Routes& routes = writes ? writes_ : reads_;
    const auto route = routes.find(request.path);
    if (route == routes.end()) return Response::error(404, "There is nothing here.");
    return route->second(request, *session);
}

Response WebPanel::login(const Request& request) {
    const net::Fields form = request.form();
    const auto code = form.find("code");
    const bool trusted = form.contains("trust");
    const security::LoginResult result =
        services_.access.login(request.address, code == form.end() ? std::string() : code->second, trusted, wallSeconds());
    if (result.waitSeconds > 0) {
        Response response = Response::error(429, "Too many wrong codes. Wait " + std::to_string(result.waitSeconds) + " seconds.");
        response.headers.emplace_back("Retry-After", std::to_string(result.waitSeconds));
        return response;
    }
    if (result.token.empty()) {
        services_.journal.add(storage::Topic::Security, "Wrong access code from " + request.address);
        return Response::error(403, "This code is wrong or too old. The phone shows the current one.");
    }
    services_.journal.add(storage::Topic::Security, "Web panel opened from " + request.address);
    const auto session = services_.access.find(result.token, wallSeconds());
    Response response = Response::json(session ? guardOf(*session) : "{}");
    std::string cookie = std::string(kCookie) + "=" + result.token + kCookieRules;
    if (trusted) cookie += "; Max-Age=" + std::to_string(security::AccessControl::kTrustedTime);
    response.headers.emplace_back("Set-Cookie", cookie);
    return response;
}

Response WebPanel::showLive(const Request& request) {
    const auto view = request.query.find("view");
    std::vector<uint8_t> picture;
    if (view != request.query.end() && view->second == "sensor") {
        if (const auto analysed = services_.guard.analysedPicture()) picture = toJpeg(*analysed, kLiveQuality);
    } else if (const auto live = services_.guard.livePicture()) {
        picture = toJpeg(*live, kLiveQuality);
    }
    Response response = jpeg(picture);
    // In the same answer, so the boxes are where the people are.
    response.headers.emplace_back("X-Vigil-Detections", detectionsView(services_.guard));
    return response;
}

Response WebPanel::changeSettings(const Request& request) {
    storage::Settings settings = services_.guard.settings();
    if (!applyForm(request.form(), settings)) return Response::error(400, "These settings make no sense.");
    services_.guard.change(settings, "from the web panel at " + request.address);
    return done();
}

Response WebPanel::logout(const Request& request) {
    services_.access.logout(request.cookie(kCookie));
    Response response = done();
    response.headers.emplace_back("Set-Cookie", std::string(kCookie) + "=" + kCookieRules + "; Max-Age=0");
    response.headers.emplace_back("Clear-Site-Data", "\"cache\", \"storage\"");
    return response;
}

Response WebPanel::logoutEveryone(const Request& request) {
    services_.access.logoutEveryone();
    services_.journal.add(storage::Topic::Security, "Every browser was logged out from " + request.address);
    return done();
}

Response WebPanel::clearClips(const Request& request) {
    services_.clips.removeAll();
    services_.journal.add(storage::Topic::Security, "Every recording was deleted from " + request.address);
    return done();
}

Response WebPanel::answerClip(const Request& request) {
    const std::string rest = request.path.substr(std::string(kClips).size());
    const size_t slash = std::min(rest.find('/'), rest.size());
    const std::string id = rest.substr(0, slash), what = rest.substr(slash);
    if (!storage::isClipId(id)) return Response::error(404, "There is no such recording.");

    if (request.method == "POST") {
        if (what != "/delete" || !services_.clips.remove(id)) return Response::error(404, "There is no such recording.");
        services_.journal.add(storage::Topic::Security, "A recording was deleted from " + request.address);
        return done();
    }
    if (what == "/video") return playVideo(request, id);
    const auto clip = what == "/picture" ? services_.clips.open(id) : nullptr;
    return clip ? jpeg(clip->thumbnail()) : Response::error(404, "There is no such recording.");
}

Response WebPanel::playVideo(const Request& request, const std::string& id) {
    const std::shared_ptr<storage::ClipReader> clip = services_.clips.open(id);
    const uint64_t size = clip ? clip->info().videoSize : 0;
    if (size == 0) return Response::error(404, "There is no such video.");
    Response response;
    response.type = "video/mp4";
    response.headers.emplace_back("Accept-Ranges", "bytes");
    if (request.query.contains("download")) response.headers.emplace_back("Content-Disposition", "attachment; filename=\"vigil-" + id + ".mp4\"");

    std::pair<uint64_t, uint64_t> range{0, size - 1};
    if (const std::string wanted = request.header("range"); !wanted.empty()) {
        const auto parsed = net::parseRange(wanted, size);
        if (!parsed) {
            Response impossible = Response::error(416, "The video is not that long.");
            impossible.headers.emplace_back("Content-Range", "bytes */" + std::to_string(size));
            return impossible;
        }
        range = *parsed;
        response.status = 206;
        response.headers.emplace_back("Content-Range",
                                      "bytes " + std::to_string(range.first) + "-" + std::to_string(range.second) + "/" + std::to_string(size));
    }
    response.length = range.second - range.first + 1;
    response.read = [clip, first = range.first](uint64_t offset, uint8_t* out, size_t bytes) { return clip->read(first + offset, out, bytes); };
    return response;
}

}  // namespace vigil::panel
