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
		std::string origin;
	};

	enum class CorsMode {
		Disabled,
		Wildcard,
		SingleOrigin
	};

	struct CorsPolicy {
		CorsMode mode = CorsMode::Wildcard;
		std::string origin;
	};

	struct HttpResponse {
		int status = 200;
		std::string body;
	};

	[[nodiscard]] auto parse_cors_policy(std::string_view value) -> CorsPolicy;
	[[nodiscard]] auto allowed_cors_origin(const CorsPolicy& policy, std::string_view request_origin) -> std::string;
	[[nodiscard]] auto parse_http_request(std::string_view input) -> std::optional<HttpRequest>;
	[[nodiscard]] auto build_http_response(const HttpResponse& response, std::string_view cors_origin = {}, bool vary_origin = false) -> std::string;

	using HttpHandler = std::function<HttpResponse(const HttpRequest&)>;
	void serve(const std::string& host, std::uint16_t port, const std::atomic<bool>& stopping, const CorsPolicy& cors, const HttpHandler& handler);
}
