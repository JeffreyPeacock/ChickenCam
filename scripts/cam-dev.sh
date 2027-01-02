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

readonly MAIN_ENV='esp32-s3-cam'
readonly TEST_TIMEOUT_S=90
readonly WIFI_FILE='etc/secrets/wifi.txt'
readonly WIFI_TIMEOUT_S=60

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

# ESP-IDF ignores a change of the configuration while the file that it made from
# it exists.
use_new_configuration() {
    local made=".pio/sdkconfig.${MAIN_ENV}" source='config/sdkconfig.defaults'
    if [[ -e ${made} && ${source} -nt ${made} ]]; then
        info "${source} is newer, so ${made} is made again"
        rm -- "${made}"
    fi
}

# Builds the firmware and all test programs, so CI compiles each of them.
cmd_build() {
    local file
    local -a envs=(-e "${MAIN_ENV}")
    for file in tests/*.cpp; do
        [[ -e ${file} ]] || die 'CANNOT CHECK: no test program in tests/'
        envs+=(-e "test-$(basename -- "${file}" .cpp)")
    done
    use_new_configuration
    pio run "${envs[@]}"
}

# Writes a test program to the board and shows one full run of it.
cmd_test() {
    local name="${1:-}" port line started=0 deadline
    [[ -n ${name} ]] || die 'name a test program, for example: test threads'
    [[ -f tests/${name}.cpp ]] || die "no such test program: tests/${name}.cpp"
    port="$(resolve_port "${2:-}")"
    section "test ${name} on ${port}"
    require_board "${port}"
    pio run -e "test-${name}" -t upload --upload-port "${port}"

    section "output of ${name}"
    stty -F "${port}" "${SERIAL_BAUD}" raw -echo
    exec 3<"${port}"
    deadline=$((SECONDS + TEST_TIMEOUT_S))
    while ((SECONDS < deadline)); do
        # A timeout of read is normal here. The deadline ends the loop.
        IFS= read -r -t 5 line <&3 || continue
        line="${line%$'\r'}"
        [[ ${line} != BEGIN* ]] || started=1
        [[ ${started} -eq 1 ]] || continue
        printf '%s\n' "${line}"
        case "${line}" in
            'RESULT: PASS') return 0 ;;
            'RESULT: CANNOT CHECK'*) die "CANNOT CHECK: ${name} did not run" ;;
            'RESULT: FAIL'*) die "test ${name} failed" ;;
        esac
    done
    die "CANNOT CHECK: no full run of ${name} in ${TEST_TIMEOUT_S} s"
}

# Prints the value of KEY=value in the WiFi file. Quotes around it are removed.
# The file is not sourced, because a password can contain shell characters.
wifi_value() {
    local line value
    while IFS= read -r line || [[ -n ${line} ]]; do
        [[ ${line} == "$1="* ]] || continue
        value="${line#*=}"
        value="${value%$'\r'}"
        if [[ ${value} =~ ^\"(.*)\"$ || ${value} =~ ^\'(.*)\'$ ]]; then
            value="${BASH_REMATCH[1]}"
        fi
        printf '%s' "${value}"
        return 0
    done <"${WIFI_FILE}"
    die "no line $1= in ${WIFI_FILE}"
}

# Sends the WiFi name and password to the board over the serial port.
cmd_wifi() {
    local port line deadline name password
    [[ -r ${WIFI_FILE} ]] ||
        die "CANNOT CHECK: write WIFI_SSID=name and WIFI_PASSWD=password to ${WIFI_FILE}"
    name="$(wifi_value WIFI_SSID)" || exit 1
    password="$(wifi_value WIFI_PASSWD)" || exit 1
    [[ -n ${name} ]] || die "WIFI_SSID in ${WIFI_FILE} is empty"
    [[ -n ${password} ]] || info 'WIFI_PASSWD is empty, so the network must be open'
    port="$(resolve_port "${1:-}")"
    section "WiFi settings to ${port}"
    require_board "${port}"
    stty -F "${port}" "${SERIAL_BAUD}" raw -echo
    exec 3<>"${port}"
    sleep 5 # the board starts again after the MAC check
    printf 'wifi\t%s\t%s\n' "${name}" "${password}" >&3
    deadline=$((SECONDS + WIFI_TIMEOUT_S))
    while ((SECONDS < deadline)); do
        IFS= read -r -t 5 line <&3 || continue
        line="${line%$'\r'}"
        [[ ${line} != wifi:* ]] || info "${line}"
        case "${line}" in
            'wifi: connected'*) return 0 ;;
            'wifi: FAIL'*) die 'the board refused the WiFi settings' ;;
        esac
    done
    die "the board did not connect in ${WIFI_TIMEOUT_S} s"
}

cmd_upload() {
    local port
    port="$(resolve_port "${1:-}")"
    section "upload to ${port}"
    require_board "${port}"
    use_new_configuration
    pio run -e "${MAIN_ENV}" -t upload --upload-port "${port}"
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
  build           build the firmware and all test programs
  clean           pio run -t clean
  upload [port]   compare the MAC, then build and write the firmware
  monitor [port]  serial monitor at ${SERIAL_BAUD} baud
  flash [port]    upload, then monitor
  wifi [port]     send the WiFi name and password in etc/secrets/wifi.txt to
                  the board, then show its address
  test <name> [port]
                  compare the MAC, write tests/<name>.cpp to the board and
                  show one run (replaces the firmware on the board)
  chip-id [port]  identify the chip with esptool (resets the board)

The port is found automatically when one CH340 is attached.
USAGE
}

case "${1:-check}" in
    check)   cmd_check "${2:-}" ;;
    ports)   list_ports ;;
    build)   cmd_build ;;
    clean)   pio run -t clean ;;
    upload)  cmd_upload "${2:-}" ;;
    monitor) cmd_monitor "${2:-}" ;;
    flash)   cmd_upload "${2:-}"; cmd_monitor "${2:-}" ;;
    wifi)    cmd_wifi "${2:-}" ;;
    test)    cmd_test "${2:-}" "${3:-}" ;;
    chip-id) port="$(resolve_port "${2:-}")"
             run_esptool --chip esp32s3 --port "${port}" flash_id ;;
    -h | --help | help) usage ;;
    *) printf 'unknown subcommand: %s\n\n' "$1" >&2; usage >&2; exit 2 ;;
esac
