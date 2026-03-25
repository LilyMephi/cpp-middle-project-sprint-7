#include "headers.h"
#include <ranges>
#include <string_view>
#include <algorithm>

using namespace std::string_view_literals;

using Callback = std::function<void(std::string_view, std::string_view)>;

void iterHeaders(std::string_view req, Callback &&callback) {
    for (auto line_view : req | std::ranges::views::split("\r\n"sv)) {
        std::string_view line{line_view.begin(), line_view.end()};

        size_t colon_pos = line.find(':');
        if (colon_pos != std::string_view::npos) {
            std::string_view name = line.substr(0, colon_pos);
            std::string_view value = line.substr(colon_pos + 1);

            value.remove_prefix(std::min(value.find_first_not_of(" \t"), value.size()));

            callback(name, value);
        }
    }
}

std::pair<std::string, std::string> findHostPort(std::string_view req) {
    std::string host, port;

    auto callback = [&](std::string_view name, std::string_view value) {
        if (name == "Host"sv) {
            size_t colon = value.find(':');
            if (colon != std::string_view::npos) {
                host = std::string(value.substr(0, colon));
                port = std::string(value.substr(colon + 1));
            } else {
                host = std::string(value);
            }
        }
    };

    iterHeaders(req, callback);
    return {host, port};
}

std::optional<size_t> findContentLength(std::string_view rsp) {
    std::optional<size_t> content_length;

    auto callback = [&](std::string_view name, std::string_view value) {
        if (name == "Content-Length"sv) {
            size_t len = 0;
            auto [ptr, ec] = std::from_chars(value.data(), value.data() + value.size(), len);
            
            if (ec == std::errc() && ptr == value.data() + value.size()) {
                content_length = len;
            }
        }
    };

    iterHeaders(rsp, callback);
    return content_length;
}
