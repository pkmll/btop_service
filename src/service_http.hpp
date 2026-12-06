// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Service {
	struct HttpRequest {
		std::string method;
		std::string target;
		std::string version;
		std::string authorization;
		std::string api_key;
	};

	struct HttpResponse {
		int status = 200;
		std::string body;
	};

	[[nodiscard]] auto parse_http_request(std::string_view input) -> std::optional<HttpRequest>;
	[[nodiscard]] auto build_http_response(const HttpResponse& response) -> std::string;

	using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;
	void serve(const std::string& host, std::uint16_t port, const std::atomic<bool>& stopping, const HttpHandler& handler);
}
