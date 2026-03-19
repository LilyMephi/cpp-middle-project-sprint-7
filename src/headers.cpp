#include "headers.h"
#include <ranges>
#include <string_view>

using namespace std::string_view_literals;

using Callback = std::function<void(std::string_view, std::string_view)>;

void iterHeaders(std::string_view req, Callback &&callback) {
    size_t pos = 0;
    while (pos < req.size()) {
        size_t line_end = req.find("\r\n", pos);
        if (line_end == std::string_view::npos) {
            break;
        }

        std::string_view line = req.substr(pos, line_end - pos);

        size_t colon_pos = line.find(':');
        if (colon_pos != std::string_view::npos) {
            std::string_view name = line.substr(0, colon_pos);
            std::string_view value = line.substr(colon_pos + 1);

            value.remove_prefix(std::min(value.find_first_not_of(" \t"), value.size()));

            callback(name, value);
        }

        pos = line_end + 2;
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
            bool valid = true;

            for (char c : value) {
                if (c >= '0' && c <= '9') {
                    len = len * 10 + (c - '0');
                } else {
                    valid = false;
                    break;
                }
            }

            if (valid) {
                content_length = len;
            }
        }
    };

    iterHeaders(rsp, callback);
    return content_length;
}
