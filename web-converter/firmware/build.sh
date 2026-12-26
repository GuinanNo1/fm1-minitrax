#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The converter page's firmware: MiniTraxFM's two builds, standard and card (SD), for the browser with converter_web.c in place of emu_web.c.
#   firmware/build.sh FIRMWARE_CHECKOUT      (a checkout of the card build's branch, its submodules there; emcc on PATH)
# The build itself is the checkout's own (./build.sh [--card] --web), run with an emcc that hands it converter_web.c, so
# its flags stay the firmware's. Nothing in the checkout's sources changes. Out: ../site/standard.wasm, firmware.wasm (card), firmware.json.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
FW=$(cd "${1:?usage: build.sh FIRMWARE_CHECKOUT}" && pwd)
EMCC=$(command -v emcc) || { echo "build.sh: no emcc on PATH (emsdk 6.0.10)"; exit 1; }
SHIM=$(mktemp -d)
trap 'rm -rf "$SHIM"' EXIT
cat > "$SHIM/emcc" <<SH
#!/bin/bash
args=()
for a in "\$@"; do
  case "\$a" in
    */web/emu/emu_web.c) args+=("-I\$(dirname "\$a")" "-sALLOW_MEMORY_GROWTH=1" "$HERE/converter_web.c");;
    *) args+=("\$a");;
  esac
done
exec "$EMCC" "\${args[@]}"
SH
chmod +x "$SHIM/emcc"
mkdir -p "$HERE/../site"
(cd "$FW" && PATH="$SHIM:$PATH" ./build.sh --web)
cp "$FW/app/build/emu/app.wasm" "$HERE/../site/standard.wasm"
(cd "$FW" && PATH="$SHIM:$PATH" ./build.sh --card --web)
cp "$FW/app/build/emu/app.wasm" "$HERE/../site/firmware.wasm"
cp "$FW/app/web/card_samples/csp.js" "$HERE/../site/js/vendor/csp.js"      # (the sample packer: the bytes the firmware makes)
sed -e '/^import .*fm1ports/d' "$FW/app/web/samples/loom_samples.js" > "$HERE/../site/js/vendor/loom_samples.js"      # (the sample bank's layout)
node "$HERE/usb.mjs" "$FW" > "$HERE/../site/js/vendor/fm1usb.js"      # (loading over USB)
printf '{"commit": "%s", "branch": "%s", "built": "%s"}\n' "$(git -C "$FW" rev-parse --short HEAD)" \
  "${FW_BRANCH:-claude/project-thread-8q5ux4}" "$(date -u +%Y-%m-%dT%H:%MZ)" > "$HERE/../site/firmware.json"
ls -l "$HERE/../site/"*.wasm
