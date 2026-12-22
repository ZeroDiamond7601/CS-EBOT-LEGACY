#include <core.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <new>

namespace
{
struct Traffic
{
	unsigned visits{}, failures{};
	int lastFrom{-1};
};
Traffic traffic[Const_MaxWaypoints];
uint32 graphRevision{};
int searchesLeft = -1;
struct Watch
{
	bool enabled{}, firing{};
	int serial{};
	float next{};
};
Watch observers[33];

void Report(edict_t* player, const char* format, ...)
{
	char text[384];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	if (FNullEnt(player))
		ServerPrintNoTag("%s", text);
	else
		ClientPrint(player, print_console, "%s", text);
}

void ClearTraffic()
{
	graphRevision = g_waypoint->GetActiveGraphRevision();
	for (auto& item : traffic)
		item = Traffic{};
}

void ValidateRoutes(edict_t* player, bool humans)
{
	const int startFlag = humans ? WAYPOINT_COUNTER : WAYPOINT_TERRORIST;
	const int forbidden = humans ? WAYPOINT_ZOMBIEONLY : WAYPOINT_HUMANONLY;
	const char* name = humans ? "CT" : "T";
	struct RouteScratch
	{
		bool seen[Const_MaxWaypoints]{};
		int queue[Const_MaxWaypoints];
	};
	std::unique_ptr<RouteScratch> scratch(new (std::nothrow) RouteScratch);
	if (!scratch)
	{
		Report(player, "Insufficient memory for team route validation.");
		return;
	}
	auto& seen = scratch->seen;
	auto& queue = scratch->queue;
	int head = 0, tail = 0;
	for (int i = 0; i < g_numWaypoints; ++i)
	{
		const auto flags = g_waypoint->GetPath(i)->flags;
		if ((flags & startFlag) && !(flags & forbidden))
		{
			queue[tail++] = i;
			seen[i] = true;
		}
	}
	if (!tail)
	{
		Report(player, "%s has no team start flags. Route check unavailable.", name);
		return;
	}
	while (head < tail)
	{
		const auto* path = g_waypoint->GetPath(queue[head++]);
		for (int next : path->index)
		{
			if (!IsValidWaypoint(next) || seen[next] || (g_waypoint->GetPath(next)->flags & forbidden))
				continue;
			seen[next] = true;
			queue[tail++] = next;
		}
	}
	int missing = 0, camps = 0;
	for (int i = 0; i < g_numWaypoints; ++i)
	{
		const auto flags = g_waypoint->GetPath(i)->flags;
		if (seen[i] || (flags & forbidden))
			continue;
		const bool camp = (flags & (WAYPOINT_CAMP | WAYPOINT_ZMHMCAMP | WAYPOINT_HMCAMPMESH)) != 0;
		if (camp)
			++camps;
		if ((camp || missing < 5) && missing < 24)
			Report(player, "%s unreachable %s #%d", name, camp ? "camp" : "node", i);
		++missing;
	}
	Report(player, "%s directed routes: %d reachable, %d unreachable including %d camps", name, tail, missing, camps);
}

void DrawFindings(edict_t* player, bool jumps, bool failures)
{
	int found = 0, drawn = 0;
	unsigned peak = 1;
	for (int i = 0; i < g_numWaypoints; ++i)
		peak = (std::max)(peak, traffic[i].visits);
	for (int i = 0; i < g_numWaypoints; ++i)
	{
		const auto* node = g_waypoint->GetPath(i);
		if (!jumps)
		{
			const auto& item = traffic[i];
			if (!(failures ? item.failures : item.visits))
				continue;
			if (++found <= 16)
				Report(player, "#%d visits %u, failures %u, last failed from #%d", i, item.visits, item.failures, item.lastFrom);
			if (FNullEnt(player) || drawn >= 48 || (node->origin - player->v.origin).GetLengthSquared() > SquaredF(1024.0f))
				continue;
			const int heat = static_cast<int>(255.0f * item.visits / peak);
			const auto* source = failures ? g_waypoint->GetPath(item.lastFrom) : nullptr;
			engine->DrawLine(player, source ? source->origin : node->origin + Vector(0, 0, 48), node->origin,
				failures ? Color(255, 40, 0, 255) : Color(heat, 255 - heat, 40, 255), 9, 0, 0, 50, LINE_ARROW);
			++drawn;
			continue;
		}
		for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
		{
			const int next = node->index[slot];
			if (!(node->connectionFlags[slot] & PATHFLAG_JUMP) || !IsValidWaypoint(next))
				continue;
			const auto* target = g_waypoint->GetPath(next);
			TraceResult ground{};
			TraceHull(target->origin + Vector(0, 0, 2), target->origin - Vector(0, 0, 18), true,
				(target->flags & WAYPOINT_CROUCH) ? head_hull : human_hull, player, &ground);
			const bool missing = ground.fStartSolid || ground.fAllSolid || ground.flFraction >= 1 || ground.vecPlaneNormal.z < 0.7f;
			const bool fragile = !FNullEnt(ground.pHit) && (IsBreakable(ground.pHit) ||
				FClassnameIs(ground.pHit, "func_breakable") || PlatformExpiring(ground.pHit));
			if (!missing && !fragile)
				continue;
			if (++found <= 24)
				Report(player, "Jump #%d -> #%d: %s", i, next, missing ? "unsafe landing" : "breakable or expiring support");
			if (!FNullEnt(player) && drawn++ < 48)
				engine->DrawLine(player, node->origin, target->origin, Color(255, missing ? 0 : 170, 0, 255), 8, 0, 0, 50, LINE_ARROW);
		}
	}
	Report(player, "%d matching %s", found, jumps ? "jumps" : "waypoints");
}
}

void BeginPathFrame() { searchesLeft = 6; }
void EndPathFrame() { searchesLeft = -1; }
bool TakePathSearch()
{
	if (searchesLeft < 0)
		return true;
	if (searchesLeft == 0)
		return false;
	--searchesLeft;
	return true;
}

void ResetNavigationTools()
{
	for (auto& watch : observers)
		watch = Watch{};
	ClearTraffic();
}

void RecordNavigation(int node, int from, bool failed)
{
	if (graphRevision != g_waypoint->GetActiveGraphRevision())
		ClearTraffic();
	if (!IsValidWaypoint(node))
		return;
	if (failed)
	{
		++traffic[node].failures;
		traffic[node].lastFrom = from;
	}
	else
		++traffic[node].visits;
}

struct NavigationTools
{
	static void Fire(edict_t* player, Bot& bot, bool overlay)
	{
		const int id = bot.m_currentWeapon;
		const bool valid = id > 0 && id < Const_MaxWeapons;
		const int target = !FNullEnt(bot.m_enemy) ? ENTINDEX(bot.m_enemy) :
			bot.HasLiveBreakable() ? ENTINDEX(bot.m_breakableEntity) : 0;
		const auto& shot = bot.m_fire;
		const char* supply = bot.UnlimitedClip(id) ?
			(ebot_unlimited_clip.GetInt() == 1 ? "forced" : "detected") : "finite";
		char line[192];
		snprintf(line, sizeof(line),
			"#%d -> #%d | %.24s (%d)\nClip %d / reserve %d | %s\nAim %.3f / %.3f | reload %d\n%s | %s",
			ENTINDEX(bot.GetEntity()), target, valid && g_weaponDefs[id].className[0] ?
				g_weaponDefs[id].className : "unknown", id, valid ? bot.GetAmmoInClip() : 0, bot.GetAmmo(),
			supply, shot.alignment, shot.required, bot.m_isReloading, shot.mode,
			bot.m_isAlive ? shot.reason : "dead");
		if (overlay)
			ClientPrint(player, print_center, "%s", line);
		else
			Report(player, "%s", line);
	}

	static void Show(edict_t* player, Bot& bot, bool overlay)
	{
		char line[320];
		snprintf(line, sizeof(line), "Bot #%d | node %d -> %d | goal %d | order %d | blocker %d | reload %d\nSearches %u | deferred %u | visits %u | failed %u",
			ENTINDEX(bot.GetEntity()), bot.m_currentWaypointIndex, bot.m_navNode.Next(), bot.m_navNode.Last(),
			bot.m_order.id, bot.m_blockingHazard, bot.m_isReloading, bot.m_searches, bot.m_deferred, bot.m_visits, bot.m_failures);
		if (overlay)
			ClientPrint(player, print_center, "%s", line);
		else
			Report(player, "%s", line);
	}

	static void TestLink(edict_t* player)
	{
		const auto draft = g_waypoint->GetDraftStatus(player);
		const int from = draft.marked, to = draft.routeEnd;
		const Path* path = g_waypoint->GetActivePath(from);
		if (!draft.owned || !path || !g_waypoint->GetActivePath(to) ||
			std::find(path->index, path->index + Const_MaxPathIndex, to) == path->index + Const_MaxPathIndex)
		{
			Report(player, "Mark a route start and end connected by an active directed link.");
			return;
		}
		Bot* nearest = nullptr;
		float best = FLT_MAX;
		for (auto* bot : g_botManager->m_bots)
		{
			if (!bot || !bot->m_isAlive || bot->m_order.id || bot->m_kickPending || bot->m_notStarted)
				continue;
			const float distance = (bot->pev->origin - path->origin).GetLengthSquared();
			if (distance < best)
			{
				nearest = bot;
				best = distance;
			}
		}
		if (!nearest)
		{
			Report(player, "No live bot without an active order.");
			return;
		}
		auto& order = nearest->m_order;
		order.id = -1;
		order.testFrom = from;
		order.testTo = to;
		order.target = g_waypoint->GetActivePath(to)->origin;
		order.radius = 24.0f;
		order.deadline = engine->GetTime() + 30.0f;
		nearest->DeleteSearchNodes();
		Report(player, "Bot #%d testing #%d -> #%d. Results in server console.", ENTINDEX(nearest->GetEntity()), from, to);
	}
};

void UpdateNavigationTools()
{
	for (int slot = 1; slot <= engine->GetMaxClients() && slot < 33; ++slot)
	{
		auto& watch = observers[slot];
		if (!watch.enabled || watch.next > engine->GetTime())
			continue;
		auto* player = INDEXENT(slot);
		if (!player || player->free || player->serialnumber != watch.serial)
		{
			watch.enabled = false;
			continue;
		}
		watch.next = engine->GetTime() + (watch.firing ? 0.2f : 0.5f);
		if (!IsAlive(player) && player->v.iuser2 > 0 && player->v.iuser2 <= engine->GetMaxClients())
			if (auto* bot = g_botManager->GetBot(player->v.iuser2 - 1))
				(watch.firing ? NavigationTools::Fire : NavigationTools::Show)(player, *bot, true);
	}
}

void NavigationCommand(edict_t* player, const char* action)
{
	if (graphRevision != g_waypoint->GetActiveGraphRevision())
		ClearTraffic();
	if (!cstricmp(action, "stats"))
	{
		for (auto* bot : g_botManager->m_bots)
			if (bot)
				NavigationTools::Show(player, *bot, false);
		return;
	}
	const bool fire = !cstricmp(action, "fire");
	if (!cstricmp(action, "firestats") || (fire && FNullEnt(player)))
	{
		for (auto* bot : g_botManager->m_bots)
			if (bot)
				NavigationTools::Fire(player, *bot, false);
		return;
	}
	if ((fire || !cstricmp(action, "watch")) && !FNullEnt(player))
	{
		const int index = ENTINDEX(player);
		if (index < 1 || index > 32)
			return;
		auto& watch = observers[index];
		watch.enabled = !watch.enabled || watch.serial != player->serialnumber || watch.firing != fire;
		watch.firing = fire;
		watch.serial = player->serialnumber;
		watch.next = 0;
		Report(player, "%s overlay %s", fire ? "Firing" : "Navigation", watch.enabled ? "on" : "off");
		return;
	}
	if (!g_numWaypoints || !g_waypoint->GetActivePath(0))
	{
		Report(player, "No active graph.");
		return;
	}
	if (!cstricmp(action, "test") && !FNullEnt(player))
		NavigationTools::TestLink(player);
	else if (!cstricmp(action, "teams"))
	{
		ValidateRoutes(player, false);
		ValidateRoutes(player, true);
	}
	else if (!cstricmp(action, "jumps") || !cstricmp(action, "heat") || !cstricmp(action, "failures"))
		DrawFindings(player, !cstricmp(action, "jumps"), !cstricmp(action, "failures"));
	else
		Report(player, "ebot wp inspect <test|teams|jumps|heat|failures|watch|stats|fire|firestats>");
}
