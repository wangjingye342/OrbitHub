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
