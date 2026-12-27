static int synthetic_position(void *channel) {
    return *(int *)channel;
}
/* Run the actual selection pass with a prebuilt list of sorted contenders.
   Already-playing flags avoid issuing play/stop on artificial sound objects. */
static void selection_test(int ed,int limit,int gap,int available,int expect) {
    byte_t manager[0x180]={0}, chans[12][0x60]={0}, file[0x48]={0};
    int category=0;
    *(int **)file=&category;
    memset(file+0x44,0xda,4);
    *(int *)(base+(ed?0x1311388:0x149f608))=3;
    *(int *)(base+(ed?0x13113d0:0x149f650))=50;
    int (*saved)(void *)=position_ms;
    position_ms=synthetic_position;
    *g.count=128;
    copies=limit;
    *(void **)(manager+0x78)=*(void **)(manager+0x80)=chans;
    *(Mix *)(manager+0xe0)=(Mix){{.7f,.2f,.02f,.06f,.02f},{available,1000,1,4,2}};
    byte_t entries[12][24]={0};
    void **list=(void **)(base+(ed?0x13d3170:0x1575bb8));
    list[0]=entries; list[1]=entries+12; list[2]=list[1];
    for(int i=0;i<12;i++) {
        *(int *)entries[i]=i;
        *(int *)chans[i]=i*gap;
        *(int *)(chans[i]+0x50)=i;
        *(byte_t **)(chans[i]+0x48)=file;
        chans[i][0x40]=4;
        chans[i][0x58]=6;
    }
    ((void (*)(void *,int))(base+(ed?0x37a030:0x4e0620)))(manager,1);
    Stamp *stamp=(Stamp *)(file+0x34);
    int total=stamp->count+(usedRows?rows[0].count:0);
    CHECK(total==expect && stamp->count<=3 && usedRows<=1);
    CHECK(*(uint32_t *)(file+0x44)==0xdadadadau && list[0]==list[1]);
    position_ms=saved;
    memset(list,0,3*sizeof *list);
}
static void interleaved_files(void) {
    int (*saved)(void *)=position_ms;
    position_ms=synthetic_position;
    byte_t track[0x60]={0}, files[2][0x48];
    for(int limit=3;limit<=8;limit++) {
        copies=limit;
        memset(files,0,sizeof files);
        for(int i=0;i<2;i++) memset(files[i]+0x44,0x4f,4);
        unsigned candidate=0;
        for(int n=0;n<=limit;n++) for(int i=0;i<2;i++) {
            *(byte_t **)(track+0x48)=files[i];
            *(int *)track=n*100;
            CHECK(accept_sound(track,candidate++,95,3)==(n<limit));
            *(int *)track+=49;
            CHECK(!accept_sound(track,candidate++,95,3));
            CHECK(*(uint32_t *)(files[i]+0x44)==0x4f4f4f4fu);
        }
        CHECK(usedRows==(limit==3?0u:2u));
        if(usedRows) CHECK(rows[0].count==limit-3 && rows[1].count==limit-3);
    }
    copies=6;
    position_ms=saved;
    puts("Independent file limits 3 through 8 OK, 49 ms duplicates suppressed");
}

/* Capture the native serializer's text through its output interface. */
typedef struct { void **vt; const char *text; } Capture;
static void capture_string(Capture *sink, const char *text) { sink->text=text; }
static void settings_test(int ed) {
    int (*read_name)(const char *)=(void *)(base+(ed?0x2894b0:0x399ac0));
    void (*read_into)(const char *,int *)=(void *)(base+(ed?0x289560:0x399b70));
    const char *(*to_name)(int)=(void *)(base+(ed?0x289780:0x399d90));
    void (*write_name[2])(void *,void *,void *)={
        (void *)(base+(ed?0x28a9d0:0x39afa0)),(void *)(base+(ed?0x28aa70:0x39b040))};
    void *vt[8]={[1]=(void *)capture_string};
    Capture sink={vt,NULL};
    void *writer[2]={NULL,&sink};
    byte_t flags[32]={[0x1a]=2};

    int (*index_value)(int)=(void *)(base+(ed?0x289460:0x399a70));
    void (*index_out)(int,int *)=(void *)(base+(ed?0x289510:0x399b20));
    const int values[]={16,32,56,96,128};
    for (int i=-1;i<=5;i++) {
        int result=0;
        index_out(i,&result);
        CHECK(index_value(i)==result && result==(i<0||i>=5?-1:values[i]));
    }
    puts("Native preset conversion OK");
    byte_t choices[8][56]={0};
    void *list[]={choices,choices,choices+8};
    ((void (*)(void *,void *))(base+(ed?0x28b6a0:0x39bc30)))(list,NULL);
    CHECK(list[1]==choices+5);
    for (int i=0;i<5;i++) CHECK(!strcmp((char *)choices[i],((const char *[]){"16","32","64","96","128"})[i]));
    puts("Native options list: 16 32 64 96 128");
    for (int i=0;i<5;i++) {
        int v=index_value(i),*one=&v,**two=&one;
        CHECK(!strcmp(to_name(v),(char *)choices[i]));
        for(int j=0;j<2;j++) {
            sink.text=NULL;
            write_name[j](&two,writer,flags);
            CHECK(sink.text && !strcmp(sink.text,(char *)choices[i]));
            int result=-99;
            read_into(sink.text,&result);
            CHECK(result==v && read_name(sink.text)==v);
        }
    }
    CHECK(read_name("129")==-1 && to_name(129)==NULL);
    puts("All five buffer choices round-trip via both native writers and name readers");
    selection_test(ed,6,100,95,6);
    selection_test(ed,6,0,95,1);
    selection_test(ed,6,50,95,6);
    selection_test(ed,6,100,4,4);
    interleaved_files();
    selection_test(ed,3,100,95,3);
    selection_test(ed,8,100,95,8);
    selection_test(ed,6,100,95,6);
    puts("Native copy selector: stock 3, enhanced 6 / 8, echo protection, quotas and canary OK");
}
