// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include <iostream>
#include <string>
#include <string_view>

#include "service_http.hpp"
#include "service_metrics.hpp"

namespace {
	int failures = 0;

	void expect(bool condition, std::string_view name) {
		if (condition) return;
		std::cerr << "FAILED: " << name << '\n';
		++failures;
	}

	void test_request_parsing() {
		const auto request = Service::parse_http_request(
			"GET /api/v1/metrics?details=true HTTP/1.1\r\nHost: localhost\r\n\r\n");
		expect(request.has_value(), "valid GET request");
		if (request.has_value()) {
			expect(request->method == "GET", "request method");
			expect(request->target == "/api/v1/metrics?details=true", "request target");
			expect(request->version == "HTTP/1.1", "request version");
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
		expect(response.contains("Allow: GET\r\n"), "response allow header");
		expect(response.ends_with("\r\n\r\n{\"error\":\"no\"}"), "response body");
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
	test_json_strings();
	if (failures != 0) {
		std::cerr << failures << " test(s) failed\n";
		return 1;
	}
	std::cout << "All service tests passed\n";
	return 0;
}