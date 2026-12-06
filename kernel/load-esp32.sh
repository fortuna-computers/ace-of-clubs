# Load the ESP-IDF environment into the current shell, once, so the Makefile
# does not have to do it (slowly) for every command.
#
#   source load-esp32.sh       (or: . load-esp32.sh)
#
# Undo it with `source unload-esp32.sh`. ESP-IDF is expected at ~/esp/esp-idf;
# set IDF_PATH before sourcing if it lives somewhere else. Bash only.

if ! (return 0 2>/dev/null); then
    echo "This script must be sourced:  source ${0##*/}" >&2
    exit 1
fi

if [ -n "${_ESP32_ENV_SAVED+x}" ]; then
    echo "The ESP32 environment is already loaded (source unload-esp32.sh to undo)."
    return 0
fi

_esp32_idf="${IDF_PATH:-$HOME/esp/esp-idf}"
if [ ! -f "$_esp32_idf/export.sh" ]; then
    echo "ESP-IDF not found in $_esp32_idf (set IDF_PATH, see README.md)." >&2
    unset _esp32_idf
    return 1
fi

# Remember the exported environment, so unload-esp32.sh can restore it.
_ESP32_ENV_SAVED="$(export -p)"

# export.sh is chatty: show its output only if it fails.
_esp32_log="$(mktemp)"
# shellcheck disable=SC1091
if . "$_esp32_idf/export.sh" > "$_esp32_log" 2>&1; then
    echo "ESP32 environment loaded (ESP-IDF in $IDF_PATH)."
    rm -f "$_esp32_log"
    unset _esp32_idf _esp32_log
else
    cat "$_esp32_log" >&2
    echo "Loading ESP-IDF failed; run: $_esp32_idf/install.sh" >&2
    rm -f "$_esp32_log"
    unset _esp32_idf _esp32_log _ESP32_ENV_SAVED
    return 1
fi
