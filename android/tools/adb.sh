# Sourced by the device scripts: which adb and which device. ADB=/path/to/adb and
# DEVICE=<serial or address:port> choose them; without DEVICE, the only device on adb.
# Gives adb_bin, serial and adb(). no_device_needed=1: serial may stay empty.
adb_bin="${ADB:-}"
for candidate in "$(command -v adb || true)" \
  "$HOME/.local/share/azahar-reader/android-sdk/platform-tools/adb" "${ANDROID_HOME:-/nonexistent}/platform-tools/adb"; do
  [ -n "$adb_bin" ] && break
  [ -x "$candidate" ] && adb_bin="$candidate"
done
[ -n "$adb_bin" ] || { echo "adb not found: set ADB=/path/to/adb"; exit 1; }
serial="${DEVICE:-}"
if [ -z "$serial" ]; then
  listed="$("$adb_bin" devices | awk '$2=="device"{print $1}')"
  if [ "$(grep -c . <<<"$listed")" = 1 ]; then serial="$listed"
  elif [ "${no_device_needed:-0}" != 1 ]; then echo "No one device on adb (set DEVICE=...):"; "$adb_bin" devices -l; exit 1; fi
fi
adb() { "$adb_bin" -s "$serial" "$@"; }
