#include "headers.h"
#include <gtest/gtest.h>
#include <optional>
#include <string_view>

using namespace std::string_view_literals;

TEST(iterHeaders, Empty) {
    std::string req;
    bool called = false;
    iterHeaders(req, [&](std::string_view, std::string_view) { called = true; });
    EXPECT_FALSE(called);
}

TEST(iterHeaders, SkipRequestLine) {
    std::string req = "GET / HTTP/1.1\r\n"
                      "Host: example.com\r\n\r\n";

    std::string name, value;
    iterHeaders(req, [&](std::string_view n, std::string_view v) {
        name = std::string(n);
        value = std::string(v);
    });
    EXPECT_EQ("Host", name);
    EXPECT_EQ("example.com", value);
}

TEST(iterHeaders, SingleHeader) {
    std::string req = "Host: example.com\r\n\r\n";
    std::string name, value;
    iterHeaders(req, [&](std::string_view n, std::string_view v) {
        name = std::string(n);
        value = std::string(v);
    });
    EXPECT_EQ("Host", name);
    EXPECT_EQ("example.com", value);
}

TEST(iterHeaders, MultipleHeaders) {
    std::string req = "Host: example.com\r\n"
                      "Content-Length: 123\r\n"
                      "User-Agent: Test\r\n\r\n";

    std::vector<std::pair<std::string, std::string>> headers;
    iterHeaders(req,
                [&](std::string_view n, std::string_view v) { headers.emplace_back(std::string(n), std::string(v)); });

    ASSERT_EQ(3, headers.size());
    EXPECT_EQ("Host", headers[0].first);
    EXPECT_EQ("example.com", headers[0].second);
    EXPECT_EQ("Content-Length", headers[1].first);
    EXPECT_EQ("123", headers[1].second);
}

TEST(iterHeaders, MultipleSameHeaders) {
    std::string req = "Host: example.com\r\n"
                      "Host: localhost\r\n"
                      "Content-Length: 123\r\n\r\n";

    std::vector<std::string> hosts;
    iterHeaders(req, [&](std::string_view n, std::string_view v) {
        if (n == "Host"sv) {
            hosts.push_back(std::string(v));
        }
    });

    ASSERT_EQ(2, hosts.size());
    EXPECT_EQ("example.com", hosts[0]);
    EXPECT_EQ("localhost", hosts[1]);
}

TEST(findHostPort, Simple) {
    std::string req = "Host: example.com:8080\r\n\r\n";
    auto [host, port] = findHostPort(req);
    EXPECT_EQ("example.com", host);
    EXPECT_EQ("8080", port);
}

TEST(findHostPort, NoHost) {
    std::string req = "Content-Length: 123\r\n\r\n";
    auto [host, port] = findHostPort(req);
    EXPECT_TRUE(host.empty());
    EXPECT_TRUE(port.empty());
}

TEST(findContentLength, Simple) {
    std::string rsp = "Content-Length: 12345\r\n\r\n";
    auto len = findContentLength(rsp);
    ASSERT_TRUE(len.has_value());
    EXPECT_EQ(12345, len.value());
}

TEST(findContentLength, NoContentLength) {
    std::string rsp = "Host: example.com\r\n\r\n";
    auto len = findContentLength(rsp);
    EXPECT_FALSE(len.has_value());
}
