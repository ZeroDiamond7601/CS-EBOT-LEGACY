#include <cassert>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>
#include <core.h>
#include <amxx_api.h>

extern "C" int AMXX_Query(int* version, Amxx::ModuleInfo* info);
extern "C" int AMXX_Attach(Amxx::RequestFunction request);
extern "C" int AMXX_Detach();
extern "C" void AMXX_PluginsLoaded();

extern void LoadEntityData();
extern void ServerDeactivate();
extern void ClientCommand(edict_t* entity);
extern void ClientDisconnect(edict_t* entity);
extern void CommandHandler();
extern ConVar ebot_password;
extern ConVar ebot_analyze_optimize_open;
extern ConVar ebot_breakable_classnames;
extern ConVar ebot_breakable_enemy_only_classnames;
extern ConVar ebot_avoid_map_lasers;
extern ConVar ebot_grenade_awareness;
extern ConVar ebot_environment;

struct BotSafetyChecks
{
    static void TestFiring(Bot& bot, edict_t& ally)
    {
        const auto savedPlayer = *bot.pev;
        const auto savedAlly = ally;
        const auto savedClient = g_clients[0];
        const auto savedVectors = g_engfuncs.pfnMakeVectors;
        const auto savedTrace = g_engfuncs.pfnTraceLine;
        const auto savedCvar = g_engfuncs.pfnCVarGetPointer;
        const auto savedSmart = ebot_smart_ammo.m_eptr;
        const auto savedUnlimited = ebot_unlimited_clip.m_eptr;
        const auto savedWeapon = g_weaponDefs[WEAPON_AK47];
        const float start = g_pGlobals->time;
        cvar_t smart{}, unlimited{};
        smart.value = 1;
        unlimited.value = 2;
        ebot_smart_ammo.m_eptr = &smart;
        ebot_unlimited_clip.m_eptr = &unlimited;
        static cvar_t friendly{};
        friendly.value = 1;
        g_engfuncs.pfnCVarGetPointer = [](const char* name) -> cvar_t* {
            return !strcmp(name, "mp_friendlyfire") ? &friendly : nullptr;
        };
        engine->GetGameConVarsPointers();
        g_engfuncs.pfnMakeVectors = [](const float*) { g_pGlobals->v_forward = Vector(1,0,0); };
        static Vector endpoint;
        g_engfuncs.pfnTraceLine = [](const float*, const float* end, int, edict_t*, TraceResult* tr) {
            endpoint = Vector(end[0],end[1],end[2]);
            *tr = TraceResult{};
            tr->flFraction = 1;
        };
        bot.m_team = TEAM_COUNTER;
        bot.pev->origin = bot.pev->view_ofs = Vector{};
        bot.pev->weapons = (1 << WEAPON_AK47) | (1 << WEAPON_USP);
        bot.m_lookAt = Vector(100,0,0);
        bot.UpdateWeapon(WEAPON_AK47,30,true);
        g_weaponDefs[WEAPON_AK47].ammo1 = 1;
        bot.m_ammo[1] = 60;
        ally.free = false;
        ally.v.origin = Vector(50,0,0);
        g_clients[0].index = 0;
        g_clients[0].ent = &ally;
        g_clients[0].serial = ally.serialnumber;
        g_clients[0].team = bot.m_team;
        g_clients[0].flags = CFLAG_USED | CFLAG_ALIVE;
        bot.pev->button = 0;
        bot.m_shootTime = start;
        bot.TryFire(true);
        assert(!(bot.pev->button & IN_ATTACK) && !strcmp(bot.m_fire.reason,"friendly in line"));
        assert(endpoint.x > 99 && endpoint.x < 101 && endpoint.y == 0);
        ally.v.origin.x = 160;
        bot.TryFire(true);
        assert(bot.pev->button & IN_ATTACK);
        assert(!strcmp(bot.m_fire.mode, "spray"));
        assert(bot.AimReady(bot.m_lookAt));
        Vector behind(-100,0,0);
        assert(!bot.AimReady(behind));
        assert(bot.AutomaticDelay(SquaredF(500.0f)) == 0);
        bot.UpdateWeapon(WEAPON_AK47,3,true);
        assert(bot.AutomaticDelay(SquaredF(500.0f)) > 0 && !strcmp(bot.m_fire.mode,"tap"));
        for (int i = 0; i < 5; ++i)
            bot.UpdateWeapon(WEAPON_AK47,3,true);
        assert(!bot.UnlimitedClip(WEAPON_AK47));
        for (int i = 0; i < 3; ++i)
        {
            g_pGlobals->time += 0.1f;
            bot.UpdateWeapon(WEAPON_AK47,2,true);
            bot.UpdateWeapon(WEAPON_AK47,3,true);
        }
        assert(bot.UnlimitedClip(WEAPON_AK47) && !bot.UnlimitedClip(WEAPON_USP));
        assert(bot.AutomaticDelay(SquaredF(500.0f)) == 0);
        bot.AutomaticDelay(SquaredF(1200.0f));
        assert(!strcmp(bot.m_fire.mode,"burst"));
        g_pGlobals->time += 2.1f;
        assert(!bot.UnlimitedClip(WEAPON_AK47));
        unlimited.value = 1;
        bot.UpdateWeapon(WEAPON_AK47,0,true);
        bot.pev->button = 0;
        bot.m_reloadState = RSTATE_PRIMARY;
        bot.CheckReload();
        assert(!bot.m_isReloading && !(bot.pev->button & IN_RELOAD));
        bot.TryFire(true);
        assert(bot.pev->button & IN_ATTACK);
        assert(!bot.UnlimitedClip(WEAPON_KNIFE));
        unlimited.value = 0;
        assert(!bot.LoadedGun(WEAPON_AK47));
        bot.UpdateWeapon(WEAPON_AWP,5,true);
        bot.pev->velocity = Vector(200,0,0);
        assert(bot.DoFirePause(SquaredF(500.0f)));
        g_pGlobals->time += 0.3f;
        assert(!bot.DoFirePause(SquaredF(500.0f)));
        g_pGlobals->time = start;
        friendly.value = 0;
        g_engfuncs.pfnCVarGetPointer = savedCvar;
        g_engfuncs.pfnMakeVectors = savedVectors;
        g_engfuncs.pfnTraceLine = savedTrace;
        ebot_smart_ammo.m_eptr = savedSmart;
        ebot_unlimited_clip.m_eptr = savedUnlimited;
        g_weaponDefs[WEAPON_AK47] = savedWeapon;
        g_clients[0] = savedClient;
        ally = savedAlly;
        *bot.pev = savedPlayer;
        bot.m_fire = Bot::FireState{};
    }
    static void TestReload(Bot& bot, edict_t& enemy)
    {
        const auto previous = g_weaponDefs[WEAPON_AK47];
        g_weaponDefs[WEAPON_AK47].ammo1 = 1;
        bot.pev->weapons = (1 << WEAPON_AK47) | (1 << WEAPON_USP);
        bot.m_currentWeapon = WEAPON_AK47;
        bot.m_ammo[1] = 30;
        bot.m_ammoInClip[WEAPON_AK47] = 9;
        bot.m_reloadState = RSTATE_PRIMARY;
        bot.m_states = STATE_HEARENEMY;
        bot.pev->button = IN_ATTACK;
        bot.CheckReload();
        assert(bot.pev->button == IN_ATTACK && !bot.m_isReloading);
        bot.m_states = STATE_SEEINGENEMY;
        bot.CheckReload();
        assert(bot.pev->button == IN_ATTACK && !bot.m_isReloading);
        bot.m_states = 0;
        bot.CheckReload();
        assert(bot.m_isReloading && bot.pev->button == IN_RELOAD);
        bot.m_enemy = &enemy;
        enemy.v.velocity = Vector(-300, 0, 0);
        assert(bot.ClosingDuringReload(Vector(500, 0, 0)));
        assert(!bot.ClosingDuringReload(Vector(-500, 0, 0)));
        enemy.v.velocity = Vector{};
        bot.m_ammoInClip[WEAPON_USP] = 7;
        bot.CheckReload();
        assert(!bot.m_isReloading && !(bot.pev->button & IN_RELOAD));
        assert(bot.m_emergencyWeapon == WEAPON_USP);
        bot.m_ammoInClip[WEAPON_USP] = 0;
        bot.m_ammoInClip[WEAPON_AK47] = 0;
        bot.m_reloadState = RSTATE_PRIMARY;
        bot.CheckReload();
        assert(bot.m_isReloading && (bot.pev->button & IN_RELOAD));
        NetworkMsg message;
        message.SetMessage(NETMSG_CURWEAPON);
        message.SetBot(&bot);
        message.Execute(1);
        message.Execute(WEAPON_AK47);
        message.Execute(30);
        assert(!bot.m_isReloading && bot.m_reloadState == RSTATE_NONE);
        const auto previousPistol = g_weaponDefs[WEAPON_USP];
        g_weaponDefs[WEAPON_USP].ammo1 = 2;
        bot.m_ammo[2] = 12;
        bot.UpdateWeapon(WEAPON_USP, 0, true);
        bot.m_ammoInClip[WEAPON_AK47] = 0;
        bot.pev->button = 0;
        bot.m_reloadState = RSTATE_PRIMARY;
        bot.CheckReload();
        assert(bot.m_isReloading && bot.m_reloadState == RSTATE_SECONDARY);
        bot.UpdateWeapon(WEAPON_USP, 12, true);
        bot.m_enemy = nullptr;
        bot.UpdateWeapon(WEAPON_AK47, 4, true);
        bot.m_reloadState = RSTATE_SECONDARY;
        bot.CheckReload();
        assert(bot.m_isReloading && bot.m_reloadState == RSTATE_PRIMARY);
        bot.UpdateWeapon(WEAPON_AK47, 30, true);
        cvar_t smart{};
        smart.value = 1;
        const auto oldSmart = ebot_smart_ammo.m_eptr;
        ebot_smart_ammo.m_eptr = &smart;
        bot.m_currentWeapon = WEAPON_KNIFE;
        assert(bot.SwitchToLoadedGun(WeaponBits_Primary | WeaponBits_Secondary));
        assert(bot.m_emergencyWeapon == WEAPON_AK47);
        bot.m_ammoInClip[WEAPON_AK47] = 1;
        assert(bot.SwitchToLoadedGun(WeaponBits_Primary | WeaponBits_Secondary));
        assert(bot.m_emergencyWeapon == WEAPON_USP);
        ebot_smart_ammo.m_eptr = oldSmart;
        g_weaponDefs[WEAPON_USP] = previousPistol;
        bot.pev->button = 0;
        bot.pev->weapons = 0;
        g_weaponDefs[WEAPON_AK47] = previous;
    }
    static void TestDecisions(Bot& bot)
    {
        assert(Vector(1,0,0) != nullvec && Vector(0,1,0) != nullvec);
        assert(!(Vector(0,0,0) != nullvec));
        bot.ConfigureProfile(1);
        assert(bot.ProfileDistance(100) == 75 && bot.m_personality == PERSONALITY_RUSHER);
        bot.ConfigureProfile(2);
        assert(bot.ProfileDistance(100) == 140 && bot.ProfileDistance(-1) == -1);
        bot.ConfigureProfile(3);
        assert(bot.m_behaviorProfile == BotBehaviorProfile::Support);
        bot.ConfigureProfile(-1);
        assert(bot.m_behaviorProfile == BotBehaviorProfile::Default);
        assert(bot.PredictedOffset(Vector(400,0,0), 0.5f, 24).GetLength() <= 24.01f);
        assert(bot.PredictedOffset(Vector(40,0,0), 0.5f, 24).x == 20);
        assert(bot.PredictedOffset(Vector(std::numeric_limits<float>::infinity(),0,0), 1, 24) == nullvec);
    }
    static void TestPlatform(Bot& bot, edict_t& platform)
    {
        const auto savedHull = g_engfuncs.pfnTraceHull;
        const auto oldJump = ebot_jump_safety.m_eptr;
        const auto savedPlatform = platform;
        static edict_t* support;
        support = &platform;
        cvar_t enabled{};
        enabled.value = 1;
        ebot_jump_safety.m_eptr = &enabled;
        g_engfuncs.pfnTraceHull = [](const float*,const float*,int,int,edict_t*,TraceResult* tr) {
            *tr = TraceResult{};
            tr->flFraction = 0.1f;
            tr->vecPlaneNormal.z = 1;
            tr->pHit = support;
        };
        platform.free = false;
        platform.v.movetype = MOVETYPE_PUSH;
        platform.v.absmin = Vector(-30,-30,-10);
        platform.v.absmax = Vector(30,30,0);
        const Vector center(0,0,36);
        platform.v.velocity = Vector(10,0,0);
        assert(bot.HasLandingSupport(center,false));
        platform.v.velocity = Vector(200,0,0);
        assert(!bot.HasLandingSupport(center,false));
        platform = savedPlatform;
        g_engfuncs.pfnTraceHull = savedHull;
        ebot_jump_safety.m_eptr = oldJump;
        support = nullptr;
    }
    static void TestEscape(Bot& bot, bool& blocked)
    {
        bot.m_safety = Bot::NavigationSafety{};
        bot.pev->origin = Vector(42,0,36);
        float forward = 0, strafe = 0;
        int buttons = IN_ATTACK | IN_USE;
        BeginLocalNavigationUpdate();
        assert(bot.EscapeDanger(forward, strafe, buttons));
        assert(forward < 0 && strafe == 0 && buttons == IN_ATTACK);
        ebot_environment.m_eptr->value = 0;
        assert(!bot.EscapeDanger(forward, strafe, buttons));
        ebot_environment.m_eptr->value = 1;
        forward = strafe = 0;
        static const auto normalTrace = g_engfuncs.pfnTraceHull;
        g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int flags, int hull, edict_t* ent, TraceResult* tr) {
            normalTrace(start, end, flags, hull, ent, tr);
            if (cabsf(end[0] - start[0]) > 30 || cabsf(end[1] - start[1]) > 30)
                tr->flFraction = 0.5f;
        };
        g_pGlobals->time += 0.11f;
        assert(bot.EscapeDanger(forward, strafe, buttons));
        assert(forward < 0 && bot.m_safety.escape.GetLength2D() < 30);
        g_engfuncs.pfnTraceHull = normalTrace;
        forward = strafe = 0;
        blocked = true;
        g_pGlobals->time += 0.11f;
        assert(!bot.EscapeDanger(forward, strafe, buttons));
        blocked = false;
        bot.pev->origin = Vector(0,0,36);
        assert(!bot.EscapeDanger(forward, strafe, buttons));
        bot.TakeDamage(nullptr, 5, 0, 1 << 5); // fall
        assert(!bot.EscapeDanger(forward, strafe, buttons));
        bot.TakeDamage(nullptr, 5, 0, 1 << 3); // world burn
        BeginLocalNavigationUpdate();
        assert(bot.EscapeDanger(forward, strafe, buttons));
        forward = strafe = 0;
        g_pGlobals->time += 1.1f;
        assert(!bot.EscapeDanger(forward, strafe, buttons));
        const auto savedContents = g_engfuncs.pfnPointContents;
        g_engfuncs.pfnPointContents = [](const float* p) { return p[0] > -40 ? CONTENTS_LAVA : CONTENTS_EMPTY; };
        assert(bot.EscapeDanger(forward, strafe, buttons));
        assert(forward < 0 && strafe == 0);
        bot.pev->waterlevel = 2;
        assert(bot.EscapeDanger(forward, strafe, buttons) && (buttons & IN_JUMP));
        bot.pev->waterlevel = 0;
        g_engfuncs.pfnPointContents = savedContents;
        bot.m_safety = Bot::NavigationSafety{};
    }
    static void TestCrossing(Bot& bot, bool& blocked)
    {
        BeginLocalNavigationUpdate();
        float forward = 250, strafe = 0;
        int buttons = IN_FORWARD;
        bot.pev->origin = Vector(0,0,36);
        bool damageOnly = false;
        const Vector ahead(1,0,0);
        assert(!bot.CanStepLocally(ahead, 48, nullptr, nullptr, &damageOnly) && damageOnly);
        blocked = true;
        assert(!bot.CanStepLocally(ahead, 48, nullptr, nullptr, &damageOnly) && !damageOnly);
        blocked = false;
        bot.AvoidDanger(forward, strafe, buttons);
        assert(forward == 250 && strafe == 0 && buttons == IN_FORWARD);
        for (float x : {42.0f, 55.0f, 68.0f})
        {
            g_pGlobals->time += 0.3f;
            bot.pev->origin = Vector(x,0,36);
            assert(bot.HasLandingSupport(bot.pev->origin, false));
            bot.TakeDamage(nullptr, 5, 0, 1 << 3);
            assert(!bot.EscapeDanger(forward, strafe, buttons));
            bot.AvoidDanger(forward, strafe, buttons);
            assert(forward == 250 && strafe == 0);
        }
        g_pGlobals->time += 0.3f;
        assert(bot.EscapeDanger(forward, strafe, buttons));
        assert(forward > 0);
        bot.pev->origin.x += 5.0f;
        g_pGlobals->time += 0.3f;
        assert(bot.EscapeDanger(forward, strafe, buttons)); // keep escaping after making progress
        bot.m_safety = Bot::NavigationSafety{};
        bot.pev->origin = Vector(0,0,36);
    }
    static void TestHazardDetour(Bot& bot)
    {
        static const auto clearTrace = g_engfuncs.pfnTraceHull;
        for (bool wall : {false, true})
        {
            if (wall)
                g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int flags, int hull, edict_t* ent, TraceResult* tr) {
                    clearTrace(start, end, flags, hull, ent, tr);
                    if (start[0] > 30 && end[0] - start[0] > 30)
                        tr->flFraction = 0.5f;
                };
            BeginLocalNavigationUpdate();
            bot.m_safety = Bot::NavigationSafety{};
            float forward = 250, strafe = 0;
            int buttons = IN_FORWARD;
            bot.AvoidDanger(forward, strafe, buttons);
            assert(wall ? (forward == 250 && strafe == 0) : (forward > 0 && strafe != 0));
        }
        g_engfuncs.pfnTraceHull = clearTrace;
        bot.m_safety = Bot::NavigationSafety{};
    }
    static void TestDodge(Bot& bot, bool blocked)
    {
        bot.m_notStarted = false;
        bot.m_isAlive = true;
        bot.m_moveAngles = Vector{};
        bot.pev->flags = FL_ONGROUND;
        bot.pev->origin = Vector(0,0,36);
        bot.pev->velocity = Vector{};
        bot.pev->waterlevel = 0;
        bot.pev->maxspeed = 250;
        bot.pev->movetype = MOVETYPE_WALK;
        float forward = 0, strafe = 0;
        int buttons = IN_ATTACK;
        bot.AvoidDanger(forward, strafe, buttons);
        assert((blocked ? forward == 0 : forward < 0) && strafe == 0 && buttons == IN_ATTACK);
        bot.m_safety = Bot::NavigationSafety{};
        forward = 0;
        buttons = IN_USE;
        bot.AvoidDanger(forward, strafe, buttons);
        assert(forward == 0 && strafe == 0 && buttons == IN_USE);
    }
    static void TestShortestRoute(Bot& bot)
    {
        bot.m_navNode.Init(g_numWaypoints + 64);
        BeginPathFrame();
        bot.FindShortestPath(0, 4);
        assert(bot.m_navNode.Length() == 3 && bot.m_navNode.Next() == 3);
    }
    static void TestLanding(Bot& bot, bool& blocked)
    {
        const float now = g_pGlobals->time;
        bot.m_isAlive = true;
        bot.pev->flags |= FL_ONGROUND;
        bot.ChangeWptIndex(0);
        bot.m_waypoint.connectionFlags[0] = PATHFLAG_JUMP;
        bot.m_navNode.Add(0);
        bot.m_navNode.Add(1);
        const Vector target = g_waypoint->GetPath(1)->origin;
        assert(bot.HasLandingSupport(target, false));
        assert(!bot.HasLandingSupport(target + Vector(0, 0, 128), false));
        assert(bot.HasLandingSupport(target - Vector(0, 0, 18), true));
        assert(bot.HeadTowardWaypoint());
        blocked = true;
        assert(!bot.DoWaypointNav());
        assert(bot.FailedLink(0, 1) && !bot.FailedLink(1, 0));
        assert(bot.m_currentWaypointIndex == 0 && bot.m_navNode.IsEmpty());
        assert(!(bot.pev->button & IN_JUMP));
        blocked = false;
        g_pGlobals->time += 4.1f;
        assert(!bot.FailedLink(0, 1) && bot.HasLandingSupport(target, false));
        cvar_t enabled{};
        enabled.value = 1;
        const auto oldMemory = ebot_failure_memory.m_eptr;
        const auto oldJump = ebot_jump_safety.m_eptr;
        ebot_jump_safety.m_eptr = ebot_failure_memory.m_eptr = &enabled;
        bot.pev->maxspeed = 250;
        bot.pev->velocity = Vector{};
        assert(bot.JumpHorizon(bot.pev->origin, false) > 0.7f);
        assert(bot.JumpHorizon(bot.pev->origin + Vector(500,0,0), false) > 2);
        bot.RememberFailure(0,1);
        g_pGlobals->time += 4.1f;
        assert(bot.FailedLink(0,1) && !bot.FailedLink(1,0));
        g_pGlobals->time += 4;
        assert(!bot.FailedLink(0,1));
        ebot_failure_memory.m_eptr = oldMemory;
        ebot_jump_safety.m_eptr = oldJump;
        bot.m_isReloading = true;
        float forward = -200.0f, strafe = 0.0f;
        int buttons = IN_BACK | IN_ATTACK;
        bot.GuardRetreat(forward, strafe, buttons);
        assert(forward == -200.0f);
        blocked = true;
        bot.GuardRetreat(forward, strafe, buttons);
        assert(forward == 0.0f && strafe == 0.0f && buttons == IN_ATTACK);
        blocked = false;
        g_pGlobals->time = now;
    }
    static void TestMissedJump(Bot& bot)
    {
        bot.m_isAlive = true;
        bot.m_safety.jumpFrom = 0;
        bot.m_safety.jumpTo = 1;
        bot.pev->flags = 0;
        bot.CheckJumpRecovery();
        assert(bot.m_safety.airborne);
        bot.pev->origin = g_waypoint->GetPath(2)->origin;
        bot.pev->flags = FL_ONGROUND;
        bot.CheckJumpRecovery();
        assert(bot.m_currentWaypointIndex == 2 && bot.FailedLink(0, 1));
        assert(bot.m_safety.jumpTo == -1 && bot.m_navNode.IsEmpty());
    }
    static void RefreshEnemies(Bot& bot) { bot.ResetCheckEnemy(); }
    static Vector Toss(Bot& bot, const Vector& start, const Vector& end) { return bot.CheckToss(start, end); }
    static bool HasLiveBreakable(const Bot& bot) { return bot.HasLiveBreakable(); }
    static bool CanAttackBreakable(const Bot& bot, edict_t* entity) { return bot.CanAttackBreakable(entity); }
    static void SetDestination(Bot& bot, const Vector& destination) { bot.m_destOrigin = destination; }
    static void StartLocalZombie(Bot& bot)
    {
        bot.m_localNavigation.active = true;
        bot.m_isZombieBot = true;
    }
    static void ThinkLocal(Bot& bot) { bot.ThinkLocalNavigation(); }
    static void PlanLaserMove(Bot& bot, float& forward, float& strafe, int& buttons)
    {
        bot.m_isAlive = true;
        bot.m_moveAngles = Vector{};
        bot.AvoidMapLasers(forward, strafe, buttons);
    }
    static void AssignBotEdict(Bot& bot, edict_t& entity)
    {
        bot.pev = &entity.v;
        bot.m_edictSerial = entity.serialnumber;
    }
    static void EmitEvents(Bot& bot) { bot.EmitAmxxEvents(); }
    static void SetStuck(Bot& bot, bool stuck) { bot.m_isStuck = stuck; }
};

namespace
{
edict_t edicts[34 + checkEnemyNum + 4]{};
globalvars_t gameGlobals{};
DLL_FUNCTIONS gameFunctions{};
gamedll_funcs_t gameDll{&gameFunctions, nullptr};
std::vector<std::string> commands;
std::string consoleText;

int EntityIndex(const edict_t* entity)
{
    return static_cast<int>(entity - edicts);
}

edict_t* IndexedEntity(int index)
{
    assert(index >= 0 && index < ARRAYSIZE_HLSDK(edicts));
    return &edicts[index];
}

void RecordBotCommand(edict_t* entity)
{
    assert(g_isFakeCommand);
    commands.emplace_back(g_fakeArgv);
    if (commands.back() == "say \"one; two\"")
    {
        assert(g_fakeArgc == 2);
        const char* command = GetFakeCommandArgument(0);
        const char* arg = GetFakeCommandArgument(1);
        assert(std::string(command) == "say");
        assert(std::string(arg) == "one; two");
        FakeClientCommand(entity, "menuselect %d", 2);
        assert(std::string(g_fakeArgv) == "say \"one; two\"");
        assert(g_fakeArgc == 2);
        assert(std::string(arg) == "one; two");
    }
}

void IgnoreClientSound(edict_t*, char*, ...) {}

void ConfigureEngine()
{
    static const char strings[] = "\0zm_foda\0x\0models/w_c4.mdl";
    gameGlobals.maxClients = 32;
    gameGlobals.maxEntities = ARRAYSIZE_HLSDK(edicts);
    gameGlobals.pStringBase = strings;
    gameGlobals.mapname = reinterpret_cast<char*>(uintptr_t{1});
    gameGlobals.time = 10.0f;
    g_pGlobals = &gameGlobals;
    g_engfuncs.pfnEntOffsetOfPEntity = EntityIndex;
    g_engfuncs.pfnIndexOfEdict = EntityIndex;
    g_engfuncs.pfnPEntityOfEntIndex = IndexedEntity;
    g_engfuncs.pfnGetGameDir = [](char* path) { strcpy(path, "cstrike"); };
    g_engfuncs.pfnServerPrint = [](const char* text) { consoleText = text; };
    g_engfuncs.pfnIsDedicatedServer = []() { return 1; };
    gameFunctions.pfnClientCommand = RecordBotCommand;
    gpGamedllFuncs = &gameDll;
    for (auto& edict : edicts)
    {
        edict.free = true;
        edict.v.pContainingEntity = &edict;
    }
}

void TestContainers()
{
    Array<int> values;
    assert(values.SetSize(4));
    assert(values.SetAt(3, 7, false));
    assert(values[0] == 0 && values[3] == 7);
    assert(!values.SetAt(-1, 1));
    assert(!values.InsertAt(INT_MAX, 1));
    assert(!values.RemoveAt(-1));
    assert(values.RemoveAt(0, 3));
    assert(values.Pop() == 7 && values.IsEmpty());
    const int sample[] = {1, 2, 3, 4};
    assert(values.Push(sample, 4));
    assert(values.InsertAt(0, &values[2], 2));
    assert(values[0] == 3 && values[1] == 4 && values[2] == 1 && values[5] == 4);
    assert(values.InsertAt(1, &values[2], 2));
    assert(values[0] == 3 && values[1] == 1 && values[2] == 2 && values[3] == 4 && values[7] == 4);
    assert(values.SetSize(32) && values.GetElementNumber() == 8 && values[7] == 4);
    assert(values.SetSize(32, false) && values.IsEmpty());

    PathNode path;
    assert(path.Add(17));
    path.Init(SIZE_MAX / sizeof(uint32_t) + 1);
    assert(path.Add(23) && path.First() == 17 && path.Last() == 23);

    String text;
    String empty;
    assert(text[0] == 0 && text.Hash() == 0 && text.ToReverse().IsEmpty());
    assert(text.CompareI(empty) == 0 && text.CompareI("") == 0);
    assert(text.Contains(empty) && !text.Contains("x"));
    assert(text.Find(char(0)) == 0 && text.Find('x') == -1);
    String probe("abc");
    assert(probe.Find('a', -1) == -1 && probe.Find('x', 4) == -1);
    assert(probe.Find(String("a"), -1) == -1);
    char* writable = empty;
    assert(writable);
    writable[0] = 0;
    char* raw = probe.GetBuffer(3);
    assert(raw);
    memset(raw, 'x', 4);
    probe.ReleaseBuffer();
    assert(strcmp(probe.GetBuffer(), "xxx") == 0);
    assert(text.Split(",").IsEmpty());
    text += 'a';
    text += text;
    text += text.GetBuffer() + 1;
    text.Insert(-1, 'b');
    assert(strcmp(text.GetBuffer(), "baaa") == 0);
    text.Insert(2, text);
    assert(strcmp(text.GetBuffer(), "babaaaaa") == 0);
    text.Assign(text.GetBuffer() + 2);
    assert(strcmp(text.GetBuffer(), "baaaaa") == 0);
    assert(text.Replace("aa", "c") == 2);
    assert(strcmp(text.GetBuffer(), "bcca") == 0);
    assert(text.Mid(-1, 2).IsEmpty());
    String padded(" words  \t");
    assert(strcmp(padded.Trim().GetBuffer(), "words") == 0);

    File file;
    assert(file.Eof() && !file.Flush());
    assert(file.Open("sample.txt", "wb"));
    assert(file.Print("%s\n", "test line") == 10);
    assert(file.Open("sample.txt", "rb"));
    assert(file.GetBuffer(text, 32));
    assert(strcmp(text.GetBuffer(), "test line\n") == 0);
    assert(!file.Open("absent.txt", "rb") && !file.IsValid());
    assert(remove("sample.txt") == 0);
}

void TestEngineBoundaries()
{
    edict_t& player = edicts[32];
    player.free = false;
    player.v.flags = FL_CLIENT | FL_FAKECLIENT;
    LoadEntityData();
    assert(g_clients[31].ent == &player && g_clients[31].index == 31);
    assert(g_clients[30].ent == nullptr && g_clients[30].index == -1);
    assert(engine->GetMaxClients() == 32);
    engine->MaintainClients();
    assert(engine->GetClientByIndex(31).IsPlayer());
    assert(!engine->GetClientByIndex(30).IsPlayer() && !engine->GetClientByIndex(-1).IsAlive());

    Bot* bot = new Bot(nullptr, 50, 0, 0, 0);
    bot->pev = &player.v;
    g_botManager->m_bots[31] = bot;
    assert(bot->GetCurrentTask()->id == TASK_NORMAL);
    FakeClientCommand(&player, "; \t say \"one; two\"; ; buy");
    assert((commands == std::vector<std::string>{"say \"one; two\"", "menuselect 2", "buy"}));
    assert(!g_isFakeCommand && g_fakeArgc == 0 && g_fakeArgv[0] == '\0');
    assert(std::string(GetField(" [KILLED]", 0, true)) == "[KILLED]");
    assert(std::string(GetField(" ", 0, true)).empty());

    NetworkMsg message;
    message.SetMessage(NETMSG_MONEY);
    message.Execute(800);
    message.SetBot(bot);
    message.Execute(800);
    assert(bot->m_moneyAmount == 800);
    message.Reset();
    message.SetMessage(NETMSG_WLIST);
    message.Execute("weapon_knife");
    for (int i = 1; i < 9; ++i)
        message.Execute(i == 7 ? WEAPON_KNIFE : 0);
    assert(strcmp(g_weaponDefs[WEAPON_KNIFE].className, "weapon_knife") == 0);

    const auto version = g_gameVersion;
    g_gameVersion = CSVER_CSTRIKE;
    BotSafetyChecks::TestDecisions(*bot);
    BotSafetyChecks::TestFiring(*bot, edicts[1]);
    BotSafetyChecks::TestReload(*bot, edicts[1]);
    assert(commands.back() == "weapon_usp");
    g_gameVersion = version;
    ++player.serialnumber;
    assert(g_botManager->GetBot(&player) == nullptr);
    LoadEntityData();
    assert(g_clients[31].serial == player.serialnumber);
    g_botManager->Free(31);

    edict_t& prop = edicts[33];
    prop.free = false;
    prop.v.health = 10.0f;
    prop.v.model = 9;
    assert(std::string(GetWorldModelName(&prop)).empty());
    prop.v.model = 11;
    assert(std::string(GetWorldModelName(&prop)) == "c4.mdl");
    assert(SetEntityAction(33, TEAM_COUNTER, 1));
    assert(GetTeam(&prop) == TEAM_COUNTER);
    ++prop.serialnumber;
    assert(GetTeam(&prop) != TEAM_COUNTER);

    CenterPrint("%s", "100% ready");
    assert(consoleText.find("100% ready") != std::string::npos);
    const std::string longLine(5000, 'x');
    CenterPrint("%s", longLine.c_str());
    assert(consoleText.size() <= 3072);
    g_functionTable.pfnServerDeactivate = []() {};
    ServerDeactivate();
    assert(g_clients[31].ent == nullptr && !engine->GetClientByIndex(31).IsPlayer());
}

void TestEnemyCapacityAndTraceRecovery()
{
    SetEntityAction(-1, -1, -1);
    Bot bot(nullptr, 50, 0, 0, 0);
    bot.pev = &edicts[32].v;
    bot.pev->origin = Vector{};
    bot.m_team = TEAM_COUNTER;
    for (int i = 33; i < ARRAYSIZE_HLSDK(edicts); ++i)
    {
        edicts[i].free = false;
        edicts[i].v.health = 10.0f;
        edicts[i].v.takedamage = DAMAGE_YES;
        edicts[i].v.origin = Vector(static_cast<float>(ARRAYSIZE_HLSDK(edicts) - i), 0.0f, 0.0f);
        assert(SetEntityAction(i, TEAM_TERRORIST, 1));
    }
    BotSafetyChecks::RefreshEnemies(bot);
    assert(bot.m_checkEnemy[0] == &edicts[ARRAYSIZE_HLSDK(edicts) - 1]);
    assert(bot.m_checkEnemyDistance[checkEnemyNum - 1] == SquaredF(static_cast<float>(checkEnemyNum)));
    for (int i = 33; i < ARRAYSIZE_HLSDK(edicts); ++i)
        edicts[i].free = true;
    BotSafetyChecks::RefreshEnemies(bot);
    assert(bot.m_checkEnemy[0] == nullptr);

    const auto previousHull = g_engfuncs.pfnTraceHull;
    const auto previousLine = g_engfuncs.pfnTraceLine;
    g_engfuncs.pfnTraceHull = [](const float*, const float*, int, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 0.5f;
    };
    assert(BotSafetyChecks::Toss(bot, Vector(0.0f, 0.0f, 40.0f), Vector(300.0f, 0.0f, 40.0f)) == nullvec);
    g_engfuncs.pfnTraceLine = [](const float*, const float*, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 1.0f;
    };
    g_engfuncs.pfnPointContents = [](const float*) { return CONTENTS_EMPTY; };
    const Vector source(268435456.0f, 0.0f, 0.0f);
    const Vector destination(268435488.0f, 0.0f, 0.0f);
    assert(!g_waypoint->IsNodeReachable(source, destination));
    assert(!g_waypoint->IsNodeReachableWithJump(source, destination, 0));
    g_engfuncs.pfnTraceHull = previousHull;
    g_engfuncs.pfnTraceLine = previousLine;
    SetEntityAction(-1, -1, -1);
}

void TestConfiguredBreakables()
{
    static const char classNames[] = "\0sandbag\0zp_mine\0info_target";
    const auto previousStrings = gameGlobals.pStringBase;
    const auto previousHull = g_engfuncs.pfnTraceHull;
    const auto previousMakeVectors = g_engfuncs.pfnMakeVectors;
    const auto previousClassList = ebot_breakable_classnames.m_eptr;
    const auto previousEnemyOnlyClassList = ebot_breakable_enemy_only_classnames.m_eptr;
    const auto previousVersion = g_gameVersion;
    const auto previousRoundEnded = g_roundEnded;
    auto& prop = edicts[33];
    const edict_t previousProp = prop;
    const edict_t previousBot = edicts[32];
    auto& owner = edicts[1];
    const edict_t previousOwner = owner;
    const int previousOwnerTeam = g_clients[0].team;

    gameGlobals.pStringBase = classNames;
    g_gameVersion = CSVER_CSTRIKE;
    char classes[] = "sandbag, \t zp_mine, ";
    char prefixOnly[] = "sandbag_extra";
    char genericClass[] = "info_target";
    char emptyList[] = "";
    char enemyOnlyClasses[] = " sandbag,  ";
    cvar_t classList{};
    classList.string = classes;
    ebot_breakable_classnames.m_eptr = &classList;
    cvar_t enemyOnlyClassList{};
    enemyOnlyClassList.string = emptyList;
    ebot_breakable_enemy_only_classnames.m_eptr = &enemyOnlyClassList;

    Bot waypointBot(nullptr, 50, 0, 0, 0);
    waypointBot.pev = &edicts[32].v;
    waypointBot.pev->origin = Vector(0.0f, 0.0f, 36.0f);
    waypointBot.m_team = TEAM_TERRORIST;
    BotSafetyChecks::SetDestination(waypointBot, Vector(96.0f, 0.0f, 36.0f));
    const auto canAttack = [&](edict_t* target) { return BotSafetyChecks::CanAttackBreakable(waypointBot, target); };

    prop.free = false;
    prop.serialnumber = 1;
    prop.v.classname = 1;
    prop.v.origin = Vector(32.0f, 0.0f, 36.0f);
    prop.v.solid = SOLID_BBOX;
    prop.v.health = 100.0f;
    prop.v.takedamage = DAMAGE_YES;
    assert(canAttack(&prop));
    assert(!canAttack(nullptr));
    classList.string = prefixOnly;
    assert(!canAttack(&prop));
    classList.string = emptyList;
    assert(!canAttack(&prop));
    classList.string = classes;
    prop.v.classname = sizeof("\0sandbag");
    assert(canAttack(&prop));
    prop.v.classname = sizeof("\0sandbag\0zp_mine");
    assert(!canAttack(&prop));
    classList.string = genericClass;
    assert(canAttack(&prop));
    classList.string = classes;
    prop.v.classname = 1;
    prop.v.solid = SOLID_TRIGGER;
    assert(!canAttack(&prop));
    prop.v.solid = SOLID_BBOX;
    prop.v.takedamage = DAMAGE_NO;
    assert(!canAttack(&prop));
    prop.v.takedamage = DAMAGE_YES;
    prop.v.health = 3001.0f;
    assert(!canAttack(&prop));
    prop.v.health = 100.0f;
    prop.v.flags = FL_KILLME;
    assert(!canAttack(&prop));
    prop.v.flags = 0;
    prop.v.owner = nullptr;
    prop.v.team = 0;

    enemyOnlyClassList.string = enemyOnlyClasses;
    assert(!canAttack(&prop));
    prop.v.team = 2;
    assert(canAttack(&prop));
    classList.string = emptyList;
    assert(canAttack(&prop));
    classList.string = classes;

    int ownerPrivateData[OFFSET_TEAM + 1]{};
    ownerPrivateData[OFFSET_TEAM] = 1;
    owner.free = false;
    owner.v.flags = FL_CLIENT;
    owner.pvPrivateData = ownerPrivateData;
    prop.v.owner = &owner;
    assert(!canAttack(&prop));
    ownerPrivateData[OFFSET_TEAM] = 2;
    prop.v.team = 1;
    assert(canAttack(&prop));
    owner.free = true;
    assert(!canAttack(&prop));
    owner.free = false;

    static bool blocksDirect;
    static bool detourAvailable;
    blocksDirect = false;
    detourAvailable = false;
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 1.0f;
        if (end[0] == start[0] && end[1] == start[1])
        {
            if (end[2] >= start[2])
                return;
            trace->vecPlaneNormal.z = 1.0f;
            trace->pHit = edicts;
        }
        else if (blocksDirect && (!detourAvailable || end[1] == start[1]))
            trace->pHit = &edicts[33];
        else
            return;
        trace->flFraction = 0.5f;
        trace->vecEndPos = Vector((start[0] + end[0]) * 0.5f, (start[1] + end[1]) * 0.5f, (start[2] + end[2]) * 0.5f);
    };

    waypointBot.CheckTouchEntity(&prop);
    assert(waypointBot.GetCurrentTaskID() == TASK_NORMAL);
    blocksDirect = true;
    ownerPrivateData[OFFSET_TEAM] = 1;
    waypointBot.CheckTouchEntity(&prop);
    assert(waypointBot.GetCurrentTaskID() == TASK_NORMAL);
    ownerPrivateData[OFFSET_TEAM] = 2;
    waypointBot.CheckTouchEntity(&prop);
    assert(waypointBot.GetCurrentTaskID() == TASK_DESTROYBREAKABLE);
    assert(BotSafetyChecks::HasLiveBreakable(waypointBot));
    ownerPrivateData[OFFSET_TEAM] = 1;
    assert(!BotSafetyChecks::HasLiveBreakable(waypointBot));
    ownerPrivateData[OFFSET_TEAM] = 2;
    ++prop.serialnumber;
    assert(!BotSafetyChecks::HasLiveBreakable(waypointBot));

    g_engfuncs.pfnMakeVectors = [](const float*) { gameGlobals.v_forward = Vector(1.0f, 0.0f, 0.0f); };
    g_roundEnded = false;
    Bot localBot(nullptr, 50, 0, 0, 0);
    localBot.pev = &edicts[32].v;
    localBot.pev->flags = FL_ONGROUND;
    localBot.pev->maxspeed = 250.0f;
    localBot.m_team = TEAM_TERRORIST;
    localBot.m_currentWeapon = WEAPON_KNIFE;
    BotSafetyChecks::StartLocalZombie(localBot);
    detourAvailable = true;
    BeginLocalNavigationUpdate(true);
    BotSafetyChecks::ThinkLocal(localBot);
    assert(!BotSafetyChecks::HasLiveBreakable(localBot));
    assert(!(localBot.pev->button & (IN_ATTACK | IN_ATTACK2)));
    detourAvailable = false;
    prop.v.origin.x = 96.0f;
    ownerPrivateData[OFFSET_TEAM] = 1;
    BeginLocalNavigationUpdate(true);
    BotSafetyChecks::ThinkLocal(localBot);
    assert(!BotSafetyChecks::HasLiveBreakable(localBot));
    assert(!(localBot.pev->button & (IN_ATTACK | IN_ATTACK2)));
    ownerPrivateData[OFFSET_TEAM] = 2;
    BeginLocalNavigationUpdate(true);
    BotSafetyChecks::ThinkLocal(localBot);
    assert(BotSafetyChecks::HasLiveBreakable(localBot));
    assert(localBot.pev->button & IN_ATTACK);
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::Never));
    assert(!BotSafetyChecks::HasLiveBreakable(localBot));
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::TerroristsOnly));
    assert(BotSafetyChecks::HasLiveBreakable(localBot));
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::CounterTerroristsOnly));
    assert(!BotSafetyChecks::HasLiveBreakable(localBot));
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::EnemyOnly));
    assert(BotSafetyChecks::HasLiveBreakable(localBot));
    ++prop.serialnumber;
    assert(GetEntityBreakableRule(&prop) == EntityBreakableRule::Default);
    classList.string = emptyList;
    enemyOnlyClassList.string = emptyList;
    assert(!canAttack(&prop));
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::EitherTeam));
    assert(canAttack(&prop));
    assert(SetEntityBreakableRule(&prop, EntityBreakableRule::Default));
    assert(!canAttack(&prop));
    prop.free = true;
    assert(!BotSafetyChecks::HasLiveBreakable(localBot));

    g_roundEnded = previousRoundEnded;
    g_gameVersion = previousVersion;
    ebot_breakable_classnames.m_eptr = previousClassList;
    ebot_breakable_enemy_only_classnames.m_eptr = previousEnemyOnlyClassList;
    gameGlobals.pStringBase = previousStrings;
    g_engfuncs.pfnTraceHull = previousHull;
    g_engfuncs.pfnMakeVectors = previousMakeVectors;
    prop = previousProp;
    edicts[32] = previousBot;
    owner = previousOwner;
    g_clients[0].team = previousOwnerTeam;
}

void TestMapLaserAvoidance()
{
    auto& beam = edicts[33];
    auto& startAnchor = edicts[34];
    auto& endAnchor = edicts[35];
    const edict_t previousBeam = beam;
    const edict_t previousStart = startAnchor;
    const edict_t previousEnd = endAnchor;
    const edict_t previousBot = edicts[32];
    const auto previousFinder = g_engfuncs.pfnFindEntityByString;
    const auto previousHull = g_engfuncs.pfnTraceHull;
    const auto previousMakeVectors = g_engfuncs.pfnMakeVectors;
    const auto previousCvar = ebot_avoid_map_lasers.m_eptr;
    const float previousTime = gameGlobals.time;
    cvar_t enabled{};
    enabled.value = 1.0f;
    ebot_avoid_map_lasers.m_eptr = &enabled;
    g_engfuncs.pfnFindEntityByString = [](edict_t* after, const char*, const char* name) -> edict_t* {
        return after == nullptr && strcmp(name, "env_laser") == 0 ? &edicts[33] : edicts;
    };
    g_engfuncs.pfnMakeVectors = [](const float*) {
        gameGlobals.v_forward = Vector(1.0f, 0.0f, 0.0f);
        gameGlobals.v_right = Vector(0.0f, -1.0f, 0.0f);
    };
    static bool blockedByCeiling;
    blockedByCeiling = false;
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 1.0f;
        if (start[0] == end[0] && start[1] == end[1] && start[2] > end[2])
        {
            trace->flFraction = 0.5f;
            trace->vecPlaneNormal.z = 1.0f;
        }
        else if (blockedByCeiling)
            trace->flFraction = 0.5f;
    };

    beam.free = false;
    beam.serialnumber = 1;
    beam.v.flags = FL_CUSTOMENTITY;
    beam.v.effects = 0;
    beam.v.dmg = 100.0f;
    beam.v.nextthink = gameGlobals.time + 0.1f;
    beam.v.modelindex = 1;
    beam.v.rendermode = 0;
    beam.v.origin = Vector(80.0f, -64.0f, 60.0f);
    beam.v.angles = Vector(80.0f, 64.0f, 60.0f);
    const Vector feet(0.0f, 0.0f, 0.0f);
    const Vector across(120.0f, 0.0f, 0.0f);
    ResetMapLasers();
    UpdateMapLasers();
    assert(MapLaserBlocksMovement(feet, across, false));
    assert(!MapLaserBlocksMovement(feet, across, true));
    assert(!MapLaserBlocksMovement(Vector(0.0f, 120.0f, 0.0f), Vector(120.0f, 120.0f, 0.0f), false));
    assert(!MapLaserBlocksMovement(Vector(80.0f, 0.0f, 0.0f), across, false, true));
    Path from{}, to{}, detour{};
    from.origin = Vector(0.0f, 0.0f, 36.0f);
    to.origin = Vector(120.0f, 0.0f, 36.0f);
    detour.origin = Vector(0.0f, 120.0f, 36.0f);
    assert(MapLaserWaypointCost(from, to) > MapLaserWaypointCost(from, detour));

    Bot bot(nullptr, 50, 0, 0, 0);
    bot.pev = &edicts[32].v;
    bot.pev->flags = FL_ONGROUND;
    bot.pev->movetype = MOVETYPE_WALK;
    bot.pev->waterlevel = 0;
    bot.pev->origin = from.origin;
    bot.pev->maxspeed = 250.0f;
    bot.pev->gravity = 1.0f;
    bot.pev->oldbuttons = 0;
    bot.pev->velocity = Vector{};
    float forward = 250.0f;
    float strafe = 0.0f;
    int buttons = IN_FORWARD;
    BotSafetyChecks::PlanLaserMove(bot, forward, strafe, buttons);
    assert((buttons & IN_DUCK) && !(buttons & IN_JUMP) && forward == 0.0f);
    bot.pev->flags |= FL_DUCKING;
    bot.pev->origin.z = 18.0f;
    buttons = IN_FORWARD;
    forward = 250.0f;
    BotSafetyChecks::PlanLaserMove(bot, forward, strafe, buttons);
    assert((buttons & IN_DUCK) && forward == 250.0f);

    beam.v.origin.z = beam.v.angles.z = 18.0f;
    bot.pev->flags = FL_ONGROUND;
    bot.pev->origin.z = 36.0f;
    bot.pev->velocity.x = 250.0f;
    buttons = IN_FORWARD;
    UpdateMapLasers();
    BotSafetyChecks::PlanLaserMove(bot, forward, strafe, buttons);
    assert((buttons & IN_JUMP) && !(buttons & IN_DUCK) && forward == 250.0f);
    blockedByCeiling = true;
    buttons = IN_FORWARD | IN_ATTACK;
    BotSafetyChecks::PlanLaserMove(bot, forward, strafe, buttons);
    assert(forward == 0.0f && (buttons & IN_ATTACK) && !(buttons & (IN_JUMP | IN_FORWARD)));

    beam.v.effects = EF_NODRAW;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    beam.v.effects = 0;
    beam.v.dmg = 0.0f;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    beam.v.dmg = 100.0f;
    beam.v.nextthink = 0.0f;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    beam.v.nextthink = gameGlobals.time + 0.1f;

    startAnchor.free = false;
    endAnchor.free = false;
    startAnchor.v.origin = beam.v.origin;
    endAnchor.v.origin = beam.v.angles;
    beam.v.rendermode = 2;
    beam.v.sequence = 34;
    beam.v.skin = 35;
    beam.v.owner = &startAnchor;
    beam.v.aiment = &endAnchor;
    UpdateMapLasers();
    assert(MapLaserBlocksMovement(feet, across, false));
    endAnchor.free = true;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    endAnchor.free = false;
    ++beam.serialnumber;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    gameGlobals.time += 1.0f;
    UpdateMapLasers();
    assert(MapLaserBlocksMovement(feet, across, false));
    enabled.value = 0.0f;
    UpdateMapLasers();
    assert(!MapLaserBlocksMovement(feet, across, false));
    assert(!SetPluginLaserHazard(&beam, beam.v.origin, beam.v.origin, HAZARD_TEAM_BOTH, false));
    assert(!SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, -1, false));
    assert(!SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, HAZARD_TEAM_CT, true));
    assert(SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, HAZARD_TEAM_CT, false));
    UpdateMapLasers();
    assert(GetActiveMapLaserCount() == 0 && GetActivePluginLaserHazardCount() == 1);
    assert(!MapLaserBlocksMovement(feet, across, false, false, HAZARD_TEAM_T));
    assert(MapLaserBlocksMovement(feet, across, false, false, HAZARD_TEAM_CT));
    assert(SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, 0, true));
    UpdateMapLasers();
    assert(GetActivePluginLaserHazardCount() == 0);
    assert(SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, HAZARD_TEAM_BOTH, true));
    ++beam.serialnumber;
    UpdateMapLasers();
    assert(GetActivePluginLaserHazardCount() == 0);
    assert(!RemovePluginLaserHazard(&beam));
    assert(SetPluginLaserHazard(&beam, beam.v.origin, beam.v.angles, HAZARD_TEAM_BOTH, false));
    assert(RemovePluginLaserHazard(&beam));
    UpdateMapLasers();
    assert(GetActivePluginLaserHazardCount() == 0);

    ResetMapLasers();
    ClearPluginLaserHazards();
    const auto savedLine = g_engfuncs.pfnTraceLine;
    const auto savedStrings = gameGlobals.pStringBase;
    const auto savedRound = g_roundEnded;
    const auto savedEnvironment = ebot_environment.m_eptr;
    const auto savedGrenades = ebot_grenade_awareness.m_eptr;
    enabled.value = 1;
    ebot_environment.m_eptr = ebot_grenade_awareness.m_eptr = &enabled;
    gameGlobals.pStringBase = "\0models/w_hegrenade.mdl";
    gameGlobals.time = 10;
    g_roundEnded = false;
    g_engfuncs.pfnFindEntityByString = [](edict_t* after, const char*, const char* name) -> edict_t* {
        if (after) return edicts;
        if (!strcmp(name,"grenade")) return &edicts[33];
        if (!strcmp(name,"trigger_hurt")) return &edicts[34];
        return edicts;
    };
    g_engfuncs.pfnTraceLine = [](const float*,const float*,int,edict_t*,TraceResult* tr) {
        *tr = TraceResult{};
        tr->flFraction = 1;
    };
    beam.v = entvars_t{};
    beam.free = false;
    beam.v.model = 1;
    beam.v.dmgtime = 11;
    beam.v.origin = Vector(100,0,36);
    beam.v.flags = FL_ONGROUND;
    startAnchor.free = false;
    startAnchor.v = entvars_t{};
    startAnchor.v.solid = SOLID_TRIGGER;
    startAnchor.v.dmg = 100;
    startAnchor.v.absmin = Vector(55,-30,0);
    startAnchor.v.absmax = Vector(58,30,72);
    UpdateDangerScan();
    assert(DangerousGround(from.origin,Vector(240,0,36),false));
    assert(!DangerousGround(Vector(57,0,36),from.origin,false));
    BeginLocalNavigationUpdate();
    BotSafetyChecks::TestDodge(bot, true);
    blockedByCeiling = false;
    BotSafetyChecks::TestDodge(bot, false);
    assert(DamageTriggerCost(from,to) > DamageTriggerCost(from,detour));
    enabled.value = 0;
    assert(DamageTriggerCost(from,to) == 0);
    enabled.value = 1;
    BotSafetyChecks::TestEscape(bot, blockedByCeiling);
    UpdateDangerScan(); // grenade has expired
    BotSafetyChecks::TestCrossing(bot, blockedByCeiling);
    startAnchor.v.absmin.y = -8;
    startAnchor.v.absmax.y = 8;
    gameGlobals.time += 0.11f;
    UpdateDangerScan();
    BotSafetyChecks::TestHazardDetour(bot);
    BotSafetyChecks::TestPlatform(bot, endAnchor);
    startAnchor.v.solid = SOLID_NOT;
    gameGlobals.time += 2;
    UpdateDangerScan();
    assert(!DangerousGround(from.origin,to.origin,false));
    assert(DamageTriggerCost(from,to) == 0);
    ResetDangerScan();
    g_engfuncs.pfnTraceLine = savedLine;
    gameGlobals.pStringBase = savedStrings;
    g_roundEnded = savedRound;
    ebot_environment.m_eptr = savedEnvironment;
    ebot_grenade_awareness.m_eptr = savedGrenades;
    gameGlobals.time = previousTime;
    ebot_avoid_map_lasers.m_eptr = previousCvar;
    g_engfuncs.pfnFindEntityByString = previousFinder;
    g_engfuncs.pfnTraceHull = previousHull;
    g_engfuncs.pfnMakeVectors = previousMakeVectors;
    beam = previousBeam;
    startAnchor = previousStart;
    endAnchor = previousEnd;
    edicts[32] = previousBot;
}

std::vector<std::vector<int>> amxxEvents;

int TestRegisterAmxxForward(const char* name, Amxx::ForwardExecType type, ...)
{
    assert(type == Amxx::IgnoreReturn);
    if (strcmp(name, "ebot_on_bot_spawn") && strcmp(name, "ebot_on_bot_process_changed") &&
        strcmp(name, "ebot_on_bot_stuck"))
        return -1;
    const int id = strcmp(name, "ebot_on_bot_spawn") == 0 ? 1 :
        (strcmp(name, "ebot_on_bot_process_changed") == 0 ? 2 : 3);
    va_list args;
    va_start(args, type);
    const int count = id == 2 ? 3 : 1;
    for (int index = 0; index < count; ++index)
        assert(va_arg(args, int) == Amxx::CellParam);
    assert(va_arg(args, int) == Amxx::EndParams);
    va_end(args);
    return id;
}

int TestExecuteAmxxForward(int id, ...)
{
    va_list args;
    va_start(args, id);
    std::vector<int> event{id, va_arg(args, int)};
    if (id == 2)
    {
        event.push_back(va_arg(args, int));
        event.push_back(va_arg(args, int));
    }
    va_end(args);
    amxxEvents.push_back(event);
    return 0;
}

void TestAmxxNativeBoundary()
{
    int version = 3;
    Amxx::ModuleInfo info{};
    assert(AMXX_Query(&version, &info) == 1 && version == 4);
    assert(AMXX_Query(&version, &info) == 0 && info.library != nullptr && std::string(info.library) == "ebot");
    assert(AMXX_Query(nullptr, &info) == 2);
    assert(AMXX_Attach([](const char*) -> void* { return nullptr; }) == 3);

    static Amxx::NativeInfo* natives;
    static int addressCalls;
    addressCalls = 0;
    const auto request = [](const char* name) -> void* {
        if (strcmp(name, "AddNatives") == 0)
        {
            return reinterpret_cast<void*>(+[](Amxx::NativeInfo* table) {
                natives = table;
                return 1;
            });
        }
        if (strcmp(name, "GetAmxAddr") == 0)
        {
            return reinterpret_cast<void*>(+[](Amxx::Vm* vm, Amxx::Cell address) {
                ++addressCalls;
                return reinterpret_cast<Amxx::Cell*>(vm->data + address);
            });
        }
        if (strcmp(name, "RegisterForward") == 0)
            return reinterpret_cast<void*>(&TestRegisterAmxxForward);
        if (strcmp(name, "ExecuteForward") == 0)
            return reinterpret_cast<void*>(&TestExecuteAmxxForward);
        return nullptr;
    };
    assert(AMXX_Attach(request) == 0);
    int nativeCount = 0;
    for (const Amxx::NativeInfo* entry = natives; entry->name != nullptr; ++entry)
        ++nativeCount;
    assert(nativeCount == 110);
    const auto find = [](const char* name) -> Amxx::Native {
        for (const Amxx::NativeInfo* entry = natives; entry->name != nullptr; ++entry)
        {
            if (strcmp(entry->name, name) == 0)
                return entry->function;
        }
        return nullptr;
    };
    const auto isRunning = find("is_ebot_running");
    const auto findNearest = find("ebot_find_nearest_waypoint");
    const auto isBot = find("is_user_ebot");
    Amxx::Cell data[12]{};
    Amxx::Vm vm{};
    vm.data = reinterpret_cast<unsigned char*>(data);
    vm.hea = 12;
    vm.stk = 40;
    vm.stp = sizeof(data);
    Amxx::Cell empty[]{0};
    assert(isRunning(&vm, empty) == 0);
    SetAmxxBotRunning(true);
    assert(isRunning(&vm, empty) == 1);
    assert(find("ebot_get_api_version")(&vm, empty) == 2);
    Amxx::Cell capabilities[]{4, 31};
    assert(find("ebot_has_capability")(&vm, capabilities) == 1);
    capabilities[1] = 32;
    assert(find("ebot_has_capability")(&vm, capabilities) == 0);
    BeginPathFrame();
    for (int n = 0; n < 6; ++n)
        assert(TakePathSearch());
    assert(!TakePathSearch());
    EndPathFrame();
    assert(TakePathSearch());

    Amxx::Cell badArguments[]{4, INT_MAX, 0};
    assert(findNearest(&vm, badArguments) == -1);
    assert(isBot(&vm, badArguments) == 0);
    Amxx::Cell args[]{8, 0, 0};
    for (Amxx::Cell offset : {-4, 2, 4, 12, 36, 40, INT_MAX})
    {
        args[1] = offset;
        assert(findNearest(&vm, args) == -1);
    }
    assert(addressCalls == 0);
    args[1] = 0;
    findNearest(&vm, args);
    assert(addressCalls == 1);

    auto& entity = edicts[32];
    const edict_t saved = entity;
    Bot* const previousBot = g_botManager->m_bots[31];
    Bot bot(nullptr, 50, 0, 0, 0);
    entity.free = false;
    entity.v.flags = FL_FAKECLIENT;
    entity.v.health = 100.0f;
    entity.v.deadflag = DEAD_NO;
    entity.v.movetype = MOVETYPE_WALK;
    entity.serialnumber = 132;
    BotSafetyChecks::AssignBotEdict(bot, entity);
    g_botManager->m_bots[31] = &bot;
    bot.m_isAlive = true;
    bot.m_personality = PERSONALITY_CAREFUL;
    bot.m_baseAgressionLevel = 0.31f;
    bot.m_baseFearLevel = 0.87f;

    const auto assignProfile = find("ebot_set_behavior_profile");
    const auto getProfile = find("ebot_get_behavior_profile");
    Amxx::Cell botArgs[]{4, 32};
    Amxx::Cell profileArgs[]{8, 32, static_cast<Amxx::Cell>(BotBehaviorProfile::Aggressive)};
    assert(assignProfile(&vm, profileArgs) == 1);
    assert(bot.m_personality == PERSONALITY_RUSHER && getProfile(&vm, botArgs) == profileArgs[2]);
    profileArgs[2] = static_cast<Amxx::Cell>(BotBehaviorProfile::Support);
    assert(assignProfile(&vm, profileArgs) == 1);
    assert(bot.m_personality == PERSONALITY_NORMAL && getProfile(&vm, botArgs) == profileArgs[2]);
    profileArgs[2] = 99;
    assert(assignProfile(&vm, profileArgs) == 0);
    assert(assignProfile(&vm, botArgs) == 1);
    assert(bot.m_personality == PERSONALITY_CAREFUL && bot.m_baseAgressionLevel == 0.31f && bot.m_baseFearLevel == 0.87f);

    AMXX_PluginsLoaded();
    amxxEvents.clear();
    Amxx::Vm otherVm = vm;
    Amxx::Cell order[]{16, 32, 0, 0x42000000, 0x41200000};
    const auto start = find("ebot_set_move_goal");
    const auto first = start(&vm, order);
    assert(first > 0);
    const auto second = start(&otherVm, order);
    assert(second > 0 && first != second);
    Amxx::Cell cancel[]{8, 32, second};
    assert(find("ebot_clear_move_goal")(&vm, cancel) == 0);
    assert(find("ebot_clear_move_goal")(&otherVm, cancel) == 1);
    order[3] = 0x7fc00000;
    assert(start(&vm, order) == 0);
    Amxx::Cell zone[]{16, 0, 0x42000000, HAZARD_TEAM_T, 0x41200000};
    const auto zoneId = find("ebot_register_avoid_zone")(&vm, zone);
    assert(zoneId > 0);
    const Vector outside(-80, 0, 0);
    assert(ZoneBlocks(outside, Vector{}, HAZARD_TEAM_T));
    assert(!ZoneBlocks(outside, Vector{}, HAZARD_TEAM_CT));
    assert(!ZoneBlocks(Vector{}, outside, HAZARD_TEAM_T));
    Amxx::Cell remove[]{4, zoneId};
    assert(!find("ebot_remove_avoid_zone")(&otherVm, remove));
    assert(find("ebot_remove_avoid_zone")(&vm, remove));
    assert(!HasAvoidZones());
    BotSafetyChecks::EmitEvents(bot);
    BotSafetyChecks::EmitEvents(bot);
    BotSafetyChecks::SetStuck(bot, true);
    BotSafetyChecks::EmitEvents(bot);
    BotSafetyChecks::EmitEvents(bot);
    const auto forceProcess = find("ebot_force_current_process");
    Amxx::Cell pauseArgs[]{8, 32, 1};
    assert(forceProcess(&vm, pauseArgs) == 1);
    BotSafetyChecks::EmitEvents(bot);
    BotSafetyChecks::SetStuck(bot, false);
    BotSafetyChecks::EmitEvents(bot);
    BotSafetyChecks::SetStuck(bot, true);
    BotSafetyChecks::EmitEvents(bot);
    assert((amxxEvents == std::vector<std::vector<int>>{{1, 32}, {3, 32}, {2, 32, 0, 1}, {3, 32}}));
    g_botManager->m_bots[31] = previousBot;
    entity = saved;
    SetAmxxBotRunning(false);
    assert(isRunning(&vm, empty) == 0);
    assert(findNearest(&vm, badArguments) == -1);
    assert(AMXX_Detach() == 0);

    SetAmxxBotRunning(true);
    assert(AMXX_Attach(request) == 0);
    assert(isRunning(&vm, empty) == 1);
    assert(AMXX_Detach() == 0);
    assert(AMXX_Attach(request) == 0);
    assert(isRunning(&vm, empty) == 1);
    assert(AMXX_Detach() == 0);
    SetAmxxBotRunning(false);
}

void TestWaypointTeleport()
{
    namespace fs = std::filesystem;
    const fs::path directory = "cstrike/addons/ebot/waypoints";
    const fs::path fileName = directory / "zm_foda.ewp";
    fs::create_directories(directory);
    assert(!fs::exists(fileName));

    WaypointHeader header{};
    strcpy(header.header, FH_WAYPOINT_NEW);
    strcpy(header.mapName, "zm_foda");
    header.fileVersion = FV_WAYPOINT;
    header.pointNumber = 8;

    Path waypoint{};
    for (auto& link : waypoint.index)
        link = -1;

    File file;
    assert(file.Open(fileName.string().c_str(), "wb"));
    assert(file.Write(&header, sizeof(header)) == 1);
    for (int i = 0; i < header.pointNumber; ++i)
    {
        waypoint.origin = Vector(64.0f + 100.0f * i, 96.25f, 128.0f);
        waypoint.flags = i == 0 ? WAYPOINT_CROUCH | WAYPOINT_GOAL : 0;
        waypoint.index[0] = i == 0 ? 1 : -1;
        assert(file.Write(&waypoint, sizeof(waypoint)) == 1);
    }
    file.Close();
    assert(g_waypoint->Load() && g_numWaypoints == 8);

    edict_t& admin = edicts[1];
    edict_t& otherPlayer = edicts[2];
    for (edict_t* player : {&admin, &otherPlayer})
    {
        player->free = false;
        player->v.flags = FL_CLIENT | FL_ONGROUND;
        player->v.health = 100.0f;
        player->v.deadflag = DEAD_NO;
    }
    admin.v.velocity.x = 100.0f;
    admin.v.basevelocity.x = 20.0f;
    admin.v.clbasevelocity.x = 10.0f;
    admin.v.groundentity = &edicts[0];

    static char passwordText[] = "waypoint-test-admin";
    cvar_t password{};
    password.string = passwordText;
    cvar_t* savedPassword = ebot_password.m_eptr;
    ebot_password.m_eptr = &password;
    g_engfuncs.pfnGetInfoKeyBuffer = [](edict_t* player) -> char* {
        return player == &edicts[1] ? passwordText : nullptr;
    };
    g_engfuncs.pfnInfoKeyValue = [](char* info, char*) { return info; };
    g_engfuncs.pfnClientPrintf = [](edict_t* player, PRINT_TYPE, const char* text) {
        assert(player == &edicts[1]);
        consoleText = text;
    };
    g_functionTable.pfnClientCommand = [](edict_t*) {};

    static const char* arguments[] = {"ebot", "wp", "teleport", "0", ""};
    static bool blocked = false;
    static int hullTraced = -1;
    static int moves = 0;
    g_engfuncs.pfnCmd_Argv = [](int index) -> const char* {
        return index >= 0 && index < ARRAYSIZE_HLSDK(arguments) ? arguments[index] : "";
    };
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int ignoreMonsters,
        int hull, edict_t* player, TraceResult* trace) {
        assert(player == &edicts[1] && !ignoreMonsters);
        assert(start[1] == 96.25f && start[2] == 128.0f);
        assert(start[0] == end[0] && start[1] == end[1] && start[2] == end[2]);
        hullTraced = hull;
        trace->fStartSolid = blocked;
        trace->flFraction = blocked ? 0.0f : 1.0f;
    };
    g_engfuncs.pfnSetOrigin = [](edict_t* player, const float* origin) {
        assert(player == &edicts[1]);
        player->v.origin = Vector(origin[0], origin[1], origin[2]);
        ++moves;
    };

    CommandHandler();
    assert(moves == 0 && consoleText.find("in-game admin") != std::string::npos);
    ClientCommand(&otherPlayer);
    assert(moves == 0 && hullTraced == -1);
    for (const char* input : {"", "-1", "0junk", "8", "999999999999999999999"})
    {
        arguments[3] = input;
        ClientCommand(&admin);
        assert(moves == 0 && hullTraced == -1);
    }

    arguments[3] = "0";
    admin.v.deadflag = DEAD_DEAD;
    ClientCommand(&admin);
    assert(moves == 0 && hullTraced == -1 && consoleText.find("must be alive") != std::string::npos);
    admin.v.deadflag = DEAD_NO;

    blocked = true;
    ClientCommand(&admin);
    assert(moves == 0 && hullTraced == human_hull && admin.v.velocity.x == 100.0f);
    assert(consoleText.find("blocked") != std::string::npos);

    blocked = false;
    admin.v.flags |= FL_DUCKING;
    ClientCommand(&admin);
    assert(moves == 1 && hullTraced == head_hull);
    assert(admin.v.origin.x == 64.0f && admin.v.origin.y == 96.25f && admin.v.origin.z == 128.0f);
    assert(admin.v.velocity.x == 0.0f && admin.v.basevelocity.x == 0.0f && admin.v.clbasevelocity.x == 0.0f);
    assert(admin.v.groundentity == nullptr && !(admin.v.flags & FL_ONGROUND));
    assert(!g_waypointOn && !g_editNoclip);

    const auto savedDedicatedServer = g_engfuncs.pfnIsDedicatedServer;
    g_engfuncs.pfnIsDedicatedServer = []() { return 0; };
    g_hostEntity = &admin;
    admin.v.flags &= ~FL_DUCKING;
    CommandHandler();
    assert(moves == 2 && hullTraced == human_hull);
    g_hostEntity = nullptr;
    g_engfuncs.pfnIsDedicatedServer = savedDedicatedServer;

    g_netMsg->SetId(NETMSG_SHOWMENU, 1);
    static int directionMessages = 0;
    static std::string menuPayload;
    g_engfuncs.pfnMessageBegin = [](int, int message, const float*, edict_t* player) {
        assert((message == 1 || message == SVC_TEMPENTITY) && player == &edicts[1]);
        if (message == SVC_TEMPENTITY)
            ++directionMessages;
    };
    g_engfuncs.pfnMessageEnd = []() {};
    g_engfuncs.pfnWriteByte = g_engfuncs.pfnWriteChar = g_engfuncs.pfnWriteShort = [](int) {};
    g_engfuncs.pfnWriteString = [](const char* text) { menuPayload += text; };
    g_engfuncs.pfnWriteCoord = [](float) {};
    g_engfuncs.pfnClientCommand = IgnoreClientSound;

    const auto select = [&](const char* key) {
        menuPayload.clear();
        arguments[0] = "menuselect";
        arguments[1] = key;
        ClientCommand(&admin);
    };
    const auto openWaypoints = [&]() {
        arguments[0] = "ebot";
        arguments[1] = "menu";
        ClientCommand(&admin);
        select("2");
        select("2");
    };
    Clients& client = g_clients[0];
    openWaypoints();
    assert(client.menu == &client.waypointMenu && !(client.menu->validSlots & (1 << 2)));
    select("1");
    assert(client.waypointMenuPage == 0 && strstr(client.waypointMenuText, "#0"));
    select("9");
    assert(client.waypointMenuPage == 1 && strstr(client.waypointMenuText, "#7"));
    select("1junk");
    select("2"); // An unused key on the second page.
    assert(moves == 2);
    assert(g_waypoint->Load());
    select("1");
    assert(moves == 2 && consoleText.find("Waypoints changed") != std::string::npos);
    select("1");
    assert(moves == 3 && admin.v.origin.x == 764.0f && client.menu == nullptr);

    openWaypoints();
    select("2");
    assert(client.keepWaypointMenuOpen && strstr(client.waypointMenuText, "Keep menu open"));
    select("1");
    select("1");
    assert(moves == 4 && admin.v.origin.x == 64.0f && client.menu == &client.waypointMenu);
    select("10");
    assert(client.waypointMenuPage == -1);

    select("4");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Inspection);
    assert(strstr(client.waypointMenuText, "Active waypoints: 8"));
    select("1");
    assert(consoleText.find("loaded nodes: 8") != std::string::npos);
    select("2");
    assert(consoleText.find("counter: 0") != std::string::npos);
    select("3");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Flags);
    assert(strstr(client.waypointMenuText, "unflagged (7)"));
    assert(strstr(client.waypointMenuText, "crouch (1)"));
    select("9");
    assert(client.waypointMenuPage == 1);
    select("8");
    assert(client.waypointMenuPage == 0);
    select("3"); // No lift waypoints.
    assert(client.waypointMenuScreen == WaypointMenuScreen::Results);
    assert(strstr(client.waypointMenuText, "No matching waypoints"));
    assert(client.waypointMenu.validSlots == (1 << 9));
    select("10");
    select("4"); // Browse crouch waypoints.
    assert(strstr(client.waypointMenuText, "crouch: 1"));
    select("1");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Details);
    assert(strstr(client.waypointMenuText, "Waypoint #0"));
    assert(strstr(client.waypointMenuText, "Origin: 64 96.25 128"));
    assert(menuPayload.find("Origin: 64 96.25 128") != std::string::npos);
    assert(menuPayload.find("\\r1.\\w Show direction") != std::string::npos);
    assert(strstr(client.waypointMenuText, "Flags: crouch, goal"));
    assert(strstr(client.waypointMenuText, "Outgoing links: #1"));
    const int savedArrow = g_modelIndexArrow;
    g_modelIndexArrow = 1;
    admin.v.origin.x = 90.0f;
    select("1");
    assert(directionMessages == 1 && client.waypointMenuScreen == WaypointMenuScreen::Details);
    g_modelIndexArrow = savedArrow;
    select("2");
    assert(moves == 5 && admin.v.origin.x == 64.0f);
    assert(g_waypoint->Load());
    select("2");
    assert(moves == 5 && client.waypointMenuScreen == WaypointMenuScreen::Results);
    assert(consoleText.find("Waypoints changed") != std::string::npos);
    select("10");
    select("10");
    select("4"); // Nearest waypoint.
    assert(client.waypointMenuScreen == WaypointMenuScreen::Details && client.inspectedWaypoint == 0);
    select("10");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Inspection);

    g_engfuncs.pfnIsDedicatedServer = []() { return 0; };
    g_hostEntity = &admin;
    g_engfuncs.pfnEmitSound = [](edict_t*, int, const char*, float, float, int, int) {};
    openWaypoints();
    select("3");
    select("5");
    assert(client.menu == &g_menus[12]);
    admin.v.origin.x = 1500.0f;
    admin.v.flags |= FL_DUCKING;
    select("1");
    assert(g_numWaypoints == 9 && client.menu == &g_menus[12]);
    select("10");
    assert(client.menu == nullptr);

    admin.v.origin.x = 64.0f;
    const auto openFlags = [&]() {
        arguments[0] = "ebot";
        arguments[1] = "wp";
        arguments[2] = "flags";
        ClientCommand(&admin);
    };
    openFlags();
    select("1");
    assert((g_waypoint->GetPath(0)->flags & WAYPOINT_FALLCHECK) && client.menu == &g_menus[13]);

    openWaypoints();
    select("2");
    assert(!client.keepWaypointMenuOpen && strstr(client.waypointMenuText, "Close menu"));
    openFlags();
    select("1");
    assert(!(g_waypoint->GetPath(0)->flags & WAYPOINT_FALLCHECK) && client.menu == nullptr);
    openWaypoints();
    select("3");
    select("5");
    admin.v.origin.x = 1800.0f;
    select("1");
    assert(g_numWaypoints == 10 && client.menu == nullptr);

    g_waypoint->Initialize();
    openWaypoints();
    select("4");
    select("4");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Inspection);
    assert(consoleText.find("No active waypoint") != std::string::npos);
    DisplayMenuToClient(&admin, nullptr);
    g_sgdWaypoint = true;
    admin.v.flags |= FL_ONGROUND;
    admin.v.button = IN_USE;
    g_waypoint->Think();
    gameGlobals.time += 1.1f;
    g_waypoint->Think();
    assert(client.menu == &g_menus[21]);
    select("10");
    gameGlobals.time += 1.1f;
    g_waypoint->Think();
    gameGlobals.time += 1.1f;
    g_waypoint->Think();
    assert(client.menu == nullptr); // Holding Use only opens the menu once.
    admin.v.button = 0;
    g_waypoint->Think();
    admin.v.button = IN_USE;
    g_waypoint->Think();
    gameGlobals.time += 1.1f;
    g_waypoint->Think();
    assert(client.menu == &g_menus[21]);
    select("10");
    admin.v.button = 0;
    g_sgdWaypoint = false;

    g_hostEntity = nullptr;
    g_engfuncs.pfnIsDedicatedServer = savedDedicatedServer;
    g_waypointOn = false;

    assert(g_waypoint->Load() && g_numWaypoints == 8);
    const uint32 draftBaseRevision = g_waypoint->GetActiveGraphRevision();
    const auto originalFileSize = fs::file_size(fileName);
    const auto waypointCommand = [&](edict_t& player, const char* group, const char* action, const char* index) {
        arguments[0] = "ebot";
        arguments[1] = "wp";
        arguments[2] = group;
        arguments[3] = action;
        arguments[4] = index;
        ClientCommand(&player);
    };
    const auto draftCommand = [&](edict_t& player, const char* action) {
        waypointCommand(player, "edit", action, "");
    };
    draftCommand(otherPlayer, "start");
    assert(!g_waypoint->GetDraftStatus(&otherPlayer).exists);
    CommandHandler();
    assert(!g_waypoint->GetDraftStatus(&admin).exists);
    assert(consoleText.find("in-game admin") != std::string::npos);

    openWaypoints();
    select("2"); // Keep the draft menu open after actions, including bound commands.
    select("5");
    assert(client.waypointMenuScreen == WaypointMenuScreen::Draft);
    select("1");
    assert(g_waypoint->GetDraftStatus(&admin).owned);
    assert(client.waypointMenuScreen == WaypointMenuScreen::Draft && strstr(client.waypointMenuText, "New waypoints: 0"));

    g_engfuncs.pfnGetInfoKeyBuffer = [](edict_t* player) -> char* {
        return (player == &edicts[1] || player == &edicts[2]) ? passwordText : nullptr;
    };
    g_engfuncs.pfnClientPrintf = [](edict_t* player, PRINT_TYPE, const char* msg) {
        assert(player == &edicts[1] || player == &edicts[2]);
        consoleText = msg;
    };
    draftCommand(otherPlayer, "discard");
    assert(g_waypoint->GetDraftStatus(&admin).owned && !g_waypoint->GetDraftStatus(&otherPlayer).owned);
    assert(consoleText.find("Another admin") != std::string::npos);

    admin.v.movetype = MOVETYPE_WALK;
    admin.v.flags &= ~FL_ONGROUND;
    draftCommand(admin, "place");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0);
    admin.v.flags |= FL_ONGROUND;
    admin.v.flags &= ~FL_DUCKING;
    admin.v.origin = Vector(350.0f, 200.0f, 128.0f);
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int ignoreMonsters,
        int hull, edict_t* player, TraceResult* trace) {
        assert(player == &edicts[1] && ignoreMonsters);
        assert(start[0] == end[0] && start[1] == end[1] && start[2] == end[2]);
        hullTraced = hull;
        trace->fStartSolid = blocked;
        trace->flFraction = blocked ? 0.0f : 1.0f;
    };
    blocked = true;
    select("2");
    assert(hullTraced == human_hull && g_waypoint->GetDraftStatus(&admin).placements == 0);
    assert(consoleText.find("clearance") != std::string::npos);
    blocked = false;
    select("2");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 1 && strstr(client.waypointMenuText, "New waypoints: 1"));
    draftCommand(admin, "place");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 1 && consoleText.find("already covers") != std::string::npos);
    admin.v.flags |= FL_DUCKING;
    admin.v.origin.x = 440.0f;
    draftCommand(admin, "place");
    assert(hullTraced == head_hull && g_waypoint->GetDraftStatus(&admin).placements == 2);
    assert(g_numWaypoints == 8 && g_waypoint->GetActivePath(8) == nullptr);
    assert(g_waypoint->GetActiveGraphRevision() == draftBaseRevision && fs::file_size(fileName) == originalFileSize);
    select("3");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 1 && g_waypoint->GetDraftStatus(&admin).canRedo);
    draftCommand(admin, "redo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 2 && !g_waypoint->GetDraftStatus(&admin).canRedo);
    draftCommand(admin, "preview");
    assert(consoleText.find("(440.0, 200.0, 128.0)") != std::string::npos);
    draftCommand(admin, "undo");
    draftCommand(admin, "place");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 2 && !g_waypoint->GetDraftStatus(&admin).canRedo);
    select("6");
    assert(!g_waypoint->GetDraftStatus(&admin).exists && g_numWaypoints == 8);

    draftCommand(admin, "start");
    assert(g_waypoint->Load() && !g_waypoint->GetDraftStatus(&admin).exists);
    draftCommand(admin, "start");
    assert(g_waypoint->GetDraftStatus(&admin).owned);
    g_functionTable.pfnClientDisconnect = [](edict_t*) {};
    ClientDisconnect(&admin);
    assert(!g_waypoint->GetDraftStatus(&admin).exists);
    draftCommand(admin, "start");
    assert(g_waypoint->GetDraftStatus(&admin).owned);
    ServerDeactivate();
    assert(!g_waypoint->GetDraftStatus(&admin).exists);

    static bool blockForward = false;
    static bool blockReverse = false;
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int, int hull, edict_t* player, TraceResult* trace) {
        assert(player == &edicts[1] && (hull == human_hull || hull == head_hull));
        if (start[0] == 500.0f && end[0] == 550.0f)
            assert(hull == head_hull);
        if (start[0] == 550.0f && end[0] == 500.0f)
            assert(hull == human_hull);
        *trace = TraceResult{};
        trace->flFraction = 1.0f;
        trace->vecEndPos = Vector(end[0], end[1], end[2]);
        if ((blockForward && end[0] > start[0]) || (blockReverse && end[0] < start[0]))
            trace->flFraction = 0.0f;
        else if (end[2] < start[2])
        {
            trace->flFraction = 0.1f;
            trace->vecPlaneNormal.z = 1.0f;
            trace->vecEndPos.z = hull == head_hull ? 110.0f : 128.0f;
        }
    };
    g_engfuncs.pfnTraceLine = [](const float*, const float*, int, edict_t*, TraceResult* trace) {
        trace->flFraction = 1.0f;
    };
    g_engfuncs.pfnMakeVectors = [](const float*) { gameGlobals.v_forward = Vector(1.0f, 0.0f, 0.0f); };
    admin.v.flags &= ~FL_DUCKING;
    const uint32 revisionBeforeApply = g_waypoint->GetActiveGraphRevision();
    openWaypoints();
    select("2"); // Enable keep-open after the map reset.
    select("5");
    select("1");
    admin.v.origin = Vector(500.0f, 96.25f, 128.0f);
    select("2");
    admin.v.flags |= FL_DUCKING;
    admin.v.origin = Vector(550.0f, 96.25f, 110.0f);
    select("2");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 2);
    draftCommand(admin, "apply");
    assert(consoleText.find("No return route") != std::string::npos);
    assert(g_waypoint->GetActiveGraphRevision() == revisionBeforeApply && g_numWaypoints == 8);

    waypointCommand(admin, "edit", "mark", "8junk");
    assert(g_waypoint->GetDraftStatus(&admin).marked == -1);
    admin.v.view_ofs = nullvec;
    admin.v.origin = Vector(490.0f, 96.25f, 128.0f);
    select("7");
    assert(g_waypoint->GetDraftStatus(&admin).marked == 8);
    select("8");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftLinks);
    admin.v.origin = Vector(530.0f, 96.25f, 110.0f);
    blockReverse = true;
    select("2");
    assert(consoleText.find("Cannot walk from #9 to #8") != std::string::npos);
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("no link") != std::string::npos);
    blockReverse = false;
    select("2");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("two-way") != std::string::npos);
    draftCommand(admin, "undo");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("no link") != std::string::npos);
    draftCommand(admin, "redo");

    waypointCommand(admin, "edit", "mark", "4");
    waypointCommand(admin, "link", "connect", "8");
    waypointCommand(admin, "link", "preview", "8");
    assert(consoleText.find("outgoing only") != std::string::npos);
    draftCommand(admin, "validate");
    assert(consoleText.find("No return route") != std::string::npos);
    waypointCommand(admin, "link", "connect-both", "8");
    blockForward = true;
    draftCommand(admin, "validate");
    assert(consoleText.find("blocked or no longer walkable") != std::string::npos);
    blockForward = false;

    const fs::path tempFile = directory / "zm_foda.ewp.tmp";
    assert(fs::create_directory(tempFile));
    const fs::path blockerFile = tempFile / "blocker";
    File blocker;
    assert(blocker.Open(blockerFile.string().c_str(), "wb"));
    assert(blocker.Close());
    draftCommand(admin, "apply");
    assert(consoleText.find("Could not save the waypoint draft") != std::string::npos);
    assert(g_waypoint->GetDraftStatus(&admin).owned && g_numWaypoints == 8);
    assert(g_waypoint->GetActiveGraphRevision() == revisionBeforeApply && fs::file_size(fileName) == originalFileSize);
    assert(fs::remove(blockerFile) && fs::remove(tempFile));

    select("10");
    select("9");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftReview);
    select("1");
    assert(consoleText.find("draft is valid") != std::string::npos);
    select("2");
    assert(consoleText.find("Applied waypoint draft") != std::string::npos);
    assert(!g_waypoint->GetDraftStatus(&admin).exists && g_numWaypoints == 10);
    assert(g_waypoint->GetActiveGraphRevision() != revisionBeforeApply);
    assert(g_waypoint->IsConnected(4, 8) && g_waypoint->IsConnected(8, 4));
    assert(g_waypoint->IsConnected(8, 9) && g_waypoint->IsConnected(9, 8));
    assert(g_waypoint->Load() && g_numWaypoints == 10 && g_waypoint->IsConnected(8, 9));

    const uint32 revisionBeforeManualEdits = g_waypoint->GetActiveGraphRevision();
    draftCommand(admin, "start");
    waypointCommand(admin, "edit", "mark", "8");
    admin.v.flags &= ~FL_DUCKING;
    admin.v.origin = Vector(515.0f, 96.25f, 128.0f);
    select("8");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftLinks);
    select("6");
    assert(consoleText.find("Moved waypoint #8") != std::string::npos);
    assert(g_waypoint->GetActivePath(8)->origin.x == 500.0f);
    draftCommand(admin, "undo");
    draftCommand(admin, "redo");
    select("8");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftFlags);
    assert(strstr(client.waypointMenuText, "crouch [off]"));
    select("1");
    assert(g_waypoint->GetDraftStatus(&admin).markedFlags & WAYPOINT_CROUCH);
    assert(strstr(client.waypointMenuText, "crouch [on]"));
    draftCommand(admin, "undo");
    assert(!(g_waypoint->GetDraftStatus(&admin).markedFlags & WAYPOINT_CROUCH));
    waypointCommand(admin, "edit", "flag", "goal");
    assert(g_waypoint->GetDraftStatus(&admin).markedFlags == WAYPOINT_GOAL);
    waypointCommand(admin, "edit", "flag", "jump");
    assert(g_waypoint->GetDraftStatus(&admin).markedFlags == WAYPOINT_GOAL);
    select("10");
    waypointCommand(admin, "link", "disconnect", "9");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("incoming only") != std::string::npos);
    draftCommand(admin, "apply");
    assert(consoleText.find("remove the existing route") != std::string::npos);
    assert(g_waypoint->GetActiveGraphRevision() == revisionBeforeManualEdits);
    draftCommand(admin, "undo");
    draftCommand(admin, "redo");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("incoming only") != std::string::npos);
    draftCommand(admin, "undo");
    waypointCommand(admin, "link", "disconnect-both", "9");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("no link") != std::string::npos);
    draftCommand(admin, "undo");
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("two-way") != std::string::npos);

    select("7");
    waypointCommand(admin, "edit", "mark", "8");
    assert(g_waypoint->GetDraftStatus(&admin).marked == -1);
    draftCommand(admin, "apply");
    assert(consoleText.find("existing route from #4 to #9") != std::string::npos);
    draftCommand(admin, "undo");
    waypointCommand(admin, "edit", "mark", "8");
    assert(g_waypoint->GetDraftStatus(&admin).marked == 8);
    draftCommand(admin, "redo");
    assert(g_waypoint->GetDraftStatus(&admin).marked == -1);
    draftCommand(admin, "undo");

    waypointCommand(admin, "edit", "delete", "9");
    waypointCommand(admin, "edit", "delete", "2");
    assert(g_numWaypoints == 10 && g_waypoint->IsConnected(8, 9));
    draftCommand(admin, "apply");
    assert(consoleText.find("Applied waypoint draft") != std::string::npos);
    assert(g_numWaypoints == 8 && !g_waypoint->GetDraftStatus(&admin).exists);
    assert(g_waypoint->GetActivePath(7)->origin.x == 515.0f && g_waypoint->GetActivePath(7)->flags == WAYPOINT_GOAL);
    assert(g_waypoint->IsConnected(3, 7) && g_waypoint->IsConnected(7, 3));
    assert(g_waypoint->Load() && g_numWaypoints == 8 && g_waypoint->IsConnected(3, 7));

    static bool blockedRecordedLeg = false;
    static bool blockedJumpArc = false;
    static bool blockedLadderDescent = false;
    static bool blockedDropLanding = false;
    g_engfuncs.pfnTraceHull = [](const float* start, const float* end, int, int hull, edict_t* player, TraceResult* trace) {
        assert(player == &edicts[1]);
        *trace = TraceResult{};
        trace->vecEndPos = Vector(end[0], end[1], end[2]);
        trace->flFraction = 1.0f;
        if ((blockedRecordedLeg || (blockedJumpArc && hull == head_hull)) &&
            (end[0] != start[0] || end[1] != start[1]))
            trace->flFraction = 0.0f;
        else if (blockedLadderDescent && start[0] == 648.0f && end[0] == 648.0f && start[2] - end[2] > 50.0f)
            trace->flFraction = 0.0f;
        else if (start[0] == end[0] && start[1] == end[1] && end[2] < start[2] && start[2] - end[2] <= 20.0f)
        {
            trace->flFraction = blockedDropLanding && start[0] == 635.0f && start[2] <= 130.0f ? 1.0f : 0.1f;
            trace->vecPlaneNormal.z = 1.0f;
            trace->vecEndPos.z = hull == head_hull ? 110.0f : 128.0f;
            trace->pHit = &edicts[0];
        }
    };
    g_engfuncs.pfnPointContents = [](const float*) { return CONTENTS_EMPTY; };
    const auto record = [&](const char* action) { waypointCommand(admin, "record", action, ""); };
    const auto observe = [&]() {
        gameGlobals.time += 0.05f;
        g_waypoint->SampleWaypointRoute(&admin, true);
    };
    const auto walk = [&](Vector step, int count) {
        for (int i = 0; i < count; ++i)
        {
            admin.v.origin += step;
            observe();
        }
    };
    admin.v.origin = Vector(515.0f, 96.25f, 128.0f);
    openWaypoints();
    select("6");
    assert(client.waypointMenuScreen == WaypointMenuScreen::RouteRecorder);
    select("1");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Recording);
    assert(g_waypoint->GetRouteRecorderPlayer() == &admin);
    waypointCommand(otherPlayer, "record", "discard", "");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Recording);
    draftCommand(admin, "place");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0);
    assert(consoleText.find("before changing") != std::string::npos);
    walk(Vector(20.0f, 0.0f, 0.0f), 6);
    walk(Vector(0.0f, 20.0f, 0.0f), 6);
    blockedRecordedLeg = true;
    record("finish");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Ready);
    assert(!g_waypoint->GetRouteStatus(&admin).planned && g_waypoint->GetDraftStatus(&admin).placements == 0);
    record("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0);
    blockedRecordedLeg = false;
    record("preview");
    assert(g_waypoint->GetRouteStatus(&admin).planned && consoleText.find("2 legs, 2 new waypoints") != std::string::npos);
    select("6");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Idle);
    assert(g_waypoint->GetDraftStatus(&admin).placements == 2 && g_numWaypoints == 8);
    waypointCommand(admin, "edit", "mark", "7");
    waypointCommand(admin, "link", "preview", "8");
    assert(consoleText.find("two-way") != std::string::npos);
    draftCommand(admin, "undo");
    assert(!g_waypoint->GetDraftStatus(&admin).canUndo && g_waypoint->GetDraftStatus(&admin).placements == 0);
    draftCommand(admin, "redo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 2);
    draftCommand(admin, "apply");
    assert(g_numWaypoints == 10 && g_waypoint->IsConnected(7, 8) && g_waypoint->IsConnected(8, 9));
    assert(g_waypoint->GetActivePath(8)->origin == Vector(635.0f, 96.25f, 128.0f));
    assert(g_waypoint->Load() && g_numWaypoints == 10 && g_waypoint->IsConnected(8, 9));

    admin.v.origin = Vector(1500.0f, 200.0f, 128.0f);
    record("start");
    walk(Vector(20.0f, 0.0f, 0.0f), 3);
    record("pause");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Paused);
    admin.v.origin.x = 2100.0f;
    record("resume");
    walk(Vector(20.0f, 0.0f, 0.0f), 3);
    admin.v.flags &= ~FL_ONGROUND;
    observe();
    admin.v.flags |= FL_ONGROUND;
    admin.v.origin.x = 2600.0f;
    observe();
    walk(Vector(20.0f, 0.0f, 0.0f), 3);
    admin.v.origin.x = 3200.0f;
    observe();
    walk(Vector(20.0f, 0.0f, 0.0f), 3);
    admin.v.origin.x = 3800.0f;
    observe();
    walk(Vector(20.0f, 0.0f, 0.0f), 1); // Both ends reuse one point, so omit this segment.
    record("finish");
    assert(consoleText.find("4 legs, 8 new waypoints") != std::string::npos);
    record("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 8);
    waypointCommand(admin, "edit", "mark", "11");
    waypointCommand(admin, "link", "preview", "12");
    assert(consoleText.find("no link") != std::string::npos);
    waypointCommand(admin, "edit", "mark", "13");
    waypointCommand(admin, "link", "preview", "14");
    assert(consoleText.find("no link") != std::string::npos);
    waypointCommand(admin, "edit", "mark", "15");
    waypointCommand(admin, "link", "preview", "16");
    assert(consoleText.find("no link") != std::string::npos);
    draftCommand(admin, "discard");
    assert(!g_waypoint->GetDraftStatus(&admin).exists && g_numWaypoints == 10);

    const Vector takeoff(515.0f, 96.25f, 128.0f);
    admin.v.origin = takeoff;
    record("start");
    const auto jumpThenWalk = [&]() {
        admin.v.button = IN_JUMP;
        observe();
        admin.v.flags &= ~FL_ONGROUND;
        const float heights[] = {18.0f, 32.0f, 42.0f, 34.0f, 20.0f};
        for (const float height : heights)
        {
            admin.v.velocity.z = height;
            admin.v.origin.y += 20.0f;
            admin.v.origin.z = takeoff.z + height;
            observe();
        }
        admin.v.origin.y += 20.0f;
        admin.v.origin.z = takeoff.z;
        admin.v.flags |= FL_ONGROUND;
        admin.v.button = 0;
        admin.v.velocity.z = 0.0f;
        observe();
        walk(Vector(20.0f, 0.0f, 0.0f), 6);
    };
    jumpThenWalk();
    blockedJumpArc = true;
    record("finish");
    const auto failedJump = g_waypoint->GetRouteStatus(&admin);
    assert(failedJump.canRetryTraversal && !failedJump.planned);
    assert(consoleText.find("lacks clearance") != std::string::npos);
    record("retry");
    assert(consoleText.find("Return to the last jump takeoff") != std::string::npos);
    admin.v.origin = takeoff;
    record("retry");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Recording);
    blockedJumpArc = false;
    jumpThenWalk();
    record("finish");
    assert(g_waypoint->GetRouteStatus(&admin).planned);
    assert(consoleText.find("1 recorded one-way jump links") != std::string::npos);
    record("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 1 && g_numWaypoints == 10);
    waypointCommand(admin, "edit", "mark", "7");
    waypointCommand(admin, "link", "preview", "10");
    assert(consoleText.find("outgoing only") != std::string::npos);
    draftCommand(admin, "undo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0 && !g_waypoint->GetDraftStatus(&admin).canUndo);
    draftCommand(admin, "redo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 1);
    blockedJumpArc = true;
    draftCommand(admin, "apply");
    assert(g_numWaypoints == 10 && consoleText.find("Draft jump") != std::string::npos);
    blockedJumpArc = false;
    draftCommand(admin, "apply");
    assert(g_numWaypoints == 11 && g_waypoint->IsConnected(7, 10));
    assert(!g_waypoint->IsConnected(10, 7) && g_waypoint->IsConnected(10, 9));
    assert(g_waypoint->Load() && g_numWaypoints == 11);
    const Path* jumpSource = g_waypoint->GetActivePath(7);
    assert(jumpSource->flags & WAYPOINT_JUMP);
    assert(jumpSource->radius == 0);
    bool savedJump = false;
    for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        savedJump |= jumpSource->index[slot] == 10 && jumpSource->connectionFlags[slot] == PATHFLAG_JUMP;
    assert(savedJump && !g_waypoint->IsConnected(10, 7));

    static bool ladderAvailable = true;
    edicts[3].free = false;
    edicts[3].v.absmin = Vector(640.0f, 200.0f, 105.0f);
    edicts[3].v.absmax = Vector(650.0f, 228.0f, 242.0f);
    const auto previousFindEntity = g_engfuncs.pfnFindEntityByString;
    g_engfuncs.pfnFindEntityByString = [](edict_t* previous, const char* key, const char* value) -> edict_t* {
        return ladderAvailable && previous == nullptr && strcmp(key, "classname") == 0 &&
            strcmp(value, "func_ladder") == 0 ? &edicts[3] : nullptr;
    };
    const Vector ladderApproach = g_waypoint->GetActivePath(9)->origin;
    const Vector ladderExit(665.0f, ladderApproach.y, 248.0f);
    const auto climb = [&]() {
        admin.v.movetype = MOVETYPE_FLY;
        admin.v.flags &= ~FL_ONGROUND;
        admin.v.origin = Vector(648.0f, ladderApproach.y, 138.0f);
        observe();
        walk(Vector(0.0f, 0.0f, 26.0f), 4);
        admin.v.movetype = MOVETYPE_WALK;
        admin.v.flags |= FL_ONGROUND;
        admin.v.origin = ladderExit;
        observe();
    };
    admin.v.origin = ladderApproach;
    record("start");
    climb();
    ladderAvailable = false;
    record("finish");
    assert(g_waypoint->GetRouteStatus(&admin).canRetryTraversal && !g_waypoint->GetRouteStatus(&admin).planned);
    assert(consoleText.find("blocked or invalid mount, climb, or exit") != std::string::npos);
    admin.v.origin = ladderApproach;
    record("retry");
    assert(g_waypoint->GetRouteStatus(&admin).state == WaypointRouteState::Recording);
    ladderAvailable = true;
    blockedLadderDescent = true;
    climb();
    record("finish");
    assert(consoleText.find("1 recorded ladders") != std::string::npos);
    record("accept");
    waypointCommand(admin, "edit", "mark", "13");
    waypointCommand(admin, "link", "preview", "12");
    assert(consoleText.find("incoming only") != std::string::npos);
    draftCommand(admin, "undo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0 && g_numWaypoints == 11);

    blockedLadderDescent = false;
    admin.v.origin = ladderApproach;
    record("start");
    climb();
    record("finish");
    record("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 3);
    draftCommand(admin, "apply");
    assert(g_numWaypoints == 14 && g_waypoint->IsConnected(9, 12) && g_waypoint->IsConnected(12, 13));
    assert(g_waypoint->IsConnected(13, 11) && g_waypoint->IsConnected(13, 12));
    assert((g_waypoint->GetActivePath(12)->flags & WAYPOINT_LADDER) && (g_waypoint->GetActivePath(13)->flags & WAYPOINT_LADDER));
    assert(g_waypoint->Load() && g_numWaypoints == 14);

    const auto descend = [&](float landingHealth) {
        admin.v.flags &= ~FL_ONGROUND;
        admin.v.velocity.z = -200.0f;
        for (int i = 1; i <= 5; ++i)
        {
            admin.v.origin = ladderExit - Vector(5.0f * i, 0.0f, 20.0f * i);
            observe();
        }
        admin.v.flags |= FL_ONGROUND;
        admin.v.velocity.z = 0.0f;
        admin.v.health = landingHealth;
        admin.v.origin = ladderApproach;
        observe();
    };
    admin.v.origin = ladderExit;
    record("start");
    descend(90.0f);
    record("finish");
    assert(!g_waypoint->GetRouteStatus(&admin).planned);
    record("discard");
    admin.v.health = 100.0f;
    admin.v.origin = ladderExit;
    record("start");
    descend(100.0f);
    record("finish");
    assert(consoleText.find("1 recorded one-way drops") != std::string::npos);
    record("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0 && g_waypoint->GetDraftStatus(&admin).canUndo);
    blockedDropLanding = true;
    draftCommand(admin, "apply");
    assert(consoleText.find("Draft drop") != std::string::npos && !g_waypoint->IsConnected(11, 9));
    blockedDropLanding = false;
    draftCommand(admin, "apply");
    assert(g_waypoint->Load() && g_numWaypoints == 14 && g_waypoint->IsConnected(11, 9));
    assert(!g_waypoint->IsConnected(9, 11));
    const Path* dropSource = g_waypoint->GetActivePath(11);
    bool savedDrop = false;
    for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        savedDrop |= dropSource->index[slot] == 9 && dropSource->connectionFlags[slot] == PATHFLAG_DROP;
    assert(savedDrop);
    g_waypoint->SaveOLD();
    const fs::path legacyFile = directory / "zm_foda.pwf";
    File legacy;
    assert(legacy.Open(legacyFile.string().c_str(), "rb"));
    WaypointHeader legacyHeader{};
    assert(legacy.Read(&legacyHeader, sizeof(legacyHeader)) == 1 && legacyHeader.pointNumber == 14);
    for (int i = 0; i < legacyHeader.pointNumber; ++i)
    {
        PathOLD path{};
        assert(legacy.Read(&path, sizeof(path)) == 1);
        for (const uint16 flags : path.connectionFlags)
            assert(!(flags & (PATHFLAG_DROP | PATHFLAG_LADDER)));
    }
    assert(legacy.Close() && fs::remove(legacyFile));
    g_engfuncs.pfnFindEntityByString = previousFindEntity;
    edicts[3].free = true;

    static Vector fillAim;
    static bool fillCrouchFloor = false;
    g_engfuncs.pfnTraceLine = [](const float* from, const float* to, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 0.5f;
        trace->vecPlaneNormal.z = 1.0f;
        trace->pHit = &edicts[0];
        trace->vecEndPos = from[0] == to[0] && from[1] == to[1] ?
            Vector(from[0], from[1], fillCrouchFloor ? 212.0f : 92.0f) : fillAim;
    };
    g_engfuncs.pfnTraceHull = [](const float* from, const float* to, int, int hull, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 1.0f;
        trace->vecEndPos = Vector(to[0], to[1], to[2]);
        if (fillCrouchFloor && hull == human_hull)
        {
            trace->fStartSolid = true;
            trace->flFraction = 0.0f;
        }
        else if ((from[0] < 711.0f) != (to[0] < 711.0f))
            trace->flFraction = 0.0f;
        else if (from[0] == to[0] && from[1] == to[1] && to[2] < from[2])
        {
            trace->flFraction = 0.2f;
            trace->vecPlaneNormal.z = 1.0f;
            trace->vecEndPos.z = (fillCrouchFloor ? 212.0f : 92.0f) + (hull == head_hull ? 18.0f : 36.0f);
            trace->pHit = &edicts[0];
        }
    };
    const auto fill = [&](const char* action) { waypointCommand(admin, "fill", action, ""); };
    const auto finishFill = [&]() {
        int frames = 0;
        while (g_waypoint->GetFillStatus(&admin).building && frames < 300)
        {
            g_waypoint->AdvanceFill(&admin, true);
            ++frames;
        }
        assert(frames > 1 && g_waypoint->GetFillStatus(&admin).preview);
    };
    openWaypoints();
    select("7");
    assert(client.waypointMenuScreen == WaypointMenuScreen::WaypointFill);
    fillAim = Vector(603.0f, 184.25f, 92.0f);
    select("1");
    fillAim = Vector(795.0f, 376.25f, 92.0f);
    fill("mark");
    assert(g_waypoint->GetFillStatus(&admin).marks == 2);
    fillAim = Vector(800.0f, 216.25f, 92.0f);
    fill("seed");
    assert(!g_waypoint->GetFillStatus(&admin).building && consoleText.find("inside the marked area") != std::string::npos);
    fillAim = Vector(635.0f, 216.25f, 92.0f);
    select("2");
    assert(g_waypoint->GetFillStatus(&admin).building && g_waypoint->GetFillPlayer() == &admin);
    waypointCommand(otherPlayer, "fill", "discard", "");
    fill("accept");
    assert(g_waypoint->GetFillStatus(&admin).building && g_waypoint->GetDraftStatus(&admin).placements == 0);
    draftCommand(admin, "place");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0 && consoleText.find("before changing") != std::string::npos);
    finishFill();
    fill("preview");
    assert(consoleText.find("Fill preview:") != std::string::npos);
    select("4");
    const int addedFillPoints = g_waypoint->GetDraftStatus(&admin).placements;
    assert(addedFillPoints > 0 && g_numWaypoints == 14 && !g_waypoint->GetFillStatus(&admin).preview);
    draftCommand(admin, "undo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == 0 && !g_waypoint->GetDraftStatus(&admin).canUndo);
    draftCommand(admin, "redo");
    assert(g_waypoint->GetDraftStatus(&admin).placements == addedFillPoints);
    draftCommand(admin, "apply");
    assert(g_numWaypoints == 14 + addedFillPoints);
    for (int i = 14; i < g_numWaypoints; ++i)
    {
        const Path* filled = g_waypoint->GetActivePath(i);
        assert(filled != nullptr && filled->origin.x >= 603.0f && filled->origin.x < 711.0f);
        assert(filled->origin.y >= 184.25f && filled->origin.y <= 376.25f && filled->origin.z == 128.0f);
    }
    assert(g_waypoint->Load() && g_numWaypoints == 14 + addedFillPoints);

    fillCrouchFloor = true;
    fillAim = Vector(603.0f, 184.25f, 212.0f);
    fill("mark");
    fillAim = Vector(705.0f, 320.25f, 212.0f);
    fill("mark");
    fillAim = Vector(635.0f, 216.25f, 212.0f);
    fill("seed");
    finishFill();
    fill("accept");
    assert(g_waypoint->GetDraftStatus(&admin).placements > 0 && g_numWaypoints == 14 + addedFillPoints);
    const int firstCrouchDraftPoint = g_numWaypoints;
    char firstCrouchIndex[16];
    snprintf(firstCrouchIndex, sizeof(firstCrouchIndex), "%d", firstCrouchDraftPoint);
    waypointCommand(admin, "edit", "mark", firstCrouchIndex);
    assert(g_waypoint->GetDraftStatus(&admin).markedFlags & WAYPOINT_CROUCH);
    waypointCommand(admin, "link", "preview", "9");
    assert(consoleText.find("no link") != std::string::npos);
    draftCommand(admin, "discard");
    fillCrouchFloor = false;

    openWaypoints();
    select("8");
    assert(client.waypointMenuScreen == WaypointMenuScreen::WaypointOptimizer);
    select("1");
    assert(g_waypoint->GetOptimizationPlayer() == &admin);
    assert(strstr(client.waypointMenuText, "Building pruning preview"));
    waypointCommand(otherPlayer, "optimize", "discard", "");
    assert(g_waypoint->GetOptimizationStatus(&admin).building);
    waypointCommand(admin, "optimize", "discard", "");
    assert(g_waypoint->GetOptimizationPlayer() == nullptr);
    assert(!g_waypoint->GetOptimizationStatus(&admin).preview);
    openWaypoints();
    select("8");
    select("5");
    assert(client.waypointMenuScreen == WaypointMenuScreen::OptimizerPasses);
    select("4");
    assert(client.waypointMenuScreen == WaypointMenuScreen::WaypointOptimizer);
    assert(g_waypoint->GetOptimizationStatus(&admin).building);
    waypointCommand(admin, "optimize", "discard", "");
    openWaypoints();
    select("9");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftRoutes);
    waypointCommand(admin, "route", "start", "0");
    waypointCommand(admin, "route", "mark", "1");
    assert(g_waypoint->GetDraftStatus(&admin).marked == 0 && g_waypoint->GetDraftStatus(&admin).routeEnd == 1);
    openWaypoints();
    select("5");
    select("8");
    select("9");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftTools);
    waypointCommand(admin, "edit", "select", "0");
    waypointCommand(admin, "edit", "select", "1");
    assert(g_waypoint->GetDraftStatus(&admin).selected == 2);
    select("5");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftSetFlags);
    waypointCommand(admin, "edit", "flag-set", "goal");
    assert(g_waypoint->GetDraftStatus(&admin).markedFlags & WAYPOINT_GOAL);
    waypointCommand(admin, "edit", "flag-clear", "goal");
    assert(!(g_waypoint->GetDraftStatus(&admin).markedFlags & WAYPOINT_GOAL));
    waypointCommand(admin, "edit", "clear-selection", "");
    assert(g_waypoint->GetDraftStatus(&admin).selected == 0);

    openWaypoints();
    select("5");
    select("8");
    select("9");
    select("7");
    assert(client.waypointMenuScreen == WaypointMenuScreen::DraftArea);
    fillAim = Vector(60.0f, 94.0f, 92.0f);
    select("1");
    assert(strstr(client.waypointMenuText, "Corners: 1/2"));
    waypointCommand(otherPlayer, "area", "mark", "");
    assert(g_waypoint->GetDraftStatus(&admin).areaMarks == 1);
    fillAim = Vector(170.0f, 99.0f, 110.0f);
    waypointCommand(admin, "area", "mark", "");
    assert(strstr(client.waypointMenuText, "Corners: 2/2"));
    select("2");
    select("6");
    assert(consoleText.find("first corner's floor") != std::string::npos);
    assert(g_waypoint->GetDraftStatus(&admin).selected == 0);
    select("3");
    assert(g_waypoint->GetDraftStatus(&admin).selected == 2);
    assert(g_waypoint->GetFillStatus(&admin).marks == 0);
    waypointCommand(admin, "edit", "flag-set", "goal");
    waypointCommand(admin, "area", "reset", "");
    assert(!g_waypoint->GetDraftStatus(&admin).areaMarks && g_waypoint->GetDraftStatus(&admin).selected == 2);

    openWaypoints();
    select("8");
    select("7");
    assert(client.waypointMenuScreen == WaypointMenuScreen::OptimizerSelectedPasses);
    select("4");
    assert(g_waypoint->GetOptimizationStatus(&admin).building && g_waypoint->GetOptimizationStatus(&admin).selectedOnly);
    waypointCommand(admin, "optimize", "discard", "");
    draftCommand(admin, "discard");

    ebot_password.m_eptr = savedPassword;
    g_waypoint->Initialize();
    assert(fs::remove(fileName));
}

void TestOpenGroundOptimization()
{
    namespace fs = std::filesystem;
    const fs::path fileName = "cstrike/addons/ebot/waypoints/zm_foda.ewp";
    static bool obstructOptimization = false;
    g_mapType = 0;
    g_engfuncs.pfnPointContents = [](const float*) { return CONTENTS_EMPTY; };
    g_engfuncs.pfnMakeVectors = [](const float*) { gameGlobals.v_forward = Vector(1.0f, 0.0f, 0.0f); };

    static const auto traceSurface = [](const float* from, const float* to, int hull, TraceResult* trace) {
        *trace = TraceResult{};
        trace->vecEndPos = Vector(to[0], to[1], to[2]);
        if (std::fabs(to[0]) > 132.0f || std::fabs(to[1]) > 132.0f)
        {
            trace->fStartSolid = true;
            trace->vecEndPos = Vector(from[0], from[1], from[2]);
            return;
        }

        const float floor = hull == human_hull ? 36.0f : hull == head_hull ? 18.0f : 0.0f;
        trace->flFraction = 1.0f;
        if (from[2] > floor && to[2] < floor)
        {
            trace->flFraction = (from[2] - floor) / (from[2] - to[2]);
            trace->vecEndPos.z = floor;
            trace->pHit = &edicts[0];
            trace->vecPlaneNormal = Vector(0.0f, 0.0f, obstructOptimization && hull == human_hull ? 0.0f : 1.0f);
        }
    };
    g_engfuncs.pfnTraceHull = [](const float* from, const float* to, int, int hull, edict_t*, TraceResult* trace) {
        traceSurface(from, to, hull, trace);
    };
    g_engfuncs.pfnTraceLine = [](const float* from, const float* to, int, edict_t*, TraceResult* trace) {
        traceSurface(from, to, point_hull, trace);
    };

    WaypointHeader header{};
    strcpy(header.header, FH_WAYPOINT_NEW);
    strcpy(header.mapName, "zm_foda");
    header.fileVersion = FV_WAYPOINT;
    header.pointNumber = 2;
    Path seed{};
    for (auto& link : seed.index)
        link = -1;

    char disabled[] = "0";
    char enabled[] = "1";
    cvar_t optimize{};
    auto* savedOptimize = ebot_analyze_optimize_open.m_eptr;
    ebot_analyze_optimize_open.m_eptr = &optimize;
    const auto analyze = [&](bool optimizeOpen, bool blocked) {
        optimize.string = optimizeOpen ? enabled : disabled;
        optimize.value = optimizeOpen ? 1.0f : 0.0f;
        obstructOptimization = blocked;
        File file;
        assert(file.Open(fileName.string().c_str(), "wb"));
        assert(file.Write(&header, sizeof(header)) == 1);
        seed.origin = Vector(0.0f, 0.0f, 37.0f);
        seed.flags = 0;
        assert(file.Write(&seed, sizeof(seed)) == 1);
        seed.origin.x = -40.0f;
        seed.flags = WAYPOINT_GOAL;
        assert(file.Write(&seed, sizeof(seed)) == 1);
        assert(file.Close());

        assert(g_waypoint->Load() && g_numWaypoints == 2);
        const uint32 revision = g_waypoint->GetActiveGraphRevision();
        assert(g_waypoint->StartAnalysis(false));
        for (int frame = 0; frame < 500 && g_analyzewaypoints; ++frame)
        {
            assert(g_numWaypoints == 2 && g_waypoint->GetActiveGraphRevision() == revision);
            g_waypoint->Analyze();
        }
        assert(!g_analyzewaypoints && g_numWaypoints > 2 && g_waypoint->GetActiveGraphRevision() != revision);
        assert(g_waypoint->GetActivePath(0)->origin == Vector(0.0f, 0.0f, 37.0f));
        assert(g_waypoint->GetActivePath(1)->flags == WAYPOINT_GOAL);

        std::vector<bool> seen(g_numWaypoints);
        std::vector<int> pending{0};
        seen[0] = true;
        for (size_t pos = 0; pos < pending.size(); ++pos)
        {
            const int index = pending[pos];
            for (const int next : g_waypoint->GetActivePath(index)->index)
            {
                if (next < 0)
                    continue;
                assert(next < g_numWaypoints && next != index);
                if (!seen[next])
                {
                    seen[next] = true;
                    pending.push_back(next);
                }
            }
        }
        assert(pending.size() == static_cast<size_t>(g_numWaypoints));
        const int count = g_numWaypoints;
        assert(g_waypoint->Load() && count == g_numWaypoints);
        return count;
    };

    const int baseline = analyze(false, false);
    assert(analyze(true, false) < baseline);
    assert(analyze(true, true) == baseline);

    edict_t* admin = &edicts[1];
    const uint32 revision = g_waypoint->GetActiveGraphRevision();
    const auto buildPreview = [&]() {
        assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Preview));
        assert(g_waypoint->GetOptimizationPlayer() == admin);
        for (int frame = 0; g_waypoint->GetOptimizationStatus(admin).building && frame < 100; ++frame)
            g_waypoint->AdvanceOptimization(admin, true);
        const auto status = g_waypoint->GetOptimizationStatus(admin);
        assert(status.preview && !status.building);
        assert(g_numWaypoints == baseline && g_waypoint->GetActiveGraphRevision() == revision);
        assert(!g_waypoint->GetDraftStatus(admin).canUndo);
        return status;
    };
    assert(buildPreview().removals == 0);
    assert(!g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Discard));
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Preview));
    assert(g_waypoint->AdvanceOptimization(admin, false));
    assert(!g_waypoint->GetOptimizationStatus(admin).building && !g_waypoint->GetOptimizationStatus(admin).preview);

    obstructOptimization = false;
    const auto preview = buildPreview();
    assert(preview.removals > 0 && preview.maxDetour <= 64.0f);
    std::vector<bool> removed(baseline);
    for (int i = 0; i < preview.removals; ++i)
    {
        WaypointOptimizationChange removal{};
        assert(g_waypoint->GetOptimizationChange(admin, i, removal));
        assert(removal.kind == WaypointOptimizationChangeKind::Remove);
        assert(removal.index >= 0 && removal.index < baseline && !removed[removal.index]);
        assert(removal.target >= 0 && removal.target < baseline && removal.target != removal.index);
        assert(removal.value >= 0.0f && removal.value <= preview.maxDetour);
        assert(g_waypoint->GetActivePath(removal.index)->flags == 0);
        removed[removal.index] = true;
    }
    for (int i = 0; i < preview.removals; ++i)
    {
        WaypointOptimizationChange removal{};
        assert(g_waypoint->GetOptimizationChange(admin, i, removal));
        assert(!removed[removal.target]);
    }
    assert(!g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Show, "1junk"));
    assert(!g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Show, "99999"));
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Show, "1"));
    assert(!g_waypoint->PerformDraftAction(admin, WaypointDraftAction::Apply, nullptr));
    assert(g_waypoint->GetOptimizationStatus(admin).preview);
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    assert(g_waypoint->GetDraftStatus(admin).canUndo);
    assert(!g_waypoint->GetOptimizationStatus(admin).preview);
    assert(g_waypoint->PerformDraftAction(admin, WaypointDraftAction::Undo, nullptr));
    assert(!g_waypoint->GetDraftStatus(admin).canUndo && g_waypoint->GetDraftStatus(admin).canRedo);
    assert(g_waypoint->PerformDraftAction(admin, WaypointDraftAction::Redo, nullptr));
    assert(g_numWaypoints == baseline && g_waypoint->GetActiveGraphRevision() == revision);
    assert(g_waypoint->PerformDraftAction(admin, WaypointDraftAction::Apply, nullptr));
    assert(g_numWaypoints == baseline - preview.removals && g_waypoint->GetActiveGraphRevision() != revision);
    bool foundGoal = false;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        const Path* path = g_waypoint->GetActivePath(i);
        foundGoal |= path->flags == WAYPOINT_GOAL && path->origin == Vector(-40.0f, 0.0f, 37.0f);
        for (const int target : path->index)
            assert(target >= -1 && target < g_numWaypoints && target != i);
    }
    assert(foundGoal);
    const int publishedCount = g_numWaypoints;
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Preview));
    assert(g_waypoint->Load() && g_numWaypoints == publishedCount);
    assert(g_waypoint->GetOptimizationPlayer() == nullptr && !g_waypoint->GetDraftStatus(admin).exists);

    const auto point = [](float x, float z = 37.0f) {
        Path path{};
        path.origin = Vector(x, 0.0f, z);
        std::fill(path.index, path.index + Const_MaxPathIndex, int16{-1});
        return path;
    };
    const auto loadGraph = [&](std::initializer_list<Path> paths) {
        header.pointNumber = static_cast<int>(paths.size());
        File file;
        assert(file.Open(fileName.string().c_str(), "wb"));
        assert(file.Write(&header, sizeof(header)) == 1);
        for (const Path& path : paths)
            assert(file.Write(&path, sizeof(path)) == 1);
        assert(file.Close());
        assert(g_waypoint->Load() && g_numWaypoints == header.pointNumber);
    };
    const auto action = [&](WaypointDraftAction kind, const char* argument = nullptr) {
        return g_waypoint->PerformDraftAction(admin, kind, argument);
    };
    const auto optimizeDraft = [&](const char* pass) {
        assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Preview, pass));
        for (int frame = 0; g_waypoint->GetOptimizationStatus(admin).building && frame < 100; ++frame)
            g_waypoint->AdvanceOptimization(admin, true);
        const auto status = g_waypoint->GetOptimizationStatus(admin);
        assert(status.preview && !status.building);
        return status;
    };

    Path left = point(-64.0f);
    Path middle = point(0.0f);
    Path right = point(64.0f);
    left.index[0] = right.index[0] = 1;
    middle.index[0] = 0;
    middle.index[1] = 2;
    loadGraph({left, middle, right});
    {
        Bot jumper(nullptr, 50, 0, 0, 0);
        const auto saved = edicts[32];
        jumper.pev = &edicts[32].v;
        jumper.pev->origin = left.origin;
        Path start = point(-64.0f), zig = point(0.0f, 60.0f), zag = point(0.0f, -60.0f);
        Path direct = point(-10.0f), goal = point(64.0f);
        start.index[0] = 1;
        start.index[1] = 3;
        zig.index[0] = 2;
        zag.index[0] = direct.index[0] = 4;
        loadGraph({start, zig, zag, direct, goal});
        {
            Bot routeFinder(nullptr, 50, 0, 0, 0);
            routeFinder.pev = jumper.pev;
            BotSafetyChecks::TestShortestRoute(routeFinder);
        }
        loadGraph({left, middle, right});
        BotSafetyChecks::TestLanding(jumper, obstructOptimization);
        Path high = middle;
        high.origin.z += 128.0f;
        loadGraph({left, high, right});
        BotSafetyChecks::TestMissedJump(jumper);
        loadGraph({left, middle, right});
        edicts[32] = saved;
    }
    obstructOptimization = true;
    assert(optimizeDraft("corridor").removals == 0);
    obstructOptimization = false;
    assert(optimizeDraft("all").removals == 1);
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    assert(action(WaypointDraftAction::Undo) && !g_waypoint->GetDraftStatus(admin).canUndo);
    assert(action(WaypointDraftAction::Redo) && action(WaypointDraftAction::Apply));
    assert(g_numWaypoints == 2);
    assert(g_waypoint->GetActivePath(0)->index[0] == 1 && g_waypoint->GetActivePath(1)->index[0] == 0);
    assert(g_waypoint->GetActivePath(0)->radius == 64 && g_waypoint->GetActivePath(1)->radius == 64);

    Path upper = point(0.0f, 100.0f);
    upper.flags = WAYPOINT_CROUCH;
    loadGraph({left, middle, right, upper});
    assert(action(WaypointDraftAction::Start));
    assert(!g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::PreviewSelected, "radius"));
    static Vector areaAim;
    const auto savedAreaTrace = g_engfuncs.pfnTraceLine;
    g_engfuncs.pfnTraceLine = [](const float*, const float*, int, edict_t*, TraceResult* trace) {
        *trace = TraceResult{};
        trace->flFraction = 0.5f;
        trace->vecPlaneNormal.z = 1.0f;
        trace->pHit = &edicts[0];
        trace->vecEndPos = areaAim;
    };
    areaAim = Vector(4.0f, 8.0f, 0.0f);
    assert(action(WaypointDraftAction::MarkAreaCorner));
    assert(!action(WaypointDraftAction::SelectArea));
    areaAim = Vector(-4.0f, -8.0f, 82.0f);
    assert(action(WaypointDraftAction::MarkAreaCorner));
    assert(action(WaypointDraftAction::SelectArea) && g_waypoint->GetDraftStatus(admin).selected == 2);
    assert(action(WaypointDraftAction::PreviewArea, "floor") && g_waypoint->GetDraftStatus(admin).selected == 2);
    assert(action(WaypointDraftAction::SelectAreaFloor) && g_waypoint->GetDraftStatus(admin).selected == 1);
    g_engfuncs.pfnTraceLine = savedAreaTrace;

    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::PreviewSelected, "radius"));
    assert(action(WaypointDraftAction::ClearSelection) && action(WaypointDraftAction::Select, "0"));
    for (int frame = 0; g_waypoint->GetOptimizationStatus(admin).building && frame < 100; ++frame)
        g_waypoint->AdvanceOptimization(admin, true);
    const auto selectedRadius = g_waypoint->GetOptimizationStatus(admin);
    assert(selectedRadius.preview && selectedRadius.selectedOnly && selectedRadius.changes == 1);
    WaypointOptimizationChange radiusChange{};
    assert(g_waypoint->GetOptimizationChange(admin, 0, radiusChange));
    assert(radiusChange.kind == WaypointOptimizationChangeKind::Radius && radiusChange.index == 1);
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    assert(action(WaypointDraftAction::Apply) && g_numWaypoints == 4);
    assert(g_waypoint->GetActivePath(0)->radius == 0 && g_waypoint->GetActivePath(1)->radius == 32);
    assert(!g_waypoint->GetDraftStatus(admin).areaMarks && !g_waypoint->GetDraftStatus(admin).selected);

    middle.origin.x = 8.0f;
    left.origin.x = 0.0f;
    left.index[1] = 2;
    middle.index[1] = -1;
    right.index[0] = 0;
    loadGraph({left, middle, right});
    const auto duplicate = optimizeDraft("duplicates");
    assert(duplicate.removals == 1);
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    assert(action(WaypointDraftAction::Apply) && g_numWaypoints == 2);
    assert(g_waypoint->GetActivePath(0)->origin.x == 8.0f);
    assert(g_waypoint->GetActivePath(0)->index[0] == 1 && g_waypoint->GetActivePath(1)->index[0] == 0);
    left.index[0] = 2;
    left.index[1] = -1;
    middle.index[0] = 2;
    right.index[1] = 1;
    loadGraph({left, middle, right});
    assert(optimizeDraft("duplicates").removals == 1);

    left = point(-64.0f);
    middle = point(0.0f);
    left.index[0] = 1;
    middle.index[0] = 2;
    middle.connectionFlags[0] = PATHFLAG_DROP;
    right.index[0] = -1;
    right.index[1] = -1;
    loadGraph({left, middle, right});
    const auto review = optimizeDraft("links");
    assert(review.changes == 1 && !review.hasEdits);
    WaypointOptimizationChange suggestion{};
    assert(g_waypoint->GetOptimizationChange(admin, 0, suggestion));
    assert(suggestion.kind == WaypointOptimizationChangeKind::MissingReverse && suggestion.index == 1 && suggestion.target == 0);
    assert(!g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Accept));
    obstructOptimization = true;
    assert(optimizeDraft("links").changes == 1);
    assert(g_waypoint->GetOptimizationChange(admin, 0, suggestion));
    assert(suggestion.kind == WaypointOptimizationChangeKind::BlockedLink && suggestion.index == 0 && suggestion.target == 1);
    obstructOptimization = false;
    assert(g_waypoint->PerformOptimizationAction(admin, WaypointOptimizationAction::Discard));
    assert(g_waypoint->GetActivePath(1)->connectionFlags[0] == PATHFLAG_DROP);

    left = point(-92.0f, 44.0f);
    right = point(92.0f);
    left.flags = WAYPOINT_CAMP;
    loadGraph({left, right});
    assert(action(WaypointDraftAction::Start) && action(WaypointDraftAction::Mark, "0"));
    assert(action(WaypointDraftAction::Select, "0") && action(WaypointDraftAction::Select, "1"));
    assert(!action(WaypointDraftAction::SetSelectedFlag, "sniper"));
    assert(g_waypoint->GetDraftStatus(admin).markedFlags == WAYPOINT_CAMP && !g_waypoint->GetDraftStatus(admin).canUndo);
    assert(action(WaypointDraftAction::SetSelectedFlag, "goal"));
    assert(action(WaypointDraftAction::Undo) && !g_waypoint->GetDraftStatus(admin).canUndo);
    assert(action(WaypointDraftAction::Redo));
    assert(action(WaypointDraftAction::Snap));
    assert(action(WaypointDraftAction::MarkRouteEnd, "1"));
    assert(!action(WaypointDraftAction::PreviewRoutes));
    obstructOptimization = true;
    assert(!action(WaypointDraftAction::Bridge, "1") && g_waypoint->GetDraftStatus(admin).placements == 0);
    obstructOptimization = false;
    assert(action(WaypointDraftAction::Bridge, "1"));
    assert(g_waypoint->GetDraftStatus(admin).placements == 1);
    assert(action(WaypointDraftAction::PreviewRoutes));
    assert(action(WaypointDraftAction::Undo) && g_waypoint->GetDraftStatus(admin).placements == 0);
    assert(!action(WaypointDraftAction::PreviewRoutes));
    assert(action(WaypointDraftAction::Redo) && action(WaypointDraftAction::Apply));
    assert(g_numWaypoints == 3 && g_waypoint->GetActivePath(0)->origin.z == 36.0f);
    assert(g_waypoint->GetActivePath(0)->flags == (WAYPOINT_CAMP | WAYPOINT_GOAL));
    assert(g_waypoint->GetActivePath(1)->flags == WAYPOINT_GOAL);
    assert(g_waypoint->GetActivePath(0)->index[0] == 2 && g_waypoint->GetActivePath(1)->index[0] == 2);

    ebot_analyze_optimize_open.m_eptr = savedOptimize;
    g_waypoint->Initialize();
    assert(fs::remove(fileName));
}

void TestWaypoints(const char* original)
{
    namespace fs = std::filesystem;
    const fs::path directory = "cstrike/addons/ebot/waypoints";
    const fs::path file = directory / "zm_foda.ewp";
    fs::create_directories(directory);
    fs::copy_file(original, file);
    assert(g_waypoint->Load() && g_numWaypoints == 376);
    assert(g_waypoint->Save());
    g_waypoint->SaveOLD();
    assert(fs::is_regular_file(directory / "zm_foda.pwf"));
    assert(!fs::exists(directory / "zm_foda.ewp.tmp"));
    assert(!fs::exists(directory / "zm_foda.pwf.tmp"));
    assert(g_waypoint->Load() && g_numWaypoints == 376);
}
}

int main(int argc, char** argv)
{
    static_assert(sizeof(void*) == 4, "GoldSrc plugin checks require 32-bit code");
    static_assert(sizeof(WaypointHeader) == 80 && sizeof(Path) == 56, "Waypoint ABI changed");
    ConfigureEngine();
    TestContainers();
    TestEngineBoundaries();
    TestEnemyCapacityAndTraceRecovery();
    TestConfiguredBreakables();
    TestMapLaserAvoidance();
    TestAmxxNativeBoundary();
    TestWaypointTeleport();
    TestOpenGroundOptimization();
    assert(catoi("2147483647") == INT_MAX);
    assert(catoi("-2147483648") == INT_MIN);
    assert(catoi("9999999999999") == INT_MAX);
    assert(catoi("-9999999999999") == INT_MIN);
    for (int i = 0; i < 1000; ++i)
    {
        const int roll = CRandomInt(-2, 2);
        assert(roll >= -2 && roll <= 2);
        CRandomInt(INT_MIN, INT_MAX);
    }
    if (argc > 1)
        TestWaypoints(argv[1]);
    puts("Production safety checks passed.");
}
