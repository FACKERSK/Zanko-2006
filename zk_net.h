// zk_net.h — multiplayer: co-op with an optional PvP switch, one player hosts, up to 8 join by IP (UDP, net.c).
// The host runs the creatures and is the referee; every machine builds the same town from the host's seed.
// World changes (doors, windows, barricades, junk piles, containers, builds, broken solids) are found by comparing
// against a shadow copy a few times a second and sent reliably; players and creatures stream unreliably.
int netOpen(int port); void netClose(void); int netResolve(const char *host, int port, NetAddr *out);
int netSend(const NetAddr *to, const void *buf, int len); int netRecv(void *buf, int max, NetAddr *from); void netAddrStr(const NetAddr *a, char *out, int max);

#define MP_PORT 27015
#define MP_PROTO 6   // 6: movement flags and gestures for animating other players
// 4: the join carries the map hash; 5: door locks, worn clothes, burst sickness
enum { P_JOIN = 1, P_WELCOME, P_REJECT, P_STATE, P_PLAYERS, P_CRS, P_REL, P_ACK, P_BYE };
enum { R_OP = 1, R_DEB, R_VEND, R_CRATE, R_CONT, R_BUILD, R_SOL, R_HIT, R_PDMG, R_SAY, R_NOISE, R_FX, R_STUN };
static NetAddr hostAddr; static double netJoinT = 0, netSendT = 0, netCrT = 0, netScanT = 0; static bool netJoining = false;
static char netStatus[160] = ""; static unsigned int netSeed = 0;
static TextBox mpIP = {"127.0.0.1", 9, false, false, 63}, mpPort = {"27015", 5, false, false, 5};

// ---- byte writer / reader
typedef struct { unsigned char b[1400]; int n; } WB;
static void wb(WB *w, const void *p, int n) { if (w->n + n <= (int)sizeof w->b) { memcpy(w->b + w->n, p, n); w->n += n; } }
#define WV(w, v) do { __typeof__(v) _t = (v); wb((w), &_t, sizeof _t); } while (0)
typedef struct { const unsigned char *b; int n, i; bool bad; } RB;
static void rbr(RB *r, void *p, int n) { if (r->i + n > r->n) { r->bad = true; memset(p, 0, n); return; } memcpy(p, r->b + r->i, n); r->i += n; }
#define RV(r, T) ({ T _t; rbr((r), &_t, sizeof _t); _t; })

// ---- reliable channel: per peer a queue of messages resent until acknowledged
#define RQN 2048
typedef struct { bool used; unsigned short seq; short len; double sent; int tries; unsigned char d[300]; } RMsg;
static RMsg rq[MP_MAX][RQN]; static unsigned short rseq[MP_MAX]; static unsigned char rseen[MP_MAX][8192];
static unsigned short ackq[MP_MAX][256]; static int nAck[MP_MAX];
static NetAddr *peerAddr(int k) { return netMode == NM_CLIENT ? &hostAddr : &rps[k].addr; }
static void relSend(int peer, const WB *m) {   // queue one inner message (type byte + payload) for a peer
    for (int i = 0; i < RQN; i++) if (!rq[peer][i].used) { RMsg *q = &rq[peer][i]; q->used = true; q->seq = ++rseq[peer]; q->len = (short)m->n; memcpy(q->d, m->b, m->n); q->sent = -1; q->tries = 0; return; }
}
static void relAll(const WB *m, int except) {   // the host to every client but one; a client to the host
    if (netMode == NM_CLIENT) { relSend(0, m); return; }
    for (int k = 0; k < MP_MAX; k++) if (k != mySlot && k != except && rps[k].on) relSend(k, m);
}
static void relPump(double now) {
    for (int k = 0; k < MP_MAX; k++) {
        if (netMode == NM_HOST && (k == mySlot || !rps[k].on)) continue;
        if (netMode == NM_CLIENT && k != 0) continue;
        int sent = 0;
        for (int i = 0; i < RQN && sent < 90; i++) { RMsg *q = &rq[k][i]; if (!q->used || (q->sent >= 0 && now - q->sent < 0.3)) continue;
            if (q->tries > 80) { q->used = false; continue; }
            WB w = {0}; WV(&w, (unsigned char)P_REL); WV(&w, q->seq); wb(&w, q->d, q->len); netSend(peerAddr(k), w.b, w.n); q->sent = now; q->tries++; sent++; }
        if (nAck[k]) { WB w = {0}; WV(&w, (unsigned char)P_ACK); WV(&w, (unsigned short)nAck[k]); wb(&w, ackq[k], nAck[k] * 2); netSend(peerAddr(k), w.b, w.n); nAck[k] = 0; }
    }
}
static bool relSeen(int k, unsigned short seq) {   // true when this sequence number was already handled
    unsigned short old = (unsigned short)(seq + 32768); rseen[k][old >> 3] &= (unsigned char)~(1 << (old & 7));   // forget the far half of the window
    bool was = rseen[k][seq >> 3] & (1 << (seq & 7)); rseen[k][seq >> 3] |= (unsigned char)(1 << (seq & 7)); return was;
}
static void netResetChannels(void) { memset(rq, 0, sizeof rq); memset(rseq, 0, sizeof rseq); memset(rseen, 0, sizeof rseen); memset(nAck, 0, sizeof nAck); }

// ---- shadows of the world state (what every other machine is known to have)
static unsigned char opS[MAX_OPEN][2]; static float opH[MAX_OPEN]; static bool debS[MAX_DEB], vendS[MAX_VEND], crateS[MAX_CRATE];
static unsigned int contS[MAX_CONT]; static Build buildS[MAX_BUILD]; static unsigned char *solS; static int solSN, nContS, nBuildS;
static unsigned char opP[MAX_OPEN], opLP[MAX_OPEN], *solP; static unsigned int contP[MAX_CONT]; static int nContP;   // the town as built (what a joining player starts from)
static unsigned int fnv(const void *p, int n) { const unsigned char *b = p; unsigned int h = 2166136261u; for (int i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; } return h; }
static unsigned int contHash(const Cont *c) { Cont t = *c; t.sid = 0; return fnv(&t, sizeof t); }
static void shadowAll(void) {   // after a world is built or loaded: everything as it is now counts as known
    for (int i = 0; i < nOps; i++) { opS[i][0] = (unsigned char)ops[i].state; opS[i][1] = (unsigned char)ops[i].locked; opH[i] = ops[i].hp; }
    for (int i = 0; i < nDeb; i++) debS[i] = debs[i].alive;
    for (int i = 0; i < nVend; i++) vendS[i] = vends[i].broken;
    for (int i = 0; i < nCrate; i++) crateS[i] = crates[i].alive;
    for (int i = 0; i < nCont; i++) contS[i] = contHash(&conts[i]); nContS = nCont;
    for (int i = 0; i < nBuild; i++) { buildS[i] = builds[i]; buildS[i].sid = 0; } nBuildS = nBuild;
    free(solS); solSN = worldSolids; solS = calloc((size_t)solSN + 1, 1); for (int i = 0; i < solSN; i++) solS[i] = sol[i].off;
}
// ---- messages for each kind of change
static void msgOp(WB *w, int i) { Open *o = &ops[i]; WV(w, (unsigned char)R_OP); WV(w, i); WV(w, (unsigned char)o->state); WV(w, (unsigned char)o->locked); WV(w, o->hp); WV(w, o->mn); WV(w, o->mx); }
static void msgCont(WB *w, int i) { WV(w, (unsigned char)R_CONT); WV(w, i); WV(w, conts[i]); }
static void msgBuild(WB *w, int i) { WV(w, (unsigned char)R_BUILD); WV(w, i); WV(w, builds[i]); }
static void applyOp(int i, int st, int lk, float hp, Vector3 mn, Vector3 mx) {
    if (i < 0 || i >= nOps) return; Open *o = &ops[i];
    o->mn = mn; o->mx = mx; o->hp = hp; o->state = st; o->locked = lk != 0; opS[i][1] = (unsigned char)o->locked;
    bool closed = (o->type == OP_WINDOW && st == 0) || (o->type == OP_DOOR && st == 1);
    if (o->sid >= 0) sol[o->sid].off = !closed;
    if (st == 2 && o->bsid < 0) o->bsid = addSolidF(mn, mx, o->f);
    if (st != 2 && o->bsid >= 0) { sol[o->bsid].off = true; o->bsid = -1; }
    opS[i][0] = (unsigned char)st; opH[i] = hp;
}
static void applyBuild(int i, Build b) {
    if (i < 0 || i >= MAX_BUILD) return;
    Build *L = &builds[i]; int sid = (i < nBuild) ? L->sid : -1, li = (i < nBuild) ? L->light : -1;
    *L = b; L->sid = sid; L->light = li; if (i >= nBuild) nBuild = i + 1;
    if (b.kind == BK_LAMP && b.alive && (L->light <= 0 || L->light >= nLight)) L->light = addLight(V3((b.mn.x + b.mx.x) / 2, b.mx.y - 0.1f, (b.mn.z + b.mx.z) / 2), V3(1.0f, 0.95f, 0.8f), 15, 2);   // this machine's own light for it
    bool solid = b.kind != BK_SHRINE && b.kind != BK_WARD && b.kind != BK_GARDEN && b.kind != BK_SPIKES && b.kind != BK_ALARM;   // generators and lamps are solid
    if (solid && L->sid < 0 && b.alive) buildAddSolid(L);
    if (L->sid >= 0) sol[L->sid].off = !b.alive || (b.kind == BK_DOOR && b.open);
    buildS[i] = *L; buildS[i].sid = 0; if (nBuild > nBuildS) nBuildS = nBuild;
}
static void netScan(void) {   // what changed here since the last look goes out
    WB w;
    for (int i = 0; i < nOps; i++) if (ops[i].state != opS[i][0] || ops[i].locked != opS[i][1] || fabsf(ops[i].hp - opH[i]) > 0.01f) { w.n = 0; msgOp(&w, i); relAll(&w, -1); opS[i][0] = (unsigned char)ops[i].state; opS[i][1] = (unsigned char)ops[i].locked; opH[i] = ops[i].hp; }
    for (int i = 0; i < nDeb; i++) if (debs[i].alive != debS[i]) { w.n = 0; WV(&w, (unsigned char)R_DEB); WV(&w, i); WV(&w, (unsigned char)debs[i].alive); relAll(&w, -1); debS[i] = debs[i].alive; }
    for (int i = 0; i < nVend; i++) if (vends[i].broken != vendS[i]) { w.n = 0; WV(&w, (unsigned char)R_VEND); WV(&w, i); WV(&w, (unsigned char)vends[i].broken); relAll(&w, -1); vendS[i] = vends[i].broken; }
    for (int i = 0; i < nCrate; i++) if (crates[i].alive != crateS[i]) { w.n = 0; WV(&w, (unsigned char)R_CRATE); WV(&w, i); WV(&w, (unsigned char)crates[i].alive); relAll(&w, -1); crateS[i] = crates[i].alive; }
    for (int i = 0; i < nCont; i++) { unsigned int h = contHash(&conts[i]); if (i >= nContS || h != contS[i]) { w.n = 0; msgCont(&w, i); relAll(&w, -1); contS[i] = h; } } if (nCont > nContS) nContS = nCont;
    for (int i = 0; i < nBuild; i++) { Build t = builds[i]; t.sid = 0; if (i >= nBuildS || memcmp(&t, &buildS[i], sizeof t)) { w.n = 0; msgBuild(&w, i); relAll(&w, -1); buildS[i] = t; } } if (nBuild > nBuildS) nBuildS = nBuild;
    for (int i = 0; i < solSN && i < nSol; i++) if (sol[i].off != solS[i]) { w.n = 0; WV(&w, (unsigned char)R_SOL); WV(&w, i); WV(&w, (unsigned char)sol[i].off); relAll(&w, -1); solS[i] = sol[i].off; }
}
static void netSendWorldTo(int k) {   // a player who just joined gets every change made since the town was built
    WB w;
    for (int i = 0; i < nOps; i++) if (ops[i].state != opP[i] || ops[i].locked != opLP[i]) { w.n = 0; msgOp(&w, i); relSend(k, &w); }
    for (int i = 0; i < nDeb; i++) if (!debs[i].alive) { w.n = 0; WV(&w, (unsigned char)R_DEB); WV(&w, i); WV(&w, (unsigned char)0); relSend(k, &w); }
    for (int i = 0; i < nVend; i++) if (vends[i].broken) { w.n = 0; WV(&w, (unsigned char)R_VEND); WV(&w, i); WV(&w, (unsigned char)1); relSend(k, &w); }
    for (int i = 0; i < nCrate; i++) if (!crates[i].alive) { w.n = 0; WV(&w, (unsigned char)R_CRATE); WV(&w, i); WV(&w, (unsigned char)0); relSend(k, &w); }
    for (int i = 0; i < nCont; i++) if (i >= nContP || contHash(&conts[i]) != contP[i]) { w.n = 0; msgCont(&w, i); relSend(k, &w); }
    for (int i = 0; i < nBuild; i++) { w.n = 0; msgBuild(&w, i); relSend(k, &w); }
    for (int i = 0; i < solSN && i < nSol; i++) if (sol[i].off != solP[i]) { w.n = 0; WV(&w, (unsigned char)R_SOL); WV(&w, i); WV(&w, (unsigned char)sol[i].off); relSend(k, &w); }
}
static void netSay(const char *s, int except) { WB w = {0}; WV(&w, (unsigned char)R_SAY); char b[96] = {0}; snprintf(b, sizeof b, "%s", s); wb(&w, b, sizeof b); relAll(&w, except); }

// ---- damage between machines
static void sickenPlayer(float sick) {   // filth from a burst body: sickness and a shake
    if (sick <= 0 || pl.hp <= 0 || cht.on[CH_GOD]) return; pl.sick = fminf(100, pl.sick + sick); pl.shake = fmaxf(pl.shake, 0.6f); say("It bursts over you. The stink is unbearable."); }
static void netPlayerDamageS(int slot, float dmg, float bleed, float sick) {
    if (slot == mySlot) { if (!cht.on[CH_GOD]) hurtPlayer(dmg, bleed); sickenPlayer(sick); return; }
    WB w = {0}; WV(&w, (unsigned char)R_PDMG); WV(&w, (unsigned char)slot); WV(&w, dmg); WV(&w, bleed); WV(&w, sick);
    if (netMode == NM_HOST) relSend(slot, &w); else relSend(0, &w);
}
static void netPlayerDamage(int slot, float dmg, float bleed) {
    if (slot == mySlot) { hurtPlayer(dmg, bleed); return; }
    WB w = {0}; WV(&w, (unsigned char)R_PDMG); WV(&w, (unsigned char)slot); WV(&w, dmg); WV(&w, bleed); WV(&w, 0.0f);
    if (netMode == NM_HOST) relSend(slot, &w); else relSend(0, &w);
}
static void netCreatureHit(int idx, float dmg) { WB w = {0}; WV(&w, (unsigned char)R_HIT); WV(&w, (unsigned short)idx); WV(&w, dmg); relSend(0, &w); }
static void netCreatureStun(int idx, float st) { WB w = {0}; WV(&w, (unsigned char)R_STUN); WV(&w, (unsigned short)idx); WV(&w, st); relSend(0, &w); }
static bool netNoiseFwd(Vector3 p, float r) { if (netMode != NM_CLIENT) return false;
    static double lastT = -9; static Vector3 lastP; double now = GetTime(); if (now - lastT < 0.3 && Vector3Distance(p, lastP) < 3) return true; lastT = now; lastP = p;   // one per spot and moment
    WB w = {0}; WV(&w, (unsigned char)R_NOISE); WV(&w, p); WV(&w, r); relSend(0, &w); return true; }
static void netFx(int kind, Vector3 p) { if (netMode == NM_OFF) return; WB w = {0}; WV(&w, (unsigned char)R_FX); WV(&w, (unsigned char)kind); WV(&w, p); relAll(&w, -1); }

// ---- one inner reliable message, from peer k
static void netApply(RB *r, int k) {
    unsigned char t = RV(r, unsigned char); WB fw = {0}; bool fwd = netMode == NM_HOST; wb(&fw, r->b + r->i - 1, r->n - r->i + 1);
    if (t == R_OP) { int i = RV(r, int); unsigned char st = RV(r, unsigned char), lk = RV(r, unsigned char); float hp = RV(r, float); Vector3 mn = RV(r, Vector3), mx = RV(r, Vector3); if (r->bad) return; applyOp(i, st, lk, hp, mn, mx); }
    else if (t == R_DEB) { int i = RV(r, int); unsigned char a = RV(r, unsigned char); if (r->bad || i < 0 || i >= nDeb) return; debs[i].alive = a; debS[i] = a; if (debs[i].sid >= 0) { sol[debs[i].sid].off = !a; if (debs[i].sid < solSN) solS[debs[i].sid] = !a; } }
    else if (t == R_VEND) { int i = RV(r, int); unsigned char b = RV(r, unsigned char); if (r->bad || i < 0 || i >= nVend) return; vends[i].broken = b; vendS[i] = b; if (b && vends[i].light >= 0) lights[vends[i].light].mode = 2; }
    else if (t == R_CRATE) { int i = RV(r, int); unsigned char a = RV(r, unsigned char); if (r->bad || i < 0 || i >= nCrate) return; crates[i].alive = a; crateS[i] = a; if (crates[i].sid >= 0) { sol[crates[i].sid].off = !a; if (crates[i].sid < solSN) solS[crates[i].sid] = !a; } }
    else if (t == R_CONT) { int i = RV(r, int); Cont c = RV(r, Cont); if (r->bad || i < 0 || i >= MAX_CONT) return;
        int sid = i < nCont ? conts[i].sid : c.sid; conts[i] = c; conts[i].sid = sid; if (i >= nCont) nCont = i + 1; contS[i] = contHash(&conts[i]); if (nCont > nContS) nContS = nCont; }
    else if (t == R_BUILD) { int i = RV(r, int); Build b = RV(r, Build); if (r->bad) return; applyBuild(i, b); }
    else if (t == R_SOL) { int i = RV(r, int); unsigned char o = RV(r, unsigned char); if (r->bad || i < 0 || i >= solSN) return; sol[i].off = o; solS[i] = o; }
    else if (t == R_HIT) { fwd = false; unsigned short i = RV(r, unsigned short); float d = RV(r, float); if (r->bad || netMode != NM_HOST || i >= nCr) return; Cr *c = &crs[i]; if (!c->on || c->state == CS_DEAD) return;
        c->hp -= d; c->hurt = 0.18f; c->wind = 0; if (c->hp <= 0) { c->state = CS_DEAD; c->deadT = 0; } else if (c->state == CS_WANDER) { c->state = CS_CHASE; c->lastKnown = rps[k].pos; } }
    else if (t == R_PDMG) { fwd = false; unsigned char v = RV(r, unsigned char); float d = RV(r, float), b = RV(r, float), sk = RV(r, float); if (r->bad) return;
        if (v == mySlot) { if (pl.hp > 0) { if (d > 0) hurtPlayer(d, b); sickenPlayer(sk); } }
        else if (netMode == NM_HOST && v < MP_MAX && rps[v].on) { WB w = {0}; WV(&w, (unsigned char)R_PDMG); WV(&w, v); WV(&w, d); WV(&w, b); WV(&w, sk); relSend(v, &w); } }
    else if (t == R_SAY) { char b[96]; rbr(r, b, sizeof b); if (r->bad) return; b[95] = 0; say(b); }
    else if (t == R_NOISE) { fwd = false; Vector3 p = RV(r, Vector3); float rad = RV(r, float); if (r->bad || netMode != NM_HOST) return; alertAll(p, fminf(rad, 120)); }
    else if (t == R_STUN) { fwd = false; unsigned short i = RV(r, unsigned short); float st = RV(r, float); if (r->bad || netMode != NM_HOST || i >= nCr) return; Cr *c = &crs[i]; if (c->on && c->state != CS_DEAD) { c->stun = fmaxf(c->stun, fminf(st, 2)); c->seeT = 0; } }
    else if (t == R_FX) { unsigned char kd = RV(r, unsigned char); Vector3 p = RV(r, Vector3); if (r->bad) return; if (kd == 1) startBlaze(p, false); else if (kd == 2) playAt(sCrack, p, 60, 1.0f); }
    else return;
    if (fwd) relAll(&fw, k);   // the host passes what a client changed on to everyone else
}

// ---- sessions
static void netStop(const char *why) {
    if (netMode == NM_OFF) return;
    WB w = {0}; WV(&w, (unsigned char)P_BYE); WV(&w, (unsigned char)mySlot);
    if (netMode == NM_CLIENT) netSend(&hostAddr, w.b, w.n); else for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on) netSend(&rps[k].addr, w.b, w.n);
    netClose(); netMode = NM_OFF; netJoining = false; memset(rps, 0, sizeof rps); mySlot = 0;
    if (why) snprintf(netStatus, sizeof netStatus, "%s", why);
}
static bool netHost(int port) {
    netStop(NULL); netResetChannels(); memset(rps, 0, sizeof rps);
    if (!netOpen(port)) { snprintf(netStatus, sizeof netStatus, "Could not open UDP port %d (in use?)", port); return false; }
    netMode = NM_HOST; mySlot = 0; netSeed = worldSeed; shadowAll();
    for (int i = 0; i < nOps; i++) { opP[i] = (unsigned char)ops[i].state; opLP[i] = (unsigned char)ops[i].locked; } for (int i = 0; i < nCont; i++) contP[i] = contS[i]; nContP = nCont; free(solP); solP = malloc((size_t)solSN + 1); memcpy(solP, solS, (size_t)solSN);
    snprintf(netStatus, sizeof netStatus, "Hosting on UDP port %d. Others join with this computer's IP.", port); return true;
}
static bool netJoin(const char *host, int port) {
    netStop(NULL); netResetChannels(); memset(rps, 0, sizeof rps);
    if (!netResolve(host, port, &hostAddr)) { snprintf(netStatus, sizeof netStatus, "Unknown address: %s", host); return false; }
    if (!netOpen(0)) { snprintf(netStatus, sizeof netStatus, "Could not open a UDP socket"); return false; }
    netMode = NM_CLIENT; netJoining = true; netJoinT = GetTime() - 10; snprintf(netStatus, sizeof netStatus, "Connecting to %s:%d ...", host, port); return true;
}
static int slotOf(const NetAddr *a) { for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on && rps[k].addr.ip == a->ip && rps[k].addr.port == a->port) return k; return -1; }
static void startClientWorld(unsigned int seed);
static void netRecvAll(double now) {
    unsigned char buf[1500]; NetAddr from;
    for (int guard = 0; guard < 2000; guard++) {
        int n = netRecv(buf, sizeof buf, &from); if (n <= 0) break;
        RB r = {buf, n, 0, false}; unsigned char t = RV(&r, unsigned char);
        if (netMode == NM_HOST) {
            int k = slotOf(&from);
            if (t == P_JOIN) {
                unsigned char proto = RV(&r, unsigned char); char name[16]; rbr(&r, name, 16); name[15] = 0; unsigned int theirMap = RV(&r, unsigned int);
                WB w = {0};
                if (proto != MP_PROTO) { WV(&w, (unsigned char)P_REJECT); char m[64] = "Different game version"; wb(&w, m, 64); netSend(&from, w.b, w.n); continue; }
                if (theirMap != mapHash()) { WV(&w, (unsigned char)P_REJECT); char m[64] = "Different map: both need the same map mod"; wb(&w, m, 64); netSend(&from, w.b, w.n); continue; }
                if (k < 0) { for (int s = 0; s < MP_MAX; s++) if (s != mySlot && !rps[s].on) { k = s; break; }
                    if (k < 0) { WV(&w, (unsigned char)P_REJECT); char m[64] = "The game is full (8 players)"; wb(&w, m, 64); netSend(&from, w.b, w.n); continue; }
                    memset(rq[k], 0, sizeof rq[k]); rseq[k] = 0; memset(rseen[k], 0, sizeof rseen[k]); nAck[k] = 0;
                    rps[k] = (RPlayer){0}; rps[k].on = true; rps[k].alive = true; rps[k].addr = from; rps[k].pos = rps[k].shown = V3(SPAWN_X, SIDEH, SPAWN_Z); rps[k].hp = 100; snprintf(rps[k].name, 16, "%s", name);
                    netSendWorldTo(k); char b[96]; snprintf(b, sizeof b, "%s joined.", rps[k].name); say(b); netSay(b, k); rps[k].heard = now + 45; }   // (the newcomer builds the town before it can answer: on a slow machine that takes longer than the silence limit)
                if (rps[k].heard < now) rps[k].heard = now;
                WV(&w, (unsigned char)P_WELCOME); WV(&w, (unsigned char)k); WV(&w, netSeed); WV(&w, (unsigned char)netPvp); netSend(&from, w.b, w.n);
                continue;
            }
            if (k < 0) continue;
            rps[k].heard = now;
            if (t == P_STATE) { Vector3 p = RV(&r, Vector3); float yw = RV(&r, float), pt = RV(&r, float), hp = RV(&r, float); unsigned char fl = RV(&r, unsigned char); short held = RV(&r, short); short wr[4]; for (int j = 0; j < 4; j++) wr[j] = RV(&r, short); unsigned char an = RV(&r, unsigned char), act = RV(&r, unsigned char);
                if (r.bad) continue; memcpy(rps[k].wear, wr, sizeof wr); rps[k].pos = p; rps[k].yaw = yw; rps[k].pitch = pt; rps[k].hp = hp; rps[k].flash = fl & 1; rps[k].alive = (fl & 2) != 0; rps[k].held = held; rps[k].ev = fl >> 2; rps[k].an = an; rps[k].act = act; }
            else if (t == P_BYE) { char b[96]; snprintf(b, sizeof b, "%s left.", rps[k].name); say(b); rps[k].on = false; netSay(b, k); }
        } else if (netMode == NM_CLIENT) {
            if (from.ip != hostAddr.ip || from.port != hostAddr.port) continue;
            if (rps[0].heard < now) rps[0].heard = now;   // (never back: right after the town was built, the packets still queued carry the time from before the build)
            if (t == P_WELCOME && netJoining) { mySlot = RV(&r, unsigned char); unsigned int seed = RV(&r, unsigned int); netPvp = RV(&r, unsigned char); if (r.bad) continue;
                netJoining = false; snprintf(netStatus, sizeof netStatus, "Connected as player %d.", mySlot + 1); startClientWorld(seed); rps[0].heard = GetTime() + 5; continue; }
            if (t == P_REJECT) { char m[64]; rbr(&r, m, 64); m[63] = 0; netStop(NULL); snprintf(netStatus, sizeof netStatus, "Refused: %s", m); continue; }
            if (t == P_BYE) { netStop("The host closed the game."); if (state == ST_PLAY || state == ST_PAUSE || state == ST_DEAD) { state = ST_MENU; EnableCursor(); gameActive = false; } say("The host closed the game."); continue; }
            if (netJoining) continue;
            if (t == P_PLAYERS) { float tod = RV(&r, float); int day = RV(&r, int); netPvp = RV(&r, unsigned char); float rk = RV(&r, float); unsigned char cnt = RV(&r, unsigned char); if (r.bad) continue; rainK = rk;
                pl.tod = tod; pl.day = day; bool seen[MP_MAX] = {0};
                for (int e = 0; e < cnt; e++) { unsigned char s = RV(&r, unsigned char), fl = RV(&r, unsigned char); Vector3 p = RV(&r, Vector3); float yw = RV(&r, float), pt = RV(&r, float), hp = RV(&r, float); short held = RV(&r, short); short wr[4]; rbr(&r, wr, sizeof wr); char nm[16]; rbr(&r, nm, 16); nm[15] = 0; unsigned char an = RV(&r, unsigned char), act = RV(&r, unsigned char);
                    if (r.bad || s >= MP_MAX || s == mySlot) continue; RPlayer *q = &rps[s]; if (!q->on) { q->shown = p; q->shownYaw = yw; }
                    q->on = true; seen[s] = true; q->alive = fl & 2; q->flash = fl & 1; q->ev = fl >> 2; q->pos = p; q->yaw = yw; q->pitch = pt; q->hp = hp; q->held = held; memcpy(q->wear, wr, sizeof wr); memcpy(q->name, nm, 16); q->an = an; q->act = act; }
                for (int s = 0; s < MP_MAX; s++) if (s != mySlot && !seen[s]) rps[s].on = false; }
            else if (t == P_CRS) { unsigned short cnt = RV(&r, unsigned short);
                for (int e = 0; e < cnt; e++) { unsigned short id = RV(&r, unsigned short); unsigned char ty = RV(&r, unsigned char), st = RV(&r, unsigned char), fl = RV(&r, unsigned char); Vector3 p = RV(&r, Vector3); float yw = RV(&r, float), hp = RV(&r, float);
                    if (r.bad || id >= MAX_CR) break; Cr *c = &crs[id]; if (id >= nCr) nCr = id + 1;
                    if (!c->on || c->type != ty || c->phantom) { memset(c, 0, sizeof *c); c->pos = p; c->yaw = yw; c->var = id; }
                    c->on = true; c->type = ty; c->state = st; c->hanging = fl & 1; c->tgt = p; c->hp = hp; c->deadT = st == CS_DEAD ? fmaxf(c->deadT, 0) : 0; c->lastD = (float)now; c->kb = V3(yw, 0, 0); } }
        }
        if (t == P_REL) { unsigned short seq = RV(&r, unsigned short); if (r.bad) continue; int k = netMode == NM_CLIENT ? 0 : slotOf(&from); if (k < 0) continue;
            if (nAck[k] < 256) ackq[k][nAck[k]++] = seq; if (relSeen(k, seq)) continue; netApply(&r, k); }
        else if (t == P_ACK) { unsigned short cnt = RV(&r, unsigned short); int k = netMode == NM_CLIENT ? 0 : slotOf(&from); if (k < 0) continue;
            for (int a = 0; a < cnt; a++) { unsigned short s = RV(&r, unsigned short); if (r.bad) break; for (int i = 0; i < RQN; i++) if (rq[k][i].used && rq[k][i].seq == s) { rq[k][i].used = false; break; } } }
    }
}
static void netRemoteSounds(float dt) {   // other players' shots, swings and footsteps, heard from where they are
    (void)dt; if (!gameActive) return;
    for (int k = 0; k < MP_MAX; k++) { RPlayer *q = &rps[k]; if (k == mySlot) continue;
        if (!q->on) { q->evInit = false; continue; }
        if (!q->evInit) { q->evInit = true; q->evDone = q->ev; q->stepLast = q->pos; q->stepAcc = 0; continue; }
        int shots = ((q->ev & 7) - (q->evDone & 7)) & 7, swings = (((q->ev >> 3) & 7) - ((q->evDone >> 3) & 7)) & 7;
        Vector3 at = Vector3Add(q->pos, V3(0, 1.4f, 0));
        for (int i = 0; i < shots && i < 3; i++) playAt(sShot, at, 160, 1.0f);
        for (int i = 0; i < swings && i < 3; i++) playAt(sSwing, at, 20, 0.5f);
        q->evDone = q->ev;
        float d = Vector2Distance((Vector2){q->pos.x, q->pos.z}, (Vector2){q->stepLast.x, q->stepLast.z}); q->stepLast = q->pos;
        if (d < 3 && q->alive) { q->stepAcc += d; if (q->stepAcc > 1.8f) { q->stepAcc = 0; playAt(sStep, q->pos, 22, 0.35f); } } }
}
static void netUpdate(float dt) {   // every frame, in every state
    (void)dt; if (netMode == NM_OFF) return;
    netRemoteSounds(dt);
    double now = GetTime();
    netRecvAll(now);
    if (netMode == NM_OFF) return;
    if (netMode == NM_CLIENT && netJoining) {
        if (now - netJoinT > 1.0) { netJoinT = now; WB w = {0}; WV(&w, (unsigned char)P_JOIN); WV(&w, (unsigned char)MP_PROTO); char nm[16] = {0}; snprintf(nm, 16, "%s", prof.name); wb(&w, nm, 16); WV(&w, mapHash()); netSend(&hostAddr, w.b, w.n); }
        static double first = 0; if (first == 0) first = now; if (now - first > 12) { first = 0; netStop("No answer from the host (check the IP, the port and the host's firewall)."); }
        return;
    }
    if (netMode == NM_CLIENT && now - rps[0].heard > 10 && rps[0].heard > 0) { netStop("Lost the connection to the host."); state = ST_MENU; EnableCursor(); gameActive = false; return; }
    if (netMode == NM_HOST) for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on && now - rps[k].heard > 10) { char b[96]; snprintf(b, sizeof b, "%s lost connection.", rps[k].name); say(b); rps[k].on = false; netSay(b, k); }
    if (now - netScanT > 0.2) { netScanT = now; if (gameActive) netScan(); }
    if (now - netSendT > 0.05) { netSendT = now;
        unsigned char fl = (pl.flash ? 1 : 0) | (pl.hp > 0 && state != ST_DEAD ? 2 : 0) | (netShotN & 7) << 2 | (netSwingN & 7) << 5;
        unsigned char an = (pl.sleeping ? 1 : 0) | (!pl.ground && pl.climbT <= 0 ? 2 : 0) | (pl.sprintK > 0.5f ? 4 : 0) | (pl.blocking ? 8 : 0) | (pl.climbT > 0 ? 16 : 0) | (pl.build ? 32 : 0),
                      act = pl.reloadT > 0 ? ANIM_RELOAD : (animId > ANIM_NONE && animT < animDur ? (unsigned char)animId : 0);
        if (netMode == NM_CLIENT) { WB w = {0}; WV(&w, (unsigned char)P_STATE); WV(&w, pl.pos); WV(&w, pl.yaw); WV(&w, pl.pitch); WV(&w, pl.hp); WV(&w, fl); WV(&w, (short)pl.hands.t); for (int j = 0; j < 4; j++) WV(&w, (short)pl.wear[j].t); WV(&w, an); WV(&w, act); netSend(&hostAddr, w.b, w.n); }
        else {
            WB w = {0}; WV(&w, (unsigned char)P_PLAYERS); WV(&w, pl.tod); WV(&w, pl.day); WV(&w, (unsigned char)netPvp); WV(&w, rainK);
            unsigned char cnt = 1; for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on) cnt++; WV(&w, cnt);
            char nm[16] = {0}; snprintf(nm, 16, "%s", prof.name);
            WV(&w, (unsigned char)mySlot); WV(&w, fl); WV(&w, pl.pos); WV(&w, pl.yaw); WV(&w, pl.pitch); WV(&w, pl.hp); WV(&w, (short)pl.hands.t); for (int j = 0; j < 4; j++) WV(&w, (short)pl.wear[j].t); wb(&w, nm, 16); WV(&w, an); WV(&w, act);
            for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on) { RPlayer *q = &rps[k]; unsigned char f2 = (q->flash ? 1 : 0) | (q->alive ? 2 : 0) | (q->ev & 63) << 2;
                WV(&w, (unsigned char)k); WV(&w, f2); WV(&w, q->pos); WV(&w, q->yaw); WV(&w, q->pitch); WV(&w, q->hp); WV(&w, q->held); wb(&w, q->wear, sizeof q->wear); wb(&w, q->name, 16); WV(&w, q->an); WV(&w, q->act); }
            for (int k = 0; k < MP_MAX; k++) if (k != mySlot && rps[k].on) netSend(&rps[k].addr, w.b, w.n);
        }
    }
    if (netMode == NM_HOST && now - netCrT > 0.1) { netCrT = now;   // creatures near each client
        for (int k = 0; k < MP_MAX; k++) { if (k == mySlot || !rps[k].on) continue;
            WB w = {0}; int cntAt = 0; unsigned short cnt = 0;
            for (int i = 0; i <= nCr; i++) {
                if (i == nCr || (w.n > 1300)) { if (cnt) { memcpy(w.b + cntAt, &cnt, 2); netSend(&rps[k].addr, w.b, w.n); } if (i == nCr) break; w.n = 0; cnt = 0; }
                if (w.n == 0) { WV(&w, (unsigned char)P_CRS); cntAt = w.n; WV(&w, (unsigned short)0); }
                Cr *c = &crs[i]; if (!c->on || c->phantom || Vector3DistanceSqr(c->pos, rps[k].pos) > 95 * 95) continue;
                WV(&w, (unsigned short)i); WV(&w, (unsigned char)c->type); WV(&w, (unsigned char)c->state); WV(&w, (unsigned char)(c->hanging ? 1 : 0)); WV(&w, c->pos); WV(&w, c->yaw); WV(&w, c->hp); cnt++;
            }
        }
    }
    relPump(now);
}
// ---- the client's creatures follow the host's
static void netClientCreatures(float dt) {
    double now = GetTime();
    for (int i = 0; i < nCr; i++) { Cr *c = &crs[i]; if (!c->on || c->phantom) continue;
        if (now - c->lastD > 1.0) { c->on = false; continue; }   // out of range, or gone
        c->t += dt; c->hurt -= dt; c->flinch = fmaxf(0, c->flinch - dt * 3.5f); if (c->state == CS_DEAD) c->deadT += dt;
        c->pos = Vector3Lerp(c->pos, c->tgt, fminf(1, dt * 10)); c->yaw += wrapA(c->kb.x - c->yaw) * fminf(1, dt * 10);
        c->twT -= dt; if (c->twT <= 0) { for (int k = 0; k < 6; k++) c->tw[k] = fr(-0.3f, 0.3f); c->twT = fr(0.1f, 0.4f); } }
}
// ---- other players in the world: a simple figure and a name
// Other players are drawn as a jointed survivor: every part is authored where it sits standing still (the rest pose), and each bone
// carries it from there: B = T(-pivot) * R * T(pivot) * parent. The pose comes from how fast they move, their movement flags and gesture.
enum { RB_ROOT, RB_TORSO, RB_HEAD, RB_RUA, RB_RFA, RB_LUA, RB_LFA, RB_RTH, RB_RSH, RB_LTH, RB_LSH, RB_N };
static const Vector3 rbPiv[RB_N] = {{0, 0, 0}, {0, 0.84f, 0}, {0, 1.54f, 0}, {-0.29f, 1.44f, 0}, {-0.29f, 1.12f, 0}, {0.29f, 1.44f, 0}, {0.29f, 1.12f, 0},
                                     {-0.11f, 0.84f, 0}, {-0.11f, 0.44f, 0}, {0.11f, 0.84f, 0}, {0.11f, 0.44f, 0}};
static const int rbPar[RB_N] = {-1, RB_ROOT, RB_TORSO, RB_TORSO, RB_RUA, RB_TORSO, RB_LUA, RB_ROOT, RB_RTH, RB_ROOT, RB_LTH};
typedef struct { float x, y, z; } RAng;   // forward-positive swing (x), outward (z), twist (y), per bone
static Matrix rbBone(Vector3 piv, RAng a, Matrix par) {
    Matrix R = MatrixMultiply(MatrixMultiply(MatrixRotateY(a.y), MatrixRotateZ(a.z)), MatrixRotateX(a.x));
    return MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixTranslate(-piv.x, -piv.y, -piv.z), R), MatrixTranslate(piv.x, piv.y, piv.z)), par);
}
static float easeIO(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
static void rpPose(RPlayer *q, float dt, RAng *A, Vector3 *rootOff, float *rootPitch) {
    double now = GetTime();
    if (!q->animInit) { q->animInit = true; q->prevShown = q->shown; q->evAnim = q->ev; q->swT = 9; q->shotT = 9; q->deadK = q->alive ? 0 : 1; }
    Vector3 dv = Vector3Subtract(q->shown, q->prevShown); q->prevShown = q->shown;
    float hs = dt > 0 ? sqrtf(dv.x * dv.x + dv.z * dv.z) / dt : 0; if (hs > 12) hs = 0;   // (a teleport or respawn is not a sprint)
    q->spd += (hs - q->spd) * fminf(1, dt * 8);
    int sw = (((q->ev >> 3) & 7) - ((q->evAnim >> 3) & 7)) & 7, sh = ((q->ev & 7) - (q->evAnim & 7)) & 7; q->evAnim = q->ev;
    int cat = q->held >= 0 && q->held < IT_N ? idef[q->held].cat : -1;
    if (sw) { q->swT = 0; q->swDur = cat == CAT_THROW ? 0.55f : cat == CAT_MELEE ? 0.34f + clampf(idef[q->held].weight * 0.06f, 0, 0.2f) : 0.3f; q->swV = (q->swV + 1 + (int)(now * 7) % 2) % 4; }
    if (sh) { q->shotT = 0; q->aimK = 1; }
    q->swT += dt; q->shotT += dt; q->breathT += dt;
    float k8 = fminf(1, dt * 8), k4 = fminf(1, dt * 4);
    q->airK += (((q->an & 2) ? 1.f : 0.f) - q->airK) * k8; q->sprK += (((q->an & 4) && q->spd > 2.5f ? 1.f : 0.f) - q->sprK) * k4;
    q->blkK += (((q->an & 8) ? 1.f : 0.f) - q->blkK) * fminf(1, dt * 12); q->slpK += (((q->an & 1) ? 1.f : 0.f) - q->slpK) * fminf(1, dt * 2);
    q->clbK += (((q->an & 16) ? 1.f : 0.f) - q->clbK) * k8;
    bool gun = cat == CAT_GUN; q->aimK += ((gun && (q->shotT < 2.5f || q->blkK > 0.5f) ? 1.f : 0.f) - q->aimK) * fminf(1, dt * 6);
    q->flK += ((q->flash ? 1.f : 0.f) - q->flK) * fminf(1, dt * 6);
    if (q->act) q->actT += dt; else q->actT = 0;
    q->deadK = q->alive ? fmaxf(0, q->deadK - dt * 1.5f) : fminf(1, q->deadK + dt * 1.6f);
    for (int i = 0; i < RB_N; i++) A[i] = (RAng){0, 0, 0};
    *rootOff = V3(0, 0, 0); *rootPitch = 0;
    // walk / run cycle: stride from ground speed
    float mv = clampf(q->spd / 3.0f, 0, 1), run = q->sprK;
    q->ph += dt * q->spd * (run > 0.5f ? 2.1f : 2.7f); if (q->ph > 2 * PI * 64) q->ph -= 2 * PI * 64;
    float s = sinf(q->ph), c = cosf(q->ph), amp = mv * (0.55f + 0.35f * run);
    A[RB_RTH].x = s * amp; A[RB_LTH].x = -s * amp;
    A[RB_RSH].x = -mv * (0.15f + (0.55f + 0.6f * run) * fmaxf(0, -c)); A[RB_LSH].x = -mv * (0.15f + (0.55f + 0.6f * run) * fmaxf(0, c));   // the knee folds as the leg comes through
    A[RB_RUA].x = -s * amp * 0.8f; A[RB_LUA].x = s * amp * 0.8f; A[RB_RUA].z = -0.06f; A[RB_LUA].z = 0.06f;
    A[RB_RFA].x = 0.15f + mv * 0.25f + run * 0.9f; A[RB_LFA].x = 0.15f + mv * 0.25f + run * 0.9f;
    A[RB_TORSO].x = 0.04f * mv + 0.2f * run; A[RB_TORSO].y = s * 0.08f * mv;
    rootOff->y = -fabsf(c) * 0.05f * mv * (1 + run) + 0.02f * mv;
    // breathing when still
    float br = sinf(q->breathT * 1.7f + (float)(q - rps)) * (1 - mv);
    A[RB_TORSO].x += br * 0.015f; A[RB_HEAD].x -= br * 0.02f; A[RB_RUA].z -= br * 0.02f; A[RB_LUA].z += br * 0.02f;
    // the head follows where they look
    A[RB_HEAD].x += -clampf(q->pitch, -1.0f, 1.0f) * 0.7f; A[RB_TORSO].x += -clampf(q->pitch, -1.0f, 1.0f) * 0.15f;
    // holding something: the right forearm carries it
    if (cat == CAT_MELEE || cat == CAT_THROW) { A[RB_RFA].x += 0.5f; A[RB_RUA].x += 0.15f; }
    if (gun) { float a = q->aimK, pt = clampf(q->pitch, -1.0f, 1.0f); bool two = !q->flash && q->held != IT_PISTOL && q->held != IT_REVOLVER;
        A[RB_RUA].x = A[RB_RUA].x * (1 - a) + (1.45f + pt) * a; A[RB_RFA].x = A[RB_RFA].x * (1 - a) + 0.1f * a; A[RB_RUA].z += -0.05f * a; A[RB_RUA].y += 0.25f * a;
        if (q->shotT < 0.15f) A[RB_RUA].x += 0.25f * (1 - q->shotT / 0.15f) * a;   // recoil
        if (two) { A[RB_LUA].x = A[RB_LUA].x * (1 - a) + (1.25f + pt) * a; A[RB_LFA].x = A[RB_LFA].x * (1 - a) + 0.55f * a; A[RB_LUA].y += -0.6f * a; A[RB_LUA].z += -0.25f * a; }
        else { A[RB_RFA].x += 0.4f * (1 - a); } }
    // the phone light in the left hand, held up toward where they look
    if (q->flK > 0.01f) { float f = q->flK, pt = clampf(q->pitch, -1.0f, 1.0f); A[RB_LUA].x = A[RB_LUA].x * (1 - f) + (0.9f + pt * 0.8f) * f; A[RB_LFA].x = A[RB_LFA].x * (1 - f) + 0.5f * f; A[RB_LUA].y += -0.15f * f; }
    // guard
    if (q->blkK > 0.01f && !gun) { float b = q->blkK; A[RB_RUA].x = A[RB_RUA].x * (1 - b) + 0.9f * b; A[RB_RFA].x = A[RB_RFA].x * (1 - b) + 1.9f * b; A[RB_RUA].y += 0.4f * b;
        if (q->flK < 0.5f) { A[RB_LUA].x = A[RB_LUA].x * (1 - b) + 0.9f * b; A[RB_LFA].x = A[RB_LFA].x * (1 - b) + 1.9f * b; A[RB_LUA].y += -0.4f * b; } }
    // a swing: wind up, strike, follow through; variations alternate side and height
    if (q->swT < q->swDur && !gun) { float t = q->swT / q->swDur, wind = t < 0.35f ? easeIO(t / 0.35f) : 1 - easeIO((t - 0.35f) / 0.3f), hit = t < 0.35f ? 0 : t < 0.6f ? easeIO((t - 0.35f) / 0.25f) : 1 - easeIO((t - 0.6f) / 0.4f);
        if (cat == CAT_THROW) { A[RB_RUA].x = 2.6f * wind + 1.4f * hit; A[RB_RFA].x = 1.3f * wind + 0.1f * hit; A[RB_TORSO].y += 0.5f * wind - 0.4f * hit; A[RB_TORSO].x += 0.25f * hit; }
        else if (cat == CAT_MELEE) { int v = q->swV;
            if (v == 0 || v == 2) { A[RB_RUA].x = 2.4f * wind + 0.9f * hit; A[RB_RFA].x = 1.0f * wind + 0.2f * hit; A[RB_TORSO].x += 0.3f * hit - 0.1f * wind; }   // overhead
            else { A[RB_RUA].x = 1.4f * wind + 1.2f * hit; A[RB_RUA].z = -1.0f * wind + 0.4f * hit; A[RB_RFA].x = 1.2f * wind + 0.3f * hit; A[RB_TORSO].y += 0.6f * wind - 0.7f * hit; }   // sideways
            if (q->flK < 0.5f && (v == 2 || v == 3)) { A[RB_LUA].x = A[RB_RUA].x * 0.8f; A[RB_LFA].x = A[RB_RFA].x; A[RB_LUA].y = -0.5f; } }   // both hands on it
        else { bool left = (q->swV & 1) && q->flK < 0.5f; int ua = left ? RB_LUA : RB_RUA, fa = left ? RB_LFA : RB_RFA, gu = left ? RB_RUA : RB_LUA, gf = left ? RB_RFA : RB_LFA;   // a punch, the other fist up
            A[ua].x = 0.7f * wind + 1.55f * hit; A[fa].x = 1.9f * wind + 0.05f * hit; A[ua].y = (left ? -0.25f : 0.25f) * hit; A[RB_TORSO].y += (left ? 0.45f : -0.45f) * hit - (left ? 0.2f : -0.2f) * wind;
            if (!(gu == RB_LUA && q->flK > 0.5f)) { A[gu].x = fmaxf(A[gu].x, 0.8f); A[gf].x = fmaxf(A[gf].x, 1.9f); } } }
    // gestures: eating, drinking, pills bring the hand to the mouth; bandaging works at the forearm; reloading works at the gun
    if (q->act == ANIM_EAT || q->act == ANIM_DRINK || q->act == ANIM_PILL) { float g = easeIO(q->actT * 4) * (0.85f + 0.15f * sinf(q->actT * 9)); A[RB_RUA].x = 1.0f * g + A[RB_RUA].x * (1 - g); A[RB_RFA].x = 2.1f * g + A[RB_RFA].x * (1 - g); A[RB_RUA].y = 0.35f * g; if (q->act == ANIM_DRINK) A[RB_HEAD].x -= 0.35f * g; }
    else if (q->act == ANIM_BANDAGE) { float g = easeIO(q->actT * 4); A[RB_RUA].x = 0.6f * g; A[RB_RFA].x = 1.4f * g + 0.25f * sinf(q->actT * 12) * g; A[RB_RUA].y = 0.5f * g; A[RB_LUA].x = 0.5f * g; A[RB_LFA].x = 1.5f * g; A[RB_LUA].y = -0.5f * g; A[RB_HEAD].x += 0.35f * g; }
    else if (q->act == ANIM_RELOAD) { float g = easeIO(q->actT * 4); A[RB_RUA].x = 0.7f * g + A[RB_RUA].x * (1 - g); A[RB_RFA].x = 1.2f * g; A[RB_LUA].x = 0.6f * g; A[RB_LFA].x = 1.4f * g + 0.3f * sinf(q->actT * 10) * g; A[RB_LUA].y = -0.5f * g; A[RB_HEAD].x += 0.3f * g; }
    else if (q->act == ANIM_TAKE || q->act == ANIM_DOOR || q->act == ANIM_BUILD) { float g = sinf(clampf(q->actT / 0.45f, 0, 1) * PI); A[RB_RUA].x = A[RB_RUA].x * (1 - g) + 1.2f * g; A[RB_RFA].x = A[RB_RFA].x * (1 - g) + 0.2f * g; if (q->act == ANIM_TAKE) A[RB_TORSO].x += 0.45f * g; }
    else if (q->act == ANIM_INSPECT || q->act == ANIM_FLOURISH || q->act == ANIM_TURNGUN) { float g = easeIO(q->actT * 3); A[RB_RUA].x = 0.5f * g + A[RB_RUA].x * (1 - g); A[RB_RFA].x = 1.5f * g; A[RB_HEAD].x += 0.3f * g; }
    if (q->an & 32) { A[RB_RUA].x += 0.3f; A[RB_RFA].x += 0.6f; }   // building: hammer hand ready
    // in the air: knees up, arms out for balance
    if (q->airK > 0.01f) { float a = q->airK; A[RB_RTH].x = A[RB_RTH].x * (1 - a) + 0.6f * a; A[RB_LTH].x = A[RB_LTH].x * (1 - a) + 0.25f * a; A[RB_RSH].x = A[RB_RSH].x * (1 - a) - 1.0f * a; A[RB_LSH].x = A[RB_LSH].x * (1 - a) - 0.6f * a;
        A[RB_RUA].z -= 0.45f * a; A[RB_LUA].z += 0.45f * a; }
    // climbing a ledge: both arms reach up, legs push
    if (q->clbK > 0.01f) { float a = q->clbK, w = sinf(q->breathT * 9); A[RB_RUA].x = A[RB_RUA].x * (1 - a) + (2.7f + 0.2f * w) * a; A[RB_LUA].x = A[RB_LUA].x * (1 - a) + (2.7f - 0.2f * w) * a; A[RB_RFA].x *= 1 - a; A[RB_LFA].x *= 1 - a;
        A[RB_RTH].x = 0.9f * a * (0.5f + 0.5f * w); A[RB_RSH].x = -1.2f * a * (0.5f + 0.5f * w); A[RB_LTH].x = 0.9f * a * (0.5f - 0.5f * w); A[RB_LSH].x = -1.2f * a * (0.5f - 0.5f * w); }
    // asleep: on the back, arms at the sides, the head to one side
    float lie = fmaxf(q->slpK, 0);
    if (lie > 0.01f) { for (int i = 0; i < RB_N; i++) { A[i].x *= 1 - lie; A[i].y *= 1 - lie; A[i].z *= 1 - lie; } A[RB_HEAD].y += 0.4f * lie; A[RB_RUA].z -= 0.12f * lie; A[RB_LUA].z += 0.12f * lie; A[RB_RFA].x += 0.4f * lie; A[RB_LFA].x += 0.4f * lie;
        *rootPitch = -PI / 2 * easeIO(lie); rootOff->y = 0.15f * easeIO(lie); }
    // death: the knees go, then the body falls back and sprawls
    if (q->deadK > 0.001f) { float d = q->deadK, knee = easeIO(d / 0.35f), fall = easeIO((d - 0.2f) / 0.8f), k1 = 1 - fall;
        for (int i = 0; i < RB_N; i++) { A[i].x *= 1 - d; A[i].y *= 1 - d; A[i].z *= 1 - d; }
        A[RB_RTH].x += 1.0f * knee * k1 + 0.2f * fall; A[RB_LTH].x += 0.8f * knee * k1 - 0.1f * fall; A[RB_RSH].x -= 1.6f * knee * k1 + 0.25f * fall; A[RB_LSH].x -= 1.4f * knee * k1;
        A[RB_RUA].z -= 0.3f * knee + 0.9f * fall; A[RB_LUA].z += 0.3f * knee + 1.1f * fall; A[RB_RFA].x += 0.3f * fall; A[RB_LFA].x += 0.6f * fall; A[RB_HEAD].y += 0.5f * fall; A[RB_TORSO].x += 0.3f * knee * k1;
        rootOff->y -= 0.42f * knee * k1; *rootPitch = -PI / 2 * fall; rootOff->y += 0.15f * fall; rootOff->z -= 0.25f * fall; }
}
static void drawRemoteGear(const RPlayer *q, const Matrix *B) {   // what another player wears, on the parts it covers, and what is in their hand
    for (int j = 0; j < 4; j++) { int t = q->wear[j]; if (t < 0 || t >= IT_N) continue;
        Color cc;
        switch (t) {
        case IT_HARDHAT: ADRAW("player/wear_hardhat", B[RB_HEAD], WHITE, BX(T_PLAIN, 0, 1.86f, 0, 0.3f, 0.1f, 0.32f, ((Color){200, 170, 40, 255})), BX(T_PLAIN, 0, 1.82f, 0.08f, 0.3f, 0.02f, 0.2f, ((Color){200, 170, 40, 255}))); break;
        case IT_RIOTHELM: ADRAW("player/wear_riothelm", B[RB_HEAD], WHITE, BX(T_PLAIN, 0, 1.76f, -0.01f, 0.31f, 0.3f, 0.32f, ((Color){30, 34, 40, 255})), BX(T_GLASS, 0, 1.7f, 0.15f, 0.27f, 0.16f, 0.02f, ((Color){120, 140, 150, 160}))); break;
        case IT_BEANIE: ADRAW("player/wear_beanie", B[RB_HEAD], WHITE, BX(T_CLOTH, 0, 1.86f, -0.01f, 0.27f, 0.12f, 0.28f, ((Color){70, 40, 40, 255}))); break;
        case IT_COAT: cc = (Color){60, 64, 70, 255};
            ADRAW("player/wear_coat", B[RB_TORSO], WHITE, BX(T_CLOTH, 0, 1.16f, 0, 0.58f, 0.76f, 0.36f, cc));
            ADRAW("player/wear_coat_tail", B[RB_ROOT], WHITE, BX(T_CLOTH, 0, 0.7f, 0, 0.58f, 0.2f, 0.36f, cc));
            ADRAW("player/wear_coat_r", B[RB_RUA], WHITE, BX(T_CLOTH, -0.31f, 1.3f, 0, 0.16f, 0.34f, 0.2f, cc)); ADRAW("player/wear_coat_l", B[RB_LUA], WHITE, BX(T_CLOTH, 0.31f, 1.3f, 0, 0.16f, 0.34f, 0.2f, cc));
            ADRAW("player/wear_coat_rf", B[RB_RFA], WHITE, BX(T_CLOTH, -0.31f, 0.98f, 0, 0.15f, 0.32f, 0.19f, cc)); ADRAW("player/wear_coat_lf", B[RB_LFA], WHITE, BX(T_CLOTH, 0.31f, 0.98f, 0, 0.15f, 0.32f, 0.19f, cc)); break;
        case IT_LEATHER: cc = (Color){32, 26, 24, 255};
            ADRAW("player/wear_leather", B[RB_TORSO], WHITE, BX(T_PLAIN, 0, 1.2f, 0, 0.49f, 0.66f, 0.29f, cc));
            ADRAW("player/wear_leather_r", B[RB_RUA], WHITE, BX(T_PLAIN, -0.29f, 1.3f, 0, 0.13f, 0.32f, 0.15f, cc)); ADRAW("player/wear_leather_l", B[RB_LUA], WHITE, BX(T_PLAIN, 0.29f, 1.3f, 0, 0.13f, 0.32f, 0.15f, cc));
            ADRAW("player/wear_leather_rf", B[RB_RFA], WHITE, BX(T_PLAIN, -0.29f, 0.98f, 0, 0.125f, 0.3f, 0.145f, cc)); ADRAW("player/wear_leather_lf", B[RB_LFA], WHITE, BX(T_PLAIN, 0.29f, 0.98f, 0, 0.125f, 0.3f, 0.145f, cc)); break;
        case IT_STABVEST: ADRAW("player/wear_stabvest", B[RB_TORSO], WHITE, BX(T_CLOTH, 0, 1.22f, 0, 0.5f, 0.5f, 0.31f, ((Color){24, 28, 34, 255}))); break;
        case IT_GAKURAN: ADRAW("player/wear_gakuran", B[RB_TORSO], WHITE, BX(T_CLOTH, 0, 1.18f, 0, 0.48f, 0.7f, 0.28f, ((Color){18, 20, 30, 255})), BX(T_CLOTH, 0, 1.5f, 0, 0.3f, 0.06f, 0.28f, ((Color){18, 20, 30, 255})), BX(T_PLAIN, 0, 1.3f, 0.145f, 0.02f, 0.4f, 0.01f, ((Color){180, 150, 60, 255}))); break;
        case IT_HANTEN: cc = (Color){60, 40, 70, 255};
            ADRAW("player/wear_hanten", B[RB_TORSO], WHITE, BX(T_CLOTH, 0, 1.16f, 0, 0.52f, 0.74f, 0.32f, cc));
            ADRAW("player/wear_hanten_r", B[RB_RUA], WHITE, BX(T_CLOTH, -0.3f, 1.22f, 0, 0.16f, 0.46f, 0.18f, cc)); ADRAW("player/wear_hanten_l", B[RB_LUA], WHITE, BX(T_CLOTH, 0.3f, 1.22f, 0, 0.16f, 0.46f, 0.18f, cc)); break;
        case IT_WORKPANTS: cc = (Color){60, 72, 52, 255};
            ADRAW("player/wear_workpants_rt", B[RB_RTH], WHITE, BX(T_CLOTH, -0.11f, 0.64f, 0, 0.17f, 0.42f, 0.19f, cc)); ADRAW("player/wear_workpants_lt", B[RB_LTH], WHITE, BX(T_CLOTH, 0.11f, 0.64f, 0, 0.17f, 0.42f, 0.19f, cc));
            ADRAW("player/wear_workpants_rs", B[RB_RSH], WHITE, BX(T_CLOTH, -0.11f, 0.25f, 0, 0.165f, 0.4f, 0.185f, cc)); ADRAW("player/wear_workpants_ls", B[RB_LSH], WHITE, BX(T_CLOTH, 0.11f, 0.25f, 0, 0.165f, 0.4f, 0.185f, cc)); break;
        case IT_BIKEPANTS: cc = (Color){26, 26, 28, 255};
            ADRAW("player/wear_bikepants_rt", B[RB_RTH], WHITE, BX(T_PLAIN, -0.11f, 0.64f, 0, 0.18f, 0.42f, 0.2f, cc)); ADRAW("player/wear_bikepants_lt", B[RB_LTH], WHITE, BX(T_PLAIN, 0.11f, 0.64f, 0, 0.18f, 0.42f, 0.2f, cc));
            ADRAW("player/wear_bikepants_rs", B[RB_RSH], WHITE, BX(T_PLAIN, -0.11f, 0.25f, 0, 0.175f, 0.4f, 0.195f, cc), BX(T_PLAIN, -0.11f, 0.44f, 0.1f, 0.14f, 0.12f, 0.02f, ((Color){90, 90, 95, 255})));
            ADRAW("player/wear_bikepants_ls", B[RB_LSH], WHITE, BX(T_PLAIN, 0.11f, 0.25f, 0, 0.175f, 0.4f, 0.195f, cc), BX(T_PLAIN, 0.11f, 0.44f, 0.1f, 0.14f, 0.12f, 0.02f, ((Color){90, 90, 95, 255}))); break;
        case IT_BOOTS: ADRAW("player/wear_boots_r", B[RB_RSH], WHITE, BX(T_PLAIN, -0.11f, 0.1f, 0.03f, 0.19f, 0.2f, 0.29f, ((Color){70, 50, 32, 255}))); ADRAW("player/wear_boots_l", B[RB_LSH], WHITE, BX(T_PLAIN, 0.11f, 0.1f, 0.03f, 0.19f, 0.2f, 0.29f, ((Color){70, 50, 32, 255}))); break;
        case IT_RUBBERBOOTS: ADRAW("player/wear_rubberboots_r", B[RB_RSH], WHITE, BX(T_PLAIN, -0.11f, 0.18f, 0.03f, 0.19f, 0.36f, 0.28f, ((Color){40, 70, 50, 255}))); ADRAW("player/wear_rubberboots_l", B[RB_LSH], WHITE, BX(T_PLAIN, 0.11f, 0.18f, 0.03f, 0.19f, 0.36f, 0.28f, ((Color){40, 70, 50, 255}))); break;
        default: break; } }
    if (q->alive && q->held >= 0 && q->held < IT_N) { int cat = idef[q->held].cat; Matrix F = B[RB_RFA];   // in the right hand: authored at the hand with the forearm hanging, so it turns with the forearm
        if (cat == CAT_GUN) { float sc = q->held == IT_PISTOL ? 2.1f : q->held == IT_SHOTGUN ? 1.2f : 1.3f;
            if (q->held == IT_REVOLVER) drawItemType(IT_REVOLVER, MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixScale(1.6f, 1.6f, 1.6f), MatrixRotateX(1.57f)), MatrixTranslate(-0.29f, 0.76f, 0.02f)), F));   // muzzle along the forearm: forward once the arm is up
            else drawHeld(MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixScale(sc, sc, sc), MatrixRotateX(3.0f)), MatrixTranslate(-0.29f, 0.76f, 0.04f)), F), q->held); }
        else if (cat == CAT_MELEE || cat == CAT_THROW) { float sc = idef[q->held].weight < 0.9f ? 1.8f : 1.3f;
            drawHeld(MatrixMultiply(MatrixMultiply(MatrixMultiply(MatrixScale(sc, sc, sc), MatrixRotateX(-0.6f)), MatrixTranslate(-0.29f, 0.8f, 0.1f)), F), q->held); } }
}
static void drawRemotePlayers(float dt) {
    if (netMode == NM_OFF && !gRigTest) return;
    for (int k = 0; k < MP_MAX; k++) { RPlayer *q = &rps[k]; if (k == mySlot || !q->on) { q->animInit = false; continue; }
        q->shown = Vector3Lerp(q->shown, q->pos, fminf(1, dt * 12)); q->shownYaw += wrapA(q->yaw - q->shownYaw) * fminf(1, dt * 12);
        if (Vector3DistanceSqr(q->shown, pl.pos) > fminf(gs.viewDist, 250) * fminf(gs.viewDist, 250) || !sphInView(Vector3Add(q->shown, V3(0, 0.9f, 0)), 1.6f)) { q->prevShown = q->shown; continue; }   // 0.9.22: out of view or too far: not drawn
        RAng A[RB_N]; Vector3 ro; float rp; rpPose(q, dt, A, &ro, &rp);
        Matrix B[RB_N];
        B[RB_ROOT] = MatrixMultiply(MatrixMultiply(MatrixRotateX(rp), MatrixTranslate(ro.x, ro.y, ro.z)), TRS(q->shown, q->shownYaw, V3(1, 1, 1)));
        for (int i = 1; i < RB_N; i++) { RAng a = A[i]; if (i != RB_TORSO && i != RB_HEAD) a.x = -a.x;   // hanging parts swing forward with a negative turn about x; the torso and head stand up from their pivots
            B[i] = rbBone(rbPiv[i], a, B[rbPar[i]]); }
        Color skin = {150, 104, 74, 255}, hair = {20, 18, 16, 255}, tank = {22, 22, 24, 255}, ink = {58, 52, 48, 255}, trousers = {18, 18, 20, 255}, shoe = {238, 238, 234, 255}, sole = {34, 74, 178, 255}, belt = {226, 226, 220, 255}, eye = {20, 20, 20, 255};
        // black sleeveless top, bare arms with tattoo patches, wide black trousers, white belt, white sneakers with blue soles, short hair
        ADRAW("player/rig_torso", B[RB_TORSO], WHITE, BX(T_PLAIN, 0, 1.18f, 0, 0.46f, 0.68f, 0.26f, tank), BX(T_PLAIN, 0, 1.5f, 0, 0.12f, 0.1f, 0.12f, skin),
              BX(T_PLAIN, 0.1f, 1.2f, 0.135f, 0.1f, 0.2f, 0.01f, ink), BX(T_PLAIN, -0.12f, 1.1f, 0.135f, 0.08f, 0.14f, 0.01f, ink));
        ADRAW("player/rig_hips", B[RB_ROOT], WHITE, BX(T_PLAIN, 0, 0.8f, 0, 0.46f, 0.14f, 0.25f, trousers), BX(T_PLAIN, 0, 0.9f, 0, 0.44f, 0.05f, 0.26f, belt), BX(T_PLAIN, 0, 0.9f, 0.135f, 0.08f, 0.05f, 0.01f, ((Color){150, 150, 150, 255})));
        ADRAW("player/rig_head", B[RB_HEAD], WHITE, BX(T_PLAIN, 0, 1.68f, 0, 0.25f, 0.28f, 0.24f, skin), BX(T_PLAIN, 0, 1.87f, -0.015f, 0.27f, 0.09f, 0.28f, hair), BX(T_PLAIN, 0, 1.72f, -0.13f, 0.27f, 0.22f, 0.04f, hair),
              BX(T_PLAIN, -0.055f, 1.71f, 0.121f, 0.045f, 0.035f, 0.01f, eye), BX(T_PLAIN, 0.055f, 1.71f, 0.121f, 0.045f, 0.035f, 0.01f, eye));
        ADRAW("player/rig_rua", B[RB_RUA], WHITE, BX(T_PLAIN, -0.29f, 1.29f, 0, 0.13f, 0.32f, 0.15f, skin), BX(T_PLAIN, -0.29f, 1.3f, 0.0f, 0.14f, 0.12f, 0.16f, ink)); ADRAW("player/rig_lua", B[RB_LUA], WHITE, BX(T_PLAIN, 0.29f, 1.29f, 0, 0.13f, 0.32f, 0.15f, skin), BX(T_PLAIN, 0.29f, 1.3f, 0.0f, 0.14f, 0.12f, 0.16f, ink));
        ADRAW("player/rig_rfa", B[RB_RFA], WHITE, BX(T_PLAIN, -0.29f, 0.98f, 0, 0.12f, 0.3f, 0.14f, skin), BX(T_PLAIN, -0.29f, 1.0f, 0.0f, 0.13f, 0.1f, 0.15f, ink), BX(T_PLAIN, -0.29f, 0.76f, 0, 0.1f, 0.1f, 0.1f, skin));
        ADRAW("player/rig_lfa", B[RB_LFA], WHITE, BX(T_PLAIN, 0.29f, 0.98f, 0, 0.12f, 0.3f, 0.14f, skin), BX(T_PLAIN, 0.29f, 1.0f, 0.0f, 0.13f, 0.1f, 0.15f, ink), BX(T_PLAIN, 0.29f, 0.76f, 0, 0.1f, 0.1f, 0.1f, skin));
        ADRAW("player/rig_rth", B[RB_RTH], WHITE, BX(T_PLAIN, -0.12f, 0.64f, 0, 0.2f, 0.42f, 0.2f, trousers)); ADRAW("player/rig_lth", B[RB_LTH], WHITE, BX(T_PLAIN, 0.12f, 0.64f, 0, 0.2f, 0.42f, 0.2f, trousers));
        ADRAW("player/rig_rsh", B[RB_RSH], WHITE, BX(T_PLAIN, -0.12f, 0.24f, 0, 0.21f, 0.42f, 0.22f, trousers), BX(T_PLAIN, -0.11f, 0.04f, 0.04f, 0.17f, 0.08f, 0.27f, shoe), BX(T_PLAIN, -0.11f, 0.0f, 0.05f, 0.18f, 0.03f, 0.28f, sole));
        ADRAW("player/rig_lsh", B[RB_LSH], WHITE, BX(T_PLAIN, 0.12f, 0.24f, 0, 0.21f, 0.42f, 0.22f, trousers), BX(T_PLAIN, 0.11f, 0.04f, 0.04f, 0.17f, 0.08f, 0.27f, shoe), BX(T_PLAIN, 0.11f, 0.0f, 0.05f, 0.18f, 0.03f, 0.28f, sole));
        drawRemoteGear(q, B);
        if (q->flK > 0.3f && q->alive) {   // the phone in the left hand, its light toward where they look
            Matrix P = MatrixMultiply(MatrixTranslate(0.29f, 0.74f, 0.05f), B[RB_LFA]); Vector3 at = Vector3Transform(V3(0, 0, 0), P);
            Vector3 d = V3(sinf(q->yaw) * cosf(q->pitch), sinf(q->pitch), cosf(q->yaw) * cosf(q->pitch));
            DrawCube(at, 0.06f, 0.06f, 0.06f, (Color){30, 30, 34, 255}); DrawCube(Vector3Add(at, Vector3Scale(d, 0.04f)), 0.04f, 0.04f, 0.04f, (Color){255, 245, 210, 255}); }
    }
}
static void drawNameTags(void) {
    if (netMode == NM_OFF) return;
    for (int k = 0; k < MP_MAX; k++) { RPlayer *q = &rps[k]; if (k == mySlot || !q->on) continue;
        Vector3 head = Vector3Add(q->shown, V3(0, 2.15f, 0)); float d = Vector3Distance(head, cam.position);
        if (d > 45 || Vector3DotProduct(Vector3Subtract(head, cam.position), Vector3Subtract(cam.target, cam.position)) <= 0) continue;
        if (!lineOfSight(cam.position, Vector3Subtract(head, V3(0, 0.3f, 0)))) continue;
        Vector2 sp = GetWorldToScreenEx(head, cam, GetScreenWidth(), GetScreenHeight());
        char b[48]; snprintf(b, sizeof b, q->alive ? "%s" : "%s (down)", q->name);
        aTextC(b, sp.x, sp.y, d < 15 ? 16 : 13, q->alive ? (Color){230, 226, 210, 255} : (Color){220, 90, 70, 255}, true);
    }
}
// ---- the multiplayer menu
static void mpPanel(void) {
    Rectangle p = p3Panel(3, 0, 0, 560, 520, true); float s = aU;
    if (aWindow(p, "Multiplayer")) state = ST_MENU;
    float x = p.x + 36 * s, w = 488 * s, y = p.y + 64 * s;
    aText(TextFormat("Playing as %s", prof.name), x, y, 16, C_BONE, true); y += 40 * s;
    aText("Host a game", x, y, 16, C_CYAN, true); y += 30 * s;
    netPvp = aToggle(x, y, "Players can hurt each other (PvP)", netPvp); y += 36 * s;
    aTextBox((Rectangle){x, y + 18 * s, 150 * s, 34 * s}, "Port (UDP)", &mpPort); y += 66 * s;
    if (aButton((Rectangle){x, y, w, 42 * s}, "Host a world (up to 8 players)...", netMode == NM_OFF)) { savesKind = 1; savesConfirm = savesRename = -1; state = ST_SAVES; }   // 0.9.14: pick or start one of the saved worlds
    y += 64 * s;
    aText("Join a game", x, y, 16, C_CYAN, true); y += 30 * s;
    aTextBox((Rectangle){x, y + 18 * s, 300 * s, 34 * s}, "Host IP or name", &mpIP); y += 66 * s;
    if (aButton((Rectangle){x, y, w, 42 * s}, netJoining ? "Connecting..." : "Join", netMode == NM_OFF)) { int port = atoi(mpPort.buf); if (port <= 0 || port > 65535) port = MP_PORT; netJoin(mpIP.buf, port); }
    y += 56 * s;
    if (netMode != NM_OFF && aButton((Rectangle){x, y, w, 36 * s}, "Disconnect", true)) netStop("Disconnected.");
    aText(netStatus, x, p.y + p.height - 70 * s, 13, C_BONE2, false);
    aText("Over the internet the host forwards the UDP port, or both use a VPN such as Radmin VPN.", x, p.y + p.height - 44 * s, 12, C_BONE2, false);
    p3End(3);
}
static bool savesHost(void) { int port = atoi(mpPort.buf); if (port <= 0 || port > 65535) port = MP_PORT; return netHost(port); }
static void startClientWorld(unsigned int seed) {   // the host's town, an empty street: creatures come from the host
    gSeedArg = seed; newGame(); gSeedArg = 0;
    for (int i = 0; i < nCr; i++) crs[i].on = false; nCr = 0;
    shadowAll(); state = ST_PLAY; DisableCursor(); say("Connected. Same town, same night.");
}
