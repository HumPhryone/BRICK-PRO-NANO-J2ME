#!/bin/bash
# Test both launcher branches without changing an actual RetroArch installation.
set -eu
sd=$(mktemp -d)
trap 'rm -rf -- "$sd"' EXIT
mkdir -p "$sd/Emus/JAVA_NANO" "$sd/RetroArch" "$sd/Roms/JAVA" "$sd/Apps/BRICK-PRO-NANO-J2ME"
cp "$(dirname "$0")/../tf-overlay/Emus/JAVA_NANO/launch.sh" "$sd/Emus/JAVA_NANO/"
printf jar > "$sd/Roms/JAVA/test.jar"
printf core > "$sd/Apps/BRICK-PRO-NANO-J2ME/nano_j2me_brick_libretro.so"
cat > "$sd/RetroArch/ra64.trimui" <<'EOF'
#!/bin/sh
set -eu
test "$BRICK_NANO_SD_ROOT" = "$(dirname "$PWD")"
cfg=
while [ "$#" -gt 0 ]; do
    case "$1" in --config|--appendconfig) cfg=$2;shift;; esac
    shift
done
test -f "$cfg"
grep -Fxq 'load_dummy_on_core_shutdown = "false"' "$cfg"
grep -Fxq 'quit_on_close_content = "1"' "$cfg"
EOF
chmod +x "$sd/RetroArch/ra64.trimui"
sh "$sd/Emus/JAVA_NANO/launch.sh" test.jar
touch "$sd/RetroArch/retroarch.cfg"
sh "$sd/Emus/JAVA_NANO/launch.sh" test.jar
echo "PASS: both launcher branches force quit on core shutdown and content close"
