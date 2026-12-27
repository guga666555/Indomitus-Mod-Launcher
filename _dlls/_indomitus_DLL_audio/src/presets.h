/* 1.069 sound/buffers enum. Each of these 23 table walks is shared by
   menu population, validation, serialization or sound device setup.
   Direct first-row tests still see the same 16 entry. Never grow the original
   table in place: the fog setting starts right after its terminator. */
typedef struct { const char *label; int value, pad; } Preset;
static const DWORD gameWalks[]={
  0x3997cd,0x399a79,0x399ad4,0x399b2c,0x399b89,0x399d9b,0x399e10,0x399f1b,
  0x399f9b,0x39a165,0x39a255,0x39a515,0x39a5d5,0x39acf5,0x39afbf,0x39b05f,
  0x39b27f,0x39b32f,0x39b5e8,0x39b702,0x39b7f6,0x39bcd9,0x4e5e61
};
static const DWORD editorWalks[]={
  0x2891ad,0x289469,0x2894c4,0x28951c,0x289579,0x28978b,0x289800,0x28990b,
  0x28998b,0x289b70,0x289c70,0x289f45,0x28a005,0x28a725,0x28a9ef,0x28aa8f,
  0x28acaf,0x28ad5f,0x28b018,0x28b148,0x28b243,0x28b744,0x37fb3f
};
static const byte_t regs[]={5,5,29,13,29,5,5,5,5,29,29,13,13,5,5,5,21,21,5,29,29,29,21};
_Static_assert(sizeof(gameWalks)==sizeof(editorWalks) && sizeof(gameWalks)/sizeof(DWORD)==sizeof(regs),"preset references");
_Static_assert(sizeof(Preset)==16,"enum entry");

static int add_presets(byte_t *base,const Build *b) {
    const DWORD *walk=b==&game ? gameWalks : editorWalks;
    const Preset *old=(const Preset *)(base+b->table);
    for (unsigned i=0;i<sizeof regs;i++) {
        byte_t *p=base+walk[i];
        if (p[-3]!=(i==1||i==3||i==14?0x4c:0x48) || p[-2]!=0x8d || p[-1]!=regs[i] ||
            relative(p+4)!=old) return 0;
    }
    /* Keep the read-only data in reach of the native table loads. */
    Preset *choices=NULL;
    for (uintptr_t delta=0x04000000;!choices && delta<0x70000000;delta+=0x01000000)
        choices=VirtualAlloc((void *)((uintptr_t)base+delta),4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if (!choices) return 0;
    memcpy(choices,old,3*sizeof(Preset));
    choices[3]=(Preset){"96",96,0};
    choices[4]=(Preset){"128",128,0};
    DWORD saved[sizeof regs],tmp;
    if (!VirtualProtect(choices,4096,PAGE_READONLY,&tmp)) {
        VirtualFree(choices,0,MEM_RELEASE);
        return 0;
    }
    unsigned ready=0;
    for (;ready<sizeof regs;ready++) {
        byte_t *p=base+walk[ready];
        if (!VirtualProtect(p,4,PAGE_EXECUTE_READWRITE,&saved[ready])) break;
    }
    int ok=ready==sizeof regs;
    if (ok) {
        for (unsigned i=0;i<sizeof regs;i++) {
            byte_t *p=base+walk[i];
            int32_t disp=(int32_t)((intptr_t)choices-(intptr_t)(p+4));
            memcpy(p,&disp,4);
            FlushInstructionCache(GetCurrentProcess(),p,4);
        }
    } else VirtualFree(choices,0,MEM_RELEASE);
    while (ready) {
        --ready;
        if (!VirtualProtect(base+walk[ready],4,saved[ready],&tmp)) note("Warning: preset page restore failed");
    }
    return ok;
}
