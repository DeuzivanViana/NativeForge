#include "check.h"
#include "net/address.h"
#include "net/http.h"

using namespace vigil::net;

TEST(requestsAreRead) {
    const auto request = parseHead("GET /api/live?view=sensor&x=a%20b HTTP/1.1\r\nHost: 10.0.0.2:8443\r\nCookie: a=1; b=2");
    CHECK(request.has_value());
    if (!request) return;
    CHECK_EQ("/api/live", request->path);
    CHECK_EQ("a b", request->query.at("x"));
    CHECK_EQ("10.0.0.2:8443", request->header("host"));
    CHECK_EQ("2", request->cookie("b"));
    CHECK_EQ("", request->cookie("c"));
}

TEST(unclearRequestsAreRefused) {
    CHECK(!parseHead("GET / HTTP/1.0\r\nHost: a"));
    CHECK(!parseHead("GET  HTTP/1.1"));
    CHECK(!parseHead("GET http://a/ HTTP/1.1"));
    CHECK(!parseHead("GET / HTTP/1.1\r\nHost: a\r\nHost: b"));
    CHECK(!parseHead("GET / HTTP/1.1\r\nHost : a"));
    CHECK(!parseHead("GET / HTTP/1.1\r\n folded"));
}

TEST(rangesStayInTheFile) {
    using Range = std::pair<uint64_t, uint64_t>;
    CHECK(parseRange("bytes=0-", 100) == Range(0, 99));
    CHECK(parseRange("bytes=10-19", 100) == Range(10, 19));
    CHECK(parseRange("bytes=90-500", 100) == Range(90, 99));
    CHECK(parseRange("bytes=-10", 100) == Range(90, 99));
    CHECK(!parseRange("bytes=100-", 100));
    CHECK(!parseRange("bytes=5-2", 100));
    CHECK(!parseRange("bytes=99999999999999999999999-", 100));
}

TEST(onlyHomeNetworksAreLocal) {
    CHECK(isLocal({192, 168, 0, 5}) && isLocal({10, 1, 2, 3}) && isLocal({172, 16, 0, 1}) && isLocal({127, 0, 0, 1}));
    CHECK(!isLocal({8, 8, 8, 8}) && !isLocal({172, 32, 0, 1}) && !isLocal({100, 64, 0, 1}));
}
