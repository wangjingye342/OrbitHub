// update.c — 在线自动更新（WinHTTP） + 本地就地替换
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <string.h>
#include "update.h"

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

#define APP_EXE_NAME   L"MonitorInput.exe"
#define APP_NEW_NAME   L"MonitorInput.new.exe"
#define PROJECT        "/wangjingye342/OrbitHub"
#define RELEASES       PROJECT "/releases/"
#define CHANNEL_FILE   "channels/beta.txt"
#define GH_RAW_HOST    L"raw.githubusercontent.com"
#define GH_RAW_PATH    L"" PROJECT "/main/" CHANNEL_FILE
#define GH_API_HOST    L"api.github.com"
#define GH_API_PATH    L"/repos" PROJECT "/contents/" CHANNEL_FILE "?ref=main"
#define GH_WEB_HOST    L"github.com"
#define GH_PROJECT_ID  L"1510269644"
#define MAX_TAG        64

// exe 所在目录，带结尾反斜杠
static void exeDir(WCHAR *out, int cap) {
    DWORD n=GetModuleFileNameW(NULL,out,cap);
    WCHAR *s=n && n<(DWORD)cap ? wcsrchr(out,L'\\') : NULL;
    if(s)s[1]=0;else out[0]=0;
}

// 当前进程的 exe 文件名（不含路径）
static const WCHAR *selfName(void) {
    static WCHAR buf[MAX_PATH];
    GetModuleFileNameW(NULL, buf, MAX_PATH);
    const WCHAR *s = wcsrchr(buf, L'\\');
    return s ? s + 1 : buf;
}

// Parse the whole version, not just the numeric prefix. The channel and
// asset names must agree on one spelling for each version.
typedef struct { int part[4]; } Version;

static BOOL component(const char **input,int *value) {
    const char *p=*input;
    size_t n=strspn(p,"0123456789");
    if (!n || n>9 || (n>1 && *p=='0')) return FALSE;
    *value=0;
    for (size_t i=0;i<n;i++) *value=*value*10+(*p++-'0');
    *input=p;
    return TRUE;
}

static BOOL parseVersion(const char *p,BOOL requireTag,Version *v) {
    if (!p) return FALSE;
    if (*p=='v') p++;
    else if (requireTag) return FALSE;
    for (int i=0;i<3;i++) {
        if (i && *p++!='.') return FALSE;
        if (!component(&p,&v->part[i])) return FALSE;
    }
    v->part[3]=1000000000; // Stable sorts above every valid beta serial.
    if (!*p) return TRUE;
    if (strncmp(p,"-beta.",6)) return FALSE;
    p+=6;
    return component(&p,&v->part[3]) && v->part[3]>0 && !*p;
}

int Update_CompareVersion(const char *a,const char *b) {
    Version lhs,rhs;
    if (!parseVersion(a,FALSE,&lhs) || !parseVersion(b,FALSE,&rhs)) return 0;
    for (int i=0;i<4;i++) {
        if (lhs.part[i]!=rhs.part[i]) return lhs.part[i]>rhs.part[i] ? 1 : -1;
    }
    return 0;
}

static void assetName(char name[96],const char *version) {
    snprintf(name,96,"OrbitHub-Setup-%s.exe",version);
}

static void assetPath(WCHAR path[256],const char *tag,const char *name) {
    swprintf(path,256,L"" RELEASES "download/%hs/%hs",tag,name);
}

enum Endpoint { RAW, API, CHECKSUM, PACKAGE };
typedef struct {
    DWORD status, size;
    BYTE *body;
    time_t retryAt;
} Response;
typedef void (*Fetch)(enum Endpoint,const WCHAR *,Response *);

static BOOL releaseInfo(UpdateOnlineInfo *info,const char *current,const Response *r,BOOL api) {
    if (r->status!=200 || !r->body || !r->size || r->size>MAX_TAG+1) return FALSE;
    size_t n=r->size;
    if (r->body[n-1]=='\n') {
        n--;
        if (n && r->body[n-1]=='\r') n--;
    }
    UpdateOnlineInfo next={0};
    if (!n || n>=sizeof next.tag || memchr(r->body,0,n)) return FALSE;
    memcpy(next.tag,r->body,n);
    Version v;
    if (!parseVersion(next.tag,TRUE,&v) || !parseVersion(current,FALSE,&v)) return FALSE;
    strcpy(next.version,next.tag+1);
    next.viaApi=api;
    next.hasUpdate=Update_CompareVersion(next.version,current)>0;
    if (next.hasUpdate) {
        char name[96];
        WCHAR path[256];
        assetName(name,next.version);
        assetPath(path,next.tag,name);
        swprintf(next.url,512,L"https://github.com%ls",path);
        next.isSetup=TRUE;
    }
    *info=next;
    return TRUE;
}

static time_t retryTime(time_t now,const WCHAR *after,const WCHAR *reset) {
    WCHAR *end;
    long long seconds=wcstoll(after,&end,10);
    if (*end || seconds<=0 || seconds>86400) {
        SYSTEMTIME date;
        FILETIME stamp;
        seconds=0;
        if (*after && WinHttpTimeToSystemTime(after,&date) && SystemTimeToFileTime(&date,&stamp)) {
            ULARGE_INTEGER ticks;
            ticks.LowPart=stamp.dwLowDateTime;
            ticks.HighPart=stamp.dwHighDateTime;
            long long delta=(long long)(ticks.QuadPart/10000000)-11644473600LL-now;
            if (delta>0 && delta<=86400) seconds=delta;
        }
    }
    long long ts=wcstoll(reset,&end,10);
    if (!*end && ts>now && ts-now<=86400 && ts-now>seconds) seconds=ts-now;
    return now+(seconds ? seconds : 60)+1;
}

static HINTERNET openHttpSession(void) {
    HINTERNET h = WinHttpOpen(L"OrbitHub-Updater/3.0",
                              WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                              WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h) {
        h = WinHttpOpen(L"OrbitHub-Updater/3.0",
                        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                        WINHTTP_NO_PROXY_NAME,
                        WINHTTP_NO_PROXY_BYPASS, 0);
    }
    return h;
}

// Never enable automatic redirects. Only a pinned OrbitHub download may
// follow a single GitHub-signed asset URL for the same numeric repository.
// The query is opaque and must not be decoded, logged, or persisted.
static BOOL assetRedirect(const WCHAR *url,const WCHAR **host,const WCHAR **path) {
    static const WCHAR *hosts[]={L"release-assets.githubusercontent.com",
        L"objects.githubusercontent.com",L"github-releases.githubusercontent.com"};
    static const WCHAR *prefixes[]={
        L"/github-production-release-asset/" GH_PROJECT_ID L"/",
        L"/github-production-release-asset-2e65be/" GH_PROJECT_ID L"/"};
    if (!url || wcsncmp(url,L"https://",8)) return FALSE;
    const WCHAR *domain=url+8,*resource=wcschr(domain,L'/');
    if (!resource) return FALSE;
    const WCHAR *server=NULL;
    for (size_t i=0;i<sizeof hosts/sizeof *hosts;i++) {
        size_t n=wcslen(hosts[i]);
        if ((size_t)(resource-domain)==n && !_wcsnicmp(domain,hosts[i],n)) server=hosts[i];
    }
    if (!server) return FALSE;
    const WCHAR *id=NULL;
    for (size_t i=0;i<sizeof prefixes/sizeof *prefixes;i++) {
        size_t n=wcslen(prefixes[i]);
        if (!wcsncmp(resource,prefixes[i],n)) id=resource+n;
    }
    if (!id || wcscspn(id,L"?")!=36) return FALSE;
    for (int i=0;i<36;i++) {
        if (i==8 || i==13 || i==18 || i==23) {
            if (id[i]!='-') return FALSE;
        } else if (!wcschr(L"0123456789abcdefABCDEF",id[i])) return FALSE;
    }
    for (const WCHAR *q=id+36;*q;q++)
        if (*q<=32 || *q>=127 || *q=='#' || *q=='\\') return FALSE;
    *host=server;
    *path=resource;
    return TRUE;
}

static BOOL readResponse(HINTERNET request,Response *r,DWORD limit) {
    DWORD cap=0;
    for (;;) {
        BYTE buf[32768];
        DWORD n=0;
        if (!WinHttpReadData(request,buf,sizeof buf,&n)) return FALSE;
        if (!n) break;
        if (n>limit-r->size) return FALSE;
        if (r->size+n>cap) {
            cap=cap?cap*2:sizeof buf;
            if (cap>limit) cap=limit;
            BYTE *data=realloc(r->body,(size_t)cap+1);
            if (!data) return FALSE;
            r->body=data;
        }
        memcpy(r->body+r->size,buf,n);
        r->size+=n;
    }
    if (!r->size) return FALSE;
    r->body[r->size]=0;
    return TRUE;
}

static void fetch(enum Endpoint route,const WCHAR *path,Response *r) {
    HINTERNET session=openHttpSession(),connect=NULL,request=NULL;
    if (!session) return;
    BOOL asset=route==CHECKSUM || route==PACKAGE;
    int timeout=route==PACKAGE ? 60000 : (asset ? 12000 : 6000);
    WinHttpSetTimeouts(session,5000,6000,timeout,timeout);
    const WCHAR *host=route==RAW ? GH_RAW_HOST : route==API ? GH_API_HOST : GH_WEB_HOST;
    WCHAR location[4096];
    for (int hop=0;hop<2;hop++) {
        connect=WinHttpConnect(session,host,INTERNET_DEFAULT_HTTPS_PORT,0);
        if (!connect) break;
        request=WinHttpOpenRequest(connect,L"GET",path,NULL,WINHTTP_NO_REFERER,
                                   WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH);
        if (!request) break;
        DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(request,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof policy)) break;
        const WCHAR *headers=route==API ? L"Accept: application/vnd.github.raw+json\r\n" : NULL;
        if (!WinHttpSendRequest(request,headers,headers?(DWORD)-1:0,NULL,0,0,0) ||
            !WinHttpReceiveResponse(request,NULL)) break;
        DWORD len=sizeof r->status;
        if (!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                                 NULL,&r->status,&len,NULL)) break;
        if (route==API && (r->status==403 || r->status==429)) {
            WCHAR after[48]=L"",reset[48]=L"";
            len=sizeof after;
            WinHttpQueryHeaders(request,WINHTTP_QUERY_CUSTOM,L"Retry-After",after,&len,NULL);
            len=sizeof reset;
            WinHttpQueryHeaders(request,WINHTTP_QUERY_CUSTOM,L"X-RateLimit-Reset",reset,&len,NULL);
            r->retryAt=retryTime(time(NULL),after,reset);
            break;
        }
        if (r->status==200) {
            DWORD limit=route==PACKAGE ? 64*1024*1024 : (asset ? 65536 : MAX_TAG+1);
            if (!readResponse(request,r,limit)) r->status=0;
            break;
        }
        if (!asset || hop || (r->status!=301 && r->status!=302 && r->status!=303 &&
                              r->status!=307 && r->status!=308)) break;
        len=sizeof location;
        if (!WinHttpQueryHeaders(request,WINHTTP_QUERY_LOCATION,NULL,location,&len,NULL) ||
            !assetRedirect(location,&host,&path)) break;
        WinHttpCloseHandle(request);request=NULL;
        WinHttpCloseHandle(connect);connect=NULL;
    }
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
}

static BOOL checkLatest(const char *current,UpdateOnlineInfo *info,Fetch get,time_t *retryAt) {
    if (!info) return FALSE;
    ZeroMemory(info,sizeof *info);
    if (!current || !retryAt) return FALSE;
    Response raw={0};
    get(RAW,GH_RAW_PATH,&raw);
    BOOL ok=releaseInfo(info,current,&raw,FALSE);
    free(raw.body);
    if (ok || time(NULL)<*retryAt) return ok;
    Response api={0};
    get(API,GH_API_PATH,&api);
    ok=releaseInfo(info,current,&api,TRUE);
    free(api.body);
    if (api.status==403 || api.status==429)
        *retryAt=api.retryAt ? api.retryAt : time(NULL)+60;
    return ok;
}

BOOL Update_CheckOnline(const char *currentVersion,UpdateOnlineInfo *out) {
    // Respect the API's backoff across restarts. A manual check still works
    // via the raw channel file throughout the cooldown.
    static const WCHAR key[]=L"Software\\MonitorInputSwitcher";
    static const WCHAR value[]=L"UpdateAPIRetry";
    ULONGLONG saved=0;
    DWORD size=sizeof saved;
    RegGetValueW(HKEY_CURRENT_USER,key,value,RRF_RT_REG_QWORD|RRF_ZEROONFAILURE,NULL,&saved,&size);
    time_t now=time(NULL);
    time_t retry=saved>(ULONGLONG)now && saved<=(ULONGLONG)now+86401 ? (time_t)saved : 0;
    BOOL ok=checkLatest(currentVersion,out,fetch,&retry);
    if (saved!=(ULONGLONG)retry) {
        saved=(ULONGLONG)retry;
        RegSetKeyValueW(HKEY_CURRENT_USER,key,value,REG_QWORD,&saved,sizeof saved);
    }
    return ok;
}

// SHA256SUMS.txt is generated alongside both packages in the release job.
// Reject ambiguous entries and check the exact asset before writing any EXE.
static BOOL checksum(const char *manifest,const char *name,BYTE hash[32]) {
    BOOL found=FALSE;
    while (*manifest) {
        size_t n=strcspn(manifest,"\r\n");
        if (n==66+strlen(name) && manifest[64]==' ' &&
            (manifest[65]==' ' || manifest[65]=='*') && !memcmp(manifest+66,name,n-66)) {
            if (found || strspn(manifest,"0123456789abcdefABCDEF")!=64) return FALSE;
            for (int i=0;i<32;i++) {
                char hex[3]={manifest[i*2],manifest[i*2+1],0};
                hash[i]=(BYTE)strtoul(hex,NULL,16);
            }
            found=TRUE;
        }
        manifest+=n;
        manifest+=strspn(manifest,"\r\n");
    }
    return found;
}

static BOOL verifiedPackage(const Response *file,const BYTE expected[32]) {
    if (file->status!=200 || !file->body || file->size<65536 ||
        file->body[0]!='M' || file->body[1]!='Z') return FALSE;
    BCRYPT_ALG_HANDLE alg=NULL;
    BYTE actual[32];
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,NULL,0)<0) return FALSE;
    BOOL ok=BCryptHash(alg,NULL,0,file->body,file->size,actual,sizeof actual)>=0 &&
            !memcmp(actual,expected,sizeof actual);
    BCryptCloseAlgorithmProvider(alg,0);
    return ok;
}

static BOOL savePackage(const Response *file,const char *version,WCHAR *outPath,int cap) {
    WCHAR dir[MAX_PATH]={0},dest[MAX_PATH]={0},part[MAX_PATH]={0};
    ULONG random=0;
    if (BCryptGenRandom(NULL,(BYTE *)&random,sizeof random,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0) return FALSE;
    DWORD count=GetTempPathW(MAX_PATH,dir);
    if (!count || count>=MAX_PATH) return FALSE;
    int n=swprintf(dest,MAX_PATH,L"%lsOrbitHub-Setup-%hs-%08lx.exe",dir,version,random);
    if (n<=0 || n>=MAX_PATH || n>=cap) return FALSE;
    n=swprintf(part,MAX_PATH,L"%ls.%08lx.part",dest,random);
    if (n<=0 || n>=MAX_PATH) return FALSE;
    HANDLE f=CreateFileW(part,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) return FALSE;
    DWORD written=0;
    BOOL ok=WriteFile(f,file->body,file->size,&written,NULL) && written==file->size;
    CloseHandle(f);
    if (!ok || !MoveFileExW(part,dest,0)) {
        DeleteFileW(part);
        return FALSE;
    }
    wcscpy(outPath,dest);
    return TRUE;
}

static BOOL download(const UpdateOnlineInfo *info,WCHAR *outPath,int cap,Fetch get) {
    if (!outPath || cap<=0) return FALSE;
    *outPath=0;
    Version version;
    if (!info || !info->hasUpdate || !info->isSetup ||
        !memchr(info->tag,0,sizeof info->tag) || !memchr(info->version,0,sizeof info->version) ||
        !wmemchr(info->url,0,sizeof info->url/sizeof *info->url) ||
        !parseVersion(info->tag,TRUE,&version) || strcmp(info->tag+1,info->version)) return FALSE;
    WCHAR path[256],expectedURL[512];
    char name[96];
    assetName(name,info->version);
    assetPath(path,info->tag,name);
    swprintf(expectedURL,512,L"https://github.com%ls",path);
    if (wcscmp(expectedURL,info->url)) return FALSE;
    assetPath(path,info->tag,"SHA256SUMS.txt");
    Response list={0};
    get(CHECKSUM,path,&list);
    BYTE expected[32];
    BOOL ok=list.status==200 && list.body && !memchr(list.body,0,list.size) &&
            checksum((char *)list.body,name,expected);
    free(list.body);
    if (!ok) return FALSE;

    assetPath(path,info->tag,name);
    Response file={0};
    get(PACKAGE,path,&file);
    ok=verifiedPackage(&file,expected) && savePackage(&file,info->version,outPath,cap);
    free(file.body);
    return ok;
}

BOOL Update_Download(const UpdateOnlineInfo *info,WCHAR *outPath,int cap) {
    return download(info,outPath,cap,fetch);
}

static BOOL setupCommand(const WCHAR *path,const WCHAR *current,WCHAR *cmd,int cap) {
    const WCHAR *slash=wcsrchr(current,L'\\');
    if(!slash || slash-current<3 || wcschr(path,L'"') || wcschr(current,L'"'))return FALSE;
    int n=swprintf(cmd,cap,L"\"%ls\" /SILENT /SP- /SUPPRESSMSGBOXES /NORESTART /DIR=\"%.*ls\"",
                   path,(int)(slash-current),current);
    return n>0 && n<cap;
}

BOOL Update_RunDownloaded(const WCHAR *path, BOOL isSetup) {
    if (!path || !path[0]) return FALSE;
    if (!isSetup) return Update_Launch(path);

    WCHAR cmd[MAX_PATH * 3],current[MAX_PATH];
    DWORD length=GetModuleFileNameW(NULL,current,MAX_PATH);
    if(!length || length>=MAX_PATH || !setupCommand(path,current,cmd,_countof(cmd)))return FALSE;

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    if (!CreateProcessW(path, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return FALSE;

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

// ---------------- 本地就地替换（兼容手动放 exe 的场景） ----------------

// 判断 name 是不是"候选的新版本"：以 MonitorInput 开头、.exe 结尾，但不是自己，也不是 Setup 安装包
static BOOL isCandidate(const WCHAR *name) {
    if (_wcsicmp(name, selfName()) == 0) return FALSE;
    if (_wcsicmp(name, APP_EXE_NAME) == 0) return FALSE;
    if (wcsstr(name, L"Setup") != NULL || wcsstr(name, L"setup") != NULL) return FALSE;
    size_t n = wcslen(name);
    if (n < 8) return FALSE;
    if (_wcsicmp(name + n - 4, L".exe") != 0) return FALSE;
    if (_wcsnicmp(name, L"MonitorInput", 12) != 0) return FALSE;
    return TRUE;
}

BOOL Update_FindNew(WCHAR *out, int cap) {
    WCHAR dir[MAX_PATH];
    if(!out || cap<2 || _wcsicmp(selfName(),APP_EXE_NAME))return FALSE;
    out[0]=0;
    exeDir(dir, MAX_PATH);
    if(!dir[0] || wcslen(dir)+_countof(APP_NEW_NAME)>MAX_PATH)return FALSE;

    // 优先认约定名
    WCHAR preferred[MAX_PATH];
    swprintf(preferred, MAX_PATH, L"%ls%ls", dir, APP_NEW_NAME);
    DWORD attrs=GetFileAttributesW(preferred);
    if (attrs!=INVALID_FILE_ATTRIBUTES && !(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))
        && isCandidate(APP_NEW_NAME) && wcslen(preferred)<(size_t)cap) {
        wcscpy(out,preferred);
        return TRUE;
    }

    // 其余情况：浏览器另存的 "MonitorInput (1).exe" 之类也认
    WCHAR pattern[MAX_PATH];
    swprintf(pattern, MAX_PATH, L"%lsMonitorInput*.exe", dir);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;

    BOOL found = FALSE;
    do {
        if(fd.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
        if(!isCandidate(fd.cFileName) || wcslen(dir)+wcslen(fd.cFileName)>=(size_t)cap)continue;
        swprintf(out,cap,L"%ls%ls",dir,fd.cFileName);
        found = TRUE;
        break;
    } while (FindNextFileW(h, &fd));

    FindClose(h);
    return found;
}

BOOL Update_Launch(const WCHAR *newPath) {
    if (!newPath || !newPath[0]) return FALSE;

    WCHAR self[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);

    WCHAR cmd[MAX_PATH * 3];
    swprintf(cmd, MAX_PATH * 3, L"\"%ls\" --apply-update %lu \"%ls\"",
             newPath, (unsigned long)GetCurrentProcessId(), self);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    // 助手进程从"新 exe"启动：这样它才有权把自己挪到目标位置
    if (!CreateProcessW(newPath, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return FALSE;

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

// The hand-delivered update is a sibling of the running application.
// Never remove the existing executable before a replacement has succeeded.
static BOOL replaceLocalBuild(const WCHAR *incoming,const WCHAR *target) {
    const WCHAR *a=wcsrchr(incoming,L'\\'),*b=wcsrchr(target,L'\\');
    if(!a || !b || a-incoming!=b-target || _wcsnicmp(incoming,target,a-incoming) ||
       !_wcsicmp(incoming,target) || _wcsicmp(b+1,APP_EXE_NAME))return FALSE;
    return MoveFileExW(incoming,target,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

int Update_ApplySelf(int argc, LPWSTR *argv) {
    if(argc!=4)return 1;
    WCHAR *end=NULL;
    DWORD pid=wcstoul(argv[2],&end,10);
    if(!pid || !end || *end || pid==GetCurrentProcessId())return 1;
    const WCHAR *target=argv[3];
    HANDLE h=OpenProcess(SYNCHRONIZE,FALSE,pid);
    if(h) {
        DWORD wait=WaitForSingleObject(h,20000);
        CloseHandle(h);
        if(wait!=WAIT_OBJECT_0)return 1;
    }
    WCHAR self[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,self,MAX_PATH);
    if(!len || len>=MAX_PATH)return 1;
    BOOL ok=FALSE;
    for(int i=0;i<25;i++) {
        if(replaceLocalBuild(self,target)){ok=TRUE;break;}
        Sleep(200);
    }

    if (!ok) {
        WCHAR msg[512];
        swprintf(msg, 512,
                 L"替换 %ls 失败。\n\n"
                 L"可能是权限不足或者文件被占用。\n"
                 L"可以手动退出程序后，把新下载的 exe 改名成 MonitorInput.exe 覆盖。",
                 target);
        MessageBoxW(NULL, msg, L"OrbitHub", MB_OK | MB_ICONERROR);
        return 1;
    }

    // 重启
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    if (CreateProcessW(target, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
    }
    MessageBoxW(NULL,L"已完成更新。请从开始菜单重新打开 OrbitHub。",L"OrbitHub",MB_ICONINFORMATION);
    return 1;
}
