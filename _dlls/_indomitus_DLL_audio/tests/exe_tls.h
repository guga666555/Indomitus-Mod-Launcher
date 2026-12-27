/* Functions of a mapped exe use the thread block with number 0, and that is ours: theirs (0x4841 bytes) is never made. Their one-time set-ups ask a
   word at +0x4724 of it (_Init_thread_epoch): with a negative number there they run, into kernel32 functions the mapped exe is not connected to.
   So ours has to be at least as big, and zero = every set-up counts as done. Without it the word was whatever lay behind our block (Dec 23 2026: test_fit
   crashed now and then in the server exe, only when all tests ran at once). In the game the exe has its own block. */
static _Thread_local uint8_t t_tls[0x10000];
static void exe_tls(const uint8_t *base)
{
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY *d = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS]; if (!d->VirtualAddress) return;
    const IMAGE_TLS_DIRECTORY64 *t = (const IMAGE_TLS_DIRECTORY64 *)(base + d->VirtualAddress);
    uint8_t *blk = *(uint8_t **)__readgsqword(0x58), *own = t_tls; size_t need = (size_t)(t->EndAddressOfRawData - t->StartAddressOfRawData) + t->SizeOfZeroFill;
    if (*(const DWORD *)(uintptr_t)t->AddressOfIndex || own < blk || own > blk + 0x400 || own + sizeof t_tls < blk + need) {
        printf("the thread block of the exe (0x%llX bytes) does not lie in ours\n", (unsigned long long)need); fflush(stdout); ExitProcess(5); }
}
