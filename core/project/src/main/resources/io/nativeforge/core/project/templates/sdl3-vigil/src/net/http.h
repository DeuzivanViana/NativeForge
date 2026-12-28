// HTTP/1.1, as little of it as the web panel needs. Everything has a limit, and what is not understood is refused.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "net/tls_server.h"

namespace vigil::net {

using Fields = std::map<std::string, std::string>;

struct Request {
    std::string method, path;
    Fields query;
    Fields headers;  // names in lower case
    std::string body;
    std::string address;  // of the browser

    // Empty when there is none.
    std::string header(const std::string& name) const;
    std::string cookie(const std::string& name) const;
    // The body as a form.
    Fields form() const;
};

struct Response {
    int status = 200;
    std::string type = "text/plain; charset=utf-8";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;

    // For large files: `length` bytes that `read` delivers piece by piece. The body is not used then.
    uint64_t length = 0;
    std::function<bool(uint64_t offset, uint8_t* out, size_t size)> read;

    static Response error(int status, const std::string& message);
    static Response json(std::string text);
};

// The bytes a "Range" header asks for, as first and last. Nothing when it asks for something impossible.
std::optional<std::pair<uint64_t, uint64_t>> parseRange(const std::string& header, uint64_t size);

// Text of a form or query ("a=1&b=%20").
Fields parseForm(const std::string& text);
// Everything up to the empty line, without it. Nothing when a line breaks the rules.
std::optional<Request> parseHead(const std::string& head);

using RequestHandler = std::function<Response(const Request&)>;

// Answers the requests of a connection until it ends.
void serveHttp(TlsConnection& connection, const RequestHandler& handler);

}  // namespace vigil::net
