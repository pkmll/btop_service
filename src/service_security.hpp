// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "service_http.hpp"

namespace Service {
	[[nodiscard]] auto is_loopback_host(std::string_view host) -> bool;
	[[nodiscard]] auto is_local_or_private_host(std::string_view host) -> bool;
	//* Loopback stays keyless by default. Private ranges need an explicit opt-in
	//* to run without a key; wildcard/public hosts always require one.
	[[nodiscard]] auto key_required_for_host(std::string_view host, bool allow_private_network) -> bool;
	[[nodiscard]] auto validate_cors_origins(const std::vector<std::string>& origins) -> bool;
	[[nodiscard]] auto extract_api_key(const HttpRequest& request) -> std::optional<std::string_view>;
	[[nodiscard]] auto secure_equals(std::string_view lhs, std::string_view rhs) -> bool;
	[[nodiscard]] auto parse_dotenv_api_key(std::string_view contents) -> std::optional<std::string>;
	[[nodiscard]] auto load_dotenv_api_key(const std::filesystem::path& path) -> std::optional<std::string>;
}
