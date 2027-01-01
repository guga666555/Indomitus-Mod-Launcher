/*
 * GEM Melta 0.1  -  Call to Arms: Gates of Hell (GEM engine)  -  Indomitus Launcher payload dll
 *
 * Process-level part (from GEM WeaponScript 1.1.25): DllMain, exe filter, one-copy mutex, log file (gem_melta.log),
 * ini (gem_melta.ini, section [melta]); then melta_init() (gem_melta.c).
 */
#define GEM_NAME    "GEM Melta"
#define GEM_VERSION "0.1.18"
#define GEM_FILE    L"gem_melta"
#define GEM_SECT    L"melta"
#include "../common/gem_common.h"

int melta_init(void);
int melta_hooked(void);

/* ---- dll-wide log + ini (the modules' logf_ / ini_* wrappers end up here) ------------- */
static wchar_t g_dir[MAX_PATH];           /* folder of this dll = the launcher's payload folder */
static FILE *g_log;
static int g_console;
static CRITICAL_SECTION g_logLock;

void ws_vlog(const char *name, const char *fmt, va_list ap)
{
    char buf[1024];
    vsnprintf(buf, sizeof buf, fmt, ap);
    SYSTEMTIME st; GetLocalTime(&st);
    char line[1100];
    snprintf(line, sizeof line, "%02d:%02d:%02d [%s] %s\n", st.wHour, st.wMinute, st.wSecond, name, buf);
    EnterCriticalSection(&g_logLock);
    if (g_log) { fputs(line, g_log); fflush(g_log); }
    if (g_console) { fputs(line, stdout); fflush(stdout); }
    LeaveCriticalSection(&g_logLock);
    OutputDebugStringA(line);
}

/* <payload folder>\gem_weaponscript.<ext>; 0 = does not fit (g_dir is checked at start-up, so this cannot happen) */
static int ws_path(wchar_t *out, const wchar_t *ext)
{
    int k = _snwprintf(out, MAX_PATH, L"%ls\\" GEM_FILE L"%ls", g_dir, ext);
    if (k <= 0 || k >= MAX_PATH) { out[0] = 0; return 0; }
    return 1;
}
static void ini_path(wchar_t *ini) { ws_path(ini, L".ini"); }

void ws_ini_str(const wchar_t *sect, const char *key, const char *def, char *out, size_t n)
{
    wchar_t ini[MAX_PATH]; ini_path(ini);
    wchar_t wkey[64], wdef[256], wout[256];
    MultiByteToWideChar(CP_ACP, 0, key, -1, wkey, 64); MultiByteToWideChar(CP_ACP, 0, def, -1, wdef, 256);
    GetPrivateProfileStringW(sect, wkey, wdef, wout, 256, ini);
    if (!WideCharToMultiByte(CP_ACP, 0, wout, -1, out, (int)n, NULL, NULL)) {   /* does not fit: keep the default */
        snprintf(out, n, "%s", def);
        logf_("[%ls] %s= is longer than %u characters - using the default \"%s\"", sect, key, (unsigned)(n - 1), def);
    }
    out[n - 1] = 0;
}

int ws_ini_int(const wchar_t *sect, const char *key, int def)
{
    wchar_t ini[MAX_PATH]; ini_path(ini);
    wchar_t wkey[64]; MultiByteToWideChar(CP_ACP, 0, key, -1, wkey, 64);
    return (int)GetPrivateProfileIntW(sect, wkey, def, ini);
}

/* ---- process-level guards ------------------------------------------------------------- */
/* one copy per process, even if the launcher injects the dll twice from different paths */
static int first_instance(void)
{
    wchar_t name[96];
    swprintf(name, 96, L"Local\\" GEM_FILE L"_%lu", GetCurrentProcessId());
    HANDLE h = CreateMutexW(NULL, FALSE, name);
    return h && GetLastError() != ERROR_ALREADY_EXISTS;
}

/* folder, exe filter, [weaponscript] Enabled, mutex, log file, console. 0 = do nothing in this process. */
static int ws_open(HMODULE self)
{
    DWORD dl = GetModuleFileNameW(self, g_dir, MAX_PATH);
    if (!dl || dl >= MAX_PATH) return 0;                        /* path truncated: no ini / log possible, stay out */
    wchar_t *bs = wcsrchr(g_dir, L'\\'); if (bs) *bs = 0;
    wchar_t probe[MAX_PATH];
    if (!ws_path(probe, L".ini")) return 0;
    static wchar_t exe[MAX_PATH];
    DWORD el = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!el || el >= MAX_PATH) return 0;
    wchar_t *en = wcsrchr(exe, L'\\'); en = en ? en + 1 : exe;
    if (_wcsnicmp(en, L"call_to_arms", 12)) return 0;          /* only the game / editor / server exes */
    if (!ini_int("Enabled", 1)) return 0;
    if (!first_instance()) return 0;
    g_console = ini_int("Console", 0);
    if (ini_int("LogFile", 1)) {
        wchar_t lp[MAX_PATH];
        if (ws_path(lp, L".log")) g_log = _wfopen(lp, L"w");
    }
    if (g_console) { AllocConsole(); SetConsoleTitleA(GEM_NAME); freopen("CONOUT$", "w", stdout); }
    if (!get_sections((uint8_t *)GetModuleHandleW(NULL))) { logf_("not a PE I understand"); return 0; }
    logf_(GEM_NAME " " GEM_VERSION " loaded into %ls (timestamp %08X, exe at %p, %s unwind entries) from %ls", en, g_timestamp, (void *)g_base, g_pdata ? "with" : "WITHOUT", g_dir);
    return 1;
}

__declspec(dllexport) const char *GemHookVersion(void) { return GEM_NAME " " GEM_VERSION; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_logLock);
        if (ws_open(h)) {
            /* the engine will jump into this dll, so it must never be unloaded: pinned BEFORE the first hook goes in */
            HMODULE pin;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)&DllMain, &pin)) {
                logf_("could not pin the dll in the process (%lu): no hooks installed", GetLastError());
                logf_("cone blast OFF");
            } else {
                int a = melta_init();
                logf_("cone blast %s", a ? "ON" : "OFF");
            }
        }
    }
    return TRUE;
}
