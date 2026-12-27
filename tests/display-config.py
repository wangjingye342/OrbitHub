"""Exercise real Windows configuration I/O only in a temporary directory."""
from pathlib import Path
import subprocess
import tempfile

win = Path(__file__).resolve().parents[1] / "windows"
src = (win / "tray.c").read_text(encoding="utf-8")


def function(sig):
    start = src.index(sig)
    return src[start:src.index("\n}", start) + 2] + "\n"


code = (src[:src.index("static void notice(")]
        + "static WCHAR g_exePath[MAX_PATH];\n"
        + function("static MON_CFG *findCfg(")
        + function("static int itemsFor(int monIdx, INPUT_ITEM **out) {")
        + src[src.index("static const char *STD_BODY"):src.index("static void doSet(DWORD code) {")]
        + src[src.index("static int iniLineEnd("):src.index("static void broadcastInputRename(")])
code += r'''
#include <assert.h>
// The only output is the temporary inputs.ini. No registry/HID actions.
static int requestedPort=0x11,reportedPort=-2,storedPorts=0,tooltips=0;
static void saveSelfPort(const WCHAR *key,DWORD code){
    assert(!wcscmp(key,L"ORB1234") && code==0x11);++storedPorts;
}
#define RegOpenKeyExW(...) ERROR_FILE_NOT_FOUND
#define RegDeleteValueW(...) ERROR_FILE_NOT_FOUND
#define RegCloseKey(...) ERROR_FILE_NOT_FOUND
static void refreshIcon(void){}
static void updateTooltip(void){++tooltips;}
int Hub_PackedPort(const HubSnapshot *s,int i){return s->ports[i].code;}
void ClipHud_Handoff(const WCHAR *text,BOOL warning){assert(0);}
void mi_desk_label_screen(const char *model){assert(!strcmp(model,"ORB1234"));}
const char *mi_desk_label_get(const char *model,int code,int brief){
    assert(!strcmp(model,"ORB1234"));
    if(!code)return "共享外接屏";
    if(code==0x10)return brief?"DP":"办公显示器";
    if(code==0x11)return brief?"H1":"HDMI 一号";
    return "";
}
int mi_device_port_sync(int local,const char *model,const int *codes,int count){
    reportedPort=local;
    if(local==-1){assert(!*model && !codes && !count);return -1;}
    assert(!strcmp(model,"ORB1234") && count==2 && codes[0]==16 && codes[1]==17);
    return requestedPort;
}
'''
for sig in ["static int findMonitorByKey(const WCHAR *key) {", "static int uniqueMonitor(",
            "static BOOL captureDisplayEdit(", "static BOOL matchesDisplayEdit(",
            "static void nameMonitors(void) {", "static void reloadDisplayConfig(",
            "static BOOL cfgSetSelf(", "static BOOL captureSharedEdit(", "static int portPreference(",
            "static BOOL sharedTitle(", "static BOOL syncDisplayPreferences("]:
    code += function(sig)
code += r'''
static void put(const char *data) {
    FILE *f=fopen("inputs.ini","wb");
    assert(f && fwrite(data,1,strlen(data),f)==strlen(data));
    assert(fclose(f)==0);
}
int main(void) {
    assert(GetModuleFileNameW(NULL,g_exePath,MAX_PATH)>0);
    WCHAR path[MAX_PATH];assert(configPath(path));
    DisplayEdit edit={0}; edit.count=4;
    WCHAR names[8][64];
    wcscpy(edit.items[0].label,L"HDMI"); wcscpy(edit.items[1].label,L"DP");
    wcscpy(edit.items[2].label,L"HDMI"); wcscpy(edit.items[3].label,L"自动识别");
    portChoiceNames(&edit,TRUE,names);
    assert(!wcscmp(names[0],L"HDMI · Ⅰ") && !wcscmp(names[2],L"HDMI · Ⅱ"));
    assert(!wcscmp(names[1],L"DP") && !wcscmp(names[3],L"自动识别 · Ⅰ"));
    portChoiceNames(&edit,FALSE,names);
    assert(!wcscmp(names[3],L"自动识别") && !wcscmp(edit.items[2].label,L"HDMI"));
    const WCHAR key[]=L"ORB1234";
    wcscpy(g_mons[0].key,key);wcscpy(g_mons[1].key,L"LHC907D");g_monTotal=2;
    loadConfig();
    INPUT_ITEM *items=NULL;
    assert(itemsFor(0,&items)==4 && items[0].code==0x0f);
    assert(itemsFor(1,&items)==4 && items[0].code==0x10);
    put("\xEF\xBB\xBF[*]\r\n10=DP|DP\r\n11=HDMI|H1\r\n0F=USB-C|C\r\n"
        "[ ORB1234 ]\r\n; keep comment\r\nname = test\r\nself = 10\r\n");
    loadConfig();
    assert(itemsFor(0,&items)==3 && items[1].code==0x11);
    assert(cfgSetName(key,L"主屏"));
    assert(cfgSetItem(key,items,3,1,L"工作站"));
    loadConfig();
    assert(findCfg(key)->selfPort==16 && !wcscmp(findCfg(key)->name,L"主屏"));
    assert(itemsFor(0,&items)==3 && items[2].code==0x0f && !wcscmp(items[1].label,L"工作站"));
    INIBUF b;assert(iniLoad(&b));
    assert(strstr(b.data,"; keep comment") && !strstr(b.data,"name = test"));
    assert(!memcmp(b.data,"\xEF\xBB\xBF",3));
    assert(!cfgSetName(key,L"other\r\nport=99"));
    assert(!cfgSetItem(key,items,3,1,L"bad|input"));
    // A concurrent reader denies replacement. Failure must preserve the bytes.
    HANDLE lock=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    assert(lock!=INVALID_HANDLE_VALUE);
    assert(!cfgSetName(key,L"another"));CloseHandle(lock);
    writeDefaultConfig(path);
    INIBUF after;assert(iniLoad(&after) && b.len==after.len && !memcmp(b.data,after.data,b.len));
    iniFree(&b);iniFree(&after);
    lock=CreateFileW(path,GENERIC_READ,0,NULL,OPEN_EXISTING,0,NULL);
    assert(lock!=INVALID_HANDLE_VALUE);loadConfig();CloseHandle(lock);
    assert(findCfg(key) && !wcscmp(findCfg(key)->name,L"主屏"));
    put("[*]\n10=Work|W\n11=HDMI|H\n[ORB1234]");
    loadConfig();
    assert(itemsFor(0,&items)==2 && cfgSetItem(key,items,2,1,L"输入二"));
    loadConfig();
    assert(itemsFor(0,&items)==2 && !wcscmp(items[1].label,L"输入二"));
    put("[*]\n10=Work|W\n11=HDMI|H\n[ORB1234]\n0f  =  Type C|C\n10=DP|DP\n");
    loadConfig();
    assert(itemsFor(0,&items)==2 && cfgSetItem(key,items,2,0,L"输入一"));
    loadConfig();
    assert(itemsFor(0,&items)==2 && !wcscmp(items[0].label,L"输入一"));
    put("[*]\n10=Work|W\n11=HDMI|H\n");
    FILE *f=fopen("inputs.ini","ab");assert(f);
    for(int i=0;i<1000;++i)fputs("; preceding comments\n",f);
    for(int i=0;i<10;++i)fprintf(f,"[OLD%04d]\nself=0F\n",i);
    fputs("[ORB1234]\nname=External\nself=auto\n",f);
    assert(fclose(f)==0);
    loadConfig();
    assert(findCfg(key) && !wcscmp(findCfg(key)->name,L"External") && !findCfg(key)->hasSelf);
    WCHAR label[24];for(int i=0;i<23;i++)label[i]=L'屏';label[23]=0;
    assert(itemsFor(0,&items)==2 && cfgSetItem(key,items,2,0,label));
    loadConfig();
    assert(itemsFor(0,&items)==2 && !wcscmp(items[0].label,label) && !wcscmp(items[0].shortName,label));
    assert(!wcscmp(items[1].label,L"HDMI"));
    InitializeCriticalSection(&g_cs);
    wcscpy(sharedKey,key);g_monSel=1;
    nameMonitors();
    assert(syncDisplayPreferences() && storedPorts==1 && tooltips==1 && reportedPort==0x11);
    assert(itemsFor(0,&items)==2 && !wcscmp(items[0].label,L"办公显示器"));
    assert(!wcscmp(items[1].shortName,L"H1") && !wcscmp(g_mons[0].name,L"共享外接屏"));
    assert(g_monSel==1 && !g_pendingKey[0] && !syncDisplayPreferences());
    assert(storedPorts==1 && tooltips==1);
    wcscpy(g_mons[1].key,key);requestedPort=0;
    assert(!syncDisplayPreferences() && reportedPort==-1 && findCfg(key)->hasSelf);
    wcscpy(g_mons[1].key,L"LHC907D");
    assert(syncDisplayPreferences() && reportedPort==0 && !findCfg(key)->hasSelf);
    DeleteCriticalSection(&g_cs);
    puts("Display config: inheritance, UTF-8, long files, locked file, atomic save and malformed edits passed.");
}
'''
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp) / "display-config.c"
    path.write_text(code, encoding="utf-8")
    exe = path.with_suffix(".exe")
    subprocess.run(["gcc", "-O2", "-I", str(win), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], cwd=temp, check=True)
    assert not list(Path(temp).glob("*.tmp"))
