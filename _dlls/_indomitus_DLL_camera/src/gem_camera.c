/* GEM Camera 0.1.0 | Invictus, game + editor 1.069.
   Register two native float settings beside camera speed. Only the final
   camera offsets and the existing two outline intensities are scaled. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include <string.h>
#include <math.h>

typedef unsigned char Byte;
typedef struct {
    DWORD stamp, size, field, floatFn, speedKey, fieldHash, fnHash;
    DWORD shakeSlot, shakeMethod, shakeLen, shakeHash;
    DWORD outlineSlot, outlineMethod, outlineHash, init, initLen, initHash, manager;
    DWORD optionsTable, destroy, reset, active, getterHash, speedHash;
} Layout;
static const Layout game = {
    0x6afc6d57,0x1737000,0x39350c,0xe57f0,0x1082308,0xb10d0ef8,0x696fb4c1,
    0x1120b00,0xa440d0,0x4d7,0xf2b00f7d,
    0x10465c8,0x1fa010,0x2dd2717c,0x1f8d90,0x6e,0x0db0e6a0,0x1564780,
    0x1082210,0x3980a0,0x392b00,0x708f30,0xab525b4a,0xda54d1c9
};
static const Layout editor = {
    0x6afc6e14,0x1557000,0x284dbc,0x12a850,0xee3b58,0x197589ce,0xbb945d07,
    0xf815f8,0x8c3a10,0x4cb,0x3427514f,
    0xeb7b10,0x170950,0xe0750284,0x16f6a0,0xc3,0x720f1dca,0x13c3c70,
    0xee3a48,0x287c20,0x2843b0,0x57a700,0x31b9d202,0x580e1860
};
static WCHAR logfile[1024];
static void note(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(line,sizeof line-3,fmt,ap);
    va_end(ap);
    if (n<0 || (size_t)n>=sizeof line-3 || !*logfile) return;
    line[n++]='\r'; line[n++]='\n';
    HANDLE f=CreateFileW(logfile,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f!=INVALID_HANDLE_VALUE) {
        DWORD done;
        WriteFile(f,line,(DWORD)n,&done,NULL);
        CloseHandle(f);
    }
}

typedef struct { float min,max; } Range;
typedef struct { uint64_t a,b; const Range *range; uint64_t flags; } Meta;
typedef void *(*FloatField)(void *,const char *,float **,const Meta *);
typedef void (*Event)(Byte *,const Byte *);
static FloatField field;
static const char *speedKey;
static Event oldShake,oldOutline;
static Byte *manager;
typedef struct { float shake,outline; } Values;
typedef struct Entry {
    Byte *owner;
    Values values;
    struct Entry *next;
} Entry;
static Entry *entries;
static SRWLOCK guard=SRWLOCK_INIT;
static Byte *(*getOptions)(void);
static void *(*oldDestroy)(Byte *,unsigned);
static void (*oldReset)(Byte *);
static const Values defaults={1,1};
static Values current={1,1};

static int active(Byte *owner) {
    Byte *options=getOptions();
    return options && *(Byte **)(options+0x40)==owner;
}
/* Each eGameOptionsServer owns its own pair. The menu needs a separate
   snapshot to restore the last applied values on Cancel. */
static Entry *lookup(Byte *owner) {
    for (Entry *e=entries;e;e=e->next) if (e->owner==owner) return e;
    Entry *e=HeapAlloc(GetProcessHeap(),0,sizeof *e);
    if (e) {
        *e=(Entry){owner,defaults,entries};
        entries=e;
    }
    return e;
}
static void *destroy(Byte *owner,unsigned flags) {
    AcquireSRWLockExclusive(&guard);
    for (Entry **p=&entries;*p;p=&(*p)->next) if ((*p)->owner==owner) {
        Entry *e=*p;
        *p=e->next;
        HeapFree(GetProcessHeap(),0,e);
        break;
    }
    ReleaseSRWLockExclusive(&guard);
    return oldDestroy(owner,flags);
}
static void publish(Byte *owner,Values value) {
    if (active(owner) && memcmp(&current,&value,sizeof value)) {
        current=value;
        note("Options shake=%.3f outline=%.3f",value.shake,value.outline);
    }
}
static void reset(Byte *owner) {
    oldReset(owner);
    AcquireSRWLockExclusive(&guard);
    Entry *e=lookup(owner);
    if (e) e->values=defaults;
    publish(owner,defaults);
    ReleaseSRWLockExclusive(&guard);
}
static Values read_values(void) {
    AcquireSRWLockShared(&guard);
    Values value=current;
    ReleaseSRWLockShared(&guard);
    return value;
}
static const Range shakeRange={0,2}, outlineRange={0,1};
static float limit(float v,float max) { return isfinite(v) ? (v<0?0:v>max?max:v) : 1.0f; }

/* The serializer also drives the GUI property editor and its Apply/Cancel snapshots. */
static void *settings(void *result,void *unused,float **speed,const Meta *meta) {
    (void)unused;
    Byte *owner=(Byte *)*speed-0x100;
    Meta m=*meta;
    void *r=field(result,speedKey,speed,meta);
    AcquireSRWLockExclusive(&guard);
    Entry *e=lookup(owner);
    ReleaseSRWLockExclusive(&guard);
    if (!e) return r;
    uint64_t scratch=0;
    float *v=&e->values.shake;
    m.range=&shakeRange;
    field(&scratch,"shake_strength",&v,&m);
    scratch=0;
    v=&e->values.outline;
    m.range=&outlineRange;
    field(&scratch,"outline_strength",&v,&m);
    e->values.shake=limit(e->values.shake,2);
    e->values.outline=limit(e->values.outline,1);
    AcquireSRWLockExclusive(&guard);
    publish(owner,e->values);
    ReleaseSRWLockExclusive(&guard);
    return r;
}

enum { FRAME=0xfd4 };
static void shake_event(Byte *self,const Byte *ev) {
    unsigned id=*(const unsigned *)(ev+8);
    oldShake(self,ev);
    if (id!=FRAME || !*(DWORD *)(self+0x24)) return;
    float amount=read_values().shake;
    if (amount==1) return;
    float *xyz=(float *)(self+0x14);
    xyz[0]*=amount; xyz[1]*=amount; xyz[2]*=amount;
    *(float *)(self+0x2c)*=amount;
    static int logged;
    if (!logged) {
        logged=1;
        note("First active shake scaled by %.3f",amount);
    }
}
typedef struct {float regular,emphasis;} Pair;
static Pair raw,previous;
static int seen;
static void outline_event(Byte *self,const Byte *ev) {
    unsigned id=*(const unsigned *)(ev+8);
    oldOutline(self,ev);
    if (id!=FRAME || self!=manager || !self[0x46]) return;
    Pair now;
    memcpy(&now,self+0xdc,sizeof now);
    if (!seen || memcmp(&now,&previous,sizeof now)) {
        raw=now;
        seen=1;
        note("Outline base %.3f %.3f",raw.regular,raw.emphasis);
    }
    float amount=read_values().outline;
    previous=(Pair){raw.regular*amount,raw.emphasis*amount};
    if (memcmp(&now,&previous,sizeof now)) {
        memcpy(self+0xdc,&previous,sizeof previous);
        note("Outline applied %.3f %.3f",previous.regular,previous.emphasis);
    }
}

static uint32_t hash32(const Byte *p,unsigned n) {
    uint32_t h=2166136261u;
    while (n--) h=(h^*p++)*16777619u;
    return h;
}
static int exchange(void **slot,void *from,void *to) {
    DWORD saved,tmp;
    if (!VirtualProtect(slot,8,PAGE_READWRITE,&saved)) return 0;
    void *got=InterlockedCompareExchangePointer(slot,to,from);
    if (!VirtualProtect(slot,8,saved,&tmp)) note("Could not restore vtable page protection");
    return got==from;
}
static int install(Byte *base,const Layout *b) {
    const IMAGE_DOS_HEADER *dos=(const void *)base;
    const IMAGE_NT_HEADERS64 *nt=(const void *)(base+dos->e_lfanew);
    if (nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.TimeDateStamp!=b->stamp ||
        nt->OptionalHeader.SizeOfImage!=b->size) return 0;
    Byte *site=base+b->field;
    void **a=(void **)(base+b->shakeSlot), **o=(void **)(base+b->outlineSlot);
    void **tab=(void **)(base+b->optionsTable);
    if (tab[0]!=base+b->destroy || tab[6]!=base+b->reset ||
        hash32(base+b->active,0x21)!=b->getterHash || hash32(site-0x76,0x7e)!=b->speedHash) return 0;
    getOptions=(Byte *(*)(void))(base+b->active);
    oldDestroy=(void *(*)(Byte *,unsigned))tab[0];
    oldReset=(void (*)(Byte *))tab[6];
    speedKey=(const char *)(base+b->speedKey);
    if (hash32(site-8,28)!=b->fieldHash || hash32(base+b->floatFn,48)!=b->fnHash ||
        strcmp(speedKey,"camera_speed_third_person") ||
        hash32(base+b->shakeMethod,b->shakeLen)!=b->shakeHash ||
        hash32(base+b->outlineMethod,0xc1)!=b->outlineHash ||
        hash32(base+b->init,b->initLen)!=b->initHash ||
        *a!=base+b->shakeMethod || *o!=base+b->outlineMethod) return 0;
    field=(FloatField)(base+b->floatFn);
    manager=base+b->manager;
    oldShake=(Event)*a;
    oldOutline=(Event)*o;
    /* Retain the existing output slot, field pointer and descriptor. The wrapper
       supplies the original key and calls the same float writer for each row. */
    Byte op[16]={0x48,0x8d,0x4d,0x67,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0};
    uintptr_t proc=(uintptr_t)settings;
    memcpy(op+6,&proc,sizeof proc);
    DWORD saved,tmp;
    if (!VirtualProtect(site,sizeof op,PAGE_EXECUTE_READWRITE,&saved)) return 0;
    struct Change {void **at,*from,*to;} changes[]={
        {a,(void *)oldShake,(void *)shake_event},
        {o,(void *)oldOutline,(void *)outline_event},
        {tab,(void *)oldDestroy,(void *)destroy},
        {tab+6,(void *)oldReset,(void *)reset}
    };
    int done=0, count=sizeof changes/sizeof *changes;
    while (done<count && exchange(changes[done].at,changes[done].from,changes[done].to)) ++done;
    int ok=done==count;
    if (ok) {
        memcpy(site,op,sizeof op);
        FlushInstructionCache(GetCurrentProcess(),site,sizeof op);
    } else while (done) {
        --done;
        exchange(changes[done].at,changes[done].to,changes[done].from);
    }
    if (!VirtualProtect(site,sizeof op,saved,&tmp)) note("Could not restore code page protection");
    return ok;
}
#ifndef CAMERA_TEST
BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,LPVOID unused) {
    (void)unused;
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    WCHAR path[1024];
    DWORD n=GetModuleFileNameW(NULL,path,1024);
    if (!n || n>=1024) return TRUE;
    WCHAR *name=wcsrchr(path,L'\\');
    if (!name) return TRUE;
    const Layout *b=!_wcsicmp(name+1,L"call_to_arms.exe")?&game:
                    !_wcsicmp(name+1,L"call_to_arms_ed.exe")?&editor:NULL;
    if (!b) return TRUE;
    n=GetModuleFileNameW(self,path,1024);
    if (!n || n>=960 || !(name=wcsrchr(path,L'\\'))) return TRUE;
    name[1]=0;
    swprintf(logfile,1024,L"%lsgem_camera%ls.log",path,b==&editor?L"_editor":L"");
    int ok=install((Byte *)GetModuleHandleW(NULL),b);
    note("GEM Camera 0.1.0 %s | %s",b==&editor?"editor":"game",ok?"Game options, shake and outlines ON":"unsupported or occupied, leaving stock");
    return TRUE;
}
#endif
