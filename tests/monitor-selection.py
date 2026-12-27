"""Offline checks only. No display API, DDC, network, registry, or app launch."""
import pathlib, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
sandbox=tempfile.TemporaryDirectory()
build=pathlib.Path(sandbox.name)
src=(root/'windows'/'tray.c').read_text(encoding='utf-8')
def fn(sig):
    a=src.index(sig)
    return src[a:src.index('\n}',a)+2]+'\n'
prefix=src[:src.index('static void notice(')]
stubs=r'''
#include <assert.h>
static int alerts, saves, writes, linked=1, bound=1, requestedTab=-1;
static void notice(const WCHAR *msg) {assert(*msg); alerts++;}
static void saveSelected(void) {saves++;}
static int toggles, lastCommand;
void Hub_Toggle(void){toggles++;}
static void openSettings(int tab){requestedTab=tab;}
static DWORD voiceFlags=OH_VOICE_TITLES;
static int refreshes;
DWORD VoiceFlags(void){return voiceFlags;}
void VoiceConfigure(DWORD value){voiceFlags=value;}
static void refreshSettings(void){refreshes++;}
static void onSettingsAction(int id,int idx){assert(0);}
static void doSet(DWORD value){writes++;}
static void dbglog(const char *fmt,...){}
static DWORD selfPortFor(int i){return i?0x10:0x12;}
static int clipMask(const char *s){return 0;}
int mi_desk_clip_shared(const char *s){return 0;}
static const WCHAR *clipStatus(BOOL ready,int enabled,BOOL shared){return L"";}
static struct {int kind,id;} clipOptions[1];
#define CLIP_OPTION_COUNT 1
BOOL Link_Online(void){return linked;}
const char *Link_PeerIp(void){return "192.0.2.13";}
void mi_clip_binding(char out[33],const char *p,const char *k){strcpy(out,bound?"bound":"");}
BOOL Disp_Pending(void){return FALSE;}
void Disp_Reconcile(void){}
void Disp_ReadHiddenKey(WCHAR key[32]){assert(0);}
BOOL Disp_IsClone(void){return FALSE;}
int Disp_ListAttachedKeys(WCHAR outKeys[][32],int count){return 0;}
static MON_INFO mockDisplays[2];
static void fakeEnumeration(void) {
    assert(!g_monTotal);
    memcpy(g_mons,mockDisplays,sizeof(mockDisplays));
    g_monTotal=2;
}
#define EnumDisplayMonitors(dc,rect,callback,ctx) fakeEnumeration()
int ImageClip_CurrentKind(void){return 0;}
'''
handle=fn('static void handleCommand(int id) {')
handle=handle[:handle.index('    INPUT_ITEM *its')]+'    lastCommand=id;\n}\n'
code=prefix+stubs+handle+''.join(fn(sig) for sig in (
    'static MON_CFG *findCfg(', 'static int itemsFor(int monIdx, INPUT_ITEM **out) {',
    'static int findMonitorByKey(const WCHAR *key) {', 'static int uniqueMonitor(',
    'static BOOL captureDisplayEdit(', 'static BOOL matchesDisplayEdit(',
    'static BOOL knownInput(', 'static BOOL clipPeerReady(', 'static int monitorAfterRescan(',
    'static void sortMonitors(', 'static void nameMonitors(void) {','static void scanMonitors(void) {',
    'static void toggleHub(void) {', 'static void trayAction(',
    'static BOOL readHub(', 'static BOOL hubMatchesMonitors(', 'static void hubAction('))
code+=r'''
static void rejected(const HubSnapshot *v,DWORD target) {
    int n=alerts, s=saves, m=g_monSel;
    hubAction(HUB_SELECT_MONITOR,target,v);
    assert(alerts==n+1 && saves==s && g_monSel==m && !writes && g_pending==-1);
}
int main(void) {
    InitializeCriticalSection(&g_cs);
    g_evtWork=CreateEventW(NULL,FALSE,FALSE,NULL);
    assert(SID_HUB_OPEN==422 && SID_LAYOUT==424 && HUB_INPUT==4 && ID_EXIT==2005);
    trayAction(HUB_TRAY_OPEN);assert(!toggles && requestedTab==STAB_HUB);
    hubAvailable=TRUE;
    trayAction(HUB_TRAY_OPEN);assert(toggles==1);
    trayAction(HUB_TRAY_RESCAN);assert(lastCommand==ID_RESCAN);
    trayAction(HUB_TRAY_SETTINGS);assert(lastCommand==ID_SETTINGS);
    trayAction(HUB_TRAY_EXIT);assert(lastCommand==ID_EXIT);
    lastCommand=0;trayAction(0);assert(!lastCommand && toggles==1);
    HubSnapshot v={0};
    hubAction(3,0,&v);assert(!lastCommand && !writes && !alerts);
    g_monTotal=2;
    for(int i=0;i<HUB_MAX_MONITORS;i++){
        swprintf(g_mons[i].name,64,L"Monitor %d",i);
        swprintf(g_mons[i].devName,64,L"DISPLAY%d",i);
        swprintf(g_mons[i].key,32,L"EXA000%d",i);
        g_mons[i].hmon=(HMONITOR)(uintptr_t)(i+1);
    }
    wcscpy(sharedKey,g_mons[1].key);
    g_cfgCount=1;
    wcscpy(g_cfgs[0].key,sharedKey);
    g_cfgs[0].itemCount=2;
    g_cfgs[0].items[0]=(INPUT_ITEM){0x10,L"DisplayPort",L"DP"};
    g_cfgs[0].items[1]=(INPUT_ITEM){0x0f,L"Mac USB-C",L"USB-C"};
    g_defCount=1;
    g_defItems[0]=(INPUT_ITEM){0x0f,L"DisplayPort",L"DP"};
    {
    DisplayEdit edit;
    assert(!captureDisplayEdit(1,g_mons[0].key,&edit));
    assert(!captureDisplayEdit(-2,NULL,&edit));
    assert(captureDisplayEdit(-1,g_mons[0].key,&edit));
    assert(matchesDisplayEdit(&edit,TRUE) && edit.count==1 && !edit.manualPort);
    MON_INFO original=g_mons[0];
    g_mons[0]=g_mons[1]; g_mons[1]=original;
    assert(!matchesDisplayEdit(&edit,TRUE) && matchesDisplayEdit(&edit,FALSE));
    g_mons[1]=g_mons[0];assert(!matchesDisplayEdit(&edit,FALSE));
    assert(!captureDisplayEdit(1,NULL,&edit));
    g_mons[0]=original;
    g_defItems[0].code=0x11;assert(!matchesDisplayEdit(&edit,FALSE));
    g_defItems[0].code=0x0f;
    assert(captureDisplayEdit(1,NULL,&edit));
    g_cfgs[0].hasSelf=TRUE;g_cfgs[0].selfPort=0x10;
    assert(!matchesDisplayEdit(&edit,FALSE));
    assert(captureDisplayEdit(1,NULL,&edit) && edit.manualPort==0x10);
    g_cfgs[0].hasSelf=FALSE;
    }
    g_peerSelfPort=0x0f; peerActive=1;
    assert(readHub(&v,FALSE) && v.selected==0 && v.displayCount==2);
    assert(!v.monitorShared[0] && v.monitorShared[1] && !v.peer && !v.current);
    assert(!v.monitorPeer[0] && v.monitorPeer[1]==15 && !wcscmp(v.monitorPeerLabel[1],L"USB-C"));
    assert(!wcscmp(v.monitorNames[1],L"Monitor 1") && hubMatchesMonitors(&v));
    rejected(&v,2); rejected(&v,MAXDWORD);
    hubAction(HUB_SELECT_MONITOR,1,&v);
    assert(saves==1 && !writes && g_pending==-1 && g_monSel==1 && g_rescan);
    rejected(&v,0);
    g_rescan=0;
    assert(readHub(&v,FALSE) && v.current==15 && v.peer==15 && v.local==16);
    g_curOk=TRUE;g_cur=16;g_curMon=1;wcscpy(g_curDev,g_mons[1].devName);
    assert(readHub(&v,FALSE) && v.current==16);
    wcscpy(g_curDev,L"stale");
    assert(readHub(&v,FALSE) && v.current==15);
    peerActive=0;
    assert(readHub(&v,FALSE) && !v.current && v.peer==15);
    peerActive=1;g_mons[1].isHidden=TRUE;
    wcscpy(g_curDev,g_mons[1].devName);
    assert(readHub(&v,FALSE) && v.current==15);
    linked=0;
    assert(readHub(&v,FALSE) && !v.current && !v.peer && !v.monitorShared[1] && !*v.monitorPeerLabel[1]);
    linked=1;bound=0;
    assert(readHub(&v,FALSE) && !v.current && !v.peer && !v.monitorShared[1]);
    bound=1; g_peerSelfPort=0;
    assert(readHub(&v,FALSE) && v.monitorShared[1] && !v.peer && !*v.monitorPeerLabel[1]);
    g_peerSelfPort=0x43;
    assert(readHub(&v,FALSE) && v.peer==0x43 && !*v.monitorPeerLabel[1]);
    g_peerSelfPort=15;g_cfgs[0].items[1].shortName[0]=0;
    assert(readHub(&v,FALSE) && !wcscmp(v.monitorPeerLabel[1],L"Mac USB-C"));
    g_mons[1].isHidden=FALSE;
    wcscpy(g_mons[0].key,g_mons[1].key);
    assert(readHub(&v,FALSE) && !v.monitorShared[0] && !v.monitorShared[1] && !v.peer);
    MON_INFO original=g_mons[1];
    assert(monitorAfterRescan(&original)==1);
    memcpy(mockDisplays,g_mons,sizeof(mockDisplays));
    scanMonitors();
    assert(g_monSel==1 && g_curOk && hubMatchesMonitors(&v));
    mockDisplays[1].rc.left=-100;
    scanMonitors();
    assert(g_monSel==0 && !g_curOk);
    assert(monitorAfterRescan(&original)==0);
    rejected(&v,0);
    g_monSel=1;
    assert(readHub(&v,FALSE));
    g_mons[0].hmon=(HMONITOR)(uintptr_t)88;
    rejected(&v,0);
    assert(readHub(&v,FALSE));
    wcscpy(g_mons[0].devName,L"NEW");
    rejected(&v,0);
    assert(readHub(&v,FALSE));
    g_mons[0].isHidden=TRUE;
    rejected(&v,0);
    g_mons[0].isHidden=FALSE;
    hubAction(HUB_SELECT_MONITOR,0,&v);
    assert(g_monSel==0 && saves==2 && !writes && g_pending==-1);
    g_monTotal=HUB_MAX_MONITORS;
    assert(readHub(&v,FALSE) && !wcscmp(v.monitorNames[7],L"Monitor 7"));
    hubAction(HUB_SELECT_MONITOR,7,&v);
    assert(g_monSel==7 && saves==3 && !writes && g_pending==-1);
    assert(readHub(&v,FALSE));
    hubAction(HUB_DISPLAY_SETTINGS,0,&v);
    assert(requestedTab==STAB_DISPLAY);
    g_monTotal=HUB_MAX_MONITORS+1;
    assert(!readHub(&v,FALSE));rejected(&v,0);
    g_monTotal=0;g_monSel=0;
    assert(readHub(&v,FALSE) && !v.current && !v.peer && !v.displayCount && !*v.monitorNames[7]);
    rejected(&v,0);
    // Voice works with no display, preserves other flags and ignores a stale click.
    assert(!v.voiceEnabled);
    hubAction(HUB_VOICE_SETTINGS,0,&v);
    assert(requestedTab==STAB_GENERAL && !refreshes);
    hubAction(HUB_VOICE,1,&v);
    assert(VoiceFlags()==(OH_VOICE_TITLES|OH_VOICE_ON) && refreshes==1);
    hubAction(HUB_VOICE,1,&v);
    assert(VoiceFlags()==(OH_VOICE_TITLES|OH_VOICE_ON) && refreshes==1);
    assert(readHub(&v,FALSE) && v.voiceEnabled);
    hubAction(HUB_VOICE,0,&v);
    assert(VoiceFlags()==OH_VOICE_TITLES && refreshes==2 && !writes && saves==3);
    CloseHandle(g_evtWork);
    DeleteCriticalSection(&g_cs);
    puts("Offline monitor picker: private/shared, local/peer priority, hidden, stale and duplicate outputs, 0/2/8 displays, label fallback, no writes passed.");
}
'''
path=build/'monitor-selection-offline.c'
path.write_text(code,encoding='utf-8')
exe=path.with_suffix('.exe')
subprocess.run(['gcc','-O2','-I',str(root/'windows'),str(path),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
sandbox.cleanup()
