/* paths: UTF-8 inside the dll, wide calls to Windows. A user (or Steam) folder with a letter that the system's code page lacks came out of the
   ANSI calls as "?????" or as another letter: no ini, no log and no record file, every battle was gone after a restart */
#define UH_PW (MAX_PATH + 100)
/* a text that is no UTF-8 is in the system's code page (a folder's name out of another program's file) */
static wchar_t *uh_w(const char *p, wchar_t *w) { if (!p || (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, w, UH_PW) && !MultiByteToWideChar(CP_ACP, 0, p, -1, w, UH_PW))) w[0] = 0; return w; }
static DWORD uh_u8(const wchar_t *w, char *out, DWORD cap) { int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL); if (!k && cap) out[0] = 0; return k ? (DWORD)k - 1 : 0; }
static FILE *uh_fopen(const char *p, const char *mode) { wchar_t w[UH_PW], m[UH_PW]; return _wfopen(uh_w(p, w), uh_w(mode, m)); }
static BOOL uh_move(const char *a, const char *b, DWORD f) { wchar_t v[UH_PW], w[UH_PW]; return MoveFileExW(uh_w(a, v), uh_w(b, w), f); }
static BOOL uh_copy(const char *a, const char *b, BOOL f) { wchar_t v[UH_PW], w[UH_PW]; return CopyFileW(uh_w(a, v), uh_w(b, w), f); }
static BOOL uh_del(const char *a) { wchar_t v[UH_PW]; return DeleteFileW(uh_w(a, v)); }
static DWORD uh_attr(const char *a) { wchar_t v[UH_PW]; return GetFileAttributesW(uh_w(a, v)); }
static BOOL uh_mkdir(const char *a, LPSECURITY_ATTRIBUTES s) { wchar_t v[UH_PW]; return CreateDirectoryW(uh_w(a, v), s); }
static HANDLE uh_create(const char *a, DWORD acc, DWORD sh, LPSECURITY_ATTRIBUTES s, DWORD how, DWORD fl, HANDLE t) { wchar_t v[UH_PW]; return CreateFileW(uh_w(a, v), acc, sh, s, how, fl, t); }
static DWORD uh_modname(HMODULE m, char *out, DWORD cap) { wchar_t w[MAX_PATH]; DWORD n = GetModuleFileNameW(m, w, MAX_PATH); return !n || n >= MAX_PATH ? 0 : uh_u8(w, out, cap); }
static DWORD uh_env(const char *name, char *out, DWORD cap) { wchar_t v[UH_PW], w[MAX_PATH]; DWORD n = GetEnvironmentVariableW(uh_w(name, v), w, MAX_PATH); return !n || n >= MAX_PATH ? 0 : uh_u8(w, out, cap); }
/* the ini's texts stay what the ANSI calls gave: bytes of the file */
static UINT uh_inint(const char *s, const char *k, INT d, const char *ini) { wchar_t a[UH_PW], b[UH_PW], c[UH_PW]; return GetPrivateProfileIntW(uh_w(s, a), uh_w(k, b), d, uh_w(ini, c)); }
static DWORD uh_ini(const char *s, const char *k, const char *d, char *out, DWORD cap, const char *ini)
{
    static wchar_t t[4096], e[4096]; wchar_t a[UH_PW], b[UH_PW], c[UH_PW];
    if (!MultiByteToWideChar(CP_ACP, 0, d ? d : "", -1, e, 4096)) e[0] = 0;
    GetPrivateProfileStringW(uh_w(s, a), uh_w(k, b), e, t, 4096, uh_w(ini, c));
    int n = WideCharToMultiByte(CP_ACP, 0, t, -1, out, (int)cap, NULL, NULL);
    if (!n && cap) out[cap - 1] = 0;                                      /* longer than the buffer: cut, as the ANSI call does */
    return (DWORD)strlen(out);
}
static DWORD uh_insect(const char *s, char *out, DWORD cap, const char *ini)
{
    static wchar_t t[32768]; wchar_t a[UH_PW], c[UH_PW];
    DWORD n = GetPrivateProfileSectionW(uh_w(s, a), t, 32768, uh_w(ini, c));
    int k = WideCharToMultiByte(CP_ACP, 0, t, (int)n + 1, out, (int)cap, NULL, NULL);
    if (!k && n && cap > 2) { out[cap - 2] = out[cap - 1] = 0; return cap - 2; }      /* longer than the buffer: cut, as the ANSI call does */
    if (!k) { memset(out, 0, cap < 2 ? cap : 2); return 0; }
    return (DWORD)k - 1;
}
static HANDLE uh_find1(const char *p, WIN32_FIND_DATAA *a) { wchar_t v[UH_PW]; WIN32_FIND_DATAW w; HANDLE h = FindFirstFileW(uh_w(p, v), &w); if (h != INVALID_HANDLE_VALUE) { a->dwFileAttributes = w.dwFileAttributes; uh_u8(w.cFileName, a->cFileName, sizeof a->cFileName); } return h; }
static BOOL uh_find2(HANDLE h, WIN32_FIND_DATAA *a) { WIN32_FIND_DATAW w; if (!FindNextFileW(h, &w)) return FALSE; a->dwFileAttributes = w.dwFileAttributes; uh_u8(w.cFileName, a->cFileName, sizeof a->cFileName); return TRUE; }
#define fopen uh_fopen
#define FindFirstFileA uh_find1
#define FindNextFileA uh_find2
#define MoveFileExA uh_move
#define CopyFileA uh_copy
#define DeleteFileA uh_del
#define GetFileAttributesA uh_attr
#define CreateDirectoryA uh_mkdir
#define CreateFileA uh_create
#define GetModuleFileNameA uh_modname
#define GetEnvironmentVariableA uh_env
#define GetPrivateProfileIntA uh_inint
#define GetPrivateProfileStringA uh_ini
#define GetPrivateProfileSectionA uh_insect
