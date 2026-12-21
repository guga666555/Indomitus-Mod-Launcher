/* Invictus - GEM TargetProfile, GoH x64 1.069
 * Only the MatchAmmo and selector {class} calls borrow the class name from ammo.set.
 * The {weapon} caller needs the rest of the actor's target record and stays native.
 * Entity, name and ammo table pointers are never cached between queries. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#define TP_VERSION "0.2"
typedef uint8_t byte_t;
typedef byte_t *(*Getter)(byte_t *);
typedef struct {
    byte_t *base, *text, *end, *data, *data_end;
    byte_t *ammo, *selector, *weapon, *table;
    Getter get;
} Engine;
static Engine eng;
/* Diagnostic keys only. No limit on how many profiles can be used. */
enum { AMMO_HIT, SELECTOR_HIT, MISSING, AMBIGUOUS, LOG_KINDS };
static volatile LONG64 seen[LOG_KINDS][32];
static char log_path[MAX_PATH];

static void note(const char *fmt, ...)
{
    if (!log_path[0]) return;
    FILE *f = fopen(log_path, "a");
    if (!f) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(f, "%02u:%02u:%02u.%03u [GEM TargetProfile] ", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    va_list ap;
    va_start(ap,fmt);
    vfprintf(f,fmt,ap);
    va_end(ap);
    fputc('\n',f);
    fclose(f);
}

static byte_t *ptr(const void *at) { byte_t *v; memcpy(&v,at,8); return v; }
static uint64_t u64(const void *at) { uint64_t v; memcpy(&v,at,8); return v; }
static byte_t *rel(byte_t *end) {
    int32_t d; memcpy(&d,end-4,4);
    return (byte_t *)((uintptr_t)end + (intptr_t)d);
}
static int valid_vector(byte_t *b, byte_t *e, size_t stride)
{
    uintptr_t n = (uintptr_t)e - (uintptr_t)b;
    return b && n && n <= stride * 4096 && n % stride == 0;
}

/* GEM name = equality key at +0, MSVC std::string at +40h. Short and
   heap-backed names both occur (target_terminator already needs the heap). */
static const char *text_of(const byte_t *nm)
{
    uint64_t cap=u64(nm+0x58);
    if (u64(nm+0x50)>cap) return NULL;
    return (const char *)(cap>15 ? ptr(nm+0x40) : nm+0x40);
}
static int named(const byte_t *nm, const char *word, size_t n)
{
    if (u64(nm+0x50)!=n) return 0;
    const char *s=text_of(nm);
    return s && !memcmp(s,word,n);
}

static int first_event(unsigned kind, uint64_t id)
{
    LONG64 key=(LONG64)(id ? id : UINT64_MAX);
    for (unsigned i=0;i<32;i++) {
        volatile LONG64 *slot=&seen[kind][i];
        LONG64 old=__atomic_load_n(slot,__ATOMIC_RELAXED);
        if (!old) old=InterlockedCompareExchange64(slot,key,0);
        if (!old) return 1;
        if (old==key) break;
    }
    return 0;
}

/* Look up the suffix directly in the current engine table. Its numeric key
   differs from the key of the prefixed tag. Require a real default list:
   GEM can leave a final empty-tag row even in a list without any ammo. */
static byte_t *lookup(const char *word, size_t n)
{
    byte_t *cl=ptr(eng.table), *last=ptr(eng.table+8);
    if (!valid_vector(cl,last,0x80)) return NULL;
    for (; cl!=last; cl+=0x80) {
        if (cl[0x60] || !named(cl,word,n)) continue;
        byte_t *row=ptr(cl+0x68), *end=ptr(cl+0x70);
        if (!valid_vector(row,end,0x398)) return NULL;
        for (;row!=end;row+=0x398)
            if (valid_vector(ptr(row+0x318),ptr(row+0x320),0x60)) return cl;
        return NULL;
    }
    return NULL;
}

static byte_t *profile(byte_t *ti, unsigned path)
{
    byte_t *native = eng.get(ti);
    if (!native || !(ti[0x14] & 1)) return native;
    byte_t *target = ptr(ti+0x18);
    if (!target || !(target[0x30] & 4)) return native;
    byte_t *tc = target + 0x1d0;
    if (ptr(tc+0x308)!=tc || ptr(tc+0x310)!=tc) return native;
    byte_t *tag = ptr(tc+0x318), *end = ptr(tc+0x320);
    if (!valid_vector(tag,end,0x60)) return native;
    const byte_t *marine=NULL, *requested=NULL;
    int conflict=0;
    for (;tag!=end;tag+=0x60) {
        size_t n=u64(tag+0x50);
        if (n<7 || n>INT_MAX) continue;
        const char *s=text_of(tag);
        if (!s) continue;
        if (n==8 && !memcmp(s,"astartes",8)) marine=tag;
        if (memcmp(s,"target_",7)) continue;
        if (!requested) requested=tag;
        else if (!named(requested,s,n)) conflict=1;
    }
    if (!requested && !marine) return native;
    byte_t *cl=NULL;
    unsigned id=(unsigned)(uint32_t)u64(target+0xc0);
    if (conflict) {
        /* Breed and saved entity tag order need not agree. Never pick by order. */
        if (first_event(AMBIGUOUS,1))
            note("WARNING multiple target_ tags on target id %u, using normal profile",id);
    } else if (requested) {
        const char *s=text_of(requested);
        size_t n=u64(requested+0x50);
        if (n>7) cl=lookup(s+7,n-7);
        if (!cl && first_event(MISSING,u64(requested)))
            note("WARNING %.*s needs a nonempty default in ammo.set, using normal profile (target id %u)",
                 (int)n,s,id);
    }
    if (!cl && marine && named(native,"human",5)) {
        cl=lookup("astartes",8);
        if (!cl && first_event(MISSING,u64(marine)))
            note("WARNING missing default astartes list in ammo.set, keeping native class");
    }
    if (!cl) return native;
    if (first_event(path,u64(cl)))
        note("%s: first match -> %.*s, target id %u",path ? "selector" : "ammo",
             (int)u64(cl+0x50),text_of(cl),id);
    return cl;
}

static byte_t *ammo_class(byte_t *ti) { return profile(ti,0); }
static byte_t *selector_class(byte_t *ti) { return profile(ti,1); }

#define MATCH(p, literal) (!memcmp((p),(literal),sizeof(literal)-1))
static int inside(const Engine *e, const byte_t *p, size_t n)
{
    return (uintptr_t)p >= (uintptr_t)e->text && (uintptr_t)p <= (uintptr_t)e->end - n;
}

static const char *find_engine(byte_t *base, Engine *e)
{
    *e = (Engine){.base=base};
    IMAGE_NT_HEADERS64 *pe = (void *)(base+((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(pe);
    for (unsigned i=0; i<pe->FileHeader.NumberOfSections; ++i,++sec) {
        byte_t *a=base+sec->VirtualAddress, *z=a+sec->Misc.VirtualSize;
        if (!strncmp((char *)sec->Name,".text",8)) {e->text=a; e->end=z;}
        if (!strncmp((char *)sec->Name,".data",8)) {e->data=a; e->data_end=z;}
    }
    if (!e->text || !e->data) return "no executable sections";
    /* Target getter, excluding only the RIP displacement of the non-actor fallback.
       Confirm entity tags independently from the engine's 'add tags from entity' loop. */
    byte_t *get=NULL, *tags=NULL;
    for (byte_t *p=e->text; p<=e->end-54; ++p) {
        if (*p!=0x48) continue;
        if (MATCH(p,"\x48\x85\xc9\x74\x2e\xf6\x41\x14\x01\x74\x10\x48\x8b\x41\x18"
                    "\x48\x85\xc0\x74\x1f\x48\x05\xe8\x0d\0\0\xc3\xf7\x41\x10\0\0\0\x10"
                    "\xb8\0\0\0\0\x48\x8d\x0d") &&
            MATCH(p+46,"\x48\x0f\x45\xc1\xc3\x33\xc0\xc3")) {
            if (get) return "ambiguous target getter";
            get=p;
        }
        if (MATCH(p,"\x48\x8b\x13\x48\x8b\xce\x48\x81\xc2\xd0\x01\0\0\xe8") &&
            MATCH(p+18,"\x48\x83\xc3\x08\x48\x3b\xdf\x75\xe5")) {
            if (tags) return "ambiguous tag loop";
            tags=rel(p+18);
        }
    }
    if (!get) return "unknown target getter";
    if (!inside(e,tags,33) || !MATCH(tags+16,"\x48\x8b\x9a\x18\x03\0\0\x4c\x8b\xf1\x48\x8b\xba\x20\x03\0\0"))
        return "unknown entity tag layout";
    e->get=(Getter)get;
    for (byte_t *p=e->text+16; p<=e->end-64; ++p) {
        if (*p!=0xe8 || rel(p+5)!=get) continue;
        if (MATCH(p-12,"\x4c\x8b\xe9\x0f\x29\x74\x24\x20\x48\x8b\x49\x10") &&
            MATCH(p+5,"\x48\x89\x84\x24\x80\0\0\0\x48\x8b\xc8\x48\x85\xc0\x0f\x84") &&
            MATCH(p+25,"\x48\x8b\x1d") && MATCH(p+32,"\x48\x8b\x05")) {
            if (e->ammo) return "ambiguous ammo call";
            e->ammo=p;
        } else if (MATCH(p-9,"\x4c\x03\xc9\x41\xff\xe1\x48\x8b\xcb") && MATCH(p+5,"\x48\x85\xc0\x0f\x84") &&
                   MATCH(p+14,"\x48\x8d\x4f\x10\x48\x8b\xd0\x48\x8b\x5c\x24\x58\x48\x83\xc4\x40\x5f\xe9")) {
            if (e->selector) return "ambiguous class call";
            e->selector=p;
        } else if (MATCH(p+5,"\x48\x85\xc0\x74\x27\x48\x8b\x88\x80\x03\0\0\x48\x39\x88\x78\x03\0\0")) {
            if (e->weapon) return "ambiguous weapon call";
            e->weapon=p;
        }
    }
    if (!e->ammo || !e->selector || !e->weapon) return "class callers missing or already changed";
    byte_t *a=e->ammo;
    if (!inside(e,a,0x2a0) || !MATCH(a+0x40,"\x48\x8b\xd3\xe8") ||
        !MATCH(a+0x29a,"\x48\x83\xeb\x80")) return "unknown class stride";
    byte_t *eq=rel(a+0x48);
    if (!inside(e,eq,10) || !MATCH(eq,"\x48\x8b\x02\x48\x39\x01\x0f\x94\xc0\xc3") ||
        rel(e->selector+36)!=eq) return "class comparison changed";
    e->table=rel(a+32);
    if ((uintptr_t)e->table < (uintptr_t)e->data || (uintptr_t)e->table > (uintptr_t)e->data_end-16 ||
        rel(a+39)!=e->table+8) return "unknown ammunition class vector";
    return NULL;
}

/* Both calls fit within aligned 16-byte words on all supported executables.
   Reserve both sites before making a change. Never overwrite someone else's hook. */
typedef unsigned __int128 Word;
typedef struct { Word *at, before, after; DWORD prot; } Patch;

static int prepare(Patch *p, byte_t *call, byte_t *stub)
{
    size_t index=(uintptr_t)call & 15;
    intptr_t delta=(intptr_t)stub-(intptr_t)(call+5);
    if (index>11 || delta<INT32_MIN || delta>INT32_MAX) return 0;
    p->at=(Word *)(call-index);
    memcpy(&p->before,p->at,16);
    p->after=p->before;
    int32_t d=(int32_t)delta;
    memcpy((byte_t *)&p->after+index+1,&d,4);
    if (*call!=0xe8 || rel(call+5)!=(byte_t *)eng.get) return 0;
    return VirtualProtect(p->at,16,PAGE_EXECUTE_READWRITE,&p->prot);
}
static void finish(Patch *p)
{
    DWORD old;
    VirtualProtect(p->at,16,p->prot,&old);
    FlushInstructionCache(GetCurrentProcess(),p->at,16);
}

static byte_t *stub_page(void)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t step=si.dwAllocationGranularity, base=(uintptr_t)eng.base & ~(step-1);
    for (uintptr_t n=step; n<0x70000000; n+=step) {
        void *p=NULL;
        if (base>n) p=VirtualAlloc((void *)(base-n),4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if (!p) p=VirtualAlloc((void *)(base+n),4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if (p) return p;
    }
    return NULL;
}
static void make_stub(byte_t *at, Getter fn)
{
    memcpy(at,"\xff\x25\0\0\0\0",6);
    memcpy(at+6,&fn,8);
}
static const char *install(void)
{
    if (!IsProcessorFeaturePresent(PF_COMPARE_EXCHANGE128)) return "CMPXCHG16B unavailable";
    byte_t *pg=stub_page();
    if (!pg) return "no stub page";
    make_stub(pg,ammo_class); make_stub(pg+16,selector_class);
    DWORD old;
    Patch a,b;
    if (!VirtualProtect(pg,4096,PAGE_EXECUTE_READ,&old) ||
        !FlushInstructionCache(GetCurrentProcess(),pg,32) || !prepare(&a,eng.ammo,pg)) {
        VirtualFree(pg,0,MEM_RELEASE);
        return "cannot prepare ammo call";
    }
    if (!prepare(&b,eng.selector,pg+16)) {
        finish(&a);
        VirtualFree(pg,0,MEM_RELEASE);
        return "cannot prepare selector call";
    }
    const char *err=NULL;
    if (!__sync_bool_compare_and_swap(a.at,a.before,a.after)) err="ammo call changed";
    else if (!__sync_bool_compare_and_swap(b.at,b.before,b.after)) {
        err=__sync_bool_compare_and_swap(a.at,a.after,a.before)
            ? "selector call changed, ammo restored" : "concurrent change, check both calls";
    }
    finish(&b); finish(&a);
    return err;
}

#ifndef TP_TEST
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason!=DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    char exe[MAX_PATH], dll[MAX_PATH], ini[MAX_PATH];
    DWORD n=GetModuleFileNameA(NULL,exe,MAX_PATH);
    if (!n || n>=MAX_PATH) return TRUE;
    char *name=strrchr(exe,'\\'); name=name ? name+1 : exe;
    const char *suffix;
    if (!_stricmp(name,"call_to_arms.exe")) suffix="";
    else if (!_stricmp(name,"call_to_arms_ed.exe")) suffix="_editor";
    else if (!_stricmp(name,"call_to_arms_server.exe")) suffix="_server";
    else return TRUE;
    n=GetModuleFileNameA(inst,dll,MAX_PATH);
    if (n<5 || n>=MAX_PATH-12) return TRUE;
    dll[n-4]=0;
    snprintf(ini,sizeof ini,"%s.ini",dll);
    if (GetPrivateProfileIntA("TargetProfile","Log",1,ini))
        snprintf(log_path,sizeof log_path,"%s%s.log",dll,suffix);
    note("GEM TargetProfile " TP_VERSION " loaded into %s",name);
    if (!GetPrivateProfileIntA("TargetProfile","Enabled",1,ini)) {
        note("OFF Enabled=0"); return TRUE;
    }
    const char *err=find_engine((byte_t *)GetModuleHandleW(NULL),&eng);
    if (!err) err=install();
    if (err) note("OFF %s",err);
    else note("ON target_<class> from ammo.set | astartes default | ammo exe+0x%llX | selector exe+0x%llX | weapon unchanged",
              (unsigned long long)(eng.ammo-eng.base),(unsigned long long)(eng.selector-eng.base));
    return TRUE;
}
#endif
