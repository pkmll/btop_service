// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace Service {
//* Version of the JSON contract shared by the Linux and Windows services.
inline constexpr std::string_view api_version = "1.0.0";

	//* Which process fields leave the machine
	struct MetricsOptions {
		enum class ProcessFields {
			minimal,   // pid, name, cpu, memory only
			standard,  // adds parent, threads, state and optionally command/user
			full       // everything the collector has
		};

		ProcessFields process_fields = ProcessFields::standard;
		bool hide_command_line = false;
		bool hide_process_user = false;
		//* 0 keeps every process
		std::size_t max_processes = 0;
		//* Skips the collector entirely; processes[] stays empty
		bool disable_processes = false;
	};

	struct MetricsSnapshot {
		std::string json;
		std::size_t process_count = 0;
		std::size_t gpu_count = 0;
	};

	[[nodiscard]] auto json_string(std::string_view value) -> std::string;

	//* Collect one full monitoring snapshot and serialise it as JSON
	[[nodiscard]] auto collect_metrics_json(const MetricsOptions& options) -> MetricsSnapshot;
}
