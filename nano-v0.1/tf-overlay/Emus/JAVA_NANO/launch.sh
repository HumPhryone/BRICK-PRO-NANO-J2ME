#!/bin/sh
set -eu
EMU_DIR=$(CDPATH= cd "$(dirname "$0")" && pwd)
SD_DIR=$(CDPATH= cd "$EMU_DIR/../.." && pwd)
APP="$SD_DIR/Apps/BRICK-PRO-NANO-J2ME"
RA_DIR="$SD_DIR/RetroArch"
mkdir -p "$APP"
exec >"$APP/launch.log" 2>&1
printf '=== BRICK-PRO-NANO-J2ME v0.1.5 ===\n'
date '+%Y-%m-%d %H:%M:%S' || true
fail() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
[ "$#" -ge 1 ] || fail "Missing JAR path"
ROM=$1
case "$ROM" in /*) ;; *) ROM="$SD_DIR/Roms/JAVA/$ROM";; esac
[ -f "$ROM" ] || fail "JAR not found: $ROM"
case "$ROM" in *.[jJ][aA][rR]) ;; *) fail "Only JAR content is supported";; esac
CORE="$APP/nano_j2me_brick_libretro.so"
[ -s "$CORE" ] || fail "ARM64 BRICK core missing. Use the compiled installation ZIP."
RA=
for bin in "$RA_DIR/ra64.trimui" "$RA_DIR/retroarch" /usr/trimui/bin/retroarch; do
    if [ -x "$bin" ]; then RA=$bin; break; fi
done
[ -n "$RA" ] || fail "RetroArch not found"
if command -v sha256sum >/dev/null 2>&1; then
    HASH=$(sha256sum <"$ROM")
elif busybox sha256sum <"$ROM" >/dev/null 2>&1; then
    HASH=$(busybox sha256sum <"$ROM")
else
    fail "sha256sum unavailable; refusing unsafe shared save directory"
fi
HASH=${HASH%% *}
[ "${#HASH}" -eq 64 ] || fail "Invalid game hash"
case "$HASH" in *[!0-9a-fA-F]*) fail "Invalid game hash";; esac
BRICK_NANO_GAME_DIR="$APP/games/$HASH"
export BRICK_NANO_GAME_DIR
BRICK_NANO_LEGACY_RMS="$SD_DIR/Apps/J2ME-Value-Editor/saves/freej2me/rms"
BRICK_NANO_SD_ROOT="$SD_DIR"
export BRICK_NANO_LEGACY_RMS BRICK_NANO_SD_ROOT
mkdir -p "$BRICK_NANO_GAME_DIR" "$BRICK_NANO_GAME_DIR/states" "$APP/system" "$APP/config" "$APP/screenshots"
printf '%s\n' "$ROM" >"$BRICK_NANO_GAME_DIR/rom-path.txt"
printf 'ROM=%s\nSHA256=%s\n' "$ROM" "$HASH"
SESSION="$APP/session.cfg"
cat > "$SESSION" <<EOF
system_directory = "$APP/system"
savefile_directory = "$BRICK_NANO_GAME_DIR"
savestate_directory = "$BRICK_NANO_GAME_DIR/states"
screenshot_directory = "$APP/screenshots"
core_options_path = "$APP/core-options.cfg"
rgui_config_directory = "$APP/config"
config_save_on_exit = "false"
load_dummy_on_core_shutdown = "false"
quit_on_close_content = "1"
auto_overrides_enable = "false"
auto_remaps_enable = "false"
sort_savefiles_enable = "false"
sort_savestates_enable = "false"
savestate_auto_save = "false"
savestate_auto_load = "false"
rewind_enable = "false"
run_ahead_enabled = "false"
input_driver = "sdl2"
video_shader_enable = "false"
video_threaded = "true"
fastforward_ratio = "1.0"
EOF
export LD_LIBRARY_PATH="/usr/trimui/lib:$SD_DIR/System/lib:$RA_DIR:$RA_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HOME="$RA_DIR/"
cd "$RA_DIR"
if [ -f "$RA_DIR/retroarch.cfg" ]; then
    exec "$RA" -v --config "$RA_DIR/retroarch.cfg" --appendconfig "$SESSION" -L "$CORE" "$ROM"
else
    exec "$RA" -v --config "$SESSION" -L "$CORE" "$ROM"
fi
