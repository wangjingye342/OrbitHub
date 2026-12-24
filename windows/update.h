// OrbitHub Beta 更新。只从仓库中的单行版本文件读取标签，并校验发布包。
// 保留原有的本地 MonitorInput.exe 就地替换入口和安装身份。
#pragma once
#include <windows.h>

typedef struct {
    char  version[64];    // 例如 "3.0.0-beta.1"
    char  tag[64];        // 例如 "v3.0.0-beta.1"
    WCHAR url[512];       // GitHub 附件直链
    BOOL  isSetup;        // TRUE = 安装包 (OrbitHub-Setup-*.exe)
    BOOL  viaApi;         // 首选通道不可用时使用 GitHub Contents API
    BOOL  hasUpdate;      // TRUE = 远端版本高于当前版本
} UpdateOnlineInfo;

// 按 X.Y.Z[-beta.N] 比较版本号，同版本正式版高于 Beta：a > b 返回 1，a < b 返回 -1，相等返回 0
int Update_CompareVersion(const char *a, const char *b);

// 联网检查 OrbitHub Beta 通道；请求成功返回 TRUE（结果看 out->hasUpdate），网络失败返回 FALSE
BOOL Update_CheckOnline(const char *currentVersion, UpdateOnlineInfo *out);

// 下载更新文件到本地；成功返回 TRUE 并写入 outPath
BOOL Update_Download(const UpdateOnlineInfo *info, WCHAR *outPath, int cap);

// 启动已下载的更新（安装包走静默升级并重启，单文件走自替换）；返回 TRUE 表示调用方应立刻退出
BOOL Update_RunDownloaded(const WCHAR *path, BOOL isSetup);

// 找到同目录下待安装的新版 exe；返回 TRUE 并把完整路径写进 out
BOOL Update_FindNew(WCHAR *out, int cap);

// 起助手进程并准备替换。返回 TRUE 表示调用方应立刻退出
BOOL Update_Launch(const WCHAR *newPath);

// 助手模式入口（命令行带 --apply-update 时调用），返回进程退出码
int Update_ApplySelf(int argc, LPWSTR *argv);
