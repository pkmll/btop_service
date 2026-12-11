// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Service {
	struct HttpRequest {
		std::string method;
		std::string target;
		std::string version;
		std::string authorization;
		std::string api_key;
		std::string origin;
		std::string client_address;
	};

	struct HttpResponse {
		int status = 200;
		std::string body;
		//* Appended verbatim, for example "Retry-After: 30"
		std::string extra_headers;
	};

	//* Cross origin policy plus the abuse limits applied by the listener
	struct HttpOptions {
		//* Empty disables CORS, {"*"} allows any origin
		std::vector<std::string> allowed_origins { "*" };
		//* Concurrent connections; excess clients get 503
		std::size_t max_connections = 16;
		//* Listening queue length
		std::size_t listen_backlog = 32;
		//* Requests per client address per minute, 0 disables the limiter
		int rate_limit_per_minute = 0;
		//* Failed authentications before a client is locked out, 0 disables
		int auth_failure_threshold = 5;
		//* Lockout duration once the threshold is reached
		std::chrono::seconds auth_lockout { 60 };
		//* Access log on stdout
		bool log_requests = false;
	};

	[[nodiscard]] auto parse_http_request(std::string_view input) -> std::optional<HttpRequest>;
	[[nodiscard]] auto build_http_response(const HttpResponse& response, std::string_view allow_origin = {}) -> std::string;

	//* Resolve the Access-Control-Allow-Origin value for a request Origin header
	[[nodiscard]] auto resolve_allow_origin(const HttpOptions& options, std::string_view request_origin) -> std::string;

	using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;

	//* Blocks until <stopping> becomes true, serving requests on worker threads
	void serve(const std::string& host, std::uint16_t port, const std::atomic<bool>& stopping,
		const HttpHandler& handler, const HttpOptions& options = {});
}
