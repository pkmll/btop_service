// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "btop_shared.hpp"
#include "btop_tools.hpp"
#include "service_http.hpp"
#include "service_metrics.hpp"
#include "service_security.hpp"

namespace {
	std::atomic<bool> stopping { false };
	std::atomic<bool> sampler_running { false };

	void request_stop(int) {
		stopping = true;
	}

	struct Options {
		std::string host = "127.0.0.1";
		std::uint16_t port = 8080;
		std::chrono::milliseconds interval { 2000 };
		std::vector<std::string> api_keys;
		bool require_api_key = false;
		bool allow_private_network = false;
		bool authentication_enabled = false;

		std::vector<std::string> allowed_origins { "*" };
		std::size_t max_connections = 16;
		int rate_limit_per_minute = 0;
		int auth_failure_threshold = 5;
		bool log_requests = false;

		Service::MetricsOptions metrics;
	};

	void print_help() {
		std::cout
		<< "Usage: btop_service [options]\n\n"
		<< "Read-only HTTP JSON resource monitoring service.\n"
		<< "Derived from btop.\n\n"
		<< "Options:\n"
		<< "  --host <address>        Listen address (default: 127.0.0.1)\n"
		<< "  --port <port>           Listen port, 1-65535 (default: 8080)\n"
		<< "  --interval <ms>         Sampling interval, >= 100 (default: 2000)\n"
		<< "  --api-key <key[,key]>   Require this key, at least 16 chars; comma separated\n"
		<< "                          keys allow rotation without a restart\n"
		<< "  --require-api-key       Require a key even on loopback\n"
		<< "  --allow-private-network Allow keyless access from private ranges\n"
		<< "  --cors <origins>        Allowed origins, comma separated, \"*\" for any\n"
		<< "                          (default: *), or \"none\" to disable CORS\n"
		<< "  --max-connections <n>   Concurrent connections, excess gets 503 (default: 16)\n"
		<< "  --rate-limit-per-minute <n>  Requests per client per minute, 0 off (default: 0)\n"
		<< "  --auth-failure-threshold <n> Failed auth before a 60s lockout, 0 off (default: 5)\n"
		<< "  --log-requests          Write one access log line per request\n"
		<< "  --process-fields <level>  minimal | standard | full (default: standard)\n"
		<< "  --hide-command-line     Omit processes[].command\n"
		<< "  --hide-process-user     Omit processes[].user\n"
		<< "  --max-processes <n>     Return at most n processes, 0 for all (default: 0)\n"
		<< "  --disable-processes     Skip process collection entirely\n"
		<< "  --help                  Show this help\n"
		<< "  --version               Show version\n\n"
		<< "Authentication:\n"
		<< "  Loopback needs no key by default. Public and wildcard addresses always do.\n"
		<< "  Private ranges need one unless --allow-private-network is given.\n"
		<< "  Key precedence: --api-key, BTOP_SERVICE_API_KEY, then .env beside the exe.\n"
		<< "  Send it as Authorization: Bearer <key> or X-API-Key: <key>.\n\n"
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

	[[nodiscard]] auto split_list(const std::string& value) -> std::vector<std::string> {
		std::vector<std::string> parts;
		std::size_t start = 0;
		while (start <= value.size()) {
			const auto comma = value.find(',', start);
			const auto part = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
			const auto first = part.find_first_not_of(" \t");
			const auto last = part.find_last_not_of(" \t");
			if (first != std::string::npos) parts.push_back(part.substr(first, last - first + 1));
			if (comma == std::string::npos) break;
			start = comma + 1;
		}
		return parts;
	}

	void load_api_key_from_executable_env(std::vector<std::string>& keys) {
		std::error_code error;
		const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
		if (error) throw std::runtime_error("Could not locate the executable for .env lookup: " + error.message());

		const auto env_file = executable.parent_path() / ".env";
		if (not std::filesystem::exists(env_file, error)) {
			if (error) throw std::runtime_error("Could not inspect .env: " + error.message());
			return;
		}

		const auto file_key = Service::load_dotenv_api_key(env_file);
		if (not file_key.has_value())
			throw std::runtime_error(".env exists but does not contain BTOP_SERVICE_API_KEY: " + env_file.string());
		keys = split_list(*file_key);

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
		long long sampled_at_ms = 0;
		long long sample_duration_ms = 0;
		std::size_t process_count = 0;
		std::size_t gpu_count = 0;
	};

	void update_cache(MetricsCache& cache, const Service::MetricsOptions& metrics) {
		const auto started = std::chrono::steady_clock::now();
		try {
			auto snapshot = Service::collect_metrics_json(metrics);
			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - started).count();
			std::lock_guard guard(cache.lock);
			cache.body = std::move(snapshot.json);
			cache.error.clear();
			cache.sample_duration_ms = elapsed;
			cache.sampled_at_ms = static_cast<long long>(Tools::time_ms());
			cache.process_count = snapshot.process_count;
			cache.gpu_count = snapshot.gpu_count;
		}
		catch (const std::exception& error) {
			std::cerr << "Metrics collection failed: " << error.what() << '\n';
			std::lock_guard guard(cache.lock);
			cache.error = error.what();
			cache.sampled_at_ms = static_cast<long long>(Tools::time_ms());
		}
	}

	[[nodiscard]] auto health_body(MetricsCache& cache, bool processes_enabled) -> std::string {
		std::lock_guard guard(cache.lock);
		const auto now = static_cast<long long>(Tools::time_ms());
		const auto age = cache.sampled_at_ms == 0 ? -1 : now - cache.sampled_at_ms;
		std::string body = "{\"api_version\":" + Service::json_string(Service::api_version)
			+ ",\"status\":\"";
		body += cache.error.empty() ? "ok" : "degraded";
		body += "\",\"sampler\":\"";
		body += sampler_running.load() ? "running" : "stopped";
		body += "\",\"last_sample_age_ms\":";
		body += age < 0 ? "null" : std::to_string(age);
		body += ",\"last_sample_duration_ms\":" + std::to_string(cache.sample_duration_ms);
		body += ",\"processes\":" + std::to_string(cache.process_count);
		body += ",\"gpus\":" + std::to_string(cache.gpu_count);
		body += ",\"processes_enabled\":";
		body += processes_enabled ? "true" : "false";
		if (not cache.error.empty()) body += ",\"error\":\"metrics collection failed\"";
		body += "}";
		return body;
	}

	auto make_http_options(const Options& options) -> Service::HttpOptions {
		Service::HttpOptions http;
		http.allowed_origins = options.allowed_origins;
		http.max_connections = options.max_connections;
		http.rate_limit_per_minute = options.rate_limit_per_minute;
		http.auth_failure_threshold = options.auth_failure_threshold;
		http.log_requests = options.log_requests;
		return http;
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

	auto run_service(const Options& options) -> int {
		Shared::init();
#if defined(GPU_SUPPORT)
		GpuShutdownGuard gpu_guard;
#endif

		MetricsCache cache;
		update_cache(cache, options.metrics);
		{
			std::lock_guard guard(cache.lock);
			if (not cache.error.empty())
				throw std::runtime_error("Initial metrics collection failed: " + cache.error);
		}

		sampler_running = true;
		std::condition_variable sampler_condition;
		std::mutex sampler_lock;
		std::jthread sampler([&](std::stop_token token) {
			while (not token.stop_requested()) {
				std::unique_lock wait_lock(sampler_lock);
				if (sampler_condition.wait_for(wait_lock, options.interval, [&] { return token.stop_requested(); }))
					break;
				wait_lock.unlock();
				update_cache(cache, options.metrics);
			}
		});

		const auto handler = [&cache, &options](const Service::HttpRequest& request) -> Service::HttpResponse {
			if (options.authentication_enabled) {
				const auto provided_key = Service::extract_api_key(request);
				bool accepted = false;
				if (provided_key.has_value()) {
					for (const auto& key : options.api_keys) {
						if (Service::secure_equals(*provided_key, key)) {
							accepted = true;
							break;
						}
					}
				}
				if (not accepted) return {401, R"({"error":"unauthorized"})", {}};
			}
			if (request.method != "GET") return {405, R"({"error":"method not allowed"})", {}};
			const auto path = request.target.substr(0, request.target.find('?'));

			if (path == "/health") {
				const auto body = health_body(cache, not options.metrics.disable_processes);
				const bool degraded = body.find("\"degraded\"") != std::string::npos;
				return {degraded ? 503 : 200, body, {}};
			}
			if (path != "/api/v1/metrics") return {404, R"({"error":"not found"})", {}};

			std::lock_guard guard(cache.lock);
			if (not cache.error.empty())
				return {503, R"({"error":"metrics collection failed"})", {}};
			return {200, cache.body, {}};
		};

		const auto http_options = make_http_options(options);
		std::cout << "btop_service listening on " << options.host << ':' << options.port
			<< ", sampling every " << options.interval.count() << " ms"
			<< (options.authentication_enabled
				? ", API key required (" + std::to_string(options.api_keys.size()) + " key(s))"
				: ", no API key");
		if (options.allowed_origins.empty()) std::cout << ", CORS disabled";
		else if (options.allowed_origins.front() == "*") std::cout << ", CORS any origin";
		else std::cout << ", CORS " << options.allowed_origins.size() << " origin(s)";
		if (options.rate_limit_per_minute > 0)
			std::cout << ", rate limit " << options.rate_limit_per_minute << "/min";
		std::cout << std::endl;

		if (not options.authentication_enabled and not Service::is_loopback_host(options.host)) {
			std::cerr << "btop_service: warning: listening on " << options.host
				<< " without an API key; anyone able to reach this port can read host details\n";
		}
		if (not options.allowed_origins.empty() and options.allowed_origins.front() == "*"
			and not options.authentication_enabled) {
			std::cerr << "btop_service: warning: wildcard CORS without an API key allows any web page "
				<< "to read this service; use --cors none or --cors <origin> to restrict access.\n";
		}

		Service::serve(options.host, options.port, stopping, handler, http_options);

		sampler.request_stop();
		sampler_condition.notify_all();
		sampler.join();
		sampler_running = false;
		Runner::stopping = true;
		Global::quitting = true;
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
			if (argument == "--help" or argument == "-h") {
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
				options.interval = std::chrono::milliseconds(parse_number(next_value(), 100, 86400000, "--interval"));
			}
			else if (argument == "--api-key") {
				options.api_keys = split_list(std::string(next_value()));
			}
			else if (argument == "--require-api-key") {
				options.require_api_key = true;
			}
			else if (argument == "--allow-private-network") {
				options.allow_private_network = true;
			}
			else if (argument == "--cors") {
				const std::string value(next_value());
				options.allowed_origins = (value == "none") ? std::vector<std::string> {} : split_list(value);
				if (value != "none" and options.allowed_origins.empty())
					throw std::runtime_error("--cors needs at least one origin, \"*\" or \"none\"");
				if (not Service::validate_cors_origins(options.allowed_origins))
					throw std::runtime_error("--cors must contain only \"*\" or comma-separated http(s) origins without paths, queries, fragments, userinfo or control characters");
			}
			else if (argument == "--max-connections") {
				options.max_connections = static_cast<std::size_t>(parse_number(next_value(), 1, 1024, "--max-connections"));
			}
			else if (argument == "--rate-limit-per-minute") {
				options.rate_limit_per_minute = parse_number(next_value(), 0, 1000000, "--rate-limit-per-minute");
			}
			else if (argument == "--auth-failure-threshold") {
				options.auth_failure_threshold = parse_number(next_value(), 0, 1000, "--auth-failure-threshold");
			}
			else if (argument == "--log-requests") {
				options.log_requests = true;
			}
			else if (argument == "--process-fields") {
				const std::string value(next_value());
				if (value == "minimal") options.metrics.process_fields = Service::MetricsOptions::ProcessFields::minimal;
				else if (value == "standard") options.metrics.process_fields = Service::MetricsOptions::ProcessFields::standard;
				else if (value == "full") options.metrics.process_fields = Service::MetricsOptions::ProcessFields::full;
				else throw std::runtime_error("--process-fields must be minimal, standard or full");
			}
			else if (argument == "--hide-command-line") {
				options.metrics.hide_command_line = true;
			}
			else if (argument == "--hide-process-user") {
				options.metrics.hide_process_user = true;
			}
			else if (argument == "--max-processes") {
				options.metrics.max_processes = static_cast<std::size_t>(parse_number(next_value(), 0, 1000000, "--max-processes"));
			}
			else if (argument == "--disable-processes") {
				options.metrics.disable_processes = true;
			}
			else {
				throw std::runtime_error("Unknown option: " + std::string(argument));
			}
		}

		if (options.api_keys.empty()) {
			if (const char* environment_key = std::getenv("BTOP_SERVICE_API_KEY");
			environment_key != nullptr and *environment_key != '\0') {
				options.api_keys = split_list(environment_key);
			}
			else {
				load_api_key_from_executable_env(options.api_keys);
			}
		}

		for (const auto& key : options.api_keys) {
			if (key.size() < 16)
				throw std::runtime_error("API key from --api-key, BTOP_SERVICE_API_KEY, or .env must contain at least 16 characters");
			if (std::any_of(key.begin(), key.end(), [](unsigned char character) {
				return character <= 0x20 or character == 0x7f;
			})) {
				throw std::runtime_error("API key must not contain whitespace or control characters");
			}
		}

		const bool loopback = Service::is_loopback_host(options.host);
		const bool private_range = not loopback and Service::is_local_or_private_host(options.host);
		bool key_required = Service::key_required_for_host(options.host, options.allow_private_network);
		if (options.require_api_key) key_required = true;

		options.authentication_enabled = key_required or not options.api_keys.empty();
		if (key_required and options.api_keys.empty()) {
			throw std::runtime_error("API key required for listen address " + options.host
				+ (private_range ? " (use --allow-private-network to allow keyless access from private ranges)" : "")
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
