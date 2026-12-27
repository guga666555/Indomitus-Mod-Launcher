/* Execute 1.069's own pool allocator on a non-running image. No game/profile writes. */
#define AUDIO_TEST
#include "../src/gem_audio.c"
#include "exe_tls.h"
#define CHECK(x) do {if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);ExitProcess(4);}}while(0)
static HMODULE mss;
static byte_t *base;
static const Build *b;
static OpenDriver original;
static int attempts;
static void *fail_first(int hz,int bits,int speakers,unsigned flags) {
    if (!attempts++) return NULL;
    CHECK(g.get(3)==64);
    return original(hz,bits,speakers,flags);
}
static void bind_miles(void) {
    IMAGE_NT_HEADERS64 *nt=(void *)(base+((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *di=(void *)(base+nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (;di->Name;di++) if (!_stricmp((char *)base+di->Name,"mss64.dll")) {
        IMAGE_THUNK_DATA64 *names=(void *)(base+di->OriginalFirstThunk);
        void **slots=(void *)(base+di->FirstThunk);
        for (;names->u1.AddressOfData;names++,slots++) {
            DWORD old,unused;
            CHECK(VirtualProtect(slots,sizeof *slots,PAGE_READWRITE,&old));
            *slots=(void *)GetProcAddress(mss,(char *)base+names->u1.AddressOfData+2);
            CHECK(*slots);
            CHECK(VirtualProtect(slots,sizeof *slots,old,&unused));
        }
        return;
    }
    CHECK(0);
}
#define AIL(name,ret,...) ret (*name)(__VA_ARGS__)=(void *)GetProcAddress(mss,"AIL_" #name); CHECK(name)
static void run_case(int selected,int n,int effects,int talk,int play) {
    uintptr_t mainbuf[180],ambientbuf[32];
    uintptr_t m=(uintptr_t)mainbuf,a=(uintptr_t)ambientbuf;
    *g.mainPool=(Handles){m,m,m+sizeof mainbuf};
    *g.ambientPool=(Handles){a,a,a+sizeof ambientbuf};
    *g.count=selected;
    *g.driver=((OpenDriver)*g.openSlot)(44100,16,32,0);
    CHECK(*g.driver);
    ((void (*)(void))(base+b->alloc))();
    ((SetDistance)*g.distanceSlot)(*g.driver,1.0f);
    CHECK(*g.count==n && used(g.mainPool)==n && used(g.ambientPool)==8);
    CHECK(quota(0,n)==effects && quota(1,n)==talk);
    if (n==128 && fill && invictusMix()==0 && talk==26) CHECK(effects==95);
    AIL(release_sample_handle,void,void *);
    AIL(close_digital_driver,void,void *);
    AIL(set_sample_file,int,void *,void *,int);
    AIL(start_sample,void,void *);
    AIL(end_sample,void,void *);
    AIL(active_sample_count,int,void *);
    AIL(sample_mixed_ms,unsigned,void *);
    AIL(set_sample_3D_position,void,void *,float,float,float);
    AIL(set_sample_3D_distances,void,void *,float,float,int);
    static unsigned char wav[44+96000*2]="RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\1\0\x80\xbb\0\0\0\x77\1\0\2\0\x10\0data";
    unsigned size=sizeof(wav)-8;
    memcpy(wav+4,&size,4); size=sizeof(wav)-44; memcpy(wav+40,&size,4);
    if (play) {
        for(int i=0;i<n;i++){
            void *s=(void *)mainbuf[i];
            CHECK(set_sample_file(s,wav,0));
            set_sample_3D_distances(s,250,10,1);
            set_sample_3D_position(s,(float)(i%8),0,3);
            start_sample(s);
        }
        Sleep(370);
        CHECK(active_sample_count(*g.driver)==n);
        /* Actual playback positions returned by GEM through real Miles samples. */
        AIL(set_sample_ms_position,void,void *,unsigned);
        byte_t track[0x60]={0}, wavRecord[0x48]={0};
        *(void **)(track+0x48)=wavRecord;
        memset(wavRecord+0x44,0x7a,4);
        for (int k=0;k<7;k++) {
            *(uintptr_t *)(track+0x10)=mainbuf[k];
            set_sample_ms_position((void *)mainbuf[k],110*k+200);
            CHECK(accept_sound(track,k,n-k,3)==(k<6));
        }
        CHECK(*(uint32_t *)(wavRecord+0x44)==0x7a7a7a7a);
        puts("Seven real sample positions, six accepted. Adjacent field intact.");
        for(int i=0;i<n;i++){
            CHECK(sample_mixed_ms((void *)mainbuf[i])>120);
            end_sample((void *)mainbuf[i]);
        }
    }
    printf("preset %d target %d Miles %lld -> main %d ambient 8 effects %d talk %d%s\n",
        selected,channels,(long long)g.get(3),n,effects,talk,play?" mixed all":"");
    for(int i=0;i<n;i++) release_sample_handle((void *)mainbuf[i]);
    for(int i=0;i<8;i++) release_sample_handle((void *)ambientbuf[i]);
    close_digital_driver(*g.driver);
    *g.driver=NULL;
}
#include "settings_test.h"
int wmain(int argc,WCHAR **argv) {
    CHECK(argc==3);
    setbuf(stdout,NULL);
    WCHAR path[1024];
    swprintf(path,1024,L"%ls\\%ls",argv[1],argv[2]);
    printf("%ls\n",argv[2]);
    base=(byte_t *)LoadLibraryExW(path,NULL,DONT_RESOLVE_DLL_REFERENCES);
    CHECK(base); exe_tls(base);
    swprintf(path,1024,L"%ls\\mss64.dll",argv[1]);
    mss=LoadLibraryW(path); CHECK(mss);
    if (!wcscmp(argv[2],L"call_to_arms_server.exe")) {
        CHECK(!find_audio(base,&game,mss) && !find_audio(base,&editor,mss));
        puts("server skipped OK");
        return 0;
    }
    b=!wcscmp(argv[2],L"call_to_arms.exe")?&game:&editor;
    bind_miles();
    CHECK(!find_audio(base,b==&game?&editor:&game,mss));
    CHECK(find_audio(base,b,mss));
    CHECK(install());
    CHECK(!install());
    settings(L".\\dist\\gem_audio.ini"); CHECK(copies==6 && fill);
    CHECK(add_presets(base,b));
    CHECK(!add_presets(base,b));
    CHECK(add_copies(base,b));
    CHECK(!add_copies(base,b));
    settings_test(b==&editor);
    AIL(startup,int,void);
    AIL(shutdown,void,void);
    AIL(set_redist_directory,const char *,const char *);
    char redist[1024];
    snprintf(redist,sizeof redist,"%ls\\mss",argv[1]);
    set_redist_directory(redist);
    CHECK(startup());
    CHECK(g.get(3)==64);
    *g.ambient=8; *g.media=4;
    *g.mix=(Mix){{.7f,.2f,.02f,.06f,.02f},{1000,1000,1,4,2}};
    /* Exercise native presets. */
    run_case(56,51,36,10,0);
    run_case(128,128,95,26,1);
    run_case(128,128,95,26,0);
    run_case(16,16,11,3,0);
    CHECK(g.get(3)==64);
    run_case(32,32,22,6,0);
    run_case(96,96,70,19,1);
    fill=0; run_case(128,128,90,26,0);
    fill=1; g.mix->share[0]=.6f; g.mix->share[1]=.3f;
    run_case(128,128,77,38,0);
    original=g.open; g.open=fail_first; run_case(128,51,31,15,0);
    CHECK(attempts==2 && g.get(3)==64);
    shutdown();
    puts("ALL OK");
    return 0;
}
