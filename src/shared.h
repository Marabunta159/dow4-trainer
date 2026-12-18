// Shared memory between the trainer window (EXE) and the agent inside the game (DLL).
// The DLL creates the mapping "Local\DoW4Trainer_<game pid>", the EXE opens it.
#pragma once
#include <stdint.h>

#define SHM_MAGIC   0x34574F44u   /* 'DOW4' */
#define SHM_VERSION 14u   /* 14: unit XP multiplier, veterancy level of new units and of units on the map (three more options) */
#define SHM_NAME_FMT L"Local\\DoW4Trainer_%lu"

enum Opt {
    O_LOCKREQ, O_LOCKPOW, O_LOCKCP, O_INCOME, O_INFPOP,
    O_GOD, O_OHK, O_DMG, O_DEF, O_NOCD,
    O_BUILD, O_PROD, O_RESEARCH,
    O_AIEMPTY, O_AIINCOME, O_SPEED, O_FREEZE, O_REVEAL, O_CAPTURE,
    O_XP, O_VET, O_VETSET,
    O_COUNT
};

struct SetResCmd { int32_t type; float value; };

struct Shared {
    uint32_t magic, version;              // magic is cleared when the agent has unloaded itself
    volatile int32_t unload;              // EXE -> DLL: remove all hooks and unload (e.g. to load a newer agent)
    // ---- written by the EXE
    volatile uint32_t exeBeat;            // GetTickCount64() low part; options count only while this is fresh
    volatile int32_t  on[O_COUNT];        // option switched on
    volatile float    val[O_COUNT];       // value of the option's field
    volatile int32_t  campaignLock;       // requisition to hold on the campaign map, -1 = off
    volatile float    waaaghVal;          // O_LOCKCP as an Ork: WAAAGH! to hold (Orks have it instead of command points)
    volatile float    dominionVal;        // O_LOCKREQ as a Necron: Dominion to hold (Necrons have it instead of requisition)
    volatile uint32_t cmdWrite;           // ring of one-shot "set resource" commands
    SetResCmd         cmd[16];
    // ---- written by the DLL
    volatile uint32_t cmdRead;
    volatile uint32_t dllBeat;
    volatile int32_t  ready;              // hooks installed
    volatile int32_t  battle, mp, local, ticks;
    volatile float    req, pow, cp, pop, popLim;
    volatile int32_t  faction;            // Faction of the local player (2 = Ork, 3 = Necron), -1 = unknown
    volatile float    waaagh, dominion;   // Orks: WAAAGH! (resource 3); Necrons: Dominion (resource 5)
    volatile int32_t  campaignReq;        // -1 = no campaign map loaded
    volatile uint32_t missing;            // bit per Opt: not available in this game version
    char              log[512];           // last errors, newline separated
};
