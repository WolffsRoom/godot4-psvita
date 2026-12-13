#!/usr/bin/env bash
set -euo pipefail

SOURCE="$(cd "$(dirname "$0")/../../.." && pwd)"
WORK="${VITA_EDITOR_BUILD_DIR:-/tmp/godot-vita-macos-editor}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu)}"
SDK_DIR="${SDK_DIR:-$SOURCE/sdk}"

USE_MONO="${USE_MONO:-false}"

is_true() {
  local val
  val="$(printf '%s' "${1:-}" | tr '[:upper:]' '[:lower:]')"
  case "$val" in
    1|true|yes|on) return 0 ;;
    *) return 1 ;;
  esac
}

if is_true "$USE_MONO"; then
  	echo "Mono enabled"
else
  	echo "Mono disabled"
fi


HOST_ARCH="$(uname -m)"
if [ "$HOST_ARCH" = "arm64" ]; then
  	ARCH="${ARCH:-arm64}"
else
  	ARCH="${ARCH:-x86_64}"
fi

mkdir -p "$WORK"

tar -C "$SOURCE" \
	--exclude=.git \
	--exclude=bin \
	--exclude='*.o' \
	--exclude='*.a' \
	--exclude='*.so' \
	--exclude='*.gen.*' \
	--exclude='.scons*' \
	-cf - . | tar -C "$WORK" -xf -

cd "$WORK"
export GODOT_VERSION_STATUS=stable
export BUILD_NAME=vita_editor

if is_true "$USE_MONO"; then
	scons platform=macos target=editor "arch=${ARCH}" \
		optimize=size debug_symbols=no \
		vulkan=yes opengl3=yes lto=none \
		module_mono_enabled=yes \
		"-j${JOBS}"

	cp -R "$SDK_DIR/." "$WORK/bin"

	MONO_BIN="$(ls -1dt "$WORK"/bin/*.mono 2>/dev/null | head -n 1 || true)"

	if [ -z "$MONO_BIN" ]; then
		echo "Error: Couldn't find mono editor in $WORK/bin" >&2
		ls -la "$WORK/bin" >&2 || true
		exit 1
	fi

	"$MONO_BIN" --headless --generate-mono-glue modules/mono/glue

	./modules/mono/build_scripts/build_assemblies.py --godot-output-dir=./bin

	scons platform=macos target=editor "arch=${ARCH}" \
		optimize=size debug_symbols=no \
		vulkan=yes opengl3=yes lto=none \
		module_mono_enabled=yes \
		generate_bundle=yes \
		"-j${JOBS}"
else
	scons platform=macos target=editor "arch=${ARCH}" \
		optimize=size debug_symbols=no \
		vulkan=yes opengl3=yes lto=none \
		generate_bundle=yes \
		"-j${JOBS}"
fi

OUT_DIR="$SOURCE/../editor-vita-integrado-macos"
mkdir -p "$OUT_DIR"

APP_CANDIDATE="$(ls -1dt "$WORK"/bin/*.app 2>/dev/null | head -n 1 || true)"
if [ -z "$APP_CANDIDATE" ]; then
	echo "Error: Could not find generated .app bundle in $WORK/bin" >&2
	ls -la "$WORK"/bin >&2 || true
	exit 1
fi

rm -rf "$OUT_DIR/Godot4Vita.app"
cp -R "$APP_CANDIDATE" "$OUT_DIR/Godot4Vita.app"
cp -R "$SDK_DIR/." "$OUT_DIR/Godot4Vita.app/Contents/MacOS"
echo "Built macOS app bundle at: $OUT_DIR/Godot4Vita.app"
