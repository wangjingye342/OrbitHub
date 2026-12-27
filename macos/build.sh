#!/usr/bin/env bash
# 编译 macOS 版（Apple Silicon）
# 用法: ./build.sh            默认 arm64
#       ARCH=x86_64 ./build.sh  交叉编译 Intel 版
set -euo pipefail
cd "$(dirname "$0")"

APP="OrbitHub.app"
ARCH="${ARCH:-arm64}"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp Info.plist "$APP/Contents/Info.plist"
cp ../shared/art/orbit-arc.png "$APP/Contents/Resources/"

# 应用图标（Finder / 启动台 / 程序坞都会读它）
if [ -f AppIcon.icns ]; then
    cp AppIcon.icns "$APP/Contents/Resources/AppIcon.icns"
else
    echo "警告: 缺少 AppIcon.icns，图标会显示为空白。可运行 python3 make_icns.py 重新生成" >&2
fi

echo "==> 编译 ($ARCH)"
obj=$(mktemp -d)
trap 'rm -f "$obj"/*.o; rmdir "$obj"' EXIT
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c ../shared/wire.c -o "$obj/wire.o"
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c ../shared/handoff.c -o "$obj/handoff.o"
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c handoff_hid.c -o "$obj/handoff_hid.o"
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c ../shared/clipboard.c -o "$obj/clipboard.o"
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c ../shared/pair.c -o "$obj/pair.o"
xcrun clang -O2 -target "$ARCH-apple-macos12.0" -c ../shared/monocypher/monocypher.c -o "$obj/monocypher.o"
xcrun clang -O2 -fobjc-arc -target "$ARCH-apple-macos12.0" -c Sources/HDR.m -o "$obj/HDR.o"
for file in shelf shelf_sync shelf_store desk agent_events; do
    xcrun clang++ -std=c++17 -O2 -target "$ARCH-apple-macos12.0" -c "../shared/$file.cpp" -o "$obj/$file.o"
done
swiftc -O -import-objc-header ../shared/wire.h "$obj"/*.o \
    -target "${ARCH}-apple-macos12.0" \
    -o "$APP/Contents/MacOS/OrbitHub" \
    Sources/Permissions.swift \
    Sources/AgentVoice.swift \
    Sources/DisplayMemory.swift \
    Sources/ImageClipboard.swift \
    Sources/ClipboardItems.swift \
    Sources/ClipboardHUD.swift \
    Sources/Hub.swift \
    Sources/Handoff.swift \
    Sources/Glass.swift \
    Sources/main.swift \
    Sources/Settings.swift \
    Sources/Update.swift \
    -lc++ -lsqlite3 -framework AVFoundation -framework Carbon -framework ImageIO -framework Cocoa -framework IOKit -framework CoreGraphics -lz

# 临时签名只提供完整性检查，不代表开发者身份或 Apple 公证。
codesign --force --sign - "$APP"
codesign --verify --deep --strict "$APP"

echo "==> 完成: $APP"
echo "    拖到「应用程序」文件夹即可，首次运行如被拦截："
echo "    系统设置 → 隐私与安全性 → 仍要打开"
