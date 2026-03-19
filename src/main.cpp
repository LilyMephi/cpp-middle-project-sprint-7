#include "headers.h"

#include <boost/asio.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/use_awaitable.hpp>

#include <iostream>
#include <string_view>

using boost::asio::async_read_until;
using boost::asio::awaitable;
using boost::asio::buffer;
using boost::asio::co_spawn;
using boost::asio::dynamic_buffer;
using boost::asio::io_context;
using boost::asio::transfer_at_least;
using boost::asio::use_awaitable;
using boost::asio::ip::tcp;
using boost::system::error_code;

constexpr size_t BUFFER_SIZE = 8192;
constexpr std::string_view delimiter = "\r\n\r\n";

awaitable<void> forward_data(tcp::socket &from, tcp::socket &to, std::string &buffer) {
    try {
        for (;;) {
            buffer.clear();
            buffer.resize(BUFFER_SIZE);
            size_t bytes = co_await boost::asio::async_read(from, boost::asio::dynamic_buffer(buffer),
                                                            use_awaitable);
            buffer.resize(bytes);
            co_await boost::asio::async_write(to, boost::asio::dynamic_buffer(buffer), use_awaitable);
        }
    } catch (const std::exception &) {
        co_return;
    }
}

awaitable<void> session(io_context &io_ctx, tcp::socket client_socket) {
    try {
        std::string request_data;
        request_data.resize(BUFFER_SIZE);
        size_t length = co_await async_read_until(client_socket, boost::asio::dynamic_buffer(request_data),
                                                  delimiter, use_awaitable);
        request_data.resize(length);
        std::cout << "Request: " << request_data << std::endl;

        auto [host, port] = findHostPort(request_data);

        std::cout << "Host " << host << std::endl;
        std::cout << "port " << port << std::endl;
        if (host.empty()) {
            std::cerr << "Failed to parse Host header\n";
            co_return;
        }

        tcp::socket socket_(io_ctx);
        tcp::resolver resolver(socket_.get_executor());
        auto endpoints = co_await resolver.async_resolve(host, port, use_awaitable);

        co_await boost::asio::async_connect(socket_, endpoints, use_awaitable);

        // co_await boost::asio::async_write(socket_, boost::asio::buffer(request_data.data(), length), use_awaitable);
        std::string connect_ok = "HTTP/1.1 200 Connection established\r\n\r\n";
        co_await boost::asio::async_write(client_socket, buffer(connect_ok), use_awaitable);
        auto content_length = findContentLength(request_data);
        std::cout << request_data << std::endl;
        if (content_length.has_value())
            std::cout << content_length.value();
        else
            co_return;

        std::string forward_buffer;
        co_spawn(client_socket.get_executor(), forward_data(client_socket, socket_, forward_buffer),
                 boost::asio::detached);
        co_spawn(socket_.get_executor(), forward_data(socket_, client_socket, forward_buffer), boost::asio::detached);
        // if (content_length.has_value()) {
        //     std::string recive_data;
        //     recive_data.resize(content_length.value());
        //     size_t total_read = 0;
        //     while (total_read < *content_length) {
        //         size_t bytes = co_await boost::asio::async_read(
        //             client_socket, boost::asio::buffer(recive_data.data() + total_read, *content_length -
        //             total_read), use_awaitable);
        //         total_read += bytes;
        //         co_await boost::asio::async_write(upstream_socket, boost::asio::buffer(recive_data.data(),
        //         total_read),
        //                                           use_awaitable);
        //     }
        // }

        // // // Bidirectional proxying: client<->upstream
        // std::string forward_buffer;
        // co_spawn(client_socket.get_executor(), forward_data(client_socket, upstream_socket, forward_buffer),
        // boost::asio::detached); co_spawn(client_socket.get_executor(), forward_data(upstream_socket, client_socket,
        // forward_buffer), boost::asio::detached);

        // // Session ends here - forwarding continues independently
        // co_return;

        // std::vector<char> body(content_length.value());
        // size_t total_read = 0;
        // while (total_read < content_length.value()) {
        //     size_t bytes_read = co_await socket_.async_read_some(
        //         buffer(body.data() + total_read, content_length.value() - total_read), use_awaitable);
        //     total_read += bytes_read;
        // }

        // // Now body contains the full content
        // std::cout << "Body (" << content_length.value() << " bytes):\n";
        // std::cout.write(body.data(), content_length.value()) << std::endl;
    } catch (std::exception &e) {
        std::cerr << "Session error: " << e.what() << std::endl;
    }
}

class Server {
public:
    Server(io_context &io_context, short port)
        : io_context_(io_context), acceptor_(io_context, tcp::endpoint(tcp::v4(), port)), socket_(io_context) {
        do_accept();
    }

private:
    void do_accept() {
        acceptor_.async_accept([this](error_code ec, tcp::socket socket) {
            if (!ec) {
                co_spawn(io_context_, session(io_context_, std::move(socket)), boost::asio::detached);
            } else {
                std::cerr << "Accept error: " << ec.message() << std::endl;
            }
            do_accept();
        });
    }

    io_context &io_context_;
    tcp::acceptor acceptor_;
    tcp::socket socket_;
};

int main(int argc, char *argv[]) {
    try {
        if (argc != 2) {
            std::cerr << "Usage: proxy_server";
            std::cerr << " <listen_port>\n";
            return 1;
        }
        io_context io_service(1);
        Server server(io_service, std::atoi(argv[1]));
        io_service.run();

    } catch (const std::exception &e) {
        std::cerr << "Exception: " << e.what() << std::endl;
    }
}
