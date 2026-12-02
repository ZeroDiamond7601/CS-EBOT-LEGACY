#include <cassert>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>
#include <core.h>

extern void LoadEntityData();
extern void ServerDeactivate();

namespace
{
edict_t edicts[34]{};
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
    g_engfuncs.pfnFindEntityInSphere = [](edict_t*, const float*, float) -> edict_t* { return nullptr; };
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

    String text;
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
    player.v.health = 100.0f;
    player.v.deadflag = DEAD_NO;
    assert(IsAlive(&player));
    player.free = true;
    assert(!IsAlive(&player));
    player.free = false;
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

void TestWaypointAimFallback()
{
    assert(g_numWaypoints == 0);
    edict_t& player = edicts[32];
    const entvars_t original = player.v;
    player.v.origin = Vector(100.0f, 0.0f, 0.0f);
    player.v.maxspeed = 250.0f;

    Bot bot(nullptr, 50, 0, 0, 0);
    bot.pev = &player.v;
    bot.m_isAlive = true;
    bot.m_buyingFinished = true;
    bot.m_slowthinktimer = gameGlobals.time + 1.0f;
    bot.m_destOrigin = Vector(100.0f, 100.0f, 0.0f);
    bot.PushTask(TASK_PAUSE, TASKPRI_PAUSE, -1, gameGlobals.time + 1.0f, true);

    bot.Think();
    bot.FacePosition();
    assert(bot.GetCurrentTaskID() == TASK_PAUSE);
    assert(player.v.v_angle.y == 90.0f);
    player.v = original;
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
    TestWaypointAimFallback();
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
