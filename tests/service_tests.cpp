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
			"X-API-Key: fallback-key\r\n\r\n");
		expect(request.has_value(), "valid GET request");
		if (request.has_value()) {
			expect(request->method == "GET", "request method");
			expect(request->target == "/api/v1/metrics?details=true", "request target");
			expect(request->version == "HTTP/1.1", "request version");
			expect(request->authorization == "Bearer test-token-123456", "authorization header");
			expect(request->api_key == "fallback-key", "x-api-key header");
		}

		expect(Service::parse_http_request("GET /health HTTP/1.0\r\n\r\n").has_value(), "HTTP/1.0 request");
		expect(not Service::parse_http_request("GET / HTTP/2.0\r\n\r\n").has_value(), "reject unsupported version");
		expect(not Service::parse_http_request("GET http://localhost/ HTTP/1.1\r\n\r\n").has_value(), "reject absolute target");
		expect(not Service::parse_http_request("GET  / HTTP/1.1\r\n\r\n").has_value(), "reject empty target");
		expect(not Service::parse_http_request("GET / HTTP/1.1 extra\r\n\r\n").has_value(), "reject extra request token");
	}

	void test_response_building() {
		const auto response = Service::build_http_response({405, "{\"error\":\"no\"}"});
		expect(response.starts_with("HTTP/1.1 405 Method Not Allowed\r\n"), "response status line");
		expect(response.contains("Content-Type: application/json; charset=utf-8\r\n"), "response content type");
		expect(response.contains("Content-Length: 14\r\n"), "response content length");
		expect(response.contains("Allow: GET, OPTIONS\r\n"), "response allow header");
		expect(response.ends_with("\r\n\r\n{\"error\":\"no\"}"), "response body");

		const auto unauthorized = Service::build_http_response({401, R"({"error":"unauthorized"})"});
		expect(unauthorized.starts_with("HTTP/1.1 401 Unauthorized\r\n"), "unauthorized status");
		expect(unauthorized.contains("WWW-Authenticate: Bearer realm=\"btop_service\"\r\n"), "unauthorized challenge");
		expect(unauthorized.contains("Access-Control-Allow-Origin: *\r\n"), "CORS on unauthorized response");

		const auto cors = Service::build_http_response({200, "{}"});
		expect(cors.contains("Access-Control-Allow-Origin: *\r\n"), "CORS origin header");
		expect(cors.contains("Access-Control-Allow-Methods: GET, OPTIONS\r\n"), "CORS methods header");
		expect(cors.contains("Access-Control-Allow-Headers: Authorization, X-API-Key, Content-Type\r\n"), "CORS headers list");
		expect(cors.contains("Access-Control-Max-Age: 86400\r\n"), "CORS max age header");

		const auto preflight = Service::build_http_response({204, {}});
		expect(preflight.starts_with("HTTP/1.1 204 No Content\r\n"), "preflight status");
		expect(preflight.contains("Content-Length: 0\r\n"), "preflight empty body");
		expect(preflight.contains("Access-Control-Allow-Origin: *\r\n"), "preflight CORS origin");
	}

	void test_security() {
		expect(Service::is_local_or_private_host("127.0.0.1"), "IPv4 loopback");
		expect(Service::is_local_or_private_host("127.255.255.254"), "IPv4 loopback range");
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
		expect(Service::host_requires_api_key("0.0.0.0"), "wildcard requires API key");
		expect(not Service::host_requires_api_key("192.168.0.1"), "LAN does not require API key");
		expect(not Service::host_requires_api_key("127.0.0.1"), "loopback does not require API key");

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
	test_security();
	test_dotenv();
	test_json_strings();
	if (failures != 0) {
		std::cerr << failures << " test(s) failed\n";
		return 1;
	}
	std::cout << "All service tests passed\n";
	return 0;
}