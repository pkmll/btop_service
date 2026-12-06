// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "service_http.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>

#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace Service {
	namespace {
		constexpr std::size_t max_header_size = 16 * 1024;

		class Socket {
		public:
			explicit Socket(int fd = -1) : fd_(fd) {}
			~Socket() { if (fd_ >= 0) ::close(fd_); }

			Socket(const Socket&) = delete;
			Socket& operator=(const Socket&) = delete;

			Socket(Socket&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
			Socket& operator=(Socket&& other) noexcept {
				if (this == &other) return *this;
				if (fd_ >= 0) ::close(fd_);
				fd_ = other.fd_;
				other.fd_ = -1;
				return *this;
			}

			[[nodiscard]] int get() const { return fd_; }

		private:
			int fd_;
		};

		[[nodiscard]] auto status_text(int status) -> std::string_view {
			switch (status) {
				case 200: return "OK";
				case 400: return "Bad Request";
				case 404: return "Not Found";
				case 405: return "Method Not Allowed";
				case 408: return "Request Timeout";
				case 431: return "Request Header Fields Too Large";
				case 500: return "Internal Server Error";
				case 503: return "Service Unavailable";
				default: return "Error";
			}
		}

		[[nodiscard]] auto create_listener(const std::string& host, std::uint16_t port) -> Socket {
			addrinfo hints {};
			hints.ai_family = AF_UNSPEC;
			hints.ai_socktype = SOCK_STREAM;
			hints.ai_flags = AI_PASSIVE;

			addrinfo* raw_addresses = nullptr;
			const auto port_string = std::to_string(port);
			if (const int result = ::getaddrinfo(host.c_str(), port_string.c_str(), &hints, &raw_addresses); result != 0) {
				throw std::runtime_error("Could not resolve listen address: " + std::string(gai_strerror(result)));
			}
			std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(raw_addresses, &freeaddrinfo);

			for (const auto* address = addresses.get(); address != nullptr; address = address->ai_next) {
				Socket listener(::socket(address->ai_family, address->ai_socktype, address->ai_protocol));
				if (listener.get() < 0) continue;

				int reuse = 1;
				::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
				if (::bind(listener.get(), address->ai_addr, address->ai_addrlen) == 0
					and ::listen(listener.get(), 16) == 0) {
					return listener;
				}
			}

			throw std::runtime_error("Could not bind HTTP server to " + host + ":" + port_string + ": " + std::strerror(errno));
		}

		auto send_all(int client, std::string_view data) -> bool {
			while (not data.empty()) {
				const auto sent = ::send(client, data.data(), data.size(), MSG_NOSIGNAL);
				if (sent < 0) {
					if (errno == EINTR) continue;
					return false;
				}
				if (sent == 0) return false;
				data.remove_prefix(static_cast<std::size_t>(sent));
			}
			return true;
		}

		void handle_client(int client, const HttpHandler& handler) {
			const timeval timeout { .tv_sec = 5, .tv_usec = 0 };
			::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
			::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

			std::string input;
			input.reserve(2048);
			char buffer[2048];
			while (input.find("\r\n\r\n") == std::string::npos) {
				const auto received = ::recv(client, buffer, sizeof(buffer), 0);
				if (received < 0) {
					if (errno == EINTR) continue;
					if (errno == EAGAIN or errno == EWOULDBLOCK) {
						send_all(client, build_http_response({408, R"({"error":"request timeout"})"}));
					}
					return;
				}
				if (received == 0) return;
				input.append(buffer, static_cast<std::size_t>(received));
				const auto header_end = input.find("\r\n\r\n");
				if ((header_end != std::string::npos and header_end > max_header_size)
					or (header_end == std::string::npos and input.size() > max_header_size)) {
					send_all(client, build_http_response({431, R"({"error":"request headers too large"})"}));
					return;
				}
			}

			const auto request = parse_http_request(input);
			if (not request.has_value()) {
				send_all(client, build_http_response({400, R"({"error":"malformed HTTP request"})"}));
				return;
			}

			try {
				send_all(client, build_http_response(handler(*request)));
			}
			catch (const std::exception& error) {
				std::cerr << "Request handler failed: " << error.what() << '\n';
				send_all(client, build_http_response({500, R"({"error":"internal server error"})"}));
			}
		}
	}

	auto parse_http_request(std::string_view input) -> std::optional<HttpRequest> {
		const auto line_end = input.find("\r\n");
		if (line_end == std::string_view::npos) return std::nullopt;
		const auto line = input.substr(0, line_end);
		const auto first_space = line.find(' ');
		const auto second_space = first_space == std::string_view::npos
			? std::string_view::npos : line.find(' ', first_space + 1);
		if (first_space == std::string_view::npos or second_space == std::string_view::npos
			or line.find(' ', second_space + 1) != std::string_view::npos) {
			return std::nullopt;
		}

		HttpRequest request {
			std::string(line.substr(0, first_space)),
			std::string(line.substr(first_space + 1, second_space - first_space - 1)),
			std::string(line.substr(second_space + 1))
		};
		if (request.method.empty() or request.target.empty() or request.target.front() != '/'
			or (request.version != "HTTP/1.1" and request.version != "HTTP/1.0")) {
			return std::nullopt;
		}
		return request;
	}

	auto build_http_response(const HttpResponse& response) -> std::string {
		auto output = "HTTP/1.1 " + std::to_string(response.status) + ' ' + std::string(status_text(response.status))
			+ "\r\nContent-Type: application/json; charset=utf-8"
			+ "\r\nContent-Length: " + std::to_string(response.body.size())
			+ "\r\nCache-Control: no-store"
			+ "\r\nX-Content-Type-Options: nosniff";
		if (response.status == 405) output += "\r\nAllow: GET";
		output += "\r\nConnection: close\r\n\r\n";
		output += response.body;
		return output;
	}

	void serve(const std::string& host, std::uint16_t port, const std::atomic<bool>& stopping, const HttpHandler& handler) {
		auto listener = create_listener(host, port);
		while (not stopping.load()) {
			pollfd descriptor { .fd = listener.get(), .events = POLLIN, .revents = 0 };
			const int ready = ::poll(&descriptor, 1, 250);
			if (ready < 0) {
				if (errno == EINTR) continue;
				throw std::runtime_error("HTTP listener poll failed: " + std::string(std::strerror(errno)));
			}
			if (ready == 0) continue;
			if ((descriptor.revents & POLLIN) == 0) {
				if ((descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
					throw std::runtime_error("HTTP listener stopped unexpectedly");
				}
				continue;
			}

			const int client = ::accept(listener.get(), nullptr, nullptr);
			if (client < 0) {
				if (errno == EINTR or errno == EAGAIN or errno == EWOULDBLOCK) continue;
				std::cerr << "Could not accept HTTP client: " << std::strerror(errno) << '\n';
				continue;
			}
			Socket client_socket(client);
			handle_client(client_socket.get(), handler);
		}
	}
}
