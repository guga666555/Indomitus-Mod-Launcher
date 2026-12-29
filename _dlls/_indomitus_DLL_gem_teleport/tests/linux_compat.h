/* GEM Teleport offline check on Linux: the few Win32 names the shared code uses outside the DLL build (tests/run_offline_check.sh
   passes this with -include). The DLL itself never sees this file. */
#ifndef TP_LINUX_COMPAT_H
#define TP_LINUX_COMPAT_H
#include <stdint.h>
#include <time.h>
typedef unsigned long long ULONGLONG;
typedef long LONG;
static ULONGLONG GetTickCount64(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (ULONGLONG)ts.tv_sec * 1000u + (ULONGLONG)ts.tv_nsec / 1000000u; }
#endif
