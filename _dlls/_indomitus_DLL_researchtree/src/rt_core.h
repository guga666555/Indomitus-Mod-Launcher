/*
 * GEM ResearchTree - core: log, ini, PE / signature helpers, engine types.
 * Unity build: included once by gem_researchtree.c. Helpers after gem_conquestui.c 0.4.3 / gem_researchpath.c 0.4.0
 * (Guga) and gem_unithistory.c; the function resolver (find_fn / slot_check) is new.
 */
#include <windows.h>
#include <wchar.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

/* ------------------------------------------------------------------------------------ */
/* logging / ini                                                                        */
/* ------------------------------------------------------------------------------------ */
static int g_verbose = 1, g_console, g_logfile = 1;
static wchar_t g_ini[MAX_PATH];                         /* full path of gem_researchtree.ini */
#define LOG_MAX_LINES 4000

#ifdef RT_TEST
static int g_quiet, g_logLines;                         /* g_logLines: every line asked for, shown or not */
static char g_lastLog[1024];                            /* the last line asked for */
static void logf_(const char *fmt, ...)
{
    g_logLines++;
    va_list ap; va_start(ap, fmt); vsnprintf(g_lastLog, sizeof g_lastLog, fmt, ap); va_end(ap);
    if (!g_quiet) printf("%s\n", g_lastLog);
}
static int g_testKeyHeld;                               /* the zoom modifier offline */
static unsigned long long g_testNow;                    /* the zoom test drives the clock */
static int rt_key_held(int vk) { (void)vk; return g_testKeyHeld; }
static unsigned long long rt_now(void) { return g_testNow; }
#else
static FILE *g_log;
static wchar_t g_logpath[MAX_PATH];
static int g_loglines;

static void logf_(const char *fmt, ...)
{
    if (g_loglines >= LOG_MAX_LINES) return;
    char buf[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    SYSTEMTIME st; GetLocalTime(&st);
    char line[1100];
    snprintf(line, sizeof line, "%02d:%02d:%02d.%03d [" RT_NAME "] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    if (g_logfile && !g_log && g_logpath[0]) g_log = _wfopen(g_logpath, L"w");   /* opened by the first line */
    if (g_log) { fputs(line, g_log); fflush(g_log); }
    if (g_console) { fputs(line, stdout); fflush(stdout); }
    OutputDebugStringA(line);
    if (++g_loglines == LOG_MAX_LINES && g_log) { fputs("log capped\n", g_log); fflush(g_log); }
}
static int rt_key_held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static unsigned long long rt_now(void) { return GetTickCount64(); }
#endif

/* log a message at most `max` times (counter per call site); VLOG only with verbose=1 */
#define LOG_CAPPED(max, ...) do { static int n_; if (n_ < (max)) { n_++; logf_(__VA_ARGS__); } } while (0)
#define VLOG(max, ...)       do { if (g_verbose) LOG_CAPPED(max, __VA_ARGS__); } while (0)

/* ini values are read as UTF-16 and handed on as UTF-8 (what the engine's texts are) */
static void ini_str_file(const wchar_t *ini, const wchar_t *sect, const char *key, const char *def, char *out, size_t n)
{
    wchar_t wkey[64], wdef[256], wout[1024];
    MultiByteToWideChar(CP_UTF8, 0, key, -1, wkey, 64); MultiByteToWideChar(CP_UTF8, 0, def, -1, wdef, 256);
    DWORD got = GetPrivateProfileStringW(sect, wkey, wdef, wout, 1024, ini);
    if (got >= 1022) logf_("ini: value of %s is too long (cut at %lu characters)", key, (unsigned long)got);
    if (!WideCharToMultiByte(CP_UTF8, 0, wout, -1, out, (int)n, NULL, NULL)) out[0] = 0;   /* too long for the caller: empty */
    out[n - 1] = 0;
}
static int ini_int_file(const wchar_t *ini, const wchar_t *sect, const char *key, int def)
{
    wchar_t wkey[64]; MultiByteToWideChar(CP_UTF8, 0, key, -1, wkey, 64);
    return (int)GetPrivateProfileIntW(sect, wkey, def, ini);
}
static void ini_str(const char *key, const char *def, char *out, size_t n) { ini_str_file(g_ini, L"" RT_SECT, key, def, out, n); }
static int ini_int(const char *key, int def) { return ini_int_file(g_ini, L"" RT_SECT, key, def); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* one line of text for the log: new lines shown as \n */
static const char *log_text(const char *s)
{
    static char b[512];
    size_t n = 0;
    for (; *s && n + 3 < sizeof b; s++) {
        if (*s == '\n') { b[n++] = '\\'; b[n++] = 'n'; }
        else b[n++] = *s;
    }
    b[n] = 0;
    return b;
}

/* ------------------------------------------------------------------------------------ */
/* PE / pattern helpers                                                                 */
/* ------------------------------------------------------------------------------------ */
typedef struct { uint8_t *p; size_t n; } Sec;
static Sec g_text, g_rdata, g_data;
static uint8_t *g_base;
static uint32_t g_timestamp, g_imgSize;
#define EXE_OFF(p) ((unsigned long long)((const uint8_t *)(p) - g_base))

static int get_sections(uint8_t *base)
{
    g_base = base; g_text.p = g_rdata.p = g_data.p = NULL;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return 0;
    g_timestamp = nt->FileHeader.TimeDateStamp;
    g_imgSize = nt->OptionalHeader.SizeOfImage;
    IMAGE_SECTION_HEADER *sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        Sec s = { base + sh[i].VirtualAddress, sh[i].Misc.VirtualSize };
        if (!strncmp((char *)sh[i].Name, ".text", 8)) g_text = s;
        else if (!strncmp((char *)sh[i].Name, ".rdata", 8)) g_rdata = s;
        else if (!strncmp((char *)sh[i].Name, ".data", 8)) g_data = s;
    }
    return g_text.p && g_rdata.p && g_data.p;
}

static int in_text(const void *a) { return (const uint8_t *)a >= g_text.p && (const uint8_t *)a < g_text.p + g_text.n; }
static int in_image(const void *a) { return (const uint8_t *)a >= g_base && (const uint8_t *)a < g_base + g_imgSize; }
static int in_sec(Sec s, const void *a, size_t n) { return (const uint8_t *)a >= s.p && (const uint8_t *)a + n <= s.p + s.n; }
static uint32_t rd32(const void *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint8_t *rel32_target(const uint8_t *ins, int disp_at, int ins_len) { return (uint8_t *)ins + ins_len + (int32_t)rd32(ins + disp_at); }
/* target of the E8 call at offset `at` of a pattern match */
static uint8_t *call_at(uint8_t *match, int at) { return match && match[at] == 0xE8 ? rel32_target(match + at, 1, 5) : NULL; }

static uint8_t *find_bytes(uint8_t *p, size_t n, const uint8_t *pat, size_t m)
{
    if (m > n) return NULL;
    for (size_t i = 0; i + m <= n; i++)
        if (p[i] == pat[0] && !memcmp(p + i, pat, m)) return p + i;
    return NULL;
}

/* NUL-terminated string at a string boundary of a section */
static uint8_t *find_cstr(Sec s, const char *str)
{
    size_t m = strlen(str) + 1;
    for (uint8_t *p = s.p; (p = find_bytes(p, (size_t)(s.p + s.n - p), (const uint8_t *)str, m)); p++)
        if (p == s.p || p[-1] == 0) return p;
    return NULL;
}

/* masked byte pattern: "48 8B ?? 05" */
typedef struct { uint8_t b[160], m[160]; int n; } Sig;

static int sig_parse(const char *s, Sig *o)
{
    o->n = 0;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (o->n >= (int)sizeof o->b) return 0;
        if (s[0] == '?') { o->b[o->n] = 0; o->m[o->n] = 0; s += (s[1] == '?') ? 2 : 1; }
        else {
            char h[3] = { s[0], s[1], 0 }; char *e;
            unsigned long v = strtoul(h, &e, 16);
            if (e != h + 2) return 0;
            o->b[o->n] = (uint8_t)v; o->m[o->n] = 0xFF; s += 2;
        }
        o->n++;
    }
    return o->n > 0;
}

static int sig_match(const uint8_t *p, const Sig *s)
{
    for (int i = 0; i < s->n; i++) if ((p[i] & s->m[i]) != s->b[i]) return 0;
    return 1;
}

/* next match of s in [p, end) */
static uint8_t *sig_next(uint8_t *p, uint8_t *end, const Sig *s)
{
    if (end - p < s->n) return NULL;
    uint8_t *last = end - s->n;
    while (p <= last) {
        if (s->m[0] == 0xFF) {                           /* jump to the next candidate first byte */
            p = memchr(p, s->b[0], (size_t)(last - p) + 1);
            if (!p) return NULL;
        }
        if (sig_match(p, s)) return p;
        p++;
    }
    return NULL;
}

/* first match of pat inside [from, from+n), never past .text when it starts there; *count (optional) = matches */
static uint8_t *scan(const void *from, size_t n, const char *pat, int *count)
{
    Sig s;
    if (count) *count = 0;
    if (!from || !sig_parse(pat, &s)) return NULL;
    uint8_t *p = (uint8_t *)from, *first = NULL; int c = 0;
    if (in_text(p) && p + n > g_text.p + g_text.n) n = (size_t)(g_text.p + g_text.n - p);
    uint8_t *end = p + n;
    while ((p = sig_next(p, end, &s))) { if (!first) first = p; c++; if (!count) break; p++; }
    if (count) *count = c;
    return first;
}

/* exactly one match in .text, or NULL (logged) */
static uint8_t *sig_unique(const char *pat, const char *what)
{
    int c = 0; uint8_t *p = scan(g_text.p, g_text.n, pat, &c);
    if (c != 1) { logf_("  %s: pattern matched %d times (need exactly 1)", what, c); return NULL; }
    return p;
}

/* function prefix check (logged) */
static int fn_is(const void *f, const char *pat, const char *what)
{
    Sig s;
    if (!f || !in_text(f) || !sig_parse(pat, &s) || !sig_match((const uint8_t *)f, &s)) {
        logf_("  %s: code at exe+0x%llX not recognised", what, (f && in_image(f)) ? EXE_OFF(f) : 0ULL);
        return 0;
    }
    return 1;
}

/* number of E8 call sites in .text targeting f; *site = the first */
static int callers(const uint8_t *f, uint8_t **site)
{
    int n = 0;
    for (size_t i = 0; i + 5 <= g_text.n; i++)
        if (g_text.p[i] == 0xE8 && rel32_target(g_text.p + i, 1, 5) == f) { if (!n && site) *site = g_text.p + i; n++; }
    return n;
}

/* RTTI: primary vtable of a class by its decorated name (.?AVname@ns@@) */
static void **find_vtable_rtti(const char *decorated)
{
    uint8_t *name = find_cstr(g_data, decorated);
    if (!name) return NULL;
    uint32_t tdRva = (uint32_t)(name - 16 - g_base);
    /* complete object locator {sig=1, offset=0, cdOffset, rva typedesc, rva hierarchy, rva self} */
    for (size_t i = 0; i + 24 <= g_rdata.n; i += 4) {
        uint8_t *col = g_rdata.p + i;
        if (rd32(col) != 1 || rd32(col + 12) != tdRva || rd32(col + 4) != 0) continue;
        if (g_base + rd32(col + 20) != col) continue;
        for (size_t j = 0; j + 8 <= g_rdata.n; j += 8)
            if (*(uint8_t **)(g_rdata.p + j) == col) return (void **)(g_rdata.p + j + 8);
    }
    return NULL;
}

/* "name" -> its static Tag's initialiser: lea rdx,[str] ; lea rcx,[tag] ; call Tag::Tag ; lea rcx,[thunk] ; jmp atexit
   (thunk: lea rcx,[tag] ; jmp ~Tag) -> ~Tag */
static uint8_t *find_tag_dtor_via(const char *name)
{
    uint8_t *s = find_cstr(g_rdata, name);
    if (!s) return NULL;
    for (size_t i = 0; i + 26 <= g_text.n; i++) {
        uint8_t *q = g_text.p + i;
        if (q[0] != 0x48 || q[1] != 0x8D || q[2] != 0x15 || rel32_target(q, 3, 7) != s) continue;
        if (q[7] != 0x48 || q[8] != 0x8D || q[9] != 0x0D || q[14] != 0xE8) continue;
        uint8_t *tag = rel32_target(q + 7, 3, 7), *t = q + 19;
        if (t[0] != 0x48 || t[1] != 0x8D || t[2] != 0x0D) continue;
        uint8_t *thunk = rel32_target(t, 3, 7);
        if (!in_text(thunk) || thunk[0] != 0x48 || thunk[1] != 0x8D || thunk[2] != 0x0D || thunk[7] != 0xE9) continue;
        if (rel32_target(thunk, 3, 7) != tag) continue;
        return rel32_target(thunk + 7, 1, 5);
    }
    return NULL;
}

/* ------------------------------------------------------------------------------------ */
/* function resolver                                                                    */
/* Rule (rules\dll_dev.md): a function is found by its byte signature in .text and its   */
/* vtable slot by pointer equality. What a slot holds is never read as code: another     */
/* payload dll may have swapped it. Slot values are only COMPARED with signature matches.*/
/* ------------------------------------------------------------------------------------ */
typedef int (*FnFilter)(uint8_t *f);

/* All matches of `pat` in .text that pass `filt`. Exactly one -> that one. Several -> the one that `vt[slot]` holds
   (vt may be NULL: then several = failure). Logged on failure. */
static uint8_t *find_fn(const char *what, const char *pat, FnFilter filt, void **vt, int slot)
{
    Sig s;
    if (!sig_parse(pat, &s)) { logf_("  %s: bad signature", what); return NULL; }
    uint8_t *p = g_text.p, *end = g_text.p + g_text.n, *one = NULL, *eq = NULL; int c = 0;
    while ((p = sig_next(p, end, &s))) {
        if (!filt || filt(p)) {
            c++; if (!one) one = p;
            if (vt && vt[slot] == (void *)p) eq = p;
        }
        p++;
    }
    if (c == 1) return one;
    if (c > 1 && eq) return eq;
    if (!c) logf_("  %s: signature not found", what);
    else logf_("  %s: signature matched %d times and none of them is in vtable slot %d (slot swapped by another dll?)", what, c, slot);
    return NULL;
}

/* slots we looked at: what they held when the finders ran (for the log and the hook installer) */
enum { SLOT_BAD = 0, SLOT_ENGINE = 1, SLOT_FOREIGN = 2 };
typedef struct { const char *cls; void **vt; int slot; uint8_t *fn; int state; } SlotNote;
static SlotNote g_slotNotes[96];
static int g_nSlotNotes;

/* vt[slot] must be fn (engine code in place) or point outside the exe image (another dll's hook, to be chained).
   Engine code other than fn in the slot = the vtable layout is not the known one: failure (logged). */
static int slot_check(const char *cls, void **vt, int slot, uint8_t *fn)
{
    if (!vt || !fn) return SLOT_BAD;
    void *cur = vt[slot];
    int st = cur == (void *)fn ? SLOT_ENGINE : !in_image(cur) ? SLOT_FOREIGN : SLOT_BAD;
    if (st == SLOT_BAD) logf_("  %s vtable slot %d holds exe+0x%llX, expected exe+0x%llX - layout not recognised", cls, slot, EXE_OFF(cur), EXE_OFF(fn));
    for (int i = 0; i < g_nSlotNotes; i++)
        if (g_slotNotes[i].vt == vt && g_slotNotes[i].slot == slot) { g_slotNotes[i].fn = fn; g_slotNotes[i].state = st; return st; }
    if (g_nSlotNotes < (int)(sizeof g_slotNotes / sizeof g_slotNotes[0])) {
        SlotNote *n = &g_slotNotes[g_nSlotNotes++];
        n->cls = cls; n->vt = vt; n->slot = slot; n->fn = fn; n->state = st;
    }
    return st;
}

/* find_fn + slot_check in one: the function, and proof that `slot` of `vt` is its slot (or is hooked) */
static uint8_t *find_slot_fn(const char *what, const char *pat, FnFilter filt, const char *cls, void **vt, int slot)
{
    uint8_t *f = find_fn(what, pat, filt, vt, slot);
    if (!f || !slot_check(cls, vt, slot, f)) return NULL;
    return f;
}

/* every value a finder derives is recorded by name: the dll logs them, the offline test checks them */
typedef struct { const char *name; unsigned long long v; int isRva; } Found;
static Found g_found[256];
static int g_nFound;
static void rep(const char *name, unsigned long long v, int isRva)
{
    for (int i = 0; i < g_nFound; i++) if (!strcmp(g_found[i].name, name)) { g_found[i].v = v; return; }
    if (g_nFound < (int)(sizeof g_found / sizeof g_found[0])) { g_found[g_nFound].name = name; g_found[g_nFound].v = v; g_found[g_nFound].isRva = isRva; g_nFound++; }
}
#define REP_FN(name, p)  rep(name, (p) ? EXE_OFF(p) : 0ULL, 1)
#define REP_OFF(name, v) rep(name, (unsigned long long)(v), 0)

/* ------------------------------------------------------------------------------------ */
/* engine types                                                                         */
/* ------------------------------------------------------------------------------------ */
typedef struct { union { char buf[16]; const char *ptr; } u; size_t size, cap; } MsString;   /* MSVC std::string */
typedef struct { int32_t x, y; } Pt;                                                      /* tPoint2<int> */

static const char *ms_data(const MsString *s) { return s->cap > 15 ? s->u.ptr : s->u.buf; }

/* read-only std::string view of a buffer (the engine only reads / copies it) */
static void ms_view(MsString *s, const char *c, size_t n)
{
    memset(s, 0, sizeof *s);
    if (n < 16) { memcpy(s->u.buf, c, n); s->cap = 15; }
    else { s->u.ptr = c; s->cap = n; }
    s->size = n;
}

/* plausible std::string (size <= cap, small buffer when cap == 15, bounded) */
static int ms_ok(const MsString *s, size_t max) { return s->cap >= 15 && s->size <= s->cap && s->size <= max && (s->cap == 15 || s->u.ptr); }

#define VT(o)        (*(void ***)(o))
#define PTR(o, off)  (*(uint8_t **)((uint8_t *)(o) + (off)))
#define U32(o, off)  (*(uint32_t *)((uint8_t *)(o) + (off)))
#define U8(o, off)   (*(uint8_t *)((uint8_t *)(o) + (off)))
#define PT(o, off)   (*(Pt *)((uint8_t *)(o) + (off)))

typedef void *(*AnyFn)(void *, void *, void *, void *);   /* pass-through: all four argument registers + rax */
typedef void  (*ThisFn)(void *self);
typedef void  (*ThisPtrFn)(void *self, const void *p);
typedef uint8_t *(*FindChildFn)(void *dlg, const MsString *name);
typedef void  (*SetCheckedFn)(void *icon, int checked, int suspendLayout);
typedef void  (*ShowTemplateFn)(void *lib, void *tpl);
typedef void *(*ConfigLookupFn)(const void *tag);
typedef void  (*TagFromStrFn)(void *tag, const MsString *s);
typedef void  (*SetSizeFn)(void *dlg, unsigned long long size);   /* size passed by value: x | y << 32 */
typedef void  (*LineSetupFn)(void *line, void *iconA, void *iconB);
typedef Pt   *(*GetScrollFn)(void *pane, Pt *out);
typedef void  (*SetScrollFn)(void *pane, const Pt *pos, int flag);
typedef Pt   *(*CursorFn)(Pt *out);
typedef Pt   *(*ToLocalFn)(void *dlg, Pt *out, const Pt *guiPos);
typedef MsString *(*UnitNameFn)(void *tpl, MsString *out, int flag);
typedef void *(*LocStrFn)(const MsString *key);
typedef const MsString *(*LocTextFn)(void *entry);
typedef void  (*AssignFn)(MsString *s, const char *p, size_t n);
typedef void  (*DeleteFn)(void *p, size_t n);
typedef void  (*SpriteLoadFn)(void *sprite, void *path, int flags, int extra);
typedef int   (*StateBitsFn)(int state);
typedef void  (*SetStateFn)(void *mat, int bits);
typedef void  (*SetActiveFn)(void *dlg, int active);

/* bool returned in al (the rest of rax is garbage) */
static int al_true(void *r) { uint8_t b; memcpy(&b, &r, 1); return b != 0; }
