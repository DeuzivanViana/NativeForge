#include "net/http.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>

#include "base/clock.h"

namespace vigil::net {
namespace {

constexpr size_t kLongestHead = 8 * 1024, kLongestBody = 4 * 1024, kMostHeaders = 64;
constexpr uint32_t kIdleTimeout = 20000, kRequestTimeout = 8000;  // milliseconds
constexpr int kMostRequests = 1000;
constexpr size_t kBlock = 32 * 1024;

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string trim(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t"), last = text.find_last_not_of(" \t");
    return first == std::string::npos ? std::string() : text.substr(first, last - first + 1);
}

std::optional<uint64_t> toNumber(std::string_view text) {
    uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    const char letter = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return letter >= 'a' && letter <= 'f' ? letter - 'a' + 10 : -1;
}

std::string decodeUrl(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 && hexValue(text[i + 2]) >= 0) {
            out += static_cast<char>(hexValue(text[i + 1]) * 16 + hexValue(text[i + 2]));
            i += 2;
        } else {
            out += text[i] == '+' ? ' ' : text[i];
        }
    }
    return out;
}

bool isToken(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; });
}

const char* reasonOf(int status) {
    switch (status) {
        case 200: return "OK";
        case 206: return "Partial Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Content Too Large";
        case 416: return "Range Not Satisfiable";
        case 429: return "Too Many Requests";
        default: return "Error";
    }
}

// Reads requests, keeping what came after the end of one for the next.
class RequestReader {
public:
    explicit RequestReader(TlsConnection& connection) : connection_(connection) {}

    enum class Outcome { Good, Ended, Bad, TooLarge };

    Outcome read(Request& request) {
        if (buffer_.empty() && !fill(kIdleTimeout)) return Outcome::Ended;
        const int64_t deadline = steadyMs() + kRequestTimeout;
        size_t end = 0;
        while ((end = buffer_.find("\r\n\r\n")) == std::string::npos) {
            if (buffer_.size() > kLongestHead) return Outcome::TooLarge;
            if (!fillUntil(deadline)) return Outcome::Ended;
        }
        auto parsed = end <= kLongestHead ? parseHead(buffer_.substr(0, end)) : std::nullopt;
        if (!parsed) return Outcome::Bad;
        buffer_.erase(0, end + 4);
        request = std::move(*parsed);
        request.address = connection_.address();

        // Only bodies of a known length. Two ways to say the length are how requests are smuggled.
        if (request.headers.contains("transfer-encoding")) return Outcome::Bad;
        const std::string length = request.header("content-length");
        const auto size = length.empty() ? std::optional<uint64_t>(0) : toNumber(length);
        if (!size) return Outcome::Bad;
        if (*size > kLongestBody) return Outcome::TooLarge;
        while (buffer_.size() < *size) {
            if (!fillUntil(deadline)) return Outcome::Ended;
        }
        request.body = buffer_.substr(0, static_cast<size_t>(*size));
        buffer_.erase(0, static_cast<size_t>(*size));
        return Outcome::Good;
    }

private:
    bool fillUntil(int64_t deadline) {
        const int64_t left = deadline - steadyMs();
        return left > 0 && fill(static_cast<uint32_t>(left));
    }
    bool fill(uint32_t timeout) {
        std::array<char, 4096> part;
        connection_.setReadTimeout(timeout);
        const size_t got = connection_.readSome(part.data(), part.size());
        buffer_.append(part.data(), got);
        return got > 0;
    }

    TlsConnection& connection_;
    std::string buffer_;
};

bool sendResponse(TlsConnection& connection, const Response& response, bool withBody, bool keepOpen) {
    const uint64_t length = response.read ? response.length : response.body.size();
    std::string head = "HTTP/1.1 " + std::to_string(response.status) + " " + reasonOf(response.status) + "\r\n";
    head += "Content-Type: " + response.type + "\r\nContent-Length: " + std::to_string(length) + "\r\n";
    head += keepOpen ? "Connection: keep-alive\r\n" : "Connection: close\r\n";
    for (const auto& [name, value] : response.headers) head += name + ": " + value + "\r\n";
    head += "\r\n";
    if (!withBody) return connection.write(head.data(), head.size());
    if (!response.read) {
        head += response.body;
        return connection.write(head.data(), head.size());
    }
    if (!connection.write(head.data(), head.size())) return false;
    std::vector<uint8_t> block(kBlock);
    for (uint64_t offset = 0; offset < length;) {
        const auto size = static_cast<size_t>(std::min<uint64_t>(block.size(), length - offset));
        if (!response.read(offset, block.data(), size) || !connection.write(block.data(), size)) return false;
        offset += size;
    }
    return true;
}

}  // namespace

std::string Request::header(const std::string& name) const {
    const auto found = headers.find(name);
    return found == headers.end() ? std::string() : found->second;
}

std::string Request::cookie(const std::string& name) const {
    const std::string all = header("cookie");
    for (size_t start = 0; start < all.size();) {
        const size_t end = std::min(all.find(';', start), all.size());
        const std::string pair = trim(all.substr(start, end - start));
        if (pair.starts_with(name + "=")) return pair.substr(name.size() + 1);
        start = end + 1;
    }
    return {};
}

Fields Request::form() const { return parseForm(body); }

Response Response::error(int status, const std::string& message) {
    Response response;
    response.status = status;
    response.body = message;
    return response;
}

Response Response::json(std::string text) {
    Response response;
    response.type = "application/json";
    response.body = std::move(text);
    return response;
}

std::optional<std::pair<uint64_t, uint64_t>> parseRange(const std::string& header, uint64_t size) {
    constexpr std::string_view kUnit = "bytes=";
    const size_t dash = header.find('-');
    if (size == 0 || !header.starts_with(kUnit) || dash == std::string::npos) return std::nullopt;
    const std::string first = header.substr(kUnit.size(), dash - kUnit.size()), last = header.substr(dash + 1);
    const auto begin = toNumber(first), end = toNumber(last);
    if (first.empty()) {  // the last bytes of the file
        if (!end || *end == 0) return std::nullopt;
        return std::pair(size - std::min(*end, size), size - 1);
    }
    if (!begin || *begin >= size || (!last.empty() && (!end || *end < *begin))) return std::nullopt;
    return std::pair(*begin, last.empty() ? size - 1 : std::min(*end, size - 1));
}

Fields parseForm(const std::string& text) {
    Fields fields;
    for (size_t start = 0; start < text.size();) {
        const size_t end = std::min(text.find('&', start), text.size());
        const std::string pair = text.substr(start, end - start);
        const size_t equals = std::min(pair.find('='), pair.size());
        if (equals > 0) fields[decodeUrl(pair.substr(0, equals))] = equals < pair.size() ? decodeUrl(pair.substr(equals + 1)) : std::string();
        start = end + 1;
    }
    return fields;
}

std::optional<Request> parseHead(const std::string& head) {
    Request request;
    const size_t lineEnd = std::min(head.find("\r\n"), head.size());
    const std::string line = head.substr(0, lineEnd);
    const size_t space = line.find(' '), second = line.find(' ', space + 1);
    if (space == std::string::npos || second == std::string::npos || line.substr(second + 1) != "HTTP/1.1") return std::nullopt;
    request.method = line.substr(0, space);
    const std::string target = line.substr(space + 1, second - space - 1);
    if (!isToken(request.method) || target.empty() || target[0] != '/') return std::nullopt;
    const size_t question = std::min(target.find('?'), target.size());
    request.path = target.substr(0, question);
    if (question < target.size()) request.query = parseForm(target.substr(question + 1));

    for (size_t start = lineEnd + 2; start < head.size();) {
        const size_t end = std::min(head.find("\r\n", start), head.size());
        const std::string field = head.substr(start, end - start);
        const size_t colon = field.find(':');
        if (colon == std::string::npos) return std::nullopt;
        const std::string name = lower(field.substr(0, colon));
        const bool hasControl = std::any_of(field.begin(), field.end(), [](unsigned char c) { return c < ' ' && c != '\t'; });
        if (!isToken(name) || hasControl || request.headers.size() >= kMostHeaders) return std::nullopt;
        // Said twice, it is not clear which one counts.
        if (!request.headers.emplace(name, trim(field.substr(colon + 1))).second && name != "cookie") return std::nullopt;
        start = end + 2;
    }
    return request;
}

void serveHttp(TlsConnection& connection, const RequestHandler& handler) {
    RequestReader reader(connection);
    for (int served = 1; served <= kMostRequests; served++) {
        Request request;
        const RequestReader::Outcome outcome = reader.read(request);
        if (outcome == RequestReader::Outcome::Ended) return;
        if (outcome != RequestReader::Outcome::Good) {
            const int status = outcome == RequestReader::Outcome::TooLarge ? 413 : 400;
            sendResponse(connection, Response::error(status, "This request is not understood."), true, false);
            return;
        }
        const bool keepOpen = served < kMostRequests && lower(request.header("connection")) != "close";
        if (!sendResponse(connection, handler(request), request.method != "HEAD", keepOpen) || !keepOpen) return;
    }
}

}  // namespace vigil::net
