"""Exercise the actual tray update handlers without networking, dialogs or registry writes."""
from pathlib import Path
import subprocess
import tempfile

win = Path(__file__).resolve().parents[1] / "windows"
src = (win / "tray.c").read_text(encoding="utf-8")


def between(first, last):
    start = src.index(first)
    return src[start:src.index(last, start)]


code = src[:src.index("static void notice(")]
code += r'''
#include <assert.h>
static WCHAR g_exePath[MAX_PATH]=L"C:\\中文 Folder\\MonitorInput.exe";
static int opens, modals, local, installs, deleted, threads, refreshes, exits;
static BOOL visible=TRUE, consent, installable;
static int dispatch(UINT msg, WPARAM wp);
static void promptOnlineUpdate(void);
static void promptUpdate(void) {
    assert(++local==1);
    dispatch(WM_UPDATE_READY,0); // timer delivered during a modal message loop
}
static void refreshSettings(void) { refreshes++; }
static int dialog(void) {
    assert(g_updatePrompt);
    modals++;
    promptOnlineUpdate(); // clicking a second time cannot start another download
    dispatch(WM_UPDATE_READY,0);
    return consent ? IDYES : IDNO;
}
static int runDownloaded(const WCHAR *path, BOOL setup) {
    assert(setup && !wcscmp(path,L"verified-test-setup"));
    ++installs; return installable;
}
#define Hub_Dismiss() ((void)0)
#define IsWindow(w) TRUE
#define SettingsHandle() (visible?(HWND)1:NULL)
#define MessageBoxW(...) dialog()
#define ShellExecuteW(...) (++opens)
#define DestroyWindow(...) (++exits)
#define dbglog(...) ((void)0)
#define DeleteFileW(f) (++deleted)
#define Update_RunDownloaded(path,setup) runDownloaded(path,setup)
#define CreateThread(...) ((HANDLE)(INT_PTR)++threads)
#define CloseHandle(...) ((void)0)
#define PostMessageW(...) abort()

static int creates, deletes;
static LSTATUS keyResult, valueResult;
static LSTATUS storeCommand(const BYTE *bytes, DWORD length) {
    const WCHAR *cmd=(const WCHAR *)bytes;
    assert(!wcscmp(cmd,L"\"C:\\中文 Folder\\MonitorInput.exe\""));
    assert(length==(wcslen(cmd)+1)*sizeof(WCHAR));
    return valueResult;
}
#define RegCreateKeyExW(...) (++creates,keyResult)
#define RegOpenKeyExW(...) keyResult
#define RegSetValueExW(k,name,res,type,cmd,len) storeCommand(cmd,len)
#define RegDeleteValueW(...) (++deletes,valueResult)
#define RegCloseKey(...) ((void)0)
'''
code += between("static BOOL setAutostart(", "// ---------------- 配置")
code += between("static void startOnlineCheck(BOOL manual, BOOL isStartup) {", "// ---------------- 剪贴板同步")
code += between("static void setRow(", "static int buildClipboardRows(")
code += "static SetRow row(void){SetRow rows[1];int n=0;\n"
code += between("    WCHAR updVal[72]", "    setRow(&rows[n++], STAB_GENERAL, SR_ROW, SID_ABOUT")
code += "    return rows[0];\n}\n"
code += "static int dispatch(UINT msg, WPARAM wp) {\n    switch(msg){\n"
code += between("    case WM_UPDATE_READY:", "    case WM_SYNC_APPLY:")
code += r'''
    default: abort();
    }
}

int main(void) {
    InitializeCriticalSection(&g_cs);
    assert(setAutostart(TRUE) && creates==1);
    assert(setAutostart(FALSE) && deletes==1);
    keyResult=ERROR_FILE_NOT_FOUND;
    assert(setAutostart(FALSE) && deletes==1);
    keyResult=ERROR_ACCESS_DENIED;
    assert(!setAutostart(TRUE) && !setAutostart(FALSE));
    keyResult=0;valueResult=ERROR_ACCESS_DENIED;
    assert(!setAutostart(TRUE) && !setAutostart(FALSE));

    dispatch(WM_UPDATE_READY,0);
    assert(local==1 && !g_updatePrompt);
    startOnlineCheck(FALSE,TRUE);
    assert(threads==1 && row().enabled && g_onlineState==1);
    startOnlineCheck(TRUE,FALSE);
    startOnlineCheck(TRUE,FALSE);
    assert(g_onlineManual && !row().enabled && threads==1);
    dispatch(WM_ONLINE_CHECK_DONE,1);
    assert(row().enabled && !wcscmp(row().value,L"已是最新版本") && modals==0);
    g_onlineFreshUntil=1;
    assert(!row().value[0]);

    // Background failures and manual checks abandoned by closing settings stay quiet.
    visible=FALSE;
    startOnlineCheck(TRUE,FALSE); dispatch(WM_ONLINE_CHECK_DONE,0);
    visible=TRUE;
    startOnlineCheck(FALSE,TRUE); dispatch(WM_ONLINE_CHECK_DONE,0);
    assert(!modals && !opens);
    startOnlineCheck(TRUE,FALSE); dispatch(WM_ONLINE_CHECK_DONE,0);
    assert(modals==1 && !opens);

    g_onlineInfo.hasUpdate=TRUE;g_onlineInfo.isSetup=TRUE;
    strcpy(g_onlineInfo.version,"3.2.0");
    visible=FALSE;
    startOnlineCheck(TRUE,FALSE); dispatch(WM_ONLINE_CHECK_DONE,1);
    assert(modals==1 && g_onlineState==2);
    visible=TRUE;
    startOnlineCheck(TRUE,FALSE); dispatch(WM_ONLINE_CHECK_DONE,1);
    assert(modals==2 && g_onlineState==2 && !wcscmp(row().value,L"更新到 v3.2.0"));
    int count=threads;
    consent=TRUE;promptOnlineUpdate();consent=FALSE;
    assert(!row().enabled && g_onlineState==3 && threads==count+1);
    startOnlineCheck(TRUE,FALSE); dispatch(WM_UPDATE_READY,0);
    assert(threads==count+1 && local==1);
    wcscpy(g_onlineDlPath,L"verified-test-setup");
    dispatch(WM_ONLINE_DL_DONE,1);
    assert(g_onlineState==0 && row().enabled && installs==1 && deleted==1 && !exits);
    startOnlineCheck(TRUE,FALSE);
    assert(g_onlineState==1 && threads==count+2);
    consent=TRUE;installable=TRUE;
    dispatch(WM_ONLINE_CHECK_DONE,1); dispatch(WM_ONLINE_DL_DONE,1);
    assert(installs==2 && deleted==1 && exits==1 && !opens && !g_updatePrompt);
    DeleteCriticalSection(&g_cs);
    puts("Update feedback, consent, retries, failed launch cleanup and startup preference errors passed.");
}
'''
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp) / "update-ui.c"
    path.write_text(code, encoding="utf-8")
    exe = path.with_suffix(".exe")
    subprocess.run(["gcc", "-O2", "-I", str(win), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], cwd=temp, check=True)
