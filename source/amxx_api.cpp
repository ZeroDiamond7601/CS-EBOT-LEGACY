#include <core.h>
#include <ebot_bridge.h>
#include <cmath>

using Amxx::Cell;
using Amxx::Vm;
using Api = EBotBridge::NativeId;
using EBotBridge::Event;

namespace
{
constexpr int MaxRememberedTasks = 16;
constexpr float CommandHold = 0.2f;
bool botRunning = false;
EBotBridge::Host bridge{};
void DropBridge();
int nextId = 0;
int NewId()
{
	nextId = nextId == INT_MAX ? 1 : nextId + 1;
	return nextId;
}

struct AvoidZone
{
	const Vm* owner{};
	int id{}, teams{};
	Vector center{};
	float radius{}, until{};
};
struct PlatformHint
{
	const Vm* owner{};
	int index{}, serial{};
	float until{};
};
AvoidZone zones[64];
PlatformHint hints[128];
int zoneCount = 0;
float nextOwnerCheck = 0.0f;
bool Loaded(const void* owner)
{
	return owner && (!bridge.findScript || bridge.findScript(static_cast<const Vm*>(owner)) >= 0);
}


Cell FloatCell(float value)
{
	Cell result;
	static_assert(sizeof(result) == sizeof(value), "Pawn uses 32-bit float cells");
	cmemcpy(&result, &value, sizeof(result));
	return result;
}

float CellFloat(Cell cell)
{
	float result;
	cmemcpy(&result, &cell, sizeof(result));
	return result;
}

Cell* PawnAddress(Vm* vm, Cell address, Cell cells)
{
	const Cell bytes = cells * static_cast<Cell>(sizeof(Cell));
	if (bridge.address == nullptr || vm == nullptr || address < 0 || address % sizeof(Cell) != 0 ||
		vm->stp < bytes || address > vm->stp - bytes ||
		(address < vm->stk && address + bytes > vm->hea))
		return nullptr;
	return bridge.address(vm, address);
}

bool ReadVector(Vm* vm, Cell address, Vector& value)
{
	const Cell* cells = PawnAddress(vm, address, 3);
	if (cells == nullptr)
		return false;
	const Vector position(CellFloat(cells[0]), CellFloat(cells[1]), CellFloat(cells[2]));
	if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z) ||
		cabsf(position.x) > 65536.0f || cabsf(position.y) > 65536.0f || cabsf(position.z) > 65536.0f)
		return false;
	value = position;
	return true;
}

edict_t* GameEntity(int index)
{
	if (!botRunning || g_pGlobals == nullptr || g_engfuncs.pfnPEntityOfEntIndex == nullptr ||
		index <= 0 || index >= g_pGlobals->maxEntities)
		return nullptr;
	edict_t* entity = INDEXENT(index);
	return entity != nullptr && !entity->free && !(entity->v.flags & FL_KILLME) ? entity : nullptr;
}

edict_t* GamePlayer(int index)
{
	if (index <= 0 || index > engine->GetMaxClients())
		return nullptr;
	edict_t* player = GameEntity(index);
	return IsValidPlayer(player) ? player : nullptr;
}

int LiveEntityIndex(edict_t* entity)
{
	return entity != nullptr && !entity->free && !(entity->v.flags & FL_KILLME) && !FNullEnt(entity) ? ENTINDEX(entity) : 0;
}

bool IsButton(edict_t* entity)
{
	return entity != nullptr && (FClassnameIs(entity, "func_button") || FClassnameIs(entity, "func_rot_button") ||
		FClassnameIs(entity, "momentary_rot_button") || FClassnameIs(entity, "button_target"));
}

enum class Process
{
	Default, Pause, DestroyBreakable, ThrowHE, ThrowFB, ThrowSM, Blind, UseButton,
	Override, Camp, Plant, Defuse, Escape, Attack, Pickup
};

Process TaskProcess(BotTask task)
{
	switch (task)
	{
	case TASK_PAUSE: return Process::Pause;
	case TASK_DESTROYBREAKABLE: return Process::DestroyBreakable;
	case TASK_THROWHEGRENADE: return Process::ThrowHE;
	case TASK_THROWFBGRENADE: return Process::ThrowFB;
	case TASK_THROWSMGRENADE: return Process::ThrowSM;
	case TASK_BLINDED: return Process::Blind;
	case TASK_AMXX_USEBUTTON: return Process::UseButton;
	case TASK_AMXX_OVERRIDE: return Process::Override;
	case TASK_CAMP:
	case TASK_GOINGFORCAMP: return Process::Camp;
	case TASK_PLANTBOMB: return Process::Plant;
	case TASK_DEFUSEBOMB: return Process::Defuse;
	case TASK_ESCAPEFROMBOMB: return Process::Escape;
	case TASK_FIGHTENEMY: return Process::Attack;
	case TASK_PICKUPITEM: return Process::Pickup;
	default: return Process::Default;
	}
}


}

void SetAmxxBotRunning(bool running)
{
	botRunning = running;
	if (!running)
		DropBridge();
}

void ResetBridgeNavigation()
{
	for (auto& zone : zones)
		zone = AvoidZone{};
	for (auto& hint : hints)
		hint = PlatformHint{};
	zoneCount = 0;
	nextOwnerCheck = 0.0f;
}

bool BridgeOwnerGone(const void* owner)
{
	return owner && !Loaded(owner);
}

bool HasAvoidZones() { return zoneCount > 0; }

void UpdateBridgeNavigation()
{
	const float now = engine->GetTime();
	if (now < nextOwnerCheck)
		return;
	nextOwnerCheck = now + 0.25f;
	PrunePluginLasers();
	PrunePluginRules();
	zoneCount = 0;
	for (auto& zone : zones)
	{
		if (zone.id && (zone.until <= now || !Loaded(zone.owner)))
			zone = AvoidZone{};
		if (zone.id)
			++zoneCount;
	}
	for (auto& hint : hints)
	{
		if (!hint.index)
			continue;
		const auto* platform = GameEntity(hint.index);
		if (!platform || platform->serialnumber != hint.serial || !Loaded(hint.owner))
			hint = PlatformHint{};
	}
}

bool ZoneBlocks(const Vector& from, const Vector& to, int teams)
{
	if (!zoneCount)
		return false;
	const Vector segment = to - from;
	const float length = segment.GetLengthSquared();
	for (const auto& zone : zones)
	{
		if (!(zone.teams & teams) || zone.until <= engine->GetTime())
			continue;
		const Vector delta = zone.center - from;
		const float radius = SquaredF(zone.radius);
		if (delta.GetLengthSquared() <= radius && (zone.center - to).GetLengthSquared() > delta.GetLengthSquared())
			continue; // allow escape
		const float t = length > 0 ? cclampf((delta | segment) / length, 0.0f, 1.0f) : 0.0f;
		if ((delta - segment * t).GetLengthSquared() <= radius)
			return true;
	}
	return false;
}

bool PlatformExpiring(edict_t* entity, float horizon)
{
	if (FNullEnt(entity))
		return false;
	const int index = ENTINDEX(entity);
	for (const auto& hint : hints)
		if (hint.index == index && hint.serial == entity->serialnumber && hint.until <= engine->GetTime() + horizon)
			return true;
	return false;
}

void Bot::FinishOrder(int result)
{
	if (!m_order.id)
		return;
	if (m_order.owner && bridge.emit)
		m_results.Push(OrderResult{m_order.id, result});
	else if (!m_order.owner)
	{
		const char* results[] = {"unknown", "reached", "timed out", "blocked or rejected", "cancelled", "replaced"};
		ServerPrintNoTag("Link test #%d -> #%d: %s", m_order.testFrom, m_order.testTo, results[result]);
	}
	m_order = MoveOrder{};
	DeleteSearchNodes();
}

void Bot::UpdateOrder()
{
	if (!m_order.id)
		return;
	if ((m_order.owner && !Loaded(m_order.owner)) || !IsAlive(GetEntity()))
	{
		FinishOrder(4);
		return;
	}
	if (m_order.follow.index)
	{
		auto* target = m_order.follow.Resolve();
		if (!target || (IsValidPlayer(target) && !IsAlive(target)))
		{
			FinishOrder(4);
			return;
		}
		m_order.target = GetEntityOrigin(target);
	}
	if (engine->GetTime() >= m_order.deadline)
		FinishOrder(2);
	else if (!m_order.follow.index && (m_order.target - pev->origin).GetLengthSquared() <= SquaredF(m_order.radius) &&
		(m_order.testTo < 0 || (m_order.testingLink && IsOnFloor())))
		FinishOrder(1);
}

bool Bot::NavigateOrder()
{
	if (!m_order.id || m_script.pathPaused || m_isUsingGrenade)
		return false;
	const auto task = GetCurrentTaskID();
	if (task == TASK_DEFUSEBOMB || task == TASK_PLANTBOMB || task == TASK_DESTROYBREAKABLE ||
		task == TASK_ESCAPEFROMBOMB || task == TASK_AMXX_OVERRIDE || task == TASK_BLINDED)
		return false;
	const float now = engine->GetTime();
	const Vector delta = m_order.target - pev->origin;
	if ((m_order.testTo < 0 || m_order.testingLink) && delta.GetLengthSquared() <= SquaredF(m_order.radius))
	{
		m_moveSpeed = m_strafeSpeed = 0;
		return true;
	}
	if (m_order.testTo >= 0 && (!IsValidWaypoint(m_order.testTo) ||
		(m_order.testFrom >= 0 && !IsValidWaypoint(m_order.testFrom))))
	{
		FinishOrder(4);
		return false;
	}
	if (m_order.testTo >= 0 && !m_order.testingLink &&
		(pev->origin - g_waypoint->GetPath(m_order.testFrom)->origin).GetLengthSquared() < SquaredF(24.0f))
	{
		const int from = m_order.testFrom;
		DeleteSearchNodes();
		ChangeWptIndex(from);
		if (!m_navNode.Add(from) || !m_navNode.Add(m_order.testTo))
		{
			FinishOrder(3);
			return true;
		}
		m_order.destination = m_order.testTo;
		m_order.testingLink = true;
		if (!HeadTowardWaypoint())
			FinishOrder(3);
		return true;
	}
	if (m_order.testingLink && m_navNode.IsEmpty())
	{
		FinishOrder(3);
		return false;
	}
	if (m_order.testTo < 0 && delta.GetLengthSquared() <= SquaredF(96.0f) &&
		!ZoneBlocks(pev->origin, m_order.target, LaserTeamMask()) &&
		g_waypoint->IsNodeReachable(pev->origin, m_order.target))
	{
		m_destOrigin = m_order.target;
		m_aimFlags |= AIM_NAVPOINT;
		return true;
	}
	if (now >= m_order.nextPlan && (m_navNode.IsEmpty() || m_order.follow.index))
	{
		m_order.nextPlan = now + 0.5f;
		const int goal = m_order.testFrom >= 0 ? m_order.testFrom : g_waypoint->FindNearestInCircle(m_order.target, 512.0f);
		const int start = IsValidWaypoint(m_currentWaypointIndex) ? m_currentWaypointIndex :
			g_waypoint->FindNearestInCircle(pev->origin, 512.0f);
		if (!IsValidWaypoint(start) || !IsValidWaypoint(goal))
		{
			FinishOrder(3);
			return false;
		}
		if (m_navNode.IsEmpty() || m_order.destination != goal)
		{
			m_order.destination = goal;
			DeleteSearchNodes();
			FindShortestPath(start, goal);
			if (m_safety.unreachable.from == start && m_safety.unreachable.to == goal &&
				m_safety.unreachable.until > now)
			{
				FinishOrder(3);
				return false;
			}
		}
	}
	m_aimFlags |= AIM_NAVPOINT;
	if (m_navNode.IsEmpty())
		m_moveSpeed = m_strafeSpeed = 0;
	else
		DoWaypointNav();
	return true;
}

void Bot::EmitAmxxEvents()
{
	if (!bridge.emit)
		return;

	edict_t* const entity = GetEntity();
	const int index = ENTINDEX(entity);
	const bool alive = IsAlive(entity);
	const bool spawned = alive && (!m_scriptEvents.wasAlive || m_scriptEvents.spawnPending);
	const bool stuck = alive && (m_localNavigation.active ? m_localNavigation.stuckSince > 0.0f : m_isStuck);
	const bool becameStuck = stuck && !m_scriptEvents.wasStuck;
	const int process = static_cast<int>(TaskProcess(m_tasks.IsEmpty() ? TASK_NORMAL : m_tasks.Last().id));
	const int previous = m_scriptEvents.process;
	m_scriptEvents.wasAlive = alive;
	m_scriptEvents.wasStuck = stuck;
	m_scriptEvents.process = process;
	if (alive)
		m_scriptEvents.spawnPending = false;

	// Forwards may change bot state or kick the bot during the callback.
	if (spawned)
		bridge.emit(Event::Spawn, index, 0, 0, nullptr);
	if (!m_kickPending && g_botManager->GetBot(entity) == this && process != previous &&
		bridge.emit)
		bridge.emit(Event::Process, index, previous, process, nullptr);
	if (!m_kickPending && g_botManager->GetBot(entity) == this && becameStuck &&
		bridge.emit)
		bridge.emit(Event::Stuck, index, 0, 0, nullptr);
	if (!bridge.emit || m_kickPending || g_botManager->GetBot(entity) != this)
		return;
	const bool ready = alive && !m_notStarted && m_isAlive;
	const bool becameReady = ready && !m_scriptEvents.ready;
	m_scriptEvents.ready = ready;
	const int target = alive && HasLiveBreakable() ? LiveEntityIndex(m_breakableEntity) : 0;
	const int old = m_scriptEvents.breakable;
	m_scriptEvents.breakable = target;
	const bool hazardChanged = m_blockingHazard != m_scriptEvents.hazard || m_hazardAction != m_scriptEvents.action;
	m_scriptEvents.hazard = m_blockingHazard;
	m_scriptEvents.action = m_hazardAction;
	const auto valid = [&]() { return bridge.emit && !m_kickPending && g_botManager->GetBot(entity) == this; };
	if (becameReady && valid())
		bridge.emit(Event::Ready, index, 0, 0, nullptr);
	if (target != old && valid())
		bridge.emit(Event::Breakable, index, old, target, nullptr);
	if (hazardChanged && m_hazardAction && valid())
		bridge.emit(Event::Hazard, index, m_blockingHazard, m_hazardAction, nullptr);
	if (m_rejectReason && valid())
	{
		Cell point[] = {FloatCell(m_rejectedLanding.x), FloatCell(m_rejectedLanding.y), FloatCell(m_rejectedLanding.z)};
		const int reason = m_rejectReason;
		m_rejectReason = 0;
		bridge.emit(Event::Jump, index, reason, 0, point);
	}
	if (m_reloadEvent && valid())
	{
		const int event = m_reloadEvent;
		m_reloadEvent = 0;
		if (event >= 1 && event <= 3)
			bridge.emit(static_cast<Event>(static_cast<unsigned>(Event::ReloadStarted) + event - 1),
				index, m_currentWeapon, 0, nullptr);
	}
	// Detach each result before calling Pawn. A callback can replace another order.
	for (int remaining = m_results.GetElementNumber(); remaining && valid() && !m_results.IsEmpty(); --remaining)
	{
		const auto result = m_results[0];
		m_results.RemoveAt(0);
		bridge.emit(Event::Goal, index, result.id, result.result, nullptr);
	}
}

bool IsAmxxUserIgnored(edict_t* entity)
{
	if (bridge.address == nullptr)
		return false;
	const int index = LiveEntityIndex(entity);
	if (index <= 0 || index > engine->GetMaxClients())
		return false;
	const Clients& client = g_clients[index - 1];
	return client.ent == entity && client.serial == entity->serialnumber && (client.flags & CFLAG_AMXX_IGNORED);
}

edict_t* Bot::ScriptEntity::Resolve() const
{
	edict_t* entity = GameEntity(index);
	return entity != nullptr && entity->serialnumber == serial ? entity : nullptr;
}

void Bot::ScriptEntity::Set(edict_t* entity)
{
	index = LiveEntityIndex(entity);
	serial = index != 0 ? entity->serialnumber : 0;
}

void Bot::UpdateScriptControls()
{
	const float now = engine->GetTime();
	while (!m_tasks.IsEmpty() && m_tasks.Last().scripted && m_tasks.Last().time <= now)
		TaskComplete();

	if (m_script.enemy.index != 0 && m_script.enemy.Resolve() == nullptr)
	{
		// The edict table keeps its storage after an entity slot is freed or reused.
		edict_t* previous = m_script.enemy.index < g_pGlobals->maxEntities ? INDEXENT(m_script.enemy.index) : nullptr;
		if (m_enemy == previous)
			SetEnemy(nullptr);
		if (m_lastEnemy == previous)
			SetLastEnemy(nullptr);
		m_script.enemy = ScriptEntity{};
	}
	if (m_enemy != nullptr && (IsAmxxUserIgnored(m_enemy) || !AllowsEntityBreakableRule(m_enemy)))
		SetEnemy(nullptr);
	if (m_lastEnemy != nullptr && (IsAmxxUserIgnored(m_lastEnemy) || !AllowsEntityBreakableRule(m_lastEnemy)))
		SetLastEnemy(nullptr);
}

void Bot::ApplyScriptAim()
{
	const float now = engine->GetTime();
	if (m_script.lookAround)
	{
		m_script.lookAround = false;
		m_aimStopTime = 0.0f;
		if (!m_localNavigation.active)
			ChooseAimDirection();
		else if (m_enemy == nullptr)
		{
			MakeVectors(pev->v_angle);
			m_lookAt = EyePosition() + g_pGlobals->v_forward * 96.0f;
		}
	}
	if (m_script.aimUntil > now)
	{
		m_lookAt = m_script.aim;
		m_lookAtCache = m_lookAt;
	}
	if (m_script.firePending)
	{
		m_script.firePending = false;
		FireWeapon(m_script.fireDistance);
	}
}

void Bot::ApplyScriptMovement(float& forward, float& strafe, int& buttons)
{
	extern ConVar ebot_stopbots;
	if (!m_isAlive || m_notStarted || ebot_stopbots.GetBool() || m_script.moveUntil <= engine->GetTime())
		return;
	const Vector delta = m_script.moveAway ? pev->origin - m_script.move : m_script.move - pev->origin;
	const Vector direction = delta.Normalize2D();
	forward = strafe = 0.0f;
	buttons &= ~(IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT);
	if (delta.GetLengthSquared2D() < SquaredF(4.0f) ||
		(m_script.checkStuck && !CanStepLocally(direction, cminf(delta.GetLength2D(), 32.0f))))
		return;

	MakeVectors(Vector(0.0f, m_moveAngles.y, 0.0f));
	forward = (direction | g_pGlobals->v_forward) * pev->maxspeed;
	strafe = (direction | g_pGlobals->v_right) * pev->maxspeed;
	buttons |= forward > 0.0f ? IN_FORWARD : (forward < 0.0f ? IN_BACK : 0);
	buttons |= strafe > 0.0f ? IN_MOVERIGHT : (strafe < 0.0f ? IN_MOVELEFT : 0);
}

void Bot::UseScriptButton()
{
	edict_t* button = m_script.entity.Resolve();
	if (!IsButton(button))
	{
		TaskComplete();
		return;
	}
	m_destOrigin = GetEntityOrigin(button);
	m_entity = m_destOrigin;
	m_aimFlags |= AIM_ENTITY;
	if ((m_destOrigin - EyePosition()).GetLengthSquared() <= SquaredF(64.0f))
	{
		m_moveSpeed = m_strafeSpeed = 0.0f;
		m_moveToGoal = m_checkTerrain = false;
		if (!(pev->oldbuttons & IN_USE) &&
			GetShootingConeDeviation(GetEntity(), &m_destOrigin) >= 0.90f)
		{
			TraceResult trace{};
			TraceLine(EyePosition(), m_destOrigin, false, GetEntity(), &trace);
			if (trace.pHit == button)
			{
				pev->button |= IN_USE;
				TaskComplete();
			}
		}
	}
}

bool Bot::RunLocalScriptProcess()
{
	if (m_tasks.IsEmpty() || !m_tasks.Last().scripted)
		return false;
	const TaskItem task = m_tasks.Last();
	const float now = engine->GetTime();
	Vector approach{};
	float approachRange = 0.0f;
	switch (task.id)
	{
	case TASK_PAUSE:
	case TASK_BLINDED:
		m_localNavigation.moveDirection = nullvec;
		return true;
	case TASK_AMXX_OVERRIDE:
		m_localNavigation.moveDirection = nullvec;
		if (task.defaultChecks)
			ScanLocalOpponents(now);
		if (task.defaultLook && IsLocalOpponent(m_enemy) && m_enemy->serialnumber == m_localNavigation.enemySerial)
		{
			m_lookAt = m_enemyOrigin;
			TryFire((!m_isZombieBot || IsOnAttackDistance(m_enemy, 72.0f)) && AimReady(m_lookAt));
		}
		return true;
	case TASK_AMXX_USEBUTTON:
		UseScriptButton();
		if (IsButton(m_script.entity.Resolve()))
		{
			m_lookAt = m_entity;
			approach = m_entity;
			approachRange = 48.0f;
		}
		break;
	case TASK_DESTROYBREAKABLE:
		if (!HasLiveBreakable())
		{
			m_localNavigation.moveDirection = nullvec;
			TaskComplete();
			return true;
		}
		m_lookAt = m_breakable;
		if (m_isZombieBot || m_currentWeapon == WEAPON_KNIFE)
		{
			approach = m_breakable;
			approachRange = 40.0f;
		}
		TryFire(AimReady(m_lookAt));
		break;
	default:
		return false;
	}
	m_localNavigation.moveDirection = nullvec;
	if (approachRange > 0.0f)
	{
		const Vector delta = approach - pev->origin;
		const Vector direction = delta.Normalize2D();
		if (delta.GetLengthSquared2D() > SquaredF(approachRange) && CanStepLocally(direction, 24.0f))
			m_localNavigation.moveDirection = direction;
	}
	return true;
}

struct AmxxBotApi
{
	static int CampWaypoint(Bot& bot)
	{
		if (IsZombieMode() && IsValidWaypoint(bot.m_zhCampPointIndex))
			return bot.m_zhCampPointIndex;
		const TaskItem& task = *bot.GetCurrentTask();
		if (TaskProcess(task.id) != Process::Camp)
			return -1;
		if (IsValidWaypoint(task.data))
			return task.data;
		return IsValidWaypoint(bot.m_currentWaypointIndex) ? bot.m_currentWaypointIndex : -1;
	}

	static edict_t* Enemy(Bot& bot)
	{
		for (edict_t* entity : {bot.m_enemy, bot.m_lastEnemy, bot.m_script.enemy.Resolve()})
		{
			if (IsCurrentEnemy(bot, entity))
				return entity;
		}
		return nullptr;
	}

	static bool IsCurrentEnemy(Bot& bot, edict_t* entity)
	{
		const int index = LiveEntityIndex(entity);
		return index != 0 && IsAlive(entity) && !IsAmxxUserIgnored(entity) &&
			bot.AllowsEntityBreakableRule(entity) &&
			(index != bot.m_script.enemy.index || bot.m_script.enemy.serial == entity->serialnumber);
	}

	static edict_t* Entity(Bot& bot)
	{
		edict_t* entity = bot.m_script.entity.Resolve();
		if (entity != nullptr)
			return entity;
		return bot.HasLiveBreakable() ? bot.m_breakableEntity :
			(LiveEntityIndex(bot.m_pickupItem) != 0 ? bot.m_pickupItem : nullptr);
	}

	static bool IsFriend(Bot& bot, edict_t* player)
	{
		return player != bot.GetEntity() && IsValidPlayer(player) && IsAlive(player) &&
			!IsAmxxUserIgnored(player) && GetTeam(player) == bot.m_team;
	}

	static bool Sees(Bot& bot, edict_t* target)
	{
		return LiveEntityIndex(target) != 0 && bot.m_isAlive &&
			bot.IsInViewCone(GetEntityOrigin(target)) && bot.EntityIsVisible(GetEntityOrigin(target));
	}

	static edict_t* Friend(Bot& bot, bool visibleOnly)
	{
		edict_t* friendly = bot.m_script.friendly.Resolve();
		if (IsFriend(bot, friendly) && (!visibleOnly || Sees(bot, friendly)))
			return friendly;
		if (IsFriend(bot, bot.m_targetEntity) && (!visibleOnly || Sees(bot, bot.m_targetEntity)))
			return bot.m_targetEntity;

		float bestDistance = FLT_MAX;
		for (Clients& client : g_clients)
		{
			edict_t* candidate = client.ent;
			if (!(client.flags & CFLAG_ALIVE) || !IsFriend(bot, candidate))
				continue;
			const float distance = (candidate->v.origin - bot.pev->origin).GetLengthSquared();
			if (distance < bestDistance && Sees(bot, candidate))
			{
				bestDistance = distance;
				friendly = candidate;
			}
		}
		if (bestDistance != FLT_MAX)
		{
			bot.m_script.friendly.Set(friendly);
			return friendly;
		}
		return nullptr;
	}

	static Cell Distance(Bot& bot, edict_t* entity)
	{
		return FloatCell(entity != nullptr ? (GetEntityOrigin(entity) - bot.pev->origin).GetLength() : 0.0f);
	}

	static const TaskItem* RememberedTask(Bot& bot)
	{
		for (int index = bot.m_tasks.GetElementNumber() - 2; index >= 0; --index)
		{
			const TaskItem& task = bot.m_tasks[index];
			if (task.resume && (!task.scripted || task.time > engine->GetTime()))
				return &task;
		}
		return nullptr;
	}

	static float Remaining(const TaskItem* task)
	{
		return task != nullptr && task->time < FLT_MAX ? cmaxf(0.0f, task->time - engine->GetTime()) : 0.0f;
	}

	static bool StartProcess(Bot& bot, Cell requested, bool remember, float duration, bool force,
		int overrideId = 0, bool look = true, bool checks = true)
	{
		if (!bot.m_isAlive || requested < static_cast<Cell>(Process::Default) ||
			requested > static_cast<Cell>(Process::Pickup) || !std::isfinite(duration) ||
			duration < 0.0f || duration > 86400.0f)
			return false;
		const Process process = static_cast<Process>(requested);
		TaskItem task{TASK_NORMAL, 200.0f, -1, duration > 0.0f ? engine->GetTime() + duration : FLT_MAX,
			true, true, overrideId, look, checks};
		edict_t* breakable = nullptr;
		Vector throwAt{};
		const bool hasWaypoints = g_numWaypoints > 0;
		switch (process)
		{
		case Process::Default:
			break;
		case Process::Pause:
			if (!force && (bot.IsOnLadder() || bot.IsInWater()))
				return false;
			task.id = TASK_PAUSE;
			break;
		case Process::DestroyBreakable:
			breakable = Entity(bot);
			if (!bot.CanAttackBreakable(breakable, true) || IsValidPlayer(breakable))
				return false;
			task.id = TASK_DESTROYBREAKABLE;
			break;
		case Process::ThrowHE:
		case Process::ThrowFB:
		case Process::ThrowSM:
		{
			const int weapon = process == Process::ThrowHE ? WEAPON_HEGRENADE :
				(process == Process::ThrowFB ? WEAPON_FBGRENADE : WEAPON_SMGRENADE);
			edict_t* target = Enemy(bot);
			if (target == nullptr)
				target = bot.m_script.entity.Resolve();
			if (g_gameVersion == HALFLIFE || !hasWaypoints || target == nullptr ||
				(!force && !(bot.pev->weapons & (1 << weapon))))
				return false;
			throwAt = GetEntityOrigin(target);
			task.id = process == Process::ThrowHE ? TASK_THROWHEGRENADE :
				(process == Process::ThrowFB ? TASK_THROWFBGRENADE : TASK_THROWSMGRENADE);
			break;
		}
		case Process::Blind:
			task.id = TASK_BLINDED;
			break;
		case Process::UseButton:
			if (!IsButton(bot.m_script.entity.Resolve()))
				return false;
			task.id = TASK_AMXX_USEBUTTON;
			break;
		case Process::Override:
			task.id = TASK_AMXX_OVERRIDE;
			break;
		case Process::Camp:
			task.data = CampWaypoint(bot);
			if (task.data < 0)
			{
				const int flags = IsZombieMode() ? WAYPOINT_ZMHMCAMP | WAYPOINT_HMCAMPMESH : WAYPOINT_CAMP;
				task.data = g_waypoint->FindNearest(bot.pev->origin, 4096.0f, flags, bot.GetEntity());
			}
			if (!IsValidWaypoint(task.data) || (!force && !bot.CampingAllowed()))
				return false;
			task.id = TASK_GOINGFORCAMP;
			break;
		case Process::Plant:
			if (g_gameVersion == HALFLIFE || !hasWaypoints || (!force && (bot.m_team != TEAM_TERRORIST ||
				!(bot.pev->weapons & (1 << WEAPON_C4)) || !bot.m_inBombZone)))
				return false;
			task.id = TASK_PLANTBOMB;
			break;
		case Process::Defuse:
			if (g_gameVersion == HALFLIFE || !hasWaypoints || !g_bombPlanted || (!force && bot.m_team != TEAM_COUNTER))
				return false;
			task.id = TASK_DEFUSEBOMB;
			break;
		case Process::Escape:
			if (!hasWaypoints || !g_bombPlanted)
				return false;
			task.id = TASK_ESCAPEFROMBOMB;
			break;
		case Process::Attack:
			if (!force && Enemy(bot) == nullptr)
				return false;
			task.id = TASK_FIGHTENEMY;
			break;
		case Process::Pickup:
			if (!hasWaypoints || LiveEntityIndex(bot.m_pickupItem) == 0)
				return false;
			task.id = TASK_PICKUPITEM;
			break;
		}

		// Repeating the same request refreshes it without growing the task stack.
		const int startCount = bot.m_tasks.GetElementNumber();
		const bool refresh = startCount > 0 && bot.m_tasks.Last().scripted &&
			TaskProcess(bot.m_tasks.Last().id) == process && bot.m_tasks.Last().overrideId == overrideId;
		if (refresh)
			bot.m_tasks.Last() = task;
		else if ((remember && startCount >= MaxRememberedTasks) || !bot.m_tasks.Push(task))
			return false;
		else if (remember && startCount > 0)
			bot.m_tasks[startCount - 1].resume = true;
		if (!remember && bot.m_tasks.GetElementNumber() > 1)
			bot.m_tasks.RemoveAt(0, bot.m_tasks.GetElementNumber() - 1);

		if (process != Process::Override && !refresh)
			bot.DeleteSearchNodes();
		if (breakable != nullptr)
			bot.SetBreakableTarget(breakable, GetEntityOrigin(breakable), true);
		if (process == Process::ThrowHE || process == Process::ThrowFB || process == Process::ThrowSM)
			bot.m_throw = throwAt;
		if (process == Process::Camp)
			bot.m_campposition = g_waypoint->GetPath(task.data)->origin;
		if (process == Process::Attack && bot.m_enemy == nullptr)
			bot.SetEnemy(Enemy(bot));
		return true;
	}

	static bool SetTarget(Api api, Bot& bot, Cell index)
	{
		edict_t* target = GameEntity(index);
		if (index != 0 && (target == nullptr || target == bot.GetEntity()))
			return false;
		switch (api)
		{
		case Api::ebot_set_enemy:
			if (target != nullptr && (!IsAlive(target) || IsAmxxUserIgnored(target) ||
				!bot.AllowsEntityBreakableRule(target) || GetTeam(target) == bot.m_team))
				return false;
			bot.m_script.enemy.Set(target);
			bot.SetEnemy(target);
			bot.SetLastEnemy(target);
			if (target != nullptr)
				bot.m_enemyOrigin = GetEntityOrigin(target);
			return true;
		case Api::ebot_set_entity:
			bot.m_script.entity.Set(target);
			return true;
		case Api::ebot_set_friend:
			if (target != nullptr && !IsFriend(bot, target))
				return false;
			bot.m_script.friendly.Set(target);
			return true;
		default:
			return false;
		}
	}

	static Cell PlayerCall(Api id, Cell index, bool value)
	{
		edict_t* player = GamePlayer(index);
		if (player == nullptr)
			return id == Api::ebot_get_user_waypoint ? -1 : 0;
		switch (id)
		{
		case Api::ebot_set_ignore_user:
		{
			Clients& client = g_clients[index - 1];
			if (client.ent != player || client.serial != player->serialnumber)
			{
				if (!value)
					return 1;
				client = Clients{};
				client.ent = player;
				client.serial = player->serialnumber;
				client.index = index - 1;
				client.wpIndex = client.wpIndex2 = -1;
			}
			if (value)
				client.flags |= CFLAG_AMXX_IGNORED;
			else
				client.flags &= ~CFLAG_AMXX_IGNORED;
			return 1;
		}
		case Api::ebot_is_user_ignored: return IsAmxxUserIgnored(player);
		case Api::ebot_is_user_owner: return HasEBotAdminAccess(player);
		case Api::ebot_is_user_alive: return IsAlive(player);
		case Api::ebot_get_user_waypoint: return GetEntityWaypoint(player);
		case Api::ebot_is_user_in_game:
		{
			const Clients& client = g_clients[index - 1];
			return client.ent == player && client.serial == player->serialnumber && (client.flags & CFLAG_USED);
		}
		default: return 0;
		}
	}

	static Cell WaypointField(Api id, Vm* vm, Cell* args)
	{
		const Path* node = g_waypoint->GetPath(args[1]);
		if (node == nullptr)
			return 0;
		Cell* output = PawnAddress(vm, args[2], id == Api::ebot_get_waypoint_origin ? 3 : 1);
		if (output == nullptr)
			return 0;
		switch (id)
		{
		case Api::ebot_get_waypoint_origin:
			output[0] = FloatCell(node->origin.x);
			output[1] = FloatCell(node->origin.y);
			output[2] = FloatCell(node->origin.z);
			break;
		case Api::ebot_get_waypoint_flags: *output = static_cast<Cell>(node->flags); break;
		case Api::ebot_get_waypoint_radius: *output = node->radius; break;
		case Api::ebot_get_waypoint_mesh: *output = node->mesh; break;
		case Api::ebot_get_waypoint_gravity: *output = FloatCell(node->gravity); break;
		case Api::ebot_get_waypoint_connections:
		case Api::ebot_get_waypoint_con_flags:
			if (args[3] < 0 || args[3] >= Const_MaxPathIndex)
				return 0;
			*output = id == Api::ebot_get_waypoint_connections ? node->index[args[3]] : node->connectionFlags[args[3]];
			break;
		default: return 0;
		}
		return 1;
	}

	static Cell WaypointSearch(Api id, Vm* vm, Cell* args)
	{
		Vector position;
		const float distance = CellFloat(args[2]);
		if (!ReadVector(vm, args[1], position) || !std::isfinite(distance) || distance < 0.0f)
			return -1;
		const float limit = cminf(distance, 262144.0f);
		if (id == Api::ebot_find_farest_waypoint)
			return g_waypoint->FindFarest(position, limit);
		edict_t* entity = nullptr;
		if (id == Api::ebot_find_nearest_waypoint_ent)
		{
			entity = GameEntity(args[3]);
			if (entity == nullptr)
				return -1;
		}
		return g_waypoint->FindNearest(position, limit, -1, entity);
	}

	static Cell PathCall(Api id, Bot& bot, Cell value)
	{
		switch (id)
		{
		case Api::ebot_find_path_to:
		case Api::ebot_find_shortest_path_to:
			if (!IsValidWaypoint(value))
				return 0;
			if (id == Api::ebot_find_path_to)
				bot.FindPath(bot.m_currentWaypointIndex, value);
			else
				bot.FindShortestPath(bot.m_currentWaypointIndex, value);
			if (bot.m_navNode.Last() != value)
				return 0;
			bot.GetCurrentTask()->data = value;
			return 1;
		case Api::ebot_get_current_waypoint:
			return IsValidWaypoint(bot.m_currentWaypointIndex) ? bot.m_currentWaypointIndex : -1;
		case Api::ebot_get_goal_waypoint:
		{
			const int goal = IsValidWaypoint(bot.GetCurrentGoalID()) ? bot.GetCurrentGoalID() : bot.m_navNode.Last();
			return IsValidWaypoint(goal) ? goal : -1;
		}
		case Api::ebot_set_current_waypoint:
			if (!IsValidWaypoint(value))
				return 0;
			bot.DeleteSearchNodes();
			bot.ChangeWptIndex(value);
			bot.SetWaypointOrigin();
			bot.m_currentTravelFlags = 0;
			return 1;
		case Api::ebot_set_goal_waypoint:
			if (!IsValidWaypoint(value))
				return 0;
			bot.GetCurrentTask()->data = bot.m_chosenGoalIndex = value;
			bot.DeleteSearchNodes();
			return 1;
		case Api::ebot_get_camp_waypoint: return CampWaypoint(bot);
		case Api::ebot_get_mesh_waypoint:
			return IsZombieMode() && IsValidWaypoint(bot.m_myMeshWaypoint) ? bot.m_myMeshWaypoint : -1;
		case Api::ebot_can_follow_path:
			return !bot.m_script.pathPaused && !bot.m_localNavigation.active && !bot.m_navNode.IsEmpty();
		case Api::ebot_follow_path:
			if (bot.m_navNode.IsEmpty())
				return 0;
			bot.m_script.pathPaused = false;
			return 1;
		case Api::ebot_stop_following_path:
			bot.m_script.pathPaused = true;
			return 1;
		case Api::ebot_shift_path:
			if (!bot.m_navNode.HasNext())
				return 0;
			return bot.HeadTowardWaypoint();
		case Api::ebot_clear_path:
			bot.DeleteSearchNodes();
			return 1;
		case Api::ebot_get_path:
			return value >= 0 ? bot.m_navNode.At(static_cast<size_t>(value)) : -1;
		case Api::ebot_get_path_length:
			return static_cast<Cell>(bot.m_navNode.Length());
		case Api::ebot_is_camping:
		{
			const int camp = CampWaypoint(bot);
			return camp >= 0 && (camp == bot.m_currentWaypointIndex || camp == bot.m_navNode.Next() ||
				(IsZombieMode() && (bot.m_myMeshWaypoint == bot.m_currentWaypointIndex ||
					bot.m_myMeshWaypoint == bot.m_navNode.Next()) && IsValidWaypoint(bot.m_myMeshWaypoint)));
		}
		default: return 0;
		}
	}

	static Cell BotCall(Api id, Bot& bot, Vm* vm, Cell* a, size_t count)
	{
		const Cell value = count >= 2 ? a[2] : 0;
		switch (id)
		{
		case Api::ebot_is_ready: return bot.m_isAlive && !bot.m_notStarted && IsAlive(bot.GetEntity());
		case Api::ebot_get_navigation_mode: return bot.m_localNavigation.active ? 2 : (g_numWaypoints ? 1 : 0);
		case Api::ebot_get_breakable_target: return bot.HasLiveBreakable() ? LiveEntityIndex(bot.m_breakableEntity) : 0;
		case Api::ebot_get_blocking_hazard:
		{
			auto* entity = PawnAddress(vm, a[2], 1);
			auto* action = PawnAddress(vm, a[3], 1);
			if (!entity || !action || entity == action)
				return 0;
			*entity = bot.m_blockingHazard;
			*action = bot.m_hazardAction;
			return *action != 0;
		}
		case Api::ebot_set_move_goal:
		case Api::ebot_follow_entity:
		{
			if (!vm || !bot.m_isAlive || bot.m_notStarted || !IsAlive(bot.GetEntity()) ||
				bot.m_results.GetElementNumber() >= 32)
				return 0;
			Bot::MoveOrder order;
			const float timeout = CellFloat(a[4]);
			order.radius = CellFloat(a[3]);
			if (!(timeout > 0 && timeout <= 3600 && order.radius >= 1 && order.radius <= 4096))
				return 0;
			if (id == Api::ebot_follow_entity)
			{
				auto* target = GameEntity(value);
				if (!target || target == bot.GetEntity())
					return 0;
				order.follow.Set(target);
				order.target = GetEntityOrigin(target);
			}
			else if (!ReadVector(vm, value, order.target))
				return 0;
			order.owner = vm;
			order.id = NewId();
			order.deadline = engine->GetTime() + timeout;
			bot.FinishOrder(5);
			bot.DeleteSearchNodes();
			bot.m_order = order;
			return order.id;
		}
		case Api::ebot_clear_move_goal:
			if (!bot.m_order.id || bot.m_order.owner != vm || !vm || (value && bot.m_order.id != value))
				return 0;
			bot.FinishOrder(4);
			return 1;
		case Api::ebot_get_move_goal:
		{
			auto* out = PawnAddress(vm, value, 3);
			if (!out || !bot.m_order.id)
				return 0;
			out[0] = FloatCell(bot.m_order.target.x);
			out[1] = FloatCell(bot.m_order.target.y);
			out[2] = FloatCell(bot.m_order.target.z);
			return bot.m_order.id;
		}
		case Api::ebot_get_travel_cost:
		case Api::ebot_is_position_reachable:
		{
			Vector target;
			const bool cost = id == Api::ebot_get_travel_cost;
			if (!ReadVector(vm, value, target) || !g_numWaypoints || bot.m_localNavigation.active)
				return cost ? FloatCell(-1.0f) : -1;
			const int from = g_waypoint->FindNearestInCircle(bot.pev->origin, 512.0f);
			const int to = g_waypoint->FindNearestInCircle(target, 512.0f);
			if (!IsValidWaypoint(from) || !IsValidWaypoint(to))
				return cost ? FloatCell(-1.0f) : -1;
			const float distance = g_waypoint->GetGraphPathDistance(from, to);
			return cost ? FloatCell(distance) : static_cast<Cell>(distance >= 0.0f);
		}
		case Api::ebot_find_fallback_waypoint:
		{
			const auto* threat = GameEntity(value);
			const float limit = CellFloat(a[3]);
			if (!threat || !(limit > 0 && limit <= 65536))
				return -1;
			return bot.FallbackWaypoint(threat->v.origin, limit);
		}
		case Api::is_user_ebot: return 1;
		case Api::ebot_sees_enemy:
			return IsCurrentEnemy(bot, bot.m_enemy) && (bot.m_states & STATE_SEEINGENEMY);
		case Api::ebot_sees_entity: return Sees(bot, Entity(bot));
		case Api::ebot_sees_friend: return Friend(bot, true) != nullptr;
		case Api::ebot_get_enemy: return LiveEntityIndex(Enemy(bot));
		case Api::ebot_get_entity: return LiveEntityIndex(Entity(bot));
		case Api::ebot_get_friend: return LiveEntityIndex(Friend(bot, false));
		case Api::ebot_set_enemy:
		case Api::ebot_set_entity:
		case Api::ebot_set_friend: return SetTarget(id, bot, value);
		case Api::ebot_get_enemy_distance: return Distance(bot, Enemy(bot));
		case Api::ebot_get_entity_distance: return Distance(bot, Entity(bot));
		case Api::ebot_get_friend_distance: return Distance(bot, Friend(bot, false));
		case Api::ebot_set_look_at:
			if (!ReadVector(vm, value, bot.m_script.aim))
				return 0;
			bot.m_script.aimUntil = engine->GetTime() + CommandHold;
			return 1;
		case Api::ebot_get_current_process:
			return static_cast<Cell>(TaskProcess(bot.GetCurrentTaskID()));
		case Api::ebot_get_remembered_process:
		{
			const TaskItem* task = RememberedTask(bot);
			return task != nullptr ? static_cast<Cell>(TaskProcess(task->id)) : static_cast<Cell>(Process::Default);
		}
		case Api::ebot_get_current_process_time: return FloatCell(Remaining(bot.GetCurrentTask()));
		case Api::ebot_get_remembered_process_tym: return FloatCell(Remaining(RememberedTask(bot)));
		case Api::ebot_set_current_process:
			return StartProcess(bot, value, a[3] != 0, CellFloat(a[4]), false);
		case Api::ebot_force_current_process:
			return StartProcess(bot, value, false, 0.0f, true);
		case Api::ebot_finish_current_process:
			bot.TaskComplete();
			return 1;
		case Api::ebot_override_current_process:
			return a[4] != 0 && StartProcess(bot, static_cast<Cell>(Process::Override), value != 0,
				CellFloat(a[3]), false, a[4], count < 5 || a[5] != 0, count < 6 || a[6] != 0);
		case Api::ebot_get_override_process_id:
			return bot.GetCurrentTaskID() == TASK_AMXX_OVERRIDE ? bot.GetCurrentTask()->overrideId : 0;
		case Api::ebot_has_override_checks:
			return bot.GetCurrentTaskID() == TASK_AMXX_OVERRIDE && bot.GetCurrentTask()->defaultChecks;
		case Api::ebot_has_override_look_ai:
			return bot.GetCurrentTaskID() == TASK_AMXX_OVERRIDE && bot.GetCurrentTask()->defaultLook;
		case Api::ebot_force_fire_weapon:
		{
			const float distance = CellFloat(value);
			if (!bot.m_isAlive || !std::isfinite(distance) || distance < 0.0f || distance > 262144.0f)
				return 0;
			bot.m_script.fireDistance = distance;
			bot.m_script.firePending = true;
			return 1;
		}
		case Api::ebot_look_at_around:
			bot.m_script.lookAround = true;
			return 1;
		case Api::ebot_call_new_round:
			bot.NewRound();
			return 1;
		case Api::ebot_is_enemy_reachable: return bot.m_isEnemyReachable;
		case Api::ebot_set_enemy_reachable:
			bot.m_isEnemyReachable = count < 2 || value != 0;
			bot.m_enemyReachableTimer = engine->GetTime() + CommandHold;
			return 1;
		case Api::ebot_is_stuck:
			return bot.m_localNavigation.active ? bot.m_localNavigation.stuckSince > 0.0f : bot.m_isStuck;
		case Api::ebot_get_stuck_time:
			if (bot.m_localNavigation.active)
				return FloatCell(bot.m_localNavigation.stuckSince > 0.0f ?
					cmaxf(0.0f, engine->GetTime() - bot.m_localNavigation.stuckSince) : 0.0f);
			return FloatCell(bot.m_isStuck && bot.m_firstCollideTime > 0.0f ?
				cmaxf(0.0f, engine->GetTime() - bot.m_firstCollideTime + CommandHold) : 0.0f);
		case Api::ebot_get_ammo:
			if (value > 0 && value < Const_MaxWeapons)
			{
				const int slot = g_weaponDefs[value].ammo1;
				if (slot >= 0 && slot < MAX_AMMO_SLOTS)
					return bot.m_ammo[slot];
			}
			return 0;
		case Api::ebot_get_ammo_in_clip:
			return bot.m_currentWeapon >= 0 && bot.m_currentWeapon < Const_MaxWeapons ? bot.GetAmmoInClip() : 0;
		case Api::ebot_get_current_weapon: return bot.m_currentWeapon;
		case Api::ebot_select_knife:
			if (!bot.m_isAlive)
				return 0;
			bot.SelectKnife();
			return 1;
		case Api::ebot_select_best_weapon:
			if (!bot.m_isAlive)
				return 0;
			bot.SelectBestWeapon(true);
			return 1;
		case Api::ebot_is_slow_think: return bot.m_isSlowThink;
		case Api::ebot_set_slow_think:
			bot.m_isSlowThink = count < 2 || value != 0;
			return 1;
		case Api::ebot_is_zombie: return bot.m_isZombieBot;
		case Api::ebot_set_zombie:
			bot.m_isZombieBot = value != 0;
			return 1;
		case Api::ebot_is_alive: return bot.m_isAlive;
		case Api::ebot_set_alive:
			bot.m_isAlive = count < 2 || value != 0;
			return 1;
		case Api::ebot_get_behavior_profile:
			return static_cast<Cell>(bot.m_behaviorProfile);
		case Api::ebot_set_behavior_profile:
			if (value < static_cast<Cell>(BotBehaviorProfile::Default) || value > static_cast<Cell>(BotBehaviorProfile::Support))
				return 0;
			bot.m_scriptProfile = value != 0;
			if (bot.m_scriptProfile)
				bot.SetBehaviorProfile(static_cast<BotBehaviorProfile>(value));
			else
				bot.RefreshProfile();
			return 1;
		case Api::ebot_move_to:
		case Api::ebot_move_out:
			if (!bot.m_isAlive || !ReadVector(vm, value, bot.m_script.move))
				return 0;
			bot.m_script.moveAway = id == Api::ebot_move_out;
			bot.m_script.checkStuck = count < 3 || a[3] != 0;
			bot.m_script.moveUntil = engine->GetTime() + CommandHold;
			return 1;
		default: return PathCall(id, bot, value);
		}
	}

	static Cell Dispatch(Api id, size_t required, size_t maximum, Cell failure, Vm* vm, Cell* args)
	{
		if (args == nullptr || args[0] < 0 || args[0] % sizeof(Cell) != 0)
			return failure;
		const size_t count = static_cast<size_t>(args[0]) / sizeof(Cell);
		if (count < required || count > maximum)
			return failure;
		if (id == Api::ebot_get_api_version)
			return 2;
		if (id == Api::ebot_has_capability)
			return args[1] > 0 && !(args[1] & ~31);
		if (id == Api::is_ebot_running)
			return botRunning;
		if (!botRunning)
			return failure;
		switch (id)
		{
		case Api::ebot_register_avoid_zone:
		{
			AvoidZone zone;
			zone.radius = CellFloat(args[2]);
			zone.teams = args[3];
			const float duration = CellFloat(args[4]);
			if (!vm || !ReadVector(vm, args[1], zone.center) || !(zone.radius > 0 && zone.radius <= 8192) ||
				zone.teams < 1 || zone.teams > HAZARD_TEAM_BOTH || !(duration > 0 && duration <= 3600))
				return 0;
			for (auto& slot : zones)
			{
				if (slot.id)
					continue;
				zone.id = NewId();
				zone.owner = vm;
				zone.until = engine->GetTime() + duration;
				slot = zone;
				++zoneCount;
				return zone.id;
			}
			return 0;
		}
		case Api::ebot_remove_avoid_zone:
			for (auto& zone : zones)
				if (zone.id && zone.id == args[1] && zone.owner == vm)
				{
					zone = AvoidZone{};
					--zoneCount;
					return 1;
				}
			return 0;
		case Api::ebot_set_platform_expiry:
		{
			const auto* platform = GameEntity(args[1]);
			const float duration = CellFloat(args[2]);
			if (!vm || !platform || args[1] <= engine->GetMaxClients() || !(duration >= 0 && duration <= 3600))
				return 0;
			PlatformHint* slot = nullptr;
			for (auto& hint : hints)
			{
				if (hint.index == args[1] && hint.serial == platform->serialnumber)
				{
					if (hint.owner != vm)
						return 0;
					slot = &hint;
					break;
				}
				if (!hint.index)
					slot = &hint;
			}
			if (!slot)
				return 0;
			*slot = PlatformHint{};
			if (duration > 0)
			{
				slot->index = args[1];
				slot->serial = platform->serialnumber;
				slot->owner = vm;
				slot->until = engine->GetTime() + duration;
			}
			return 1;
		}
		case Api::get_ebot_version: return FloatCell(static_cast<float>(PRODUCT_VERSION_F));
		case Api::ebot_set_ignore_user:
		case Api::ebot_is_user_ignored:
		case Api::ebot_get_user_waypoint:
		case Api::ebot_is_user_owner:
		case Api::ebot_is_user_in_game:
		case Api::ebot_is_user_alive:
			return PlayerCall(id, args[1], count >= 2 && args[2] != 0);
		case Api::ebot_get_waypoint_number: return g_numWaypoints;
		case Api::ebot_get_waypoint_origin:
		case Api::ebot_get_waypoint_flags:
		case Api::ebot_get_waypoint_radius:
		case Api::ebot_get_waypoint_mesh:
		case Api::ebot_get_waypoint_connections:
		case Api::ebot_get_waypoint_con_flags:
		case Api::ebot_get_waypoint_gravity: return WaypointField(id, vm, args);
		case Api::ebot_is_node_reachable:
		{
			Vector start, end;
			return ReadVector(vm, args[1], start) && ReadVector(vm, args[2], end) &&
				g_waypoint->IsNodeReachable(start, end);
		}
		case Api::ebot_find_nearest_waypoint:
		case Api::ebot_find_farest_waypoint:
		case Api::ebot_find_nearest_waypoint_ent:
			return WaypointSearch(id, vm, args);
		case Api::ebot_get_waypoint_distance:
		{
			const float distance = g_waypoint->GetGraphPathDistance(args[1], args[2]);
			return distance >= static_cast<float>(INT_MAX) ? INT_MAX : static_cast<Cell>(distance);
		}
		case Api::ebot_is_valid_waypoint: return IsValidWaypoint(args[1]);
		case Api::ebot_is_matrix_ready: return 0; // The Legacy graph searches on demand.
		case Api::ebot_register_enemy_entity:
			return args[1] > 0 && SetEntityAction(args[1], TEAM_COUNT, 1);
		case Api::ebot_unregister_enemy_entity:
			return args[1] > 0 && SetEntityAction(args[1], TEAM_COUNT, -1);
		case Api::ebot_clear_entity_list: return SetEntityAction(-1, -1, -1);
		case Api::ebot_register_laser_hazard:
		case Api::ebot_update_laser_hazard:
		{
			edict_t* emitter = GameEntity(args[1]);
			Vector start, end;
			const int teams = count >= 4 ? args[4] : HAZARD_TEAM_BOTH;
			return emitter != nullptr && ReadVector(vm, args[2], start) && ReadVector(vm, args[3], end) &&
				SetPluginLaserHazard(emitter, start, end, teams, id == Api::ebot_update_laser_hazard, vm);
		}
		case Api::ebot_remove_laser_hazard:
			return RemovePluginLaserHazard(GameEntity(args[1]));
		case Api::ebot_set_entity_breakable_rule:
		{
			const Cell rule = count >= 2 ? args[2] : 0;
			if (rule < static_cast<Cell>(EntityBreakableRule::Default) ||
				rule > static_cast<Cell>(EntityBreakableRule::CounterTerroristsOnly))
				return 0;
			return SetEntityBreakableRule(GameEntity(args[1]), static_cast<EntityBreakableRule>(rule), vm);
		}
		case Api::ebot_get_entity_breakable_rule:
			return static_cast<Cell>(GetEntityBreakableRule(GameEntity(args[1])));
		default:
		{
			Bot* bot = count > 0 ? g_botManager->GetBot(GamePlayer(args[1])) : nullptr;
			return bot != nullptr && !bot->m_kickPending ? BotCall(id, *bot, vm, args, count) : failure;
		}
		}
	}

	static Cell Invoke(Api id, Vm* vm, Cell* args)
	{
		switch (id)
		{
#define NATIVE_CASE(name, required, maximum, failure) \
		case Api::name: return Dispatch(id, required, maximum, failure, vm, args);
		EBOT_AMXX_NATIVES(NATIVE_CASE)
#undef NATIVE_CASE
		default: return 0;
		}
	}

	static void ClearPluginState()
	{
		ResetBridgeNavigation();
		ClearPluginLaserHazards();
		ClearEntityBreakableRules();
		for (Bot* bot : g_botManager->m_bots)
		{
			if (bot == nullptr)
				continue;
			if (bot->m_order.owner)
				bot->FinishOrder(4);
			bot->m_results.RemoveAll();
			bot->m_reloadEvent = bot->m_rejectReason = 0;
			bot->m_script = Bot::ScriptControls{};
			bot->m_scriptEvents = Bot::ScriptEvents{};
			bot->m_scriptProfile = false;
			bot->RefreshProfile();
			for (int index = bot->m_tasks.GetElementNumber() - 1; index >= 0; --index)
			{
				if (bot->m_tasks[index].scripted)
					bot->m_tasks.RemoveAt(index);
			}
		}
		for (Clients& client : g_clients)
			client.flags &= ~CFLAG_AMXX_IGNORED;
	}
};

namespace
{
void DropBridge()
{
	if (!bridge.disconnected)
		return;
	const auto notify = bridge.disconnected;
	bridge = EBotBridge::Host{};
	AmxxBotApi::ClearPluginState();
	notify();
}

const EBotBridge::Core core{&AmxxBotApi::Invoke, &AmxxBotApi::ClearPluginState, &DropBridge};
}

exportc const EBotBridge::Core* EBot_ConnectBridgeV1(unsigned version, unsigned nativeCount, const EBotBridge::Host* host)
{
	if (!botRunning || version != EBotBridge::Version || nativeCount != static_cast<unsigned>(Api::Count) ||
		!host || !host->address || !host->emit || !host->disconnected || bridge.disconnected)
		return nullptr;
	bridge = *host;
	return &core;
}
