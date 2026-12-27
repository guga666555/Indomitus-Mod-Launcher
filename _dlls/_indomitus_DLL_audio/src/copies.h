/* The native file record ends after three sample times and a live flag.
   Keep the first three exactly as before. Only additional times are ours.
   A new sorted pass starts with candidate zero, including when a category
   has no remaining budget. Keys are compared only within the same pass. */
enum { MOST_COPIES=8, MAX_EXTRA_ROWS=128 };
typedef struct { int count, ms[3]; } Stamp;
typedef struct { const Stamp *key; int count, ms[MOST_COPIES-3]; } Extra;
static Extra rows[MAX_EXTRA_ROWS];
static unsigned usedRows;
static int (*position_ms)(void *);
static const int *antiEcho;

static int separated(int a,int b,int ms) {
    int64_t diff=(int64_t)a-b;
    return diff>=ms || -diff>=ms;
}

static int accept_sound(void *channel,unsigned candidate,int remaining,int original) {
    if (!candidate) usedRows=0;
    if (remaining<=0) return 0;
    byte_t *file=*(byte_t **)((byte_t *)channel+0x48);
    Stamp *s=(Stamp *)(file+0x34);
    int max=original==3?copies:original;
    if ((unsigned)s->count>3 || s->count>=max) return 0;
    Extra *more=NULL;
    if (s->count==3) {
        for (unsigned j=0;j<usedRows;j++)
            if (rows[j].key==s) { more=&rows[j]; break; }
        if (more && more->count>=max-3) return 0;
    }
    int pos=position_ms(channel), gap=*antiEcho;
    for (int i=0;i<s->count;i++) if (!separated(pos,s->ms[i],gap)) return 0;
    if (s->count<3) {
        s->ms[s->count++]=pos;
        return 1;
    }
    if (!more) {
        if (usedRows>=MAX_EXTRA_ROWS) return 0;
        more=&rows[usedRows++];
        more->key=s;
        more->count=0;
    }
    for (int i=0;i<more->count;i++) if (!separated(pos,more->ms[i],gap)) return 0;
    more->ms[more->count++]=pos;
    return 1;
}

static int add_copies(byte_t *base,const Build *b) {
    if (copies==3) return 1;
    const int ed=b==&editor;
    byte_t *gate=base+(ed?0x37a6a7:0x4e0cd7);
    /* Pin the entire decision and play branch of the installed 1.069 builds. */
    uint32_t sig=2166136261u;
    for (int i=0;i<0x8f;i++) sig=(sig^gate[i])*16777619u;
    if (sig!=(ed?0xd32950c1u:0x5d32c9aeu) ||
        memcmp(gate-15,"\x48\x8b\x7b\x48\x48\x8b\x07\x4c\x63\x38\x46\x8b\x6c\xbc\x28",15) ||
        memcmp(gate+0x8f,"\x0f\xb6\x43\x58\x24\x06\x3c\x06",8)) return 0;
    position_ms=(int (*)(void *))relative(gate+28);
    antiEcho=relative(gate+(ed?58:54));
    if ((byte_t *)position_ms!=base+(ed?0x376990:0x4dd250) ||
        (const byte_t *)antiEcho!=base+(ed?0x13113d0:0x149f650)) return 0;

    /* In the existing audio pass, pass channel, index, category quota and the
       original cap. The block already calls position_ms and owns shadow space.
       Return to GEM's category decrement/play (+67h) or reject/stop (+8Fh). */
    byte_t decision[]={
        0x48,0x8b,0xcb,                         /* rcx = rbx */
        0x41,0x8b,0xd4,                         /* edx = r12d */
        0x45,0x8b,0xc5,                         /* r8d = r13d */
        0x44,0x8b,0x8d,0x80,0,0,0,              /* r9d = [rbp+80h] */
        0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0,    /* accept_sound */
        0x85,0xc0,0x74,0x8f-32,
        0x41,0x8d,0x45,0xff,                    /* eax = r13d - 1 */
        0xeb,0x67-38
    };
    _Static_assert(sizeof decision==38,"selection branch");
    uintptr_t proc=(uintptr_t)accept_sound;
    memcpy(decision+18,&proc,sizeof proc);
    DWORD old,tmp;
    if (!VirtualProtect(gate,sizeof decision,PAGE_EXECUTE_READWRITE,&old)) return 0;
    memcpy(gate,decision,sizeof decision);
    FlushInstructionCache(GetCurrentProcess(),gate,sizeof decision);
    if (!VirtualProtect(gate,sizeof decision,old,&tmp)) note("Warning: audio selection page restore failed");
    return 1;
}
