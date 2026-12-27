/* GEM Audio - Invictus. Client and editor only, GoH 1.069, Miles 9.3y.
   Native buffer choices and per-file limits. See presets.h and copies.h. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include <stdarg.h>
#include <string.h>
#define AUDIO_VERSION "0.2.0"

typedef unsigned char byte_t;
typedef void *(*OpenDriver)(int,int,int,unsigned);
typedef void (*SetDistance)(void *,float);
typedef int64_t (*GetPref)(unsigned);
typedef int64_t (*SetPref)(unsigned,int64_t);
typedef struct {
    DWORD stamp, size, store, alloc, getdriver, open1, open2, distance, table;
} Build;
static const Build game = {0x6afc6d57,0x1737000,0x4dfe55,0x4dd550,0x4e2ed0,0x4e2cc6,0x4e2d0d,0x4e0129,0x10f1a80};
static const Build editor = {0x6afc6e14,0x1557000,0x37980e,0x376d00,0x37c7f0,0x37c5d8,0x37c617,0x379b29,0xf4d6c0};

typedef struct { uintptr_t begin, end, limit; } Handles;
typedef struct { float share[5]; int max[5]; } Mix;
typedef struct {
    int *count, *ambient, *media;
    void **driver;
    Handles *mainPool, *ambientPool;
    Mix *mix;
    void **openSlot, **distanceSlot;
    OpenDriver open;
    SetDistance distance;
    GetPref get;
    SetPref set;
} Engine;
static Engine g;
static int channels, fill, changedPref, basePref, copies;
static float savedShare, appliedShare;
static WCHAR logPath[1024];

static void note(const char *fmt, ...) {
    char text[640];
    va_list args;
    va_start(args,fmt);
    int n = vsnprintf(text,sizeof text-3,fmt,args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof text-3 || !logPath[0]) return;
    text[n++]='\r'; text[n++]='\n';
    HANDLE f=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                         NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f!=INVALID_HANDLE_VALUE) {
        DWORD put;
        WriteFile(f,text,(DWORD)n,&put,NULL);
        CloseHandle(f);
    }
}

static void settings(const WCHAR *path) {
    WCHAR value[48];
    GetPrivateProfileStringW(L"Audio",L"MaxCopies",L"6",value,48,path);
    copies = (value[0]>=L'3' && value[0]<=L'8' && !value[1]) ? value[0]-L'0' : 3;
    GetPrivateProfileStringW(L"Audio",L"FillUnused",L"0",value,48,path);
    fill = !wcscmp(value,L"1");
}

static int used(const Handles *p) {
    if (p->end < p->begin || p->limit < p->end || (p->end-p->begin)%8 ||
        p->end-p->begin > 4096*8) return -1;
    return (int)((p->end - p->begin)/8);
}
static int quota(int k, int total) {
    float n = g.mix->share[k]*total;
    if (!(n>=0 && n<=1024)) return -1;
    if (n < 1) n=1;
    if (n > g.mix->max[k]) n=(float)g.mix->max[k];
    return (int)(n+0.5f);
}
static int invictusMix(void) {
    static const int pct[]={70,20,2,6,2}, cap[]={1000,1000,1,4,2};
    for (int i=0;i<5;i++) {
        float d = g.mix->share[i]-pct[i]*0.01f;
        if (!(d>=-0.00001f && d<=0.00001f) || g.mix->max[i]!=cap[i]) return 0;
    }
    return 1;
}

/* Called after the normal close and before either the requested device or
   GEM's own stereo fallback. Preference 3 is read when Miles opens the driver. */
static void *open_audio(int hz,int bits,int speakers,unsigned flags) {
    if (appliedShare && g.mix->share[0]==appliedShare) g.mix->share[0]=savedShare;
    appliedShare=0;
    if (changedPref && g.get(3)==changedPref) g.set(3,basePref);
    changedPref=0;
    int64_t old=g.get(3);
    int a=*g.ambient, m=*g.media;
    channels=(*g.count==96 || *g.count==128)?*g.count:0;
    if (!channels || a<0 || a>32 || m<0 || m>32 ||
        old<1 || old>512 || *g.driver || used(g.mainPool)!=0 || used(g.ambientPool)!=0)
        return g.open(hz,bits,speakers,flags);

    int needed=channels+a+m+1;
    if (old<needed) {
        g.set(3,needed);
        if (g.get(3)!=needed) {
            g.set(3,old);
            note("Miles refused %d, using original settings",needed);
            return g.open(hz,bits,speakers,flags);
        }
        changedPref=needed;
        basePref=(int)old;
    }
    void *driver=g.open(hz,bits,speakers,flags);
    if (!driver) {
        if (changedPref) g.set(3,old);
        changedPref=0;
        note("Device open failed at %d, retrying original settings",needed);
        return g.open(hz,bits,speakers,flags);
    }
    *g.count=channels;
    note("Buffers %d main, %d ambient, %d media, 1 reserved. Miles=%d, %d Hz, speakers=%d",
         channels,a,m,(int)g.get(3),hz,speakers);
    return driver;
}

/* GEM calls this immediately after building both free lists. Check actual
   vector lengths, not just the preference or requested count. */
static void check_pools(void *driver,float scale) {
    g.distance(driver,scale);
    if (!driver || driver!=*g.driver) return;
    int mainCount=used(g.mainPool), ambientCount=used(g.ambientPool), n=*g.count;
    if (mainCount!=n || ambientCount!=*g.ambient || n<1 || n>128) {
        note("WARNING allocated main=%d/%d ambient=%d/%d",mainCount,n,ambientCount,*g.ambient);
        return;
    }
    if (fill && n==channels && channels && invictusMix()) {
        int effects=n;
        for (int i=1;i<5;i++) effects-=quota(i,n);
        if (effects>quota(0,n) && effects<=n) {
            savedShare=g.mix->share[0];
            appliedShare=(float)effects/n;
            g.mix->share[0]=appliedShare;
        }
    }
    note("Allocated main=%d ambient=%d. Limits effects=%d emotions=%d speech=%d environment=%d main_environment=%d",
         mainCount,ambientCount,quota(0,n),quota(1,n),quota(2,n),quota(3,n),quota(4,n));
}

static void *relative(byte_t *end) {
    int32_t disp;
    memcpy(&disp,end-4,sizeof disp);
    return (void *)((uintptr_t)end+(intptr_t)disp);
}
static int image_ok(byte_t *base,DWORD timestamp,DWORD size) {
    if (!base) return 0;
    const IMAGE_DOS_HEADER *h=(const void *)base;
    const IMAGE_NT_HEADERS64 *n=(const void *)(base+h->e_lfanew);
    return h->e_magic==IMAGE_DOS_SIGNATURE && n->Signature==IMAGE_NT_SIGNATURE &&
           n->FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 &&
           n->FileHeader.TimeDateStamp==timestamp && n->OptionalHeader.SizeOfImage==size;
}
static int find_audio(byte_t *base,const Build *b,HMODULE mss) {
    if (!image_ok(base,b->stamp,b->size) || !image_ok((byte_t *)mss,0x56be5569,0x90000)) return 0;
    byte_t *p=base+b->alloc, *d=base+b->getdriver, *s=base+b->store;
    byte_t *o=base+b->open1, *f=base+b->open2, *after=base+b->distance;
    int isEd=b==&editor;
    if (memcmp(p+0x12,"\xb9\x03\0\0\0\x48\x89\x7c\x24\x20\xff\x15",12) ||
        memcmp(p+0x30,"\x2b\xc2\x2b\x05",4) || memcmp(p+0x38,"\xff\xc8\x85\xc9\x0f\x48\xcf\x3b\xc1\x0f\x4c\xc8\x89\x0d",14) ||
        memcmp(s,"\x89\x05",2) || memcmp(d,"\x48\x8b\x05",3) || d[7]!=0xc3 ||
        memcmp(o,"\xff\x15",2) || memcmp(f,"\xff\x15",2) || memcmp(after,"\xff\x15",2) ||
        after[-29]!=0xe8 || relative(after-24)!=p || relative(p+9)!=d ||
        *(int *)(base+b->table+8)!=16 || *(int *)(base+b->table+24)!=32 ||
        *(int *)(base+b->table+40)!=56 || *(uint64_t *)(base+b->table+48)!=0) return 0;
    g.count=relative(s+6);
    g.ambient=relative(p+0x30);
    g.media=relative(p+0x38);
    g.driver=relative(d+7);
    if ((byte_t *)g.count!=base+(isEd?0x1311308:0x149f478) ||
        g.count!=relative(p+0x28) || g.count!=relative(p+0x4a) ||
        g.ambient!=g.count+6 || g.media!=g.count-4 ||
        (byte_t *)g.driver!=base+(isEd?0x13d3108:0x149f588)) return 0;
    g.mix=(Mix *)((byte_t *)g.driver+0x28);
    g.mainPool=(Handles *)(base+(isEd?0x13d2ec0:0x1575a20));
    g.ambientPool=g.mainPool+1;
    if (relative(p+0x99)!=&g.mainPool->end || relative(p+0xbf)!=&g.ambientPool->end) return 0;
    g.openSlot=relative(o+6);
    g.distanceSlot=relative(after+6);
    if ((byte_t *)g.openSlot!=base+(isEd?0xe8cef0:0x100e038) || g.openSlot!=relative(f+6) ||
        (byte_t *)g.distanceSlot!=base+(isEd?0xe8cec8:0x100e010)) return 0;
    g.open=(OpenDriver)(void *)GetProcAddress(mss,"AIL_open_digital_driver");
    g.distance=(SetDistance)(void *)GetProcAddress(mss,"AIL_set_3D_distance_factor");
    g.get=(GetPref)(void *)GetProcAddress(mss,"AIL_get_preference");
    g.set=(SetPref)(void *)GetProcAddress(mss,"AIL_set_preference");
    return g.open && g.distance && g.get && g.set &&
           *g.openSlot==(void *)g.open && *g.distanceSlot==(void *)g.distance;
}

/* Both imports lie on the same page. Install the observer first. */
static int install(void) {
    DWORD prev,tmp;
    if (((uintptr_t)g.openSlot>>12)!=((uintptr_t)g.distanceSlot>>12) ||
        !VirtualProtect(g.openSlot,sizeof(void *),PAGE_READWRITE,&prev)) return 0;
    int ok=0;
    if (InterlockedCompareExchangePointer(g.distanceSlot,(void *)check_pools,(void *)g.distance)==(void *)g.distance) {
        ok=InterlockedCompareExchangePointer(g.openSlot,(void *)open_audio,(void *)g.open)==(void *)g.open;
        if (!ok) InterlockedCompareExchangePointer(g.distanceSlot,(void *)g.distance,(void *)check_pools);
    }
    if (!VirtualProtect(g.openSlot,sizeof(void *),prev,&tmp)) note("WARNING import page protection restore failed");
    return ok;
}
#include "presets.h"
#include "copies.h"
#ifndef AUDIO_TEST
BOOL WINAPI DllMain(HINSTANCE self,DWORD event,LPVOID unused) {
    (void)unused;
    if (event!=DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    WCHAR path[1024],config[1024];
    DWORD n=GetModuleFileNameW(NULL,path,1024);
    if (!n || n>=1024) return TRUE;
    WCHAR *name=wcsrchr(path,L'\\');
    if (!name) return TRUE;
    const Build *b=!_wcsicmp(name+1,L"call_to_arms.exe") ? &game :
                    !_wcsicmp(name+1,L"call_to_arms_ed.exe") ? &editor : NULL;
    if (!b) return TRUE;
    n=GetModuleFileNameW(self,path,1024);
    if (!n || n>=960 || !(name=wcsrchr(path,L'\\'))) return TRUE;
    name[1]=0;
    swprintf(logPath,1024,L"%lsgem_audio%ls.log",path,b==&editor?L"_editor":L"");
    wcscat(path,L"gem_audio.ini");
    n=GetEnvironmentVariableW(L"LOCALAPPDATA",config,1024);
    int custom=0;
    if (n && n<952) {
        wcscat(config,L"\\Indomitus Launcher\\gem_audio.ini");
        custom=GetFileAttributesW(config)!=INVALID_FILE_ATTRIBUTES;
    }
    settings(custom?config:path);
    note("GEM Audio " AUDIO_VERSION " %s config=%s MaxCopies=%d FillUnused=%d",
         b==&editor?"editor":"game",custom?"local":"embedded",copies,fill);
    byte_t *base=(byte_t *)GetModuleHandleW(NULL);
    if (find_audio(base,b,GetModuleHandleW(L"mss64.dll")) && install()) {
        if (add_presets(base,b)) note("Buffers menu installed: 16 32 64 96 128");
        else note("WARNING: original buffer menu retained");
        if (add_copies(base,b)) note("Per-file limit: %d, original timing filter retained",copies);
        else note("WARNING: original three-copy limit retained");
    } else note("Unsupported build or occupied audio imports, stock settings");
    return TRUE;
}
#endif
