/* Run the mapped game's MatchAmmo and selector against small synthetic records.
   No game startup, no live process and no writing the installed executable. */
#define TP_TEST
#include "src/gem_targetprofile.c"
#include <stdlib.h>
#define CHECK(title,expect) do { if (!(expect)) {fprintf(stderr,"FAIL: %s (line %d)\n",title,__LINE__);return 1;} ++checks; } while (0)
typedef byte_t *(*MatchAmmo)(byte_t *);
typedef uint8_t (*Selector)(byte_t *,void *,byte_t *);
static void put(byte_t *p,void *v){memcpy(p,&v,8);}
static void number(byte_t *p,uint64_t v){memcpy(p,&v,8);}
static void name(byte_t *p,const char *s,unsigned id){
    memset(p,0,0x60);
    size_t n=strlen(s);
    number(p,id);
    if(n<=15) memcpy(p+0x40,s,n+1);
    else put(p+0x40,(void *)s);
    number(p+0x50,n); number(p+0x58,n>15?n:15);
}
static void vec(byte_t *p,byte_t *b,size_t count){
    put(p+0x308,p); put(p+0x310,p); put(p+0x318,b); put(p+0x320,b+count*0x60);
}
int main(int argc,char **argv)
{
    int checks=0;
    setbuf(stdout,NULL);
    if (argc!=2) return 2;
    printf("%s\n",argv[1]);
    byte_t *base=(byte_t *)LoadLibraryExA(argv[1],NULL,DONT_RESOLVE_DLL_REFERENCES);
    CHECK("load",base);
    const char *err=find_engine(base,&eng);
    if (err) {puts(err);return 1;}
    printf("  getter %llx | ammo %llx | selector %llx | weapon %llx | table %llx\n",
        (unsigned long long)((byte_t *)eng.get-base),(unsigned long long)(eng.ammo-base),
        (unsigned long long)(eng.selector-base),(unsigned long long)(eng.weapon-base),(unsigned long long)(eng.table-base));
    MatchAmmo match=(MatchAmmo)(eng.ammo-0x20);
    Selector select=(Selector)((uintptr_t)(eng.selector-0x30)&~(uintptr_t)15);
    CHECK("match entry",MATCH((byte_t *)match,"\x48\x89\x5c\x24\x20"));
    CHECK("selector entry",MATCH((byte_t *)select,"\x48\x89\x5c\x24\x10"));
    static byte_t actor[0x1600],tags[3*0x60],cover[0x60],ti[0x80],ctx[0x40],ammo[0x1400],
        lists[10*0x80],rows[10][0x398],cls[0x400],weap[0x400],bullet[0x60],filter[0x60];
    byte_t *native=actor+0xde8, *tc=actor+0x1d0;
    name(native,"human",1); actor[0x30]=6; put(actor+0xdc0,cover);
    name(tags,"crew",3); name(tags+0x60,"astartes",2); name(tags+0xc0,"gasmask",4);
    vec(tc,tags,3);
    ti[0x14]=1; put(ti+0x18,actor); put(ctx,ammo); put(ctx+0x10,ti);
    name(bullet,"bullet",5); name(filter,"bullet",5); vec(ammo+0xec8,bullet,1);
    vec(native+0x60,bullet,1); weap[0]=2; vec(weap+0x70,filter,1);
    name(cls+0x10,"human",1);
    for(int i=0;i<10;i++){
        byte_t *list=lists+i*0x80;
        if(i<6) name(list,i<3?"human":"astartes",i<3?1:2);
        else name(list,i<9?"terminator":"custom_heavy_infantry_2",i<9?11:12);
        list[0x60]=(i+1)%3; /* bush, cover, default */
        put(list+0x68,rows[i]); put(list+0x70,rows[i]+0x398);
        vec(rows[i],filter,1); rows[i][0x394]=0x1c;
    }
    lists[9*0x80+0x60]=0; /* custom profile has a default list only */
    put(eng.table,lists); put(eng.table+8,lists+6*0x80);
    CHECK("baseline match",match(ctx)==rows[2]);
    CHECK("baseline human",select(cls,NULL,ti));
    CHECK("baseline weapon",select(weap,NULL,ti));
    name(cls+0x10,"astartes",2);
    CHECK("baseline marine",!select(cls,NULL,ti));
    byte_t *saved=eng.selector;
    eng.selector=eng.weapon+1; /* refuse a conflicting selector, no partial patch */
    CHECK("refuse conflict",install()!=NULL && rel(eng.ammo+5)==(byte_t *)eng.get);
    eng.selector=saved;
    err=install(); if (err) {puts(err);return 1;}
    Engine again;
    CHECK("refuse duplicate",find_engine(base,&again)!=NULL);
    CHECK("original getter",eng.get(ti)==native);
    CHECK("weapon call left intact",rel(eng.weapon+5)==(byte_t *)eng.get);
    CHECK("separate marine class",select(cls,NULL,ti));
    name(cls+0x10,"human",1);
    CHECK("no double match",!select(cls,NULL,ti));
    CHECK("weapon match after",select(weap,NULL,ti));
    name(filter,"rocket",6);
    CHECK("weapon mismatch after",!select(weap,NULL,ti));
    name(filter,"bullet",5);
    for(int i=0;i<3;i++){
        cover[0x24]=(byte_t[]){3,1,0}[i];
        CHECK("marine bush/cover/open",match(ctx)==rows[i+3]);
        vec(tc,tags,1);
        CHECK("human bush/cover/open",match(ctx)==rows[i]);
        CHECK("human selector",select(cls,NULL,ti));
        vec(tc,tags,3);
    }
    byte_t special[0x60]; name(special,"melta",7);
    vec(rows[5],special,1);
    CHECK("marine excludes human-only ammo",match(ctx)==NULL);
    vec(ammo+0xec8,special,1);
    CHECK("marine-only ammo",match(ctx)==rows[5]);
    vec(tc,tags,1);
    CHECK("guard excludes marine-only ammo",match(ctx)==NULL);
    vec(tc,tags,3); vec(rows[5],filter,1); vec(ammo+0xec8,bullet,1);
    name(tags+0x60,"astartes_scout",9);
    CHECK("no prefix match",match(ctx)==rows[2]);
    name(tags+0x60,"astartes",2);
    actor[0x30]=2;
    CHECK("nonhuman",match(ctx)==rows[2] && select(cls,NULL,ti));
    actor[0x30]=6;
    name(native,"fauna",10);
    CHECK("explicit different class",match(ctx)==NULL && ammo_class(ti)==native);
    name(native,"human",1);
    put(eng.table+8,lists+5*0x80);
    CHECK("missing default",match(ctx)==rows[2] && select(cls,NULL,ti));
    put(eng.table+8,lists+sizeof lists);
    CHECK("profile restored",match(ctx)==rows[5]);
    /* Invictus Terminator definitions set the native actor class. No breed tag. */
    actor[0x30]=2;
    name(native,"terminator",11);
    name(cls+0x10,"terminator",11);
    vec(tc,tags,0);
    CHECK("native Terminator rank",select(cls,NULL,ti) && select(weap,NULL,ti));
    for(int i=0;i<3;i++){
        cover[0x24]=(byte_t[]){3,1,0}[i];
        CHECK("native Terminator terrain",match(ctx)==rows[6+i]);
    }
    actor[0x30]=6;
    name(native,"human",1);
    name(cls+0x10,"astartes",2);
    name(tags,"target_astartes",23);
    vec(tc,tags,3);
    CHECK("Marine gameplay and target tags",select(cls,NULL,ti) && match(ctx)==rows[5]);
    /* A valid assignment wins even when it occurs before the legacy tag. */
    name(tags,"target_terminator",21);
    name(cls+0x10,"terminator",11);
    CHECK("prefixed tag gets unprefixed class",select(cls,NULL,ti));
    CHECK("weapon still matched on tagged actor",select(weap,NULL,ti));
    for(int i=0;i<3;i++){
        cover[0x24]=(byte_t[]){3,1,0}[i];
        CHECK("terminator bush/cover/open",match(ctx)==rows[6+i]);
    }
    name(tags,"astartes",2); name(tags+0x60,"target_terminator",21);
    CHECK("legacy tag first",match(ctx)==rows[8] && select(cls,NULL,ti));
    name(tags+0x60,"target_human",22);
    CHECK("marine explicitly human",match(ctx)==rows[2] && !select(cls,NULL,ti));
    name(tags,"crew",3); name(tags+0x60,"target_astartes",23);
    CHECK("non-Marine assigned astartes",match(ctx)==rows[5]);
    name(tags+0x60,"target_custom_heavy_infantry_2",24);
    name(cls+0x10,"custom_heavy_infantry_2",12);
    CHECK("heap class and tag",match(ctx)==rows[9] && select(cls,NULL,ti));
    cover[0x24]=3;
    CHECK("no bush override uses default",match(ctx)==rows[9]);
    cover[0x24]=1;
    CHECK("no cover override uses default",match(ctx)==rows[9]);
    cover[0x24]=0;
    vec(rows[9],special,1);
    CHECK("separate class ammo filter",!match(ctx));
    vec(ammo+0xec8,special,1);
    CHECK("custom-only ammo",match(ctx)==rows[9]);
    vec(ammo+0xec8,bullet,1); vec(rows[9],filter,1);
    /* Rename a loaded profile, change the tag, then relocate the whole table. */
    name(lists+9*0x80,"new_type_42",13);
    CHECK("removed custom class",match(ctx)==rows[2] && !select(cls,NULL,ti));
    name(tags+0x60,"target_new_type_42",25); name(cls+0x10,"new_type_42",13);
    CHECK("newly added profile without rebuild",match(ctx)==rows[9] && select(cls,NULL,ti));
    byte_t moved[sizeof lists]; memcpy(moved,lists,sizeof lists);
    put(eng.table,moved); put(eng.table+8,moved+sizeof moved);
    CHECK("table relocated",ammo_class(ti)==moved+9*0x80 && match(ctx)==rows[9]);
    put(eng.table,lists); put(eng.table+8,lists+sizeof lists);
    vec(rows[9],filter,0);
    CHECK("empty engine-only row rejected",match(ctx)==rows[2] && !select(cls,NULL,ti));
    vec(rows[9],filter,1);
    name(tags+0xc0,"target_terminator",21);
    CHECK("conflicting targets use ordinary default",match(ctx)==rows[2]);
    name(tags,"astartes",2);
    CHECK("conflicting targets on marine",match(ctx)==rows[5]);
    name(tags+0x60,"target_terminator",21); name(tags+0xc0,"target_new_type_42",25);
    CHECK("conflict order does not matter",match(ctx)==rows[5]);
    name(tags+0xc0,"target_terminator",21);
    CHECK("identical tags harmless",match(ctx)==rows[8]);
    name(tags+0xc0,"gasmask",4); name(tags+0x60,"target_bogus",26);
    CHECK("unknown target on Marine",match(ctx)==rows[5]);
    name(tags,"crew",3);
    CHECK("unknown target on guard",match(ctx)==rows[2]);
    name(tags+0x60,"target_",27);
    CHECK("empty suffix",match(ctx)==rows[2]);
    name(tags+0x60,"target_hum",28);
    CHECK("suffix must match entire name",match(ctx)==rows[2]);
    name(tags+0x60,"no_target_terminator",29);
    CHECK("must start with prefix",match(ctx)==rows[2]);
    name(tags+0x60,"target_terminator",21);
    put(eng.table+8,lists+8*0x80);
    CHECK("conditional lists alone insufficient",match(ctx)==rows[2]);
    put(eng.table+8,lists+sizeof lists);
    actor[0x30]=2;
    CHECK("nonhuman with target tag",match(ctx)==rows[2]);
    actor[0x30]=6;
    vec(tc,tags,1);
    CHECK("tag removed",match(ctx)==rows[2]);
    vec(tc,tags,3);
    CHECK("tag restored",match(ctx)==rows[8]);
    name(tags+0x60,"astartes",2);
    put(tc+0x320,tags+1);
    CHECK("broken tag vector",match(ctx)==rows[2]);
    vec(tc,tags,3);
    put(tc+0x310,NULL);
    CHECK("bad self link",match(ctx)==rows[2]);
    vec(tc,tags,3); put(ti+0x18,NULL);
    CHECK("no actor",!match(ctx) && !select(cls,NULL,ti));
    ti[0x14]=0; ti[0x13]=0x10;
    CHECK("non-actor target",eng.get(ti) && ammo_class(ti)==eng.get(ti));
    CHECK("no target",!ammo_class(NULL) && !selector_class(NULL));
    CHECK("both paths hit",seen[AMMO_HIT][0] && seen[SELECTOR_HIT][0]);
    CHECK("bad tag warnings",seen[MISSING][0] && seen[AMBIGUOUS][0]);
    printf("  ALL OK: %d checks\n",checks);
    return 0;
}
