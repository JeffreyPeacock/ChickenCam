#!/usr/bin/env bash
#
# Build, flash and monitor the ChickenCam board. Do not run this as root:
# PlatformIO then leaves root-owned files that break the next build.

set -euo pipefail

# shellcheck source-path=SCRIPTDIR
# shellcheck source=lib/cam-common.sh
source "$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/lib/cam-common.sh"

[[ ${EUID} -ne 0 ]] || die 'do not run this as root'
command -v pio >/dev/null || die 'pio is not on PATH'
cd -- "${PROJECT_DIR}"

cmd_check() {
    local port mac holders rc=0
    section 'toolchain'
    ok "$(pio --version)"
    section 'board'
    port="$(resolve_port "${1:-}")"
    ok "port ${port}"
    if [[ ! -r ${port} || ! -w ${port} ]]; then
        die "CANNOT CHECK: $(id -un) cannot read and write ${port}"
    fi
    command -v lsof >/dev/null || die 'CANNOT CHECK: lsof is not installed'
    # lsof exits 1 when nothing holds the port. It writes errors to stderr.
    holders="$(lsof -t -- "$(readlink -f -- "${port}")")" || rc=$?
    if [[ -n ${holders} ]]; then
        die "port held by PID ${holders//$'\n'/ }"
    elif [[ ${rc} -gt 1 ]]; then
        die "CANNOT CHECK: lsof exited ${rc}"
    fi
    ok 'port is free'
    mac="$(read_mac "${port}")"
    if is_known_board "${mac}"; then
        ok "MAC ${mac}"
    else
        fail "MAC ${mac} is not a known ChickenCam board"
    fi
    [[ ${FAILURES} -eq 0 ]] || exit 1
}

cmd_upload() {
    local port
    port="$(resolve_port "${1:-}")"
    section "upload to ${port}"
    require_board "${port}"
    pio run -t upload --upload-port "${port}"
}

cmd_monitor() {
    local port
    port="$(resolve_port "${1:-}")"
    section "monitor ${port} at ${SERIAL_BAUD} (ctrl-c to exit)"
    pio device monitor --port "${port}" --baud "${SERIAL_BAUD}"
}

usage() {
    cat <<USAGE
Usage: $(basename -- "$0") [subcommand] [port]

  check [port]    toolchain, port access and board MAC (resets the board)
  ports           list attached CH340 devices by stable path
  build           pio run
  clean           pio run -t clean
  upload [port]   compare the MAC, then build and write the firmware
  monitor [port]  serial monitor at ${SERIAL_BAUD} baud
  flash [port]    upload, then monitor
  chip-id [port]  identify the chip with esptool (resets the board)

The port is found automatically when one CH340 is attached.
USAGE
}

case "${1:-check}" in
    check)   cmd_check "${2:-}" ;;
    ports)   list_ports ;;
    build)   pio run ;;
    clean)   pio run -t clean ;;
    upload)  cmd_upload "${2:-}" ;;
    monitor) cmd_monitor "${2:-}" ;;
    flash)   cmd_upload "${2:-}"; cmd_monitor "${2:-}" ;;
    chip-id) port="$(resolve_port "${2:-}")"
             run_esptool --chip esp32s3 --port "${port}" flash_id ;;
    -h | --help | help) usage ;;
    *) printf 'unknown subcommand: %s\n\n' "$1" >&2; usage >&2; exit 2 ;;
esac
