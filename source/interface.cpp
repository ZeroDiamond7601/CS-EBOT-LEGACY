//
// Copyright (c) 2003-2009, by Yet Another POD-Bot Development Team.
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense,
// and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// $Id:$
//

#include <core.h>
#include <climits>

// console vars
ConVar ebot_password("ebot_password", "", VARTYPE_PASSWORD);
ConVar ebot_password_key("ebot_password_key", "ebot_pass");

ConVar ebot_version("ebot_version", PRODUCT_VERSION, VARTYPE_READONLY);
ConVar ebot_showwp("ebot_show_waypoints", "0");

ConVar ebot_analyze_create_goal_waypoints("ebot_analyze_starter_waypoints", "1");

static float secondTimer;
static float updateTimer;
static bool waypointLoadPending;
static unsigned int waypointLoadGeneration;

static constexpr struct
{
	const char* group;
	WaypointMenuScreen screen;
	int key;
	const char* command;
	const char* label;
	WaypointDraftAction action;
} waypointDraftActions[] = {
	{"edit", WaypointMenuScreen::Draft, 1, "start", "Start draft", WaypointDraftAction::Start},
	{"edit", WaypointMenuScreen::Draft, 2, "place", "Place waypoint here", WaypointDraftAction::Place},
	{"edit", WaypointMenuScreen::Draft, 3, "undo", "Undo edit", WaypointDraftAction::Undo},
	{"edit", WaypointMenuScreen::Draft, 4, "redo", "Redo edit", WaypointDraftAction::Redo},
	{"edit", WaypointMenuScreen::Draft, 5, "preview", "Show latest placement", WaypointDraftAction::Preview},
	{"edit", WaypointMenuScreen::Draft, 6, "discard", "Discard draft", WaypointDraftAction::Discard},
	{"edit", WaypointMenuScreen::Draft, 7, "mark", "Mark waypoint at crosshair", WaypointDraftAction::Mark},
	{"link", WaypointMenuScreen::DraftLinks, 1, "connect", "Connect to aimed waypoint", WaypointDraftAction::Connect},
	{"link", WaypointMenuScreen::DraftLinks, 2, "connect-both", "Connect both ways", WaypointDraftAction::ConnectBoth},
	{"link", WaypointMenuScreen::DraftLinks, 3, "preview", "Inspect links to aimed waypoint", WaypointDraftAction::PreviewLink},
	{"link", WaypointMenuScreen::DraftLinks, 4, "disconnect", "Disconnect outgoing link", WaypointDraftAction::Disconnect},
	{"link", WaypointMenuScreen::DraftLinks, 5, "disconnect-both", "Disconnect both ways", WaypointDraftAction::DisconnectBoth},
	{"edit", WaypointMenuScreen::DraftLinks, 6, "move", "Move marked waypoint here", WaypointDraftAction::Move},
	{"edit", WaypointMenuScreen::DraftLinks, 7, "delete", "Delete marked waypoint", WaypointDraftAction::Delete},
	{"edit", WaypointMenuScreen::DraftReview, 1, "validate", "Validate draft", WaypointDraftAction::Validate},
	{"edit", WaypointMenuScreen::DraftReview, 2, "apply", "Validate, save, and apply", WaypointDraftAction::Apply},
	{"edit", WaypointMenuScreen::DraftTools, 1, "select", "Toggle aimed waypoint in selection", WaypointDraftAction::Select},
	{"edit", WaypointMenuScreen::DraftTools, 2, "clear-selection", "Clear selection", WaypointDraftAction::ClearSelection},
	{"edit", WaypointMenuScreen::DraftTools, 3, "snap", "Snap marked waypoint to floor", WaypointDraftAction::Snap},
	{"link", WaypointMenuScreen::DraftTools, 4, "bridge", "Bridge to aimed waypoint", WaypointDraftAction::Bridge},
	{"area", WaypointMenuScreen::DraftArea, 1, "mark", "Mark corner at crosshair", WaypointDraftAction::MarkAreaCorner},
	{"area", WaypointMenuScreen::DraftArea, 2, "preview", "Preview box", WaypointDraftAction::PreviewArea},
	{"area", WaypointMenuScreen::DraftArea, 3, "select", "Select waypoints in box", WaypointDraftAction::SelectArea},
	{"area", WaypointMenuScreen::DraftArea, 4, "floor", "Select on first corner's floor", WaypointDraftAction::SelectAreaFloor},
	{"area", WaypointMenuScreen::DraftArea, 5, "reset", "Clear marked corners", WaypointDraftAction::ResetArea},
	{"route", WaypointMenuScreen::DraftRoutes, 1, "start", "Mark route start at crosshair", WaypointDraftAction::Mark},
	{"route", WaypointMenuScreen::DraftRoutes, 2, "mark", "Mark route end at crosshair", WaypointDraftAction::MarkRouteEnd},
	{"route", WaypointMenuScreen::DraftRoutes, 3, "preview", "Preview both directions", WaypointDraftAction::PreviewRoutes},
	{"edit", WaypointMenuScreen::DraftFlags, 0, "flag", nullptr, WaypointDraftAction::ToggleFlag},
	{"edit", WaypointMenuScreen::DraftSetFlags, 0, "flag-set", nullptr, WaypointDraftAction::SetSelectedFlag},
	{"edit", WaypointMenuScreen::DraftClearFlags, 0, "flag-clear", nullptr, WaypointDraftAction::ClearSelectedFlag},
	{"link", WaypointMenuScreen::DraftLinks, 0, "inspect", nullptr, WaypointDraftAction::PreviewLink}
};

static void RunWaypointDraftAction(edict_t* ent, WaypointDraftAction action, const char* target = nullptr);

static constexpr struct
{
	const char* command;
	const char* label;
	WaypointRouteAction action;
} waypointRouteActions[] = {
	{"start", "Start recording", WaypointRouteAction::Start},
	{"pause", "Pause recording", WaypointRouteAction::Pause},
	{"resume", "Resume recording", WaypointRouteAction::Resume},
	{"finish", "Finish and preview", WaypointRouteAction::Finish},
	{"preview", "Show route preview", WaypointRouteAction::Preview},
	{"accept", "Accept route into draft", WaypointRouteAction::Accept},
	{"discard", "Discard recording", WaypointRouteAction::Discard},
	{"retry", "Retry latest jump, ladder, or drop", WaypointRouteAction::RetryTraversal}
};

static void RunWaypointRouteAction(edict_t* ent, WaypointRouteAction action);

static constexpr struct
{
	const char* command;
	const char* label;
	WaypointFillAction action;
} waypointFillActions[] = {
	{"mark", "Mark corner at crosshair", WaypointFillAction::Mark},
	{"seed", "Seed fill at crosshair", WaypointFillAction::Seed},
	{"preview", "Show fill preview", WaypointFillAction::Preview},
	{"accept", "Accept fill into draft", WaypointFillAction::Accept},
	{"discard", "Discard fill", WaypointFillAction::Discard}
};

static void RunWaypointFillAction(edict_t* ent, WaypointFillAction action);

static constexpr struct
{
	const char* command;
	const char* label;
	WaypointOptimizationAction action;
} waypointOptimizationActions[] = {
	{"preview", "Build pruning preview", WaypointOptimizationAction::Preview},
	{"show", "Show this page in console", WaypointOptimizationAction::Show},
	{"accept", "Accept changes into draft", WaypointOptimizationAction::Accept},
	{"discard", "Discard optimizer preview", WaypointOptimizationAction::Discard}
};

static void RunWaypointOptimizationAction(edict_t* ent, WaypointOptimizationAction action, const char* page = nullptr);
extern ConVar ebot_analyze_optimize_spacing;

static void LoadMapWaypoints(void)
{
	const char* generation = CMD_ARGV(1);
	if (!waypointLoadPending || IsNullString(generation) ||
		strtoul(generation, nullptr, 10) != waypointLoadGeneration)
		return;

	waypointLoadPending = false;
	g_waypoint->Load();
	if (g_numWaypoints <= 0 && !IsZombieMode())
		AutoLoadGameMode();
}

void ebotVersionMSG(edict_t* entity = nullptr)
{
	int buildVersion[4] = { PRODUCT_VERSION_DWORD };
	uint16 bV16[4] = { (uint16)buildVersion[0], (uint16)buildVersion[1], (uint16)buildVersion[2], (uint16)buildVersion[3] };

	char versionData[1024];
	sprintf(versionData,
		"------------------------------------------------\n"
		"%s %s%s\n"
		"Build: %u.%u.%u.%u\n"
		"------------------------------------------------\n"
		"Builded by: %s\n"
		"URL: %s \n"
		"Compiled: %s, %s (UTC +08:00)\n"
		"Meta-Interface Version: %s\n"
		"------------------------------------------------",
		PRODUCT_NAME, PRODUCT_VERSION, PRODUCT_DEV_VERSION_FORTEST,
		bV16[0], bV16[1], bV16[2], bV16[3],
		PRODUCT_AUTHOR, PRODUCT_URL, __DATE__, __TIME__, META_INTERFACE_VERSION);

	if (IsValidPlayer(entity))
		ClientPrint(entity, print_console, "%s", versionData);
	else
		ServerPrintNoTag("%s", versionData);
}

namespace
{
char profileScopeText[] = "\\yBehavior profiles\\w\v\v1. All bots\v2. Terrorists\v3. Counter-Terrorists\v\v0. Back";
char profileChoiceText[] = "\\ySet behavior profile\\w\v\v1. Default\v2. Aggressive\v3. Defensive\v4. Support\v5. Mixed\v6. Use team config\v\v0. Back";
MenuText profileScopeMenu{0x207, profileScopeText};
MenuText profileChoiceMenu{0x23f, profileChoiceText};
const char* const profileNames[] = {"default", "aggressive", "defensive", "support", "mixed", "auto"};

void ApplyProfileCommand(edict_t* ent, int scope, int choice)
{
	int changed = 0;
	if (scope && choice >= 0 && choice <= 5)
	{
		for (int slot = 1; slot <= 32; ++slot)
		{
			Bot* bot = g_botManager->GetBot(slot - 1);
			if (!bot || (scope > 0 && scope != slot) || (scope == -2 && bot->m_team != TEAM_TERRORIST) ||
				(scope == -3 && bot->m_team != TEAM_COUNTER))
				continue;
			bot->ConfigureProfile(choice == 5 ? -1 : choice == 4 ? 1 + changed % 3 : choice);
			++changed;
		}
	}
	char message[150];
	if (changed)
		snprintf(message, sizeof(message), "Applied %s to %d bots.", profileNames[choice], changed);
	else
		snprintf(message, sizeof(message), "No bots changed. Use ebot profile <1-32|all|t|ct> <default|aggressive|defensive|support|mixed|auto>");
	if (IsValidPlayer(ent))
		ClientPrint(ent, print_console, "%s", message);
	else
		ServerPrintNoTag("%s", message);
}
}

int BotCommandHandler_O(edict_t* ent, const String& arg0, const String& arg1, const String& arg2, const String& arg3, const String& arg4, const String /*&arg5*/)
{
	if (!cstricmp(arg0, "profile"))
	{
		if (IsNullString(arg1) && IsValidPlayer(ent))
			DisplayMenuToClient(ent, &profileScopeMenu);
		else
		{
			int scope = !cstricmp(arg1, "all") ? -1 : !cstricmp(arg1, "t") ? -2 : !cstricmp(arg1, "ct") ? -3 : 0;
			if (!scope)
			{
				for (const char* p = arg1.GetBuffer(); p && *p; ++p)
				{
					if (*p < '0' || *p > '9' || scope > 3)
					{
						scope = 0;
						break;
					}
					scope = scope * 10 + *p - '0';
				}
			}
			int choice = -1;
			for (int i = 0; i < ARRAYSIZE_HLSDK(profileNames); ++i)
				if (!cstricmp(arg2, profileNames[i]))
					choice = i;
			ApplyProfileCommand(ent, scope, choice);
		}
		return 1;
	}
	if (cstricmp(arg0, "addbot") == 0 || cstricmp(arg0, "add") == 0 ||
		cstricmp(arg0, "addbot_hs") == 0 || cstricmp(arg0, "addhs") == 0 ||
		cstricmp(arg0, "addbot_t") == 0 || cstricmp(arg0, "add_t") == 0 ||
		cstricmp(arg0, "addbot_ct") == 0 || cstricmp(arg0, "add_ct") == 0)
		ServerPrint("Pls use the command to change it");

	// kicking off one bot from the terrorist team
	else if (cstricmp(arg0, "kickbot_t") == 0 || cstricmp(arg0, "kick_t") == 0)
		g_botManager->RemoveFromTeam(TEAM_TERRORIST);

	// kicking off one bot from the counter-terrorist team
	else if (cstricmp(arg0, "kickbot_ct") == 0 || cstricmp(arg0, "kick_ct") == 0)
		g_botManager->RemoveFromTeam(TEAM_COUNTER);

	// kills all bots on the terrorist team
	else if (cstricmp(arg0, "killbots_t") == 0 || cstricmp(arg0, "kill_t") == 0)
		g_botManager->KillAll(TEAM_TERRORIST);

	// kills all bots on the counter-terrorist team
	else if (cstricmp(arg0, "killbots_ct") == 0 || cstricmp(arg0, "kill_ct") == 0)
		g_botManager->KillAll(TEAM_COUNTER);

	// list all bots playeing on the server
	else if (cstricmp(arg0, "listbots") == 0 || cstricmp(arg0, "list") == 0)
		g_botManager->ListBots();

	// kick off all bots from the played server
	else if (cstricmp(arg0, "kickbots") == 0 || cstricmp(arg0, "kickall") == 0)
		g_botManager->RemoveAll();

	// kill all bots on the played server
	else if (cstricmp(arg0, "killbots") == 0 || cstricmp(arg0, "killall") == 0)
		g_botManager->KillAll();

	// kick off one random bot from the played server
	else if (cstricmp(arg0, "kickone") == 0 || cstricmp(arg0, "kick") == 0)
		g_botManager->RemoveRandom();

	// fill played server with bots
	else if (cstricmp(arg0, "fillserver") == 0 || cstricmp(arg0, "fill") == 0)
		g_botManager->FillServer(catoi(arg1), IsNullString(arg2) ? -1 : catoi(arg2), IsNullString(arg3) ? -1 : catoi(arg3), IsNullString(arg4) ? -1 : catoi(arg4));

	// set entity action with command
	else if (cstricmp(arg0, "setentityaction") == 0)
		SetEntityAction(catoi(arg1), catoi(arg2), catoi(arg3));

	// swap counter-terrorist and terrorist teams
	else if (cstricmp(arg0, "swaptteams") == 0 || cstricmp(arg0, "swap") == 0)
	{
		for (const auto& client : g_clients)
		{
			if (client.index < 0)
				continue;

			if (FNullEnt(client.ent))
				continue;

			if (!(client.flags & CFLAG_USED))
				continue;

			if (IsValidBot(client.ent))
				FakeClientCommand(client.ent, "chooseteam; menuselect %d; menuselect 5", GetTeam(client.ent) == TEAM_COUNTER ? 1 : 2);
			else
				(*g_engfuncs.pfnClientCommand) (client.ent, "chooseteam; menuselect %d; menuselect 5", GetTeam(client.ent) == TEAM_COUNTER ? 1 : 2);
		}
	}

	// select the weapon mode for bots
	else if (cstricmp(arg0, "weaponmode") == 0 || cstricmp(arg0, "wmode") == 0)
	{
		const int selection = catoi(arg1);

		// check is selected range valid
		if (selection >= 1 && selection <= 7)
			g_botManager->SetWeaponMode(selection);
		else
			ClientPrint(ent, print_withtag, "Choose weapon from 1 to 7 range");
	}

	// force all bots to vote to specified map
	else if (cstricmp(arg0, "votemap") == 0)
	{
		if (!IsNullString(arg1))
		{
			const int nominatedMap = catoi(arg1);

			// loop through all players
			for (const auto& bot : g_botManager->m_bots)
			{
				if (bot != nullptr)
					bot->m_voteMap = nominatedMap;
			}

			ClientPrint(ent, print_withtag, "All dead bots will vote for map #%d", nominatedMap);
		}
	}

	// force bots to execute client command
	else if (cstricmp(arg0, "sendcmd") == 0 || cstricmp(arg0, "order") == 0)
	{
		if (IsNullString(arg1))
			return 1;

		edict_t* cmd = INDEXENT(catoi(arg1) - 1);

		if (IsValidBot(cmd))
		{
			FakeClientCommand(cmd, "%s", arg2.GetBuffer());
			ClientPrint(cmd, print_withtag, "E-Bot %s executing command %s", GetEntityName(ent), &arg2[0]);
		}
		else
			ClientPrint(cmd, print_withtag, "Player is NOT Bot!");
	}

	// display current time on the server
	else if (cstricmp(arg0, "ctime") == 0 || cstricmp(arg0, "time") == 0)
	{
		time_t tickTime = time(nullptr);
		tm* localTime = localtime(&tickTime);

		char date[32];
		strftime(date, 31, "--- Current Time: %H:%M:%S ---", localTime);

		ClientPrint(ent, print_center, date);
	}

	// displays bot about information
	else if (cstricmp(arg0, "about_bot") == 0 || cstricmp(arg0, "about") == 0)
	{
		if (g_gameVersion == CSVER_VERYOLD || g_gameVersion == HALFLIFE)
		{
			ServerPrint("Cannot do this on your game version");
			return 1;
		}

		char aboutData[] =
			"+---------------------------------------------------------------------------------+\n"
			" The E-BOT for Counter-Strike 1.6 " PRODUCT_SUPPORT_VERSION "\n"
			" Made by " PRODUCT_AUTHOR ", Based on SyPB & YaPB\n"
			" Website: " PRODUCT_URL "\n"
			"+---------------------------------------------------------------------------------+\n";

		HudMessage(ent, true, Color(CRandomInt(33, 255), CRandomInt(33, 255), CRandomInt(33, 255)), aboutData);
	}

	// displays version information
	else if (cstricmp(arg0, "version") == 0 || cstricmp(arg0, "ver") == 0)
		ebotVersionMSG(ent);

	// display some sort of help information
	else if (cstricmp(arg0, "?") == 0 || cstricmp(arg0, "help") == 0)
	{
		ClientPrint(ent, print_console, "E-Bot Commands:");
		ClientPrint(ent, print_console, "ebot version            - display version information");
		ClientPrint(ent, print_console, "ebot about              - show bot about information");
		//ClientPrint (ent, print_console, "ebot add                - create a e-bot in current game.");
		ClientPrint(ent, print_console, "ebot fill               - fill the server with random e-bots");
		ClientPrint(ent, print_console, "ebot kickall            - disconnects all e-bots from current game");
		ClientPrint(ent, print_console, "ebot killbots           - kills all e-bots in current game");
		ClientPrint(ent, print_console, "ebot kick               - disconnect one random e-bot from game");
		ClientPrint(ent, print_console, "ebot weaponmode         - select e-bot weapon mode");
		ClientPrint(ent, print_console, "ebot votemap            - allows dead e-bots to vote for specific map");
		ClientPrint(ent, print_console, "ebot cmenu              - displaying e-bots command menu");
		ClientPrint(ent, print_console, "ebot_add                - adds a e-bot in current game");

		const char* waypointHelp =
			"ebot wp status          - show waypoint load and analyzer status\n"
			"ebot wp counts          - count waypoints by flag\n"
			"ebot wp search <flag> [page] - list matching waypoints\n"
			"ebot wp teleport <index> - move an in-game admin to a waypoint\n"
			"ebot wp edit <action>   - edit an isolated waypoint draft\n"
			"ebot wp link <action>   - connect or preview draft waypoints\n"
			"ebot wp route <action>  - inspect a draft route in both directions\n"
			"ebot wp record <action> - record walking and traversal links for a waypoint draft\n"
			"ebot wp fill <action>   - generate waypoints in a marked area\n"
			"ebot wp area <action>   - select draft waypoints in a marked area\n"
			"ebot wp optimize <action> - preview and prune open-ground waypoints";
		if (FNullEnt(ent) || ent == g_hostEntity)
			ServerPrintNoTag("%s", waypointHelp);
		else
			ClientPrint(ent, print_console, "%s", waypointHelp);

		if (!IsDedicatedServer())
			ServerPrintNoTag("ebot sgdwp on           - New making waypoint system from ebot");

		if (cstricmp(arg1, "full") == 0 || cstricmp(arg1, "f") == 0 || cstricmp(arg1, "?") == 0)
		{
			ClientPrint(ent, print_console, "ebot add_t              - creates one random e-bot to terrorist team");
			ClientPrint(ent, print_console, "ebot add_ct             - creates one random e-bot to ct team");
			ClientPrint(ent, print_console, "ebot kick_t             - disconnect one random e-bot from terrorist team");
			ClientPrint(ent, print_console, "ebot kick_ct            - disconnect one random e-bot from ct team");
			ClientPrint(ent, print_console, "ebot kill_t             - kills all e-bots on terrorist team");
			ClientPrint(ent, print_console, "ebot kill_ct            - kills all e-bots on ct team");
			ClientPrint(ent, print_console, "ebot list               - display list of e-bots currently playing");
			ClientPrint(ent, print_console, "ebot order              - execute specific command on specified e-bot");
			ClientPrint(ent, print_console, "ebot time               - displays current time on server");
			ClientPrint(ent, print_console, "ebot deletewp           - delete waypoint file from hard disk (permanently)");

			if (!IsDedicatedServer())
			{
				ServerPrintNoTag("ebot autowp            - toggle autowppointing");
				ServerPrintNoTag("ebot wp                - toggle waypoint showing");
				ServerPrintNoTag("ebot wp on noclip      - enable noclip cheat");
				ServerPrintNoTag("ebot wp save nocheck   - save waypoints without checking");
				ServerPrintNoTag("ebot wp add            - open menu for waypoint creation");
				ServerPrintNoTag("ebot wp menu           - open main waypoint menu");
				ServerPrintNoTag("ebot wp addbasic       - creates basic waypoints on map");
				ServerPrintNoTag("ebot wp find           - show direction to specified waypoint");
				ServerPrintNoTag("ebot wp load           - wload the waypoint file from hard disk");
				ServerPrintNoTag("ebot wp check          - checks if all waypoints connections are valid");
				ServerPrintNoTag("ebot wp cache          - cache nearest waypoint");
				ServerPrintNoTag("ebot wp setradius      - manually sets the wayzone radius for this waypoint");
				ServerPrintNoTag("ebot path autodistance - opens menu for setting autopath maximum distance");
				ServerPrintNoTag("ebot path cache        - remember the nearest to player waypoint");
				ServerPrintNoTag("ebot path create       - opens menu for path creation");
				ServerPrintNoTag("ebot path delete       - delete path from cached to nearest waypoint");
				ServerPrintNoTag("ebot path create_in    - creating incoming path connection");
				ServerPrintNoTag("ebot path create_out   - creating outgoing path connection");
				ServerPrintNoTag("ebot path create_both  - creating both-ways path connection");
			}
		}
	}

	// sets health for all available bots
	else if (cstricmp(arg0, "sethealth") == 0 || cstricmp(arg0, "health") == 0)
	{
		if (IsNullString(arg1))
			ClientPrint(ent, print_withtag, "Please specify health");
		else
		{
			ClientPrint(ent, print_withtag, "E-Bot health is set to %d%%", catoi(arg1));

			for (const auto& bot : g_botManager->m_bots)
			{
				if (bot != nullptr)
					bot->pev->health = cabsf(static_cast <float> (catof(arg1)));
			}
		}
	}

	// displays main bot menu
	else if (cstricmp(arg0, "botmenu") == 0 || cstricmp(arg0, "menu") == 0)
		DisplayMenuToClient(ent, &g_menus[0]);

	// display command menu
	else if (cstricmp(arg0, "cmdmenu") == 0 || cstricmp(arg0, "cmenu") == 0)
	{
		if (IsAlive(ent))
			DisplayMenuToClient(ent, &g_menus[18]);
		else
		{
			DisplayMenuToClient(ent, nullptr); // reset menu display
			CenterPrint("You're dead, and have no access to this menu");
		}
	}
	// some debug routines
	else if (cstricmp(arg0, "debug") == 0)
	{
		if (!cstricmp(arg1, "fire") || !cstricmp(arg1, "firing"))
		{
			NavigationCommand(ent, !cstricmp(arg2, "stats") ? "firestats" : "fire");
			return 1;
		}
		// test random number generator
		if (cstricmp(arg0, "randgen") == 0)
		{
			for (int i = 0; i < 500; i++)
				ServerPrintNoTag("Result Range[0 - 100]: %d", CRandomInt(0, 100));
		}
	}

	// Waypoint inspection, teleport, and drafts also work on dedicated servers.
	else if (cstricmp(arg0, "waypoint") == 0 || cstricmp(arg0, "wp") == 0 || cstricmp(arg0, "wpt") == 0)
	{
		if (cstricmp(arg1, "inspect") == 0)
		{
			NavigationCommand(ent, arg2.GetBuffer());
			return 1;
		}
		if (cstricmp(arg1, "status") == 0)
		{
			g_waypoint->PrintStatus(ent);
			return 1;
		}
		if (cstricmp(arg1, "counts") == 0)
		{
			g_waypoint->PrintFlagCounts(ent);
			return 1;
		}
		if (cstricmp(arg1, "search") == 0)
		{
			g_waypoint->PrintFlagSearch(ent, arg2.GetBuffer(), arg3.GetBuffer());
			return 1;
		}
		if (cstricmp(arg1, "teleport") == 0)
		{
			g_waypoint->TeleportToWaypoint(ent, arg2.GetBuffer());
			return 1;
		}
		if (cstricmp(arg1, "record") == 0)
		{
			for (const auto& item : waypointRouteActions)
			{
				if (cstricmp(arg2, item.command) == 0)
				{
					RunWaypointRouteAction(ent, item.action);
					return 1;
				}
			}
			constexpr char usage[] = "Usage: ebot wp record <start|pause|resume|finish|preview|accept|discard|retry>";
			if (FNullEnt(ent) || ent == g_hostEntity)
				ServerPrintNoTag("%s", usage);
			else
				ClientPrint(ent, print_console, "%s", usage);
			return 1;
		}
		if (cstricmp(arg1, "fill") == 0)
		{
			for (const auto& item : waypointFillActions)
			{
				if (cstricmp(arg2, item.command) == 0)
				{
					RunWaypointFillAction(ent, item.action);
					return 1;
				}
			}
			constexpr char usage[] = "Usage: ebot wp fill <mark|seed|preview|accept|discard>";
			if (FNullEnt(ent) || ent == g_hostEntity)
				ServerPrintNoTag("%s", usage);
			else
				ClientPrint(ent, print_console, "%s", usage);
			return 1;
		}
		if (cstricmp(arg1, "optimize") == 0)
		{
			if (cstricmp(arg2, "selected") == 0)
			{
				RunWaypointOptimizationAction(ent, WaypointOptimizationAction::PreviewSelected, arg3.GetBuffer());
				return 1;
			}
			if (cstricmp(arg2, "spacing") == 0)
			{
				RunWaypointOptimizationAction(ent, WaypointOptimizationAction::Spacing, arg3.GetBuffer());
				return 1;
			}
			for (const auto& item : waypointOptimizationActions)
			{
				if (cstricmp(arg2, item.command) == 0)
				{
					RunWaypointOptimizationAction(ent, item.action, arg3.GetBuffer());
					return 1;
				}
			}
			constexpr char usage[] = "Usage: ebot wp optimize <preview|selected> [open|corridor|duplicates|radius|links|all], "
				"show [page], accept, discard, or spacing [on|off]";
			if (FNullEnt(ent) || ent == g_hostEntity)
				ServerPrintNoTag("%s", usage);
			else
				ClientPrint(ent, print_console, "%s", usage);
			return 1;
		}
		const bool draftLink = cstricmp(arg1, "link") == 0;
		const bool draftRoute = cstricmp(arg1, "route") == 0;
		const bool draftArea = cstricmp(arg1, "area") == 0;
		if (draftLink || draftRoute || draftArea || cstricmp(arg1, "edit") == 0)
		{
			for (const auto& item : waypointDraftActions)
			{
				if (cstricmp(arg1, item.group) == 0 && cstricmp(arg2, item.command) == 0)
				{
					RunWaypointDraftAction(ent, item.action, arg3.GetBuffer());
					return 1;
				}
			}
			const char* usage = draftLink ?
				"Usage: ebot wp link <connect|connect-both|disconnect|disconnect-both|inspect|preview|bridge> [index]" :
				draftRoute ? "Usage: ebot wp route <start|mark|preview> [index]" :
				draftArea ? "Usage: ebot wp area <mark|select|floor|reset> or ebot wp area preview [floor]" :
				"Usage: ebot wp edit <start|place|undo|redo|preview|discard|validate|apply>, "
				"<mark|move|delete|select|snap> [index], clear-selection, or <flag|flag-set|flag-clear> <name>";
			if (FNullEnt(ent) || ent == g_hostEntity)
				ServerPrintNoTag("%s", usage);
			else
				ClientPrint(ent, print_console, "%s", usage);
			return 1;
		}

		if (IsDedicatedServer() || FNullEnt(g_hostEntity))
			return 2;

		// enables or disable waypoint displaying
		if (cstricmp(arg1, "analyze") == 0)
		{
			if (g_waypoint->StartAnalysis(ebot_analyze_create_goal_waypoints.GetBool()))
				ServerPrint("Waypoint analysis started");
			else
				ServerPrint("Waypoint analysis could not start or is already running");
		}

		else if (cstricmp(arg1, "analyzeoff") == 0)
			g_waypoint->FinishAnalysis();

		else if (cstricmp(arg1, "analyzefix") == 0)
		{
			g_waypoint->AnalyzeDeleteUselessWaypoints();
			ServerCommand("ebot wp on");
		}

		else if (cstricmp(arg1, "on") == 0)
		{;
			g_waypointOn = true;
			ServerPrint("Waypoint Editing Enabled");

			ServerCommand("ebot wp mdl on");
		}

		// enables noclip cheat
		else if (cstricmp(arg1, "noclip") == 0)
		{
			if (g_editNoclip)
			{
				g_hostEntity->v.movetype = MOVETYPE_WALK;
				ServerPrint("Noclip Cheat Disabled");
			}
			else
			{
				g_hostEntity->v.movetype = MOVETYPE_NOCLIP;
				ServerPrint("Noclip Cheat Enabled");
			}

			g_editNoclip ^= true; // switch on/off (XOR it!)
		}

		// switching waypoint editing off
		else if (cstricmp(arg1, "off") == 0)
		{
			g_waypointOn = false;
			g_editNoclip = false;
			g_hostEntity->v.movetype = MOVETYPE_WALK;

			ServerPrint("Waypoint Editing Disabled");
			ServerCommand("ebot wp mdl off");
		}

		// toggles displaying player models on spawn spots
		else if (cstricmp(arg1, "mdl") == 0 || cstricmp(arg1, "models") == 0)
		{
			edict_t* spawnEntity = nullptr;

			if (cstricmp(arg2, "on") == 0)
			{
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_start")))
					spawnEntity->v.effects &= ~EF_NODRAW;
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_deathmatch")))
					spawnEntity->v.effects &= ~EF_NODRAW;
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_vip_start")))
					spawnEntity->v.effects &= ~EF_NODRAW;

				ServerCommand("mp_roundtime 9"); // reset round time to maximum
				ServerCommand("mp_timelimit 0"); // disable the time limit
				ServerCommand("mp_freezetime 0"); // disable freezetime
			}
			else if (cstricmp(arg2, "off") == 0)
			{
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_start")))
					spawnEntity->v.effects |= EF_NODRAW;
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_deathmatch")))
					spawnEntity->v.effects |= EF_NODRAW;
				while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_vip_start")))
					spawnEntity->v.effects |= EF_NODRAW;
			}
		}

		// show direction to specified waypoint
		else if (cstricmp(arg1, "find") == 0)
			g_waypoint->SetFindIndex(catoi(arg2));

		// opens adding waypoint menu
		else if (cstricmp(arg1, "add") == 0)
		{
			g_waypointOn = true;  // turn waypoints on
			DisplayMenuToClient(g_hostEntity, &g_menus[12]);
		}

		// sets mesh for waypoint
		else if (cstricmp(arg1, "setmesh") == 0)
		{
			if (IsNullString(arg2))
				ClientPrint(ent, print_withtag, "Please set mesh <number>");
			else
			{
				const int index = g_waypoint->FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
				if (IsValidWaypoint(index))
				{
					g_waypoint->GetPath(index)->mesh = catoi(arg2);
					ClientPrint(ent, print_withtag, "Waypoint mesh set to %d", static_cast <int> (g_waypoint->GetPath(index)->mesh));
				}
				else
					ClientPrint(ent, print_withtag, "Waypoint is not valid");
			}
		}

		// sets gravity for waypoint
		else if (cstricmp(arg1, "setgravity") == 0)
		{
			if (IsNullString(arg2))
				ClientPrint(ent, print_withtag, "Please set gravity <number>");
			else
			{
				const int index = g_waypoint->FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
				if (IsValidWaypoint(index))
				{
					g_waypoint->GetPath(index)->gravity = cabsf(catof(arg2));
					ClientPrint(ent, print_withtag, "Waypoint gravity set to %f", g_waypoint->GetPath(index)->gravity);
				}
				else
					ClientPrint(ent, print_withtag, "Waypoint is not valid");
			}
		}

		// creates basic waypoints on the map (ladder/spawn points/goals)
		else if (cstricmp(arg1, "addbasic") == 0)
		{
			g_waypoint->CreateBasic();
			CenterPrint("Basic waypoints was Created");
		}

		// delete nearest to host edict waypoint
		else if (cstricmp(arg1, "delete") == 0)
		{
			g_waypointOn = true; // turn waypoints on
			g_waypoint->Delete();
		}

		// save waypoint data into file on hard disk
		else if (cstricmp(arg1, "save") == 0)
		{
			if (FStrEq(arg2, "pwf") || FStrEq(arg2, "old"))
			{
				g_waypoint->SaveOLD();
				ServerPrint("Waypoints Saved As PWF");
				CenterPrint("Waypoints are saved as pwf");
			}
			else if (FStrEq(arg2, "nocheck"))
			{
				if (g_waypoint->Save())
					ServerPrint("Waypoints Saved");
			}
			else if (g_waypoint->NodesValid() && g_waypoint->Save())
				ServerPrint("Waypoints Saved");
		}

		// load all waypoints again (overrides all changes, that wasn't saved)
		else if (cstricmp(arg1, "load") == 0)
		{
			if (g_waypoint->Load())
				ServerPrint("Waypoints loaded");
		}

		// check all nodes for validation
		else if (cstricmp(arg1, "check") == 0)
		{
			if (g_waypoint->NodesValid())
				CenterPrint("Nodes work Fine");
		}

		// opens menu for setting (removing) waypoint flags
		else if (cstricmp(arg1, "flags") == 0)
			DisplayMenuToClient(g_hostEntity, &g_menus[13]);

		// setting waypoint radius
		else if (cstricmp(arg1, "setradius") == 0)
			g_waypoint->SetRadius(catoi(arg2));

		// remembers nearest waypoint
		else if (cstricmp(arg1, "cache") == 0)
			g_waypoint->CacheWaypoint();

		// displays waypoint menu
		else if (cstricmp(arg1, "menu") == 0)
			DisplayMenuToClient(g_hostEntity, &g_menus[9]);

		// otherwise display waypoint current status
		else
			ServerPrint("Waypoints are %s", g_waypointOn == true ? "Enabled" : "Disabled");
	}

	// path waypoint editing system (supported only on listen server)
	else if (cstricmp(arg0, "pathwaypoint") == 0 || cstricmp(arg0, "path") == 0 || cstricmp(arg0, "pwp") == 0)
	{
		if (IsDedicatedServer() || FNullEnt(g_hostEntity))
			return 2;

		// opens path creation menu
		if (cstricmp(arg1, "create") == 0)
			DisplayMenuToClient(g_hostEntity, &g_menus[20]);

		// creates incoming path from the cached waypoint
		else if (cstricmp(arg1, "create_in") == 0)
			g_waypoint->CreatePath(PATHCON_INCOMING);

		// creates outgoing path from current waypoint
		else if (cstricmp(arg1, "create_out") == 0)
			g_waypoint->CreatePath(PATHCON_OUTGOING);

		// creates bidirectional path from cahed to current waypoint
		else if (cstricmp(arg1, "create_both") == 0)
			g_waypoint->CreatePath(PATHCON_BOTHWAYS);

		// creates jump path from cahed to current waypoint
		else if (cstricmp(arg1, "create_jump") == 0)
			g_waypoint->CreatePath(PATHCON_JUMPING);

		// creates boosting path from cahed to current waypoint
		else if (cstricmp(arg1, "create_boost") == 0)
			g_waypoint->CreatePath(PATHCON_BOOSTING);

		// creates visible only path from cahed to current waypoint
		else if (cstricmp(arg1, "create_visible") == 0)
			g_waypoint->CreatePath(PATHCON_VISIBLE);

		// delete special path
		else if (cstricmp(arg1, "delete") == 0)
			g_waypoint->DeletePath();

		// sets auto path maximum distance
		else if (cstricmp(arg1, "autodistance") == 0)
			DisplayMenuToClient(g_hostEntity, &g_menus[19]);
	}

	// automatic waypoint handling (supported only on listen server)
	else if (cstricmp(arg0, "autowaypoint") == 0 || cstricmp(arg0, "autowp") == 0)
	{
		if (IsDedicatedServer() || FNullEnt(g_hostEntity))
			return 2;

		// enable autowaypointing
		if (cstricmp(arg1, "on") == 0)
		{
			g_autoWaypoint = true;
			g_waypointOn = true; // turn this on just in case
		}

		// disable autowaypointing
		else if (cstricmp(arg1, "off") == 0)
			g_autoWaypoint = false;

		// display status
		ServerPrint("Auto-Waypoint %s", g_autoWaypoint ? "Enabled" : "Disabled");
	}
	
	else if (cstricmp(arg0, "sgdwaypoint") == 0 || cstricmp(arg0, "sgdwp") == 0)
	{
		if (IsDedicatedServer() || FNullEnt(g_hostEntity))
			return 2;
		g_waypoint->SgdWp_Set(arg1);
	}
		return 0; // command is not handled by bot

	return 1; // command was handled by bot
}

int BotCommandHandler(edict_t* ent, const char* arg0, const char* arg1, const char* arg2, const char* arg3, const char* arg4, const char* arg5)
{
	return BotCommandHandler_O(ent, arg0, arg1, arg2, arg3, arg4, arg5);
}

void CommandHandler(void)
{
	// this function is the dedicated server command handler for the new ebot server command we
	// registered at game start. It will be called by the engine each time a server command that
	// starts with "ebot" is entered in the server console. It works exactly the same way as
	// ClientCommand() does, using the CmdArgc() and CmdArgv() facilities of the engine. Argv(0)
	// is the server command itself (here "ebot") and the next ones are its arguments. Just like
	// the stdio command-line parsing in C when you write "long main (long argc, char **argv)".

	// check status for dedicated server command
	BotCommandHandler(g_hostEntity, IsNullString(CMD_ARGV(1)) ? "help" : CMD_ARGV(1), CMD_ARGV(2), CMD_ARGV(3), CMD_ARGV(4), CMD_ARGV(5), CMD_ARGV(6));
}

void ebot_Version_Command(void)
{
	ebotVersionMSG();
}

void CheckEntityAction(void)
{
	int i;
	int workEntityWork = 0;
	edict_t* entity = nullptr;

	for (i = 0; i < entityNum; i++)
	{
		if (g_entityId[i] == -1)
			continue;

		entity = GetTrackedEntity(i);
		if (FNullEnt(entity) || entity->v.effects & EF_NODRAW)
			continue;

		char action[33] = "Unknown", team[33];
		if (g_entityAction[i] == 1)
			sprintf(action, "Enemy");
		else if (g_entityAction[i] == 2)
			sprintf(action, "Need Avoid");
		else if (g_entityAction[i] == 3)
			sprintf(action, "Pick Up");
		sprintf(team, (g_entityTeam[i] == TEAM_COUNTER) ? "CT" : (g_entityTeam[i] == TEAM_TERRORIST) ? "TR" : "Team-%d", g_entityTeam[i]);

		workEntityWork++;
		ServerPrintNoTag("Entity Num: %d | Action: %d (%s) | Team: %d (%s) | Entity Name: %s", workEntityWork, g_entityAction[i], action, g_entityTeam[i], team, GetEntityName(entity));
	}

	ServerPrintNoTag("Total Entity Action Num: %d", workEntityWork);
}

void LoadEntityData(void)
{
	edict_t* entity;

	for (int i = 0; i < entityNum; i++)
	{
		if (g_entityId[i] == -1)
			continue;

		entity = GetTrackedEntity(i);
		if (FNullEnt(entity) || !IsAlive(entity))
		{
			SetEntityActionData(i);
			continue;
		}

		if (g_entityGetWpTime[i] + 1.55f < engine->GetTime() || g_entityWpIndex[i] == -1)
			SetEntityWaypoint(entity);
	}

	for (int i = 0; i < ARRAYSIZE_HLSDK(g_clients); i++)
	{
		entity = i < engine->GetMaxClients() ? INDEXENT(i + 1) : nullptr;

		if (entity == nullptr || FNullEnt(entity) || entity->free || !(entity->v.flags & (FL_CLIENT | FL_FAKECLIENT)))
		{
			g_clients[i] = Clients{};
			g_clients[i].wpIndex = -1;
			g_clients[i].wpIndex2 = -1;
			g_clients[i].index = -1;
			g_clients[i].team = TEAM_COUNT;
			continue;
		}

		if (g_clients[i].ent != entity || g_clients[i].serial != entity->serialnumber)
		{
			g_clients[i] = Clients{};
			g_clients[i].wpIndex = g_clients[i].wpIndex2 = -1;
			g_radioSelect[i] = 0;
		}
		g_clients[i].ent = entity;
		g_clients[i].serial = entity->serialnumber;
		g_clients[i].index = i;
		g_clients[i].flags |= CFLAG_USED;

		if (IsAlive(entity))
			g_clients[i].flags |= CFLAG_ALIVE;
		else
			g_clients[i].flags &= ~CFLAG_ALIVE;

		if (g_clients[i].flags & CFLAG_ALIVE)
		{
			// get team
			g_clients[i].team = GetTeam(entity);

			// keep the clipping mode enabled, or it can be turned off after new round has started
			if (g_hostEntity == entity && g_editNoclip && g_waypointOn)
				entity->v.movetype = MOVETYPE_NOCLIP;

			g_clients[i].origin = GetEntityOrigin(entity);
			if (g_clients[i].getWPTime + 1.25f < engine->GetTime() || (g_clients[i].wpIndex == -1 && g_clients[i].wpIndex2 == -1))
				SetEntityWaypoint(entity);

			continue;
		}

		g_clients[i].wpIndex = -1;
		g_clients[i].wpIndex2 = -1;
		g_clients[i].getWpOrigin = nullvec;
		g_clients[i].getWPTime = 0.0f;
		g_clients[i].team = TEAM_COUNT;
	}
}

void AddBot(void)
{
	g_botManager->AddRandom();
}

void AddBot_TR(void)
{
	g_botManager->AddBot("", -1, -1, 1, -1);
}

void AddBot_CT(void)
{
	g_botManager->AddBot("", -1, -1, 2, -1);
}

void InitConfig(void)
{
	File fp;
	char line[256];

	KwChat replyKey;

	#define SKIP_COMMENTS() if ((line[0] == '/') || (line[0] == '\r') || (line[0] == '\n') || (line[0] == 0) || (line[0] == ' ') || (line[0] == '\t')) continue;

	if (!g_botNames.IsEmpty())
	{
		ITERATE_ARRAY(g_botNames, j)
			g_botNames[j].isUsed = false;
	}

	// NAMING SYSTEM INITIALIZATION
	if (g_botNames.IsEmpty() && OpenConfig("names.cfg", "Name configuration file not found.", &fp))
	{
		while (fp.GetBuffer(line, 255))
		{
			SKIP_COMMENTS();

			cstrtrim(line);
			NameItem item;

			line[32] = 0;
			item.name = line;
			item.isUsed = false;

			g_botNames.Push(item);
		}

		fp.Close();
	}

	// CHAT SYSTEM CONFIG INITIALIZATION
	if (g_chatFactory.IsEmpty())
	{
		if (g_chatFactory.SetSize(CHAT_NUM) && OpenConfig("chat.cfg", "Chat file not found.", &fp))
		{
			int chatType = -1;
			const auto finishReplyGroup = [&replyKey]()
			{
				if (!replyKey.keywords.IsEmpty() && !replyKey.replies.IsEmpty())
					g_replyFactory.Push(replyKey);
				replyKey.keywords.Destroy();
				replyKey.replies.Destroy();
			};

			while (fp.GetBuffer(line, 255))
			{
				SKIP_COMMENTS();
				const char* command = GetField(line, 0, 1);
				if (command[0] == '[' && chatType == 3)
					finishReplyGroup();

				if (cstrcmp(command, "[KILLED]") == 0)
				{
					chatType = 0;
					continue;
				}
				else if (cstrcmp(command, "[BOMBPLANT]") == 0)
				{
					chatType = 1;
					continue;
				}
				else if (cstrcmp(command, "[DEADCHAT]") == 0)
				{
					chatType = 2;
					continue;
				}
				else if (cstrcmp(command, "[REPLIES]") == 0)
				{
					chatType = 3;
					continue;
				}
				else if (cstrcmp(command, "[UNKNOWN]") == 0)
				{
					chatType = 4;
					continue;
				}
				else if (cstrcmp(command, "[TEAMATTACK]") == 0)
				{
					chatType = 5;
					continue;
				}
				else if (cstrcmp(command, "[WELCOME]") == 0)
				{
					chatType = 6;
					continue;
				}
				else if (cstrcmp(command, "[TEAMKILL]") == 0)
				{
					chatType = 7;
					continue;
				}

				if (chatType != 3)
					line[79] = 0;

				cstrtrim(line);

				switch (chatType)
				{
				case 0:
					g_chatFactory[CHAT_KILL].Push(line);
					break;

				case 1:
					g_chatFactory[CHAT_PLANTBOMB].Push(line);
					break;

				case 2:
					g_chatFactory[CHAT_DEAD].Push(line);
					break;

				case 3:
					if (cstrstr(line, "@KEY") != nullptr)
					{
						finishReplyGroup();
						replyKey.keywords = String(&line[4]).Split(',');

						ITERATE_ARRAY(replyKey.keywords, i)
							replyKey.keywords[i].Trim().TrimQuotes();
					}
					else if (!replyKey.keywords.IsEmpty())
						replyKey.replies.Push(line);

					break;

				case 4:
					g_chatFactory[CHAT_NOKW].Push(line);
					break;

				case 5:
					g_chatFactory[CHAT_TEAMATTACK].Push(line);
					break;

				case 6:
					g_chatFactory[CHAT_HELLO].Push(line);
					break;

				case 7:
					g_chatFactory[CHAT_TEAMKILL].Push(line);
					break;
				}
			}

			finishReplyGroup();
			fp.Close();
		}
		else
		{
			extern ConVar ebot_chat;
			ebot_chat.SetInt(0);
		}
	}

	// GENERAL DATA INITIALIZATION
	if (OpenConfig("general.cfg", "General configuration file not found. Loading defaults", &fp))
	{
		while (fp.GetBuffer(line, 255))
		{
			SKIP_COMMENTS();

			Array <String> pair = String(line).Split('=');

			if (pair.GetElementNumber() != 2)
				continue;

			pair[0].Trim();

			const bool standard = pair[0] == "MapStandard";
			const bool assassination = pair[0] == "MapAS";
			int* preferences = nullptr;
			if (pair[0] == "PersonalityNormal")
				preferences = g_normalWeaponPrefs;
			else if (pair[0] == "PersonalityRusher")
				preferences = g_rusherWeaponPrefs;
			else if (pair[0] == "PersonalityCareful")
				preferences = g_carefulWeaponPrefs;

			const bool skill = pair[0].Contains("Skill");
			if (!standard && !assassination && preferences == nullptr && !skill)
				continue;

			const int expected = skill ? 8 : Const_NumWeapons;
			double parsed[Const_NumWeapons];
			const char* input = pair[1].GetBuffer();
			bool valid = true;
			for (int i = 0; valid && i < expected; ++i)
			{
				char* end = nullptr;
				if (skill)
				{
					parsed[i] = strtod(input, &end);
					const double min = i < 4 ? -static_cast<double>(FLT_MAX) : INT_MIN;
					const double max = i < 4 ? static_cast<double>(FLT_MAX) : INT_MAX;
					valid = parsed[i] >= min && parsed[i] <= max;
				}
				else
				{
					const long value = strtol(input, &end, 10);
					valid = preferences != nullptr ? value >= 0 && value < Const_NumWeapons :
						value >= -1 && value <= 2;
					parsed[i] = value;
				}
				if (end == input)
				{
					valid = false;
					break;
				}
				while (cspace(*end))
					++end;
				const char delimiter = i + 1 < expected ? ',' : 0;
				valid = valid && *end == delimiter;
				input = *end == ',' ? end + 1 : end;
			}

			if (!valid)
			{
				AddLogEntry(LOG_ERROR, "%.80s entry in general config is not valid.", pair[0].GetBuffer());
				continue;
			}

			if (skill)
			{
				int tier = 0;
				if (pair[0].Contains("Fair"))
					tier = 1;
				else if (pair[0].Contains("Normal"))
					tier = 2;
				else if (pair[0].Contains("Hard"))
					tier = 3;
				else if (pair[0].Contains("Expert"))
					tier = 4;
				else if (pair[0].Contains("Elite"))
					tier = 5;

				SkillDef& entry = g_skillTab[tier];
				entry.minSurpriseTime = static_cast<float>(parsed[0]);
				entry.maxSurpriseTime = static_cast<float>(parsed[1]);
				entry.minTurnSpeed = static_cast<float>(parsed[2]);
				entry.maxTurnSpeed = static_cast<float>(parsed[3]);
				entry.headshotFrequency = static_cast<int>(parsed[4]);
				entry.heardShootThruProb = static_cast<int>(parsed[5]);
				entry.seenShootThruProb = static_cast<int>(parsed[6]);
				entry.recoilAmount = static_cast<int>(parsed[7]);
				continue;
			}

			for (int i = 0; i < Const_NumWeapons; ++i)
			{
				const int value = static_cast<int>(parsed[i]);
				if (standard)
					g_weaponSelect[i].teamStandard = value;
				else if (assassination)
					g_weaponSelect[i].teamAS = value;
				else
					preferences[i] = value;
			}
		}

		fp.Close();
	}

	// AVATARS INITITALIZATION
	if (OpenConfig("avatars.cfg", "Avatars config file not found. Avatars will not be displayed.", &fp))
	{
		while (fp.GetBuffer(line, 255))
		{
			SKIP_COMMENTS();
			cstrtrim(line);
			g_botManager->m_avatars.Push(line);
		}

		fp.Close();
	}

	// set personality weapon pointers here
	g_weaponPrefs[PERSONALITY_NORMAL] = reinterpret_cast <int*> (&g_normalWeaponPrefs);
	g_weaponPrefs[PERSONALITY_RUSHER] = reinterpret_cast <int*> (&g_rusherWeaponPrefs);
	g_weaponPrefs[PERSONALITY_CAREFUL] = reinterpret_cast <int*> (&g_carefulWeaponPrefs);
}

void CommandHandler_NotMM(void)
{
	// this function is the dedicated server command handler for the new ebot server command we
	// registered at game start. It will be called by the engine each time a server command that
	// starts with "meta" is entered in the server console. It works exactly the same way as
	// ClientCommand() does, using the CmdArgc() and CmdArgv() facilities of the engine. Argv(0)
	// is the server command itself (here "meta") and the next ones are its arguments. Just like
	// the stdio command-line parsing in C when you write "long main (long argc, char **argv)".
	// this function is handler for non-metamod launch of ebot, it's just print error message.

	ServerPrint("You're launched standalone version of ebot. Metamod is not installed or not enabled!");
}

void GameDLLInit(void)
{
	// this function is a one-time call, and appears to be the second function called in the
	// DLL after FuncPointers_t() has been called. Its purpose is to tell the MOD DLL to
	// initialize the game before the engine actually hooks into it with its video frames and
	// clients connecting. Note that it is a different step than the *server* initialization.
	// This one is called once, and only once, when the game process boots up before the first
	// server is enabled. Here is a good place to do our own game session initialization, and
	// to by the engine side the server commands we need to administrate our bots.

	engine->PushRegisteredConVarsToEngine();

	RegisterCommand("ebot_about", ebot_Version_Command);

	RegisterCommand("ebot_add_t", AddBot_TR);
	RegisterCommand("ebot_add_ct", AddBot_CT);
	RegisterCommand("ebot_add", AddBot);

	RegisterCommand("ebot_entity_check", CheckEntityAction);

	// server command(s)
	RegisterCommand("ebot", CommandHandler);
	RegisterCommand("ebot_loadmapwaypoints", LoadMapWaypoints);

	// execute main config
	ServerCommand("exec addons/ebot/ebot.cfg");

	// fake metamod command handler if we not! under mm
	if (!g_isMetamod)
		RegisterCommand("meta", CommandHandler_NotMM);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnGameInit) ();

	DetectCSVersion(); // determine version of currently running cs
}

int Spawn(edict_t* ent)
{
	// this function asks the game DLL to spawn (i.e, give a physical existence in the virtual
	// world, in other words to 'display') the entity pointed to by ent in the game. The
	// Spawn() function is one of the functions any entity is supposed to have in the game DLL,
	// and any MOD is supposed to implement one for each of its entities.

	const char* entityClassname = STRING(ent->v.classname);
	if (cstrcmp(entityClassname, "worldspawn") == 0)
	{
		PRECACHE_SOUND("weapons/xbow_hit1.wav");      // waypoint add
		PRECACHE_SOUND("weapons/mine_activate.wav");  // waypoint delete
		PRECACHE_SOUND("common/wpn_hudoff.wav");      // path add/delete start
		PRECACHE_SOUND("common/wpn_hudon.wav");       // path add/delete done
		PRECACHE_SOUND("common/wpn_moveselect.wav");  // path add/delete cancel
		PRECACHE_SOUND("common/wpn_denyselect.wav");  // path add/delete error

		g_modelIndexLaser = PRECACHE_MODEL("sprites/laserbeam.spr");
		g_modelIndexArrow = PRECACHE_MODEL("sprites/arrow1.spr");
		g_roundEnded = true;

		RoundInit();

		g_mapType = 0; // reset map type as worldspawn is the first entity spawned
		g_worldEdict = ent; // save the world entity for future use
	}
	else if (cstrcmp(entityClassname, "player_weaponstrip") == 0)
	{
		if ((g_gameVersion == CSVER_VERYOLD || g_gameVersion == HALFLIFE) && (STRING(ent->v.target))[0] == '\0')
		{
			ent->v.target = MAKE_STRING("fake");
			ent->v.targetname = MAKE_STRING("fake");
		}
		else
		{
			REMOVE_ENTITY(ent);

			if (g_isMetamod)
				RETURN_META_VALUE(MRES_SUPERCEDE, 0);

			return (*g_functionTable.pfnSpawn) (ent);
		}
	}
	else
	{
		if (g_gameVersion != HALFLIFE)
		{
			if (cstrcmp(entityClassname, "info_player_start") == 0)
			{
				SET_MODEL(ent, "models/player/urban/urban.mdl");
				ent->v.rendermode = kRenderTransAlpha; // set its render mode to transparency
				ent->v.renderamt = 127; // set its transparency amount
				ent->v.effects |= EF_NODRAW;
			}
			else if (cstrcmp(entityClassname, "info_player_deathmatch") == 0)
			{
				SET_MODEL(ent, "models/player/terror/terror.mdl");
				ent->v.rendermode = kRenderTransAlpha; // set its render mode to transparency
				ent->v.renderamt = 127; // set its transparency amount
				ent->v.effects |= EF_NODRAW;
			}
			else if (cstrcmp(entityClassname, "info_vip_start") == 0)
			{
				SET_MODEL(ent, "models/player/vip/vip.mdl");
				ent->v.rendermode = kRenderTransAlpha; // set its render mode to transparency
				ent->v.renderamt = 127; // set its transparency amount
				ent->v.effects |= EF_NODRAW;
			}
			else if (cstrcmp(entityClassname, "func_vip_safetyzone") == 0 ||
				cstrcmp(entityClassname, "info_vip_safetyzone") == 0)
				g_mapType |= MAP_AS; // assassination map
			else if (cstrcmp(entityClassname, "hostage_entity") == 0)
				g_mapType |= MAP_CS; // rescue map
			else if (cstrcmp(entityClassname, "func_bomb_target") == 0 ||
				cstrcmp(entityClassname, "info_bomb_target") == 0)
				g_mapType |= MAP_DE; // defusion map
			else if (cstrcmp(entityClassname, "func_escapezone") == 0)
				g_mapType |= MAP_ES;
			// next maps doesn't have map-specific entities, so determine it by name
			else if (cstrncmp(GetMapName(), "fy_", 3) == 0) // fun map
				g_mapType |= MAP_FY;
			else if (cstrncmp(GetMapName(), "ka_", 3) == 0) // knife arena map
				g_mapType |= MAP_KA;
			else if (cstrncmp(GetMapName(), "awp_", 4) == 0) // awp only map
				g_mapType |= MAP_AWP;
			else if (cstrncmp(GetMapName(), "he_", 4) == 0) // grenade wars
				g_mapType |= MAP_HE;
			else if (cstrncmp(GetMapName(), "ze_", 4) == 0) // zombie escape
				g_mapType |= MAP_ZE;
			else
				g_mapType |= MAP_DE;
		}
		else
		{
			if (cstrcmp(entityClassname, "info_player_start") == 0)
			{
				ent->v.rendermode = kRenderTransAlpha; // set its render mode to transparency
				ent->v.renderamt = 127; // set its transparency amount
				ent->v.effects |= EF_NODRAW;
			}
			else if (cstrcmp(entityClassname, "info_player_deathmatch") == 0)
			{
				ent->v.rendermode = kRenderTransAlpha; // set its render mode to transparency
				ent->v.renderamt = 127; // set its transparency amount
				ent->v.effects |= EF_NODRAW;
			}

			g_mapType |= MAP_DE;
		}
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	const int result = (*g_functionTable.pfnSpawn) (ent); // get result

	if (ent->v.rendermode == kRenderTransTexture)
		ent->v.flags &= ~FL_WORLDBRUSH; // clear the FL_WORLDBRUSH flag out of transparent ents

	return result;
}

void Touch(edict_t* pentTouched, edict_t* pentOther)
{
	// this function is called when two entities' bounding boxes enter in collision. For example,
	// when a player walks upon a gun, the player entity bounding box collides to the gun entity
	// bounding box, and the result is that this function is called. It is used by the game for
	// taking the appropriate action when such an event occurs (in our example, the player who
	// is walking upon the gun will "pick it up"). Entities that "touch" others are usually
	// entities having a velocity, as it is assumed that static entities (entities that don't
	// move) will never touch anything. Hence, in our example, the pentTouched will be the gun
	// (static entity), whereas the pentOther will be the player (as it is the one moving). When
	// the two entities both have velocities, for example two players colliding, this function
	// is called twice, once for each entity moving.

	if (!FNullEnt(pentTouched) && !FNullEnt(pentOther))
	{
		Bot* bot = g_botManager->GetBot(const_cast <edict_t*> (pentOther));
		if (bot != nullptr)
			bot->CheckTouchEntity(pentTouched);
	}

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnTouch) (pentTouched, pentOther);
}

int ClientConnect(edict_t* ent, const char* name, const char* addr, char rejectReason[128])
{
	// this function is called in order to tell the MOD DLL that a client attempts to connect the
	// game. The entity pointer of this client is ent, the name under which he connects is
	// pointed to by the pszName pointer, and its IP address string is pointed by the pszAddress
	// one. Note that this does not mean this client will actually join the game ; he could as
	// well be refused connection by the server later, because of latency timeout, unavailable
	// game resources, or whatever reason. In which case the reason why the game DLL (read well,
	// the game DLL, *NOT* the engine) refuses this player to connect will be printed in the
	// rejectReason string in all letters. Understand that a client connecting process is done
	// in three steps. First, the client requests a connection from the server. This is engine
	// internals. When there are already too many players, the engine will refuse this client to
	// connect, and the game DLL won't even notice. Second, if the engine sees no problem, the
	// game DLL is asked. This is where we are. Once the game DLL acknowledges the connection,
	// the client downloads the resources it needs and synchronizes its local engine with the one
	// of the server. And then, the third step, which comes *AFTER* ClientConnect (), is when the
	// client officially enters the game, through the ClientPutInServer () function, later below.
	// Here we hook this function in order to keep track of the listen server client entity,
	// because a listen server client always connects with a "loopback" address string. Also we
	// tell the bot manager to check the bot population, in order to always have one free slot on
	// the server for incoming clients.

   // callbacks->OnClientConnect (ent, name, addr);

	// check if this client is the listen server client
	if (!IsNullString(addr) && cstrcmp(addr, "loopback") == 0)
		g_hostEntity = ent; // save the edict of the listen server client...

	LoadEntityData();

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	return (*g_functionTable.pfnClientConnect) (ent, name, addr, rejectReason);
}

void ClientDisconnect(edict_t* ent)
{
	// this function is called whenever a client is VOLUNTARILY disconnected from the server,
	// either because the client dropped the connection, or because the server dropped him from
	// the game (latency timeout). The effect is the freeing of a client slot on the server. Note
	// that clients and bots disconnected because of a level change NOT NECESSARILY call this
	// function, because in case of a level change, it's a server shutdown, and not a normal
	// disconnection. I find that completely stupid, but that's it. Anyway it's time to update
	// the bots and players counts, and in case the client disconnecting is a bot, to back its
	// brain(s) up to disk. We also try to notice when a listenserver client disconnects, so as
	// to reset his entity pointer for safety. There are still a few server frames to go once a
	// listen server client disconnects, and we don't want to send him any sort of message then.

	const int i = ent != nullptr ? ENTINDEX(ent) - 1 : -1;
	if (i >= 0 && i < ARRAYSIZE_HLSDK(g_clients))
	{
		g_waypoint->CancelEditDraft(ent);
		g_clients[i] = Clients{};
		g_clients[i].index = g_clients[i].wpIndex = g_clients[i].wpIndex2 = -1;
		g_clients[i].team = TEAM_COUNT;
		g_radioSelect[i] = 0;
	}
	if (ent == g_hostEntity)
		g_hostEntity = nullptr;

	// check if its a bot
	if (g_botManager->GetIndex(ent) == i && i >= 0)
		g_botManager->Free(i);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnClientDisconnect) (ent);
}

bool HasEBotAdminAccess(edict_t* ent)
{
	if (!IsValidPlayer(ent) || (ent->v.flags & FL_FAKECLIENT))
		return false;
	if (ent == g_hostEntity)
		return true;

	const char* key = ebot_password_key.GetString();
	const char* password = ebot_password.GetString();
	if (IsNullString(key) || IsNullString(password) || cstrcmp(password, "ebot") == 0)
		return false;

	char* info = GET_INFOKEYBUFFER(ent);
	if (info == nullptr)
		return false;

	const char* supplied = INFOKEY_VALUE(info, const_cast<char*>(key));
	return !IsNullString(supplied) && cstrcmp(password, supplied) == 0;
}

static constexpr int WaypointMenuBack = 1 << 9;

static void DisplayWaypointMenu(edict_t* ent, Clients& client, WaypointMenuScreen screen,
	const String& text, int slots, int page = -1)
{
	snprintf(client.waypointMenuText, sizeof(client.waypointMenuText), "%s", text.GetBuffer());
	client.waypointMenu = MenuText{slots, client.waypointMenuText};
	client.waypointMenuScreen = screen;
	client.waypointMenuPage = page;
	client.waypointMenuRevision = g_waypoint->GetActiveGraphRevision();
	DisplayMenuToClient(ent, &client.waypointMenu);
}

static void ShowWaypointMenu(edict_t* ent, Clients& client)
{
	int slots = WaypointMenuBack | 0x1fb;
	String text = FormatBuffer("\\yWaypoint Menu\\w\v\v"
		"1. Teleport to Waypoint\v"
		"2. After action: %s\v",
		client.keepWaypointMenuOpen ? "Keep menu open" : "Close menu");
	if (!IsDedicatedServer() && ent == g_hostEntity)
	{
		slots |= 1 << 2;
		text += "3. Edit Waypoints\v";
	}
	text += "4. Inspect Waypoints\v5. Waypoint Draft\v6. Route Recorder\v7. Waypoint Fill\v"
		"8. Waypoint Optimizer\v9. Route Preview\v\v0. Back";
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::Main, text, slots);
}

static void ShowWaypointRouteMenu(edict_t* ent, Clients& client)
{
	const auto draft = g_waypoint->GetDraftStatus(ent);
	const auto route = g_waypoint->GetRouteStatus(ent);
	int slots = WaypointMenuBack;
	String text = "\\yRoute Recorder\\w\v";
	if (draft.exists && !draft.owned)
		text += "Another admin owns the draft.\v\v";
	else
	{
		switch (route.state)
		{
		case WaypointRouteState::Idle:
			text += "Ready to record a route.\v\v";
			slots |= 1;
			break;
		case WaypointRouteState::Recording:
			text += FormatBuffer("Recording (%d samples)\v\v", route.samples);
			slots |= (1 << 1) | (1 << 3) | (1 << 6);
			break;
		case WaypointRouteState::Paused:
			text += FormatBuffer("Paused (%d samples)\v\v", route.samples);
			slots |= (1 << 3) | (1 << 6);
			if (route.canResume)
				slots |= 1 << 2;
			break;
		case WaypointRouteState::Ready:
			text += FormatBuffer("Finished (%d samples)\v\v", route.samples);
			slots |= (1 << 4) | (1 << 6);
			if (route.planned)
				slots |= 1 << 5;
			if (route.canRetryTraversal)
				slots |= 1 << 7;
			break;
		}
	}
	for (int i = 0; i < ARRAYSIZE_HLSDK(waypointRouteActions); ++i)
	{
		if (slots & (1 << i))
			text += FormatBuffer("%d. %s\v", i + 1, waypointRouteActions[i].label);
	}
	text += "\v0. Back";
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::RouteRecorder, text, slots);
}

static void ShowWaypointFillMenu(edict_t* ent, Clients& client)
{
	const auto draft = g_waypoint->GetDraftStatus(ent);
	const auto fill = g_waypoint->GetFillStatus(ent);
	int slots = WaypointMenuBack;
	String text = "\\yWaypoint Fill\\w\v";
	if (draft.exists && !draft.owned)
		text += "Another admin owns the draft.\v\v";
	else
	{
		text += FormatBuffer("Corners marked: %d/2\v", fill.marks);
		text += fill.building ? "Building preview...\v\v" : "\v";
		slots |= 1;
		if (fill.marks > 0)
			slots |= 1 << 4;
		if (fill.marks == 2 && !fill.building)
			slots |= 1 << 1;
		if (fill.preview)
			slots |= 1 << 2;
		if (fill.hasEdits)
			slots |= 1 << 3;
	}
	for (int i = 0; i < ARRAYSIZE_HLSDK(waypointFillActions); ++i)
	{
		if (slots & (1 << i))
			text += FormatBuffer("%d. %s\v", i + 1, waypointFillActions[i].label);
	}
	text += "\v0. Back";
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::WaypointFill, text, slots);
}

static void RunWaypointFillAction(edict_t* ent, WaypointFillAction action)
{
	const bool success = g_waypoint->PerformFillAction(ent, action);
	const int index = IsValidPlayer(ent) ? ENTINDEX(ent) - 1 : -1;
	if (index < 0 || index >= ARRAYSIZE_HLSDK(g_clients))
		return;
	Clients& client = g_clients[index];
	if (client.menu != &client.waypointMenu || client.waypointMenuScreen != WaypointMenuScreen::WaypointFill)
		return;
	if (!success || client.keepWaypointMenuOpen || action == WaypointFillAction::Mark || action == WaypointFillAction::Seed)
		ShowWaypointFillMenu(ent, client);
	else
		DisplayMenuToClient(ent, nullptr);
}

static void RunWaypointRouteAction(edict_t* ent, WaypointRouteAction action)
{
	const bool success = g_waypoint->PerformRouteAction(ent, action);
	const int index = IsValidPlayer(ent) ? ENTINDEX(ent) - 1 : -1;
	if (index < 0 || index >= ARRAYSIZE_HLSDK(g_clients))
		return;
	Clients& client = g_clients[index];
	if (client.menu != &client.waypointMenu || client.waypointMenuScreen != WaypointMenuScreen::RouteRecorder)
		return;
	if (!success || client.keepWaypointMenuOpen || action == WaypointRouteAction::Finish)
		ShowWaypointRouteMenu(ent, client);
	else
		DisplayMenuToClient(ent, nullptr);
}

static void ShowWaypointDraftMenu(edict_t* ent, Clients& client, WaypointMenuScreen screen = WaypointMenuScreen::Draft)
{
	const auto draft = g_waypoint->GetDraftStatus(ent);
	int slots = WaypointMenuBack;
	String text = draft.owned && screen == WaypointMenuScreen::DraftArea ?
		"\\yWaypoint Area Selection\\w\v" : "\\yWaypoint Draft\\w\v";
	if (!draft.owned)
	{
		screen = WaypointMenuScreen::Draft;
		text += draft.exists ? "Another admin owns the draft.\v\v" : "No draft.\v\v";
		if (!draft.exists)
			slots |= 1;
	}
	else
	{
		text += FormatBuffer("New waypoints: %d\v", draft.placements);
		text += draft.marked >= 0 ? FormatBuffer("Marked: #%d\v\v", draft.marked) : "No marked waypoint.\v\v";
		if (screen == WaypointMenuScreen::DraftLinks)
		{
			slots |= 1 << 8;
			if (draft.marked >= 0)
				slots |= 0xff;
		}
		else if (screen == WaypointMenuScreen::DraftReview)
			slots |= 0x03;
		else if (screen == WaypointMenuScreen::DraftTools)
		{
			text += FormatBuffer("Selected waypoints: %d\v\v", draft.selected);
			slots |= 1 | (1 << 6);
			if (draft.selected > 0)
				slots |= (1 << 1) | (1 << 4) | (1 << 5);
			if (draft.marked >= 0)
				slots |= (1 << 2) | (1 << 3);
		}
		else if (screen == WaypointMenuScreen::DraftArea)
		{
			text += FormatBuffer("Corners: %d/2   Selected: %d\v\v", draft.areaMarks, draft.selected);
			slots |= 1;
			if (draft.areaMarks > 0)
				slots |= 1 << 4;
			if (draft.areaMarks == 2)
				slots |= 0x02e;
		}
		else if (screen == WaypointMenuScreen::DraftRoutes)
		{
			text += draft.routeEnd >= 0 ? FormatBuffer("Route end: #%d\v\v", draft.routeEnd) : "No marked route end.\v\v";
			slots |= draft.marked >= 0 ? 0x07 : 0x03;
		}
		else
		{
			slots |= (1 << 1) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 8);
			if (draft.canUndo)
				slots |= 1 << 2;
			if (draft.canRedo)
				slots |= 1 << 3;
			if (draft.placements > 0)
				slots |= 1 << 4;
		}
	}

	for (const auto& item : waypointDraftActions)
	{
		if (item.screen == screen && item.key > 0 && (slots & (1 << (item.key - 1))))
			text += FormatBuffer("%d. %s\v", item.key, item.label);
	}
	if (draft.owned && screen == WaypointMenuScreen::Draft)
		text += "8. Edit marked waypoint and links\v9. Review and apply\v";
	else if (draft.owned && screen == WaypointMenuScreen::DraftLinks)
	{
		if (draft.marked >= 0)
			text += "8. Waypoint flags\v";
		text += "9. Selection, snap, and bridge\v";
	}
	else if (draft.owned && screen == WaypointMenuScreen::DraftTools)
	{
		if (draft.selected > 0)
			text += "5. Set flags on selection\v6. Clear flags on selection\v";
		text += "7. Area selection\v";
	}
	else if (screen == WaypointMenuScreen::DraftArea && draft.areaMarks == 2)
		text += "6. Preview first corner's floor\v";
	text += "\v0. Back";
	DisplayWaypointMenu(ent, client, screen, text, slots);
}

static void ShowWaypointDraftFlagsMenu(edict_t* ent, Clients& client, int page, WaypointMenuScreen screen);

static bool IsDraftFlagScreen(WaypointMenuScreen screen)
{
	return screen == WaypointMenuScreen::DraftFlags || screen == WaypointMenuScreen::DraftSetFlags ||
		screen == WaypointMenuScreen::DraftClearFlags;
}

static void RunWaypointDraftAction(edict_t* ent, WaypointDraftAction action, const char* target)
{
	const bool success = g_waypoint->PerformDraftAction(ent, action, target);
	const int index = IsValidPlayer(ent) ? ENTINDEX(ent) - 1 : -1;
	if (index < 0 || index >= ARRAYSIZE_HLSDK(g_clients))
		return;

	Clients& client = g_clients[index];
	const auto screen = client.waypointMenuScreen;
	if (client.menu != &client.waypointMenu || (screen != WaypointMenuScreen::Draft &&
		screen != WaypointMenuScreen::DraftLinks && screen != WaypointMenuScreen::DraftReview &&
		screen != WaypointMenuScreen::DraftTools && screen != WaypointMenuScreen::DraftRoutes &&
		screen != WaypointMenuScreen::DraftArea && !IsDraftFlagScreen(screen)))
		return;

	if (!success || client.keepWaypointMenuOpen || action == WaypointDraftAction::Start ||
		action == WaypointDraftAction::Mark || action == WaypointDraftAction::Validate ||
		action == WaypointDraftAction::Select || action == WaypointDraftAction::MarkRouteEnd ||
		action == WaypointDraftAction::PreviewRoutes || action == WaypointDraftAction::MarkAreaCorner ||
		action == WaypointDraftAction::PreviewArea || action == WaypointDraftAction::ResetArea)
	{
		if (IsDraftFlagScreen(screen))
			ShowWaypointDraftFlagsMenu(ent, client, client.waypointMenuPage, screen);
		else
			ShowWaypointDraftMenu(ent, client, screen);
	}
	else
		DisplayMenuToClient(ent, nullptr);
}

static void ShowDiagnostics(edict_t* ent, Clients& client)
{
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::Diagnostics,
		"\\yNavigation diagnostics\\w\v1. Test marked route link\v2. Team routes and camps\v3. Dangerous jumps\v"
		"4. Traffic heatmap\v5. Failed links\v6. Toggle spectator overlay\v7. Bot statistics\v8. Firing debugger\v\v0. Back",
		WaypointMenuBack | 0x0ff);
}

static void ShowWaypointInspection(edict_t* ent, Clients& client)
{
	const String text = FormatBuffer("\\yWaypoint Inspection\\w\v"
		"Active waypoints: %d\v\v"
		"1. Graph status (console)\v"
		"2. Flag counts (console)\v"
		"3. Browse by flag\v"
		"4. Nearest waypoint\v5. Navigation diagnostics\v\v0. Back", g_numWaypoints);
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::Inspection, text, WaypointMenuBack | 0x01f);
}

static void AddWaypointPageControls(String& text, int& slots, int page, int lastPage)
{
	if (page > 0)
	{
		slots |= 1 << 7;
		text += "8. Previous page\v";
	}
	if (page < lastPage)
	{
		slots |= 1 << 8;
		text += "9. Next page\v";
	}
	text += "\v0. Back";
}

static void ShowWaypointOptimizationMenu(edict_t* ent, Clients& client, int page = 0)
{
	const auto draft = g_waypoint->GetDraftStatus(ent);
	const auto status = g_waypoint->GetOptimizationStatus(ent);
	const int lastPage = cmax(0, (status.changes - 1) / WaypointOptimizationPageSize);
	page = cclamp(page, 0, lastPage);
	int slots = WaypointMenuBack | (1 << 5);
	String text = "\\yWaypoint Optimizer\\w\v\v";
	if (draft.exists && !draft.owned)
		text += "Another admin owns the draft.\v";
	else if (status.building)
		text += "Building pruning preview...\v";
	else
	{
		slots |= 1 | (1 << 4);
		if (draft.selected > 0)
			slots |= 1 << 6;
	}
	if (status.selectedOnly)
		text += "Scope: Selection when preview started\v";
	if (status.preview)
	{
		text += FormatBuffer("%d findings, %d removals\vMax detour +%.1f units  Page %d/%d\v", status.changes,
			status.removals, status.maxDetour, page + 1, lastPage + 1);
		const int start = page * WaypointOptimizationPageSize;
		for (int i = start; i < cmin(start + WaypointOptimizationPageSize, status.changes); ++i)
		{
			WaypointOptimizationChange change{};
			if (!g_waypoint->GetOptimizationChange(ent, i, change))
				continue;
			switch (change.kind)
			{
			case WaypointOptimizationChangeKind::Remove:
				text += FormatBuffer("#%d -> keep #%d (+%.1f)\v", change.index, change.target, change.value);
				break;
			case WaypointOptimizationChangeKind::Radius:
				text += FormatBuffer("#%d radius %d -> %.0f\v", change.index, change.target, change.value);
				break;
			case WaypointOptimizationChangeKind::BlockedLink:
				text += FormatBuffer("Check link #%d -> #%d\v", change.index, change.target);
				break;
			case WaypointOptimizationChangeKind::MissingReverse:
				text += FormatBuffer("Reverse missing #%d -> #%d\v", change.index, change.target);
				break;
			}
		}
		slots |= 1 << 1;
		if (status.hasEdits)
			slots |= 1 << 2;
	}
	if (status.building || status.preview)
		slots |= 1 << 3;
	for (int i = 0; i < ARRAYSIZE_HLSDK(waypointOptimizationActions); ++i)
	{
		if (slots & (1 << i))
			text += FormatBuffer("%d. %s\v", i + 1, waypointOptimizationActions[i].label);
	}
	if (slots & (1 << 4))
		text += "5. Choose optimizer pass\v";
	text += FormatBuffer("6. Adaptive analyzer spacing [%s]\v", ebot_analyze_optimize_spacing.GetBool() ? "on" : "off");
	if (slots & (1 << 6))
		text += "7. Optimize selected waypoints\v";
	AddWaypointPageControls(text, slots, page, lastPage);
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::WaypointOptimizer, text, slots, page);
}

static void ShowWaypointOptimizerPasses(edict_t* ent, Clients& client, bool selectedOnly)
{
	String text = selectedOnly ? "\\yOptimize Selected Waypoints\\w\v\v" : "\\yOptimizer Passes\\w\v\v";
	text +=
		"1. Open ground\v2. Straight corridors\v3. Near-duplicate waypoints\v"
		"4. Clearance-based radius\v5. Walking link review\v6. Run all draft passes\v\v0. Back";
	DisplayWaypointMenu(ent, client, selectedOnly ? WaypointMenuScreen::OptimizerSelectedPasses :
		WaypointMenuScreen::OptimizerPasses, text, WaypointMenuBack | 0x03f);
}

static void RunWaypointOptimizationAction(edict_t* ent, WaypointOptimizationAction action, const char* page)
{
	const bool success = g_waypoint->PerformOptimizationAction(ent, action, page);
	const int index = FNullEnt(ent) ? -1 : ENTINDEX(ent) - 1;
	if (index < 0 || index >= ARRAYSIZE_HLSDK(g_clients))
		return;
	Clients& client = g_clients[index];
	if (client.menu != &client.waypointMenu || client.waypointMenuScreen != WaypointMenuScreen::WaypointOptimizer)
		return;
	const bool buildsPreview = action == WaypointOptimizationAction::Preview || action == WaypointOptimizationAction::PreviewSelected;
	if (!success || client.keepWaypointMenuOpen || buildsPreview ||
		action == WaypointOptimizationAction::Show || action == WaypointOptimizationAction::Spacing)
		ShowWaypointOptimizationMenu(ent, client, buildsPreview ? 0 : client.waypointMenuPage);
	else
		DisplayMenuToClient(ent, nullptr);
}

static int GetDraftFlagFilters(int* filters)
{
	int count = 0;
	for (int filter = 2; filter < g_waypoint->GetFlagFilterCount(); ++filter)
		if (g_waypoint->IsDraftFlagEditable(filter))
			filters[count++] = filter;
	return count;
}

static void ShowWaypointDraftFlagsMenu(edict_t* ent, Clients& client, int page, WaypointMenuScreen screen)
{
	const auto draft = g_waypoint->GetDraftStatus(ent);
	const bool single = screen == WaypointMenuScreen::DraftFlags;
	if (!draft.owned || (single ? draft.marked < 0 : draft.selected == 0))
	{
		ShowWaypointDraftMenu(ent, client, single ? WaypointMenuScreen::DraftLinks : WaypointMenuScreen::DraftTools);
		return;
	}

	int filters[32]; // One filter per flag bit.
	const int count = GetDraftFlagFilters(filters);
	const int lastPage = (count - 1) / WaypointMenuPageSize;
	page = cmin(cmax(0, page), lastPage);
	const int start = page * WaypointMenuPageSize;
	int slots = WaypointMenuBack;
	String text = single ? FormatBuffer("\\yEdit Flags for #%d\\w\v", draft.marked) :
		FormatBuffer("\\y%s Flags on %d Waypoints\\w\v", screen == WaypointMenuScreen::DraftSetFlags ? "Set" : "Clear", draft.selected);
	text += FormatBuffer("Page %d/%d\v\v", page + 1, lastPage + 1);
	for (int row = 0; row < WaypointMenuPageSize && start + row < count; ++row)
	{
		const int filter = filters[start + row];
		slots |= 1 << row;
		if (single)
			text += FormatBuffer("%d. %s [%s]\v", row + 1, g_waypoint->GetFlagFilterName(filter),
				g_waypoint->MatchesFlagFilter(draft.markedFlags, filter) ? "on" : "off");
		else
			text += FormatBuffer("%d. %s\v", row + 1, g_waypoint->GetFlagFilterName(filter));
	}
	AddWaypointPageControls(text, slots, page, lastPage);
	DisplayWaypointMenu(ent, client, screen, text, slots, page);
}

static void ShowWaypointFlagMenu(edict_t* ent, Clients& client, int page)
{
	const int filterCount = g_waypoint->GetFlagFilterCount();
	const int lastPage = (filterCount - 1) / WaypointMenuPageSize;
	page = cmin(cmax(0, page), lastPage);
	const int first = page * WaypointMenuPageSize;
	const int rows = cmin(WaypointMenuPageSize, filterCount - first);
	int counts[WaypointMenuPageSize]{};
	for (int index = 0; index < g_numWaypoints; ++index)
	{
		const Path* path = g_waypoint->GetActivePath(index);
		if (path == nullptr)
			continue;
		for (int row = 0; row < rows; ++row)
		{
			if (g_waypoint->MatchesFlagFilter(path->flags, first + row))
				++counts[row];
		}
	}

	int slots = WaypointMenuBack;
	String text = FormatBuffer("\\yBrowse by Flag\\w\vPage %d/%d\v\v", page + 1, lastPage + 1);
	for (int row = 0; row < rows; ++row)
	{
		slots |= 1 << row;
		text += FormatBuffer("%d. %s (%d)\v", row + 1, g_waypoint->GetFlagFilterName(first + row), counts[row]);
	}
	AddWaypointPageControls(text, slots, page, lastPage);
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::Flags, text, slots, page);
}

static void ShowWaypointList(edict_t* ent, Clients& client, WaypointMenuScreen screen, int page)
{
	const bool teleport = screen == WaypointMenuScreen::Teleport;
	const int filter = teleport ? 0 : client.waypointMenuFlag;
	int matches = 0;
	for (int index = 0; index < g_numWaypoints; ++index)
	{
		const Path* path = g_waypoint->GetActivePath(index);
		if (path != nullptr && g_waypoint->MatchesFlagFilter(path->flags, filter))
			++matches;
	}

	const int lastPage = cmax(0, (matches - 1) / WaypointMenuPageSize);
	page = cmin(cmax(0, page), lastPage);
	int slots = WaypointMenuBack;
	const char* title = teleport ? "Teleport to Waypoint" : "Inspect Waypoints";
	String text = FormatBuffer("\\y%s\\w\v%s: %d  Page %d/%d\v\v",
		title, g_waypoint->GetFlagFilterName(filter), matches, page + 1, lastPage + 1);
	int skip = page * WaypointMenuPageSize;
	int row = 0;
	for (int index = 0; index < g_numWaypoints && row < WaypointMenuPageSize; ++index)
	{
		const Path* path = g_waypoint->GetActivePath(index);
		if (path == nullptr || !g_waypoint->MatchesFlagFilter(path->flags, filter))
			continue;
		if (skip > 0)
		{
			--skip;
			continue;
		}
		slots |= 1 << row;
		client.waypointMenuResults[row] = index;
		text += FormatBuffer("%d. #%d (%.5g %.5g %.5g)\v", row + 1, index,
			path->origin.x, path->origin.y, path->origin.z);
		++row;
	}
	if (row == 0)
		text += "No matching waypoints.\v";
	AddWaypointPageControls(text, slots, page, lastPage);
	DisplayWaypointMenu(ent, client, screen, text, slots, page);
}

static void ShowWaypointDetails(edict_t* ent, Clients& client, int index)
{
	const Path* path = g_waypoint->GetActivePath(index);
	if (path == nullptr)
	{
		ClientPrint(ent, print_withtag, "No active waypoint is available.");
		DisplayMenuToClient(ent, &client.waypointMenu);
		return;
	}

	char flags[320];
	g_waypoint->FormatFlags(path->flags, flags, sizeof(flags));
	String links;
	for (const int destination : path->index)
	{
		if (g_waypoint->GetActivePath(destination) != nullptr)
			links += FormatBuffer(" #%d", destination);
	}

	String text = FormatBuffer("\\yWaypoint #%d\\w\v"
		"Origin: %.5g %.5g %.5g\v"
		"Flags: %s\v"
		"Outgoing links:%s\v\v"
		"1. Show direction\v2. Teleport here\v\v0. Back",
		index, path->origin.x, path->origin.y, path->origin.z,
		flags, links.IsEmpty() ? " none" : links.GetBuffer());
	client.inspectedWaypoint = index;
	DisplayWaypointMenu(ent, client, WaypointMenuScreen::Details, text,
		WaypointMenuBack | 0x003, client.waypointMenuPage);
}

static void BackFromWaypointDetails(edict_t* ent, Clients& client)
{
	if (client.waypointDetailsBack == WaypointMenuScreen::Results)
		ShowWaypointList(ent, client, WaypointMenuScreen::Results, client.waypointMenuPage);
	else
		ShowWaypointInspection(ent, client);
}

static void SelectWaypointMenu(edict_t* ent, Clients& client, const char* input)
{
	char* end = nullptr;
	const long selection = strtol(input, &end, 10);
	if (end == input || *end != '\0' || selection < 1 || selection > 10 ||
		!(client.waypointMenu.validSlots & (1 << (selection - 1))))
		return;

	const auto screen = client.waypointMenuScreen;
	const int page = client.waypointMenuPage;
	switch (screen)
	{
	case WaypointMenuScreen::Main:
		switch (selection)
		{
		case 1: ShowWaypointList(ent, client, WaypointMenuScreen::Teleport, 0); break;
		case 2:
			client.keepWaypointMenuOpen = !client.keepWaypointMenuOpen;
			ShowWaypointMenu(ent, client);
			break;
		case 3:
			if (!IsDedicatedServer() && ent == g_hostEntity)
				DisplayMenuToClient(ent, &g_menus[g_sgdWaypoint ? 21 : 9]);
			break;
		case 4: ShowWaypointInspection(ent, client); break;
		case 5: ShowWaypointDraftMenu(ent, client); break;
		case 6: ShowWaypointRouteMenu(ent, client); break;
		case 7: ShowWaypointFillMenu(ent, client); break;
		case 8: ShowWaypointOptimizationMenu(ent, client); break;
		case 9: ShowWaypointDraftMenu(ent, client, WaypointMenuScreen::DraftRoutes); break;
		case 10: DisplayMenuToClient(ent, &g_menus[1]); break;
		}
		return;

	case WaypointMenuScreen::RouteRecorder:
		if (selection == 10)
			ShowWaypointMenu(ent, client);
		else if (selection <= ARRAYSIZE_HLSDK(waypointRouteActions))
			RunWaypointRouteAction(ent, waypointRouteActions[selection - 1].action);
		return;

	case WaypointMenuScreen::WaypointFill:
		if (selection == 10)
			ShowWaypointMenu(ent, client);
		else if (selection <= ARRAYSIZE_HLSDK(waypointFillActions))
			RunWaypointFillAction(ent, waypointFillActions[selection - 1].action);
		return;

	case WaypointMenuScreen::WaypointOptimizer:
		if (selection == 10)
			ShowWaypointMenu(ent, client);
		else if (selection == 8 || selection == 9)
			ShowWaypointOptimizationMenu(ent, client, page + (selection == 8 ? -1 : 1));
		else if (selection == 5 || selection == 7)
			ShowWaypointOptimizerPasses(ent, client, selection == 7);
		else if (selection == 6)
			RunWaypointOptimizationAction(ent, WaypointOptimizationAction::Spacing);
		else if (selection <= ARRAYSIZE_HLSDK(waypointOptimizationActions))
		{
			char pageArgument[16];
			snprintf(pageArgument, sizeof(pageArgument), "%d", page + 1);
			const auto action = waypointOptimizationActions[selection - 1].action;
			RunWaypointOptimizationAction(ent, action, action == WaypointOptimizationAction::Show ? pageArgument : nullptr);
		}
		return;

	case WaypointMenuScreen::OptimizerPasses:
	case WaypointMenuScreen::OptimizerSelectedPasses:
		if (selection != 10)
		{
			const auto pass = static_cast<WaypointOptimizationPass>(selection - 1);
			const auto action = screen == WaypointMenuScreen::OptimizerSelectedPasses ?
				WaypointOptimizationAction::PreviewSelected : WaypointOptimizationAction::Preview;
			g_waypoint->PerformOptimizationAction(ent, action, Waypoint::GetOptimizationPassName(pass));
		}
		ShowWaypointOptimizationMenu(ent, client);
		return;

	case WaypointMenuScreen::Diagnostics:
	{
		const char* actions[] = {"test", "teams", "jumps", "heat", "failures", "watch", "stats", "fire"};
		if (selection == 10)
			ShowWaypointInspection(ent, client);
		else if (selection >= 1 && selection <= ARRAYSIZE_HLSDK(actions))
		{
			NavigationCommand(ent, actions[selection - 1]);
			DisplayMenuToClient(ent, client.keepWaypointMenuOpen ? &client.waypointMenu : nullptr);
		}
		return;
	}
	case WaypointMenuScreen::Inspection:
		switch (selection)
		{
		case 5: ShowDiagnostics(ent, client); break;
		case 1:
			g_waypoint->PrintStatus(ent);
			DisplayMenuToClient(ent, client.keepWaypointMenuOpen ? &client.waypointMenu : nullptr);
			break;
		case 2:
			g_waypoint->PrintFlagCounts(ent);
			DisplayMenuToClient(ent, client.keepWaypointMenuOpen ? &client.waypointMenu : nullptr);
			break;
		case 3: ShowWaypointFlagMenu(ent, client, 0); break;
		case 4:
			client.waypointDetailsBack = WaypointMenuScreen::Inspection;
			ShowWaypointDetails(ent, client, g_waypoint->FindNearestInCircle(GetEntityOrigin(ent)));
			break;
		case 10: ShowWaypointMenu(ent, client); break;
		}
		return;

	case WaypointMenuScreen::Draft:
	case WaypointMenuScreen::DraftLinks:
	case WaypointMenuScreen::DraftReview:
	case WaypointMenuScreen::DraftTools:
	case WaypointMenuScreen::DraftRoutes:
	case WaypointMenuScreen::DraftArea:
		if (selection == 10)
		{
			if (screen == WaypointMenuScreen::Draft || screen == WaypointMenuScreen::DraftRoutes)
				ShowWaypointMenu(ent, client);
			else if (screen == WaypointMenuScreen::DraftTools)
				ShowWaypointDraftMenu(ent, client, WaypointMenuScreen::DraftLinks);
			else if (screen == WaypointMenuScreen::DraftArea)
				ShowWaypointDraftMenu(ent, client, WaypointMenuScreen::DraftTools);
			else
				ShowWaypointDraftMenu(ent, client);
		}
		else if (screen == WaypointMenuScreen::Draft && (selection == 8 || selection == 9))
			ShowWaypointDraftMenu(ent, client, selection == 8 ? WaypointMenuScreen::DraftLinks : WaypointMenuScreen::DraftReview);
		else if (screen == WaypointMenuScreen::DraftLinks && selection == 8)
			ShowWaypointDraftFlagsMenu(ent, client, 0, WaypointMenuScreen::DraftFlags);
		else if (screen == WaypointMenuScreen::DraftLinks && selection == 9)
			ShowWaypointDraftMenu(ent, client, WaypointMenuScreen::DraftTools);
		else if (screen == WaypointMenuScreen::DraftTools && (selection == 5 || selection == 6))
			ShowWaypointDraftFlagsMenu(ent, client, 0,
				selection == 5 ? WaypointMenuScreen::DraftSetFlags : WaypointMenuScreen::DraftClearFlags);
		else if (screen == WaypointMenuScreen::DraftTools && selection == 7)
			ShowWaypointDraftMenu(ent, client, WaypointMenuScreen::DraftArea);
		else if (screen == WaypointMenuScreen::DraftArea && selection == 6)
			RunWaypointDraftAction(ent, WaypointDraftAction::PreviewArea, "floor");
		else
		{
			for (const auto& item : waypointDraftActions)
				if (item.screen == screen && item.key == selection)
					RunWaypointDraftAction(ent, item.action);
		}
		return;

	case WaypointMenuScreen::DraftFlags:
	case WaypointMenuScreen::DraftSetFlags:
	case WaypointMenuScreen::DraftClearFlags:
		if (selection == 10)
			ShowWaypointDraftMenu(ent, client, screen == WaypointMenuScreen::DraftFlags ?
				WaypointMenuScreen::DraftLinks : WaypointMenuScreen::DraftTools);
		else if (selection == 8 || selection == 9)
			ShowWaypointDraftFlagsMenu(ent, client, page + (selection == 9 ? 1 : -1), screen);
		else
		{
			int filters[32];
			const int count = GetDraftFlagFilters(filters);
			const int row = page * WaypointMenuPageSize + static_cast<int>(selection) - 1;
			if (row >= 0 && row < count)
			{
				const auto action = screen == WaypointMenuScreen::DraftFlags ? WaypointDraftAction::ToggleFlag :
					screen == WaypointMenuScreen::DraftSetFlags ? WaypointDraftAction::SetSelectedFlag : WaypointDraftAction::ClearSelectedFlag;
				RunWaypointDraftAction(ent, action, g_waypoint->GetFlagFilterName(filters[row]));
			}
		}
		return;

	case WaypointMenuScreen::Flags:
		if (selection == 10)
			ShowWaypointInspection(ent, client);
		else if (selection == 8 || selection == 9)
			ShowWaypointFlagMenu(ent, client, page + (selection == 9 ? 1 : -1));
		else
		{
			client.waypointMenuFlag = page * WaypointMenuPageSize + static_cast<int>(selection) - 1;
			ShowWaypointList(ent, client, WaypointMenuScreen::Results, 0);
		}
		return;

	case WaypointMenuScreen::Details:
		if (selection == 10)
		{
			BackFromWaypointDetails(ent, client);
			return;
		}
		if (client.waypointMenuRevision != g_waypoint->GetActiveGraphRevision())
		{
			ClientPrint(ent, print_withtag, "Waypoints changed. Choose a waypoint again.");
			BackFromWaypointDetails(ent, client);
			return;
		}
		if (selection == 1)
			g_waypoint->ShowDirectionToWaypoint(ent, client.inspectedWaypoint);
		else
			g_waypoint->TeleportToWaypoint(ent, client.inspectedWaypoint);
		DisplayMenuToClient(ent, client.keepWaypointMenuOpen ? &client.waypointMenu : nullptr);
		return;

	case WaypointMenuScreen::Teleport:
	case WaypointMenuScreen::Results:
		break;
	}

	if (selection == 10)
	{
		if (screen == WaypointMenuScreen::Teleport)
			ShowWaypointMenu(ent, client);
		else
			ShowWaypointFlagMenu(ent, client, client.waypointMenuFlag / WaypointMenuPageSize);
		return;
	}
	if (selection == 8 || selection == 9)
	{
		ShowWaypointList(ent, client, screen, page + (selection == 9 ? 1 : -1));
		return;
	}
	if (client.waypointMenuRevision != g_waypoint->GetActiveGraphRevision())
	{
		ClientPrint(ent, print_withtag, "Waypoints changed. Choose a waypoint again.");
		ShowWaypointList(ent, client, screen, page);
		return;
	}

	const int index = client.waypointMenuResults[selection - 1];
	if (screen == WaypointMenuScreen::Teleport)
	{
		g_waypoint->TeleportToWaypoint(ent, index);
		DisplayMenuToClient(ent, client.keepWaypointMenuOpen ? &client.waypointMenu : nullptr);
	}
	else
	{
		client.waypointDetailsBack = WaypointMenuScreen::Results;
		ShowWaypointDetails(ent, client, index);
	}
}
void ClientCommand(edict_t* ent)
{
	// this function is called whenever the client whose player entity is ent issues a client
	// command. How it works is that clients all have a global string in their client DLL that
	// stores the command string; if ever that string is filled with characters, the client DLL
	// sends it to the engine as a command to be executed. When the engine has executed that
	// command, that string is reset to zero. By the server side, we can access this string
	// by asking the engine with the CmdArgv(), CmdArgs() and CmdArgc() functions that work just
	// like executable files argument processing work in C (argc gets the number of arguments,
	// command included, args returns the whole string, and argv returns the wanted argument
	// only). Here is a good place to set up either bot debug commands the listen server client
	// could type in his game console, or real new client commands, but we wouldn't want to do
	// so as this is just a bot DLL, not a MOD. The purpose is not to add functionality to
	// clients. Hence it can lack of commenting a bit, since this code is very subject to change.

	const int clientIndex = ent != nullptr ? ENTINDEX(ent) - 1 : -1;
	if (clientIndex < 0 || clientIndex >= ARRAYSIZE_HLSDK(g_clients))
	{
		if (g_isMetamod)
			RETURN_META(MRES_IGNORED);
		(*g_functionTable.pfnClientCommand)(ent);
		return;
	}

	const char* command = CMD_ARGV(0);
	const char* arg1 = CMD_ARGV(1);

	static int fillServerTeam = 5;
	static bool fillCommand = false;

	const bool ebotCommand = cstricmp(command, "ebot") == 0;
	const bool menuCommand = cstricmp(command, "menuselect") == 0;
	if (!g_isFakeCommand && (ebotCommand || menuCommand) && HasEBotAdminAccess(ent))
	{
		if (ebotCommand)
		{
			int state = BotCommandHandler(ent, IsNullString(CMD_ARGV(1)) ? "help" : CMD_ARGV(1), CMD_ARGV(2), CMD_ARGV(3), CMD_ARGV(4), CMD_ARGV(5), CMD_ARGV(6));

			switch (state)
			{
			case 0:
				ClientPrint(ent, print_withtag, "Unknown command: %s", arg1);
				break;

			case 3:
				ClientPrint(ent, print_withtag, "CVar ebot_%s, can be only set via RCON access.", CMD_ARGV(2));
				break;

			case 2:
				ClientPrint(ent, print_withtag, "Command %s, can only be executed from server console.", arg1);
				break;
			}
			if (g_isMetamod)
				RETURN_META(MRES_SUPERCEDE);

			return;
		}
		else if (!IsNullString(arg1) && g_clients[clientIndex].menu != nullptr)
		{
			Clients* client = &g_clients[clientIndex];
			int selection = catoi(arg1);
			MenuText* repeatWaypointMenu = client->keepWaypointMenuOpen ? client->menu : nullptr;

			if (client->menu == &client->waypointMenu)
			{
				SelectWaypointMenu(ent, *client, arg1);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[12])
			{
				if (selection >= 1 && selection <= 9)
					DisplayMenuToClient(ent, repeatWaypointMenu);

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
					g_waypoint->Add(selection - 1);
					break;

				case 8:
					g_waypoint->Add(100);
					break;

				case 9:
					g_waypoint->SetLearnJumpWaypoint();
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[13]) // set waypoint flag
			{
				if (selection >= 1 && selection <= 7)
					DisplayMenuToClient(ent, repeatWaypointMenu);

				switch (selection)
				{
				case 1:
					g_waypoint->ToggleFlags(WAYPOINT_FALLCHECK);
					break;

				case 2:
					g_waypoint->ToggleFlags(WAYPOINT_TERRORIST);
					break;

				case 3:
					g_waypoint->ToggleFlags(WAYPOINT_COUNTER);
					break;

				case 4:
					g_waypoint->ToggleFlags(WAYPOINT_LIFT);
					break;

				case 5:
					g_waypoint->ToggleFlags(WAYPOINT_SNIPER);
					break;

				case 6:
					g_waypoint->ToggleFlags(WAYPOINT_ZMHMCAMP);
					break;

				case 7:
					g_waypoint->DeleteFlags();
					break;

				case 8:
					DisplayMenuToClient(ent, &g_menus[27]);
					break;

				case 9:
					DisplayMenuToClient(ent, &g_menus[26]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[26]) // set waypoint flag 2
			{
				if (selection >= 1 && selection <= 7)
					DisplayMenuToClient(ent, repeatWaypointMenu);

				switch (selection)
				{
				case 1:
					g_waypoint->ToggleFlags(WAYPOINT_USEBUTTON);
					break;

				case 2:
					g_waypoint->ToggleFlags(WAYPOINT_HMCAMPMESH);
					break;

				case 3:
					g_waypoint->ToggleFlags(WAYPOINT_ZOMBIEONLY);
					break;

				case 4:
					g_waypoint->ToggleFlags(WAYPOINT_HUMANONLY);
					break;

				case 5:
					g_waypoint->ToggleFlags(WAYPOINT_ZOMBIEPUSH);
					break;

				case 6:
					g_waypoint->ToggleFlags(WAYPOINT_FALLRISK);
					break;

				case 7:
					g_waypoint->ToggleFlags(WAYPOINT_SPECIFICGRAVITY);
					break;

				case 8:
					DisplayMenuToClient(ent, &g_menus[13]);
					break;

				case 9:
					DisplayMenuToClient(ent, &g_menus[27]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[27]) // set waypoint flag 3
			{
				if (selection >= 1 && selection <= 4)
					DisplayMenuToClient(ent, repeatWaypointMenu);

				switch (selection)
				{
				case 1:
					g_waypoint->ToggleFlags(WAYPOINT_CROUCH);
					break;

				case 2:
					g_waypoint->ToggleFlags(WAYPOINT_ONLYONE);
					break;

				case 3:
					g_waypoint->ToggleFlags(WAYPOINT_WAITUNTIL);
					break;

				case 4:
					g_waypoint->ToggleFlags(WAYPOINT_AVOID);
					break;

				case 8:
					DisplayMenuToClient(ent, &g_menus[26]);
					break;

				case 9:
					DisplayMenuToClient(ent, &g_menus[13]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[9])
			{
				MenuText* nextMenu = repeatWaypointMenu;

				switch (selection)
				{
				case 1:
					if (g_waypointOn)
						ServerCommand("ebot waypoint off");
					else
						ServerCommand("ebot waypoint on");
					break;

				case 2:
					g_waypointOn = true;
					g_waypoint->CacheWaypoint();
					break;

				case 3:
					g_waypointOn = true;
					nextMenu = &g_menus[20];
					break;

				case 4:
					g_waypointOn = true;
					g_waypoint->DeletePath();
					break;

				case 5:
					g_waypointOn = true;
					nextMenu = &g_menus[12];
					break;

				case 6:
					g_waypointOn = true;
					g_waypoint->Delete();
					break;

				case 7:
					g_waypointOn = true;
					nextMenu = &g_menus[19];
					break;

				case 8:
					g_waypointOn = true;
					nextMenu = &g_menus[11];
					break;

				case 9:
					nextMenu = &g_menus[10];
					break;

				case 10:
					nextMenu = nullptr;
					break;
				}
				DisplayMenuToClient(ent, nextMenu);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[10])
			{
				MenuText* nextMenu = repeatWaypointMenu;

				switch (selection)
				{
				case 1:
				{
					int terrPoints = 0;
					int ctPoints = 0;
					int goalPoints = 0;
					int rescuePoints = 0;
					int campPoints = 0;
					int sniperPoints = 0;
					int avoidPoints = 0;
					int meshPoints = 0;
					int usePoints = 0;

					for (int i = 0; i < g_numWaypoints; i++)
					{
						if (g_waypoint->GetPath(i)->flags & WAYPOINT_TERRORIST)
							terrPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_COUNTER)
							ctPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_GOAL)
							goalPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_RESCUE)
							rescuePoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_CAMP)
							campPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_SNIPER)
							sniperPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_AVOID)
							avoidPoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_USEBUTTON)
							usePoints++;

						if (g_waypoint->GetPath(i)->flags & WAYPOINT_HMCAMPMESH)
							meshPoints++;
					}

					ServerPrintNoTag("Waypoints: %d - T Points: %d\n"
						"CT Points: %d - Goal Points: %d\n"
						"Rescue Points: %d - Camp Points: %d\n"
						"Avoid Points: %d - Sniper Points: %d\n"
						"Use Points: %d - Mesh Points: %d", g_numWaypoints, terrPoints, ctPoints, goalPoints, rescuePoints, campPoints, avoidPoints, sniperPoints, usePoints, meshPoints);
				}
				break;

				case 2:
					g_waypointOn = true;
					g_autoWaypoint &= 1;
					g_autoWaypoint ^= 1;

					CenterPrint("Auto-Waypoint %s", g_autoWaypoint ? "Enabled" : "Disabled");
					break;

				case 3:
					g_waypointOn = true;
					nextMenu = &g_menus[13];
					break;

				case 4:
					if (g_waypoint->NodesValid())
						g_waypoint->Save();
					else
						CenterPrint("Waypoint not saved\nThere are errors, see console");
					break;

				case 5:
					g_waypoint->Save();
					break;

				case 6:
					g_waypoint->Load();
					break;

				case 7:
					if (g_waypoint->NodesValid())
						CenterPrint("Nodes work Find");
					else
						CenterPrint("There are errors, see console");
					break;

				case 8:
					ServerCommand("ebot wp noclip");
					break;

				case 9:
					nextMenu = &g_menus[9];
					break;

				case 10:
					nextMenu = nullptr;
					break;
				}
				DisplayMenuToClient(ent, nextMenu);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[11])
			{
				const int radiusValue[] = { 0, 8, 16, 32, 48, 64, 80, 96, 128 };

				if ((selection >= 1) && (selection <= 9))
				{
					g_waypointOn = true;
					g_waypoint->SetRadius(radiusValue[selection - 1]);
					DisplayMenuToClient(ent, repeatWaypointMenu);
				}
				else if (selection == 10)
					DisplayMenuToClient(ent, nullptr);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &profileScopeMenu || client->menu == &profileChoiceMenu)
			{
				const bool scope = client->menu == &profileScopeMenu;
				DisplayMenuToClient(ent, nullptr);
				if (scope && selection >= 1 && selection <= 3)
				{
					client->profileScope = -selection;
					DisplayMenuToClient(ent, &profileChoiceMenu);
				}
				else if (selection == 10)
					DisplayMenuToClient(ent, scope ? &g_menus[0] : &profileScopeMenu);
				else if (!scope && selection >= 1 && selection <= 6)
					ApplyProfileCommand(ent, client->profileScope, selection - 1);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);
				return;
			}
			else if (client->menu == &g_menus[0])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
					fillCommand = false;
					DisplayMenuToClient(ent, &g_menus[2]);
					break;

				case 2:
					DisplayMenuToClient(ent, &g_menus[1]);
					break;

				case 3:
					fillCommand = true;
					DisplayMenuToClient(ent, &g_menus[6]);
					break;

				case 4:
					g_botManager->KillAll();
					break;
				case 5:
					DisplayMenuToClient(ent, &profileScopeMenu);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;

				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[2])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
					g_botManager->AddRandom();
					break;

				case 2:
					DisplayMenuToClient(ent, &g_menus[5]);
					break;

				case 3:
					g_botManager->RemoveRandom();
					break;

				case 4:
					g_botManager->RemoveAll();
					break;

				case 5:
					g_botManager->RemoveMenu(ent, 1);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[1])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				extern ConVar ebot_debug;

				switch (selection)
				{
				case 1:
					DisplayMenuToClient(ent, &g_menus[3]);
					break;

				case 2:
					ShowWaypointMenu(ent, *client);
					break;

				case 3:
					DisplayMenuToClient(ent, &g_menus[4]);
					break;

				case 4:
					ebot_debug.SetInt(ebot_debug.GetInt() ^ 1);
					break;

				case 5:
					if (IsAlive(ent))
						DisplayMenuToClient(ent, &g_menus[18]);
					else
					{
						DisplayMenuToClient(ent, nullptr); // reset menu display
						CenterPrint("You're dead, and have no access to this menu");
					}
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[18])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display
				void* nearest = nullptr;

				switch (selection)
				{
				case 1:
				case 2:
					if (FindNearestPlayer(&nearest, client->ent, 4096.0, true, true, true))
					{
						Bot* bot = static_cast<Bot*>(nearest);
						if (!(bot->pev->weapons & (1 << WEAPON_C4)) && !bot->HasHostage() && (bot->GetCurrentTaskID() != TASK_PLANTBOMB) && (bot->GetCurrentTaskID() != TASK_DEFUSEBOMB))
						{
							if (selection == 1)
							{
								bot->ResetDoubleJumpState();

								bot->m_doubleJumpOrigin = GetEntityOrigin(client->ent);
								bot->m_doubleJumpEntity = client->ent;

								bot->PushTask(TASK_DOUBLEJUMP, TASKPRI_DOUBLEJUMP, -1, engine->GetTime(), true);
								bot->ChatSay(true, FormatBuffer("Ok %s, i will help you!", GetEntityName(ent)));
							}
							else if (selection == 2)
								bot->ResetDoubleJumpState();
							break;
						}
					}
					break;

				case 3:
				case 4:
					if (FindNearestPlayer(&nearest, ent, 300.0, true, true, true))
						static_cast<Bot*>(nearest)->DiscardWeaponForUser(ent, selection == 3);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[19])
			{
				const float autoDistanceValue[] = { 0.0f, 100.0f, 130.0f, 160.0f, 190.0f, 220.0f, 250.0f };

				if (selection >= 1 && selection <= 7)
				{
					g_autoPathDistance = autoDistanceValue[selection - 1];
					if (g_autoPathDistance == 0)
						CenterPrint("AutoPath disabled");
					else
						CenterPrint("AutoPath maximum distance set to %f", g_autoPathDistance);
					DisplayMenuToClient(ent, repeatWaypointMenu);
				}
				else if (selection == 10)
					DisplayMenuToClient(ent, nullptr);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[20])
			{
				switch (selection)
				{
				case 1:
					g_waypoint->CreatePath(PATHCON_OUTGOING);
					break;

				case 2:
					g_waypoint->CreatePath(PATHCON_INCOMING);
					break;

				case 3:
					g_waypoint->CreatePath(PATHCON_BOTHWAYS);
					break;

				case 4:
					g_waypoint->CreatePath(PATHCON_JUMPING);
					break;

				case 5:
					g_waypoint->CreatePath(PATHCON_BOOSTING);
					break;

				case 6:
					g_waypoint->DeletePath();
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (selection >= 1 && selection <= 6)
					DisplayMenuToClient(ent, repeatWaypointMenu);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[21])
			{
				MenuText* nextMenu = repeatWaypointMenu;
				switch (selection)
				{
				case 1:
					nextMenu = &g_menus[22];
					break;

				case 2:
					nextMenu = &g_menus[13];
					break;

				case 3:
					nextMenu = &g_menus[20];
					break;

				case 4:
					nextMenu = &g_menus[11];
					break;

				case 5:
					g_waypoint->TeleportWaypoint();
					break;

				case 6:
					g_waypoint->Delete();
					break;

				case 7:
					g_sautoWaypoint = g_sautoWaypoint ? false : true; // Auto Put Waypoint Mode
					g_waypoint->SetLearnJumpWaypoint(g_sautoWaypoint ? 1 : 0);
					ChartPrint("[SgdWP] Auto Put Waypoint Mode: %s", (g_sautoWaypoint ? "On" : "Off"));
					break;

				case 9:
					g_waypoint->SgdWp_Set("save");
					nextMenu = g_sgdWaypoint && repeatWaypointMenu ? &g_menus[26] : nullptr;
					break;

				case 10:
					nextMenu = nullptr;
					break;
				}

				if (selection == 8)
					ShowWaypointMenu(ent, *client);
				else
					DisplayMenuToClient(ent, nextMenu);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[22])
			{
				MenuText* nextMenu = repeatWaypointMenu;

				switch (selection)
				{
				case 1:
					g_waypoint->Add(0);
					g_waypoint->SetRadius(64);
					break;

				case 2:
				case 3:
				case 5:
					g_waypoint->Add(selection - 1);
					g_waypoint->SetRadius(64);
					break;

				case 4:
					g_waypoint->Add(selection - 1);
					g_waypoint->SetRadius(0);
					break;

				case 6:
					g_waypoint->Add(100);
					g_waypoint->SetRadius(32);
					break;

				case 7:
					g_waypoint->Add(5);
					g_waypoint->Add(6);
					g_waypoint->SetRadius(0);
					nextMenu = &g_menus[24];
					break;

				case 8:
					g_waypoint->SetLearnJumpWaypoint();
					ChartPrint("[SgdWP] You could Jump now, system will auto save your Jump Point");
					break;

				case 9:
					nextMenu = &g_menus[23];
					break;

				case 10:
					nextMenu = &g_menus[21];
					break;
				}

				DisplayMenuToClient(ent, nextMenu);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[23])
			{
				MenuText* nextMenu = repeatWaypointMenu;

				switch (selection)
				{
				case 1:
					g_waypoint->Add(0);
					g_waypoint->ToggleFlags(WAYPOINT_LIFT);
					g_waypoint->SetRadius(0);
					break;

				case 2:
					g_waypoint->Add(5);
					g_waypoint->Add(6);
					g_waypoint->ToggleFlags(WAYPOINT_SNIPER);
					g_waypoint->SetRadius(0);
					nextMenu = &g_menus[24];
					break;

				case 3:
					g_waypoint->Add(0);
					g_waypoint->ToggleFlags(WAYPOINT_ZMHMCAMP);
					g_waypoint->SetRadius(64);
					break;

				case 4:
					g_waypoint->Add(0);
					g_waypoint->ToggleFlags(WAYPOINT_HMCAMPMESH);
					g_waypoint->SetRadius(64);
					break;

				case 9:
					nextMenu = &g_menus[22];
					break;

				case 10:
					nextMenu = &g_menus[21];
					break;
				}

				DisplayMenuToClient(ent, nextMenu);
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[24])
			{
				switch (selection)
				{
				case 1:
					g_waypoint->ToggleFlags(WAYPOINT_TERRORIST);
					break;

				case 2:
					g_waypoint->ToggleFlags(WAYPOINT_COUNTER);
					break;
				}

				if (selection >= 1 && selection <= 3)
					DisplayMenuToClient(ent, repeatWaypointMenu ? &g_menus[22] : nullptr);
				else if (selection == 10)
					DisplayMenuToClient(ent, &g_menus[22]);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[25])
			{
				DisplayMenuToClient(ent, nullptr);

				switch (selection)
				{
				case 1:
					g_waypoint->SgdWp_Set("save_non-check");
					break;

				case 2:
					DisplayMenuToClient(ent, &g_menus[21]);
					break;
				}

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[5])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				client->menu = &g_menus[4];

				switch (selection)
				{
				case 1:
					g_storeAddbotVars[0] = CRandomInt(0, 20);
					break;

				case 2:
					g_storeAddbotVars[0] = CRandomInt(20, 40);
					break;

				case 3:
					g_storeAddbotVars[0] = CRandomInt(40, 60);
					break;

				case 4:
					g_storeAddbotVars[0] = CRandomInt(60, 80);
					break;

				case 5:
					g_storeAddbotVars[0] = CRandomInt(80, 99);
					break;

				case 6:
					g_storeAddbotVars[0] = 100;
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}

				if (client->menu == &g_menus[4])
					DisplayMenuToClient(ent, &g_menus[4]);

				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[6] && fillCommand)
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
					// turn off cvars if specified team
					CVAR_SET_STRING("mp_limitteams", "0");
					CVAR_SET_STRING("mp_autoteambalance", "0");

				case 5:
					fillServerTeam = selection;
					DisplayMenuToClient(ent, &g_menus[5]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[4] && fillCommand)
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
					g_botManager->FillServer(fillServerTeam, selection - 2, g_storeAddbotVars[0]);

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[6])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 5:
					g_storeAddbotVars[1] = selection;
					if (selection == 5)
					{
						g_storeAddbotVars[2] = 5;
						g_botManager->AddBot("", g_storeAddbotVars[0], g_storeAddbotVars[3], g_storeAddbotVars[1], g_storeAddbotVars[2]);
					}
					else
					{
						if (selection == 1)
							DisplayMenuToClient(ent, &g_menus[7]);
						else
							DisplayMenuToClient(ent, &g_menus[8]);
					}
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[4])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
					g_storeAddbotVars[3] = selection - 2;
					DisplayMenuToClient(ent, &g_menus[6]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[7] || client->menu == &g_menus[8])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
					g_storeAddbotVars[2] = selection;
					g_botManager->AddBot("", g_storeAddbotVars[0], g_storeAddbotVars[3], g_storeAddbotVars[1], g_storeAddbotVars[2]);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[3])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
					g_botManager->SetWeaponMode(selection);
					break;

				case 10:
					DisplayMenuToClient(ent, nullptr);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[14])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
				case 8:
					if (Bot* bot = g_botManager->GetBot(selection - 1))
						bot->Kick();
					break;

				case 9:
					g_botManager->RemoveMenu(ent, 2);
					break;

				case 10:
					DisplayMenuToClient(ent, &g_menus[2]);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[15])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
				case 8:
					if (Bot* bot = g_botManager->GetBot(selection + 8 - 1))
						bot->Kick();
					break;

				case 9:
					g_botManager->RemoveMenu(ent, 3);
					break;

				case 10:
					g_botManager->RemoveMenu(ent, 1);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[16])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
				case 8:
					if (Bot* bot = g_botManager->GetBot(selection + 16 - 1))
						bot->Kick();
					break;

				case 9:
					g_botManager->RemoveMenu(ent, 4);
					break;

				case 10:
					g_botManager->RemoveMenu(ent, 2);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
			else if (client->menu == &g_menus[17])
			{
				DisplayMenuToClient(ent, nullptr); // reset menu display

				switch (selection)
				{
				case 1:
				case 2:
				case 3:
				case 4:
				case 5:
				case 6:
				case 7:
				case 8:
					if (Bot* bot = g_botManager->GetBot(selection + 24 - 1))
						bot->Kick();
					break;

				case 10:
					g_botManager->RemoveMenu(ent, 3);
					break;
				}
				if (g_isMetamod)
					RETURN_META(MRES_SUPERCEDE);

				return;
			}
		}
	}

	if (!g_isFakeCommand && (cstricmp(command, "say") == 0 || cstricmp(command, "say_team") == 0))
	{
		if (FStrEq(arg1, "dropme") || FStrEq(arg1, "dropc4"))
		{
			void* nearest = nullptr;
			if (FindNearestPlayer(&nearest, ent, 300.0, true, true, true))
				static_cast<Bot*>(nearest)->DiscardWeaponForUser(ent, FStrEq(arg1, "dropc4"));

			return;
		}

		int team = -1;
		if (FStrEq(command, "say_team"))
			team = GetTeam(ent);

		for (const auto& bot : g_botManager->m_bots)
		{
			if (bot == nullptr)
				continue;

			if (team != -1 && team != bot->m_team)
				continue;

			bot->m_sayTextBuffer.entityIndex = ENTINDEX(ent);

			if (IsNullString(CMD_ARGS()))
				continue;

			snprintf(bot->m_sayTextBuffer.sayText, sizeof(bot->m_sayTextBuffer.sayText), "%s", CMD_ARGS());
			bot->m_sayTextBuffer.timeNextChat = engine->GetTime() + bot->m_sayTextBuffer.chatDelay;
		}
	}

	// check if this player alive, and issue something
	if ((g_clients[clientIndex].flags & CFLAG_ALIVE) && g_radioSelect[clientIndex] != 0 && cstrncmp(command, "menuselect", 10) == 0)
	{
		int radioCommand = catoi(arg1);

		if (radioCommand != 0)
		{
			radioCommand += 10 * (g_radioSelect[clientIndex] - 1);

			if (radioCommand != Radio_Affirmative && radioCommand != Radio_Negative && radioCommand != Radio_ReportingIn)
			{
				for (const auto& bot : g_botManager->m_bots)
				{
					// validate bot
					if (bot != nullptr && bot->m_team == g_clients[clientIndex].team && VARS(ent) != bot->pev && bot->m_radioOrder == 0)
					{
						bot->m_radioOrder = radioCommand;
						bot->m_radioEntity = ent;
					}
				}
			}
			
			if (g_clients[clientIndex].team == 0 || g_clients[clientIndex].team == 1)
				g_lastRadioTime[g_clients[clientIndex].team] = engine->GetTime();
		}
		g_radioSelect[clientIndex] = 0;
	}
	else if (cstrncmp(command, "radio", 5) == 0)
		g_radioSelect[clientIndex] = catoi(&command[5]);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnClientCommand) (ent);
}

void ServerActivate(edict_t* pentEdictList, int edictCount, int clientMax)
{
	// this function is called when the server has fully loaded and is about to manifest itself
	// on the network as such. Since a mapchange is actually a server shutdown followed by a
	// restart, this function is also called when a new map is being loaded. Hence it's the
	// perfect place for doing initialization stuff for our bots, such as reading the BSP data,
	// loading the bot profiles, and drawing the world map (ie, filling the navigation hashtable).
	// Once this function has been called, the server can be considered as "running".

	secondTimer = 0.0f;
	updateTimer = 0.0f;
	g_sendMessage = true;

	// initialize all config files
	InitConfig();

	// do level initialization stuff here...
	g_botManager->InvalidateWaypointRoutes();
	g_waypoint->Initialize();
	g_analyzewaypoints = false;
	waypointLoadPending = true;

	// execute main config
	ServerCommand("exec addons/ebot/ebot.cfg");

	if (TryFileOpen(FormatBuffer("%s/maps/%s_ebot.cfg", GetModName(), GetMapName())))
	{
		ServerCommand("exec maps/%s_ebot.cfg", GetMapName());
		ServerPrint("Executing Map-Specific config file");
	}

	// Queue the load behind both configs. The engine can run physics before their commands.
	ServerCommand("ebot_loadmapwaypoints %u", ++waypointLoadGeneration);
	g_botManager->InitQuota();

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnServerActivate) (pentEdictList, edictCount, clientMax);
}

void ServerDeactivate(void)
{
	ResetBridgeNavigation();
	ResetNavigationTools();
	ResetMapLasers();
	ClearPluginLaserHazards();
	ClearEntityBreakableRules();
	waypointLoadPending = false;
	g_waypoint->CancelEditDraft();
	g_netMsg->Reset();
	SetEntityAction(-1, -1, -1);
	for (int i = 0; i < ARRAYSIZE_HLSDK(g_clients); ++i)
	{
		g_clients[i] = Clients{};
		g_clients[i].index = g_clients[i].wpIndex = g_clients[i].wpIndex2 = -1;
		g_clients[i].team = TEAM_COUNT;
		g_radioSelect[i] = 0;
	}
	engine->MaintainClients();
	// this function is called when the server is shutting down. A particular note about map
	// changes: changing the map means shutting down the server and starting a new one. Of course
	// this process is transparent to the user, but either in single player when the hero reaches
	// a new level and in multiplayer when it's time for a map change, be aware that what happens
	// is that the server actually shuts down and restarts with a new map. Hence we can use this
	// function to free and deinit anything which is map-specific, for example we free the memory
	// space we m'allocated for our BSP data, since a new map means new BSP data to interpret. In
	// any case, when the new map will be booting, ServerActivate() will be called, so we'll do
	// the loading of new bots and the new BSP data parsing there.

	secondTimer = 0.0f;
	updateTimer = 0.0f;
	g_sendMessage = true;

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnServerDeactivate) ();
}

void KeyValue(edict_t* ent, KeyValueData* data)
{
	// this function is called when the game requests a pointer to some entity's keyvalue data.
	// The keyvalue data is held in each entity's infobuffer (basically a char buffer where each
	// game DLL can put the stuff it wants) under - as it says - the form of a key/value pair. A
	// common example of key/value pair is the "model", "(name of player model here)" one which
	// is often used for client DLLs to display player characters with the right model (else they
	// would all have the dull "models/player.mdl" one). The entity for which the keyvalue data
	// pointer is requested is pentKeyvalue, the pointer to the keyvalue data structure pkvd.

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnKeyValue) (ent, data);
}

void SetPing(edict_t* to)
{
	if (FNullEnt(to))
		return;

	if (!(to->v.flags & FL_CLIENT) || to->v.flags & FL_FAKECLIENT)
		return;

	if (g_fakePingUpdate < engine->GetTime())
	{
		// update timer if someone lookin' at scoreboard
		if (to->v.button & IN_SCORE || to->v.oldbuttons & IN_SCORE)
			g_fakePingUpdate = engine->GetTime() + 2.0f;
		else
			return;
	}

	static int sending;

	// missing from sdk
	static const int SVC_PINGS = 17;

	for (const auto& bot : g_botManager->m_bots)
	{
		if (bot == nullptr)
			continue;

		const int index = bot->m_index - 1;
		switch (sending)
		{
		case 0:
		{
			// start a new message
			MESSAGE_BEGIN(MSG_ONE_UNRELIABLE, SVC_PINGS, nullptr, to);
			WRITE_BYTE((bot->m_pingOffset[sending] * 64) + (1 + 2 * index));
			WRITE_SHORT(bot->m_ping[sending]);
			sending++;
		}
		case 1:
		{
			// append additional data
			WRITE_BYTE((bot->m_pingOffset[sending] * 128) + (2 + 4 * index));
			WRITE_SHORT(bot->m_ping[sending]);
			sending++;
		}
		case 2:
		{
			// append additional data and end message
			WRITE_BYTE(4 + 8 * index);
			WRITE_SHORT(bot->m_ping[sending]);
			WRITE_BYTE(0);
			MESSAGE_END();
			sending = 0;
		}
		}
	}

	// end message if not yet sent
	if (sending)
	{
		WRITE_BYTE(0);
		MESSAGE_END();
	}
}

void UpdateClientData(const struct edict_s* ent, int sendweapons, struct clientdata_s* cd)
{
	extern ConVar ebot_ping;
	if (ebot_ping.GetBool())
		SetPing(const_cast <edict_t*> (ent));

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnUpdateClientData) (ent, sendweapons, cd);
}

void JustAStuff(void)
{
	if (IsDedicatedServer() || FNullEnt(g_hostEntity))
		return;

	if (g_waypointOn)
	{
		g_waypoint->Think();
		if (ebot_showwp.GetBool())
			ebot_showwp.SetInt(0);
	}
	else if (ebot_showwp.GetBool())
		g_waypoint->ShowWaypointMsg();

	CheckWelcomeMessage();
}

void FrameThread(void)
{
	LoadEntityData();
	JustAStuff();

	if (g_bombPlanted)
		g_waypoint->SetBombPosition();

	secondTimer = AddTime(1.0f);
}

void StartFrame(void)
{
	// this function starts a video frame. It is called once per video frame by the engine. If
	// you run Half-Life at 90 fps, this function will then be called 90 times per second. By
	// placing a hook on it, we have a good place to do things that should be done continuously
	// during the game, for example making the bots think (yes, because no Think() function exists
	// for the bots by the MOD side, remember). Also here we have control on the bot population,
	// for example if a new player joins the server, we should disconnect a bot, and if the
	// player population decreases, we should fill the server with other bots.

	if (!waypointLoadPending && secondTimer < engine->GetTime())
		FrameThread();
	else if (!waypointLoadPending)
	{
		// keep bot number up to date
		g_botManager->MaintainBotQuota();
	}
	if (!waypointLoadPending && g_analyzewaypoints)
		g_waypoint->Analyze();
	if (edict_t* recorder = g_waypoint->GetRouteRecorderPlayer())
		g_waypoint->SampleWaypointRoute(recorder, HasEBotAdminAccess(recorder));
	if (edict_t* editor = g_waypoint->GetFillPlayer())
	{
		const bool authorized = HasEBotAdminAccess(editor);
		if (g_waypoint->AdvanceFill(editor, authorized) && authorized)
		{
			const int index = ENTINDEX(editor) - 1;
			if (index >= 0 && index < ARRAYSIZE_HLSDK(g_clients))
			{
				Clients& client = g_clients[index];
				if (client.menu == &client.waypointMenu && client.waypointMenuScreen == WaypointMenuScreen::WaypointFill)
					ShowWaypointFillMenu(editor, client);
			}
		}
	}
	if (edict_t* editor = g_waypoint->GetOptimizationPlayer())
	{
		const bool authorized = HasEBotAdminAccess(editor);
		if (g_waypoint->AdvanceOptimization(editor, authorized) && authorized)
		{
			const int index = ENTINDEX(editor) - 1;
			if (index >= 0 && index < ARRAYSIZE_HLSDK(g_clients))
			{
				Clients& client = g_clients[index];
				if (client.menu == &client.waypointMenu && client.waypointMenuScreen == WaypointMenuScreen::WaypointOptimizer)
					ShowWaypointOptimizationMenu(editor, client);
			}
		}
	}

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_functionTable.pfnStartFrame) ();
}

void StartFrame_Post(void)
{
	// this function starts a video frame. It is called once per video frame by the engine. If
	// you run Half-Life at 90 fps, this function will then be called 90 times per second. By
	// placing a hook on it, we have a good place to do things that should be done continuously
	// during the game, for example making the bots think (yes, because no Think() function exists
	// for the bots by the MOD side, remember).  Post version called only by metamod.

	// **** AI EXECUTION STARTS ****
	if (!waypointLoadPending && updateTimer < engine->GetTime())
	{
		g_botManager->Think();
		updateTimer = AddTime(0.03333333333f);
	}
	// **** AI EXECUTION FINISH ****

	RETURN_META(MRES_IGNORED);
}

int Spawn_Post(edict_t* ent)
{
	// this function asks the game DLL to spawn (i.e, give a physical existence in the virtual
	// world, in other words to 'display') the entity pointed to by ent in the game. The
	// Spawn() function is one of the functions any entity is supposed to have in the game DLL,
	// and any MOD is supposed to implement one for each of its entities. Post version called
	// only by metamod.

	// solves the bots unable to see through certain types of glass bug.
	if (ent->v.rendermode == kRenderTransTexture)
		ent->v.flags &= ~FL_WORLDBRUSH; // clear the FL_WORLDBRUSH flag out of transparent ents

	// reset bot
	auto bot = g_botManager->GetBot(ent);
	if (bot != nullptr)
	{
		bot->NewRound();
		bot->MarkAmxxSpawn();
	}

	RETURN_META_VALUE(MRES_IGNORED, 0);
}

void ServerActivate_Post(edict_t* /*pentEdictList*/, int /*edictCount*/, int /*clientMax*/)
{
	// this function is called when the server has fully loaded and is about to manifest itself
	// on the network as such. Since a mapchange is actually a server shutdown followed by a
	// restart, this function is also called when a new map is being loaded. Hence it's the
	// perfect place for doing initialization stuff for our bots, such as reading the BSP data,
	// loading the bot profiles, and drawing the world map (ie, filling the navigation hashtable).
	// Once this function has been called, the server can be considered as "running". Post version
	// called only by metamod.

	secondTimer = 0.0f;
	updateTimer = 0.0f;
	g_pathTimer = 0.0f;
	g_sendMessage = true;

	g_isXash = false;
	if (g_engfuncs.pfnCVarGetPointer("host_ver") != nullptr)
		g_isXash = true;

	RETURN_META(MRES_IGNORED);
}

void GameDLLInit_Post(void)
{
	// this function is a one-time call, and appears to be the second function called in the
	// DLL after FuncPointers_t() has been called. Its purpose is to tell the MOD DLL to
	// initialize the game before the engine actually hooks into it with its video frames and
	// clients connecting. Note that it is a different step than the *server* initialization.
	// This one is called once, and only once, when the game process boots up before the first
	// server is enabled. Here is a good place to do our own game session initialization, and
	// to by the engine side the server commands we need to administrate our bots. Post
	// version, called only by metamod.

	// determine version of currently running cs
	DetectCSVersion();

	RETURN_META(MRES_IGNORED);
}

void pfnChangeLevel(char* s1, char* s2)
{
	// the purpose of this function is to ask the engine to shutdown the server and restart a
	// new one running the map whose name is s1. It is used ONLY IN SINGLE PLAYER MODE and is
	// transparent to the user, because it saves the player state and equipment and restores it
	// back in the new level. The "changelevel trigger point" in the old level is linked to the
	// new level's spawn point using the s2 string, which is formatted as follows: "trigger_name
	// to spawnpoint_name", without spaces (for example, "tr_1atotr_2lm" would tell the engine
	// the player has reached the trigger point "tr_1a" and has to spawn in the next level on the
	// spawn point named "tr_2lm".

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	CHANGE_LEVEL(s1, s2);
}

edict_t* pfnFindEntityByString(edict_t* edictStartSearchAfter, const char* field, const char* value)
{
	// round starts in counter-strike 1.5
	if (cstrcmp(value, "info_map_parameters") == 0)
		RoundInit();

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	return FIND_ENTITY_BY_STRING(edictStartSearchAfter, field, value);
}

void pfnEmitSound(edict_t* entity, int channel, const char* sample, float volume, float attenuation, int flags, int pitch)
{
	// this function tells the engine that the entity pointed to by "entity", is emitting a sound
	// which fileName is "sample", at level "channel" (CHAN_VOICE, etc...), with "volume" as
	// loudness multiplicator (normal volume VOL_NORM is 1.0f), with a pitch of "pitch" (normal
	// pitch PITCH_NORM is 100.0f), and that this sound has to be attenuated by distance in air
	// according to the value of "attenuation" (normal attenuation ATTN_NORM is 0.8 ; ATTN_NONE
	// means no attenuation with distance). Optionally flags "fFlags" can be passed, which I don't
	// know the heck of the purpose. After we tell the engine to emit the sound, we have to call
	// SoundAttachToThreat() to bring the sound to the ears of the bots. Since bots have no client DLL
	// to handle this for them, such a job has to be done manually.

	SoundAttachToThreat(entity, sample, volume);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_engfuncs.pfnEmitSound) (entity, channel, sample, volume, attenuation, flags, pitch);
}

void pfnClientCommand(edict_t* ent, char* format, ...)
{
	// this function forces the client whose player entity is ent to issue a client command.
	// How it works is that clients all have a g_xgv global string in their client DLL that
	// stores the command string; if ever that string is filled with characters, the client DLL
	// sends it to the engine as a command to be executed. When the engine has executed that
	// command, this g_xgv string is reset to zero. Here is somehow a curious implementation of
	// ClientCommand: the engine sets the command it wants the client to issue in his g_xgv, then
	// the client DLL sends it back to the engine, the engine receives it then executes the
	// command therein. Don't ask me why we need all this complicated crap. Anyhow since bots have
	// no client DLL, be certain never to call this function upon a bot entity, else it will just
	// make the server crash. Since hordes of uncautious, not to say stupid, programmers don't
	// even imagine some players on their servers could be bots, this check is performed less than
	// sometimes actually by their side, that's why we strongly recommend to check it here too. In
	// case it's a bot asking for a client command, we handle it like we do for bot commands, ie
	// using FakeClientCommand().

	va_list ap;
	char buffer[1024];

	va_start(ap, format);
	const int written = vsnprintf(buffer, sizeof(buffer), format, ap);
	va_end(ap);

	// is the target entity an official bot, or a third party bot ?
	if (FNullEnt(ent) || ent->free || IsValidBot(ent) || (ent->v.flags & (FL_FAKECLIENT | FL_DORMANT)))
	{
		if (g_isMetamod)
			RETURN_META(MRES_SUPERCEDE); // prevent bots to be forced to issue client commands

		return;
	}

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	if (written >= 0 && static_cast<size_t>(written) < sizeof(buffer))
		CLIENT_COMMAND(ent, "%s", buffer);
}

// this function called each time a message is about to sent
void pfnMessageBegin(int msgDest, int msgType, const float* origin, edict_t* ed)
{
	// store the message type in our own variables, since the GET_USER_MSG_ID () will just do a lot of cstrcmp()'s...
	if (g_isMetamod && NetworkMsg::GetObjectPtr()->GetId(NETMSG_MONEY) == -1)
	{
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_VGUI, GET_USER_MSG_ID(PLID, "VGUIMenu", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SHOWMENU, GET_USER_MSG_ID(PLID, "ShowMenu", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_WLIST, GET_USER_MSG_ID(PLID, "WeaponList", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_CURWEAPON, GET_USER_MSG_ID(PLID, "CurWeapon", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_AMMOX, GET_USER_MSG_ID(PLID, "AmmoX", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_AMMOPICK, GET_USER_MSG_ID(PLID, "AmmoPickup", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_DAMAGE, GET_USER_MSG_ID(PLID, "Damage", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_MONEY, GET_USER_MSG_ID(PLID, "Money", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_STATUSICON, GET_USER_MSG_ID(PLID, "StatusIcon", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_DEATH, GET_USER_MSG_ID(PLID, "DeathMsg", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SCREENFADE, GET_USER_MSG_ID(PLID, "ScreenFade", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_HLTV, GET_USER_MSG_ID(PLID, "HLTV", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_TEXTMSG, GET_USER_MSG_ID(PLID, "TextMsg", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SCOREINFO, GET_USER_MSG_ID(PLID, "ScoreInfo", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_BARTIME, GET_USER_MSG_ID(PLID, "BarTime", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SENDAUDIO, GET_USER_MSG_ID(PLID, "SendAudio", nullptr));
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SAYTEXT, GET_USER_MSG_ID(PLID, "SayText", nullptr));

		if (g_gameVersion != CSVER_VERYOLD)
			NetworkMsg::GetObjectPtr()->SetId(NETMSG_BOTVOICE, GET_USER_MSG_ID(PLID, "BotVoice", nullptr));
	}
	NetworkMsg::GetObjectPtr()->Reset();

	if (msgDest == MSG_SPEC && msgType > 0 && msgType == NetworkMsg::GetObjectPtr()->GetId(NETMSG_HLTV) && g_gameVersion != CSVER_VERYOLD)
		NetworkMsg::GetObjectPtr()->SetMessage(NETMSG_HLTV);

	NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_WLIST);

	if (!FNullEnt(ed))
	{
		const int index = g_botManager->GetIndex(ed);

		// is this message for a bot?
		if (index != -1 && !(ed->v.flags & FL_DORMANT) && g_botManager->GetBot(index)->GetEntity() == ed)
		{
			NetworkMsg::GetObjectPtr()->SetBot(g_botManager->GetBot(index));

			// message handling is done in usermsg.cpp
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_VGUI);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_CURWEAPON);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_AMMOX);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_AMMOPICK);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_DAMAGE);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_MONEY);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_STATUSICON);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_SCREENFADE);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_BARTIME);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_TEXTMSG);
			NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_SHOWMENU);
		}
	}
	else if (msgDest == MSG_ALL)
	{
		//NetworkMsg::GetObjectPtr()->HandleMessageIfRequired (msgType, NETMSG_SCOREINFO);
		NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_DEATH);
		NetworkMsg::GetObjectPtr()->HandleMessageIfRequired(msgType, NETMSG_TEXTMSG);

		if (msgType == SVC_INTERMISSION)
		{
			for (const auto& bot : g_botManager->m_bots)
			{
				if (bot != nullptr)
					bot->m_isAlive = false;
			}
		}
	}

	g_sendMessage = false;

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	MESSAGE_BEGIN(msgDest, msgType, origin, ed);
}

void pfnMessageEnd(void)
{
	NetworkMsg::GetObjectPtr()->Reset();

	g_sendMessage = true;

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	MESSAGE_END();
}

void pfnWriteByte(int value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_BYTE(value);
}

void pfnWriteChar(int value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_CHAR(value);
}

void pfnWriteShort(int value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_SHORT(value);
}

void pfnWriteLong(int value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_LONG(value);
}

void pfnWriteAngle(float value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_ANGLE(value);
}

void pfnWriteCoord(float value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_COORD(value);
}

void pfnWriteString(const char* sz)
{
	//Bot *bot = g_botManager->FindOneValidAliveBot ();

	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(sz);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_STRING(sz);
}

void pfnWriteEntity(int value)
{
	// if this message is for a bot, call the client message function...
	NetworkMsg::GetObjectPtr()->Execute(value);

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	WRITE_ENTITY(value);
}

int pfnCmd_Argc(void)
{
	// this function returns the number of arguments the current client command string has. Since
	// bots have no client DLL and we may want a bot to execute a client command, we had to
	// implement a g_xgv string in the bot DLL for holding the bots' commands, and also keep
	// track of the argument count. Hence this hook not to let the engine ask an unexistent client
	// DLL for a command we are holding here. Of course, real clients commands are still retrieved
	// the normal way, by asking the engine.

	// is this a bot issuing that client command ?
	if (g_isFakeCommand)
	{
		if (g_isMetamod)
			RETURN_META_VALUE(MRES_SUPERCEDE, g_fakeArgc);

		return g_fakeArgc; // if so, then return the argument count we know
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	return CMD_ARGC(); // ask the engine how many arguments there are
}

const char* pfnCmd_Args(void)
{
	// this function returns a pointer to the whole current client command string. Since bots
	// have no client DLL and we may want a bot to execute a client command, we had to implement
	// a g_xgv string in the bot DLL for holding the bots' commands, and also keep track of the
	// argument count. Hence this hook not to let the engine ask an unexistent client DLL for a
	// command we are holding here. Of course, real clients commands are still retrieved the
	// normal way, by asking the engine.

	// is this a bot issuing that client command?
	if (g_isFakeCommand)
	{
		// is it a "say" or "say_team" client command?
		if (cstrncmp("say ", g_fakeArgv, 4) == 0)
		{
			if (g_isMetamod)
				RETURN_META_VALUE(MRES_SUPERCEDE, g_fakeArgv + 4);

			return g_fakeArgv + 4; // skip the "say" bot client command
		}
		else if (cstrncmp("say_team ", g_fakeArgv, 9) == 0)
		{
			if (g_isMetamod)
				RETURN_META_VALUE(MRES_SUPERCEDE, g_fakeArgv + 9);

			return g_fakeArgv + 9; // skip the "say_team" bot client command
		}

		if (g_isMetamod)
			RETURN_META_VALUE(MRES_SUPERCEDE, g_fakeArgv);

		return g_fakeArgv; // else return the whole bot client command string we know
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, nullptr);

	return CMD_ARGS(); // ask the client command string to the engine
}

const char* pfnCmd_Argv(int argc)
{
	// this function returns a pointer to a certain argument of the current client command. Since
	// bots have no client DLL and we may want a bot to execute a client command, we had to
	// implement a g_xgv string in the bot DLL for holding the bots' commands, and also keep
	// track of the argument count. Hence this hook not to let the engine ask an unexistent client
	// DLL for a command we are holding here. Of course, real clients commands are still retrieved
	// the normal way, by asking the engine.

	// is this a bot issuing that client command ?
	if (g_isFakeCommand)
	{
		if (g_isMetamod)
			RETURN_META_VALUE(MRES_SUPERCEDE, GetFakeCommandArgument(argc));

		return GetFakeCommandArgument(argc);
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, nullptr);

	return CMD_ARGV(argc); // ask the argument number "argc" to the engine
}

void pfnClientPrintf(edict_t* ent, PRINT_TYPE printType, const char* message)
{
	// this function prints the text message string pointed to by message by the client side of
	// the client entity pointed to by ent, in a manner depending of printType (print_console,
	// print_center or print_chat). Be certain never to try to feed a bot with this function,
	// as it will crash your server. Why would you, anyway ? bots have no client DLL as far as
	// we know, right ? But since stupidity rules this world, we do a preventive check :)

	if (IsValidBot(ent) || ent->v.flags & FL_FAKECLIENT)
	{
		if (g_isMetamod)
			RETURN_META(MRES_SUPERCEDE);

		return;
	}

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	CLIENT_PRINTF(ent, printType, message);
}

void pfnSetClientMaxspeed(const edict_t* ent, float newMaxspeed)
{
	Bot* bot = g_botManager->GetBot(const_cast <edict_t*> (ent));

	// check wether it's not a bot
	if (bot != nullptr)
		bot->pev->maxspeed = newMaxspeed;

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_engfuncs.pfnSetClientMaxspeed) (ent, newMaxspeed);
}

int pfnRegUserMsg(const char* name, int size)
{
	// this function registers a "user message" by the engine side. User messages are network
	// messages the game DLL asks the engine to send to clients. Since many MODs have completely
	// different client features (Counter-Strike has a radar and a timer, for example), network
	// messages just can't be the same for every MOD. Hence here the MOD DLL tells the engine,
	// "Hey, you have to know that I use a network message whose name is pszName and it is size
	// packets long". The engine books it, and returns the ID number under which he recorded that
	// custom message. Thus every time the MOD DLL will be wanting to send a message named pszName
	// using pfnMessageBegin (), it will know what message ID number to send, and the engine will
	// know what to do, only for non-metamod version

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	int message = REG_USER_MSG(name, size);

	if (cstrcmp(name, "VGUIMenu") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_VGUI, message);
	else if (cstrcmp(name, "ShowMenu") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SHOWMENU, message);
	else if (cstrcmp(name, "WeaponList") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_WLIST, message);
	else if (cstrcmp(name, "CurWeapon") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_CURWEAPON, message);
	else if (cstrcmp(name, "AmmoX") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_AMMOX, message);
	else if (cstrcmp(name, "AmmoPickup") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_AMMOPICK, message);
	else if (cstrcmp(name, "Damage") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_DAMAGE, message);
	else if (cstrcmp(name, "Money") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_MONEY, message);
	else if (cstrcmp(name, "StatusIcon") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_STATUSICON, message);
	else if (cstrcmp(name, "DeathMsg") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_DEATH, message);
	else if (cstrcmp(name, "ScreenFade") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SCREENFADE, message);
	else if (cstrcmp(name, "HLTV") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_HLTV, message);
	else if (cstrcmp(name, "TextMsg") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_TEXTMSG, message);
	//else if (cstrcmp (name, "ScoreInfo") == 0)
	   //NetworkMsg::GetObjectPtr()->SetId (NETMSG_SCOREINFO, message);
	else if (cstrcmp(name, "BarTime") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_BARTIME, message);
	else if (cstrcmp(name, "SendAudio") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SENDAUDIO, message);
	else if (cstrcmp(name, "SayText") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_SAYTEXT, message);
	else if (cstrcmp(name, "BotVoice") == 0)
		NetworkMsg::GetObjectPtr()->SetId(NETMSG_BOTVOICE, message);

	return message;
}

void pfnAlertMessage(ALERT_TYPE alertType, char* format, ...)
{
	va_list ap;
	char buffer[1024];

	va_start(ap, format);
	const int written = vsnprintf(buffer, sizeof(buffer), format, ap);
	va_end(ap);
	if (written < 0)
		buffer[0] = '\0';

	if (cstrstr(buffer, "_Defuse_") != nullptr)
	{
		// notify all terrorists that CT is starting bomb defusing
		for (const auto& bot : g_botManager->m_bots)
		{
			if (bot != nullptr && bot->m_team == TEAM_TERRORIST && bot->m_isAlive)
			{
				bot->ResetTasks();
				bot->MoveToVector(g_waypoint->GetBombPosition());
			}
		}
	}

	if (g_isMetamod)
		RETURN_META(MRES_IGNORED);

	(*g_engfuncs.pfnAlertMessage) (alertType, "%s", buffer);
}

gamedll_funcs_t gameDLLFunc;

exportc int GetEntityAPI2(DLL_FUNCTIONS* functionTable, int* /*interfaceVersion*/)
{
	// this function is called right after FuncPointers_t() by the engine in the game DLL (or
	// what it BELIEVES to be the game DLL), in order to copy the list of MOD functions that can
	// be called by the engine, into a memory block pointed to by the functionTable pointer
	// that is passed into this function (explanation comes straight from botman). This allows
	// the Half-Life engine to call these MOD DLL functions when it needs to spawn an entity,
	// connect or disconnect a player, call Think() functions, Touch() functions, or Use()
	// functions, etc. The bot DLL passes its OWN list of these functions back to the Half-Life
	// engine, and then calls the MOD DLL's version of GetEntityAPI to get the REAL gamedll
	// functions this time (to use in the bot code).

	if (functionTable == nullptr)
		return false;
	*functionTable = DLL_FUNCTIONS{};

	if (!g_isMetamod)
	{
		// pass other DLLs engine callbacks to function table...
		if (g_entityAPI == nullptr || (*g_entityAPI) (&g_functionTable, 140) == 0)
		{
			AddLogEntry(LOG_FATAL, "GetEntityAPI2: ERROR - Not Initialized.");
			return false;  // error initializing function table!!!
		}

		gameDLLFunc.dllapi_table = &g_functionTable;
		gpGamedllFuncs = &gameDLLFunc;

		cmemcpy(functionTable, &g_functionTable, sizeof(DLL_FUNCTIONS));
	}

	functionTable->pfnGameInit = GameDLLInit;
	functionTable->pfnSpawn = Spawn;
	functionTable->pfnClientConnect = ClientConnect;
	functionTable->pfnClientDisconnect = ClientDisconnect;
	functionTable->pfnClientCommand = ClientCommand;
	functionTable->pfnServerActivate = ServerActivate;
	functionTable->pfnServerDeactivate = ServerDeactivate;
	functionTable->pfnKeyValue = KeyValue;
	functionTable->pfnStartFrame = StartFrame;
	functionTable->pfnUpdateClientData = UpdateClientData;
	functionTable->pfnTouch = Touch;

	return true;
}

exportc int GetEntityAPI2_Post(DLL_FUNCTIONS* functionTable, int* /*interfaceVersion*/)
{
	// this function is called right after FuncPointers_t() by the engine in the game DLL (or
	// what it BELIEVES to be the game DLL), in order to copy the list of MOD functions that can
	// be called by the engine, into a memory block pointed to by the functionTable pointer
	// that is passed into this function (explanation comes straight from botman). This allows
	// the Half-Life engine to call these MOD DLL functions when it needs to spawn an entity,
	// connect or disconnect a player, call Think() functions, Touch() functions, or Use()
	// functions, etc. The bot DLL passes its OWN list of these functions back to the Half-Life
	// engine, and then calls the MOD DLL's version of GetEntityAPI to get the REAL gamedll
	// functions this time (to use in the bot code). Post version, called only by metamod.

	if (functionTable == nullptr)
		return false;
	*functionTable = DLL_FUNCTIONS{};

	functionTable->pfnSpawn = Spawn_Post;
	functionTable->pfnServerActivate = ServerActivate_Post;
	functionTable->pfnStartFrame = StartFrame_Post;
	functionTable->pfnGameInit = GameDLLInit_Post;

	return true;
}

exportc int GetNewDLLFunctions(NEW_DLL_FUNCTIONS* functionTable, int* interfaceVersion)
{
	// it appears that an extra function table has been added in the engine to gamedll interface
	// since the date where the first enginefuncs table standard was frozen. These ones are
	// facultative and we don't hook them, but since some MODs might be featuring it, we have to
	// pass them too, else the DLL interfacing wouldn't be complete and the game possibly wouldn't
	// run properly.

	if (functionTable == nullptr || interfaceVersion == nullptr || g_getNewEntityAPI == nullptr)
		return false;

	if (!(*g_getNewEntityAPI) (functionTable, interfaceVersion))
	{
		AddLogEntry(LOG_FATAL, "GetNewDLLFunctions: ERROR - Not Initialized.");
		return false;
	}

	gameDLLFunc.newapi_table = functionTable;
	return true;
}

const char* pfnGetPlayerAuthId(edict_t* e)
{
	if (IsValidBot(e))
	{
		if (g_isMetamod)
			RETURN_META_VALUE(MRES_SUPERCEDE, "BOT");

		return "BOT";
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	return (*g_engfuncs.pfnGetPlayerAuthId) (e);
}

unsigned int pfnGetPlayerWONId(edict_t* e)
{
	if (IsValidBot(e))
	{
		if (g_isMetamod)
			RETURN_META_VALUE(MRES_SUPERCEDE, 0);

		return 0;
	}

	if (g_isMetamod)
		RETURN_META_VALUE(MRES_IGNORED, 0);

	return (*g_engfuncs.pfnGetPlayerWONId) (e);
}

exportc int GetEngineFunctions(enginefuncs_t* functionTable, int* /*interfaceVersion*/)
{
	if (functionTable == nullptr)
		return false;

	if (g_isMetamod)
		cmemset(functionTable, 0, sizeof(enginefuncs_t));

	functionTable->pfnChangeLevel = pfnChangeLevel;
	functionTable->pfnFindEntityByString = pfnFindEntityByString;
	functionTable->pfnEmitSound = pfnEmitSound;
	functionTable->pfnClientCommand = pfnClientCommand;
	functionTable->pfnMessageBegin = pfnMessageBegin;
	functionTable->pfnMessageEnd = pfnMessageEnd;
	functionTable->pfnWriteByte = pfnWriteByte;
	functionTable->pfnWriteChar = pfnWriteChar;
	functionTable->pfnWriteShort = pfnWriteShort;
	functionTable->pfnWriteLong = pfnWriteLong;
	functionTable->pfnWriteAngle = pfnWriteAngle;
	functionTable->pfnWriteCoord = pfnWriteCoord;
	functionTable->pfnWriteString = pfnWriteString;
	functionTable->pfnWriteEntity = pfnWriteEntity;
	functionTable->pfnRegUserMsg = pfnRegUserMsg;
	functionTable->pfnClientPrintf = pfnClientPrintf;
	functionTable->pfnCmd_Args = pfnCmd_Args;
	functionTable->pfnCmd_Argv = pfnCmd_Argv;
	functionTable->pfnCmd_Argc = pfnCmd_Argc;
	functionTable->pfnSetClientMaxspeed = pfnSetClientMaxspeed;
	functionTable->pfnAlertMessage = pfnAlertMessage;
	functionTable->pfnGetPlayerAuthId = pfnGetPlayerAuthId;
	functionTable->pfnGetPlayerWONId = pfnGetPlayerWONId;

	return true;
}

exportc int Server_GetBlendingInterface(int version, void** ppinterface, void* pstudio, float(*rotationmatrix)[3][4], float(*bonetransform)[128][3][4])
{
	// this function synchronizes the studio model animation blending interface (i.e, what parts
	// of the body move, which bones, which hitboxes and how) between the server and the game DLL.
	// some MODs can be using a different hitbox scheme than the standard one.

	if (g_serverBlendingAPI == nullptr)
		return false;

	return (*g_serverBlendingAPI) (version, ppinterface, pstudio, rotationmatrix, bonetransform);
}

exportc int Meta_Query(char* ifvers, plugin_info_t** pPlugInfo, mutil_funcs_t* pMetaUtilFuncs)
{
	// this function is the first function ever called by metamod in the plugin DLL. Its purpose
	// is for metamod to retrieve basic information about the plugin, such as its meta-interface
	// version, for ensuring compatibility with the current version of the running metamod.

	// keep track of the pointers to metamod function tables metamod gives us
	if (ifvers == nullptr || pPlugInfo == nullptr || pMetaUtilFuncs == nullptr)
		return false;
	gpMetaUtilFuncs = pMetaUtilFuncs;
	*pPlugInfo = &Plugin_info;

	// check for interface version compatibility
	if (cstrcmp(ifvers, Plugin_info.ifvers) != 0)
	{
		int metaMajor = 0, metaMinor = 0, pluginMajor = 0, pluginMinor = 0;

		LOG_CONSOLE(PLID, "%s: meta-interface version mismatch (metamod: %s, %s: %s)", Plugin_info.name, ifvers, Plugin_info.name, Plugin_info.ifvers);
		LOG_MESSAGE(PLID, "%s: meta-interface version mismatch (metamod: %s, %s: %s)", Plugin_info.name, ifvers, Plugin_info.name, Plugin_info.ifvers);

		// if plugin has later interface version, it's incompatible (update metamod)
		if (sscanf(ifvers, "%4d:%4d", &metaMajor, &metaMinor) != 2 ||
			sscanf(META_INTERFACE_VERSION, "%4d:%4d", &pluginMajor, &pluginMinor) != 2)
			return false;

		if (pluginMajor > metaMajor || (pluginMajor == metaMajor && pluginMinor > metaMinor))
		{
			LOG_CONSOLE(PLID, "metamod version is too old for this plugin; update metamod");
			LOG_MMERROR(PLID, "metamod version is too old for this plugin; update metamod");

			return false;
		}

		// if plugin has older major interface version, it's incompatible (update plugin)
		else if (pluginMajor < metaMajor)
		{
			LOG_CONSOLE(PLID, "metamod version is incompatible with this plugin; please find a newer version of this plugin");
			LOG_MMERROR(PLID, "metamod version is incompatible with this plugin; please find a newer version of this plugin");

			return false;
		}
	}

	return true; // tell metamod this plugin looks safe
}

exportc int Meta_Attach(PLUG_LOADTIME now, metamod_funcs_t* functionTable, meta_globals_t* pMGlobals, gamedll_funcs_t* pGamedllFuncs)
{
	// this function is called when metamod attempts to load the plugin. Since it's the place
	// where we can tell if the plugin will be allowed to run or not, we wait until here to make
	// our initialization stuff, like registering CVARs and dedicated server commands.

	// are we allowed to load this plugin now ?
	if (gpMetaUtilFuncs == nullptr || functionTable == nullptr || pMGlobals == nullptr ||
		pGamedllFuncs == nullptr || pGamedllFuncs->dllapi_table == nullptr)
		return false;
	if (now > Plugin_info.loadable)
	{
		LOG_CONSOLE(PLID, "%s: plugin NOT attaching (can't load plugin right now)", Plugin_info.name);
		LOG_MMERROR(PLID, "%s: plugin NOT attaching (can't load plugin right now)", Plugin_info.name);

		return false; // returning false prevents metamod from attaching this plugin
	}

	// keep track of the pointers to engine function tables metamod gives us
	gpMetaGlobals = pMGlobals;
	cmemcpy(functionTable, &gMetaFunctionTable, sizeof(metamod_funcs_t));
	gpGamedllFuncs = pGamedllFuncs;
	SetAmxxBotRunning(true);

	return true; // returning true enables metamod to attach this plugin
}

exportc int Meta_Detach(PLUG_LOADTIME now, PL_UNLOAD_REASON reason)
{
	// this function is called when metamod unloads the plugin. A basic check is made in order
	// to prevent unloading the plugin if its processing should not be interrupted.

	// is metamod allowed to unload the plugin?
	if (now > Plugin_info.unloadable)
	{
		LOG_CONSOLE(PLID, "%s: restart the server to unload registered engine commands (reason %d)", Plugin_info.name, reason);

		return false; // returning false prevents metamod from unloading this plugin
	}

	SetAmxxBotRunning(false);
	g_botManager->RemoveAll(); // kick all bots off this server

	return true;
}

exportc void Meta_Init(void)
{
	// this function is called by metamod, before any other interface functions. Purpose of this
	// function to give plugin a chance to determine is plugin running under metamod or not.

	g_isMetamod = true;
}

DLL_GIVEFNPTRSTODLL GiveFnptrsToDll(enginefuncs_t* functionTable, globalvars_t* pGlobals)
{
	// this is the very first function that is called in the game DLL by the engine. Its purpose
	// is to set the functions interfacing up, by exchanging the functionTable function list
	// along with a pointer to the engine's global variables structure pGlobals, with the game
	// DLL. We can there decide if we want to load the normal game DLL just behind our bot DLL,
	// or any other game DLL that is present, such as Will Day's metamod. Also, since there is
	// a known bug on Win32 platforms that prevent hook DLLs (such as our bot DLL) to be used in
	// single player games (because they don't export all the stuff they should), we may need to
	// build our own array of exported symbols from the actual game DLL in order to use it as
	// such if necessary. Nothing really bot-related is done in this function. The actual bot
	// initialization stuff will be done later, when we'll be certain to have a multilayer game.

	static struct ModSupport_t
	{
		char name[32];
		char linuxLib[32];
		char winLib[32];
		char desc[256];
		int modType;
	} s_supportedMods[] =
	{
		{ "cstrike", "cs_i386.so", "mp.dll", "Counter-Strike v1.6", CSVER_CSTRIKE },
		{ "cstrike", "cs.so", "mp.dll", "Counter-Strike v1.6 (Newer)", CSVER_CSTRIKE },
		{ "czero", "cs_i386.so", "mp.dll", "Counter-Strike: Condition Zero", CSVER_CZERO },
		{ "czero", "cs.so", "mp.dll", "Counter-Strike: Condition Zero (Newer)", CSVER_CZERO },
		{ "csv15", "cs_i386.so", "mp.dll", "CS 1.5 for Steam", CSVER_VERYOLD },
		{ "csdm", "cs_i386.so", "mp.dll", "CSDM for Windows", CSVER_VERYOLD },
		{ "cs13", "cs_i386.so", "mp.dll", "Counter-Strike v1.3", CSVER_VERYOLD }, // assume cs13 = cs15
		{ "retrocs", "rcs_i386.so", "rcs.dll", "Retro Counter-Strike", CSVER_VERYOLD },
		{ "valve", "hl.so", "hl.dll", "Half-Life", HALFLIFE },
		{ "gearbox", "opfor.so", "opfor.dll", "Half-Life: Opposing Force", HALFLIFE },
		{ "", "", "", "", HALFLIFE }
	};

	// get the engine functions from the engine...
	if (functionTable == nullptr || pGlobals == nullptr)
		return;
	g_engfuncs = *functionTable;
	g_pGlobals = pGlobals;

	ModSupport_t* knownMod = nullptr;
	char gameDLLName[256];

	for (int i = 0; s_supportedMods[i].name[0] != '\0'; i++)
	{
		ModSupport_t* mod = &s_supportedMods[i];

		if (cstrcmp(mod->name, GetModName()) == 0)
		{
			knownMod = mod;
			break;
		}
	}

	if (knownMod != nullptr)
	{
		g_gameVersion = knownMod->modType;

		if (g_isMetamod)
			return; // we should stop the attempt for loading the real gamedll, since metamod handle this for us

		snprintf(gameDLLName, sizeof(gameDLLName), "%s/dlls/%s", knownMod->name, IsLinux() ? knownMod->linuxLib : knownMod->winLib);
		g_gameLib = new(std::nothrow) Library(gameDLLName);

		if (IsLinux() && (g_gameLib == nullptr || !g_gameLib->IsLoaded()))
		{
			for (const ModSupport_t* mod = knownMod + 1; cstrcmp(mod->name, knownMod->name) == 0; ++mod)
			{
				char alternative[sizeof(gameDLLName)];
				snprintf(alternative, sizeof(alternative), "%s/dlls/%s", mod->name, mod->linuxLib);
				std::unique_ptr<Library> library(new(std::nothrow) Library(alternative));
				if (library && library->IsLoaded())
				{
					delete g_gameLib;
					g_gameLib = library.release();
					break;
				}
			}
		}

		if ((g_gameLib == nullptr || !g_gameLib->IsLoaded()) &&
			g_engfuncs.pfnLoadFileForMe != nullptr && g_engfuncs.pfnFreeFile != nullptr)
		{
			// try to extract the game dll out of the steam cache
			AddLogEntry(LOG_WARNING | LOG_IGNORE, "Trying to extract dll '%s' out of the steam cache", gameDLLName);

			int size = 0;
			uint8_t* buffer = (*g_engfuncs.pfnLoadFileForMe) (gameDLLName, &size);

			if (buffer)
			{
				if (size > 0)
				{
					CreatePath(FormatBuffer("%s/dlls", GetModName()));
					char temporary[sizeof(gameDLLName) + 4];
					snprintf(temporary, sizeof(temporary), "%s.tmp", gameDLLName);
					File fp(temporary, "wb");
					const bool written = fp.Write(buffer, size) == 1;
					const bool closed = fp.Close();
#ifdef PLATFORM_WIN32
					const bool installed = written && closed && MoveFileExA(temporary, gameDLLName, MOVEFILE_REPLACE_EXISTING);
#else
					const bool installed = written && closed && rename(temporary, gameDLLName) == 0;
#endif
					if (!installed)
					{
						remove(temporary);
						AddLogEntry(LOG_WARNING | LOG_IGNORE, "Could not install extracted game library '%s'", gameDLLName);
					}
				}

				FREE_FILE(buffer);
			}

			delete g_gameLib;
			g_gameLib = new(std::nothrow) Library(gameDLLName);
		}
	}
	else
		AddLogEntry(LOG_FATAL | LOG_IGNORE, "Mod that you has started, not supported by this bot (gamedir: %s)", GetModName());

	if (g_gameLib == nullptr || !g_gameLib->IsLoaded())
		return;

	g_funcPointers = (FuncPointers_t)g_gameLib->GetFunctionAddr("GiveFnptrsToDll");
	g_entityAPI = (EntityAPI_t)g_gameLib->GetFunctionAddr("GetEntityAPI");
	g_getNewEntityAPI = (NewEntityAPI_t)g_gameLib->GetFunctionAddr("GetNewDLLFunctions");
	g_serverBlendingAPI = (BlendAPI_t)g_gameLib->GetFunctionAddr("Server_GetBlendingInterface");

	if (g_funcPointers == nullptr || g_entityAPI == nullptr)
		return;

	static enginefuncs_t gameEngineFunctions;
	gameEngineFunctions = g_engfuncs;
	GetEngineFunctions(&gameEngineFunctions, nullptr);

	// give the engine functions to the other DLL...
	(*g_funcPointers) (&gameEngineFunctions, pGlobals);
}

DLL_ENTRYPOINT
{
	// dynamic library entry point, can be used for uninitialization stuff. NOT for initializing
	// anything because if you ever attempt to wander outside the scope of this function on a
	// DLL attach, LoadLibrary() will simply fail. And you can't do I/Os here either. Nice eh ?

	// dynamic library detaching ??
	if (DLL_DETACHING)
	{
	   FreeLibraryMemory(); // free everything that's freeable
	   if (g_gameLib != nullptr)
	   {
		   delete g_gameLib; // if dynamic link library of mod is load, free it
		   g_gameLib = nullptr;
	   }
	}

	DLL_RETENTRY; // the return data type is OS specific too
}

#define LINK_ENTITY(entityFunction) \
exportc void entityFunction (entvars_t *pev); \
\
void entityFunction (entvars_t *pev) \
{ \
	static EntityPtr_t funcPtr = nullptr; \
	\
	if (funcPtr == nullptr && g_gameLib != nullptr) \
		funcPtr = (EntityPtr_t) g_gameLib->GetFunctionAddr (#entityFunction); \
	\
	if (funcPtr == nullptr) \
		return; \
	\
	(*funcPtr) (pev); \
} \

// entities
LINK_ENTITY(bot)
LINK_ENTITY(DelayedUse)
LINK_ENTITY(ambient_generic)
LINK_ENTITY(ammo_338magnum)
LINK_ENTITY(ammo_357sig)
LINK_ENTITY(ammo_45acp)
LINK_ENTITY(ammo_50ae)
LINK_ENTITY(ammo_556nato)
LINK_ENTITY(ammo_556natobox)
LINK_ENTITY(ammo_57mm)
LINK_ENTITY(ammo_762nato)
LINK_ENTITY(ammo_9mm)
LINK_ENTITY(ammo_buckshot)
LINK_ENTITY(armoury_entity)
LINK_ENTITY(beam)
LINK_ENTITY(bodyque)
LINK_ENTITY(button_target)
LINK_ENTITY(cycler)
LINK_ENTITY(cycler_prdroid)
LINK_ENTITY(cycler_sprite)
LINK_ENTITY(cycler_weapon)
LINK_ENTITY(cycler_wreckage)
LINK_ENTITY(env_beam)
LINK_ENTITY(env_beverage)
LINK_ENTITY(env_blood)
LINK_ENTITY(env_bombglow)
LINK_ENTITY(env_bubbles)
LINK_ENTITY(env_debris)
LINK_ENTITY(env_explosion)
LINK_ENTITY(env_fade)
LINK_ENTITY(env_funnel)
LINK_ENTITY(env_global)
LINK_ENTITY(env_glow)
LINK_ENTITY(env_laser)
LINK_ENTITY(env_lightning)
LINK_ENTITY(env_message)
LINK_ENTITY(env_rain)
LINK_ENTITY(env_render)
LINK_ENTITY(env_shake)
LINK_ENTITY(env_shooter)
LINK_ENTITY(env_snow)
LINK_ENTITY(env_sound)
LINK_ENTITY(env_spark)
LINK_ENTITY(env_sprite)
LINK_ENTITY(fireanddie)
LINK_ENTITY(func_bomb_target)
LINK_ENTITY(func_breakable)
LINK_ENTITY(func_button)
LINK_ENTITY(func_buyzone)
LINK_ENTITY(func_conveyor)
LINK_ENTITY(func_door)
LINK_ENTITY(func_door_rotating)
LINK_ENTITY(func_escapezone)
LINK_ENTITY(func_friction)
LINK_ENTITY(func_grencatch)
LINK_ENTITY(func_guntarget)
LINK_ENTITY(func_healthcharger)
LINK_ENTITY(func_hostage_rescue)
LINK_ENTITY(func_illusionary)
LINK_ENTITY(func_ladder)
LINK_ENTITY(func_monsterclip)
LINK_ENTITY(func_mortar_field)
LINK_ENTITY(func_pendulum)
LINK_ENTITY(func_plat)
LINK_ENTITY(func_platrot)
LINK_ENTITY(func_pushable)
LINK_ENTITY(func_rain)
LINK_ENTITY(func_recharge)
LINK_ENTITY(func_rot_button)
LINK_ENTITY(func_rotating)
LINK_ENTITY(func_snow)
LINK_ENTITY(func_tank)
LINK_ENTITY(func_tankcontrols)
LINK_ENTITY(func_tanklaser)
LINK_ENTITY(func_tankmortar)
LINK_ENTITY(func_tankrocket)
LINK_ENTITY(func_trackautochange)
LINK_ENTITY(func_trackchange)
LINK_ENTITY(func_tracktrain)
LINK_ENTITY(func_train)
LINK_ENTITY(func_traincontrols)
LINK_ENTITY(func_vehicle)
LINK_ENTITY(func_vehiclecontrols)
LINK_ENTITY(func_vip_safetyzone)
LINK_ENTITY(func_wall)
LINK_ENTITY(func_wall_toggle)
LINK_ENTITY(func_water)
LINK_ENTITY(func_weaponcheck)
LINK_ENTITY(game_counter)
LINK_ENTITY(game_counter_set)
LINK_ENTITY(game_end)
LINK_ENTITY(game_player_equip)
LINK_ENTITY(game_player_hurt)
LINK_ENTITY(game_player_team)
LINK_ENTITY(game_score)
LINK_ENTITY(game_team_master)
LINK_ENTITY(game_team_set)
LINK_ENTITY(game_text)
LINK_ENTITY(game_zone_player)
LINK_ENTITY(gibshooter)
LINK_ENTITY(grenade)
LINK_ENTITY(hostage_entity)
LINK_ENTITY(info_bomb_target)
LINK_ENTITY(info_hostage_rescue)
LINK_ENTITY(info_intermission)
LINK_ENTITY(info_landmark)
LINK_ENTITY(info_map_parameters)
LINK_ENTITY(info_null)
LINK_ENTITY(info_player_deathmatch)
LINK_ENTITY(info_player_start)
LINK_ENTITY(info_target)
LINK_ENTITY(info_teleport_destination)
LINK_ENTITY(info_vip_start)
LINK_ENTITY(infodecal)
LINK_ENTITY(item_airtank)
LINK_ENTITY(item_antidote)
LINK_ENTITY(item_assaultsuit)
LINK_ENTITY(item_battery)
LINK_ENTITY(item_healthkit)
LINK_ENTITY(item_kevlar)
LINK_ENTITY(item_longjump)
LINK_ENTITY(item_security)
LINK_ENTITY(item_sodacan)
LINK_ENTITY(item_suit)
LINK_ENTITY(item_thighpack)
LINK_ENTITY(light)
LINK_ENTITY(light_environment)
LINK_ENTITY(light_spot)
LINK_ENTITY(momentary_door)
LINK_ENTITY(momentary_rot_button)
LINK_ENTITY(monster_hevsuit_dead)
LINK_ENTITY(monster_mortar)
LINK_ENTITY(monster_scientist)
LINK_ENTITY(multi_manager)
LINK_ENTITY(multisource)
LINK_ENTITY(path_corner)
LINK_ENTITY(path_track)
LINK_ENTITY(player)
LINK_ENTITY(player_loadsaved)
LINK_ENTITY(player_weaponstrip)
LINK_ENTITY(soundent)
LINK_ENTITY(spark_shower)
LINK_ENTITY(speaker)
LINK_ENTITY(target_cdaudio)
LINK_ENTITY(test_effect)
LINK_ENTITY(trigger)
LINK_ENTITY(trigger_auto)
LINK_ENTITY(trigger_autosave)
LINK_ENTITY(trigger_camera)
LINK_ENTITY(trigger_cdaudio)
LINK_ENTITY(trigger_changelevel)
LINK_ENTITY(trigger_changetarget)
LINK_ENTITY(trigger_counter)
LINK_ENTITY(trigger_endsection)
LINK_ENTITY(trigger_gravity)
LINK_ENTITY(trigger_hurt)
LINK_ENTITY(trigger_monsterjump)
LINK_ENTITY(trigger_multiple)
LINK_ENTITY(trigger_once)
LINK_ENTITY(trigger_push)
LINK_ENTITY(trigger_relay)
LINK_ENTITY(trigger_teleport)
LINK_ENTITY(trigger_transition)
LINK_ENTITY(weapon_ak47)
LINK_ENTITY(weapon_aug)
LINK_ENTITY(weapon_awp)
LINK_ENTITY(weapon_c4)
LINK_ENTITY(weapon_deagle)
LINK_ENTITY(weapon_elite)
LINK_ENTITY(weapon_famas)
LINK_ENTITY(weapon_fiveseven)
LINK_ENTITY(weapon_flashbang)
LINK_ENTITY(weapon_g3sg1)
LINK_ENTITY(weapon_galil)
LINK_ENTITY(weapon_glock18)
LINK_ENTITY(weapon_hegrenade)
LINK_ENTITY(weapon_knife)
LINK_ENTITY(weapon_m249)
LINK_ENTITY(weapon_m3)
LINK_ENTITY(weapon_m4a1)
LINK_ENTITY(weapon_mac10)
LINK_ENTITY(weapon_mp5navy)
LINK_ENTITY(weapon_p228)
LINK_ENTITY(weapon_p90)
LINK_ENTITY(weapon_scout)
LINK_ENTITY(weapon_sg550)
LINK_ENTITY(weapon_sg552)
LINK_ENTITY(weapon_shield)
LINK_ENTITY(weapon_shieldgun)
LINK_ENTITY(weapon_smokegrenade)
LINK_ENTITY(weapon_tmp)
LINK_ENTITY(weapon_ump45)
LINK_ENTITY(weapon_usp)
LINK_ENTITY(weapon_xm1014)
LINK_ENTITY(weaponbox)
LINK_ENTITY(world_items)
LINK_ENTITY(worldspawn)
LINK_ENTITY(weapon_crowbar)
LINK_ENTITY(monster_snark)
LINK_ENTITY(weapon_rpg)
LINK_ENTITY(weapon_9mmhandgun)
LINK_ENTITY(weapon_crossbow)
LINK_ENTITY(weapon_shotgun)
LINK_ENTITY(weapon_gauss)
LINK_ENTITY(weapon_egon)
LINK_ENTITY(weapon_hornetgun)
LINK_ENTITY(weapon_handgrenade)
LINK_ENTITY(weapon_snark)
