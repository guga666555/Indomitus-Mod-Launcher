/* UH_TEST: the army check (0.45, 0.51): cases, the five real battles of uh_test_army.inc, made-up battles against the truth */
static unsigned t_rs = 20261222;
static int t_rnd(int n) { t_rs = t_rs * 1103515245u + 12345u; return (int)((t_rs >> 16) % (unsigned)n); }
static int t_wrong;
#define UHT(ok, what) do { int o_ = (ok); if (!o_) t_wrong = 1; printf("    %-4s %s\n", o_ ? "ok" : "FAIL", what); } while (0)

/* ---- armies ---- */
static void t_none(Army *a) { a->men = a->sq = a->pl = 0; }
static void t_squad(Army *a, const char *unit) { Sqd *s = &a->s[a->sq++]; memset(s, 0, sizeof *s); strcpy(s->unit, unit); s->p0 = a->pl; }
/* the next place of the last squad ; breed NULL = empty, "v:x" = not a man */
static PreMan *t_place(Army *a, uint32_t id, const char *breed, const char *who, int battles, int kills)
{
    Plc *p = &a->p[a->pl++]; Sqd *s = &a->s[a->sq - 1]; s->np++;
    p->id = breed ? id : NOBODY; p->battles = breed ? battles : 0; p->man = -1; p->kind = !breed ? 0 : breed[0] == 'v' && breed[1] == ':' ? 'v' : 'h';
    if (p->kind != 'h' || not_lost(breed)) return NULL;
    PreMan *m = &a->m[a->men]; memset(m, 0, sizeof *m); m->id = id; m->sq = a->sq - 1; m->battles = battles; m->kills = kills;
    strcpy(m->name, breed); strcpy(m->squad, s->unit); strcpy(m->pic, "-"); strcpy(m->pname, who);
    p->man = (short)a->men++;
    return m;
}
static void t_army(Army *a, const TSq *s, int n)
{
    t_none(a);
    for (int i = 0; i < n; i++) { t_squad(a, s[i].unit); for (int k = 0; k < s[i].np; k++) t_place(a, s[i].p[k].id, s[i].p[k].breed, s[i].p[k].who, s[i].p[k].battles, 0); }
}
#define T_ARMY(a, t) t_army(a, t, (int)(sizeof t / sizeof t[0]))
/* a card of the kill log ; nsq 0 = without a place */
static Fallen *t_card(int n, char type, const char *breed, const char *squad, const char *who, const char *by, int sq, int pl, int nsq)
{
    Fallen h; memset(&h, 0, sizeof h); h.n = n; h.type = type; h.ktype = by[0] == '-' ? '-' : 'h';
    strcpy(h.name, breed); strcpy(h.squad, squad); strcpy(h.pname, who); strcpy(h.killer, by); strcpy(h.pic, "-");
    if (nsq) { h.seat.sq = (short)sq; h.seat.pl = (short)pl; h.seat.nsq = (short)nsq; }
    fall_push(&h);
    return &g_fall[g_nfall - 1];
}
static Battle t_bat(int n, int fm) { Battle b; memset(&b, 0, sizeof b); b.n = n; b.fm = fm; g_nfall = 0; g_nOff = g_nBid = 0; memset(g_off, 0, sizeof g_off); return b; }
static int t_has(int n, const char *who, const char *by) { int c = 0; for (int i = 0; i < g_nfall; i++) c += g_fall[i].n == n && !strcmp(g_fall[i].pname, who) && (!by || !strcmp(g_fall[i].killer, by)); return c; }
static int t_cards(int n, char type) { int c = 0; for (int i = 0; i < g_nfall; i++) c += g_fall[i].n == n && g_fall[i].type == type; return c; }
/* the kill log's marks for an army of nsq squads with pl places: nobody went over, no ids */
static void t_marks(int nsq, int pl) { g_nOff = nsq; g_nBid = pl; memset(g_off, 0, sizeof g_off); memset(g_bid, 0xFF, sizeof g_bid); }
/* as hulls_back */
static int t_hulls(int n)
{
    static uint32_t id[PLC_MAX]; int k = 0;
    for (int i = 0; i < g_aft.pl; i++) if (g_aft.p[i].id != NOBODY && g_aft.p[i].kind != 'h') id[k++] = g_aft.p[i].id;
    return hulls_core(n, id, k);
}

/* ---- made-up battles ---- */
/* Squads of nine kinds with their places, some of them empty ; as the battle starts, whoever has an id the map has already gets another one (here the lowest free one,
   often somebody else's on the page), and men get other names: new ones, those of others who lose theirs ; nothing changes on the way back ; men and whole squads die
   with and without a killer, men go down and live, go down twice, vehicles are lost with and without their hull, are possessed with everybody in them and are gone
   or come home, captured ones come along, also under the id of somebody dead (that takes a battle of over 20 minutes), call-ins die. Krieg men have 125 names
   between them, Terminators none.
   how: 1 = the kill log knows the places and the ids of the battle (of a few places not, now and then of none), 2 = the first look is after RESUPPLY */
typedef struct { const char *unit, *nation; const char *br[12]; } TKind;
#define T_KINDS 9
static const TKind T_K[T_KINDS] = {
    { "squad_ig", "i", { "mp/ig/sgt", "mp/ig/man", "mp/ig/man", "mp/ig/man", "mp/ig/man", "mp/ig/man", "mp/ig/man", "mp/ig/mg", "mp/ig/medic" } },
    { "squad_ig2", "i", { "mp/ig/sgt", "mp/ig/man", "mp/ig/man", "mp/ig/plasma" } },
    { "squad_dk", "d", { "mp/dk/sgt", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/man", "mp/dk/mg" } },
    { "chimera", "i", { "v:chimera", "mp/ig/crewcommander", "mp/ig/crewman", "mp/ig/crewman" } },
    { "dk_tank", "d", { "v:dk_tank", "mp/dk/crewcommander", "mp/dk/crewman", "mp/dk/crewman", "mp/dk/crewman" } },
    { "terminators", "", { "sm_terminator_sgt_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1", "sm_terminator_tactical_1" } },
    { "mortar", "i", { "v:mortar", "mp/ig/man", "mp/ig/man" } },
    { "lander", "i", { "v:lander", "mp/sm/um_pilot" } },                  /* a pilot is never lost */
    { "scouts", "i", { "mp/ig/scout" } },
};
typedef struct { int sq, pl, st, down, b, k, over, del; const char *br; char nm[16], bn[16], fn[16], by[16]; uint32_t id, bid, fid; } TUnit;   /* nm, id before ; bn, bid in the battle ; fn, fid back home ; st: 0 lives, 1 killed, 2 dead without a killer, 3 a vehicle whose hull comes back, 4 gone and no loss ; down = so often before ; over = went over to the enemy ; del = the body or the wreck is deleted: the place is empty, the id is free */
typedef struct { int kind, dep, poss; TUnit *u[12]; } TSquad;
static int t_isv(const TUnit *u) { return u->br[1] == ':'; }
static TUnit t_u[400]; static int t_nu;
/* a name nobody of his nation among the first n units has in column c (0 nm, 1 bn, 2 fn) ; "" when the 125 are used up */
static char *t_col(TUnit *u, int c) { return c == 0 ? u->nm : c == 1 ? u->bn : u->fn; }
static uint32_t *t_idc(TUnit *u, int c) { return c == 0 ? &u->id : c == 1 ? &u->bid : &u->fid; }
static int t_named(const char *who, int c, const char *skip) { for (int i = 0; i < t_nu; i++) if (skip[i] && !strcmp(t_col(&t_u[i], c), who)) return 1; return 0; }
static int t_used(uint32_t id, int c, const char *in) { for (int i = 0; i < t_nu; i++) if (in[i] && *t_idc(&t_u[i], c) == id) return 1; return 0; }
static void t_name(char *out, char nation, int c, const char *in)
{
    static int fresh;
    out[0] = 0;
    if (nation == 'd') { int s = t_rnd(125); for (int k = 0; k < 125; k++) { char w[16]; snprintf(w, sizeof w, "d%d", (s + k) % 125); if (!t_named(w, c, in)) { strcpy(out, w); return; } } return; }
    for (int k = 0; k < 6; k++) { char w[16]; snprintf(w, sizeof w, "i%d", t_rnd(t_nu + 40)); if (!t_named(w, c, in)) { strcpy(out, w); return; } }
    snprintf(out, 16, "x%d", fresh++);
}
static uint32_t t_id(int c, const char *in) { for (int k = 0; k < 8; k++) { uint32_t id = 0x8000u + (uint32_t)t_rnd(t_nu * 2 + 20) * 3; if (!t_used(id, c, in)) return id; } for (uint32_t id = 0xC000;; id++) if (!t_used(id, c, in)) return id; }

typedef struct { int battles, wrong, amb, ambWrong, dead, silent, up, twice, gone, callin, capt, poss, reid, rename, hulls, byname, blind, lateWrong; } TSum;
static int t_battle(int how, TSum *S, int verbose)
{
    static TSquad Q[24]; static char in[400]; char want[400] = { 0 };
    int ns = 1 + t_rnd(t_rnd(3) ? 9 : 20), wild = t_rnd(3) == 0, seats = how & 1, late = how & 2; static char map[0x10000];
    int ids = seats && t_rnd(8);                                          /* 0 = the kill log knows nothing of the army, only who went down: then nobody goes over */
    t_nu = 0;
    for (int s = 0; s < ns; s++) {                                        /* the army */
        TSquad *q = &Q[s]; memset(q, 0, sizeof *q); q->kind = t_rnd(3) ? t_rnd(T_KINDS) : t_rnd(3) + 2; q->dep = t_rnd(5) != 0;
        const TKind *K = &T_K[q->kind]; int base = t_rnd(3) ? 0 : t_rnd(6), any = 0;
        for (int p = 0; p < 12 && K->br[p]; p++) {
            if (t_rnd(9) == 0 && (any || K->br[p + 1])) continue;
            TUnit *u = &t_u[t_nu]; memset(u, 0, sizeof *u); u->sq = s; u->pl = p; u->br = K->br[p]; u->b = t_rnd(4) ? base : t_rnd(base + 1); u->k = t_rnd(3) ? 0 : t_rnd(9);
            memset(in, 0, sizeof in); memset(in, 1, (size_t)t_nu); t_nu++;
            u->id = t_id(0, in); if (K->nation[0] && !t_isv(u)) t_name(u->nm, K->nation[0], 0, in);
            q->u[p] = u; any = 1;
        }
        if (!any) { ns = s; break; }
    }
    if (!t_nu) return 1;
    /* the battle's map: a unit whose id is taken there gets another one, a man whose name is taken too */
    memset(map, 0, sizeof map); for (int n = t_rnd(3) ? t_rnd(60) : t_rnd(900), at = t_rnd(2) ? 0 : t_rnd(500), i = 0; i < n; i++) map[0x8000 + at + t_rnd(n + 9)] = 1;
    for (int i = 0; i < t_nu; i++) { strcpy(t_u[i].bn, t_u[i].nm); t_u[i].bid = t_u[i].id; in[i] = 1; }
    for (int i = 0; i < t_nu; i++) {
        TUnit *u = &t_u[i]; char nat = T_K[Q[u->sq].kind].nation[0];
        if (map[u->bid]) { u->bid = 0x8000; while (map[u->bid]) u->bid++; S->reid++; }
        map[u->bid] = 1;
        if (u->bn[0] && t_rnd(wild ? 3 : nat == 'd' ? 5 : 14) == 0) { char w[16]; t_name(w, nat, 1, in); strcpy(u->bn, w); S->rename++; }
        for (int k = 0; k < t_nu && t_rnd(3) == 0; k++) if (k != i && in[k] && u->bn[0] && t_u[k].bn[0] && T_K[Q[t_u[k].sq].kind].nation[0] == nat && t_rnd(20) == 0) {   /* he takes the name of another one, who gets a new one */
            strcpy(u->bn, t_u[k].bn); char w[16]; t_name(w, nat, 1, in); strcpy(t_u[k].bn, w); S->rename++; break;
        }
    }
    Battle b = t_bat(9, 0); int ncall = 0;
    for (int s = 0; s < ns; s++) {
        TSquad *q = &Q[s]; int wipe = t_rnd(6) == 0, veh = T_K[q->kind].br[0][1] == ':';
        if (!q->dep) continue;
        q->poss = ids && veh && !wipe && t_rnd(12) == 0 && q->u[0] ? 1 + (t_rnd(3) == 0) : 0;
        for (int p = 0; p < 12; p++) {
            TUnit *u = q->u[p]; if (!u) continue;
            int r = t_rnd(100);
            if (t_isv(u)) u->st = q->poss ? 4 : wipe ? (r < 70 ? 1 : r < 90 ? 3 : 4) : r < 15 ? 1 : r < 30 ? 3 : r < 33 ? 4 : 0;
            else {
                u->st = wipe ? (r < 70 ? 1 : 2) : r < 25 ? 1 : r < 35 ? 2 : 0;
                if (u->bn[0] && t_rnd(8) == 0) u->down = 1 + (t_rnd(4) == 0);
            }
            if (q->poss ? u->st != 1 || t_isv(u) : ids && !t_isv(u) && !u->st && t_rnd(80) == 0) { u->over = 1; u->st = q->poss == 2 ? 0 : 4; u->down = 0; }      /* gone, or home again with the vehicle ; a passenger */
        }
        S->poss += q->poss > 0;
    }
    /* the kill log: who went down and got up first, then the kills, call-ins between them */
    b.fv = 0;
    for (int pass = 0; pass < 3; pass++) for (int i0 = 0, st = t_rnd(t_nu); i0 < t_nu; i0++) {
        TUnit *u = &t_u[(i0 + st) % t_nu]; const char *un = T_K[Q[u->sq].kind].unit; int v = t_isv(u); char by[16];
        if (t_rnd(40) == 0 && ncall < 12) { char w[16]; snprintf(w, sizeof w, "c%d", ncall++); t_card(9, 'h', t_rnd(2) ? "mp/ig/man" : "mp/dk/man", "-", w, "mp/tg/z", 0, 0, 0); b.fm++; S->callin++; }
        if (pass < 2 ? u->down <= pass : u->st != 1 && u->st != 3) continue;
        snprintf(by, sizeof by, "%s%d.%d", pass < 2 ? "first" : "k", (int)(u - t_u), pass);
        strcpy(u->by, by);                                                /* who burns after he went down has the card of the one who put him down */
        Fallen *f = t_card(9, v ? 'v' : 'h', v ? u->br + 2 : u->br, un, u->bn, by, u->sq, u->pl, seats ? ns : 0); f->kills = u->k; f->battles = u->b; f->seat.id = u->bid;
        if (v) { f->mid = u->bid; b.fv++; } else b.fm++;
    }
    /* home again */
    for (int i = 0; i < t_nu; i++) { TUnit *u = &t_u[i]; strcpy(u->fn, u->bn); u->fid = u->bid; in[i] = u->st == 0 || u->st == 3; u->del = !in[i] && t_rnd(2); if (u->del) map[u->bid] = 0; }
    t_none(&g_pre); t_none(&g_aft); memset(g_bid, 0xFF, sizeof g_bid); int nover = 0;
    int ambig = 0, wiped[T_KINDS] = { 0 }, blind[T_KINDS] = { 0 }, away[T_KINDS] = { 0 }, hback[T_KINDS] = { 0 };
    for (int s = 0; s < ns; s++) {
        const TKind *K = &T_K[Q[s].kind]; int left = 0, seen = 0;
        t_squad(&g_pre, K->unit); for (int p = 0; p < 12 && K->br[p]; p++) { TUnit *u = Q[s].u[p]; t_place(&g_pre, u ? u->id : 0, u ? u->br : NULL, u ? u->nm : "", u ? u->b : 0, u ? u->k : 0); if (u && ids && (in[u - t_u] || u->over || u->st == 1 || u->down || t_rnd(6))) g_bid[g_pre.pl - 1] = u->del ? EMPTIED : u->bid; if (u && u->over) { g_off[g_pre.pl - 1] = 1; nover += u->st == 4; } }
        for (int p = 0; p < 12; p++) { TUnit *u = Q[s].u[p]; if (u && in[u - t_u]) { left++; seen |= ids || u->id == u->fid || (u->nm[0] && !strcmp(u->nm, u->fn)); } }
        if (Q[s].u[0] && t_isv(Q[s].u[0])) { away[Q[s].kind] += Q[s].u[0]->st == 4 && !Q[s].poss; hback[Q[s].kind] += Q[s].u[0]->st == 3; }
        if (!left) { wiped[Q[s].kind]++; continue; }
        if (!seen) { blind[Q[s].kind]++; S->blind++; }
        t_squad(&g_aft, K->unit);
        for (int p = 0; p < 12 && K->br[p]; p++) {
            TUnit *u = Q[s].u[p]; int here = u && in[u - t_u];
            if (!here && late && !(K->br[p][1] == ':') && t_rnd(2)) {     /* RESUPPLY: a new man, often under the name and the id of a dead one */
                TUnit *x = &t_u[t_nu]; memset(x, 0, sizeof *x); in[t_nu++] = 0; x->fid = 0x8000; while (t_used(x->fid, 2, in)) x->fid++; if (K->nation[0]) t_name(x->fn, K->nation[0], 2, in); x->sq = s; x->br = K->br[p]; x->st = -1; in[x - t_u] = 1;
                t_place(&g_aft, x->fid, x->br, x->fn, 0, 0);
            } else t_place(&g_aft, here ? u->fid : 0, here ? u->br : NULL, here ? u->fn : "", here ? u->b + Q[s].dep : 0, 0);
        }
    }
    for (int c = t_rnd(8) == 0 ? 1 + t_rnd(2) : 0; c > 0; c--) {                          /* captured: under its own id, or the lowest free one of the map */
        uint32_t id = 0xE000u + (uint32_t)c; if (t_rnd(2)) { id = 0x8000; while (map[id]) id++; map[id] = 1; }
        const TKind *K = &T_K[t_rnd(2) + 3]; int own = t_rnd(3) == 0; t_squad(&g_aft, own ? K->unit : "dg_tank"); t_place(&g_aft, id, own ? K->br[0] : "v:dg_tank", "", 0, 0); for (int p = 1; own ? K->br[p] != NULL : p < 2; p++) t_place(&g_aft, 0, NULL, "", 0, 0); S->capt++; if (own && !ids) ambig = 1;
    }
    for (int k = 0; k < T_KINDS; k++) ambig |= (blind[k] && (wiped[k] || blind[k] > 1)) || (away[k] && hback[k]);     /* a squad nobody of whom kept his id or his name, and another of its kind is gone: nobody can tell which ; or a vehicle is missing without a kill and a shot one of its kind is back: the shot one is on the list then */
    g_nOff = ids ? ns : 0; g_nBid = ids ? g_pre.pl : 0;
    int before = g_nfall, back = 0, byname = 0, r;
    bat_push(&b); r = army_lost_core(&g_bat[g_nbat - 1], late ? 1 : 0, &back, &byname); t_hulls(9); b = g_bat[--g_nbat];
    /* the truth */
    int need = ncall, needv = 0, bad = 0, dead = 0; char used[MAX_FALL] = { 0 };
    for (int i = 0; i < t_nu; i++) {
        TUnit *u = &t_u[i]; int v = t_isv(u), pilot = !v && not_lost(u->br); const char *un = T_K[Q[u->sq].kind].unit;
        if (u->st < 0) continue;
        S->up += !u->st && u->down; S->twice += u->st == 1 && u->down;
        if (v) S->hulls += u->st == 3;
        int cards = pilot ? (seats ? u->st && (u->down || u->st == 1) : u->down || u->st == 1) : v ? u->st == 1 : u->st == 1 || u->st == 2;     /* a pilot gets none, but keeps his own */
        dead += cards; want[i] = (char)cards; if (v) needv += cards; else need += cards;
        if (!v && !pilot) { S->dead += u->st == 1; S->silent += u->st == 2; }
        for (int c = 0; c < cards; c++) {
            int hit = -1;
            for (int k = 0; k < g_nfall && hit < 0; k++) {
                const Fallen *f = &g_fall[k];
                if (used[k] || f->type != (v ? 'v' : 'h') || strcmp(f->name, v ? u->br + 2 : u->br) || strcmp(f->squad, un)) continue;
                if (!pilot && !v && (strcmp(f->pname, u->nm) || (seats && strcmp(f->killer, u->by[0] ? u->by : "-")))) continue;
                if (seats && !pilot && u->st == 1 && strcmp(f->killer, u->by)) continue;
                if (!v && !pilot && (seats || u->nm[0]) && (f->battles != u->b || f->kills != u->k) && (seats || f->ktype == '-')) continue;
                hit = k;
            }
            if (hit < 0) bad++; else used[hit] = 1;
        }
    }
    int count = r < 0 || t_cards(9, 'h') != need || b.fm != need, countv = t_cards(9, 'v') != needv || b.fv != needv;
    S->battles++; S->byname += byname; S->gone += r < 0; S->amb += ambig;
    int ok = !bad && !count && (!countv || !seats) && (r < 0 || g_over == nover);     /* a hull without a place is looked for by its id: not exact */
    if (!ok && ambig) { S->ambWrong++; ok = 1; }
    if (!ok && late) { S->lateWrong++; ok = 1; }
    if (!ok) S->wrong++;
    if (!ok && verbose) {
        printf("      wrong: how %d, %d squads, %d units, %d dead -> r %d, %d cards of men (want %d), fm %d, %d of vehicles (want %d), fv %d, %d missing ; cards before %d, back %d\n", how, ns, t_nu, dead, r, t_cards(9, 'h'), need, b.fm, t_cards(9, 'v'), needv, b.fv, bad, before, back);
        for (int i = 0; i < t_nu; i++) { TUnit *u = &t_u[i]; if (u->st >= 0) printf("        sq %d%s pl %d %-26s b%d %-5s %04x | %-5s %04x | %-5s %04x %s%s want %d\n", u->sq, Q[u->sq].dep ? "" : " home", u->pl, u->br, u->b, u->nm, u->id, u->bn, u->bid, u->st == 0 || u->st == 3 ? u->fn : "-", u->st == 0 || u->st == 3 ? u->fid : 0,
            u->st == 1 ? "killed" : u->st == 2 ? "burned" : u->st == 3 ? "hull back" : u->st == 4 ? "gone, no loss" : "", u->over ? " over" : u->down ? " went down" : "", want[i]); }
        for (int k = 0; k < g_nfall; k++) printf("        card%s %c %-26s %-5s %-10s by %s battles %d mid %x\n", used[k] ? "" : " *", g_fall[k].type, g_fall[k].name, g_fall[k].pname, g_fall[k].squad, g_fall[k].killer, g_fall[k].battles, g_fall[k].mid);
    }
    return ok;
}
static int t_battles(int runs, int how)
{
    TSum S; memset(&S, 0, sizeof S); int shown = 0, log0 = cfg_log, lines0 = g_lines;
    cfg_log = 0; g_lines = 1 << 30;                                       /* quiet: hulls_core writes a line for every vehicle */
    for (int i = 0; i < runs; i++) shown += !t_battle(how, &S, shown < 2);
    cfg_log = log0; g_lines = lines0;
    printf("      %d battles, %s, %s: %d men killed, %d dead without a killer, %d went down and live, %d went down before they died, %d call-ins, %d vehicles whose hull came back, %d possessed, %d captured ; %d new ids, %d new names ; %d cards matched by the name ; "
           "%d battles wrong ; %d squads nobody could know again by an id or a name, in %d battles that may matter, %d of them wrong%s", S.battles, how & 1 ? "places known" : "places not known", how & 2 ? "first look after RESUPPLY" : "read as it was loaded", S.dead, S.silent, S.up, S.twice, S.callin, S.hulls, S.poss, S.capt, S.reid, S.rename, S.byname, S.wrong, S.blind, S.amb, S.ambWrong, how & 2 ? "" : "\n");
    if (how & 2) printf(" ; %d late looks not exact\n", S.lateWrong);
    return (how & 1 ? S.wrong > 0 : S.wrong * 50 > runs) || S.ambWrong * (how == 1 ? 1000 : 150) > runs || S.lateWrong * (how & 1 ? 2000 : 50) > runs;
}

/* ---- cases ---- */
static int t_army_check(void)
{
    const char *ST = "mp/sm/warhammer/ult_aux_storm", *TT = "sm_terminator_tactical_1", *PD = "mp/ig/warhammer/ig_pdf_autogun", *KR = "mp/ig/warhammer/dk_crewman", *SQ = "squad_pdf_autogun(ig)";
    int nb0 = g_nbat, nf0 = g_nfall, back = 9, bn = 0, r;
    Army *A = &g_pre, *N = &g_aft;
    printf("  army check (0.45, 0.51):\n");
    {
        Battle b = t_bat(5, 1); t_card(5, 'h', ST, "sq_a", "", "mp/x", 0, 1, 3);
        t_none(A); t_squad(A, "sq_a"); t_place(A, 1, ST, "", 0, 0); t_place(A, 2, ST, "", 0, 0); t_squad(A, "sq_b"); t_place(A, 3, TT, "", 2, 4); t_place(A, 4, TT, "", 0, 0); t_squad(A, "sq_c"); t_place(A, 5, "sm_terminator_apothecary_1", "", 0, 0);
        t_none(N); t_squad(N, "sq_a"); t_place(N, 1, ST, "", 1, 0); t_place(N, 0, NULL, "", 0, 0); t_squad(N, "sq_d"); t_place(N, 9, "v:dg_tank", "", 0, 0); t_place(N, 0, NULL, "", 0, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 3 && !back && !bn && b.fm == 4 && g_nfall == 4 && !strcmp(g_fall[1].name, TT) && g_fall[1].kills == 4 && g_fall[1].battles == 2 && g_fall[1].type == 'h' && g_fall[1].n == 5 &&
            !strcmp(g_fall[1].killer, "-") && !strcmp(g_fall[3].squad, "sq_c"), "two squads lost as a whole, a captured tank: the lost men are added once");
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(!r && !back && g_nfall == 4 && b.fm == 4, "looked at again: nothing changed");
        t_none(N); t_squad(N, "sq_x"); t_place(N, 7, ST, "", 1, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == -1 && !back && g_nfall == 4 && b.fm == 4, "nobody of before is there, but others are: nothing changed");
        *N = *A; b = t_bat(5, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(!r && !g_nfall && !b.fm, "all there: nothing added");
        N->p[4].kind = 0; N->p[4].man = -1; N->men--;
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(!r && !g_nfall, "a place is filled, its unit is not there: no loss");
    }
    {   /* the battles of Dec 22 2026 in the throwaway campaigns, dead by the result screen and the saves */
        static const char *dead4[7] = { "Tobin Bray", "Edmund Cross", "Justinian Snow", "Sigrid Kane", "Cormac Dravon", "Regulus Briggs", "Roderic Cliff" };
        static const char *dead5[7] = { "Scipio Usher", "Gaius Wolf", "Hadrian Fletcher", "Walter Grix", "Lysander Muck", "Karl Thorne", "Edmund Lake" };
        int ok = 0;
        T_ARMY(A, t_b4); T_ARMY(N, t_a4);
        for (int seats = 0; seats < 2; seats++) {
            Battle b = t_bat(3, 5);
            for (int i = 0; i < 5; i++) for (int k = 0; k < A->pl; k++) {
                const Plc *p = &A->p[k]; if (p->man < 0 || strcmp(A->m[p->man].pname, dead4[i])) continue;
                int s = A->m[p->man].sq; t_card(3, 'h', A->m[p->man].name, SQ, dead4[i], "mp/tg/x", s, k - A->s[s].p0, seats ? A->sq : 0);
            }
            Fallen *v = t_card(3, 'v', "chimera_ac_hkm_pintle", "chimera_ac_hkm_pintle", "", "mp/tg/x", 0, 0, seats ? A->sq : 0); v->mid = A->p[0].id; b.fv = 1; bat_push(&b);
            r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(3); b = g_bat[g_nbat - 1];
            ok = r == 2 && !back && b.fm == 7 && g_nfall == 8 && b.fv == 1 && bn == (seats ? 0 : 5);
            for (int i = 0; i < 7; i++) ok &= t_has(3, dead4[i], i < 5 ? "mp/tg/x" : "-") == 1;
            UHT(ok, seats ? "battle 3 of Dec 22 (51 men, 7 dead, 12 new ids, 3 new names): 2 added, the 7 dead" : "the same without places: the same 7");
            r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn);
            UHT(r == 0 && !back && g_nfall == 8, "looked at again: nothing changed");
            int wolf = 0, bray = 0; for (int k = 0; k < A->pl; k++) { if (A->p[k].man >= 0 && !strcmp(A->m[A->p[k].man].pname, "Gaius Wolf")) wolf = k; if (A->p[k].man >= 0 && !strcmp(A->m[A->p[k].man].pname, "Tobin Bray")) bray = k; }
            int sw = A->m[A->p[wolf].man].sq, sb = A->m[A->p[bray].man].sq;
            t_card(3, 'h', PD, SQ, "Gaius Wolf", "mp/tg/w", sw, wolf - A->s[sw].p0, seats ? A->sq : 0); t_card(3, 'h', PD, SQ, "Tobin Bray", "mp/tg/2nd", sb, bray - A->s[sb].p0, seats ? A->sq : 0);
            t_card(2, 'h', PD, SQ, "Gavriel Vanes", "mp/tg/x", 0, 0, 0); g_bat[g_nbat - 1].fm = 9;
            r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn);
            UHT(!r && back == 2 && g_bat[g_nbat - 1].fm == 7 && g_nfall == 9 && t_has(3, "Tobin Bray", "mp/tg/2nd") == 1 && !t_has(3, "Tobin Bray", "mp/tg/x") && !t_has(3, "Gaius Wolf", NULL) && t_has(2, "Gavriel Vanes", NULL) == 1,
                "went down and lives: off the list; went down twice: his last card stays; other battles are not touched");
            g_nbat--;
        }
        for (int s = 0; s < 2; s++) {
            Battle b = t_bat(4, 0); T_ARMY(A, t_b5); T_ARMY(N, t_a5);     /* the save is from after RESUPPLY: 13 new men */
            for (int k = 0; !s && k < N->pl; k++) if (N->p[k].man >= 0 && N->p[k].battles < A->p[k].battles + (A->p[k].id != NOBODY && k >= A->s[1].p0)) { N->p[k].id = NOBODY; N->p[k].man = -1; }
            r = army_lost_core(&b, s, &back, &bn); ok = r == 7 && b.fm == 7 && !back;
            for (int i = 0; i < 7; i++) ok &= t_has(4, dead5[i], "-") == 1;
            UHT(ok, s ? "battle 4 of Dec 22, first look after RESUPPLY (13 new men): the same 7" : "battle 4 of Dec 22 (45 men, nobody seen to die): the 7 dead");
        }
        Battle b = t_bat(1, 0); T_ARMY(A, t_b1); T_ARMY(N, t_a1); r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == A->men - N->men && b.fm == r && r == 6, "battle 1: 6 of 18");
        b = t_bat(2, 0); T_ARMY(A, t_b2); T_ARMY(N, t_a2); r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == A->men - N->men && r == 12, "battle 2: 12 of 14");
        b = t_bat(3, 0); T_ARMY(A, t_b3); T_ARMY(N, t_a3); Fallen *v = t_card(3, 'v', "chimera_ac_hkm_pintle", "chimera_ac_hkm_pintle", "", "mp/tg/x", 0, 0, A->sq);
        for (int k = 0; k < A->pl; k++) if (A->p[k].kind == 'v') { v->mid = v->seat.id = 0x8000; for (int s = 0; s < A->sq; s++) if (k >= A->s[s].p0 && k < A->s[s].p0 + A->s[s].np) { v->seat.sq = (short)s; v->seat.pl = (short)(k - A->s[s].p0); } }
        b.fv = 1; bat_push(&b); r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(3);
        UHT(r == 15 && g_bat[g_nbat - 1].fm == 15 && !g_bat[g_nbat - 1].fv && !t_cards(3, 'v'), "battle 3 of the first campaign: all 15 men, the hull came back under its new id and is no loss");
        g_nbat--;
    }
    {   /* names go round ; the first is killed under a name another one has now */
        for (int seats = 0; seats < 2; seats++) {
            Battle b = t_bat(4, 2);
            t_none(A); t_squad(A, "k"); t_place(A, 0xec05, KR, "70", 0, 0); t_place(A, 0xec09, KR, "116", 0, 0); t_place(A, 0xec0d, KR, "75", 0, 0);
            t_none(N); t_squad(N, "k"); t_place(N, 0, NULL, "", 0, 0); t_place(N, 0xec09, KR, "75", 1, 0); t_place(N, 0, NULL, "", 0, 0);
            t_card(4, 'h', KR, "k", "70", "by70", 0, 0, seats); t_card(4, 'h', KR, "k", "121", "by75", 0, 2, seats);
            r = army_lost_core(&b, 0, &back, &bn);
            UHT(!r && !back && b.fm == 2 && t_has(4, "70", "by70") == 1 && t_has(4, "75", "by75") == 1, seats ? "names go round in a crew: 70 and 75 are dead, 116 lives" : "the same without places");
            b = t_bat(4, 1); t_none(A); t_squad(A, "k"); t_place(A, 1, KR, "78", 0, 0); t_place(A, 2, KR, "19", 0, 0); t_place(A, 3, KR, "20", 0, 0);
            t_none(N); t_squad(N, "k"); t_place(N, 0, NULL, "", 0, 0); t_place(N, 2, KR, "19", 1, 0); t_place(N, 9, KR, "58", 1, 0); t_card(4, 'h', KR, "k", "17", "x", 0, 0, seats);
            r = army_lost_core(&b, 0, &back, &bn);
            UHT(!r && !back && b.fm == 1 && t_has(4, "78", "x") == 1, seats ? "killed under a new name, another one came back with a new name and id" : "the same without places");
        }
    }
    {   /* Terminators have no names: two squads, one gone, the other with new ids ; the battle counts tell them apart */
        Battle b = t_bat(6, 1); t_none(A); t_squad(A, "t"); t_place(A, 1, TT, "", 3, 7); t_place(A, 2, TT, "", 3, 0); t_squad(A, "t"); t_place(A, 3, TT, "", 0, 0); t_place(A, 4, TT, "", 0, 0);
        t_none(N); t_squad(N, "t"); t_place(N, 0x500, TT, "", 1, 0); t_place(N, 0, NULL, "", 0, 0); t_card(6, 'h', TT, "t", "", "x", 1, 1, 2);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 2 && !back && b.fm == 3 && g_fall[1].battles == 3 && g_fall[1].kills == 7 && !strcmp(g_fall[0].killer, "x"), "Terminators: the squad of 3 battles is gone, one man of the other");
        b = t_bat(6, 0); t_none(N); t_squad(N, "t"); t_place(N, 0x500, TT, "", 4, 0); t_place(N, 0x501, TT, "", 9, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 2 && b.fm == 2, "a battle count that does not go on: the squad is still taken for the only one it can be");
    }
    {   /* no kill in the battle, so no ids of it ; the ids say one thing, the battle counts another */
        Battle b = t_bat(6, 0); t_none(A); t_squad(A, "t"); t_place(A, 1, TT, "", 3, 7); t_place(A, 2, TT, "", 3, 0); t_squad(A, "t"); t_place(A, 3, TT, "", 0, 0); t_place(A, 4, TT, "", 0, 0);
        t_none(N); t_squad(N, "t"); t_place(N, 1, TT, "", 1, 0); t_place(N, 2, TT, "", 1, 0); r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 2 && b.fm == 2 && g_fall[0].battles == 3 && g_fall[1].battles == 3, "Terminators of 3 battles and new ones, one battle each comes back: the new ones, whatever their ids");
        b = t_bat(6, 0); t_none(A); t_squad(A, "t"); t_place(A, 1, TT, "", 1, 0); t_place(A, 2, TT, "", 1, 0); t_squad(A, "t"); t_place(A, 3, TT, "", 1, 7); t_place(A, 4, TT, "", 1, 7); t_squad(A, "t"); t_place(A, 5, TT, "", 1, 0); t_place(A, 6, TT, "", 1, 0);
        t_none(N); t_squad(N, "t"); t_place(N, 1, TT, "", 2, 0); t_place(N, 2, TT, "", 2, 0); t_squad(N, "t"); t_place(N, 0x40, TT, "", 2, 0); t_place(N, 6, TT, "", 2, 0); r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 2 && b.fm == 2 && g_fall[0].kills == 7 && g_fall[1].kills == 7, "three squads alike, the middle one is gone: told by the ids of the page");
    }
    {   /* two squads alike, one is gone, of the other one man lives ; the new men of RESUPPLY have the ids the dead of the first had in the battle */
        Battle b = t_bat(6, 0); t_none(A); t_squad(A, "t"); t_place(A, 1, TT, "", 2, 7); t_place(A, 2, TT, "", 2, 0); t_place(A, 3, TT, "", 2, 0); t_squad(A, "t"); t_place(A, 4, TT, "", 2, 5); t_place(A, 5, TT, "", 2, 0); t_place(A, 6, TT, "", 2, 0);
        t_marks(2, 6); for (int i = 0; i < 6; i++) g_bid[i] = (uint32_t)(i < 3 ? 11 + i : 18 + i);
        t_none(N); t_squad(N, "t"); t_place(N, 21, TT, "", 3, 5); t_place(N, 12, TT, "", 0, 0); t_place(N, 13, TT, "", 0, 0); r = army_lost_core(&b, 1, &back, &bn); int k7 = 0, k5 = 0; for (int i = 0; i < g_nfall; i++) { k7 += g_fall[i].kills == 7; k5 += g_fall[i].kills == 5; }
        UHT(r == 5 && b.fm == 5 && k7 == 1 && !k5, "a new man with the id a dead man of another squad had in the battle is not him"); t_marks(0, 0);
    }
    {   /* nobody comes back ; more dead than the kill log has cards */
        Battle b = t_bat(7, 1); t_none(A); t_squad(A, "p"); t_place(A, 1, PD, "A", 0, 0); t_place(A, 2, PD, "B", 0, 0); t_place(A, 3, "v:tank", "", 0, 0); t_none(N); t_card(7, 'h', PD, "p", "B", "x", 0, 1, 1);
        Fallen *v = t_card(7, 'v', "tank", "p", "", "x", 0, 2, 1); v->mid = 3; b.fv = 1; bat_push(&b);
        r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(7); b = g_bat[--g_nbat];
        UHT(r == 1 && b.fm == 2 && b.fv == 1 && t_has(7, "A", "-") == 1 && t_cards(7, 'v') == 1 && !hull_pending(7), "nobody comes back: all are on the list, the tank too");
        b = t_bat(7, 3); t_card(7, 'h', PD, "p", "B", "x", 0, 1, 1);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 1 && b.fm == 3 && g_nfall == 2, "deaths past the cap of the kill log's cards: counted once");
    }
    {   /* possessed ; pilots ; call-ins ; a vehicle's id that another unit has now */
        Battle b = t_bat(8, 5); t_none(A); t_squad(A, "tank"); t_place(A, 1, "v:tank", "", 0, 0); t_place(A, 2, KR, "a", 0, 0); t_place(A, 3, KR, "b", 0, 0); t_place(A, 4, KR, "c", 0, 0);
        t_squad(A, "lander"); t_place(A, 5, "v:lander", "", 0, 0); t_place(A, 6, "mp/sm/warhammer/um_pilot", "Pilot", 0, 0); t_squad(A, "tank"); t_place(A, 7, "v:tank", "", 0, 0); t_place(A, 8, KR, "d", 0, 0); t_place(A, 9, KR, "e", 0, 0); t_place(A, 10, KR, "f", 0, 0);
        t_none(N); t_squad(N, "lander"); t_place(N, 5, "v:lander", "", 1, 0); t_place(N, 0, NULL, "", 0, 0); t_squad(N, "tank"); t_place(N, 0, NULL, "", 0, 0); t_place(N, 0x80, KR, "d", 1, 0); t_place(N, 9, KR, "e", 1, 0); t_place(N, 7, KR, "f", 1, 0);
        t_marks(3, A->pl); g_off[0] = g_off[1] = g_off[3] = 1; g_bid[4] = 5; g_bid[7] = 0x80; g_bid[8] = 9; g_bid[9] = 7; t_card(8, 'h', KR, "tank", "b", "x", 0, 2, 3); t_card(8, 'h', "mp/sm/warhammer/um_pilot", "lander", "Pilot", "x", 1, 1, 3); t_card(8, 'h', KR, "-", "d", "y", 0, 0, 0); t_card(8, 'h', KR, "-", "z", "w", 0, 0, 0); t_card(8, 'h', KR, "-", "z", "y", 0, 0, 0);
        Fallen *v = t_card(8, 'v', "tank", "tank", "", "x", 2, 0, 3); v->mid = 0x77; b.fv = 1; bat_push(&b);
        r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(8); b = g_bat[--g_nbat];
        UHT(!r && back == 1 && b.fm == 4 && g_over == 3 && t_has(8, "b", "x") == 1 && !t_has(8, "a", NULL) && !t_has(8, "c", NULL), "possessed: only the man killed before is on the list");
        UHT(t_has(8, "Pilot", "x") == 1 && t_has(8, "d", "y") == 1 && t_has(8, "z", NULL) == 1 && t_has(8, "z", "y") == 1, "a pilot's card and call-ins are left alone, also with the name of a living man ; a call-in who went down twice has one card");
        b = t_bat(8, 0); g_nOff = 0; for (int i = 0; i < 3; i++) t_card(8, 'h', KR, "-", "z", "w", 0, 0, 0)->seat.id = i ? 0x8102 : 0x8101;
        t_none(A); t_squad(A, "sq"); t_place(A, 1, KR, "a", 0, 0); t_none(N); t_squad(N, "sq"); t_place(N, 1, KR, "a", 1, 0); r = army_lost_core(&b, 0, &back, &bn);
        UHT(!r && back == 1 && b.fm == 2 && t_has(8, "z", NULL) == 2, "two call-ins, the second with the name of the first, whose body is gone: a card for each");
        b = t_bat(8, 5); t_none(A); t_squad(A, "tank"); t_place(A, 1, "v:tank", "", 0, 0); t_place(A, 2, KR, "a", 0, 0); t_place(A, 3, KR, "b", 0, 0); t_place(A, 4, KR, "c", 0, 0);
        t_squad(A, "lander"); t_place(A, 5, "v:lander", "", 0, 0); t_place(A, 6, "mp/sm/warhammer/um_pilot", "Pilot", 0, 0); t_squad(A, "tank"); t_place(A, 7, "v:tank", "", 0, 0); t_place(A, 8, KR, "d", 0, 0); t_place(A, 9, KR, "e", 0, 0); t_place(A, 10, KR, "f", 0, 0);
        t_none(N); t_squad(N, "lander"); t_place(N, 5, "v:lander", "", 1, 0); t_place(N, 0, NULL, "", 0, 0); t_squad(N, "tank"); t_place(N, 0, NULL, "", 0, 0); t_place(N, 0x80, KR, "d", 1, 0); t_place(N, 9, KR, "e", 1, 0); t_place(N, 7, KR, "f", 1, 0);
        v = t_card(8, 'v', "tank", "tank", "", "x", 2, 0, 3); v->mid = 0x77; b.fv = 1; bat_push(&b); army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(8); b = g_bat[--g_nbat];
        UHT(t_cards(8, 'v') == 1 && b.fv == 1, "a lost tank is on the list, whoever has its id now");
        for (int k = 0; k < 2; k++) {
            b = t_bat(8, 0); t_marks(3 - !k, A->pl + k); memset(g_off, 1, sizeof g_off); r = army_lost_core(&b, 0, &back, &bn);
            UHT(r == 3 && !g_over, k ? "nor of one with another number of places" : "marks of an army with another number of squads do not count");
        }
        b = t_bat(8, 2); for (int i = 0; i < 4; i++) t_card(8, 'h', i < 2 ? KR : TT, "-", "", "w", 0, 0, 0)->seat.id = i < 2 ? 0x8101 : 0x8102;
        t_card(8, 'h', KR, "-", "", "w", 0, 0, 0)->seat.id = 0x8103; t_card(8, 'h', KR, "-", "", "w", 0, 0, 0); t_card(8, 'h', KR, "-", "", "w", 0, 0, 0);
        t_none(A); t_squad(A, "sq"); t_place(A, 1, KR, "a", 0, 0); t_none(N); t_squad(N, "sq"); t_place(N, 1, KR, "a", 1, 0); r = army_lost_core(&b, 0, &back, &bn);
        UHT(!r && back == 1 && b.fm == 6, "call-ins without a name: the one with one id twice has one card, others, Terminators and those without an id one each");
    }
    {   /* two alike, one of them is gone */
        const char *DR = "v:sm_dreadnought", *TK = "v:dg_tank", *SN = "mp/ig/sniper"; Fallen *f;
        Battle b = t_bat(8, 0); t_none(A); t_squad(A, "dread"); t_place(A, 1, DR, "", 0, 0); t_squad(A, "dread"); t_place(A, 2, DR, "", 0, 0); t_none(N); t_squad(N, "dread"); t_place(N, 1, DR, "", 1, 0);
        f = t_card(8, 'v', DR + 2, "dread", "", "x", 0, 0, 2); f->mid = f->seat.id = 0x91; b.fv = 1; bat_push(&b);
        r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(8); b = g_bat[--g_nbat];
        UHT(!r && b.fv == 1 && t_cards(8, 'v') == 1, "one Dreadnought is shot, the other one comes back under its id: the shot one is on the list");
        b = t_bat(8, 0); t_card(8, 'v', DR + 2, "dread", "", "x", 0, 0, 2)->mid = 1; g_fall[0].seat.id = 5; b.fv = 1; bat_push(&b); r = army_lost_core(&g_bat[g_nbat - 1], 1, &back, &bn); t_hulls(8); b = g_bat[--g_nbat];
        UHT(!r && b.fv == 1 && t_cards(8, 'v') == 1, "the same in a late look");
        b = t_bat(8, 1); t_none(A); t_squad(A, "sn"); t_place(A, 1, SN, "A", 0, 0); t_squad(A, "sn"); t_place(A, 2, SN, "B", 0, 0); t_none(N); t_squad(N, "sn"); t_place(N, 9, SN, "A", 1, 0);
        f = t_card(8, 'h', SN, "sn", "A", "x", 1, 0, 2); f->seat.id = 9;
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 1 && back == 1 && b.fm == 1 && t_has(8, "A", "-") == 1, "sniper A burns, B went down as A (another name and id in the battle) and comes home as he was there: A is on the list");
        b = t_bat(8, 0); t_none(A); t_squad(A, "tank"); t_place(A, 1, TK, "", 0, 0); t_place(A, 2, KR, "a", 0, 0); t_squad(A, "tank"); t_place(A, 3, TK, "", 0, 0); t_place(A, 4, KR, "b", 0, 0);
        t_none(N); t_squad(N, "tank"); t_place(N, 3, TK, "", 1, 0); t_place(N, 4, KR, "b", 1, 0); t_squad(N, "tank"); t_place(N, 7, TK, "", 1, 0); t_place(N, 0, NULL, "", 0, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 1 && b.fm == 1 && t_has(8, "a", "-") == 1, "one of two tanks is lost, a third of the kind is captured: the first one's man is on the list");
        b = t_bat(8, 0); t_none(A); t_squad(A, "x"); t_place(A, 5, KR, "c", 0, 0); t_squad(A, "tank"); t_place(A, 1, TK, "", 3, 0);
        t_none(N); t_squad(N, "x"); t_place(N, 5, KR, "c", 1, 0); t_squad(N, "tank"); t_place(N, 1, TK, "", 1, 0); t_card(8, 'v', TK + 2, "tank", "", "x", 1, 0, 2)->mid = 1; b.fv = 1; bat_push(&b);
        r = army_lost_core(&g_bat[g_nbat - 1], 0, &back, &bn); t_hulls(8); b = g_bat[--g_nbat];
        UHT(!r && b.fv == 1 && t_cards(8, 'v') == 1, "a tank of 3 battles is lost, one of the kind with a single battle is there: captured");
        b = t_bat(8, 0); t_none(N); t_squad(N, "x"); t_place(N, 5, PD, "c", 1, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == -1 && !g_nfall, "other men in a squad of that kind: not the army of before");
        b = t_bat(8, 2); t_none(A); for (int i = 0; i < 3; i++) { char w[2] = { (char)('a' + i), 0 }; t_squad(A, "k"); t_place(A, (uint32_t)i + 1, KR, w, 0, 0); }
        t_none(N); t_squad(N, "k"); t_place(N, 2, KR, "b", 1, 0); t_card(8, 'h', KR, "k", "c", "x", 0, 0, 2); t_card(8, 'h', KR, "-", "a", "y", 0, 0, 0);
        r = army_lost_core(&b, 0, &back, &bn);
        UHT(r == 1 && !back && b.fm == 3 && t_has(8, "c", "x") == 1 && t_has(8, "a", "-") == 1 && t_has(8, "a", "y") == 1, "a place noted in an army with another number of squads does not count ; a call-in with a dead man's name is not him");
    }
    {   /* the ids of the battle, from the kill log to the check */
        char keep[UH_CAMP_MAX]; memcpy(keep, g_storeName, sizeof keep); strcpy(g_storeName, "ids"); Snap last = g_last; memset(&g_last, 0, sizeof g_last); g_last.valid = 1; g_last.games = 4; strcpy(g_last.name, "ids");
        static const uint32_t i1[4] = { 5, NOBODY, 7, 8 }, i2[4] = { 5, 6, 9, NOBODY }; static const short no[4] = { -1, -1, -1, -1 }, in2[4] = { -1, -1, -1, 2 };
#define OFFS(a, b, c, d) (g_acc.off[0] == a && g_acc.off[1] == b && g_acc.off[2] == c && g_acc.off[3] == d)
        acc_look(2, 4, i1, "\0\2\4\1", no, 1000); UHT(OFFS(0, 0, 1, 1), "a look at the army in the battle: a man went over, and a tank that got the mark only now");
        acc_look(2, 4, i2, "\1\4\2\2", no, 2000); UHT(OFFS(1, 1, 1, 1), "whoever is dead or not there keeps what he was");
        acc_look(2, 4, i2, "\0\3\3\0", no, 3000); UHT(OFFS(0, 0, 0, 0), "taken back: the player's again");
        UHT(g_acc.games == 4 && g_acc.calls == 3 && g_acc.bid[0] == 5 && g_acc.bid[1] == 6 && g_acc.bid[2] == 7 && g_acc.bid[3] == EMPTIED, "the first id seen in a place counts, until the place is empty");
        acc_look(2, 4, i1, "\0\4\3\0", no, 3500); UHT(OFFS(0, 1, 0, 0), "it turns again at once"); acc_look(2, 4, i1, "\0\3\3\0", no, 3600); acc_look(2, 4, i1, "\0\3\3\0", no, 4600);
        acc_look(2, 4, i1, "\0\4\5\0", no, 5000); UHT(OFFS(0, 0, 0, 0), "marked tanks, seen as the player's for a second, are the enemy's: boarded, whether the mark is of this battle or not");
        acc_look(2, 4, i1, "\0\4\5\1", in2, 6000); UHT(OFFS(0, 0, 1, 1), "a man of the army turned in one of them: that one turned with him");
        acc_look(2, 4, i1, "\0\4\3\2", in2, 7000); acc_look(2, 4, i1, "\0\4\3\2", in2, 8000); acc_look(2, 4, i1, "\0\4\5\2", in2, 9000); UHT(OFFS(0, 0, 0, 1), "it is taken back with him dead in it, then the enemy boards it: he says nothing more");
        acc_look(2, 4, i1, "\0\0\0\0", NULL, 9500); UHT(g_acc.bid[1] == EMPTIED && g_acc.bid[3] == EMPTIED, "then it stays empty, whoever is there");
        {   int okc = g_okCount; const uint8_t *lwas = g_localNo; uint8_t lp = 2; g_okCount = 1; g_localNo = &lp; int m0 = my_no(); lp = 0; int m1 = my_no(); lp = PLAYERS; int m2 = my_no(); lp = 0xFF; int m3 = my_no(); lp = 3; g_okCount = 0; int m4 = my_no(); g_okCount = okc; g_localNo = lwas;
            UHT(m0 == 2 && m1 == -1 && m2 == -1 && m3 == -1 && m4 == -1, "the player's number is the engine's, if it is somebody's"); }
        acc_look(3, 4, i2, "\1\1\1\1", no, 9900); acc_look(2, 3, i2, "\1\1\1\1", no, 9900); UHT(OFFS(0, 0, 0, 0) && g_acc.nsq == 2 && g_acc.npl == 4 && g_acc.bid[2] == 7, "another number of squads or places: the battle is over, nothing changes");
        static const Seat a0 = { 0, 0, 2, 5, 0, 2 }, a2 = { 1, 0, 2, 7, 2, 2 }, a3 = { 1, 1, 2, 8, 3, 2 }, home = { 0, 0, 3, 5, 0, 2 }, none = { 0, 0, 0, 0x99, 0, 0 };
        acc_fallen_n('h', KR, 0, 0, 'h', "x", "a", "-", "A", 5, &home); UHT(!g_acc.nf && !g_acc.lm, "killed after the homecoming: he is in the army already, no loss");
        acc_fallen_n('h', KR, 0, 0, 'h', "x", "a", "-", "A", 5, &a0); acc_fallen_n('v', "tank", 0, 0, 'h', "x", "b", "-", "", 7, &a2); acc_fallen_n('h', KR, 0, 0, 'h', "x", "b", "-", "C", 8, &a3); acc_fallen_n('v', "dg_tank", 0, 0, 'h', "x", "-", "-", "", 0x99, &none);
        acc_fallen_n('v', "tank", 0, 0, '-', "-", "b", "-", "", 7, &a2); UHT(g_acc.nf == 4 && g_acc.f[1].ktype == 'h' && !strcmp(g_acc.f[1].killer, "x"), "it burns after that, nobody gets the kill: one card, the killer stays");
        UHT(acc_done(2, 0) && !acc_done(1, 0) && acc_done(9, 0) && !acc_done(1, 1) && acc_done(1, 0), "a vehicle that has its card needs no other, one that is not there none at all");
        acc_over(&a0, KR); acc_over(&a2, "tank"); UHT(OFFS(1, 0, 1, 0) && acc_is_over(&a2) && !acc_is_over(&a3) && !acc_is_over(&none) && !acc_is_over(&home) && g_acc.nf == 4, "went down, was up again, went over"); acc_fallen_n('h', KR, 0, 0, 'h', "y", "a", "-", "A", 5, &a0);
        acc_over(&none, KR); int other = g_acc.nf; acc_over(&none, "dg_tank");
        UHT(OFFS(0, 0, 1, 0) && !acc_is_over(&a0) && other == 5 && g_acc.nf == 4 && g_acc.lv == 1 && g_acc.lm == 3, "killed as the player's after that: a loss ; a captured one that goes over loses its card at once, not somebody's who had its id before");
        Snap s = g_last; s.games = 5; int nb = g_nbat, nf = g_nfall, c = observe_core(&s, 0, 0);
        UHT(c == 3 && g_nbat == nb + 1 && g_bat[nb].fm == 3 && !g_bat[nb].fv && g_nfall == nf + 3 && !t_cards(5, 'v') && g_nOff == 2 && g_nBid == 4 && g_off[2] && !g_off[0], "the battle is written: no card for the tank that went over"); g_nbat = nb; g_nfall = nf;
        g_last.games = 5; acc_look(2, 4, i1, "\0\0\0\0", no, 0); UHT(g_acc.games == 5 && g_acc.calls == 1 && g_acc.bid[2] == 7 && g_acc.bid[1] == NOBODY, "the next battle: from the beginning");
        g_last.games = 6; acc_look(2, 4, i1, "\0\0\0\0", no, 0); UHT(g_acc.games == 6 && g_acc.calls == 1, "also if the one before was left and nobody took its log away"); g_last.games = 5; acc_look(2, 4, i1, "\0\0\0\0", no, 0);
#undef OFFS
        s = g_last; s.games = 7; c = observe_core(&s, 0, 1); UHT(c == 3 && g_nbat == nb + 1 && g_bat[nb].check == 4 && !g_nOff && !g_bat[nb].won, "two battles later: the kill log is not that battle's, none was won"); g_nbat = nb;
        s.games = 9; s.won = g_last.won + 2; observe_core(&s, 0, 1); int w2 = g_bat[nb].won; g_nbat = nb; s.games = 11; s.won++; s.ground = g_last.ground + 1; observe_core(&s, 0, 1);
        UHT(w2 == 1 && g_bat[nb].won == -1 && !g_bat[nb].kind, "two won ; one won and one lost: not known, nor attack or defence"); g_nbat = nb;
        memset(&g_acc, 0, sizeof g_acc); memcpy(g_storeName, keep, sizeof keep); g_last = last;
    }
    {   /* old records: written by 0.49, as it was on Dec 22 */
        char pa[MAX_PATH + 80]; const char *camp = "OLD RECORD 049"; int men = 0, veh = 0; T_ARMY(N, t_a4);
        CreateDirectoryA(g_storeDir, NULL); store_path(camp, pa, sizeof pa);
        FILE *f = fopen(pa, "wb"); if (f) { fputs(t_oldrec, f); fclose(f); }
        store_load(camp); store_save(camp); store_load(camp);             /* 0.51: the file was written again before the repair: it is still to come */
        int was = g_nfall, old = g_recOld, out = cards_fix(N->m, N->men);
        for (int i = 0; i < g_nfall; i++) { men += g_fall[i].type == 'h'; veh += g_fall[i].type == 'v'; }
        UHT(was == 19 && old && out == 11 && men == 7 && veh == 1 && g_nbat == 1 && g_bat[0].fm == 7, "a record written by 0.49 is put right: 18 men -> 7");
        g_recOld = 0; store_save(camp); store_load(camp);
        UHT(!g_recOld && g_nfall == 8, "saved after that: not looked at again");
        DeleteFileA(pa); g_recOld = 0;
        t_bat(3, 3); Snap last = g_last; g_last.games = 5;                /* whose card may go ; battles 4 and 5 were fought since */
        static const char *nm[5] = { "A", "B", "C", "D", "E" };
        for (int i = 0; i < 5; i++) t_card(3, 'h', PD, "p", nm[i], "-", 0, 0, 0)->battles = 2;
        t_card(5, 'h', PD, "p", "B", "x", 0, 0, 0)->battles = 4; t_card(5, 'h', PD, "p", "D", "x", 0, 0, 0)->battles = 1;
        t_none(N); t_squad(N, "p"); t_place(N, 1, PD, "A", 3, 0); t_place(N, 2, PD, "C", 2, 0); t_place(N, 3, PD, "E", 1, 0);
        int o = cards_fix(N->m, N->men);
        UHT(o == 2 && g_nfall == 5 && !t_has(3, "A", NULL) && !t_has(3, "B", NULL) && t_has(3, "C", NULL) && t_has(3, "D", NULL) && t_has(3, "E", NULL), "old records: who lived on goes off the list, who only has a new namesake stays");
        g_last = last;
    }
    {
        static const char *what[4] = { "made-up battles without places (not one the game can give): 98 of 100 exact", "made-up battles: every dead man once, his name, squad, battles and killer; every hull", "first look after RESUPPLY, no places: 98 of 100 exact", "first look after RESUPPLY: 1999 of 2000 exact" };
        ULONGLONG t0 = GetTickCount64();
        for (int how = 0; how < 4; how++) { int f = t_battles(20000, how); UHT(!f, what[how]); }
        int ms = (int)(GetTickCount64() - t0);
        t_none(A); t_none(N); Battle b = t_bat(9, ACC_FALL);
        for (int s = 0; s < 102; s++) {
            t_squad(A, SQ); t_squad(N, SQ);
            for (int k = 0; k < 10; k++) { char nm[24]; int i = s * 10 + k; snprintf(nm, sizeof nm, "Trooper %d", i); t_place(A, (uint32_t)i, PD, nm, 1, 0); if (i < ACC_FALL) t_card(9, 'h', PD, SQ, nm, "x", s, k, 102); t_place(N, (uint32_t)i + 5000, i < ACC_FALL ? NULL : PD, nm, 2, 0); }
        }
        for (int i = 0; i < MAX_FALL - ACC_FALL; i++) t_card(8, 'h', PD, SQ, "Old Card", "x", 0, 0, 0);
        t0 = GetTickCount64(); r = army_lost_core(&b, 0, &back, &bn); int big = (int)(GetTickCount64() - t0);
        printf("      %d ms for the battles, %d ms for one army of %d men\n", ms, big, A->men);
        UHT(!r && !back && b.fm == ACC_FALL && big < 1000, "the largest army");
    }
    UHT(not_lost("mp/sm/warhammer/um_pilot") && not_lost("um_pilot") && !not_lost("mp/sm/warhammer/um_tac") && !not_lost("sm_terminator_tactical_1"), "pilots are never lost");
    printf("  army check %s\n", t_wrong ? "FAIL" : "OK");
    t_none(A); t_none(N); g_nOff = g_nBid = 0; g_nfall = nf0; g_nbat = nb0;
    return t_wrong;
}
