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

awaitable<void> forward_data(tcp::socket &from, tcp::socket &to) {
    char buffer[BUFFER_SIZE];
    try {
        for (;;) {
            size_t bytes = co_await boost::asio::async_read(from, boost::asio::buffer(buffer), transfer_at_least(1),
                                                            use_awaitable);
            co_await boost::asio::async_write(to, boost::asio::buffer(buffer, bytes), use_awaitable);
        }
    } catch (std::exception &e) {
        std::cerr << "Session error: " << e.what() << std::endl;
    }
}

awaitable<void> session(tcp::socket client_socket) {
    tcp::socket upstream_socket(client_socket.get_executor());
    try {
        std::string client_data_;
        for (;;) {
            boost::system::error_code ec;
            size_t lenght = co_await async_read_until(
                client_socket, boost::asio::dynamic_buffer(client_data_, BUFFER_SIZE), delimiter, use_awaitable);
            auto [host, port] = findHostPort(client_data_);

            if (host.empty()) {
                std::cerr << "Failed to parse Host header\n";
                co_return;
            }
            auto content_length = findContentLength(client_data_);

            tcp::resolver resolver(client_socket.get_executor());
            auto endpoints = co_await resolver.async_resolve(host, port, use_awaitable);
            tcp::socket upstream_socket(client_socket.get_executor());
            co_await boost::asio::async_connect(upstream_socket, endpoints, use_awaitable);

            co_await boost::asio::async_write(upstream_socket, buffer(client_data_.data(), lenght), use_awaitable);

            std::string recive_data;
            for (;;) {
                size_t body_bytes = co_await boost::asio::async_read(client_socket, boost::asio::buffer(recive_data, content_length.value()),
                                                                     transfer_at_least(1), use_awaitable);
                co_await boost::asio::async_write(upstream_socket,  boost::asio::buffer(recive_data, body_bytes), use_awaitable);
            }
        }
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
                co_spawn(io_context_, session(std::move(socket)), boost::asio::detached);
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
