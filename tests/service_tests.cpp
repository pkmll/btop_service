// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "service_http.hpp"
#include "service_metrics.hpp"
#include "service_security.hpp"

namespace {
	int failures = 0;

	void expect(bool condition, std::string_view name) {
		if (condition) return;
		std::cerr << "FAILED: " << name << '\n';
		++failures;
	}

	void test_request_parsing() {
		const auto request = Service::parse_http_request(
		"GET /api/v1/metrics?details=true HTTP/1.1\r\n"
		"Host: localhost\r\nAuthorization: Bearer test-token-123456\r\n"
		"X-API-Key: fallback-key\r\nOrigin: https://frontend.example\r\n\r\n");
		expect(request.has_value(), "valid GET request");
		if (request.has_value()) {
			expect(request->method == "GET", "request method");
			expect(request->target == "/api/v1/metrics?details=true", "request target");
			expect(request->version == "HTTP/1.1", "request version");
			expect(request->authorization == "Bearer test-token-123456", "authorization header");
			expect(request->api_key == "fallback-key", "x-api-key header");
			expect(request->origin == "https://frontend.example", "origin header");
		}

		expect(Service::parse_http_request("GET /health HTTP/1.0\r\n\r\n").has_value(), "HTTP/1.0 request");
		expect(not Service::parse_http_request("GET / HTTP/2.0\r\n\r\n").has_value(), "reject unsupported version");
		expect(not Service::parse_http_request("GET http://localhost/ HTTP/1.1\r\n\r\n").has_value(), "reject absolute target");
		expect(not Service::parse_http_request("GET  / HTTP/1.1\r\n\r\n").has_value(), "reject empty target");
		expect(not Service::parse_http_request("GET / HTTP/1.1 extra\r\n\r\n").has_value(), "reject extra request token");
	}

	void test_response_building() {
		const auto response = Service::build_http_response({405, "{\"error\":\"no\"}", {}});
		expect(response.starts_with("HTTP/1.1 405 Method Not Allowed\r\n"), "response status line");
		expect(response.contains("Content-Type: application/json; charset=utf-8\r\n"), "response content type");
		expect(response.contains("Content-Length: 14\r\n"), "response content length");
		expect(response.contains("Allow: GET, OPTIONS\r\n"), "response allow header");
		expect(not response.contains("Access-Control-Allow-Origin:"), "no CORS by default");
		expect(response.ends_with("\r\n\r\n{\"error\":\"no\"}"), "response body");

		const auto unauthorized = Service::build_http_response({401, R"({"error":"unauthorized"})", {}}, "https://frontend.example");
		expect(unauthorized.starts_with("HTTP/1.1 401 Unauthorized\r\n"), "unauthorized status");
		expect(unauthorized.contains("WWW-Authenticate: Bearer realm=\"btop_service\"\r\n"), "unauthorized challenge");
		expect(unauthorized.contains("Access-Control-Allow-Origin: https://frontend.example\r\n"), "exact CORS origin");
		expect(unauthorized.contains("Access-Control-Allow-Methods: GET, OPTIONS\r\n"), "CORS methods");
		expect(unauthorized.contains("Access-Control-Allow-Headers: Authorization, X-API-Key, Content-Type\r\n"), "CORS headers");
		expect(unauthorized.contains("Access-Control-Max-Age: 600\r\n"), "CORS max age");
		expect(unauthorized.contains("Vary: Origin\r\n"), "CORS vary header");

		const auto wildcard = Service::build_http_response({200, "{}", {}}, "*");
		expect(wildcard.contains("Access-Control-Allow-Origin: *\r\n"), "wildcard CORS origin");
		expect(not wildcard.contains("Vary: Origin\r\n"), "wildcard does not vary");

		const auto preflight = Service::build_http_response({204, {}, {}}, "*");
		expect(preflight.starts_with("HTTP/1.1 204 No Content\r\n"), "preflight status");
		expect(preflight.contains("Content-Length: 0\r\n"), "preflight empty body");
		expect(preflight.contains("Access-Control-Allow-Origin: *\r\n"), "preflight CORS origin");

		const auto blocked = Service::build_http_response({401, R"({"error":"unauthorized"})", {}}, {});
		expect(not blocked.contains("Access-Control-Allow-Origin:"), "unknown origin gets no allow header");

		const auto disabled = Service::build_http_response({200, "{}", {}});
		expect(not disabled.contains("Access-Control-Allow-Origin:"), "disabled CORS has no allow header");
		expect(not disabled.contains("Vary: Origin\r\n"), "disabled CORS has no vary header");
	}

	void test_cors_policy() {
		Service::HttpOptions wildcard;
		expect(Service::resolve_allow_origin(wildcard, "https://anything.example") == "*", "wildcard allows any origin");

		Service::HttpOptions disabled;
		disabled.allowed_origins.clear();
		expect(Service::resolve_allow_origin(disabled, "https://frontend.example").empty(), "disabled CORS allows nothing");

		Service::HttpOptions single;
		single.allowed_origins = { "https://frontend.example" };
		expect(Service::resolve_allow_origin(single, "https://frontend.example") == "https://frontend.example", "matching origin allowed");
		expect(Service::resolve_allow_origin(single, "https://FRONTEND.example") == "https://FRONTEND.example", "origin comparison is case-insensitive");
		expect(Service::resolve_allow_origin(single, "https://evil.example").empty(), "unknown origin blocked");
		expect(Service::resolve_allow_origin(single, "").empty(), "missing origin blocked");

		Service::HttpOptions multiple;
		multiple.allowed_origins = { "https://one.example", "https://two.example" };
		expect(Service::resolve_allow_origin(multiple, "https://two.example") == "https://two.example", "second allowlisted origin");

		expect(Service::validate_cors_origins({}), "empty CORS list is valid");
		expect(Service::validate_cors_origins({ "*" }), "wildcard CORS is valid");
		expect(Service::validate_cors_origins({ "https://frontend.example", "http://localhost:3000" }), "CORS allowlist is valid");
		expect(not Service::validate_cors_origins({ "*", "https://frontend.example" }), "wildcard cannot be combined with origins");
		expect(not Service::validate_cors_origins({ "https://frontend.example/path" }), "CORS path is rejected");
		expect(not Service::validate_cors_origins({ "https://frontend.example?x=1" }), "CORS query is rejected");
		expect(not Service::validate_cors_origins({ "https://user@frontend.example" }), "CORS userinfo is rejected");
		expect(not Service::validate_cors_origins({ "ftp://frontend.example" }), "non-http CORS origin is rejected");
		expect(not Service::validate_cors_origins({ "https://frontend.example\nX: y" }), "CORS control characters are rejected");
	}

	void test_security() {
		expect(Service::is_loopback_host("127.0.0.1"), "IPv4 loopback host");
		expect(Service::is_loopback_host("127.255.255.254"), "IPv4 loopback range host");
		expect(Service::is_loopback_host("::1"), "IPv6 loopback host");
		expect(Service::is_loopback_host("localhost"), "localhost name");
		expect(not Service::is_loopback_host("192.168.0.1"), "LAN is not loopback");

		expect(Service::is_local_or_private_host("127.0.0.1"), "IPv4 loopback");
		expect(Service::is_local_or_private_host("10.1.2.3"), "IPv4 private 10/8");
		expect(Service::is_local_or_private_host("172.16.0.1"), "IPv4 private 172.16");
		expect(Service::is_local_or_private_host("172.31.255.254"), "IPv4 private 172.31");
		expect(Service::is_local_or_private_host("192.168.0.1"), "IPv4 private 192.168");
		expect(Service::is_local_or_private_host("169.254.10.20"), "IPv4 link-local");
		expect(Service::is_local_or_private_host("localhost"), "localhost name");
		expect(Service::is_local_or_private_host("::1"), "IPv6 loopback");
		expect(Service::is_local_or_private_host("fd00::1"), "IPv6 unique local");
		expect(Service::is_local_or_private_host("fe80::1"), "IPv6 link-local");
		expect(not Service::is_local_or_private_host("0.0.0.0"), "IPv4 wildcard");
		expect(not Service::is_local_or_private_host("::"), "IPv6 wildcard");
		expect(not Service::is_local_or_private_host("8.8.8.8"), "public IPv4");
		expect(not Service::is_local_or_private_host("172.32.0.1"), "public 172.32");
		expect(not Service::is_local_or_private_host("100.64.0.1"), "carrier-grade NAT");
		expect(not Service::is_local_or_private_host("2001:4860:4860::8888"), "public IPv6");

		expect(not Service::key_required_for_host("127.0.0.1", false), "loopback stays keyless");
		expect(Service::key_required_for_host("192.168.0.1", false), "private network requires key by default");
		expect(not Service::key_required_for_host("192.168.0.1", true), "private network can opt out");
		expect(Service::key_required_for_host("0.0.0.0", true), "wildcard always requires key");
		expect(Service::key_required_for_host("8.8.8.8", true), "public address always requires key");

		Service::HttpRequest request;
		request.authorization = "bearer test-key-123456789";
		auto key = Service::extract_api_key(request);
		expect(key.has_value() and *key == "test-key-123456789", "extract Bearer key");
		request.authorization.clear();
		request.api_key = "header-key-123456";
		key = Service::extract_api_key(request);
		expect(key.has_value() and *key == "header-key-123456", "extract X-API-Key");
		expect(Service::secure_equals("same-key", "same-key"), "secure equals match");
		expect(not Service::secure_equals("same-key", "different-key"), "secure equals mismatch");
		expect(not Service::secure_equals("short", "longer"), "secure equals length mismatch");
	}

	void test_dotenv() {
		expect(not Service::parse_dotenv_api_key("").has_value(), "empty dotenv");
		expect(not Service::parse_dotenv_api_key("OTHER=value\n").has_value(), "irrelevant dotenv key");
		expect(Service::parse_dotenv_api_key("BTOP_SERVICE_API_KEY=dotenv-key-123456\n").value() == "dotenv-key-123456", "plain dotenv key");
		expect(Service::parse_dotenv_api_key("OTHER=value\nBTOP_SERVICE_API_KEY=dotenv-key-123456").value() == "dotenv-key-123456", "dotenv key on final line without newline");
		expect(Service::parse_dotenv_api_key("export BTOP_SERVICE_API_KEY = 'dotenv-key-123456'\r\n").value() == "dotenv-key-123456", "exported quoted dotenv key");
		expect(Service::parse_dotenv_api_key("\xEF\xBB\xBF# comment\nBTOP_SERVICE_API_KEY=\"dotenv-key-123456\"\n").value() == "dotenv-key-123456", "dotenv BOM and comment");

		bool threw = false;
		try {
			(void) Service::parse_dotenv_api_key("BTOP_SERVICE_API_KEY=first-key-123456\nBTOP_SERVICE_API_KEY=second-key-123456\n");
		}
		catch (const std::runtime_error&) {
			threw = true;
		}
		expect(threw, "duplicate dotenv key rejected");

		threw = false;
		try {
			(void) Service::parse_dotenv_api_key("BTOP_SERVICE_API_KEY=\"unterminated\n");
		}
		catch (const std::runtime_error&) {
			threw = true;
		}
		expect(threw, "mismatched dotenv quotes rejected");
	}

	void test_api_version() {
expect(Service::api_version == "1.0.0", "shared API contract version");
}

void test_json_strings() {
		expect(Service::json_string("plain") == "\"plain\"", "plain JSON string");
		expect(Service::json_string("a\"b\\c\n") == "\"a\\\"b\\\\c\\n\"", "escaped JSON characters");
		expect(Service::json_string(std::string("a\1b", 3)) == "\"a\\u0001b\"", "escaped JSON control character");
		expect(Service::json_string("温度") == "\"温度\"", "UTF-8 JSON string");
		expect(Service::json_string(std::string("\xC3(", 2)) == "\"\xEF\xBF\xBD(\"", "replace invalid UTF-8");
	}
}

int main() {
	test_request_parsing();
	test_response_building();
	test_cors_policy();
	test_security();
	test_dotenv();
	test_api_version();
	test_json_strings();
	if (failures != 0) {
		std::cerr << failures << " test(s) failed\n";
		return 1;
	}
	std::cout << "All service tests passed\n";
	return 0;
}
