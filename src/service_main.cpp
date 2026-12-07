// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <cstdint>
#include <csignal>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "btop_shared.hpp"
#include "service_http.hpp"
#include "service_metrics.hpp"
#include "service_security.hpp"

namespace {
	std::atomic<bool> stopping { false };

	void request_stop(int) {
		stopping = true;
	}

	struct Options {
		std::string host = "127.0.0.1";
		std::uint16_t port = 8080;
		std::chrono::milliseconds interval { 2000 };
		std::string api_key;
		bool require_api_key = false;
		bool authentication_enabled = false;
		Service::CorsPolicy cors;
	};

	void print_help() {
		std::cout
			<< "Usage: btop_service [options]\n\n"
			<< "Read-only HTTP JSON resource monitoring service.\n\n"
			<< "Options:\n"
			<< "  --host <address>     Listen address (default: 127.0.0.1)\n"
			<< "  --port <port>        Listen port, 1-65535 (default: 8080)\n"
			<< "  --interval <ms>      Sampling interval, >= 100 (default: 2000)\n"
			<< "  --api-key <key>      Require this API key, at least 16 chars\n"
			<< "  --require-api-key    Require an API key even on loopback/private hosts\n"
			<< "  --cors <origin>      CORS: '*' (default), 'none', or one allowed origin\n"
			<< "  --help               Show this help\n"
			<< "  --version            Show version\n\n"
			<< "Endpoint authentication:\n"
			<< "  Wildcard/public listen addresses require an API key automatically.\n"
			<< "  Key precedence: --api-key, BTOP_SERVICE_API_KEY, then .env\n"
			<< "  beside the executable (BTOP_SERVICE_API_KEY=...).\n"
			<< "  Use Authorization: Bearer <key> or X-API-Key: <key>.\n\n"
			<< "Endpoints:\n"
			<< "  GET /health\n"
			<< "  GET /api/v1/metrics\n";
	}

	[[nodiscard]] auto parse_number(std::string_view value, int minimum, int maximum, std::string_view option) -> int {
		int number = 0;
		const auto* begin = value.data();
		const auto* end = value.data() + value.size();
		const auto result = std::from_chars(begin, end, number);
		if (result.ec != std::errc {} or result.ptr != end or number < minimum or number > maximum) {
			throw std::runtime_error("Invalid value for " + std::string(option) + ": " + std::string(value));
		}
		return number;
	}

	void load_api_key_from_executable_env(std::string& api_key) {
		std::error_code error;
		const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
		if (error) throw std::runtime_error("Could not locate the executable for .env lookup: " + error.message());

		const auto env_file = executable.parent_path() / ".env";
		if (not std::filesystem::exists(env_file, error)) {
			if (error) throw std::runtime_error("Could not inspect .env: " + error.message());
			return;
		}

		const auto file_key = Service::load_dotenv_api_key(env_file);
		if (not file_key.has_value()) return;
		api_key = *file_key;

		const auto permissions = std::filesystem::status(env_file, error).permissions();
		if (not error) {
			constexpr auto insecure = std::filesystem::perms::group_read
				| std::filesystem::perms::group_write
				| std::filesystem::perms::others_read
				| std::filesystem::perms::others_write;
			if ((permissions & insecure) != std::filesystem::perms::none) {
				std::cerr << "btop_service: warning: .env is readable by group or others; run chmod 600 "
					<< env_file.string() << '\n';
			}
		}
	}

	struct MetricsCache {
		std::mutex lock;
		std::string body;
		std::string error;
	};

	void update_cache(MetricsCache& cache) {
		try {
			auto body = Service::collect_metrics_json();
			std::lock_guard guard(cache.lock);
			cache.body = std::move(body);
			cache.error.clear();
		}
		catch (const std::exception& error) {
			std::lock_guard guard(cache.lock);
			cache.error = error.what();
		}
	}

#if defined(GPU_SUPPORT)
	struct GpuShutdownGuard {
		~GpuShutdownGuard() {
			Gpu::Nvml::shutdown();
			Gpu::Rsmi::shutdown();
			Gpu::Asysfs::shutdown();
		}
	};
#endif

	int run_service(const Options& options) {
		Shared::init();
#if defined(GPU_SUPPORT)
		GpuShutdownGuard gpu_guard;
#endif

		MetricsCache cache;
		update_cache(cache);
		if (not cache.error.empty()) throw std::runtime_error("Initial metrics collection failed: " + cache.error);

		std::condition_variable sampler_condition;
		std::mutex sampler_lock;
		std::jthread sampler([&](std::stop_token token) {
			while (not token.stop_requested()) {
				std::unique_lock wait_lock(sampler_lock);
				if (sampler_condition.wait_for(wait_lock, options.interval, [&] { return token.stop_requested(); })) break;
				wait_lock.unlock();
				update_cache(cache);
			}
		});

		const auto handler = [&cache, &options](const Service::HttpRequest& request) -> Service::HttpResponse {
			if (request.method == "OPTIONS") return {204, {}};
			if (options.authentication_enabled) {
				const auto provided_key = Service::extract_api_key(request);
				if (not provided_key.has_value() or not Service::secure_equals(*provided_key, options.api_key)) {
					return {401, R"({"error":"unauthorized"})"};
				}
			}
			if (request.method != "GET") return {405, R"({"error":"method not allowed"})"};
			const auto path = request.target.substr(0, request.target.find('?'));
			if (path == "/health") return {200, R"({"status":"ok"})"};
			if (path != "/api/v1/metrics") return {404, R"({"error":"not found"})"};

			std::lock_guard guard(cache.lock);
			if (not cache.error.empty()) return {503, "{\"error\":" + Service::json_string(cache.error) + "}"};
			return {200, cache.body};
		};

		if (options.cors.mode == Service::CorsMode::Wildcard and not options.authentication_enabled) {
			std::cerr << "btop_service: warning: wildcard CORS without an API key allows any web page "
				"to read this service; use --cors none or --cors <origin> to restrict access.\n";
		}
		const auto cors_description = options.cors.mode == Service::CorsMode::Disabled
			? std::string("disabled")
			: (options.cors.mode == Service::CorsMode::Wildcard ? std::string("*") : options.cors.origin);
		std::cout << "btop_service listening on " << options.host << ':' << options.port
			<< ", sampling every " << options.interval.count() << " ms"
			<< (options.authentication_enabled ? ", API key required" : ", no API key")
			<< ", CORS: " << cors_description << std::endl;
		Service::serve(options.host, options.port, stopping, options.cors, handler);

		sampler.request_stop();
		sampler_condition.notify_all();
		sampler.join();
		Runner::stopping = true;
		return 0;
	}
}

int main(int argc, char** argv) {
	Options options;
	try {
		for (int index = 1; index < argc; ++index) {
			const std::string_view argument(argv[index]);
			auto next_value = [&]() -> std::string_view {
				if (++index >= argc) throw std::runtime_error("Missing value for " + std::string(argument));
				return argv[index];
			};
			if (argument == "--help") {
				print_help();
				return 0;
			}
			if (argument == "--version") {
				std::cout << "btop_service " << Global::Version << '\n';
				return 0;
			}
			if (argument == "--host") {
				options.host = next_value();
				if (options.host.empty()) throw std::runtime_error("--host cannot be empty");
			}
			else if (argument == "--port") {
				options.port = static_cast<std::uint16_t>(parse_number(next_value(), 1, 65535, "--port"));
			}
			else if (argument == "--interval") {
				options.interval = std::chrono::milliseconds(parse_number(next_value(), 100, 86'400'000, "--interval"));
			}
			else if (argument == "--api-key") {
				options.api_key = next_value();
				if (options.api_key.empty()) throw std::runtime_error("--api-key cannot be empty");
			}
			else if (argument == "--require-api-key") {
				options.require_api_key = true;
			}
			else if (argument == "--cors") {
				options.cors = Service::parse_cors_policy(next_value());
			}
			else {
				throw std::runtime_error("Unknown option: " + std::string(argument));
			}
		}

		if (options.api_key.empty()) {
			if (const char* environment_key = std::getenv("BTOP_SERVICE_API_KEY");
				environment_key != nullptr and *environment_key != '\0') {
				options.api_key = environment_key;
			}
			else {
				load_api_key_from_executable_env(options.api_key);
			}
		}

		if (not options.api_key.empty()) {
			if (options.api_key.size() < 16) throw std::runtime_error("API key from --api-key, BTOP_SERVICE_API_KEY, or .env must contain at least 16 characters");
			if (std::any_of(options.api_key.begin(), options.api_key.end(), [](unsigned char character) {
				return character <= 0x20 or character == 0x7f;
			})) {
				throw std::runtime_error("API key must not contain whitespace or control characters");
			}
		}

		const bool host_requires_key = Service::host_requires_api_key(options.host);
		options.authentication_enabled = host_requires_key or options.require_api_key or not options.api_key.empty();
		if ((host_requires_key or options.require_api_key) and options.api_key.empty()) {
			throw std::runtime_error("API key required for listen address " + options.host
				+ "; set --api-key, BTOP_SERVICE_API_KEY, or .env beside the executable");
		}

		std::signal(SIGINT, request_stop);
		std::signal(SIGTERM, request_stop);
		return run_service(options);
	}
	catch (const std::exception& error) {
		std::cerr << "btop_service: " << error.what() << '\n';
		return 1;
	}
}