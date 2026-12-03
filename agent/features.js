// ---- Dawn of War IV trainer: game features (loaded after core.js) ----
// All game access is resolved by class/method/field NAME through the IL2CPP API,
// so most game patches keep working. A feature whose names are gone is reported
// as unavailable instead of breaking the whole trainer.
const BL = 'KingArt.BattleLib.Public.dll', AC = 'Assembly-CSharp.dll', CR = 'Dow4.Crusades.Code.dll';

const S = { local: -100, rel: {}, res: {}, bps: null, rs: null, rsa: null, game: null, mp: false, gen: null,
            prods: new Set(), upgrades: new Set(), ticks: 0, lastTick: 0, viewDirty: false, log: [], missing: {} };
const C = { god: false, ohk: false, dmgMult: 1, defMult: 1,
            incomeMult: 1, aiIncomeMult: 1, aiEmpty: false,
            lockReq: null, lockPow: null, lockCp: null,          // keep resource at least at this value
            instantBuild: false, instantProd: false, instantResearch: false, infPop: false, speed: 1, noCooldown: false };
const Q = [];                                   // one-shot actions, run on the simulation thread

function log(m){ S.log.push(m); if (S.log.length > 50) S.log.shift(); }
function safe(name, f){ try { return f(); } catch (e) { log(name + ': ' + e.message); } }
function feature(names, f){ try { f(); } catch (e) { for (const n of names.split(',')) S.missing[n] = e.message; } }
const active  = () => !S.mp && S.local > 0;
const isEnemy = slot => ((S.rel[slot] | 0) & 8) !== 0;          // RelationshipFlags.MayConquer
const f32 = new Float32Array(1), u32 = new Uint32Array(f32.buffer);
const bits2f = p => { u32[0] = p.and(0xffffffff).toUInt32(); return f32[0]; };
const f2bits = f => { f32[0] = f; return ptr(u32[0]); };

function resetBattle(){ S.res = {}; S.rel = {}; S.bps = null; S.rs = null; S.rsa = null; S.local = -100; S.prods.clear(); S.upgrades.clear(); Q.length = 0; }

// ---------------------------------------------------------------- base (required)
const kRes = klass(BL, 'KingArt.BattleLib.Resources.BattleSlotResources');
const oResSlot = field(kRes, '<BattleSlotId>k__BackingField');
const mGetRes = method(kRes, 'GetResource', 1);
const setResRaw = fn(method(kRes, 'SetResource', 2), 'void', ['pointer', 'int', 'float']);
const getLim = fn(method(kRes, 'GetResourceLimit', 1), 'float', ['pointer', 'int']);
const origGetRes = new NativeFunction(mGetRes.ptr, 'float', ['pointer', 'int', 'pointer']);
const getRes = (p, t) => origGetRes(p, t, mGetRes.mi);
Interceptor.replace(mGetRes.ptr, new NativeCallback(function (self, type, mi) {
  const slot = self.add(oResSlot).readS32();
  S.res[slot] = self;
  // Population balance is the FREE capacity (limit - used): report it as completely free
  if (type === 2 && C.infPop && slot === S.local && active()) return getLim(self, 2);
  return origGetRes(self, type, mi);
}, 'float', ['pointer', 'int', 'pointer']));

const kBPS = klass(BL, 'KingArt.BattleLib.Factions.BattleParticipantSystem');
const getLocal = fn(method(kBPS, 'get_LocalBattleSlotId', 0), 'int', ['pointer']);
const getRel = fn(method(kBPS, 'GetRelationship', 2), 'int', ['pointer', 'int', 'int']);
Interceptor.attach(method(kBPS, 'HasRelationshipFlag', 3).ptr, { onEnter(a){ S.bps = a[0]; } });

// TimeScaleManager.Update runs every frame on the main thread: multiplayer guard, speed, HUD refresh
const kTSM = klass(AC, 'KingArt.TimeScale.TimeScaleManager');
const oTsmGame = field(kTSM, '_game');
const kGame = klass('KingArt.GameLib.Public.dll', 'KingArt.GameLib.Game');
const oGameMP = field(kGame, '_isMultiplayerGame'), oGameGen = field(kGame, '<BattleGeneration>k__BackingField');
let applySpeed = null, refreshView = null;
Interceptor.attach(method(kTSM, 'Update', 0).ptr, { onEnter(a){
  const g = a[0].add(oTsmGame).readPointer();
  S.game = g;
  S.mp = !g.isNull() && g.add(oGameMP).readU8() !== 0;
  if (!g.isNull()) { const gen = g.add(oGameGen).readS64().toString(); if (gen !== S.gen) { if (S.gen !== null) resetBattle(); S.gen = gen; } }
  if (applySpeed) safe('speed', () => applySpeed(a[0]));
  if (refreshView) safe('view', refreshView);
}});

// ---------------------------------------------------------------- resources
let setResource = (slot, type, value) => { if (S.res[slot]) setResRaw(S.res[slot], type, value); };
feature('lockReq,lockPow,lockCp,aiEmpty,incomeMult,aiIncomeMult', () => {
  const kRS = klass(BL, 'KingArt.BattleLib.Resources.ResourceSystem');
  const rsSet = fn(method(kRS, 'SetResource', 4), 'void', ['pointer', 'int', 'int', 'int', 'float']);
  Interceptor.attach(method(kRS, 'GetResource', 2).ptr, { onEnter(a){ S.rs = a[0]; } });
  Interceptor.attach(method(kRS, 'GrantResource', 7).ptr, { onEnter(a){          // every income goes through here
    S.rs = a[0];
    const slot = a[1].toInt32(), type = a[2].toInt32(), reason = a[3].toInt32();
    if (!active() || (type !== 0 && type !== 1 && type !== 6) || reason === 4 /*Refund*/ || reason === 5 /*Cheat*/) return;
    let m = 1;
    if (slot === S.local) m = C.incomeMult;
    else if (isEnemy(slot) && type !== 6) m = C.aiIncomeMult;
    if (m !== 1) { const v = bits2f(a[4]); if (v > 0) a[4] = f2bits(v * m); }
  }});
  // view side (HUD) copy
  const kRSA = klass(BL, 'KingArt.BattleLib.Actors.ResourceSystemActor');
  const rsaUpdateAll = fn(method(kRSA, 'UpdateAll', 0), 'void', ['pointer']);
  Interceptor.attach(method(kRSA, 'GetResource', 2).ptr, { onEnter(a){ S.rsa = a[0]; } });
  refreshView = () => { if (S.viewDirty && S.rsa) { S.viewDirty = false; rsaUpdateAll(S.rsa); } };
  setResource = (slot, type, value) => {
    if (S.rs) rsSet(S.rs, slot, type, 5 /*ResourceChangeReason.Cheat*/, value);
    else if (S.res[slot]) setResRaw(S.res[slot], type, value);
    S.viewDirty = true;
  };
});

// ---------------------------------------------------------------- game speed
feature('speed', () => {
  const oArr = field(kTSM, '_possibleTimeScale');
  const setCurTS = fn(method(kTSM, 'SetCurrentTimeScale', 0), 'void', ['pointer']);
  let orig = null, applied = 1;
  applySpeed = tsm => {
    const arr = tsm.add(oArr).readPointer(); if (arr.isNull()) return;
    const n = arr.add(0x18).readU32();
    if (orig === null || orig.length !== n) { orig = []; applied = 1; for (let i = 0; i < n; i++) orig.push(arr.add(0x20 + i * 4).readFloat()); }
    const want = S.mp ? 1 : C.speed;
    if (want === applied) return;
    for (let i = 0; i < n; i++) arr.add(0x20 + i * 4).writeFloat(orig[i] * want);
    applied = want; setCurTS(tsm);
  };
});

// ---------------------------------------------------------------- damage
feature('god,ohk,dmgMult,defMult', () => {
  const kDM = klass(BL, 'KingArt.BattleLib.Combat.DamageModel');
  const oSlot = field(kDM, 'BattleSlotId');
  const m = method(kDM, 'ApplyDamageMultipliers', 6);
  const sig = ['pointer', 'float', 'float', 'float', 'int', 'pointer', 'pointer', 'pointer'];
  const orig = new NativeFunction(m.ptr, 'float', sig);
  Interceptor.replace(m.ptr, new NativeCallback(function (self, dmg, a, b, flags, cause, outb, mi) {
    let r = orig(self, dmg, a, b, flags, cause, outb, mi);
    if (!active()) return r;
    const slot = self.add(oSlot).readS32();
    if (slot === S.local) { if (C.god) return 0; if (C.defMult > 1) r /= C.defMult; }
    else if (isEnemy(slot)) { if (C.ohk) return 1e7; r *= C.dmgMult; }
    return r;
  }, 'float', sig));
});

// ---------------------------------------------------------------- research
feature('instantResearch', () => {
  const k = klass(BL, 'KingArt.BattleLib.Research.ResearchProgressModel');
  const oSlot = field(k, '<BattleSlotId>k__BackingField'), oTime = field(k, '<ResearchTime>k__BackingField'), oProg = field(k, '<Progress>k__BackingField');
  Interceptor.attach(method(k, 'IncreaseResearchProgress', 1).ptr, { onEnter(a){
    if (C.instantResearch && active() && a[0].add(oSlot).readS32() === S.local)
      a[0].add(oProg).writeFloat(Math.max(0, a[0].add(oTime).readFloat() - 0.0001));
  }});
});

// ---------------------------------------------------------------- production (recruit, upgrades)
let tickProduction = null;
feature('instantProd', () => {
  const k = klass(BL, 'KingArt.BattleLib.Production.ProductionProgressModel');
  const oSlot = field(k, '<BattleSlotId>k__BackingField'), oMat = field(k, '<MatureProductionTime>k__BackingField'),
        oPre = field(k, '<PrematureProductionTime>k__BackingField'), oMul = field(k, '<ProductionTimeMultiplier>k__BackingField'),
        oProg = field(k, '<ProductionProgress>k__BackingField');
  Interceptor.attach(method(k, 'Setup', 11).ptr, { onEnter(a){ S.prods.add(a[0].toString()); } });
  Interceptor.attach(method(k, 'UpdateProductionTime', 2).ptr, { onEnter(a){ S.prods.add(a[0].toString()); } });
  // wargear / upgrades: UpgradeProgressModel, progress is advanced inline -> set Progress = UpgradeTime
  const kU = klass(BL, 'KingArt.BattleLib.Upgrades.UpgradeProgressModel');
  const oUSlot = field(kU, '<BattleSlotId>k__BackingField'), oUTime = field(kU, '<UpgradeTime>k__BackingField'),
        oUProg = field(kU, '<Progress>k__BackingField');
  safe('upgrade Setup', () => Interceptor.attach(method(kU, 'Setup', 9).ptr, { onEnter(a){ S.upgrades.add(a[0].toString()); } }));
  tickProduction = () => {
    for (const key of S.upgrades) { const u = ptr(key);
      if (u.add(oUSlot).readS32() !== S.local) { S.upgrades.delete(key); continue; }
      const t = u.add(oUTime).readFloat();
      if (t > 0 && u.add(oUProg).readFloat() < t) { u.add(oUProg).writeFloat(t); S.upgrades.delete(key); }
    }
    for (const key of S.prods) { const p = ptr(key);
      if (p.add(oSlot).readS32() !== S.local) continue;
      const t = Math.trunc((p.add(oPre).readFloat() + p.add(oMat).readFloat()) * p.add(oMul).readFloat());
      if (p.add(oProg).readS32() < t) p.add(oProg).writeS32(t);
    }
  };
});

// ---------------------------------------------------------------- construction + simulation tick
const kSS = klass(AC, 'Assets.Code.Gameplay.Structures.StructureSystem');
let tickConstruction = null;
feature('instantBuild', () => {
  const kSim = klass(AC, 'Assets.Code.Gameplay.Structures.StructureSimState');
  const kSh = klass(AC, 'Assets.Code.Gameplay.Structures.StructureSharedState');
  const oStates = field(kSS, '_structureStates'), oShared = field(kSim, 'SharedState');
  const sh = n => oShared + field(kSh, n) - 0x10;                      // value type embedded in object
  const oSlot = sh('BattleSlotId'), oPhase = sh('CurrentPhase'), oRemain = sh('RemainingPointsUntilNextPhase'), oAdd = sh('PointsToAddNextTick');
  tickConstruction = ss => {
    const pool = ss.add(oStates).readPointer(); if (pool.isNull()) return;
    const list = pool.add(0x10).readPointer(); if (list.isNull()) return;
    const items = list.add(0x10).readPointer(), n = list.add(0x18).readS32(); if (items.isNull()) return;
    for (let i = 0; i < n; i++) { const st = items.add(0x20 + i * 8).readPointer(); if (st.isNull()) continue;
      if (st.add(oSlot).readS32() !== S.local || st.add(oPhase).readS32() !== 2 /*ConstructionSite*/) continue;
      const rem = st.add(oRemain).readFloat();
      if (rem > 0 && st.add(oAdd).readFloat() < rem) st.add(oAdd).writeFloat(rem + 1);
    }
  };
});

Interceptor.attach(method(kSS, 'AdvanceState', 1).ptr, { onEnter(a){
  S.ticks++; S.lastTick = Date.now();
  if (S.bps) safe('rel', () => { S.local = getLocal(S.bps); for (const s in S.res) S.rel[s] = getRel(S.bps, S.local, +s); });
  if (!active()) return;
  while (Q.length) safe('action', Q.shift());
  const me = S.res[S.local];
  if (me) {
    if (C.infPop) { const lim = getLim(me, 2); if (lim > 0 && getRes(me, 2) < lim) setResource(S.local, 2, lim); }
    for (const [t, v] of [[0, C.lockReq], [1, C.lockPow], [6, C.lockCp]])        // 6 = CommandPoints
      if (v !== null && getRes(me, t) < v) setResource(S.local, t, v);
  }
  for (const s in S.res) if (isEnemy(+s)) {
    if (C.aiEmpty) for (const t of [0, 1]) if (getRes(S.res[s], t) > 0) setResource(+s, t, 0);
  }
  if (C.instantBuild && tickConstruction) safe('build', () => tickConstruction(a[0]));
  if (C.instantProd && tickProduction) safe('prod', tickProduction);
}});

// ---------------------------------------------------------------- cooldowns (unit abilities + stratagems)
feature('noCooldown', () => {
  // stratagems (bought with command points): ReduceCooldown is inlined, so clear the pool once per Plan() tick
  const kSt = klass(BL, 'KingArt.BattleLib.Stratagem.Stratagem');
  const oStSlot = field(kSt, '<BattleSlotId>k__BackingField'), oStCur = field(kSt, '<CurrentCooldown>k__BackingField'),
        oStState = field(kSt, '<State>k__BackingField');
  const kSys = klass(BL, 'KingArt.BattleLib.Stratagem.StratagemSystem');
  const oPool = field(kSys, '_stratagems');
  Interceptor.attach(method(kSys, 'Plan', 0).ptr, { onEnter(a){
    if (!C.noCooldown || !active()) return;
    safe('stratagem', () => {
      const pool = a[0].add(oPool).readPointer(); if (pool.isNull()) return;
      const list = pool.add(0x10).readPointer(); if (list.isNull()) return;
      const items = list.add(0x10).readPointer(), n = list.add(0x18).readS32(); if (items.isNull()) return;
      for (let i = 0; i < n; i++) { const st = items.add(0x20 + i * 8).readPointer(); if (st.isNull()) continue;
        if (st.add(oStSlot).readS32() !== S.local) continue;
        if (st.add(oStCur).readFloat() > 0) st.add(oStCur).writeFloat(0);
        if (st.add(oStState).readS32() === 2 /*Cooldown*/) st.add(oStState).writeS32(0 /*Ready*/);
      }
    });
  }});
  // unit abilities: owner entity -> battle slot via BattleParticipantSystem.TryGetAffiliatedByEntityId
  const kAb = klass(BL, 'KingArt.BattleLib.Abilities.AbstractAbilityState');
  const oState = field(kAb, 'State'), oCur = field(kAb, 'CurrentCooldown'), oOwner = field(kAb, 'OwnerEntityId'),
        oCharges = field(kAb, 'CurrentCharges'), oMaxCharges = field(kAb, 'MaxCharges'), oChargeCd = field(kAb, 'CurrentChargesRefillCooldown');
  const kAff = klass(BL, 'KingArt.BattleLib.Factions.Affiliated');
  const oAffSlot = field(kAff, '<BattleSlotId>k__BackingField');
  const tryAff = fn(method(kBPS, 'TryGetAffiliatedByEntityId', 2), 'bool', ['pointer', 'int', 'pointer']);
  const out = Memory.alloc(8);
  const ownSlot = st => {
    if (!S.bps) return -100;
    out.writePointer(NULL);
    if (!tryAff(S.bps, st.add(oOwner).readS32(), out)) return -100;
    const aff = out.readPointer(); return aff.isNull() ? -100 : aff.add(oAffSlot).readS32();
  };
  const clear = st => {
    st.add(oCur).writeFloat(0); st.add(oChargeCd).writeFloat(0);
    const mx = st.add(oMaxCharges).readS32(); if (mx > 0) st.add(oCharges).writeS32(mx);
    if (st.add(oState).readS32() === 3 /*Cooldown*/) st.add(oState).writeS32(0 /*ReadyToExecute*/);
  };
  const hook = (name, argc) => Interceptor.attach(method(kAb, name, argc).ptr, {
    onEnter(a){ this.st = a[0]; },
    onLeave(){ if (C.noCooldown && active() && ownSlot(this.st) === S.local) clear(this.st); },
  });
  hook('EnterCooldown', 0);
  safe('ability ReduceCooldown', () => hook('ReduceCooldown', 1));
  safe('ability RemoveCharge', () => hook('RemoveCharge', 0));
});

// ---------------------------------------------------------------- campaign map (crusade)
let crusade = null;
feature('campaignReq', () => {
  const kCG = klass(CR, 'Assets.Code.Crusades.Model.CrusadeGame');
  const kCP = klass(CR, 'Assets.Code.Crusades.Model.CrusadesPlayer');
  crusade = { oPlayers: field(kCG, '_players'), oReq: field(kCP, '<Requisition>k__BackingField'), oId: field(kCP, '<PlayerId>k__BackingField'),
              update: fn(method(kCG, 'UpdateRequisitionRelatedInfo', 1), 'void', ['pointer', 'int']), game: null };
  let hooked = 0;
  for (const [n, c] of [['GetPlayer', 1], ['TryGetPlayer', 2], ['UpdateRequisitionRelatedInfo', 1]])
    safe('crusade ' + n, () => { Interceptor.attach(method(kCG, n, c).ptr, { onEnter(a){ crusade.game = a[0]; } }); hooked++; });
  if (!hooked) throw new Error('no crusade hook');
});
function crusadeHuman(){
  if (!crusade || !crusade.game) return null;
  const list = crusade.game.add(crusade.oPlayers).readPointer(); if (list.isNull()) return null;
  const items = list.add(0x10).readPointer(), n = list.add(0x18).readS32();
  for (let i = 0; i < n; i++) { const p = items.add(0x20 + i * 8).readPointer(); if (!p.isNull() && p.add(0x2c).readS32() === 1) return p; } // IsHuman
  return null;
}

// ---------------------------------------------------------------- RPC
rpc.exports = {
  config(c){ Object.assign(C, c); return true; },
  setres(type, value){ Q.push(() => setResource(S.local, type, value)); return true; },
  setcampaignreq(v){
    const p = crusadeHuman(); if (!p) return false;
    p.add(crusade.oReq).writeS32(v);
    safe('crusade update', () => crusade.update(crusade.game, p.add(crusade.oId).readS32()));
    return true;
  },
  status(){
    const me = S.res[S.local];
    const o = { battle: !!me && active() && Date.now() - S.lastTick < 3000, mp: S.mp, local: S.local, ticks: S.ticks,
                missing: S.missing, log: S.log.slice(-5) };
    if (me) safe('status', () => { o.req = getRes(me, 0); o.pow = getRes(me, 1); o.cp = getRes(me, 6); o.popLim = getLim(me, 2); o.pop = o.popLim - getRes(me, 2); });
    const ch = safe('crusade status', crusadeHuman); if (ch) o.campaignReq = ch.add(crusade.oReq).readS32();
    return o;
  },
};
