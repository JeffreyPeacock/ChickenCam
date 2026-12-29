# shellcheck shell=bash
#
# Shared definitions for cam-dev.sh. Sourced, never executed. The caller sets
# `set -euo pipefail`. Adapted from heltec-common.sh in ESP32-LoRa-V3.

_CAM_LIB_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(dirname -- "$(dirname -- "${_CAM_LIB_DIR}")")"
# shellcheck disable=SC2034  # used by the sourcing script
readonly PROJECT_DIR

# QinHeng CH340. It has no serial number, and the SparkFun LoRa gateway has the
# same id, so this id finds candidates only. The MAC identifies the board.
readonly USB_VID='1a86'
readonly USB_PID='7523'
# The MAC identifies one device, so it is not in this repository. The file has
# one MAC per line, one line per board. CAM_MAC overrides the file.
readonly BOARD_FILE="${PROJECT_DIR}/etc/board.local.txt"
# shellcheck disable=SC2034  # used by the sourcing script
readonly SERIAL_BAUD='115200'

FAILURES=0
ok()      { printf '  [ ok ] %s\n' "$*"; }
info()    { printf '  [ -- ] %s\n' "$*"; }
fail()    { printf '  [FAIL] %s\n' "$*" >&2; FAILURES=$((FAILURES + 1)); }
section() { printf '\n== %s ==\n' "$*"; }
die()     { printf 'error: %s\n' "$*" >&2; exit 1; }

# Prints the stable by-path name of each attached CH340, one per line.
list_ports() {
    local dev props path
    for dev in /dev/ttyUSB*; do
        [[ -e ${dev} ]] || continue
        props="$(udevadm info --name="${dev}" --query=property)" ||
            die "CANNOT CHECK: udevadm failed for ${dev}"
        grep -qx "ID_VENDOR_ID=${USB_VID}" <<<"${props}" || continue
        grep -qx "ID_MODEL_ID=${USB_PID}" <<<"${props}" || continue
        path="$(sed -n 's/^ID_PATH=//p' <<<"${props}")"
        if [[ -n ${path} && -e /dev/serial/by-path/${path}-port0 ]]; then
            printf '/dev/serial/by-path/%s-port0\n' "${path}"
        else
            printf '%s\n' "${dev}"
        fi
    done
}

# Prints the port to use. An explicit argument wins. Never guesses.
resolve_port() {
    local requested="${1:-}" found
    local -a ports=()
    if [[ -n ${requested} ]]; then
        [[ -e ${requested} ]] || die "no such device: ${requested}"
        printf '%s\n' "${requested}"
        return 0
    fi
    found="$(list_ports)" || exit 1
    [[ -n ${found} ]] || die "no CH340 (${USB_VID}:${USB_PID}) attached"
    mapfile -t ports <<<"${found}"
    if [[ ${#ports[@]} -gt 1 ]]; then
        printf '  %s\n' "${ports[@]}" >&2
        die "${#ports[@]} CH340 devices attached, name one of the ports above"
    fi
    printf '%s\n' "${ports[0]}"
}

# PlatformIO supplies esptool, so this project needs no Python virtualenv.
run_esptool() {
    pio pkg exec -p tool-esptoolpy -- esptool.py "$@"
}

# Prints the MAC of the board on a port. This resets the board.
read_mac() {
    local out mac
    if ! out="$(run_esptool --chip esp32s3 --port "$1" read_mac 2>&1)"; then
        printf '%s\n' "${out}" >&2
        die "CANNOT CHECK: esptool did not read a MAC from $1"
    fi
    mac="$(sed -nE 's/^MAC: +(([0-9a-f]{2}:){5}[0-9a-f]{2}).*/\1/p' <<<"${out}")"
    mac="${mac%%$'\n'*}"
    [[ -n ${mac} ]] || die "CANNOT CHECK: no MAC in the esptool output"
    printf '%s\n' "${mac}"
}

# Succeeds if the MAC belongs to a ChickenCam board. Stops if no MAC is set.
is_known_board() {
    local known="${CAM_MAC:-}"
    if [[ -z ${known} ]]; then
        [[ -r ${BOARD_FILE} ]] ||
            die "CANNOT CHECK: set CAM_MAC, or write the MAC of the board to ${BOARD_FILE}"
        known="$(<"${BOARD_FILE}")"
    fi
    [[ ${known} =~ ([0-9a-f]{2}:){5}[0-9a-f]{2} ]] ||
        die 'CANNOT CHECK: no MAC in CAM_MAC or in the board file (use lower case)'
    grep -qxF -- "$1" <<<"${known}"
}

# Stops unless the board on the port is a ChickenCam board.
require_board() {
    local mac
    mac="$(read_mac "$1")" || exit 1
    is_known_board "${mac}" ||
        die "the board on $1 has MAC ${mac}, which is not a known ChickenCam board"
    ok "MAC ${mac} is a ChickenCam board"
}
