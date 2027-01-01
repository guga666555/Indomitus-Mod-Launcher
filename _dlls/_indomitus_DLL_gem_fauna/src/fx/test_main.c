/* GEM Fauna - offline finder test
 * Part of the unity build: #included by gem_fauna.c, not compiled on its own.
 * FX_TEST build only: maps an exe at its image base and runs every finder (tests/run_offline_check.sh).
 */

#ifdef FX_TEST
int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: fx_test <call_to_arms.exe>\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { printf("cannot open %s\n", argv[1]); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *file = malloc(n); if (fread(file, 1, n, f) != (size_t)n) return 2; fclose(f);
    uint32_t pe = *(uint32_t *)(file + 0x3c);
    uint16_t nsec = *(uint16_t *)(file + pe + 6), opt = *(uint16_t *)(file + pe + 20);
    uint64_t base = *(uint64_t *)(file + pe + 24 + 24);
    uint32_t imgsz = *(uint32_t *)(file + pe + 24 + 56);
    g_base = mmap((void *)base, imgsz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (g_base != (uint8_t *)base) { printf("mmap at image base failed\n"); return 1; }
    for (int i = 0; i < nsec; i++) {
        uint8_t *sh = file + pe + 24 + opt + 40 * i;
        uint32_t vs = *(uint32_t *)(sh + 8), va = *(uint32_t *)(sh + 12), rs = *(uint32_t *)(sh + 16), raw = *(uint32_t *)(sh + 20);
        memcpy(g_base + va, file + raw, rs < vs ? rs : vs);
        Sec s = { g_base + va, vs };
        if (!strncmp((char *)sh, ".text", 8)) g_text = s; else if (!strncmp((char *)sh, ".rdata", 8)) g_rdata = s; else if (!strncmp((char *)sh, ".data", 8)) g_data = s; else if (!strncmp((char *)sh, ".pdata", 8)) g_pdata = s;
    }
    printf("%s timestamp %08X\n", argv[1], *(uint32_t *)(file + pe + 8));
    int ok = 1;
    printf("--- fauna finders (required)\n");
    ok &= find_tag_ctor(); ok &= find_prop_cond(); ok &= find_vitality();
    printf("stamina fields: %s\n", find_stamina_fields() ? "found" : "NOT found");
    printf("stamina block: %s\n", find_stamina_block() ? "found" : "NOT found (the stamina bar falls back to: every fauna with stamina above 0)");
    ok &= find_vitality_chassis();
    printf("--- squad finders (required: simulation, every exe)\n");
    ok &= find_squad_select(); ok &= find_squad_elect(); ok &= find_squad_pace(); ok &= find_follow();
    ok &= find_fauna_sprint();
    ok &= find_contact();
    printf("step pather class: %s\n", g_classSite ? "found" : "NOT found");
    ok &= find_ally_filter();
    ok &= find_crush_info();
    printf("crush rule profiles: %s\n", g_pathProfiles ? "found" : "NOT found"); ok &= g_pathProfiles != NULL;
    ok &= find_pair_volumes();
    ok &= find_contact_cands();
    ok &= find_dc_trace();
    ok &= find_sim_flags();
    ok &= find_keep_collider();
    {   /* 0.14.7: in game this dll's sprint hooks (SetMovementMode / SetMovementSpeed) are in the eChassisFoot vtable
           before find_keep_collider walks it; it must find the same slot then - 0.14.6's walk stopped at the first
           replaced slot. */
        static uint8_t hookCode[64];
        int mode = g_footModeSlot, speed = g_footSpeedSlot, ctl = g_footControlSlot, len = 0;
        uint32_t col = g_keepColOff;
        void *oMode = g_vtFoot[mode], *oSpeed = g_vtFoot[speed], *oCtl = g_vtFoot[ctl];
        while (len < 200 && is_code(g_vtFoot[len])) len++;
        g_testHookLo = hookCode; g_testHookHi = hookCode + sizeof hookCode;
        g_vtFoot[mode] = hookCode; g_vtFoot[speed] = hookCode + 16;
        int b = find_keep_collider() && g_footControlSlot == ctl && g_keepColOff == col;
        g_vtFoot[ctl] = hookCode + 48;                                   /* the handler's own slot replaced by someone else: not found, and it says so */
        int c = !find_keep_collider();
        g_vtFoot[mode] = oMode; g_vtFoot[speed] = oSpeed; g_vtFoot[ctl] = oCtl;
        g_testHookLo = g_testHookHi = NULL;
        int d = find_keep_collider() && g_footControlSlot == ctl && g_keepColOff == col;   /* the plain table again */
        printf("eChassisFoot vtable: %d slots. With this dll's own hooks in it (slots %d, %d): control-mode handler %s; with the handler's slot %d replaced by another dll: %s; plain table again: %s\n",
               len, mode, speed, b ? "found" : "NOT FOUND", ctl, c ? "refused" : "NOT refused", d ? "found" : "NOT FOUND");
        ok &= b && c && d && len > ctl;
    }
    ok &= find_dodge();
    ok &= find_soldier_flee();
    ok &= find_kill_credit();
    ok &= find_kill_stats();
    ok &= find_vault();
    ok &= find_fsm_weapons();
    ok &= find_footik();                                         /* 0.17.0; it checks the two hooked prologues itself */
    {   /* 0.15.2: the two hooked entries must be relocatable (install_jmp5 refuses otherwise) */
        int a = prologue_len(g_fwAiming), r = prologue_len(g_fwRequest);
        printf("fsm weapons: AimingState prologue %d bytes, eFsm::Request prologue %d bytes%s\n", a, r, a && r ? "" : " - NOT relocatable");
        ok &= a && r;
    }
    printf("SetSelected: %s\n", g_setSelected ? "found" : "not found (optional)");
    printf("box create finder: %s\n", find_box_create() ? "found" : "NOT found");
    printf("--- bandage finders (simulation)\n");
    ok &= find_bandage();
    ok &= find_bandage_auto();
    ok &= find_healing_event();
    printf("--- conquest resupply finders (game only)\n");
    {
        int r = find_resupply();
        printf("conquest resupply: %s\n", r < 0 ? "no campaign page in this exe (expected for the editor and the server)" : r ? "found" : "NOT found");
        ok &= r != 0;
    }
    printf("--- ui finders (game + editor only)\n");
    int ui = find_ui();
    printf("ui finders: %s\n", ui ? "found" : "not found (expected for the dedicated server)");
    if (ui) printf("head icon finders: %s\n", find_head_icon() ? "found" : "NOT found");
    {
        const char *why = find_icon_height();                   /* game + editor: required; the server has no such code */
        printf("icon height finders: %s%s\n", why ? "NOT found: " : "found", why ? why : "");
        if (ui && why) ok = 0;
    }
    if (ui) printf("direct-control HUD finders: %s\n", find_dcview() ? "found" : "NOT found");
    if (ui) {
        printf("CreateItem prologue (relocated into the stub): "); for (int i = 0; i < CI_PROLOGUE_LEN; i++) printf("%02X ", g_createItemFn[i]); printf("\n");
        printf("resume @ exe+0x%llX, \"%s\"\n", EXE_OFF(g_createItemResume), g_strPanelHuman);
    }
    printf(ok ? "ALL FOUND\n" : "FAILED\n");
    return !ok;
}
#endif
