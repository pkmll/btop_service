// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "service_metrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iterator>
#include <string>
#include <string_view>

#include <fmt/format.h>

#include "btop_shared.hpp"
#include "btop_tools.hpp"

namespace Service {
	namespace {
		template <typename T>
		[[nodiscard]] auto latest(const std::deque<T>& values) -> T {
			return values.empty() ? T {} : values.back();
		}

		void append_double(std::string& output, double value) {
			if (not std::isfinite(value)) {
				output += "null";
				return;
			}
			fmt::format_to(std::back_inserter(output), "{:.3f}", value);
		}

#if defined(GPU_SUPPORT)
		[[nodiscard]] auto gpu_vendor(std::string_view name) -> std::string {
			const auto has = [name](std::string_view needle) {
				return name.find(needle) != std::string_view::npos;
			};
			if (has("NVIDIA") or has("Nvidia")) return "NVIDIA";
			if (has("AMD") or has("Radeon")) return "AMD";
			if (has("Intel")) return "Intel";
			if (has("Apple")) return "Apple";
			return "Unknown";
		}
#endif
	}

	auto json_string(std::string_view value) -> std::string {
		std::string output;
		output.reserve(value.size() + 2);
		output.push_back('"');
		for (std::size_t index = 0; index < value.size(); ++index) {
			const auto character = static_cast<unsigned char>(value.at(index));
			if (character < 0x80) {
				switch (character) {
				case '"': output += "\\\""; break;
				case '\\': output += "\\\\"; break;
				case '\b': output += "\\b"; break;
				case '\f': output += "\\f"; break;
				case '\n': output += "\\n"; break;
				case '\r': output += "\\r"; break;
				case '\t': output += "\\t"; break;
				default:
					if (character < 0x20) {
						fmt::format_to(std::back_inserter(output), "\\u{:04x}", character);
					}
					else output.push_back(static_cast<char>(character));
				}
				continue;
			}

			std::size_t sequence_length = 0;
			if (character >= 0xC2 and character <= 0xDF) sequence_length = 2;
			else if (character >= 0xE0 and character <= 0xEF) sequence_length = 3;
			else if (character >= 0xF0 and character <= 0xF4) sequence_length = 4;

			bool valid = sequence_length != 0 and index + sequence_length <= value.size();
			for (std::size_t offset = 1; valid and offset < sequence_length; ++offset) {
				valid = (static_cast<unsigned char>(value.at(index + offset)) & 0xC0) == 0x80;
			}
			if (valid and sequence_length == 3) {
				const auto second = static_cast<unsigned char>(value.at(index + 1));
				valid = not (character == 0xE0 and second < 0xA0)
				and not (character == 0xED and second > 0x9F);
			}
			if (valid and sequence_length == 4) {
				const auto second = static_cast<unsigned char>(value.at(index + 1));
				valid = not (character == 0xF0 and second < 0x90)
				and not (character == 0xF4 and second > 0x8F);
			}

			if (valid) {
				output.append(value.substr(index, sequence_length));
				index += sequence_length - 1;
			}
			else output += "\xEF\xBF\xBD";
		}
		output.push_back('"');
		return output;
	}

	auto collect_metrics_json(const MetricsOptions& options) -> MetricsSnapshot {
		const auto& cpu = Cpu::collect();
#if defined(GPU_SUPPORT)
		const auto& gpus = Gpu::collect();
#endif
		const auto& mem = Mem::collect();
		Net::collect();
		//* Skipping the collector entirely is the cheapest way to hide process data
		static const std::vector<Proc::proc_info> no_processes;
		const auto& processes = options.disable_processes ? no_processes : Proc::collect();

		std::string json;
		json.reserve(64 * 1024);
		json += "{\"api_version\":";
		json += json_string(api_version);
		json += ",\"timestamp_ms\":";
		json += std::to_string(Tools::time_ms());
		json += ",\"uptime_seconds\":";
		append_double(json, Tools::system_uptime());

		json += ",\"cpu\":{\"name\":";
		json += json_string(Cpu::cpuName);
		json += ",\"usage_percent\":";
		json += std::to_string(latest(cpu.cpu_percent.at("total")));
		json += ",\"cores\":[";
		for (std::size_t index = 0; index < cpu.core_percent.size(); ++index) {
			if (index != 0) json.push_back(',');
			json += std::to_string(latest(cpu.core_percent.at(index)));
		}
		json += "],\"load_average\":[";
		for (std::size_t index = 0; index < cpu.load_avg.size(); ++index) {
			if (index != 0) json.push_back(',');
			append_double(json, cpu.load_avg.at(index));
		}
		json += "],\"frequency\":";
		json += json_string(Cpu::cpuHz);
		json += ",\"temperature_celsius\":";
		if (not cpu.temp.empty() and not cpu.temp.front().empty()) {
			json += std::to_string(cpu.temp.front().back());
		}
		else json += "null";
		json += ",\"power_watts\":";
		if (Cpu::supports_watts and cpu.usage_watts >= 0) append_double(json, cpu.usage_watts);
		else json += "null";
		json.push_back('}');

		json += ",\"memory\":{\"total_bytes\":";
		json += std::to_string(Mem::get_totalMem());
		for (const auto* name : {"used", "available", "cached", "free"}) {
			json += ",\"";
			json += name;
			json += "_bytes\":";
			json += std::to_string(mem.stats.at(name));
		}
		json += ",\"usage_percent\":";
		json += std::to_string(latest(mem.percent.at("used")));
		for (const auto* name : {"swap_total", "swap_used", "swap_free"}) {
			json += ",\"";
			json += name;
			json += "_bytes\":";
			json += std::to_string(mem.stats.at(name));
		}
		json.push_back('}');

		json += ",\"disks\":[";
		bool first_disk = true;
		for (const auto& [mountpoint, disk] : mem.disks) {
			if (not first_disk) json.push_back(',');
			first_disk = false;
			json += "{\"mountpoint\":";
			json += json_string(mountpoint);
			json += ",\"device\":";
			json += json_string(disk.dev.string());
			json += ",\"filesystem\":";
			json += json_string(disk.fstype);
			json += ",\"total_bytes\":" + std::to_string(disk.total);
			json += ",\"used_bytes\":" + std::to_string(disk.used);
			json += ",\"free_bytes\":" + std::to_string(disk.free);
			json += ",\"usage_percent\":" + std::to_string(disk.used_percent);
			json.push_back('}');
		}
		json.push_back(']');

		json += ",\"network\":[";
		bool first_interface = true;
		for (const auto& interface_name : Net::interfaces) {
			const auto interface = Net::current_net.find(interface_name);
			if (interface == Net::current_net.end()) continue;
			if (not first_interface) json.push_back(',');
			first_interface = false;
			const auto& network = interface->second;
			json += "{\"interface\":";
			json += json_string(interface_name);
			json += ",\"ipv4\":";
			json += json_string(network.ipv4);
			json += ",\"ipv6\":";
			json += json_string(network.ipv6);
			json += ",\"connected\":";
			json += network.connected ? "true" : "false";
			json += ",\"download_bytes_per_second\":";
			json += std::to_string(network.stat.at("download").speed);
			json += ",\"upload_bytes_per_second\":";
			json += std::to_string(network.stat.at("upload").speed);
			json += ",\"download_total_bytes\":";
			json += std::to_string(network.stat.at("download").total);
			json += ",\"upload_total_bytes\":";
			json += std::to_string(network.stat.at("upload").total);
			json.push_back('}');
		}
		json.push_back(']');

		json += ",\"processes\":[";
		const auto process_limit = options.max_processes == 0
		? processes.size() : std::min(processes.size(), options.max_processes);
		const bool detailed = options.process_fields != MetricsOptions::ProcessFields::minimal;
		const bool full = options.process_fields == MetricsOptions::ProcessFields::full;
		const bool emit_command = detailed and not options.hide_command_line;
		const bool emit_user = detailed and not options.hide_process_user;

		for (std::size_t index = 0; index < process_limit; ++index) {
			if (index != 0) json.push_back(',');
			const auto& process = processes.at(index);
			json += "{\"pid\":" + std::to_string(process.pid);
			if (detailed) json += ",\"parent_pid\":" + std::to_string(process.ppid);
			json += ",\"name\":";
			json += json_string(process.name);
			if (emit_command) {
				json += ",\"command\":";
				json += json_string(process.cmd);
			}
			if (emit_user) {
				json += ",\"user\":";
				json += json_string(process.user);
			}
			if (detailed) {
				json += ",\"state\":";
				if (process.state != '0' and process.state != '\0') json += json_string(std::string(1, process.state));
				else json += "null";
			}
			json += ",\"cpu_percent\":";
			append_double(json, process.cpu_p);
			if (detailed) {
				json += ",\"cpu_cumulative_percent\":";
				append_double(json, process.cpu_c);
			}
			json += ",\"memory_bytes\":" + std::to_string(process.mem);
			if (detailed) {
				json += ",\"threads\":" + std::to_string(process.threads);
				if (full) json += ",\"nice\":" + std::to_string(process.p_nice);
			}
			json.push_back('}');
		}
		json.push_back(']');

		json += ",\"gpus\":[";
#if defined(GPU_SUPPORT)
		for (std::size_t index = 0; index < gpus.size(); ++index) {
			if (index != 0) json.push_back(',');
			const auto& gpu = gpus.at(index);
			const auto name = index < Gpu::gpu_names.size() ? Gpu::gpu_names.at(index) : std::string {};
			json += "{\"index\":" + std::to_string(index);
			json += ",\"name\":" + json_string(name);
			json += ",\"vendor\":" + json_string(gpu_vendor(name));
			json += ",\"vendor_id\":null";
			json += ",\"device_id\":null";
			json += ",\"utilization_percent\":";
			if (gpu.supported_functions.gpu_utilization) {
				json += std::to_string(latest(gpu.gpu_percent.at("gpu-totals")));
			}
			else json += "null";
			json += ",\"memory_total_bytes\":";
			if (gpu.supported_functions.mem_total) json += std::to_string(gpu.mem_total);
			else json += "null";
			json += ",\"shared_memory_bytes\":null";
			json += ",\"memory_used_bytes\":";
			if (gpu.supported_functions.mem_used) json += std::to_string(gpu.mem_used);
			else json += "null";
			json += ",\"memory_utilization_percent\":";
			if (gpu.supported_functions.mem_utilization) json += std::to_string(latest(gpu.mem_utilization_percent));
			else json += "null";
			json += ",\"temperature_celsius\":";
			if (gpu.supported_functions.temp_info) json += std::to_string(latest(gpu.temp));
			else json += "null";
			json += ",\"power_watts\":";
			if (gpu.supported_functions.pwr_usage) append_double(json, static_cast<double>(gpu.pwr_usage) / 1000.0);
			else json += "null";
			json += ",\"clock_mhz\":";
			if (gpu.supported_functions.gpu_clock) json += std::to_string(gpu.gpu_clock_speed);
			else json += "null";
			json += ",\"memory_clock_mhz\":";
			if (gpu.supported_functions.mem_clock) json += std::to_string(gpu.mem_clock_speed);
			else json += "null";
			json.push_back('}');
		}
#endif
		json.push_back(']');
		json.push_back('}');

		MetricsSnapshot snapshot;
		snapshot.json = std::move(json);
		snapshot.process_count = process_limit;
#if defined(GPU_SUPPORT)
		snapshot.gpu_count = gpus.size();
#endif
		return snapshot;
	}
}
