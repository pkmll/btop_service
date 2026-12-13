// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "service_security.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>

namespace Service {
	namespace {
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

		[[nodiscard]] auto trim(std::string_view value) -> std::string_view {
			while (not value.empty() and (value.front() == ' ' or value.front() == '\t')) value.remove_prefix(1);
			while (not value.empty() and (value.back() == ' ' or value.back() == '\t')) value.remove_suffix(1);
			return value;
		}

		[[nodiscard]] auto is_private_ipv4(const unsigned char* bytes) -> bool {
			return bytes[0] == 127
				or bytes[0] == 10
				or (bytes[0] == 172 and bytes[1] >= 16 and bytes[1] <= 31)
				or (bytes[0] == 192 and bytes[1] == 168)
				or (bytes[0] == 169 and bytes[1] == 254);
		}

		[[nodiscard]] auto is_private_ipv6(const in6_addr& address) -> bool {
			const bool v4_mapped = std::all_of(address.s6_addr, address.s6_addr + 10, [](unsigned char value) { return value == 0; })
				and address.s6_addr[10] == 0xff
				and address.s6_addr[11] == 0xff;
			if (v4_mapped) return is_private_ipv4(address.s6_addr + 12);
			if (IN6_IS_ADDR_LOOPBACK(&address)) return true;
			if (IN6_IS_ADDR_LINKLOCAL(&address)) return true;
			return (address.s6_addr[0] & 0xfe) == 0xfc;
		}

		[[nodiscard]] auto is_private_address(const sockaddr* address) -> bool {
			if (address->sa_family == AF_INET) {
				const auto* ipv4 = reinterpret_cast<const sockaddr_in*>(address);
				return is_private_ipv4(reinterpret_cast<const unsigned char*>(&ipv4->sin_addr));
			}
			if (address->sa_family == AF_INET6) {
				const auto* ipv6 = reinterpret_cast<const sockaddr_in6*>(address);
				return is_private_ipv6(ipv6->sin6_addr);
			}
			return false;
		}
	}

	auto is_local_or_private_host(std::string_view host) -> bool {
		host = trim(host);
		if (host.empty()) return false;
		if (host.size() >= 2 and host.front() == '[' and host.back() == ']') {
			host = host.substr(1, host.size() - 2);
		}
		if (ascii_iequals(host, "localhost")) return true;

		in_addr ipv4 {};
		if (::inet_pton(AF_INET, std::string(host).c_str(), &ipv4) == 1) {
			return is_private_ipv4(reinterpret_cast<const unsigned char*>(&ipv4));
		}

		in6_addr ipv6 {};
		if (::inet_pton(AF_INET6, std::string(host).c_str(), &ipv6) == 1) {
			return is_private_ipv6(ipv6);
		}

		addrinfo hints {};
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		addrinfo* raw_addresses = nullptr;
		const std::string host_name(host);
		if (::getaddrinfo(host_name.c_str(), nullptr, &hints, &raw_addresses) != 0) return false;
		std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(raw_addresses, &freeaddrinfo);

		bool found = false;
		for (const auto* address = addresses.get(); address != nullptr; address = address->ai_next) {
			found = true;
			if (not is_private_address(address->ai_addr)) return false;
		}
		return found;
	}

	[[nodiscard]] auto is_loopback_address(const sockaddr* address) -> bool {
		if (address->sa_family == AF_INET) {
			const auto* ipv4 = reinterpret_cast<const sockaddr_in*>(address);
			return reinterpret_cast<const unsigned char*>(&ipv4->sin_addr)[0] == 127;
		}
		if (address->sa_family == AF_INET6) {
			const auto* ipv6 = reinterpret_cast<const sockaddr_in6*>(address);
			return IN6_IS_ADDR_LOOPBACK(&ipv6->sin6_addr);
		}
		return false;
	}

	auto is_loopback_host(std::string_view host) -> bool {
		host = trim(host);
		if (host.empty()) return false;
		if (host.size() >= 2 and host.front() == '[' and host.back() == ']') {
			host = host.substr(1, host.size() - 2);
		}
		if (ascii_iequals(host, "localhost")) return true;

		in_addr ipv4 {};
		if (::inet_pton(AF_INET, std::string(host).c_str(), &ipv4) == 1)
			return reinterpret_cast<const unsigned char*>(&ipv4)[0] == 127;

		in6_addr ipv6 {};
		if (::inet_pton(AF_INET6, std::string(host).c_str(), &ipv6) == 1) {
			const auto* bytes = reinterpret_cast<const unsigned char*>(&ipv6);
			const bool v4_mapped = std::all_of(bytes, bytes + 10, [](unsigned char value) { return value == 0; })
				and bytes[10] == 0xff and bytes[11] == 0xff;
			if (v4_mapped) return bytes[12] == 127;
			return IN6_IS_ADDR_LOOPBACK(&ipv6);
		}

		addrinfo hints {};
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		addrinfo* raw_addresses = nullptr;
		const std::string host_name(host);
		if (::getaddrinfo(host_name.c_str(), nullptr, &hints, &raw_addresses) != 0) return false;
		std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> addresses(raw_addresses, &freeaddrinfo);

		bool found = false;
		for (const auto* address = addresses.get(); address != nullptr; address = address->ai_next) {
			found = true;
			if (not is_loopback_address(address->ai_addr)) return false;
		}
		return found;
	}

	auto key_required_for_host(std::string_view host, bool allow_private_network) -> bool {
		if (is_loopback_host(host)) return false;
		if (allow_private_network and is_local_or_private_host(host)) return false;
		return true;
	}


auto validate_cors_origins(const std::vector<std::string>& origins) -> bool {
if (origins.empty()) return true;
bool wildcard = false;
for (const auto& origin : origins) {
if (origin == "*") {
wildcard = true;
continue;
}
if (not origin.starts_with("http://") and not origin.starts_with("https://")) return false;
if (std::any_of(origin.begin(), origin.end(), [](unsigned char character) {
return character <= 0x20 or character == 0x7f;
})) return false;
const auto authority = origin.substr(origin.find("://") + 3);
if (authority.empty() or authority.find_first_of("/?#@") != std::string::npos) return false;
}
return not wildcard or origins.size() == 1;
}

	auto extract_api_key(const HttpRequest& request) -> std::optional<std::string_view> {
		constexpr std::string_view bearer = "Bearer ";
		const auto authorization = trim(request.authorization);
		if (authorization.size() > bearer.size() and ascii_iequals(authorization.substr(0, bearer.size()), bearer)) {
			const auto token = trim(authorization.substr(bearer.size()));
			if (not token.empty()) return token;
		}
		const auto api_key = trim(request.api_key);
		if (not api_key.empty()) return api_key;
		return std::nullopt;
	}

	auto secure_equals(std::string_view lhs, std::string_view rhs) -> bool {
		const auto length = std::max(lhs.size(), rhs.size());
		unsigned char difference = static_cast<unsigned char>(lhs.size() ^ rhs.size());
		for (std::size_t index = 0; index < length; ++index) {
			const auto left = index < lhs.size() ? static_cast<unsigned char>(lhs.at(index)) : 0;
			const auto right = index < rhs.size() ? static_cast<unsigned char>(rhs.at(index)) : 0;
			difference |= static_cast<unsigned char>(left ^ right);
		}
		return difference == 0;
	}

	auto parse_dotenv_api_key(std::string_view contents) -> std::optional<std::string> {
		if (contents.starts_with("\xEF\xBB\xBF")) contents.remove_prefix(3);

		const auto trim_line = [](std::string_view value) {
				while (not value.empty() and (value.front() == ' ' or value.front() == '\t' or value.front() == '\r')) value.remove_prefix(1);
				while (not value.empty() and (value.back() == ' ' or value.back() == '\t' or value.back() == '\r')) value.remove_suffix(1);
				return value;
		};

		std::optional<std::string> api_key;
		std::size_t line_number = 0;
		for (std::size_t position = 0; position <= contents.size();) {
			const auto line_end = contents.find('\n', position);
			const auto raw_line = contents.substr(position, line_end == std::string_view::npos
				? std::string_view::npos : line_end - position);
			++line_number;
			position = line_end == std::string_view::npos ? contents.size() + 1 : line_end + 1;

			auto line = trim_line(raw_line);
			if (line.empty() or line.front() == '#') continue;
			if (line.starts_with("export ")) line = trim_line(line.substr(7));

			const auto equals = line.find('=');
			if (equals == std::string_view::npos) continue;
			const auto name = trim_line(line.substr(0, equals));
			if (name != "BTOP_SERVICE_API_KEY") continue;
			if (api_key.has_value()) {
				throw std::runtime_error(".env contains duplicate BTOP_SERVICE_API_KEY entries (line "
					+ std::to_string(line_number) + ")");
			}

			auto value = trim_line(line.substr(equals + 1));
			if (value.empty()) {
				throw std::runtime_error(".env BTOP_SERVICE_API_KEY is empty (line "
					+ std::to_string(line_number) + ")");
			}
			const bool starts_quoted = value.front() == '"' or value.front() == '\'';
			const bool ends_quoted = value.back() == '"' or value.back() == '\'';
			if (starts_quoted or ends_quoted) {
				if (value.size() < 2 or value.front() != value.back()) {
					throw std::runtime_error(".env BTOP_SERVICE_API_KEY has mismatched quotes (line "
						+ std::to_string(line_number) + ")");
				}
				value = value.substr(1, value.size() - 2);
				if (value.empty()) {
					throw std::runtime_error(".env BTOP_SERVICE_API_KEY is empty (line "
						+ std::to_string(line_number) + ")");
				}
			}
			api_key = std::string(value);
		}
		return api_key;
	}
	auto load_dotenv_api_key(const std::filesystem::path& path) -> std::optional<std::string> {
		std::ifstream file(path, std::ios::binary);
		if (not file) throw std::runtime_error("Could not open .env: " + path.string());
		const std::string contents { std::istreambuf_iterator<char> { file }, {} };
		if (contents.size() > 64 * 1024) throw std::runtime_error(".env is too large: " + path.string());
		return parse_dotenv_api_key(contents);
	}

}
