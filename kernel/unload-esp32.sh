# Undo load-esp32.sh: restore the environment the shell had before it.
#
#   source unload-esp32.sh     (or: . unload-esp32.sh)
#
# Bash only.

if ! (return 0 2>/dev/null); then
    echo "This script must be sourced:  source ${0##*/}" >&2
    exit 1
fi

if [ -z "${_ESP32_ENV_SAVED+x}" ]; then
    echo "The ESP32 environment is not loaded."
    return 0
fi

# Unset every exported variable that was not there before...
for _esp32_var in $(compgen -e); do
    if ! printf '%s\n' "$_ESP32_ENV_SAVED" | grep -q "^declare -x $_esp32_var\(=\|\$\)"; then
        unset "$_esp32_var" 2>/dev/null
    fi
done
# ...and put back the ones that changed (PATH, ...).
eval "$_ESP32_ENV_SAVED" 2>/dev/null

unset _esp32_var _ESP32_ENV_SAVED
echo "ESP32 environment unloaded."
