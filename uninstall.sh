#!/bin/sh
# Copyright 2026 btop_service contributors
# SPDX-License-Identifier: Apache-2.0

set -eu

usage() {
    cat <<'EOF'
Usage: sudo sh ./uninstall.sh [options]

Stop and remove the btop_service systemd service and installed program files.
The .env file is preserved by default.

Options:
  --install-dir DIR    Program and configuration directory
                       (default: /opt/btop_service)
  --service-dir DIR    systemd unit directory
                       (default: /etc/systemd/system)
  --purge              Also remove .env and the now-empty install directory
  --dry-run            Print the plan without changing files
  --help, -h           Show this help
EOF
}

install_dir=/opt/btop_service
service_dir=/etc/systemd/system
purge=0
dry_run=0

while [ "$#" -gt 0 ]; do
    case "$1" in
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
        --purge) purge=1; shift ;;
        --dry-run) dry_run=1; shift ;;
        --help|-h) usage; exit 0 ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
    esac
done

case "$install_dir" in
    ''|/|*[!A-Za-z0-9/._-]*) printf 'Invalid install directory: %s\n' "$install_dir" >&2; exit 2 ;;
esac
case "$service_dir" in
    ''|/|*[!A-Za-z0-9/._-]*) printf 'Invalid service directory: %s\n' "$service_dir" >&2; exit 2 ;;
esac

unit_file="$service_dir/btop_service.service"
wanted_link="$service_dir/multi-user.target.wants/btop_service.service"

if [ "$dry_run" -eq 1 ]; then
    printf 'Would stop and disable: btop_service.service\n'
    printf 'Would remove service unit: %s\n' "$unit_file"
    printf 'Would remove installed files from: %s\n' "$install_dir"
    if [ "$purge" -eq 1 ]; then
        printf 'Would also remove: %s/.env\n' "$install_dir"
        printf 'Would remove the directory if empty.\n'
    else
        printf 'Would preserve: %s/.env\n' "$install_dir"
    fi
    exit 0
fi

if [ "$(id -u)" -ne 0 ]; then
    if [ "$service_dir" = "/etc/systemd/system" ] || [ -d /run/systemd/system ]; then
        printf 'Run this uninstaller as root (for example: sudo sh ./uninstall.sh).\n' >&2
        exit 1
    fi
fi

if command -v systemctl >/dev/null 2>&1 && [ -d /run/systemd/system ]; then
    systemctl disable --now btop_service.service >/dev/null 2>&1 || true
fi

rm -f "$unit_file"
rm -f "$wanted_link"

if command -v systemctl >/dev/null 2>&1 && [ -d /run/systemd/system ]; then
    systemctl daemon-reload
fi

for installed_file in \
    btop_service \
    generate-env.sh \
    uninstall.sh \
    .env.example \
    LICENSE \
    NOTICE \
    README.md \
    README.en.md \
    THIRD_PARTY_NOTICES.md
do
    rm -f "$install_dir/$installed_file"
done

if [ "$purge" -eq 1 ]; then
    rm -f "$install_dir/.env"
    printf 'Removed API key configuration: %s/.env\n' "$install_dir"
else
    printf 'Preserved API key configuration: %s/.env\n' "$install_dir"
    printf 'Use --purge to remove it during uninstall.\n'
fi

rmdir "$install_dir" >/dev/null 2>&1 || true

printf 'Removed btop_service.service and installed program files.\n'
if [ -d "$install_dir" ]; then
    printf 'Directory retained because it is non-empty: %s\n' "$install_dir"
fi