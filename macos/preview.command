#!/bin/bash
# Local-only build for the preview archive. Never starts or replaces an app.
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
    ""|--no-open) ;;
    *) echo "Usage: bash macos/preview.command [--no-open]" >&2; exit 2 ;;
esac
if [[ $# -gt 1 ]]; then echo "Expected at most one option" >&2; exit 2; fi
if ! xcrun --find swiftc >/dev/null 2>&1; then
    echo "需要 Xcode 命令行工具。请在终端运行 xcode-select --install 后重试。"
    exit 1
fi
mkdir -p build
out=$(mktemp -d "$PWD/build/OrbitHub-XXXXXX")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/macos"
cp -R shared "$work/"
cp -R macos/{Sources,AppIcon.icns,Info.plist,build.sh,sign-app.sh,handoff_hid.c} "$work/macos/"
echo "==> 正在本机编译 OrbitHub"
ARCH="$(uname -m)" /bin/bash "$work/macos/build.sh"
codesign --verify --deep --strict "$work/macos/OrbitHub.app"
mv "$work/macos/OrbitHub.app" "$out/"
echo "==> 检查暂存区和界面（测试只使用临时文件和本机回环）"
xcrun clang -std=c11 -O2 tests/hub-layout.c -o "$work/hub-layout"
"$work/hub-layout"
xcrun clang -std=c11 -Wall -Wextra -Werror -O2 tests/mac-handoff-io.c shared/handoff.c -o "$work/handoff-io"
"$work/handoff-io"
xcrun clang -std=c11 -O2 tests/handoff.c shared/handoff.c -o "$work/handoff-routes"
"$work/handoff-routes"
xcrun clang -O2 -c shared/monocypher/monocypher.c -o "$work/monocypher.o"
xcrun clang++ -std=c++17 -O2 tests/shelf-store.cpp shared/shelf_store.cpp -o "$work/store"
"$work/store"
xcrun clang++ -std=c++17 -DMI_SHELF_TEST -O2 tests/shelf-sync.cpp shared/{shelf,shelf_sync,shelf_store}.cpp "$work/monocypher.o" -o "$work/sync"
"$work/sync"
for unit in wire pair clipboard handoff; do
    xcrun clang -c "shared/$unit.c" -o "$work/$unit.o"
done
for unit in shelf shelf_store shelf_sync desk agent_events; do
    xcrun clang++ -std=c++17 -c "shared/$unit.cpp" -o "$work/$unit.o"
done
xcrun clang -fobjc-arc -c macos/Sources/HDR.m -o "$work/HDR.o"
xcrun clang -c macos/handoff_hid.c -o "$work/handoff_hid.o"
sed '/^let app = NSApplication.shared/,$d' macos/Sources/main.swift > "$work/main.swift"
cat tests/preview.swift tests/mac-hub.swift >> "$work/main.swift"
xcrun swiftc -D HUB_PREVIEW -import-objc-header shared/wire.h "$work"/*.o "$work/main.swift" \
    macos/Sources/{DisplayMemory,Permissions,AgentVoice,ClipboardItems,ImageClipboard,ClipboardHUD,Glass,Hub,Handoff,Settings,Update}.swift \
    -lc++ -lsqlite3 -framework AVFoundation -framework Carbon -framework ImageIO -framework Cocoa -framework IOKit -framework CoreGraphics -lz -o "$work/render"
mkdir "$out/Previews"
(cd "$out/Previews" && ORBITHUB_PREVIEW_PLIST="$out/OrbitHub.app/Contents/Info.plist" "$work/render")
printf '\n已生成预览，未安装或启动应用。生成的 OrbitHub.app 会共用正式版设置，启动时可能更新登录项路径。\n%s\n' "$out"
if [[ ${1:-} != --no-open ]]; then open "$out"; fi
