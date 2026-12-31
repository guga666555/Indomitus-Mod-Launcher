/* GEM Fauna - foot IK: the entry-hook stub (bytes only; footik.c installs it, tests/footik_stub_test.c runs it)
 * A function entry is redirected here. The stub keeps the four register arguments (integer and float), calls
 * fn(first argument) and jumps into the trampoline of the hooked function: whatever that function's signature, its
 * registers and its stack arguments arrive untouched, and its return goes straight back to its caller.
 */
#define FK_STUB_SIZE  0x48
#define FK_STUB_FN    0x48        /* void (*fn)(void *first_argument) */
#define FK_STUB_TRAMP 0x50        /* the hooked function's trampoline (install_jmp5 writes it) */
static const uint8_t g_fkEntryStub[FK_STUB_SIZE] = {
    0x51, 0x52, 0x41, 0x50, 0x41, 0x51,                         /* push rcx; push rdx; push r8; push r9 */
    0x48, 0x83, 0xEC, 0x68,                                     /* sub rsp,68h (shadow space + 4 xmm; stack aligned for the call) */
    0x0F, 0x11, 0x44, 0x24, 0x20, 0x0F, 0x11, 0x4C, 0x24, 0x30, /* movups [rsp+20h],xmm0 ; [rsp+30h],xmm1 */
    0x0F, 0x11, 0x54, 0x24, 0x40, 0x0F, 0x11, 0x5C, 0x24, 0x50, /* movups [rsp+40h],xmm2 ; [rsp+50h],xmm3 */
    0xFF, 0x15, 0x24, 0x00, 0x00, 0x00,                         /* call [rip+24h]  -> fn (+48h) */
    0x0F, 0x10, 0x44, 0x24, 0x20, 0x0F, 0x10, 0x4C, 0x24, 0x30, /* movups xmm0,[rsp+20h] ; xmm1,[rsp+30h] */
    0x0F, 0x10, 0x54, 0x24, 0x40, 0x0F, 0x10, 0x5C, 0x24, 0x50, /* movups xmm2,[rsp+40h] ; xmm3,[rsp+50h] */
    0x48, 0x83, 0xC4, 0x68,                                     /* add rsp,68h */
    0x41, 0x59, 0x41, 0x58, 0x5A, 0x59,                         /* pop r9; pop r8; pop rdx; pop rcx */
    0xFF, 0x25, 0x08, 0x00, 0x00, 0x00,                         /* jmp [rip+8]     -> trampoline (+50h) */
};
