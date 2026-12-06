// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <optional>
#include <string_view>

#include "service_http.hpp"

namespace Service {
	[[nodiscard]] auto is_local_or_private_host(std::string_view host) -> bool;
	[[nodiscard]] auto host_requires_api_key(std::string_view host) -> bool;
	[[nodiscard]] auto extract_api_key(const HttpRequest& request) -> std::optional<std::string_view>;
	[[nodiscard]] auto secure_equals(std::string_view lhs, std::string_view rhs) -> bool;
}