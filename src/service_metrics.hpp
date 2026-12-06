// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <string_view>

namespace Service {
	[[nodiscard]] auto json_string(std::string_view value) -> std::string;
	[[nodiscard]] auto collect_metrics_json() -> std::string;
}
