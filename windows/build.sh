#!/usr/bin/env bash
# 编译 Windows 版（MinGW-w64）
# 与 build.bat 等价，供 CI / MSYS2 使用
set -euo pipefail
cd "$(dirname "$0")"

echo "==> 编译图标资源"
windres app.rc -O coff -o app.res

echo "==> 编译 C 源码"
gcc -O2 -c ../shared/monocypher/monocypher.c -o monocypher.o
gcc -O2 -c ../shared/pair.c -o pair.o
gcc -O2 -c ../shared/wire.c -o wire.o
gcc -O2 -c ../shared/clipboard.c -o clipboard.o
gcc -O2 -c ../shared/handoff.c -o handoff_protocol.o
g++ -std=c++17 -O2 -c handoff_hid.cpp -o handoff_hid.o
g++ -std=c++17 -O2 -c handoff.cpp -o handoff.o
gcc -O2 -c tray.c      -o tray.o
gcc -O2 -c hdr.c -o hdr.o
gcc -O2 -c display.c   -o display.o
gcc -O2 -c link.c      -o link.o
gcc -O2 -c renamebox.c -o renamebox.o
gcc -O2 -c update.c    -o update.o

echo "==> 编译 C++ 源码"
g++ -std=c++17 -O2 -c ../shared/shelf.cpp -o shelf.o
g++ -std=c++17 -O2 -c ../shared/desk.cpp -o desk.o
g++ -std=c++17 -O2 -c ../shared/shelf_sync.cpp -o shelf_sync.o
g++ -std=c++17 -O2 -c ../shared/shelf_store.cpp -o shelf_store.o
g++ -std=c++17 -O2 -c ../shared/agent_events.cpp -o agent_events.o
g++ -std=c++17 -O2 -c agent_voice.cpp -o agent_voice.o
g++ -std=c++17 -O2 -c hub.cpp -o hub.o
g++ -O2 -c cliphud.cpp -o cliphud.o
g++ -O2 -c imageclip.cpp -o imageclip.o
g++ -O2 -c ui_theme.cpp -o ui_theme.o
g++ -O2 -c settings.cpp -o settings.o

echo "==> 链接"
g++ -static -O2 -s -mwindows -o MonitorInput.exe \
    monocypher.o pair.o wire.o clipboard.o shelf.o desk.o shelf_sync.o shelf_store.o handoff_protocol.o handoff_hid.o handoff.o agent_events.o agent_voice.o hub.o imageclip.o cliphud.o tray.o ui_theme.o settings.o renamebox.o hdr.o display.o link.o update.o app.res \
    -luser32 -lshell32 -lgdi32 -ladvapi32 -lgdiplus -lws2_32 -liphlpapi -luxtheme -lwinhttp -lbcrypt -lwindowscodecs -lole32 -luuid -lcomdlg32 -lhid -lsetupapi -lcfgmgr32 -lsapi -lruntimeobject

rm -f monocypher.o pair.o wire.o clipboard.o shelf.o desk.o shelf_sync.o shelf_store.o handoff_protocol.o handoff_hid.o handoff.o agent_events.o agent_voice.o hub.o imageclip.o cliphud.o tray.o ui_theme.o settings.o renamebox.o hdr.o display.o link.o update.o app.res
echo "==> 完成: MonitorInput.exe"
