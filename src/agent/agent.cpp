// Dawn of War IV trainer - agent DLL (runs inside the game).
// All game access is resolved by class / method / field NAME through the exported IL2CPP API,
// so most game patches keep working. An option whose names are gone is reported as missing
// instead of breaking the whole trainer.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <unordered_set>
#include <unordered_map>
#include <vector>
#include "../shared.h"
#include "../../third_party/minhook/include/MinHook.h"

// ============================================================== IL2CPP resolver
typedef void* (*t_domain_get)();
typedef void* (*t_thread_attach)(void*);
typedef void** (*t_domain_get_assemblies)(void*, size_t*);
typedef void* (*t_assembly_get_image)(void*);
typedef const char* (*t_image_get_name)(void*);
typedef void* (*t_class_from_name)(void*, const char*, const char*);
typedef void* (*t_class_get_method_from_name)(void*, const char*, int);
typedef void* (*t_class_get_field_from_name)(void*, const char*);
typedef size_t (*t_field_get_offset)(void*);
typedef void* (*t_class_get_nested_types)(void*, void**);
typedef const char* (*t_class_get_name)(void*);
typedef void* (*t_class_get_methods)(void*, void**);
typedef const char* (*t_method_get_name)(void*);
typedef uint32_t (*t_method_get_param_count)(void*);
typedef void* (*t_object_new)(void*);
typedef uintptr_t (*t_gchandle_new)(void*, bool);
typedef void (*t_gchandle_free)(uintptr_t);
typedef void (*t_gc_wbarrier_set_field)(void*, void**, void*);

static struct {
    t_object_new object_new; t_gchandle_new gchandle_new; t_gchandle_free gchandle_free; t_gc_wbarrier_set_field gc_wbarrier_set_field;   // optional
    t_domain_get domain_get; t_thread_attach thread_attach; t_domain_get_assemblies domain_get_assemblies;
    t_assembly_get_image assembly_get_image; t_image_get_name image_get_name; t_class_from_name class_from_name;
    t_class_get_method_from_name class_get_method_from_name; t_class_get_field_from_name class_get_field_from_name;
    t_field_get_offset field_get_offset; t_class_get_nested_types class_get_nested_types; t_class_get_name class_get_name;
    t_class_get_methods class_get_methods; t_method_get_name method_get_name; t_method_get_param_count method_get_param_count;
} IL;

struct Fail { char msg[160]; };
static void fail(const char* what, const char* name) { Fail f; _snprintf_s(f.msg, sizeof f.msg, _TRUNCATE, "%s: %s", what, name); throw f; }

static void* g_images[256]; static const char* g_imageNames[256]; static int g_imageCount;
static void loadImages() {
    void* dom = IL.domain_get(); IL.thread_attach(dom);
    size_t n = 0; void** arr = IL.domain_get_assemblies(dom, &n);
    g_imageCount = 0;
    for (size_t i = 0; i < n && g_imageCount < 256; i++) {
        void* im = IL.assembly_get_image(arr[i]); if (!im) continue;
        g_images[g_imageCount] = im; g_imageNames[g_imageCount] = IL.image_get_name(im); g_imageCount++;
    }
}
// "Ns.Class" or "Ns.Class/Nested"; searches the named assembly first, then all
static void* klass(const char* asmName, const char* full) {
    char buf[256]; strncpy_s(buf, full, _TRUNCATE);
    char* nested = strchr(buf, '/'); if (nested) *nested++ = 0;
    char* dot = strrchr(buf, '.'); const char* ns = ""; const char* nm = buf;
    if (dot) { *dot = 0; ns = buf; nm = dot + 1; }
    void* k = nullptr;
    for (int i = 0; i < g_imageCount && !k; i++) if (!strcmp(g_imageNames[i], asmName)) k = IL.class_from_name(g_images[i], ns, nm);
    for (int i = 0; i < g_imageCount && !k; i++) k = IL.class_from_name(g_images[i], ns, nm);
    if (!k) fail("class not found", full);
    while (nested) {
        char* next = strchr(nested, '/'); if (next) *next++ = 0;
        void* it = nullptr; void* t; void* found = nullptr;
        while ((t = IL.class_get_nested_types(k, &it))) if (!strcmp(IL.class_get_name(t), nested)) { found = t; break; }
        if (!found) fail("nested class not found", nested);
        k = found; nested = next;
    }
    return k;
}
struct M { void* mi; void* ptr; };
static M method(void* k, const char* name, int argc) {
    void* m = IL.class_get_method_from_name(k, name, argc);
    if (!m) fail("method not found", name);
    return { m, *(void**)m };
}
// compiler-generated local functions carry an index ("<Outer>g__Name|49_1") that may change between builds
static M methodPrefix(void* k, const char* prefix, int argc) {
    void* it = nullptr; void* m; size_t n = strlen(prefix);
    while ((m = IL.class_get_methods(k, &it)))
        if (!strncmp(IL.method_get_name(m), prefix, n) && (int)IL.method_get_param_count(m) == argc) return { m, *(void**)m };
    fail("method not found", prefix);
    return {};
}
// every overload with this name and parameter count; returns how many there are
static int methodsNamed(void* k, const char* name, int argc, M* out, int max) {
    void* it = nullptr; void* m; int n = 0;
    while ((m = IL.class_get_methods(k, &it)))
        if (!strcmp(IL.method_get_name(m), name) && (int)IL.method_get_param_count(m) == argc) { if (n < max) out[n] = { m, *(void**)m }; n++; }
    return n;
}
static int field(void* k, const char* name) {
    void* f = IL.class_get_field_from_name(k, name);
    if (!f) fail("field not found", name);
    return (int)IL.field_get_offset(f);
}

// ============================================================== helpers
template<class T> static inline T rd(const void* p, int off) { return *(const T*)((const char*)p + off); }
template<class T> static inline void wr(void* p, int off, T v) { *(T*)((char*)p + off) = v; }
static inline void* rp(const void* p, int off) { return rd<void*>(p, off); }

static const char* BL = "KingArt.BattleLib.Public.dll";
static const char* AC = "Assembly-CSharp.dll";
static const char* CR = "Dow4.Crusades.Code.dll";
static const char* EN = "Dow4.Entities.dll";

static Shared* sh;
static HMODULE g_self; static HANDLE g_map;
static bool g_linked;                       // EXE heartbeat is fresh
static void logf(const char* fmt, ...) {
    char line[160]; va_list ap; va_start(ap, fmt); _vsnprintf_s(line, sizeof line, _TRUNCATE, fmt, ap); va_end(ap);
    size_t used = strnlen(sh->log, sizeof sh->log);
    if (used + strlen(line) + 2 >= sizeof sh->log) { sh->log[0] = 0; used = 0; }
    strcat_s(sh->log, line); strcat_s(sh->log, "\n");
}
static inline bool on(int o) { return g_linked && sh->on[o] && !(sh->missing & (1u << o)); }
static inline float val(int o) { return sh->val[o]; }

// battle state
static const int MAXSLOT = 32;
static struct {
    void* res[MAXSLOT]; int rel[MAXSLOT];
    void* game; bool mp; int64_t gen; bool genKnown;
    int local = -100; volatile uint32_t lastTick; int ticks;
    int faction = -1, facSlot = -100;                       // local player's faction and the slot it was read for
    bool viewDirty; void* rsa;
} G;
// TimeScaleManager.get_Game: the game fills TimeScaleManager._game only when it first asks for it, which may be
// never in a session. Without the Game object there is no multiplayer guard and no reset between battles, so the
// agent asks in the game's place and no option runs before the answer is there.
static void* (*fTsmGetGame)(void*, void*); static void* miTsmGetGame;
static inline bool gameKnown() { return G.game || !fTsmGetGame; }
static inline bool active() { return !G.mp && G.local > 0 && gameKnown(); }
static inline bool isEnemy(int slot) { return slot >= 0 && slot < MAXSLOT && (G.rel[slot] & 8); }   // RelationshipFlags.MayConquer
static void freezeForget();
static volatile bool g_stratDrop;           // new battle: the detached stratagem sequences belong to the old one
static void resetBattle() { memset(G.res, 0, sizeof G.res); memset(G.rel, 0, sizeof G.rel); G.local = -100; G.faction = -1; G.facSlot = -100; G.rsa = nullptr; freezeForget(); g_stratDrop = true; }

// TypedIndexedPool<Id,T>: +0x10 List<T>; List: +0x10 items (array: +0x20 data), +0x18 count
template<class F> static void poolEach(void* pool, F f) {
    if (!pool) return; void* l = rp(pool, 0x10); if (!l) return;
    void* items = rp(l, 0x10); int n = rd<int>(l, 0x18); if (!items) return;
    for (int i = 0; i < n; i++) { void* o = rp(items, 0x20 + i * 8); if (o) f(o); }
}
template<class F> static void listEach(void* l, F f) {
    if (!l) return; void* items = rp(l, 0x10); int n = rd<int>(l, 0x18); if (!items) return;
    for (int i = 0; i < n; i++) { void* o = rp(items, 0x20 + i * 8); if (o) f(o); }
}

// runs f, swallowing access violations (game objects can vanish between ticks)
template<class F> static bool seh(const char* what, F f) {
    __try { f(); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { logf("%s: exception %08lx", what, GetExceptionCode()); return false; }
}

static void hook(void* target, void* detour, void* orig) {
    if (MH_CreateHook(target, detour, (void**)orig) != MH_OK) fail("hook failed", "");
}
static uint32_t g_missingBuild;
template<class F> static void feature(uint32_t opts, const char* name, F f) {
    try { f(); } catch (Fail& e) { g_missingBuild |= opts; logf("%s unavailable: %s", name, e.msg); }
}
#define BIT(o) (1u << (o))

// ============================================================== base: resources, participants, main thread
static int oResSlot;
static float (*oGetRes)(void*, int, void*); static void* miGetRes;
static float (*fGetLim)(void*, int, void*); static void* miGetLim;
static void  (*fSetResRaw)(void*, int, float, void*); static void* miSetResRaw;
static float getRes(void* r, int t) { return oGetRes(r, t, miGetRes); }
static float getLim(void* r, int t) { return fGetLim(r, t, miGetLim); }

static float hGetRes(void* self, int type, void* mi) {
    int slot = rd<int>(self, oResSlot);
    if (slot >= 0 && slot < MAXSLOT) G.res[slot] = self;
    // Population balance is the FREE capacity (limit - used): report it as completely free
    if (type == 2 && on(O_INFPOP) && slot == G.local && active()) return getLim(self, 2);
    return oGetRes(self, type, mi);
}

static M mBattleBPS, mBattleRS, mBattleAI, mBattleStrat, mBattleProd, mBattleUpg;
static void* battleSys(const M& m) { return m.ptr ? ((void* (*)(void*))m.ptr)(m.mi) : nullptr; }
static int  (*fGetLocal)(void*, void*); static void* miGetLocal;
static int  (*fGetRel)(void*, int, int, void*); static void* miGetRel;
static bool (*fTryAff)(void*, int, void**, void*); static void* miTryAff; static int oAffSlot;
static int entitySlot(int eid) {
    void* bps = battleSys(mBattleBPS); if (!bps) return -100;
    void* aff = nullptr; if (!fTryAff(bps, eid, &aff, miTryAff) || !aff) return -100;
    return rd<int>(aff, oAffSlot);
}

static void (*fRsSet)(void*, int, int, int, float, void*); static void* miRsSet;
// Some factions have their own resource where the others have a common one, and the lock option follows the faction:
// Orks have WAAAGH! (resource 3) instead of command points (6), Necrons have Dominion (5) instead of requisition (0).
// Every slot holds every resource, whatever its faction; the game caps neither of the two (limit -1; the WAAAGH!
// meter is full at 70, the value keeps growing), so the value is set as given.
static const int FACTION_ORK = 2, FACTION_NECRON = 3;
static inline bool ork() { return G.faction == FACTION_ORK; }
static inline bool necron() { return G.faction == FACTION_NECRON; }
// resource an O_LOCK* option holds for the faction that is being played, and the value to hold there
static inline int lockType(int type) { return (type == 6 && ork()) ? 3 : (type == 0 && necron()) ? 5 : type; }
static inline float lockVal(int type, float common) { return (type == 6 && ork()) ? sh->waaaghVal : (type == 0 && necron()) ? sh->dominionVal : common; }
// Dominion arrives through GrantResource like requisition and power.
static inline bool currency(int type) { return type == 0 || type == 1 || type == 5; }
static int (*fGetFaction)(void*, int, void*); static void* miGetFaction;
static void setResource(int slot, int type, float v) {
    void* rs = battleSys(mBattleRS);
    if (rs && fRsSet) fRsSet(rs, slot, type, 5 /*ResourceChangeReason.Cheat*/, v, miRsSet);
    else if (slot >= 0 && slot < MAXSLOT && G.res[slot]) fSetResRaw(G.res[slot], type, v, miSetResRaw);
    G.viewDirty = true;
}

// main thread (TimeScaleManager.Update): multiplayer guard, battle generation, speed, HUD, fog
static int oTsmGame, oGameMP, oGameGen, oTsArr;
static void (*oTsmUpdate)(void*, void*);
static void (*fSetCurTS)(void*, void*); static void* miSetCurTS;
static void (*fRsaUpdateAll)(void*, void*); static void* miRsaUpdateAll;
static void applyFog();
static float g_tsOrig[32]; static int g_tsN = -1; static float g_tsApplied = 1;
static void applySpeed(void* tsm) {
    void* arr = rp(tsm, oTsArr); if (!arr) return;
    int n = (int)rd<uint32_t>(arr, 0x18); if (n <= 0 || n > 32) return;
    if (g_tsN != n) { g_tsN = n; g_tsApplied = 1; for (int i = 0; i < n; i++) g_tsOrig[i] = rd<float>(arr, 0x20 + i * 4); }
    float want = (!G.mp && on(O_SPEED)) ? val(O_SPEED) : 1.0f;
    if (want < 0.1f || want > 10) want = 1;
    if (want == g_tsApplied) return;
    for (int i = 0; i < n; i++) wr<float>(arr, 0x20 + i * 4, g_tsOrig[i] * want);
    g_tsApplied = want; fSetCurTS(tsm, miSetCurTS);
}
static void* askGame(void* tsm) {             // once a second until the game has its Game object
    static uint32_t asked; static bool failed;
    uint32_t now = GetTickCount(); if (now - asked < 1000) return nullptr;
    asked = now;
    __try { return fTsmGetGame(tsm, miTsmGetGame); }
    __except (EXCEPTION_EXECUTE_HANDLER) { if (!failed) { failed = true; logf("get_Game: exception %08lx", GetExceptionCode()); } return nullptr; }
}
static void hTsmUpdate(void* self, void* mi) {
    seh("main", [&] {
        void* g = rp(self, oTsmGame);
        if (!g && fTsmGetGame) g = askGame(self);
        G.game = g;
        G.mp = g && rd<uint8_t>(g, oGameMP) != 0;
        if (g) { int64_t gen = rd<int64_t>(g, oGameGen); if (!G.genKnown || gen != G.gen) { if (G.genKnown) resetBattle(); G.gen = gen; G.genKnown = true; } }
        if (oTsArr && fSetCurTS) applySpeed(self);
        if (G.viewDirty && G.rsa && fRsaUpdateAll) { G.viewDirty = false; fRsaUpdateAll(G.rsa, miRsaUpdateAll); }
    });
    applyFog();
    oTsmUpdate(self, mi);
}

// ============================================================== income
static void (*oGrant)(void*, int, int, int, float, bool, int, int, void*);
static void hGrant(void* self, int slot, int type, int reason, float amount, bool b, int i, int rounding, void* mi) {
    if (active() && (currency(type) || type == 3 || type == 6) && reason != 4 /*Refund*/ && reason != 5 /*Cheat*/ && amount > 0) {
        float m = 1;
        if (slot == G.local) m = on(O_INCOME) ? val(O_INCOME) : 1;
        else if (isEnemy(slot) && currency(type)) m = on(O_AIINCOME) ? val(O_AIINCOME) : 1;
        amount *= m;
    }
    oGrant(self, slot, type, reason, amount, b, i, rounding, mi);
}
static float (*oRsaGet)(void*, int, int, void*);
static float hRsaGet(void* self, int slot, int type, void* mi) { G.rsa = self; return oRsaGet(self, slot, type, mi); }

// ============================================================== damage
static int oDmSlot;
static float (*oDmg)(void*, float, float, float, int, void*, void*, void*);
static float hDmg(void* self, float dmg, float a, float b, int flags, void* cause, void* outb, void* mi) {
    float r = oDmg(self, dmg, a, b, flags, cause, outb, mi);
    if (!active()) return r;
    int slot = rd<int>(self, oDmSlot);
    if (slot == G.local) { if (on(O_GOD)) return 0; if (on(O_DEF) && val(O_DEF) > 1) r /= val(O_DEF); }
    else if (isEnemy(slot)) { if (on(O_OHK)) return 1e7f; if (on(O_DMG)) r *= val(O_DMG); }
    return r;
}

// ============================================================== research
static int oRsSlot, oRsTime, oRsProg;
static void (*oResearch)(void*, float, void*);
static void hResearch(void* self, float amount, void* mi) {
    if (on(O_RESEARCH) && active() && rd<int>(self, oRsSlot) == G.local) {
        float t = rd<float>(self, oRsTime) - 0.0001f; wr<float>(self, oRsProg, t > 0 ? t : 0);
    }
    oResearch(self, amount, mi);
}

// ============================================================== production + upgrades (pools, every tick)
static int oProdPool, oPpSlot, oPpMat, oPpPre, oPpMul, oPpProg;
static int oUpgPool, oUpSlot, oUpTime, oUpProg;
static void tickProduction() {
    if (oProdPool) poolEach(rp(battleSys(mBattleProd), oProdPool), [](void* p) {
        if (rd<int>(p, oPpSlot) != G.local) return;
        int t = (int)((rd<float>(p, oPpPre) + rd<float>(p, oPpMat)) * rd<float>(p, oPpMul));
        if (rd<int>(p, oPpProg) < t) wr<int>(p, oPpProg, t);
    });
    if (oUpgPool) poolEach(rp(battleSys(mBattleUpg), oUpgPool), [](void* u) {
        if (rd<int>(u, oUpSlot) != G.local) return;
        float t = rd<float>(u, oUpTime);
        if (t > 0 && rd<float>(u, oUpProg) < t) wr<float>(u, oUpProg, t);
    });
}

// ============================================================== construction
static int oStructStates, oShSlot, oShPhase, oShRemain, oShAdd;
static void tickConstruction(void* ss) {
    poolEach(rp(ss, oStructStates), [](void* st) {
        if (rd<int>(st, oShSlot) != G.local || rd<int>(st, oShPhase) != 2 /*ConstructionSite*/) return;
        float rem = rd<float>(st, oShRemain);
        if (rem > 0 && rd<float>(st, oShAdd) < rem) wr<float>(st, oShAdd, rem + 1);
    });
}

// ============================================================== cooldowns
static int oStPool, oStSlot, oStCur, oStState;
static void tickStratagems() {
    void* sys = battleSys(mBattleStrat); if (!sys) return;
    poolEach(rp(sys, oStPool), [](void* st) {
        if (rd<int>(st, oStSlot) != G.local) return;
        if (rd<float>(st, oStCur) > 0) wr<float>(st, oStCur, 0.0f);
        if (rd<int>(st, oStState) == 2 /*Cooldown*/) wr<int>(st, oStState, 0 /*Ready*/);
    });
}
static int oAbState, oAbCur, oAbOwner, oAbCharges, oAbMax, oAbChargeCd;
static void abilityClear(void* st) {
    if (!on(O_NOCD) || !active() || entitySlot(rd<int>(st, oAbOwner)) != G.local) return;
    wr<float>(st, oAbCur, 0.0f); wr<float>(st, oAbChargeCd, 0.0f);
    int mx = rd<int>(st, oAbMax); if (mx > 0) wr<int>(st, oAbCharges, mx);
    if (rd<int>(st, oAbState) == 3 /*Cooldown*/) wr<int>(st, oAbState, 0 /*ReadyToExecute*/);
}
static void (*oEnterCd)(void*, void*); static void (*oRemoveCharge)(void*, void*); static void (*oReduceCd)(void*, float, void*);
static void hEnterCd(void* s, void* mi) { oEnterCd(s, mi); seh("ability", [&] { abilityClear(s); }); }
static void hRemoveCharge(void* s, void* mi) { oRemoveCharge(s, mi); seh("ability", [&] { abilityClear(s); }); }
static void hReduceCd(void* s, float f, void* mi) { oReduceCd(s, f, mi); seh("ability", [&] { abilityClear(s); }); }

// ============================================================== stratagems: use again while one still runs
// A stratagem can only be triggered from ReadyToExecute, and it stays Executing through its start delay and
// until every step of its sequence has run (Necron gravity: 4.5 s + 9.2 s). The cooldown that O_NOCD removes
// only begins after that. The game keeps one sequence object per stratagem and Execute() restarts it, so just
// reporting "ready" would cut the running use short. With O_NOCD instead:
//   - StratagemSystem.CanExecuteStratagem (simulation) and StratagemActor.State (what the HUD reads) say
//     "ready" while it runs,
//   - the next Execute() takes the running sequence out of the stratagem and gives it a fresh one; the agent
//     plans the detached sequence to its end, right after StratagemSystem.Plan.
// Only for stratagems whose sequence depends on nothing but its own target (a sequence stores its target
// positions when it starts): a single sequence, no step that selects units and no action that stores its
// result in the stratagem. The others stay blocked while they run, as before.
static bool g_stratAgain;                   // all names below were found
static int oStDelay, oStSeqs, oSqDone, oSqId, oSqIdent, oSqSlot, oSdMulti, oSdSeqs, oSpActs, oSpMulti, oActId, oActState;
static void* kStratSeq;
static void* (*fStData)(void*, void*); static void* miStData;
static void* (*fStSteps)(void*, int, void*); static void* miStSteps;
static void* (*fGetStrat)(void*, int, void*); static void* miGetStrat;
static void  (*fSeqCtor)(void*, void*); static void* miSeqCtor;
static void  (*fSeqSetup)(void*, int, void*, int, void*); static void* miSeqSetup;
static void  (*fSeqPlan)(void*, void*, int, void*); static void* miSeqPlan;
struct Detached { uintptr_t handle; void* seq; void* st; int index; float delayLeft, lastDelay; };
static std::vector<Detached> g_detached;    // simulation thread only
static volatile LONG g_detachedCount;
static const int MAX_DETACHED = 32;

static bool stratParallel(void* st) {       // may this stratagem run more than once at a time?
    void* d = fStData(st, miStData); if (!d || rd<uint8_t>(d, oSdMulti)) return false;
    void* seqs = rp(d, oSdSeqs); void* live = rp(st, oStSeqs);
    if (!seqs || rd<int>(seqs, 0x18) != 1 || !live || rd<int>(live, 0x18) != 1) return false;
    void* steps = rp(rp(seqs, 0x10), 0x20); if (!steps) return false;
    void* items = rp(steps, 0x10); int n = rd<int>(steps, 0x18); if (!items) return false;
    for (int i = 0; i < n; i++) {
        void* sp = rp(items, 0x20 + i * 8); if (!sp || rd<uint8_t>(sp, oSpMulti)) return false;
        void* acts = rp(sp, oSpActs); int m = acts ? (int)rd<uint32_t>(acts, 0x18) : 0;
        for (int j = 0; j < m; j++) {
            void* a = rp(acts, 0x20 + j * 8); if (!a) continue;
            const char* nm = IL.class_get_name(*(void**)a);
            if (!strncmp(nm, "QueryModelsInArea", 17) || !strncmp(nm, "SaveStratagemTargetInfo", 23)) return false;
        }
    }
    return true;
}
static bool stratRunsAgain(void* st) {      // a running stratagem of the local player that may be triggered again
    return st && rd<int>(st, oStSlot) == G.local && rd<int>(st, oStState) == 1 /*Executing*/
        && g_detachedCount < MAX_DETACHED && stratParallel(st);
}

static bool (*oCanExec)(void*, int, void*);
static bool canExecAsReady(void* self, int id, void* mi, void* st) {
    bool ok = false;
    __try { wr<int>(st, oStState, 0); ok = oCanExec(self, id, mi); }   // the check wants ReadyToExecute; cost and conditions still count
    __finally { wr<int>(st, oStState, 1); }
    return ok;
}
static bool hCanExec(void* self, int id, void* mi) {
    void* st = nullptr;
    if (g_stratAgain && on(O_NOCD) && active()) seh("stratagem check", [&] { void* s = fGetStrat(self, id, miGetStrat); if (stratRunsAgain(s)) st = s; });
    return st ? canExecAsReady(self, id, mi, st) : oCanExec(self, id, mi);
}
static void (*oActSync)(void*, void*);
static void hActSync(void* self, void* mi) {
    oActSync(self, mi);
    if (g_stratAgain && rd<int>(self, oActState) == 1 && on(O_NOCD) && active()) seh("stratagem view", [&] {
        void* sys = battleSys(mBattleStrat); if (!sys) return;
        if (stratRunsAgain(fGetStrat(sys, rd<int>(self, oActId), miGetStrat))) wr<int>(self, oActState, 0 /*ReadyToExecute*/);
    });
}
static void stratDetach(void* st) {         // right before Execute() restarts the sequence of a running stratagem
    if (!stratRunsAgain(st)) return;
    void* list = rp(st, oStSeqs); void* items = rp(list, 0x10); int n = rd<int>(list, 0x18);
    for (int i = 0; i < n; i++) {
        void* seq = rp(items, 0x20 + i * 8);
        if (!seq || rd<uint8_t>(seq, oSqDone)) continue;
        void* fresh = IL.object_new(kStratSeq); if (!fresh) return;
        fSeqCtor(fresh, miSeqCtor);
        fSeqSetup(fresh, rd<int>(seq, oSqId), rp(seq, oSqIdent), rd<int>(seq, oSqSlot), miSeqSetup);
        float delay = rd<float>(st, oStDelay);                           // start delay the running use still has
        g_detached.push_back({ IL.gchandle_new(seq, false), seq, st, i, delay, delay });   // the handle keeps it alive from here on
        g_detachedCount = (LONG)g_detached.size();
        IL.gc_wbarrier_set_field(items, (void**)((char*)items + 0x20 + i * 8), fresh);
    }
}
static void (*oStExec0)(void*, void*, bool, void*); static void (*oStExec1)(void*, void*, bool, void*);
static void hStExec0(void* self, void* target, bool b, void* mi) { if (g_stratAgain && on(O_NOCD) && active()) seh("stratagem again", [&] { stratDetach(self); }); oStExec0(self, target, b, mi); }
static void hStExec1(void* self, void* target, bool b, void* mi) { if (g_stratAgain && on(O_NOCD) && active()) seh("stratagem again", [&] { stratDetach(self); }); oStExec1(self, target, b, mi); }

static void stratDropDetached() { for (auto& d : g_detached) IL.gchandle_free(d.handle); g_detached.clear(); g_detachedCount = 0; }
static void stratPlanDetached() {
    for (size_t k = 0; k < g_detached.size();) {
        Detached& d = g_detached[k];
        float cur = rd<float>(d.st, oStDelay);
        if (d.delayLeft > 0) {                                          // counted down with the delay of the use that followed it
            if (d.lastDelay > cur) d.delayLeft -= d.lastDelay - cur;
            d.lastDelay = cur;
            if (d.delayLeft > 0 && cur > 0) { k++; continue; }
            d.delayLeft = 0;
        }
        fSeqPlan(d.seq, fStSteps(d.st, d.index, miStSteps), d.index, miSeqPlan);
        if (rd<uint8_t>(d.seq, oSqDone)) { IL.gchandle_free(d.handle); g_detached.erase(g_detached.begin() + k); g_detachedCount = (LONG)g_detached.size(); }
        else k++;
    }
}
static void (*oStratPlan)(void*, void*);
static void hStratPlan(void* self, void* mi) {
    if (g_stratDrop) { g_stratDrop = false; if (!g_detached.empty()) seh("stratagem drop", [] { stratDropDetached(); }); }
    oStratPlan(self, mi);
    if (!g_detached.empty() && !seh("stratagem plan", [] { stratPlanDetached(); })) seh("stratagem drop", [] { stratDropDetached(); });   // never retry a sequence that failed
}

// ============================================================== freeze enemies
// the game's own switches: AI update per slot, unit behaviour per entity, weapon disable counter
static void (*fAiDisable)(void*, int, void*); static void* miAiDisable;
static void (*fAiEnable)(void*, int, void*); static void* miAiEnable;
static M mBattleBS, mBattleCS;
static int oBsDict, oWPool, oWSrc, oWOwn, oWMan;
static void (*fBsDisable)(void*, int, void*); static void* miBsDisable;
static void (*fBsEnable)(void*, int, void*); static void* miBsEnable;
static void (*fWDisable)(void*, void*); static void* miWDisable;
static void (*fWEnable)(void*, void*); static void* miWEnable;
static uint32_t g_frozenSlots;                          // bit per slot
static std::unordered_set<int> g_frozenUnits;
static std::unordered_map<void*, int> g_frozenWeapons;  // weapon -> unit it belonged to when it was disabled
// Dictionary<int,T>: _entries @0x18 (entry: hash, next, key, pad, value = 24 bytes), _count @0x20
template<class F> static void dictIntEach(void* d, F f) {
    if (!d) return; void* e = rp(d, 0x18); int n = rd<int>(d, 0x20); if (!e) return;
    for (int i = 0; i < n; i++) { const char* p = (const char*)e + 0x20 + i * 24; if (*(const int*)(p + 4) < -1) continue; f(*(const int*)(p + 8)); }
}
static int weaponUnit(void* w) {                        // frozen unit this weapon belongs to, or -1
    const int offs[3] = { oWSrc, oWOwn, oWMan };
    for (int off : offs) { int id = rd<int>(w, off); if (g_frozenUnits.count(id)) return id; }
    return -1;
}
static bool weaponOf(void* w, int unit) { return rd<int>(w, oWSrc) == unit || rd<int>(w, oWOwn) == unit || rd<int>(w, oWMan) == unit; }
// units entering/leaving buildings, transports or deliveries are never frozen: the game's transit
// cleanup expects them to keep running (destroying a frozen vehicle in transit crashed the battle)
static M mBattleTransit;
static bool (*fIsTraversing)(void*, int, int*, void*); static void* miIsTraversing;
static bool (*fTryPuppet)(void*, int, int*, void*); static void* miTryPuppet;
static bool (*fIsWaiting)(void*, int, void*); static void* miIsWaiting;
static bool inTransit(void* ts, int eid) {
    if (!ts) return false; int id = -1;
    return fIsTraversing(ts, eid, &id, miIsTraversing) || fTryPuppet(ts, eid, &id, miTryPuppet) || fIsWaiting(ts, eid, miIsWaiting);
}
static void freezeForget() { g_frozenSlots = 0; g_frozenUnits.clear(); g_frozenWeapons.clear(); }   // new battle: objects are gone
static void tickFreeze() {
    bool want = on(O_FREEZE) && active();
    if (!want && !g_frozenSlots && g_frozenUnits.empty()) return;
    void* ai = battleSys(mBattleAI);
    void* bs = mBattleBS.ptr ? battleSys(mBattleBS) : nullptr;
    void* cs = mBattleCS.ptr ? battleSys(mBattleCS) : nullptr;
    void* wpool = cs ? rp(cs, oWPool) : nullptr;
    if (want) {
        for (int s = 0; s < MAXSLOT; s++) if (ai && G.res[s] && isEnemy(s) && !((g_frozenSlots >> s) & 1)) { fAiDisable(ai, s, miAiDisable); g_frozenSlots |= 1u << s; }
        void* ts = battleSys(mBattleTransit);
        if (bs) dictIntEach(rp(bs, oBsDict), [&](int eid) {
            bool frozen = g_frozenUnits.count(eid) != 0;
            if (frozen) { if (inTransit(ts, eid)) { fBsEnable(bs, eid, miBsEnable); g_frozenUnits.erase(eid); } }
            else if (isEnemy(entitySlot(eid)) && !inTransit(ts, eid)) { fBsDisable(bs, eid, miBsDisable); g_frozenUnits.insert(eid); }
        });
        poolEach(wpool, [&](void* w) {
            if (g_frozenWeapons.count(w)) return;
            int u = weaponUnit(w); if (u >= 0) { fWDisable(w, miWDisable); g_frozenWeapons[w] = u; }
        });
        return;
    }
    for (int s = 0; s < MAXSLOT; s++) if (ai && ((g_frozenSlots >> s) & 1)) fAiEnable(ai, s, miAiEnable);
    if (bs) dictIntEach(rp(bs, oBsDict), [&](int eid) { if (g_frozenUnits.count(eid)) fBsEnable(bs, eid, miBsEnable); });
    poolEach(wpool, [&](void* w) {                      // only weapons that still belong to the unit we froze
        auto it = g_frozenWeapons.find(w); if (it == g_frozenWeapons.end()) return;
        if (weaponOf(w, it->second)) fWEnable(w, miWEnable);
    });
    freezeForget();
}

// ============================================================== fog of war
static void (*oFog)(void*, bool, void*); static void* miFog;
static bool g_fogOurs; static int g_fogGameWants = 1, g_fogApplied = -1;
static void hFog(void* self, bool enable, void* mi) {
    if (!g_fogOurs) { g_fogGameWants = enable ? 1 : 0; if (on(O_REVEAL) && active()) enable = false; }
    oFog(self, enable, mi);
}
static void applyFog() {                     // main thread
    if (!oFog) return;
    if (!active() || GetTickCount() - G.lastTick > 3000) { g_fogApplied = -1; return; }   // no running battle: the game owns the fog
    int want = on(O_REVEAL) ? 0 : g_fogGameWants;
    if (g_fogApplied == -1 && want != 0) return;   // not touched in this battle
    if (want == g_fogApplied) return;
    g_fogApplied = want;                           // set first: a failing call is not retried every frame
    g_fogOurs = true; seh("fog", [&] { oFog(nullptr, want != 0, miFog); }); g_fogOurs = false;   // the game does not use 'this'
}
static bool (*oVis1)(void*, int, void*); static bool (*oVis2)(void*, int, bool*, void*);
static bool hVis1(void* s, int e, void* mi) { bool r = oVis1(s, e, mi); return (on(O_REVEAL) && active()) ? true : r; }
static bool hVis2(void* s, int e, bool* b, void* mi) { bool r = oVis2(s, e, b, mi); return (on(O_REVEAL) && active()) ? true : r; }

// ============================================================== capture speed
// ConquerSystem.PlanConquering -> g__Conquer(conquerable, owner, conqueror, amount): one step of
// capturing or neutralizing by the conquering slot. The passive decay does not pass through here.
static void (*oConquer)(void*, void*, int, int, float, void*, void*);
static void hConquer(void* self, void* cq, int owner, int conqueror, float amount, void* dc, void* mi) {
    if (on(O_CAPTURE) && conqueror == G.local && active()) amount *= val(O_CAPTURE);
    oConquer(self, cq, owner, conqueror, amount, dc, mi);
}
static void (*oCapture)(void*, int, float, void*);      // fallback when g__Conquer is not found
static void hCapture(void* self, int slot, float amount, void* mi) {
    if (on(O_CAPTURE) && slot == G.local && active()) amount *= val(O_CAPTURE);
    oCapture(self, slot, amount, mi);
}

// ============================================================== veterancy
// Every faction uses the same VeterancySystem; a unit's levels come from its own veterancy data.
// DetermineStartingVeterancyLevel(slot, unit identifier, level from the scenario, entity) is asked once for
// every unit that spawns. Its caller grants that level through GrantVeterancyAction -> VeterancyModel.SetToLevel,
// which caps it at the highest level of the unit and applies the buffs of all levels below. The slot is read
// from the game here: the first units of a battle spawn before the first simulation tick has set G.local.
static int (*oVetStart)(void*, int, void*, int, int, void*);
static int hVetStart(void* self, int slot, void* ident, int scenarioLevel, int entityId, void* mi) {
    int level = oVetStart(self, slot, ident, scenarioLevel, entityId, mi);
    if (!on(O_VET) || G.mp || !gameKnown()) return level;
    void* bps = battleSys(mBattleBPS);
    int local = bps ? fGetLocal(bps, miGetLocal) : -100;
    int want = (int)(val(O_VET) + 0.5f);
    return (local > 0 && slot == local && want > level) ? want : level;
}
// Units that are already on the map: twice a second the models of the VeterancySystem are walked and every unit
// of the local player below the wanted level is lifted with VeterancySystem.SetToLevel, the call that
// GrantVeterancyAction makes. Released models stay in the pool; their unit has no slot any more.
static M mBattleVet; static int oVetModels, oVmEntity, oVmLevel, oVmConfig, oVcLevels;
static void (*fVetSet)(void*, int, int, void*); static void* miVetSet;
static std::vector<int> g_vetLift;          // simulation thread only
static void tickVeterancy() {
    void* vs = battleSys(mBattleVet); if (!vs) return;
    int want = (int)(val(O_VETSET) + 0.5f);
    g_vetLift.clear();
    poolEach(rp(vs, oVetModels), [&](void* m) {
        void* cfg = rp(m, oVmConfig); void* levels = cfg ? rp(cfg, oVcLevels) : nullptr; if (!levels) return;
        int top = (int)rd<uint32_t>(levels, 0x18);                      // SetToLevel caps at the unit's highest level
        if (rd<int>(m, oVmLevel) >= (want < top ? want : top)) return;
        int id = rd<int>(m, oVmEntity);
        if (entitySlot(id) == G.local) g_vetLift.push_back(id);
    });
    for (int id : g_vetLift) fVetSet(vs, id, want, miVetSet);
}
// VeterancySystem.Update turns the damage a unit dealt since the last tick into experience:
// TryGetApplicableDamageForExperience(combat system, unit system, entity, out damage) x the unit's
// DamageToExperienceMultiplier. The level-up follows in the same update, one level per tick.
static bool (*oXpDamage)(void*, void*, int, float*, void*);
static bool hXpDamage(void* combat, void* units, int entityId, float* damage, void* mi) {
    bool found = oXpDamage(combat, units, entityId, damage, mi);
    if (found && on(O_XP) && active() && val(O_XP) > 0 && entitySlot(entityId) == G.local) *damage *= val(O_XP);
    return found;
}

// ============================================================== campaign map (crusade)
static void* g_crusade; static int oCgPlayers, oCpReq, oCpId, oCpType;
static void (*fCgUpdate)(void*, int, void*); static void* miCgUpdate;
static void* (*oCgGetPlayer)(void*, int, void*);
static bool  (*oCgTryGetPlayer)(void*, int, void**, void*);
static void  (*oCgUpdate)(void*, int, void*);
static void* hCgGetPlayer(void* s, int id, void* mi) { g_crusade = s; return oCgGetPlayer(s, id, mi); }
static bool  hCgTryGetPlayer(void* s, int id, void** p, void* mi) { g_crusade = s; return oCgTryGetPlayer(s, id, p, mi); }
static void  hCgUpdate(void* s, int id, void* mi) { g_crusade = s; oCgUpdate(s, id, mi); }
static void* crusadeHuman() {
    if (!g_crusade) return nullptr;
    void* found = nullptr;
    listEach(rp(g_crusade, oCgPlayers), [&](void* p) { if (!found && rd<int>(p, oCpType) == 1 /*Human*/) found = p; });
    return found;
}

// ============================================================== simulation tick
static void (*oAdvance)(void*, int, void*);
static void hAdvance(void* self, int arg, void* mi) {
    seh("tick", [&] {
        G.ticks++; G.lastTick = GetTickCount();
        void* bps = battleSys(mBattleBPS);
        if (bps) { G.local = fGetLocal(bps, miGetLocal); for (int s = 0; s < MAXSLOT; s++) if (G.res[s]) G.rel[s] = fGetRel(bps, G.local, s, miGetRel); }
        if (!active()) return;
        if (bps && fGetFaction && G.facSlot != G.local) { G.facSlot = G.local; G.faction = fGetFaction(bps, G.local, miGetFaction); }
        void* me = G.local < MAXSLOT ? G.res[G.local] : nullptr;
        while (sh->cmdRead != sh->cmdWrite) {
            SetResCmd c = sh->cmd[sh->cmdRead % 16]; sh->cmdRead++;
            setResource(G.local, lockType(c.type), lockVal(c.type, c.value));
        }
        if (me) {
            if (on(O_INFPOP)) { float lim = getLim(me, 2); if (lim > 0 && getRes(me, 2) < lim) setResource(G.local, 2, lim); }
            const int lk[3][2] = { {O_LOCKREQ, 0}, {O_LOCKPOW, 1}, {O_LOCKCP, 6} };
            for (auto& l : lk) if (on(l[0])) {
                int t = lockType(l[1]); float want = lockVal(l[1], val(l[0]));
                if (getRes(me, t) < want) setResource(G.local, t, want);
            }
        }
        if (on(O_AIEMPTY)) for (int s = 0; s < MAXSLOT; s++) if (G.res[s] && isEnemy(s))
            for (int t : { 0, 1, 5 }) if (getRes(G.res[s], t) > 0) setResource(s, t, 0);
    });
    if (active()) {
        if (on(O_BUILD) && oStructStates) seh("build", [&] { tickConstruction(self); });
        if (on(O_PROD)) seh("prod", [] { tickProduction(); });
        if (on(O_NOCD) && oStPool) seh("stratagem", [] { tickStratagems(); });
        if (on(O_VETSET) && oVetModels && (G.ticks & 7) == 0) seh("veterancy", [] { tickVeterancy(); });
    }
    if (fAiDisable) seh("freeze", [] { tickFreeze(); });
    oAdvance(self, arg, mi);
}

// ============================================================== setup
static void setup() {
    loadImages();
    // ---- required base
    void* kRes = klass(BL, "KingArt.BattleLib.Resources.BattleSlotResources");
    oResSlot = field(kRes, "<BattleSlotId>k__BackingField");
    M m = method(kRes, "GetResource", 1); miGetRes = m.mi; hook(m.ptr, (void*)hGetRes, &oGetRes);
    m = method(kRes, "GetResourceLimit", 1); fGetLim = (decltype(fGetLim))m.ptr; miGetLim = m.mi;
    m = method(kRes, "SetResource", 2); fSetResRaw = (decltype(fSetResRaw))m.ptr; miSetResRaw = m.mi;

    void* kBattle = klass(BL, "KingArt.BattleLib.Battle");
    mBattleBPS = method(kBattle, "get_BattleParticipantSystem", 0);
    mBattleRS = method(kBattle, "get_ResourceSystem", 0);
    void* kBPS = klass(BL, "KingArt.BattleLib.Factions.BattleParticipantSystem");
    m = method(kBPS, "get_LocalBattleSlotId", 0); fGetLocal = (decltype(fGetLocal))m.ptr; miGetLocal = m.mi;
    m = method(kBPS, "GetRelationship", 2); fGetRel = (decltype(fGetRel))m.ptr; miGetRel = m.mi;
    m = method(kBPS, "TryGetAffiliatedByEntityId", 2); fTryAff = (decltype(fTryAff))m.ptr; miTryAff = m.mi;
    oAffSlot = field(klass(BL, "KingArt.BattleLib.Factions.Affiliated"), "<BattleSlotId>k__BackingField");

    void* kTSM = klass(AC, "KingArt.TimeScale.TimeScaleManager");
    oTsmGame = field(kTSM, "_game");
    void* kGame = klass("KingArt.GameLib.Public.dll", "KingArt.GameLib.Game");
    oGameMP = field(kGame, "_isMultiplayerGame"); oGameGen = field(kGame, "<BattleGeneration>k__BackingField");

    void* kSS = klass(AC, "Assets.Code.Gameplay.Structures.StructureSystem");
    // ---- optional features
    feature(0, "game lookup", [&] {  // without it the multiplayer guard and the reset between battles wait for the game to fill _game
        M g = method(kTSM, "get_Game", 0);
        fTsmGetGame = (decltype(fTsmGetGame))g.ptr; miTsmGetGame = g.mi;
    });
    feature(BIT(O_LOCKREQ) | BIT(O_LOCKPOW) | BIT(O_LOCKCP) | BIT(O_AIEMPTY) | BIT(O_INCOME) | BIT(O_AIINCOME), "resources", [&] {
        void* kRS = klass(BL, "KingArt.BattleLib.Resources.ResourceSystem");
        M s = method(kRS, "SetResource", 4); M g = method(kRS, "GrantResource", 7);
        void* kRSA = klass(BL, "KingArt.BattleLib.Actors.ResourceSystemActor");
        M u = method(kRSA, "UpdateAll", 0); M r = method(kRSA, "GetResource", 2);
        hook(g.ptr, (void*)hGrant, &oGrant); hook(r.ptr, (void*)hRsaGet, &oRsaGet);
        fRsSet = (decltype(fRsSet))s.ptr; miRsSet = s.mi; fRsaUpdateAll = (decltype(fRsaUpdateAll))u.ptr; miRsaUpdateAll = u.mi;
    });
    feature(0, "faction", [&] {      // without it the lock options hold requisition and command points for every faction
        M f = method(kBPS, "GetFaction", 1);
        fGetFaction = (decltype(fGetFaction))f.ptr; miGetFaction = f.mi;
    });
    feature(BIT(O_SPEED), "speed", [&] {
        int a = field(kTSM, "_possibleTimeScale"); M s = method(kTSM, "SetCurrentTimeScale", 0);
        oTsArr = a; fSetCurTS = (decltype(fSetCurTS))s.ptr; miSetCurTS = s.mi;
    });
    feature(BIT(O_GOD) | BIT(O_OHK) | BIT(O_DMG) | BIT(O_DEF), "damage", [&] {
        void* k = klass(BL, "KingArt.BattleLib.Combat.DamageModel");
        oDmSlot = field(k, "BattleSlotId"); M d = method(k, "ApplyDamageMultipliers", 6);
        hook(d.ptr, (void*)hDmg, &oDmg);
    });
    feature(BIT(O_RESEARCH), "research", [&] {
        void* k = klass(BL, "KingArt.BattleLib.Research.ResearchProgressModel");
        oRsSlot = field(k, "<BattleSlotId>k__BackingField"); oRsTime = field(k, "<ResearchTime>k__BackingField"); oRsProg = field(k, "<Progress>k__BackingField");
        hook(method(k, "IncreaseResearchProgress", 1).ptr, (void*)hResearch, &oResearch);
    });
    feature(BIT(O_PROD), "production", [&] {
        mBattleProd = method(kBattle, "get_ProductionSystem", 0);
        oProdPool = field(klass(BL, "KingArt.BattleLib.Production.ProductionSystem"), "_productionProgress");
        void* k = klass(BL, "KingArt.BattleLib.Production.ProductionProgressModel");
        oPpSlot = field(k, "<BattleSlotId>k__BackingField"); oPpMat = field(k, "<MatureProductionTime>k__BackingField");
        oPpPre = field(k, "<PrematureProductionTime>k__BackingField"); oPpMul = field(k, "<ProductionTimeMultiplier>k__BackingField");
        oPpProg = field(k, "<ProductionProgress>k__BackingField");
    });
    feature(0, "upgrades", [&] {       // part of instant recruit & upgrades; production alone still works
        mBattleUpg = method(kBattle, "get_UpgradeSystem", 0);
        int pool = field(klass(BL, "KingArt.BattleLib.Upgrades.UpgradeSystem"), "_upgradeProgress");
        void* k = klass(BL, "KingArt.BattleLib.Upgrades.UpgradeProgressModel");
        oUpSlot = field(k, "<BattleSlotId>k__BackingField"); oUpTime = field(k, "<UpgradeTime>k__BackingField"); oUpProg = field(k, "<Progress>k__BackingField");
        oUpgPool = pool;
    });
    feature(BIT(O_BUILD), "construction", [&] {
        void* kSim = klass(AC, "Assets.Code.Gameplay.Structures.StructureSimState");
        void* kSh = klass(AC, "Assets.Code.Gameplay.Structures.StructureSharedState");
        int states = field(kSS, "_structureStates"), shared = field(kSim, "SharedState");
        auto shf = [&](const char* n) { return shared + field(kSh, n) - 0x10; };   // value type embedded in the object
        oShSlot = shf("BattleSlotId"); oShPhase = shf("CurrentPhase"); oShRemain = shf("RemainingPointsUntilNextPhase"); oShAdd = shf("PointsToAddNextTick");
        oStructStates = states;
    });
    feature(BIT(O_NOCD), "cooldowns", [&] {
        void* kSt = klass(BL, "KingArt.BattleLib.Stratagem.Stratagem");
        oStSlot = field(kSt, "<BattleSlotId>k__BackingField"); oStCur = field(kSt, "<CurrentCooldown>k__BackingField"); oStState = field(kSt, "<State>k__BackingField");
        mBattleStrat = method(kBattle, "get_StratagemSystem", 0);
        int pool = field(klass(BL, "KingArt.BattleLib.Stratagem.StratagemSystem"), "_stratagems");
        void* kAb = klass(BL, "KingArt.BattleLib.Abilities.AbstractAbilityState");
        oAbState = field(kAb, "State"); oAbCur = field(kAb, "CurrentCooldown"); oAbOwner = field(kAb, "OwnerEntityId");
        oAbCharges = field(kAb, "CurrentCharges"); oAbMax = field(kAb, "MaxCharges"); oAbChargeCd = field(kAb, "CurrentChargesRefillCooldown");
        hook(method(kAb, "EnterCooldown", 0).ptr, (void*)hEnterCd, &oEnterCd);
        try { hook(method(kAb, "ReduceCooldown", 1).ptr, (void*)hReduceCd, &oReduceCd); } catch (Fail& e) { logf("%s", e.msg); }
        try { hook(method(kAb, "RemoveCharge", 0).ptr, (void*)hRemoveCharge, &oRemoveCharge); } catch (Fail& e) { logf("%s", e.msg); }
        oStPool = pool;
    });
    feature(0, "stratagems again", [&] {    // part of no cooldowns; without it a stratagem stays blocked while it runs
        if (!oStPool) fail("needs", "cooldowns");
        if (!IL.object_new || !IL.gchandle_new || !IL.gchandle_free || !IL.gc_wbarrier_set_field) fail("il2cpp export not found", "object_new / gchandle / gc_wbarrier");
        void* kSt = klass(BL, "KingArt.BattleLib.Stratagem.Stratagem");
        void* kSys = klass(BL, "KingArt.BattleLib.Stratagem.StratagemSystem");
        void* kSq = klass(BL, "KingArt.BattleLib.Stratagem.StratagemSequence");
        void* kD = klass(BL, "KingArt.BattleLib.Data.StratagemSimulationData");
        void* kSp = klass(BL, "KingArt.BattleLib.Data.StratagemStepSimulationData");
        void* kAct = klass(BL, "KingArt.BattleLib.Actors.Stratagem.StratagemActor");
        int delay = field(kSt, "<CurrentDelay>k__BackingField"), seqs = field(kSt, "Sequences");
        int done = field(kSq, "_isDone"), sid = field(kSq, "<StratagemId>k__BackingField"), ident = field(kSq, "<Identifier>k__BackingField"), slot = field(kSq, "<BattleSlotId>k__BackingField");
        int multi = field(kD, "MultiSequenceExecution"), dseqs = field(kD, "Sequences"), acts = field(kSp, "Actions"), smulti = field(kSp, "MultiTargetSelectionIfPossible");
        int aid = field(kAct, "StratagemId"), astate = field(kAct, "<State>k__BackingField");
        M data = method(kSt, "get_Data", 0), steps = method(kSt, "GetSteps", 1), get = method(kSys, "GetStratagem", 1);
        M ctor = method(kSq, ".ctor", 0), setup = method(kSq, "Setup", 3), plan = method(kSq, "Plan", 2);
        M can = method(kSys, "CanExecuteStratagem", 1), sysPlan = method(kSys, "Plan", 0), sync = method(kAct, "SyncWithSimulation", 0);
        M ex[2]; if (methodsNamed(kSt, "Execute", 2, ex, 2) != 2) fail("method not found", "Stratagem.Execute (two overloads)");
        oStDelay = delay; oStSeqs = seqs; oSqDone = done; oSqId = sid; oSqIdent = ident; oSqSlot = slot;
        oSdMulti = multi; oSdSeqs = dseqs; oSpActs = acts; oSpMulti = smulti; oActId = aid; oActState = astate; kStratSeq = kSq;
        fStData = (decltype(fStData))data.ptr; miStData = data.mi; fStSteps = (decltype(fStSteps))steps.ptr; miStSteps = steps.mi;
        fGetStrat = (decltype(fGetStrat))get.ptr; miGetStrat = get.mi; fSeqCtor = (decltype(fSeqCtor))ctor.ptr; miSeqCtor = ctor.mi;
        fSeqSetup = (decltype(fSeqSetup))setup.ptr; miSeqSetup = setup.mi; fSeqPlan = (decltype(fSeqPlan))plan.ptr; miSeqPlan = plan.mi;
        hook(can.ptr, (void*)hCanExec, &oCanExec); hook(sync.ptr, (void*)hActSync, &oActSync); hook(sysPlan.ptr, (void*)hStratPlan, &oStratPlan);
        hook(ex[0].ptr, (void*)hStExec0, &oStExec0); hook(ex[1].ptr, (void*)hStExec1, &oStExec1);
        g_stratAgain = true;                // the hooks pass everything through until all five are in place
    });
    feature(BIT(O_FREEZE), "freeze", [&] {
        void* kAI = klass(BL, "KingArt.BattleLib.AI.AISystem");
        M a = method(kBattle, "get_AiSystem", 0), d = method(kAI, "DisableUpdate", 1), e = method(kAI, "EnableUpdate", 1);
        void* kBS = klass(BL, "KingArt.BattleLib.Public.Control.BehaviourSystem");
        void* kCS = klass(BL, "KingArt.BattleLib.Combat.CombatSystem");
        void* kW = klass(BL, "KingArt.BattleLib.Combat.WeaponModel");
        M bs = method(kBattle, "get_BehaviourSystem", 0), cs = method(kBattle, "get_CombatSystem", 0);
        M bd = method(kBS, "Disable", 1), be = method(kBS, "Enable", 1), wd = method(kW, "DisableWeapon", 0), we = method(kW, "EnableWeapon", 0);
        oBsDict = field(kBS, "_byEntityId"); oWPool = field(kCS, "_weaponModels");
        oWSrc = field(kW, "_sourceUnitEntityId"); oWOwn = field(kW, "_ownerEntityId"); oWMan = field(kW, "_managingEntityId");
        mBattleBS = bs; mBattleCS = cs;
        void* kTS = klass(AC, "Assets.Code.Gameplay.StructureTransit.StructureTransitSystem");
        M ti = method(kTS, "IsTraversingUnit", 2), tp = method(kTS, "TryGetPuppetId", 2), tw = method(kTS, "IsUnitWaiting", 1);
        fIsTraversing = (decltype(fIsTraversing))ti.ptr; miIsTraversing = ti.mi; fTryPuppet = (decltype(fTryPuppet))tp.ptr; miTryPuppet = tp.mi;
        fIsWaiting = (decltype(fIsWaiting))tw.ptr; miIsWaiting = tw.mi;
        mBattleTransit = method(kBattle, "get_StructureTransitSystem", 0);
        fBsDisable = (decltype(fBsDisable))bd.ptr; miBsDisable = bd.mi; fBsEnable = (decltype(fBsEnable))be.ptr; miBsEnable = be.mi;
        fWDisable = (decltype(fWDisable))wd.ptr; miWDisable = wd.mi; fWEnable = (decltype(fWEnable))we.ptr; miWEnable = we.mi;
        mBattleAI = a; fAiDisable = (decltype(fAiDisable))d.ptr; miAiDisable = d.mi; fAiEnable = (decltype(fAiEnable))e.ptr; miAiEnable = e.mi;
    });
    feature(BIT(O_REVEAL), "reveal", [&] {
        void* kVS = klass(EN, "Assets.Code.Vision.VisionService");
        void* kES = klass(EN, "Assets.Code.Entities.EntityService");
        M t = method(kVS, "ToggleFogOfWar", 1), v1 = method(kES, "IsVisibleInFogOfWar", 1), v2 = method(kES, "IsVisibleInFogOfWar", 2);
        miFog = t.mi;
        hook(t.ptr, (void*)hFog, &oFog); hook(v1.ptr, (void*)hVis1, &oVis1); hook(v2.ptr, (void*)hVis2, &oVis2);
    });
    feature(BIT(O_CAPTURE), "capture", [&] {
        try {
            M c = methodPrefix(klass(BL, "KingArt.BattleLib.Conquer.ConquerSystem"), "<PlanConquering>g__Conquer|", 5);
            hook(c.ptr, (void*)hConquer, &oConquer);
        } catch (Fail& e) {
            logf("%s (capture: neutralizing not faster)", e.msg);
            M c = method(klass(BL, "KingArt.BattleLib.Conquer.Conquerable"), "IncreaseProgress", 2);
            hook(c.ptr, (void*)hCapture, &oCapture);
        }
    });
    feature(BIT(O_VET), "veterancy level", [&] {
        M d = method(klass(BL, "KingArt.BattleLib.Public.Veterancy.VeterancySystem"), "DetermineStartingVeterancyLevel", 4);
        hook(d.ptr, (void*)hVetStart, &oVetStart);
    });
    feature(BIT(O_VETSET), "veterancy of units", [&] {
        void* kVS = klass(BL, "KingArt.BattleLib.Public.Veterancy.VeterancySystem");
        void* kVM = klass(BL, "KingArt.BattleLib.Public.Veterancy.VeterancyModel");
        M get = method(kBattle, "get_VeterancySystem", 0), set = method(kVS, "SetToLevel", 2);
        int models = field(kVS, "_models"), entity = field(kVM, "EntityId"), level = field(kVM, "CurrentLevel"), config = field(kVM, "Config");
        int levels = field(klass(BL, "KingArt.BattleLib.Data.VeterancySimulationData"), "RequiredExperiencePerLevel");
        mBattleVet = get; fVetSet = (decltype(fVetSet))set.ptr; miVetSet = set.mi;
        oVmEntity = entity; oVmLevel = level; oVmConfig = config; oVcLevels = levels; oVetModels = models;
    });
    feature(BIT(O_XP), "unit xp", [&] {
        M d = method(klass(BL, "KingArt.BattleLib.Public.Veterancy.VeterancySystem"), "TryGetApplicableDamageForExperience", 4);
        hook(d.ptr, (void*)hXpDamage, &oXpDamage);
    });
    feature(0, "campaign", [&] {
        void* kCG = klass(CR, "Assets.Code.Crusades.Model.CrusadeGame");
        void* kCP = klass(CR, "Assets.Code.Crusades.Model.CrusadesPlayer");
        oCgPlayers = field(kCG, "_players"); oCpReq = field(kCP, "<Requisition>k__BackingField");
        oCpId = field(kCP, "<PlayerId>k__BackingField"); oCpType = field(kCP, "<PlayerType>k__BackingField");
        M u = method(kCG, "UpdateRequisitionRelatedInfo", 1), g = method(kCG, "GetPlayer", 1), t = method(kCG, "TryGetPlayer", 2);
        fCgUpdate = (decltype(fCgUpdate))u.ptr; miCgUpdate = u.mi;
        hook(g.ptr, (void*)hCgGetPlayer, &oCgGetPlayer); hook(t.ptr, (void*)hCgTryGetPlayer, &oCgTryGetPlayer); hook(u.ptr, (void*)hCgUpdate, &oCgUpdate);
    });

    hook(method(kTSM, "Update", 0).ptr, (void*)hTsmUpdate, &oTsmUpdate);
    hook(method(kSS, "AdvanceState", 1).ptr, (void*)hAdvance, &oAdvance);
}

// ============================================================== worker: link to the EXE, status, campaign map
static void status() {
    uint32_t now = GetTickCount();
    sh->mp = G.mp; sh->local = G.local; sh->ticks = G.ticks; sh->faction = G.faction;
    void* me = (G.local >= 0 && G.local < MAXSLOT) ? G.res[G.local] : nullptr;
    sh->battle = me && active() && now - G.lastTick < 3000;
    if (me) seh("status", [&] {
        sh->req = getRes(me, 0); sh->pow = getRes(me, 1); sh->cp = getRes(me, 6); sh->waaagh = getRes(me, 3); sh->dominion = getRes(me, 5);
        sh->popLim = getLim(me, 2); sh->pop = sh->popLim - getRes(me, 2);
    });
    int creq = -1;
    seh("crusade", [&] {
        void* p = crusadeHuman(); if (!p) return;
        creq = rd<int>(p, oCpReq);
        int lock = sh->campaignLock;
        if (g_linked && lock >= 0 && creq < lock) { wr<int>(p, oCpReq, lock); fCgUpdate(g_crusade, rd<int>(p, oCpId), miCgUpdate); creq = lock; }
    });
    sh->campaignReq = creq;
}

static DWORD WINAPI worker(LPVOID) {
    HMODULE ga;
    while (!(ga = GetModuleHandleW(L"GameAssembly.dll"))) Sleep(500);
#define RES(n) IL.n = (decltype(IL.n))GetProcAddress(ga, "il2cpp_" #n)
    RES(domain_get); RES(thread_attach); RES(domain_get_assemblies); RES(assembly_get_image); RES(image_get_name);
    RES(class_from_name); RES(class_get_method_from_name); RES(class_get_field_from_name); RES(field_get_offset);
    RES(class_get_nested_types); RES(class_get_name); RES(class_get_methods); RES(method_get_name); RES(method_get_param_count);
    RES(object_new); RES(gchandle_new); RES(gchandle_free); RES(gc_wbarrier_set_field);
    if (!IL.domain_get || !IL.class_from_name) { logf("IL2CPP API not found"); return 0; }
    while (!IL.domain_get()) Sleep(500);
    for (;;) {                                // assemblies may still be loading right after game start
        try { MH_Initialize(); setup(); break; }
        catch (Fail& e) { logf("%s", e.msg); MH_RemoveHook(MH_ALL_HOOKS); MH_Uninitialize(); Sleep(2000); }
    }
    sh->missing = g_missingBuild;
    MH_EnableHook(MH_ALL_HOOKS);
    sh->ready = 1;
    while (!sh->unload) {
        g_linked = GetTickCount() - sh->exeBeat < 3000;
        status();
        sh->dllBeat = GetTickCount();
        Sleep(200);
    }
    // unload: switch everything off and let the game threads restore speed, fog and frozen units
    g_linked = false;
    Sleep(1500);
    MH_DisableHook(MH_ALL_HOOKS);
    Sleep(500);                                   // calls already inside a trampoline finish
    seh("stratagem drop", [] { stratDropDetached(); });   // detached sequences end here; the game frees them
    MH_Uninitialize();
    sh->magic = 0; sh->ready = 0;
    UnmapViewOfFile(sh); CloseHandle(g_map);
    FreeLibraryAndExitThread(g_self, 0);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    g_self = inst;
    wchar_t name[64]; swprintf_s(name, SHM_NAME_FMT, GetCurrentProcessId());
    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), name);
    if (!map) return FALSE;
    g_map = map;
    bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
    sh = (Shared*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared));
    if (!sh) return FALSE;
    if (existed && sh->magic == SHM_MAGIC) return FALSE;      // an agent is already running in this game
    memset(sh, 0, sizeof *sh);
    sh->campaignLock = -1; sh->campaignReq = -1; sh->faction = -1;
    sh->version = SHM_VERSION; sh->magic = SHM_MAGIC;
    CloseHandle(CreateThread(nullptr, 0, worker, nullptr, 0, nullptr));
    return TRUE;                                               // the mapping handle stays open for the game's lifetime
}
