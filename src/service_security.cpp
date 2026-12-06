// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "service_security.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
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

	auto host_requires_api_key(std::string_view host) -> bool {
		return not is_local_or_private_host(host);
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
}