/* GEM Fauna 0.17.0 - the foot IK entry stub (src/fx/footik_stub.h), run for real.
 * The stub is put in executable memory with a callback and a stand-in for the hooked function's trampoline, then
 * called like the hooked function: the callback must get the first argument, and the function must get every
 * argument (4 in registers - integer and float - and 3 on the stack) and hand its result back, although the callback
 * overwrites every volatile register.
 *   Linux:   gcc -O1 -o out/footik_stub_test tests/footik_stub_test.c && ./out/footik_stub_test
 *   Windows: zig cc -target x86_64-windows-gnu -O1 -o out\footik_stub_test.exe tests\footik_stub_test.c
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define MS
static uint8_t *exec_page(void) { return VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE); }
#else
#include <sys/mman.h>
#define MS __attribute__((ms_abi))
static uint8_t *exec_page(void) { void *p = mmap(NULL, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
#endif
#include "../src/fx/footik_stub.h"

static void *g_cbArg; static int g_cbCalls;
static MS void callback(uint8_t *first)
{
    g_cbArg = first; g_cbCalls++;
    __asm__ volatile("mov $0x1111, %%rcx; mov $0x2222, %%rdx; mov $0x3333, %%r8; mov $0x4444, %%r9; mov $0x5555, %%rax; mov $0x6666, %%r10; mov $0x7777, %%r11;"
                     "xorps %%xmm0, %%xmm0; xorps %%xmm1, %%xmm1; xorps %%xmm2, %%xmm2; xorps %%xmm3, %%xmm3; xorps %%xmm4, %%xmm4; xorps %%xmm5, %%xmm5"
                     : : : "rcx", "rdx", "r8", "r9", "rax", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5");
}
static struct { void *a; long long b; double c; float d; long long e; double f; void *g; } g_got;
static MS long long target_mixed(void *a, long long b, double c, float d, long long e, double f, void *g)
{
    g_got.a = a; g_got.b = b; g_got.c = c; g_got.d = d; g_got.e = e; g_got.f = f; g_got.g = g;
    return 0x123456789ALL;
}
static double g_f0, g_f1; static void *g_p2, *g_p3;
static MS double target_floats(double x, double y, void *p, void *q) { g_f0 = x; g_f1 = y; g_p2 = p; g_p3 = q; return x * 2.0 + y; }

int main(void)
{
    int ok = 1, k;
    uint8_t *stub = exec_page();
    if (!stub) { printf("no executable page\n"); return 2; }
    memcpy(stub, g_fkEntryStub, FK_STUB_SIZE);
    *(void **)(stub + FK_STUB_FN) = (void *)callback;

    *(void **)(stub + FK_STUB_TRAMP) = (void *)target_mixed;
    k = 0x51;
    long long r = ((MS long long (*)(void *, long long, double, float, long long, double, void *))(void *)stub)(&k, -7, 2.5, 0.75f, 0x7766554433221100LL, -9.25, &ok);
    int a = g_cbCalls == 1 && g_cbArg == (void *)&k;
    int b = g_got.a == (void *)&k && g_got.b == -7 && g_got.c == 2.5 && g_got.d == 0.75f && g_got.e == 0x7766554433221100LL && g_got.f == -9.25 && g_got.g == (void *)&ok;
    printf("mixed arguments (2 integer + 2 float registers, 3 on the stack): callback %s, function arguments %s, result %s\n",
           a ? "got the first argument" : "WRONG", b ? "intact" : "CHANGED", r == 0x123456789ALL ? "passed back" : "LOST");
    ok &= a && b && r == 0x123456789ALL;

    *(void **)(stub + FK_STUB_TRAMP) = (void *)target_floats;
    double d = ((MS double (*)(double, double, void *, void *))(void *)stub)(1.5, -4.0, &k, stub);
    int c = g_cbCalls == 2 && g_f0 == 1.5 && g_f1 == -4.0 && g_p2 == (void *)&k && g_p3 == (void *)stub && d == -1.0;
    printf("float arguments first (xmm0, xmm1, r8, r9) and a float result: %s\n", c ? "intact" : "CHANGED");
    ok &= c;
    printf(ok ? "footik_stub_test: ALL OK\n" : "footik_stub_test: FAILED\n");
    return !ok;
}
