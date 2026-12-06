// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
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

namespace {
	std::atomic<bool> stopping { false };

	void request_stop(int) {
		stopping = true;
	}

	struct Options {
		std::string host = "127.0.0.1";
		std::uint16_t port = 8080;
		std::chrono::milliseconds interval { 2000 };
	};

	void print_help() {
		std::cout
			<< "Usage: btop_service [options]\n\n"
			<< "Read-only HTTP JSON resource monitoring service.\n\n"
			<< "Options:\n"
			<< "  --host <address>     Listen address (default: 127.0.0.1)\n"
			<< "  --port <port>        Listen port, 1-65535 (default: 8080)\n"
			<< "  --interval <ms>      Sampling interval, >= 100 (default: 2000)\n"
			<< "  --help               Show this help\n"
			<< "  --version            Show version\n\n"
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

		const auto handler = [&cache](const Service::HttpRequest& request) -> Service::HttpResponse {
			if (request.method != "GET") return {405, R"({"error":"method not allowed"})"};
			const auto path = request.target.substr(0, request.target.find('?'));
			if (path == "/health") return {200, R"({"status":"ok"})"};
			if (path != "/api/v1/metrics") return {404, R"({"error":"not found"})"};

			std::lock_guard guard(cache.lock);
			if (not cache.error.empty()) return {503, "{\"error\":" + Service::json_string(cache.error) + "}"};
			return {200, cache.body};
		};

		std::cout << "btop_service listening on " << options.host << ':' << options.port
			<< ", sampling every " << options.interval.count() << " ms" << std::endl;
		Service::serve(options.host, options.port, stopping, handler);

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
			else {
				throw std::runtime_error("Unknown option: " + std::string(argument));
			}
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