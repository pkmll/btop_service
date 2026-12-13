// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "service_http.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace Service {
	namespace {
		constexpr std::size_t max_header_size = 16 * 1024;
		constexpr int socket_timeout_seconds = 5;

		using Clock = std::chrono::steady_clock;

		[[nodiscard]] auto ascii_iequals(std::string_view lhs, std::string_view rhs) -> bool {
			if (lhs.size() != rhs.size()) return false;
			for (std::size_t index = 0; index < lhs.size(); ++index) {
				const auto left = static_cast<unsigned char>(lhs.at(index));
				const auto right = static_cast<unsigned char>(rhs.at(index));
				const auto lower = [](unsigned char value) {
					return value >= 'A' and value <= 'Z' ? static_cast<unsigned char>(value + ('a' - 'A')) : value;
				};
				if (lower(left) != lower(right)) return false;
			}
			return true;
		}

		[[nodiscard]] auto trim_ows(std::string_view value) -> std::string_view {
			while (not value.empty() and (value.front() == ' ' or value.front() == '\t')) value.remove_prefix(1);
			while (not value.empty() and (value.back() == ' ' or value.back() == '\t')) value.remove_suffix(1);
			return value;
		}

		class Socket {
		public:
			explicit Socket(int fd = -1) : fd_(fd) {}
			~Socket() { close(); }

			Socket(const Socket&) = delete;
			Socket& operator=(const Socket&) = delete;

			Socket(Socket&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
			Socket& operator=(Socket&& other) noexcept {
				if (this == &other) return *this;
				close();
				fd_ = other.fd_;
				other.fd_ = -1;
				return *this;
			}

			[[nodiscard]] auto get() const -> int { return fd_; }
			[[nodiscard]] auto valid() const -> bool { return fd_ >= 0; }

			void close() {
				if (fd_ >= 0) {
					::close(fd_);
					fd_ = -1;
				}
			}

		private:
			int fd_ = -1;
		};

		[[nodiscard]] auto status_text(int status) -> std::string_view {
			switch (status) {
			case 200: return "OK";
			case 204: return "No Content";
			case 400: return "Bad Request";
			case 401: return "Unauthorized";
			case 403: return "Forbidden";
			case 404: return "Not Found";
			case 405: return "Method Not Allowed";
			case 408: return "Request Timeout";
			case 429: return "Too Many Requests";
			case 431: return "Request Header Fields Too Large";
			case 500: return "Internal Server Error";
			case 503: return "Service Unavailable";
			default: return "Error";
			}
		}

		[[nodiscard]] auto build_preflight_response(std::string_view allow_origin) -> std::string {
			auto output = std::string { "HTTP/1.1 204 No Content" };
			if (not allow_origin.empty()) {
				output += "\r\nAccess-Control-Allow-Origin: " + std::string(allow_origin);
				output += "\r\nAccess-Control-Allow-Methods: GET, OPTIONS";
				output += "\r\nAccess-Control-Allow-Headers: Authorization, X-API-Key, Content-Type";
				output += "\r\nAccess-Control-Max-Age: 600";
			}
			output += "\r\nContent-Length: 0";
			output += "\r\nCache-Control: no-store";
			output += "\r\nConnection: close\r\n\r\n";
			return output;
		}

		[[nodiscard]] auto create_listener(const std::string& host, std::uint16_t port, int backlog) -> Socket {
			addrinfo hints {};
			hints.ai_family = AF_UNSPEC;
			hints.ai_socktype = SOCK_STREAM;
			hints.ai_protocol = IPPROTO_TCP;
			hints.ai_flags = AI_PASSIVE;

			addrinfo* raw_addresses = nullptr;
			const auto port_string = std::to_string(port);
			if (const int result = ::getaddrinfo(host.c_str(), port_string.c_str(), &hints, &raw_addresses); result != 0)
			throw std::runtime_error("Could not resolve listen address: " + std::string(gai_strerror(result)));

			std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(raw_addresses, &freeaddrinfo);

			int last_error = 0;
			for (const auto* address = addresses.get(); address != nullptr; address = address->ai_next) {
				Socket listener(::socket(address->ai_family, address->ai_socktype, address->ai_protocol));
				if (not listener.valid()) {
					last_error = errno;
					continue;
				}

				int reuse = 1;
				::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
				if (::bind(listener.get(), address->ai_addr, address->ai_addrlen) == 0
				and ::listen(listener.get(), backlog) == 0) {
					return listener;
				}
				last_error = errno;
			}

			throw std::runtime_error("Could not bind HTTP server to " + host + ":" + port_string + ": "
			+ std::string(std::strerror(last_error)));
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

		//* Closing a socket with unread request bytes can make the peer see an
		//* aborted connection instead of the error response. Drain briefly first.
		void reject_and_close(Socket& client, const HttpResponse& response, std::string_view allow_origin) {
			const timeval linger { .tv_sec = 0, .tv_usec = 250000 };
			::setsockopt(client.get(), SOL_SOCKET, SO_RCVTIMEO, &linger, sizeof(linger));
			send_all(client.get(), build_http_response(response, allow_origin));
			::shutdown(client.get(), SHUT_WR);
			char drain[1024];
			while (::recv(client.get(), drain, sizeof(drain), 0) > 0) {}
			client.close();
		}

		[[nodiscard]] auto peer_address(const sockaddr_storage& address) -> std::string {
			char host[NI_MAXHOST] = {};
			const auto length = address.ss_family == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
			if (::getnameinfo(reinterpret_cast<const sockaddr*>(&address), static_cast<socklen_t>(length),
			host, NI_MAXHOST, nullptr, 0, NI_NUMERICHOST) != 0) {
				return "unknown";
			}
			return host;
		}

		//* Sliding window limiter, one bucket per client address
		class RateLimiter {
		public:
			explicit RateLimiter(int per_minute) : limit_(per_minute) {}

			//* Returns 0 when allowed, otherwise the seconds to wait
			auto check(const std::string& client) -> int {
				if (limit_ <= 0) return 0;
				const auto now = Clock::now();
				std::lock_guard guard(lock_);
				if (windows_.size() >= max_tracked_clients and windows_.find(client) == windows_.end()) {
					for (auto iterator = windows_.begin(); iterator != windows_.end();) {
						if (iterator->second.empty() or now - iterator->second.back() > std::chrono::minutes(1))
							iterator = windows_.erase(iterator);
						else ++iterator;
					}
					if (windows_.size() >= max_tracked_clients) windows_.erase(windows_.begin());
				}
				auto& window = windows_[client];
				while (not window.empty() and now - window.front() > std::chrono::minutes(1))
				window.pop_front();
				if (static_cast<int>(window.size()) >= limit_) {
					const auto wait = std::chrono::duration_cast<std::chrono::seconds>(
					std::chrono::minutes(1) - (now - window.front()));
					return std::max(1, static_cast<int>(wait.count()));
				}
				window.push_back(now);
				return 0;
			}

		private:
			static constexpr std::size_t max_tracked_clients = 4096;
			int limit_ = 0;
			std::mutex lock_;
			std::unordered_map<std::string, std::deque<Clock::time_point>> windows_;
		};

		//* Counts failed authentications per client and locks out repeat offenders
		class AuthGuard {
		public:
			AuthGuard(int threshold, std::chrono::seconds lockout)
			: threshold_(threshold), lockout_(lockout) {}

			//* Returns 0 when allowed, otherwise the seconds to wait
			auto check(const std::string& client) -> int {
				if (threshold_ <= 0) return 0;
				const auto now = Clock::now();
				std::lock_guard guard(lock_);
				const auto found = entries_.find(client);
				if (found == entries_.end()) return 0;
				if (found->second.until <= now) return 0;
				return std::max(1, static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
				found->second.until - now).count()));
			}

			void record_failure(const std::string& client) {
				if (threshold_ <= 0) return;
				const auto now = Clock::now();
				std::lock_guard guard(lock_);
				if (entries_.size() >= max_tracked_clients and entries_.find(client) == entries_.end()) {
					for (auto iterator = entries_.begin(); iterator != entries_.end();) {
						if (iterator->second.until <= now and now - iterator->second.window_start > window_)
							iterator = entries_.erase(iterator);
						else ++iterator;
					}
					if (entries_.size() >= max_tracked_clients) entries_.erase(entries_.begin());
				}
				auto& entry = entries_[client];
				if (entry.until > now) return;
				if (entry.failures == 0 or now - entry.window_start > window_) {
					entry.failures = 0;
					entry.window_start = now;
				}
				++entry.failures;
				if (entry.failures >= threshold_) {
					entry.until = now + lockout_;
					entry.failures = 0;
				}
			}

			void record_success(const std::string& client) {
				if (threshold_ <= 0) return;
				std::lock_guard guard(lock_);
				entries_.erase(client);
			}

		private:
			struct Entry {
				int failures = 0;
				Clock::time_point window_start {};
				Clock::time_point until {};
			};

			static constexpr std::size_t max_tracked_clients = 4096;
			std::chrono::minutes window_ { 5 };
			int threshold_ = 0;
			std::chrono::seconds lockout_ { 60 };
			std::mutex lock_;
			std::unordered_map<std::string, Entry> entries_;
		};

		[[nodiscard]] auto handle_client(Socket& socket, const HttpHandler& handler, const HttpOptions& options,
			const std::string& client_address, std::string& method_out, std::string& target_out) -> int {
			const int client = socket.get();
			method_out = "-";
			target_out = "-";
			const timeval timeout { .tv_sec = socket_timeout_seconds, .tv_usec = 0 };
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
						reject_and_close(socket, {408, R"({"error":"request timeout"})", {}},
							resolve_allow_origin(options, {}));
						return 408;
					}
					return 0;
				}
				if (received == 0) return 0;
				input.append(buffer, static_cast<std::size_t>(received));
				const auto header_end = input.find("\r\n\r\n");
				if ((header_end != std::string::npos and header_end > max_header_size)
					or (header_end == std::string::npos and input.size() > max_header_size)) {
					reject_and_close(socket, {431, R"({"error":"request headers too large"})", {}},
						resolve_allow_origin(options, {}));
					return 431;
				}
			}

			auto request = parse_http_request(input);
			if (not request.has_value()) {
				reject_and_close(socket, {400, R"({"error":"malformed HTTP request"})", {}},
					resolve_allow_origin(options, {}));
				return 400;
			}
			request->client_address = client_address;
			method_out = request->method;
			target_out = request->target;
			const auto allow_origin = resolve_allow_origin(options, request->origin);

			//* Preflight must bypass the API key check: browsers never send credentials here
			if (request->method == "OPTIONS") {
				send_all(client, build_preflight_response(allow_origin));
				return 204;
			}

			try {
				auto response = handler(*request);
				send_all(client, build_http_response(response, allow_origin));
				return response.status;
			}
			catch (const std::exception& error) {
				std::cerr << "Request handler failed: " << error.what() << '\n';
				send_all(client, build_http_response({500, R"({"error":"internal server error"})", {}}, allow_origin));
				return 500;
			}
		}

		[[nodiscard]] auto sanitize_log_field(std::string_view value) -> std::string {
			static constexpr char hex[] = "0123456789abcdef";
			std::string output;
			output.reserve(value.size());
			for (const unsigned char character : value) {
				if (character >= 0x20 and character != 0x7f) {
					output.push_back(static_cast<char>(character));
				}
				else {
					output += "\\x";
					output.push_back(hex[character >> 4]);
					output.push_back(hex[character & 0x0f]);
				}
			}
			return output;
		}

		void log_access(const std::string& client, const std::string& method, const std::string& target,
			int status, long long elapsed_us) {
			const auto now = std::chrono::system_clock::now();
			const auto seconds = std::chrono::system_clock::to_time_t(now);
			std::tm broken {};
			localtime_r(&seconds, &broken);
			char stamp[32];
			std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &broken);
			static std::mutex log_lock;
			std::lock_guard guard(log_lock);
			std::clog << stamp << " | " << sanitize_log_field(client) << " | "
				<< sanitize_log_field(method) << ' ' << sanitize_log_field(target)
				<< " -> " << status << " (" << (elapsed_us / 1000.0) << " ms)" << std::endl;
		}

		//* Shared with the detached workers so they stay valid even if serve() returns
		struct ServerState {
			ServerState(int per_minute, int threshold, std::chrono::seconds lockout)
				: limiter(per_minute), auth(threshold, lockout) {}

			std::mutex lock;
			std::condition_variable done;
			std::size_t active = 0;
			RateLimiter limiter;
			AuthGuard auth;
		};
	}

	auto resolve_allow_origin(const HttpOptions& options, std::string_view request_origin) -> std::string {
		for (const auto& allowed : options.allowed_origins) {
			if (allowed == "*") return "*";
		}
		if (request_origin.empty()) return {};
		for (const auto& allowed : options.allowed_origins) {
			if (ascii_iequals(allowed, request_origin)) return std::string(request_origin);
		}
		return {};
	}

	auto build_http_response(const HttpResponse& response, std::string_view allow_origin) -> std::string {
		auto output = "HTTP/1.1 " + std::to_string(response.status) + ' ' + std::string(status_text(response.status))
			+ "\r\nContent-Type: application/json; charset=utf-8"
			+ "\r\nContent-Length: " + std::to_string(response.body.size())
			+ "\r\nCache-Control: no-store"
			+ "\r\nX-Content-Type-Options: nosniff";
		if (not allow_origin.empty()) {
			output += "\r\nAccess-Control-Allow-Origin: " + std::string(allow_origin);
			output += "\r\nAccess-Control-Allow-Methods: GET, OPTIONS";
			output += "\r\nAccess-Control-Allow-Headers: Authorization, X-API-Key, Content-Type";
			output += "\r\nAccess-Control-Max-Age: 600";
			if (allow_origin != "*") output += "\r\nVary: Origin";
		}
		if (not response.extra_headers.empty()) output += "\r\n" + response.extra_headers;
		if (response.status == 401) output += "\r\nWWW-Authenticate: Bearer realm=\"btop_service\"";
		if (response.status == 405) output += "\r\nAllow: GET, OPTIONS";
		output += "\r\nConnection: close\r\n\r\n";
		output += response.body;
		return output;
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

		HttpRequest request;
		request.method = std::string(line.substr(0, first_space));
		request.target = std::string(line.substr(first_space + 1, second_space - first_space - 1));
		request.version = std::string(line.substr(second_space + 1));
		if (request.method.empty() or request.target.empty() or request.target.front() != '/'
			or (request.version != "HTTP/1.1" and request.version != "HTTP/1.0")) {
			return std::nullopt;
		}

		for (std::size_t position = line_end + 2; position < input.size();) {
			const auto header_end = input.find("\r\n", position);
			if (header_end == std::string_view::npos) break;
			const auto header = input.substr(position, header_end - position);
			if (header.empty()) break;
			const auto colon = header.find(':');
			if (colon != std::string_view::npos) {
				const auto name = header.substr(0, colon);
				const auto value = trim_ows(header.substr(colon + 1));
				if (ascii_iequals(name, "authorization")) request.authorization.assign(value);
				else if (ascii_iequals(name, "x-api-key")) request.api_key.assign(value);
				else if (ascii_iequals(name, "origin")) request.origin.assign(value);
			}
			position = header_end + 2;
		}
		return request;
	}

	void serve(const std::string& host, std::uint16_t port, const std::atomic<bool>& stopping,
		const HttpHandler& handler, const HttpOptions& options) {
		auto listener = create_listener(host, port, static_cast<int>(options.listen_backlog));

		auto state = std::make_shared<ServerState>(options.rate_limit_per_minute,
			options.auth_failure_threshold, options.auth_lockout);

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

			sockaddr_storage peer {};
			socklen_t peer_length = sizeof(peer);
			Socket client(::accept(listener.get(), reinterpret_cast<sockaddr*>(&peer), &peer_length));
			if (not client.valid()) {
				if (errno == EINTR or errno == EAGAIN or errno == EWOULDBLOCK) continue;
				std::cerr << "Could not accept HTTP client: " << std::strerror(errno) << '\n';
				continue;
			}

			const auto address = peer_address(peer);
			const auto request_started = Clock::now();

			bool over_limit = false;
			{
				std::lock_guard guard(state->lock);
				if (state->active >= options.max_connections) over_limit = true;
				else ++state->active;
			}
			if (over_limit) {
				reject_and_close(client, {503, R"({"error":"too many connections"})", "Retry-After: 1"},
					resolve_allow_origin(options, {}));
				continue;
			}

			if (const int wait = state->limiter.check(address); wait > 0) {
				reject_and_close(client, {429, R"({"error":"rate limit exceeded"})", "Retry-After: " + std::to_string(wait)},
					resolve_allow_origin(options, {}));
				if (options.log_requests) log_access(address, "-", "-", 429, 0);
				std::lock_guard guard(state->lock);
				--state->active;
				state->done.notify_all();
				continue;
			}

			if (const int wait = state->auth.check(address); wait > 0) {
				reject_and_close(client, {429, R"({"error":"too many failed authentications"})", "Retry-After: " + std::to_string(wait)},
					resolve_allow_origin(options, {}));
				if (options.log_requests) log_access(address, "-", "-", 429, 0);
				std::lock_guard guard(state->lock);
				--state->active;
				state->done.notify_all();
				continue;
			}

			try {
				std::thread([state, handler, options, socket = std::move(client), address, request_started]() mutable {
					try {
						std::string method;
						std::string target;
						const int status = handle_client(socket, handler, options, address, method, target);
						if (status == 401) state->auth.record_failure(address);
						else if (status == 200) state->auth.record_success(address);
						if (options.log_requests) {
							const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
								Clock::now() - request_started).count();
							log_access(address, method, target, status, elapsed);
						}
					}
					catch (const std::exception& error) {
						std::cerr << "HTTP worker failed: " << error.what() << '\n';
					}
					catch (...) {
						std::cerr << "HTTP worker failed with an unknown exception\n";
					}
					socket.close();
					std::lock_guard guard(state->lock);
					--state->active;
					state->done.notify_all();
				}).detach();
			}
			catch (const std::exception& error) {
				std::cerr << "Could not start HTTP worker: " << error.what() << '\n';
				client.close();
				std::lock_guard guard(state->lock);
				--state->active;
				state->done.notify_all();
			}
		}

		//* The handler captures the metrics cache by reference; do not return from
		//* serve() until every worker is finished touching it.
		std::unique_lock wait_lock(state->lock);
		state->done.wait(wait_lock, [&] { return state->active == 0; });
	}
}
