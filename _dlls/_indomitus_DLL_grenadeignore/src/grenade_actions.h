/* Native hand-grenade commands. Use the action the loader already allocated:
   preserve its network index, storage and destructor. Only change dispatch for
   these three names, before the first item/cursor/button token is read. */
enum { GA_NAME=0x400, GA_READ=4, GA_N=32 };
typedef uintptr_t (*GARead)(void *,void *);
static void **ga_custom, **ga_ap, *ga_table[GA_N+1];
static GARead ga_read;
static const char *const ga_ids[]={"throw_inferno_grenade","throw_gas_grenade","throw_stun_grenade"};

static int ga_prepare(void)
{
    ga_custom=find_vtable_rtti(".?AVeCustom@Action@Interface@@");
    ga_ap=find_vtable_rtti(".?AUe_throw_ap_grenade@Action@Interface@@");
    void **at=find_vtable_rtti(".?AUe_throw_at_grenade@Action@Interface@@");
    void **sk=find_vtable_rtti(".?AUe_throw_sk_grenade@Action@Interface@@");
    if (!ga_custom || !ga_ap || !at || !sk || !in_text(ga_ap[GA_READ]) ||
        ga_custom[GA_READ]!=ga_ap[GA_READ] || ga_custom[18]==ga_ap[18]) return 0;
    /* Verify the engine still uses one implementation for all three throws
       and assigns the action name at +400 in the AP factory. */
    for(int i=1;i<GA_N;i++)
        if(ga_ap[i]!=at[i] || ga_ap[i]!=sk[i] || !in_text(ga_ap[i])) return 0;
    int hits=0;
    for (size_t i=0;i+16<=g_data.n;i+=8) {
        uint8_t **pair=(uint8_t**)(g_data.p+i);
        if (!in_rdata(pair[0]) || !in_text(pair[1])) continue;
        if (pair[0]+17>g_rdata.p+g_rdata.n || memcmp(pair[0],"throw_ap_grenade",17)) continue;
        static const uint8_t lea[]={0x48,0x8d,0x8b,0x00,0x04,0x00,0x00};
        if(pair[1]+144<=g_text.p+g_text.n && find_bytes(pair[1],144,lea,sizeof lea)) hits++;
    }
    if(hits!=1) return 0;
    ga_read=(GARead)ga_custom[GA_READ];
    memcpy(ga_table,ga_ap-1,sizeof ga_table);
    ga_table[1]=ga_custom[0]; /* release the extra eCustom fields on reload */
    return 1;
}
static uintptr_t ga_read_action(void *obj,void *stream)
{
    for(size_t i=0;i<sizeof ga_ids/sizeof *ga_ids;i++) {
        if(!name_is((const uint8_t*)obj+GA_NAME,ga_ids[i])) continue;
        VT(obj)=ga_table+1;
        logf_("native throw: %s (action %u)",ga_ids[i],(unsigned)U8(obj,0x460));
        break;
    }
    return ga_read(obj,stream);
}
