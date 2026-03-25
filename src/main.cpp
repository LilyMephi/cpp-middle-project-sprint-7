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


awaitable<void> forward(tcp::socket &from, tcp::socket &to, size_t &content_length) {
    try {
        size_t remaining = content_length;
        std::vector<char> chunk(BUFFER_SIZE);

        std::cout << "Forwarding " << content_length << " bytes\n";

        while (remaining > 0) {
            auto const n = std::min(remaining, chunk.size());
            size_t bytes_read = co_await from.async_read_some(boost::asio::buffer(chunk.data(), n), use_awaitable);

            if (bytes_read == 0) {
                std::cerr << "Server closed connection prematurely\n";
                content_length = -1;
                break;
            }
            std::cout <<  "remaining " << remaining <<  " bytes_read " << bytes_read << std::endl;


            co_await boost::asio::async_write(to, 
                boost::asio::buffer(chunk.data(), bytes_read), use_awaitable);
            // size_t offset = 0;
            // while (offset < bytes_read) {
            //     size_t bytes_written = co_await to.async_write_some(
            //         boost::asio::buffer(chunk.data() + offset, bytes_read - offset), use_awaitable);

            //     if (bytes_written == 0) break; // client close
            //     offset += bytes_written;
            // }

            // if (offset == 0) break;

            remaining -= bytes_read;
            std::cout <<  "remaining " << remaining <<  " bytes_read " << bytes_read << std::endl;

        }

        content_length = remaining == 0 ? 0 : -1;
        co_return;
    } catch (boost::system::system_error &e) {
        std::cerr << "Forward error: " << e.what() << std::endl;
        content_length = -1;
    }
}

awaitable<void> forward_all(tcp::socket &from, tcp::socket &to) {
    std::string buffer(BUFFER_SIZE, '\0');
    for (;;) {
        size_t n = co_await from.async_read_some(boost::asio::buffer(buffer), use_awaitable);
        if (n == 0)
            break;
        co_await boost::asio::async_write(to, boost::asio::buffer(buffer, n), use_awaitable);
    }
}

awaitable<void> session(io_context &io_ctx, tcp::socket client_socket) {
    try {
        std::string request_data;
        request_data.reserve(BUFFER_SIZE);

        // recive data from client (whar server host and port to connect)
        size_t length = co_await async_read_until(client_socket, boost::asio::dynamic_buffer(request_data), delimiter,
                                                  use_awaitable);

        // pars host and port
        request_data.resize(length);
        auto [host, port_] = findHostPort(request_data);

        if (host.empty()) {
            std::cerr << "Invalid host/port: '" << host << "' : '" << port_ << "'" << std::endl;
            co_return;
        }
        std::string port = port_.empty()? "80" : port_;

        // connect to server
        tcp::socket server_socket(io_ctx);
        tcp::resolver resolver(server_socket.get_executor());
        auto endpoints = co_await resolver.async_resolve(host, port, use_awaitable);
        std::cerr << "async_resolve  server\n";
        co_await boost::asio::async_connect(server_socket, endpoints, use_awaitable);

        std::cerr << "connect to server\n";
        co_await boost::asio::async_write(server_socket, boost::asio::buffer(request_data), use_awaitable);

        // recive headers from server
        std::string headers_data;
        headers_data.reserve(BUFFER_SIZE);
        size_t headers_len =
            co_await async_read_until(server_socket, boost::asio::dynamic_buffer(headers_data), delimiter, use_awaitable);
            
        std::string tail = headers_data.substr(headers_len);        // Хвост после delimiter


        // parse content length
        headers_data.resize(headers_len);
        std::cout << "body_data: " << headers_data << std::endl;
        auto content_length = findContentLength(headers_data);
        if (content_length.has_value()) {
            std::cout << "Content-Length: " << content_length.value() << std::endl;
        } else {
            co_return;
        }

        size_t cont_len = content_length.value();

        // read data from server and send client

        co_await boost::asio::async_write(client_socket, boost::asio::dynamic_buffer(headers_data), use_awaitable);
        
        // if we read tail excedently
        if (!tail.empty()) {
            co_await boost::asio::async_write(client_socket, boost::asio::dynamic_buffer(tail), use_awaitable);
        }else{
            //wait until forwarding complite
            co_await forward(server_socket, client_socket, cont_len);
            if(cont_len == -1){
                throw std::runtime_error("Error: can't send  data fron server to client");
            }
        }


        client_socket.close();
        server_socket.close();

        co_return;
    } catch (const std::exception &e) {
        std::cerr << "Session error: " << e.what() << std::endl;
        boost::system::error_code ec;
        client_socket.shutdown(tcp::socket::shutdown_both, ec);
        client_socket.close(ec);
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
