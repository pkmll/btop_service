#!/bin/sh
# Copyright 2026 btop_service contributors
# SPDX-License-Identifier: Apache-2.0

set -eu

usage() {
    cat <<'EOF'
Usage: sudo sh ./install.sh [options]

Install btop_service and a systemd service.

Options:
  --host ADDRESS       Listen address (default: 0.0.0.0)
  --port PORT          Listen port (default: 8080)
  --interval MS        Sampling interval in milliseconds (default: 2000)
  --cors ORIGINS       CORS: '*' (default), 'none', or a comma-separated allowlist
  --allow-private-network  Allow keyless access from private ranges
  --max-connections N  Concurrent connection limit (default: 16)
  --rate-limit-per-minute N  Per-client request limit, 0 disables (default: 0)
  --auth-failure-threshold N Failed auth lockout threshold, 0 disables (default: 5)
  --log-requests       Write one access log line per request
  --process-fields LEVEL  minimal | standard | full (default: standard)
  --hide-command-line  Omit processes[].command
  --hide-process-user  Omit processes[].user
  --max-processes N    Return at most N processes, 0 for all (default: 0)
  --disable-processes  Skip process collection
  --install-dir DIR    Program and configuration directory
                       (default: /opt/btop_service)
  --service-dir DIR    systemd unit directory
                       (default: /etc/systemd/system)
  --no-key             Do not create .env. Use only for loopback or explicitly allowed private hosts.
  --no-start           Install the unit without enabling or starting it.
  --dry-run            Print the planned installation without changing files.
  --help, -h           Show this help.

An existing install-dir/.env is never overwritten.
EOF
}

host=0.0.0.0
port=8080
interval=2000
cors='*'
install_dir=/opt/btop_service
service_dir=/etc/systemd/system
generate_key=1
start_service=1
dry_run=0
allow_private_network=0
max_connections=16
rate_limit_per_minute=0
auth_failure_threshold=5
log_requests=0
process_fields=standard
hide_command_line=0
hide_process_user=0
max_processes=0
disable_processes=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --host)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            host=$2
            shift 2
            ;;
        --port)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            port=$2
            shift 2
            ;;
        --interval)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            interval=$2
            shift 2
            ;;
        --cors)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            cors=$2
            shift 2
            ;;
        --install-dir)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            install_dir=$2
            shift 2
            ;;
        --service-dir)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            service_dir=$2
            shift 2
            ;;
        --allow-private-network) allow_private_network=1; shift ;;
        --max-connections)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            max_connections=$2
            shift 2
            ;;
        --rate-limit-per-minute)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            rate_limit_per_minute=$2
            shift 2
            ;;
        --auth-failure-threshold)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            auth_failure_threshold=$2
            shift 2
            ;;
        --log-requests) log_requests=1; shift ;;
        --process-fields)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            process_fields=$2
            shift 2
            ;;
        --hide-command-line) hide_command_line=1; shift ;;
        --hide-process-user) hide_process_user=1; shift ;;
        --max-processes)
            [ "$#" -ge 2 ] || { printf '%s requires a value\n' "$1" >&2; exit 2; }
            max_processes=$2
            shift 2
            ;;
        --disable-processes) disable_processes=1; shift ;;
        --no-key) generate_key=0; shift ;;
        --no-start) start_service=0; shift ;;
        --dry-run) dry_run=1; shift ;;
        --help|-h) usage; exit 0 ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$host" in
    ''|*[!A-Za-z0-9:._-]*) printf 'Invalid listen address: %s\n' "$host" >&2; exit 2 ;;
esac
case "$port" in
    ''|*[!0-9]*) printf 'Invalid port: %s\n' "$port" >&2; exit 2 ;;
esac
if [ "$port" -lt 1 ] || [ "$port" -gt 65535 ]; then
    printf 'Port must be between 1 and 65535.\n' >&2
    exit 2
fi
case "$interval" in
    ''|*[!0-9]*) printf 'Invalid sampling interval: %s\n' "$interval" >&2; exit 2 ;;
esac
if [ "$interval" -lt 100 ] || [ "$interval" -gt 86400000 ]; then
    printf 'Sampling interval must be between 100 and 86400000 ms.\n' >&2
    exit 2
fi
case "$cors" in
    \*|none) ;;
    *)
        old_ifs=$IFS
        IFS=,
        for cors_origin in $cors; do
            case "$cors_origin" in
                http://*|https://*) ;;
                *)
                    IFS=$old_ifs
                    printf "CORS must be '*', 'none', or a comma-separated list of http(s) origins: %s\n" "$cors" >&2
                    exit 2
                    ;;
            esac
            case "$cors_origin" in
                *[[:space:]]*)
                    IFS=$old_ifs
                    printf 'CORS origin must not contain whitespace: %s\n' "$cors_origin" >&2
                    exit 2
                    ;;
            esac
            cors_authority=${cors_origin#*://}
            case "$cors_authority" in
                ''|*/*|*'?'*|*'#'*|*'@'*)
                    IFS=$old_ifs
                    printf 'CORS origin must not contain a path, query, fragment, or userinfo: %s\n' "$cors_origin" >&2
                    exit 2
                    ;;
            esac
        done
        IFS=$old_ifs
        ;;
esac
case "$install_dir" in
    ''|/|*[!A-Za-z0-9/._-]*) printf 'Invalid install directory: %s\n' "$install_dir" >&2; exit 2 ;;
esac
case "$service_dir" in
    ''|/|*[!A-Za-z0-9/._-]*) printf 'Invalid service directory: %s\n' "$service_dir" >&2; exit 2 ;;
esac

for number_name in max_connections rate_limit_per_minute auth_failure_threshold max_processes; do
    eval "number_value=\$$number_name"
    case "$number_value" in
        ''|*[!0-9]*) printf 'Invalid numeric value for %s: %s\n' "$number_name" "$number_value" >&2; exit 2 ;;
    esac
done
if [ "$max_connections" -lt 1 ] || [ "$max_connections" -gt 1024 ]; then
    printf 'max_connections must be between 1 and 1024.\n' >&2
    exit 2
fi
if [ "$max_processes" -gt 1000000 ]; then
    printf 'max_processes must be between 0 and 1000000.\n' >&2
    exit 2
fi
if [ "$rate_limit_per_minute" -gt 1000000 ]; then
    printf 'rate_limit_per_minute must be between 0 and 1000000.\n' >&2
    exit 2
fi
if [ "$auth_failure_threshold" -gt 1000 ]; then
    printf 'auth_failure_threshold must be between 0 and 1000.\n' >&2
    exit 2
fi
case "$process_fields" in
    minimal|standard|full) ;;
    *) printf 'process_fields must be minimal, standard, or full.\n' >&2; exit 2 ;;
esac

if [ "$generate_key" -eq 0 ]; then
    case "$host" in
        0.0.0.0|::)
            printf 'API key is required for %s; remove --no-key.\n' "$host" >&2
            exit 2
            ;;
        127.*|localhost|::1)
            ;;
        *)
            if [ "$allow_private_network" -ne 1 ]; then
                printf 'Keyless access on %s requires --allow-private-network or remove --no-key.\n' "$host" >&2
                exit 2
            fi
            ;;
    esac
fi

service_args="--host $host --port $port --interval $interval --cors $cors --max-connections $max_connections --rate-limit-per-minute $rate_limit_per_minute --auth-failure-threshold $auth_failure_threshold --process-fields $process_fields --max-processes $max_processes"
if [ "$allow_private_network" -eq 1 ]; then service_args="$service_args --allow-private-network"; fi
if [ "$log_requests" -eq 1 ]; then service_args="$service_args --log-requests"; fi
if [ "$hide_command_line" -eq 1 ]; then service_args="$service_args --hide-command-line"; fi
if [ "$hide_process_user" -eq 1 ]; then service_args="$service_args --hide-process-user"; fi
if [ "$disable_processes" -eq 1 ]; then service_args="$service_args --disable-processes"; fi

case "$host" in
    127.*|localhost|::1) ;;
    *)
        printf 'WARNING: listening on %s with plaintext HTTP. Use a firewall and a TLS reverse proxy, or bind 127.0.0.1.\n' "$host" >&2
        ;;
esac

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -f "$script_dir/btop_service" ]; then
    source_binary="$script_dir/btop_service"
elif [ -f "$script_dir/build-release/btop_service" ]; then
    source_binary="$script_dir/build-release/btop_service"
elif [ -f "$script_dir/build/btop_service" ]; then
    source_binary="$script_dir/build/btop_service"
else
    printf 'Cannot find btop_service in %s, build-release/, or build/.\n' "$script_dir" >&2
    exit 1
fi

for required_file in uninstall.sh generate-env.sh .env.example LICENSE NOTICE README.md README.en.md THIRD_PARTY_NOTICES.md; do
    if [ ! -f "$script_dir/$required_file" ]; then
        printf 'Missing required file: %s\n' "$script_dir/$required_file" >&2
        exit 1
    fi
done

if [ "$dry_run" -eq 1 ]; then
    printf 'Would install: %s -> %s/btop_service\n' "$source_binary" "$install_dir"
    printf 'Listen address: %s:%s\n' "$host" "$port"
    printf 'Sampling interval: %s ms\n' "$interval"
    printf 'CORS: %s\n' "$cors"
    printf 'Run options: %s\n' "$service_args"
    printf 'Configuration: %s/.env\n' "$install_dir"
    printf 'Generate API key if missing: %s\n' "$([ "$generate_key" -eq 1 ] && printf yes || printf no)"
    printf 'Service unit: %s/btop_service.service\n' "$service_dir"
    printf 'Start service: %s\n' "$([ "$start_service" -eq 1 ] && printf yes || printf no)"
    exit 0
fi

if [ "$(id -u)" -ne 0 ]; then
    if [ "$start_service" -eq 1 ]; then
        printf 'Run this installer as root (for example: sudo sh ./install.sh).\n' >&2
        exit 1
    fi
    if [ "$service_dir" = "/etc/systemd/system" ]; then
        printf 'A custom --service-dir is required for a non-root test install.\n' >&2
        exit 1
    fi
fi

install -d -m 0755 "$install_dir"
install -m 0755 "$source_binary" "$install_dir/btop_service"
install -m 0755 "$script_dir/generate-env.sh" "$install_dir/generate-env.sh"
install -m 0755 "$script_dir/uninstall.sh" "$install_dir/uninstall.sh"
install -m 0644 "$script_dir/.env.example" "$install_dir/.env.example"
for document in LICENSE NOTICE README.md README.en.md THIRD_PARTY_NOTICES.md; do
    install -m 0644 "$script_dir/$document" "$install_dir/$document"
done

if ! binary_probe=$("$install_dir/btop_service" --version 2>&1); then
    printf 'The installed binary cannot run on this system:\n%s\n' "$binary_probe" >&2
    printf 'The prebuilt release is for Ubuntu 24.04 (glibc 2.38+).\n' >&2
    printf 'For Debian or other distributions, build from source and run this installer again.\n' >&2
    exit 1
fi

if [ -f "$install_dir/.env" ]; then
    printf 'Preserving existing %s/.env\n' "$install_dir"
elif [ "$generate_key" -eq 1 ]; then
    (cd "$install_dir" && ./generate-env.sh)
else
    printf 'No API key file created; the service will rely on its environment.\n'
fi

temporary_unit=$(mktemp)
trap 'rm -f "$temporary_unit"' EXIT
cat >"$temporary_unit" <<EOF
[Unit]
Description=btop_service HTTP resource monitor
Documentation=https://gitcode.com/pkmll/btop_service
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=root
Group=root
WorkingDirectory=$install_dir
ExecStart=$install_dir/btop_service $service_args
Restart=on-failure
RestartSec=3
TimeoutStopSec=10
UMask=0077
NoNewPrivileges=true
PrivateTmp=true
ProtectSystem=strict
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectControlGroups=true
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
RestrictSUIDSGID=true
LockPersonality=true
ReadWritePaths=$install_dir

[Install]
WantedBy=multi-user.target
EOF
install -d -m 0755 "$service_dir"
install -m 0644 "$temporary_unit" "$service_dir/btop_service.service"
trap - EXIT
rm -f "$temporary_unit"

printf 'Installed btop_service to %s\n' "$install_dir"
printf 'Installed service unit to %s/btop_service.service\n' "$service_dir"

if [ -f "$install_dir/.env" ]; then
    printf 'API key file: %s/.env\n' "$install_dir"
    printf 'Show the key with: sudo sed -n "s/^BTOP_SERVICE_API_KEY=//p" %s/.env\n' "$install_dir"
fi

if [ "$start_service" -eq 0 ]; then
    printf 'Service not started. Enable it later with: sudo systemctl enable --now btop_service.service\n'
elif command -v systemctl >/dev/null 2>&1 && [ -d /run/systemd/system ]; then
    systemctl daemon-reload
    systemctl enable btop_service.service
    if ! systemctl restart btop_service.service; then
        printf 'Service failed to start. Check: sudo journalctl -u btop_service.service -e\n' >&2
        exit 1
    fi
    sleep 1
    if ! systemctl is-active --quiet btop_service.service; then
        printf 'Service did not stay running. Check the output below.\n' >&2
        systemctl stop btop_service.service >/dev/null 2>&1 || true
        systemctl status btop_service.service --no-pager -l || true
        journalctl -u btop_service.service -n 30 --no-pager || true
        exit 1
    fi
    printf 'Service enabled and started.\n'
    printf 'Status: sudo systemctl status btop_service.service --no-pager\n'
else
    printf 'systemd is not running; the unit was installed but not started.\n'
    printf 'After systemd is available: sudo systemctl daemon-reload && sudo systemctl enable --now btop_service.service\n'
fi
