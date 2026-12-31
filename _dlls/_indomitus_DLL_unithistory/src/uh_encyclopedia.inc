#include "uh_book.inc"
static int enc_current, enc_history[32], enc_depth;
static void enc_status(void *win,const char *text)
{
    void *d=find_child(win,"enc_status");
    if (d && VT(d)==V_STEXT && g_setText) {
        MsString s; ms_view(&s,text);
        g_setText(d,&s);
    }
}
static void enc_open(void *win,int open)
{
    uint8_t *box=find_child(win,"enc_query");
    if (box && VT(box)==enc_box && !!(U32(box,O_DLG_FLAGS)&4)!=open) {
        U32(box,O_DLG_FLAGS)=(U32(box,O_DLG_FLAGS)&~4u)|(open?4u:0u);
        ((ThisFn)VT(box)[6])(box);
    }
    if (open) {
        void *d=enc_part(win,"article",enc_current);
        if (!d || !dlg_visible(d)) enc_current=enc_depth=0;
    }
}
static int enc_match(const char *key,const WCHAR *q)
{
    void *e=g_locEntry ? g_locEntry(key) : NULL;
    const MsString *t=e ? g_locText(e) : NULL;
    const char *s=t ? ms_text(t,4095) : NULL;
    if (!s || !strcmp(s,key)) return 0;
    WCHAR text[4096];
    int n=MultiByteToWideChar(CP_UTF8,0,s,-1,text,4096);
    if (!n) return 0;
    int out=0,tag=0;
    for (int i=0;i<n;i++) {
        if (text[i]=='<') tag=1;
        if (!tag) text[out++]=text[i]=='\n'?' ':text[i];
        else if (text[i]=='>') tag=0;
    }
    return FindNLSStringEx(LOCALE_NAME_INVARIANT,FIND_FROMSTART|NORM_IGNORECASE,text,-1,q,-1,NULL,NULL,NULL,0)>=0;
}
static int enc_search(void *win)
{
    uint8_t *box=find_child(win,"enc_query");
    uint8_t *line=box && enc_offset && VT(box)==enc_box ? PTR(box,enc_offset) : NULL;
    const char *s=line && VT(line)==enc_line ? ms_text((const MsString *)(line+O_DLG_TEXT),4096) : NULL;
    WCHAR q[256];
    if (!s || !MultiByteToWideChar(CP_UTF8,0,s,-1,q,256)) { enc_status(win,"?"); return enc_current; }
    WCHAR *p=q; while (*p==' ') p++;
    size_t len=wcslen(p);
    while (len && p[len-1]==' ') p[--len]=0;
    if (!len) {enc_status(win," "); return enc_current;}
    int hits[ENC_COUNT], rank[ENC_COUNT]={0},count=0,next=0;
    for (int i=0;i<ENC_COUNT;i++)
        for (int j=0;enc_words[i][j];j++)
            if (enc_match(enc_words[i][j],p)) {rank[i]=j?2:1;break;}
    for (int r=1;r<=2;r++) for (int i=0;i<ENC_COUNT;i++) if (rank[i]==r) {
        hits[count++]=i;
        if (i==enc_current) next=count;
    }
    if (next>=count) next=0;
    char status[32];
    snprintf(status,sizeof status,"%d / %d",count?next+1:0,count);
    enc_status(win,status);
    return count?hits[next]:enc_current;
}
static int enc_cat(int t)
{
    int c=0;
    while(c+1<ENC_CATS && t>=enc_first[c+1]) c++;
    return c;
}
static int enc_select(void *win,void *root,void *btn)
{
    int prev=enc_current,old=enc_cat(prev),topic=-1,back=0,search=0;
    if (find_child(win,"enc_back")==btn) {
        back=1; topic=enc_depth?enc_history[--enc_depth]:prev;
    } else if (find_child(win,"enc_homebtn")==btn) topic=0;
    else if (find_child(win,"enc_related")==btn) topic=enc_related[prev];
    else if (find_child(win,"enc_find")==btn) {search=1;topic=enc_search(win);}
    else {
        for (int c=0;c<ENC_CATS;c++)
            if (enc_part(root,"category",c)==btn) {topic=enc_first[c];break;}
        if (topic<0) for(int i=enc_first[old];i<enc_first[old+1];i++)
            if (enc_part(root,"topic",i)==btn) {topic=i;break;}
    }
    if (topic<0 || topic>=ENC_COUNT) return 0;
    if (!search) enc_status(win," ");
    if (topic==prev || !enc_part(root,"article",topic)) return 1;
    if (!back) {
        if (enc_depth==32) {
            memmove(enc_history,enc_history+1,31*sizeof(int));
            enc_depth--;
        }
        enc_history[enc_depth++]=prev;
    }
    int cat=enc_cat(topic);
    enc_show(root,"article",prev,0);
    enc_show(root,"mark",prev,0);
    if (cat!=old) {
        enc_show(root,"list",old,0);
        enc_show(root,"catmark",old,0);
        enc_show(root,"list",cat,1);
        enc_show(root,"catmark",cat,1);
    }
    enc_show(root,"article",topic,1);
    enc_show(root,"mark",topic,1);
    enc_current=topic;
    LOG_CAPPED(50,"encyclopedia category %d topic %d",cat,topic);
    return 1;
}
