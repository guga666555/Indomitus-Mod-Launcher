#define CAMERA_TEST
#include "../src/gem_camera.c"
#include <stdlib.h>
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"FAILED at line %d: %s\n",__LINE__,#expr); exit(1); } } while(0)
static _Alignas(8) Byte root[0x60],live[0x210],temp[0x210],event[0x40],obj[0x210],other[0x210];
static Byte *profile(void) {return root;}
static int destroyed,resets,frames,step;
static void *release(Byte *o,unsigned flags) { CHECK(flags==1); ++destroyed; return o; }
static void reset_cb(Byte *o) { CHECK(o); ++resets; }
static Values input;
static void *set_field(void *out,const char *key,float **data,const Meta *m) {
    CHECK(m->flags==12);
    switch (step++) {
    case 0: CHECK(key==speedKey && m->range->min==0.03f && **data==0.2f); break;
    case 1: CHECK(!strcmp(key,"shake_strength") && m->range->min==0 && m->range->max==2); **data=input.shake;break;
    case 2: CHECK(!strcmp(key,"outline_strength") && m->range->min==0 && m->range->max==1); **data=input.outline;break;
    default: CHECK(0);
    }
    return out;
}
static void update(Byte *owner,float s,float o) {
    Range range={.03f,.30f};
    Meta m={0,0,&range,12};
    float *speed=(float *)(owner+0x100);
    *speed=0.2f;
    input=(Values){s,o};
    step=0;
    uint64_t out=0;
    CHECK(settings(&out,NULL,&speed,&m)==&out);
    CHECK(step==3 && *speed==0.2f && m.range==&range);
}
static void shake_cb(Byte *self,const Byte *ev) {
    ++frames;
    if (*(const unsigned *)(ev+8)!=FRAME || !*(DWORD *)(self+0x24)) return;
    float sample[3]={2,-6,8};
    memcpy(self+0x14,sample,sizeof sample);
    *(float *)(self+0x2c)=4;
}
static void outline_cb(Byte *self,const Byte *ev) { CHECK(self && ev); ++frames; }
static void expect_pair(float regular,float emphasis) {
    Pair p;
    memcpy(&p,obj+0xdc,sizeof p);
    CHECK(p.regular==regular && p.emphasis==emphasis);
}
int main(void) {
    (void)install; (void)game; (void)editor;
    field=set_field;
    oldDestroy=release;
    oldReset=reset_cb;
    speedKey="camera_speed_third_person";
    oldShake=shake_cb;
    oldOutline=outline_cb;
    manager=obj;
    getOptions=profile;
    *(Byte **)(root+0x40)=live;
    CHECK(read_values().shake==1 && read_values().outline==1);
    update(live,.6f,.5f);
    for (int i=0;i<20;i++) {
        update(temp,1.6f,.1f);
        CHECK(read_values().shake==.6f && read_values().outline==.5f);
        reset(temp);
        CHECK(lookup(temp)->values.shake==1 && read_values().shake==.6f);
        update(temp,0,0);
        CHECK(destroy(temp,1)==temp);
        CHECK(read_values().shake==.6f && read_values().outline==.5f);
        CHECK(lookup(temp)->values.outline==1);
    }
    update(temp,1.5f,.75f);
    Values selected=lookup(temp)->values;
    update(live,selected.shake,selected.outline);
    destroy(temp,1);
    CHECK(read_values().shake==1.5f && read_values().outline==.75f);
    reset(live);
    CHECK(read_values().shake==1 && read_values().outline==1);
    update(live,-1,7);
    CHECK(read_values().shake==0 && read_values().outline==1);
    update(live,NAN,INFINITY);
    CHECK(read_values().shake==1 && read_values().outline==1);
    update(live,9,-3);
    CHECK(read_values().shake==2 && read_values().outline==0);

    *(unsigned *)(event+8)=FRAME;
    *(float *)(obj+0x14)=30;
    shake_event(obj,event);
    CHECK(*(float *)(obj+0x14)==30);
    *(DWORD *)(obj+0x24)=11;
    float scales[]={0,.5f,1,2};
    for (int i=0;i<4;i++) {
        float k=scales[i];
        update(live,k,.5f);
        for (int j=0;j<4;j++) {
            shake_event(obj,event);
            CHECK(*(float *)(obj+0x14)==k*2 && *(float *)(obj+0x18)==k*-6);
            CHECK(*(float *)(obj+0x1c)==k*8 && *(float *)(obj+0x2c)==k*4);
            CHECK(*(DWORD *)(obj+0x24)==11);
        }
    }
    Pair initial={3,5};
    memcpy(obj+0xdc,&initial,sizeof initial);
    outline_event(obj,event);
    expect_pair(3,5);
    obj[0x46]=other[0x46]=1;
    outline_event(other,event);
    CHECK(!seen);
    for (int j=0;j<200;j++) outline_event(obj,event);
    expect_pair(1.5f,2.5f);
    update(live,0,0);
    *(unsigned *)(event+8)=0xfb5;
    outline_event(obj,event);
    shake_event(obj,event);
    expect_pair(1.5f,2.5f);
    CHECK(*(float *)(obj+0x14)==4);
    *(unsigned *)(event+8)=FRAME;
    outline_event(obj,event);
    expect_pair(0,0);
    reset(live);
    outline_event(obj,event);
    expect_pair(3,5);
    Pair reload={5,7};
    memcpy(obj+0xdc,&reload,sizeof reload);
    update(live,1,.5f);
    outline_event(obj,event);
    expect_pair(2.5f,3.5f);
    CHECK(destroy(live,1)==live && !entries);
    CHECK(destroyed==22 && resets==22 && frames==224);
    puts("PASS profile isolation, cancel, apply, reset, lifetime, bounds, frame scaling and outline reload");
    return 0;
}
