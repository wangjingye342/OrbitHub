// Standalone Windows update checks. Mock transport unless --online or --live
// is explicitly passed. Downloads are verified, never launched or installed.
#include "../windows/update.c"
#include <assert.h>

#define TAG "v3.0.0-beta.2"
#define ROOT "https://github.com/wangjingye342/OrbitHub/releases/download/"
#define SETUP "OrbitHub-Setup-3.0.0-beta.2.exe"
#define URL L"" ROOT TAG "/" SETUP
#define SUM "61f96cd93c1d4e3e7ce49c063da0862fb5504ded234721d98e7bbd89a7ba1ca0"
#define PREFIX L"/github-production-release-asset/1510269644/"
#define ASSET_ID L"c326af57-0b5f-4a46-0123-456789abcdef"
#define CDN L"https://release-assets.githubusercontent.com"

static int calls[4],rawStatus=200,apiStatus=200,badFile;
static const char *primary=TAG "\n",*secondary=TAG "\r\n",*sums=SUM "  " SETUP "\n";

static void mock(enum Endpoint route,const WCHAR *path,Response *r) {
    calls[route]++;
    r->status=200;
    if (route==RAW) {
        assert(!wcscmp(GH_RAW_HOST,L"raw.githubusercontent.com"));
        assert(!wcscmp(path,L"/wangjingye342/OrbitHub/main/channels/beta.txt"));
        r->status=rawStatus;
        r->body=(BYTE *)_strdup(primary);
    } else if (route==API) {
        assert(!wcscmp(GH_API_HOST,L"api.github.com"));
        assert(!wcscmp(path,L"/repos/wangjingye342/OrbitHub/contents/channels/beta.txt?ref=main"));
        r->status=apiStatus;
        if (apiStatus==200) r->body=(BYTE *)_strdup(secondary);
        else r->retryAt=time(NULL)+83;
    } else if (route==CHECKSUM) {
        assert(!wcscmp(path,L"/wangjingye342/OrbitHub/releases/download/" TAG "/SHA256SUMS.txt"));
        r->body=(BYTE *)_strdup(sums);
    } else {
        assert(route==PACKAGE);
        assert(!wcscmp(path,L"/wangjingye342/OrbitHub/releases/download/" TAG "/" SETUP));
        r->body=calloc(1,65536);
        r->body[0]='M';r->body[1]='Z';
        r->size=65536;
        if (badFile==1) r->body[10]=42;
        if (badFile==2) r->size--;
        if (badFile==3) r->status=404;
        if (badFile==4) r->body[0]='<';
        return;
    }
    if (r->body) r->size=(DWORD)strlen((char *)r->body);
}

static void versions(void) {
    const char *ordered[]={"0.0.0","2.6.2","v3.0.0-beta.1","3.0.0-beta.2","v3.0.0-beta.10",
                           "3.0.0-beta.999999999","v3.0.0","3.0.1-beta.1","3.1.0","3.10.0","4.0.0"};
    for (size_t i=0;i<sizeof ordered/sizeof *ordered;i++)
        for (size_t j=0;j<sizeof ordered/sizeof *ordered;j++)
            assert(Update_CompareVersion(ordered[i],ordered[j])==((i>j)-(i<j)));
    assert(!Update_CompareVersion("3.0.0-beta.1","v3.0.0-beta.1"));
    assert(!Update_CompareVersion(NULL,"3.0.0"));
    const char *bad[]={"","3.0.0","V3.0.0","v3.0","v3","v3.0.0.1","v3..0","v03.0.0","v3.0.00",
        "v3.0.0-BETA.1","v3.0.0-beta","v3.0.0-beta.0","v3.0.0-beta.01","v3.0.0-beta.-1",
        "v3.0.0-beta.1000000000","v3.0.1000000000","v3.0.0-alpha.1","v3.0.0+abc",
        "v3.0.0?x","v3.0.0/../1","v3.0.0-beta.1\nv3.0.0","v3.0.0\r","v3.0.0\n\n",
        "v3.0.0\r\n\n","v3.0.0 "," v3.0.0","<html>Unavailable</html>",
        "https://github.com/wangjingye342/OrbitHub/releases/tag/v3.0.0"};
    UpdateOnlineInfo info;
    for (size_t i=0;i<sizeof bad/sizeof *bad;i++) {
        time_t retry=0;
        primary=secondary=bad[i];
        assert(!checkLatest("2.6.2",&info,mock,&retry) && !info.hasUpdate && !info.url[0]);
    }
    Response r={.status=200,.size=sizeof TAG+2,.body=(BYTE *)TAG "\0xx"};
    assert(!releaseInfo(&info,"2.6.2",&r,FALSE));
    r.size=MAX_TAG+2;
    assert(!releaseInfo(&info,"2.6.2",&r,FALSE));
    primary=secondary=TAG;
}

static void redirects(void) {
    const WCHAR *host,*path;
    assert(assetRedirect(CDN PREFIX ASSET_ID L"?sp=r&sig=opaque%2Fdata",&host,&path));
    assert(!wcscmp(host,L"release-assets.githubusercontent.com"));
    assert(!wcscmp(path,PREFIX ASSET_ID L"?sp=r&sig=opaque%2Fdata"));
    assert(assetRedirect(L"https://objects.githubusercontent.com/github-production-release-asset-2e65be/1510269644/" ASSET_ID,&host,&path));
    assert(assetRedirect(L"https://github-releases.githubusercontent.com" PREFIX ASSET_ID,&host,&path));
    const WCHAR *bad[]={NULL,L"",L"http://release-assets.githubusercontent.com" PREFIX ASSET_ID,
        CDN L".invalid" PREFIX ASSET_ID,CDN L"@elsewhere.com" PREFIX ASSET_ID,CDN L":8443" PREFIX ASSET_ID,
        L"https://github.com" PREFIX ASSET_ID,CDN L"/github-production-release-asset/15102696440/" ASSET_ID,
        CDN L"/github-production-release-asset/100/" ASSET_ID,CDN PREFIX L"../" ASSET_ID,
        CDN PREFIX ASSET_ID L"/extra",CDN PREFIX ASSET_ID L"?sig=abc#z",CDN PREFIX ASSET_ID L"?x=\\",
        CDN PREFIX ASSET_ID L"?sig=x\r\nfoo",CDN PREFIX L"short",CDN PREFIX L"000000000000000000000000000000000000",
        CDN PREFIX L"c326af57-0b5f-4a46-0123-456789abcdeg",URL};
    for (size_t i=0;i<sizeof bad/sizeof *bad;i++) assert(!assetRedirect(bad[i],&host,&path));
}

static void channels(void) {
    assert(retryTime(100,L"120",L"")>220);
    assert(retryTime(100,L"",L"430")>430);
    assert(retryTime(100,L"Thu, 01 Jan 1970 00:05:00 GMT",L"")>300);
    assert(retryTime(100,L"invalid",L"")>=160);
    UpdateOnlineInfo info;
    time_t retry=0;
    memset(calls,0,sizeof calls);
    primary=TAG "\n";secondary=TAG "\r\n";
    assert(checkLatest("3.0.0-beta.1",&info,mock,&retry) && info.hasUpdate && info.isSetup);
    assert(!info.viaApi && !calls[API] && !strcmp(info.version,"3.0.0-beta.2") && !wcscmp(info.url,URL));
    assert(checkLatest(TAG,&info,mock,&retry) && !info.hasUpdate && !calls[API]);
    assert(checkLatest("3.0.0",&info,mock,&retry) && !info.hasUpdate && !calls[API]);
    primary="v3.0.0\r\n";
    assert(checkLatest("3.0.0-beta.99",&info,mock,&retry) && info.hasUpdate && !info.viaApi);
    assert(!wcscmp(info.url,L"" ROOT "v3.0.0/OrbitHub-Setup-3.0.0.exe"));
    primary="<html>temporarily unavailable</html>";
    assert(checkLatest("2.6.2",&info,mock,&retry) && info.viaApi && info.hasUpdate);
    primary=TAG;
    int errors[]={403,429,500,0,302};
    for (int i=0;i<5;i++) {
        int seen=calls[RAW];
        rawStatus=errors[i];apiStatus=200;retry=0;
        assert(checkLatest("2.6.2",&info,mock,&retry) && info.viaApi && info.hasUpdate);
        assert(info.isSetup && !wcscmp(info.url,URL) && calls[RAW]==seen+1);
        apiStatus=errors[i];
        assert(!checkLatest("2.6.2",&info,mock,&retry) && !info.hasUpdate);
        if (apiStatus==403 || apiStatus==429) {
            assert(retry>time(NULL));
            int count=calls[API];
            assert(!checkLatest("2.6.2",&info,mock,&retry) && calls[API]==count);
            rawStatus=200;
            assert(checkLatest("2.6.2",&info,mock,&retry) && info.hasUpdate && !info.viaApi);
            assert(calls[API]==count);
        } else assert(!retry);
    }
    rawStatus=apiStatus=200;
}

static void downloads(void) {
    UpdateOnlineInfo info;
    time_t retry=0;
    assert(checkLatest("3.0.0-beta.1",&info,mock,&retry));
    WCHAR path[MAX_PATH]=L"";
    UpdateOnlineInfo fake=info;
    wcscat(fake.url,L"?other");
    assert(!download(&fake,path,MAX_PATH,mock));
    fake=info;strcpy(fake.tag,"v3.0.0-beta.3");
    assert(!download(&fake,path,MAX_PATH,mock));
    fake=info;fake.isSetup=FALSE;
    assert(!download(&fake,path,MAX_PATH,mock));
    fake=info;memset(fake.version,'0',sizeof fake.version);
    assert(!download(&fake,path,MAX_PATH,mock));
    assert(!calls[CHECKSUM] && !calls[PACKAGE]);
    sums=SUM "  wrong.exe\n";
    assert(!download(&info,path,MAX_PATH,mock) && !calls[PACKAGE]);
    sums=SUM "  " SETUP "\n" SUM "  " SETUP "\n";
    assert(!download(&info,path,MAX_PATH,mock) && !calls[PACKAGE]);
    sums="malformed manifest\n";
    assert(!download(&info,path,MAX_PATH,mock) && !calls[PACKAGE]);
    sums=SUM "  example.zip\n" SUM "  " SETUP "\r\n";
    for (badFile=1;badFile<=4;badFile++)
        assert(!download(&info,path,MAX_PATH,mock) && !path[0]);
    badFile=0;
    assert(download(&info,path,MAX_PATH,mock));
    assert(wcsstr(path,L"OrbitHub-Setup-3.0.0-beta.2-") && DeleteFileW(path));
    puts("OrbitHub Windows: beta/stable, channel fallback, cooldown, pinned redirects and verified downloads passed.");
}

static void replaceBuildTest(void) {
    WCHAR dir[MAX_PATH],root[MAX_PATH],app[MAX_PATH],next[MAX_PATH];
    DWORD n=GetTempPathW(MAX_PATH,dir);
    assert(n && n<MAX_PATH-55);
    swprintf(root,MAX_PATH,L"%lsOrbitUpgrade-%lu-%lu",dir,GetCurrentProcessId(),GetTickCount());
    assert(CreateDirectoryW(root,NULL));
    swprintf(app,MAX_PATH,L"%ls\\MonitorInput.exe",root);
    swprintf(next,MAX_PATH,L"%ls\\MonitorInput.new.exe",root);
    FILE *old=_wfopen(app,L"wb");assert(old);fputc(1,old);fclose(old);
    assert(!replaceLocalBuild(next,app));
    old=_wfopen(app,L"rb");assert(old && fgetc(old)==1);fclose(old);
    FILE *fresh=_wfopen(next,L"wb");assert(fresh);fputc(2,fresh);fclose(fresh);
    assert(!replaceLocalBuild(app,next));
    HANDLE lock=CreateFileW(app,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    assert(lock!=INVALID_HANDLE_VALUE && !replaceLocalBuild(next,app));
    CloseHandle(lock);
    old=_wfopen(app,L"rb");assert(old && fgetc(old)==1);fclose(old);
    assert(replaceLocalBuild(next,app));
    FILE *installed=_wfopen(app,L"rb");assert(installed && fgetc(installed)==2);fclose(installed);
    assert(DeleteFileW(app) && RemoveDirectoryW(root));
}

static void upgradeOptions(void) {
    WCHAR cmd[MAX_PATH*3];
    assert(setupCommand(L"C:\\下载目录\\更新包.exe",L"D:\\My Apps\\OrbitHub\\MonitorInput.exe",cmd,_countof(cmd)));
    assert(!wcscmp(cmd,L"\"C:\\下载目录\\更新包.exe\" /SILENT /SP- /SUPPRESSMSGBOXES /NORESTART /DIR=\"D:\\My Apps\\OrbitHub\""));
    assert(!setupCommand(L"app.exe",L"MonitorInput.exe",cmd,_countof(cmd)));
    assert(!setupCommand(L"app.exe",L"C:\\Apps\\MonitorInput.exe",cmd,8));
    assert(Update_CompareVersion("3.1.0","3.1.0-beta.1")>0);
    assert(Update_CompareVersion("3.1.0","3.0.2")>0);
}

static void limited(enum Endpoint route,const WCHAR *path,Response *r) {
    if (route==RAW) r->status=403;
    else fetch(route,path,r);
}

int main(int argc,char **argv) {
    if (argc==1) { versions();redirects();channels();downloads();upgradeOptions();replaceBuildTest();return 0; }
    int fallback=!strcmp(argv[1],"--live");
    if (!fallback && strcmp(argv[1],"--online")) return 1;
    UpdateOnlineInfo info;
    time_t retry=0;
    if (!checkLatest("0.0.0",&info,fallback?limited:fetch,&retry) || !info.hasUpdate ||
        !info.isSetup || (fallback && !info.viaApi)) return 2;
    printf("Latest release via %s: %s\n",info.viaApi?"Contents API":"raw channel",info.tag);
    if (argc>2 && strcmp(info.tag,argv[2])) return 3;
    WCHAR dest[MAX_PATH];
    if (!Update_Download(&info,dest,MAX_PATH)) return 4;
    printf("Verified SHA-256 of Windows installer for %s. Not installed.\n",info.tag);
    return DeleteFileW(dest) ? 0 : 5;
}
