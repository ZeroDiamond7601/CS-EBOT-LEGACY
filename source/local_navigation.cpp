#include <core.h>

ConVar ebot_zombie_local_navigation("ebot_zombie_local_navigation", "1");

namespace
{
constexpr int LocalTraceLimit = 64;
int localTraceCount = 0;
int localTracePeak = 0;

bool TakeLocalTrace()
{
	if (localTraceCount >= LocalTraceLimit)
		return false;
	localTracePeak = cmax(localTracePeak, ++localTraceCount);
	return true;
}

bool LocalHullTrace(const Vector& start, const Vector& end, bool ignorePlayers, int hull, edict_t* self, TraceResult& result)
{
	if (!TakeLocalTrace())
		return false;
	TraceHull(start, end, ignorePlayers, hull, self, &result);
	return !result.fAllSolid && !result.fStartSolid;
}
}

bool CanUseWaypointFreeNavigation(void)
{
	return g_gameVersion != HALFLIFE && IsZombieMode() && ebot_zombie_local_navigation.GetBool();
}

void BeginLocalNavigationUpdate(bool resetPeak)
{
	localTraceCount = 0;
	if (resetPeak)
		localTracePeak = 0;
}

int GetLocalNavigationTracePeak(void)
{
	return localTracePeak;
}

void Bot::ResetLocalNavigation(void)
{
	const bool active = m_localNavigation.active;
	m_localNavigation = LocalNavigation{};
	m_localNavigation.active = active;
	SetEnemy(nullptr);
	SetLastEnemy(nullptr);
	m_moveTargetEntity = nullptr;
	m_breakableEntity = nullptr;
	m_breakable = nullvec;
	m_aimFlags = 0;
	m_visibility = VISIBILITY_NONE;
	m_states &= ~(STATE_SEEINGENEMY | STATE_HEARENEMY);
	m_aimStopTime = 0.0f;
	pev->button &= ~(IN_ATTACK | IN_ATTACK2);
}

bool Bot::UpdateLocalNavigationMode(void)
{
	if (!CanUseWaypointFreeNavigation())
	{
		if (m_localNavigation.active)
		{
			ResetLocalNavigation();
			m_localNavigation.active = false;
		}
		return false;
	}

	if (g_numWaypoints <= 0)
	{
		if (!m_localNavigation.active)
		{
			ResetLocalNavigation();
			DeleteSearchNodes();
			ResetTasks();
			m_localNavigation.active = true;
		}
		return true;
	}

	if (!m_localNavigation.active || !::IsAlive(GetEntity()) || engine->GetTime() < m_localNavigation.nextGraphCheck)
		return m_localNavigation.active;

	m_localNavigation.nextGraphCheck = AddTime(0.8f + (GetIndex() % 4) * 0.1f);
	const int index = g_waypoint->FindNearest(pev->origin, 96.0f);
	const Path* entry = g_waypoint->GetPath(index);
	if (entry == nullptr || (entry->flags & (WAYPOINT_LADDER | WAYPOINT_AVOID)))
		return true;

	const bool zombie = IsZombieEntity(GetEntity());
	const int forbidden = zombie ? WAYPOINT_HUMANONLY : WAYPOINT_ZOMBIEONLY;
	const Vector delta = entry->origin - pev->origin;
	if ((entry->flags & forbidden) || cabsf(delta.z) > 18.0f || !(pev->flags & FL_ONGROUND))
		return true;

	bool hasExit = false;
	for (int destination : entry->index)
	{
		const Path* exit = g_waypoint->GetPath(destination);
		if (exit != nullptr && exit != entry && !(exit->flags & (forbidden | WAYPOINT_AVOID)))
		{
			hasExit = true;
			break;
		}
	}
	const float distance = delta.GetLength2D();
	if (!hasExit || (distance > 4.0f && !CanStepLocally(delta.Normalize2D(), distance)))
		return true;

	ResetLocalNavigation();
	m_localNavigation.active = false;
	m_navNode.Init(g_numWaypoints + 64);
	ChangeWptIndex(index);
	return false;
}

bool Bot::IsLocalOpponent(edict_t* entity)
{
	if (entity == GetEntity() || !IsValidPlayer(entity) || IsAmxxUserIgnored(entity) || !::IsAlive(entity))
		return false;
	const int team = GetTeam(entity);
	return (team == TEAM_COUNTER || team == TEAM_TERRORIST) && team != m_team;
}

void Bot::ScanLocalOpponents(float now)
{
	if (m_enemy != nullptr && (!IsLocalOpponent(m_enemy) || m_enemy->serialnumber != m_localNavigation.enemySerial))
	{
		SetEnemy(nullptr);
		m_localNavigation.seenUntil = 0.0f;
		m_localNavigation.nextScan = now;
	}
	if (now < m_localNavigation.nextScan)
		return;

	m_localNavigation.nextScan = now + 0.16f + (GetIndex() % 5) * 0.025f;
	SetEnemy(nullptr);
	m_visibility = VISIBILITY_NONE;

	struct Candidate { edict_t* entity; float distance; };
	Candidate nearest[3]{};
	for (const auto& client : g_clients)
	{
		edict_t* target = client.ent;
		if (!IsLocalOpponent(target) || IsNotAttackLab(target))
			continue;
		const float range = (target->v.origin - pev->origin).GetLengthSquared();
		if (range > SquaredF(1536.0f))
			continue;
		const float distance = ThreatScore(target->v.origin, range);
		for (int slot = 0; slot < ARRAYSIZE_HLSDK(nearest); ++slot)
		{
			if (nearest[slot].entity != nullptr && distance >= nearest[slot].distance)
				continue;
			for (int next = ARRAYSIZE_HLSDK(nearest) - 1; next > slot; --next)
				nearest[next] = nearest[next - 1];
			nearest[slot] = {target, distance};
			break;
		}
	}

	for (const auto& candidate : nearest)
	{
		edict_t* target = candidate.entity;
		if (target == nullptr || !TakeLocalTrace())
			break;
		Vector spot = target->v.origin;
		TraceResult trace{};
		TraceLine(EyePosition(), spot, false, false, GetEntity(), &trace);
		if (trace.flFraction >= 1.0f || trace.pHit == target)
			m_visibility = VISIBILITY_BODY;
		else if (TakeLocalTrace())
		{
			spot += target->v.view_ofs;
			TraceLine(EyePosition(), spot, false, false, GetEntity(), &trace);
			if (trace.flFraction >= 1.0f || trace.pHit == target)
				m_visibility = VISIBILITY_HEAD;
		}
		if (m_visibility == VISIBILITY_NONE)
			continue;

		m_enemy = target;
		m_enemyOrigin = spot;
		m_seeEnemyTime = now;
		m_localNavigation.enemySerial = target->serialnumber;
		m_localNavigation.lastSeen = target->v.origin;
		m_localNavigation.seenUntil = now + 3.0f;
		return;
	}
}

bool Bot::CanStepLocally(const Vector& direction, float distance, edict_t** blocker, bool* laserBlocked, bool* damageOnly)
{
	return CanStepFrom(pev->origin, direction, distance, blocker, laserBlocked, damageOnly);
}

bool Bot::CanStepFrom(const Vector& origin, const Vector& direction, float distance, edict_t** blocker,
	bool* laserBlocked, bool* damageOnly)
{
	if (blocker != nullptr)
		*blocker = nullptr;
	if (damageOnly)
		*damageOnly = false;
	if (laserBlocked != nullptr)
		*laserBlocked = false;
	if (!(pev->flags & FL_ONGROUND) || IsOnLadder() || direction == nullvec)
		return false;

	const int hull = (pev->flags & FL_DUCKING) ? head_hull : human_hull;
	const Vector start = origin + Vector(0.0f, 0.0f, 16.0f);
	const Vector delta = direction * distance;
	TraceResult trace{};
	if (!LocalHullTrace(origin, start, true, hull, GetEntity(), trace) || trace.flFraction < 1.0f)
		return false;

	trace = TraceResult{};
	if (!LocalHullTrace(start, start + delta, false, hull, GetEntity(), trace) || trace.flFraction < 1.0f)
	{
		if (blocker != nullptr)
			*blocker = trace.pHit;
		return false;
	}

	// Require walkable support halfway across the step and at its end.
	for (float fraction : {0.5f, 1.0f})
	{
		const Vector sample = start + delta * fraction;
		if (!LocalHullTrace(sample, sample - Vector(0.0f, 0.0f, 48.0f), true, hull, GetEntity(), trace) ||
			trace.flFraction >= 1.0f || trace.vecPlaneNormal.z < 0.7f || PlatformExpiring(trace.pHit))
			return false;
	}
	const bool crouching = (pev->flags & FL_DUCKING) != 0;
	const Vector feet = origin + Vector(0.0f, 0.0f, crouching ? VEC_DUCK_HULL_MIN.z : VEC_HULL_MIN.z);
	const bool crossesLaser = MapLaserBlocksMovement(feet, feet + delta, crouching, true, LaserTeamMask());
	if (laserBlocked != nullptr)
		*laserBlocked = crossesLaser;
	if (crossesLaser || ZoneBlocks(origin, origin + delta, LaserTeamMask()))
		return false;
	if (!DangerousGround(origin, origin + delta, crouching))
		return true;
	if (damageOnly)
		*damageOnly = true;
	return false;
}

bool Bot::IsSupportStepCrowded(const Vector& direction, float distance) const
{
	if (m_behaviorProfile != BotBehaviorProfile::Support)
		return false;
	for (const Clients& client : g_clients)
	{
		if (!(client.flags & CFLAG_ALIVE) || client.team != m_team || client.ent == nullptr ||
			client.ent == pev->pContainingEntity || client.ent->free || client.ent->serialnumber != client.serial)
			continue;
		const Vector delta = client.ent->v.origin - pev->origin;
		const float ahead = delta | direction;
		if (ahead > 0.0f && ahead <= distance + 40.0f && cabsf(delta.z) <= 48.0f &&
			delta.GetLengthSquared2D() - SquaredF(ahead) < SquaredF(34.0f))
			return true;
	}
	return false;
}

void Bot::SetLocalAction(LocalAction action, const char* reason)
{
	if (m_localNavigation.action == action)
		return;
	m_localNavigation.action = action;
	extern ConVar ebot_debug;
	if (ebot_debug.GetInt() > 0)
	{
		static const char* names[] = {"hold", "explore", "pursue", "search", "retreat"};
		ServerPrint("Local bot #%d: %s (%s)", GetIndex(), names[static_cast<int>(action)], reason);
	}
}

void Bot::ThinkLocalNavigation(void)
{
	const float now = engine->GetTime();
	const Vector previousDirection = m_localNavigation.moveDirection;
	m_localNavigation.moveDirection = nullvec;
	m_breakableEntity = nullptr;
	m_breakable = nullvec;
	m_isUsingGrenade = false;
	m_fire.reason = "no visible enemy";
	m_aimFlags = 0;
	if (g_roundEnded || m_blindTime > now || (m_team != TEAM_TERRORIST && m_team != TEAM_COUNTER))
	{
		SetEnemy(nullptr);
		SetLocalAction(LocalAction::Hold, "round, blindness or team state");
		return;
	}

	ScanLocalOpponents(now);
	const bool seesEnemy = m_enemy != nullptr;
	if (seesEnemy)
	{
		m_aimFlags = AIM_ENEMY;
		m_states |= STATE_SEEINGENEMY;
		m_lookAt = m_enemyOrigin;
	}
	else
		m_states &= ~STATE_SEEINGENEMY;

	if (m_isZombieBot)
		SelectKnife();
	else if (m_currentWeapon == WEAPON_KNIFE)
		SelectBestWeapon();

	// The safety trace for a shot is independent of the movement trace budget.
	if (seesEnemy)
	{
		m_fire.reason = "outside melee range";
		TryFire((!m_isZombieBot || IsOnAttackDistance(m_enemy, 72.0f)) && AimReady(m_lookAt));
	}
	if (!m_isZombieBot && (m_isReloading || m_reloadCheckTime <= now))
	{
		if (!seesEnemy && m_reloadState == RSTATE_NONE)
			m_reloadState = RSTATE_PRIMARY;
		CheckReload();
	}

	Vector desired = nullvec;
	LocalAction action = LocalAction::Hold;
	const char* reason = "holding position";
	if (seesEnemy)
	{
		const Vector toEnemy = m_enemy->v.origin - pev->origin;
		if (m_isZombieBot && toEnemy.GetLengthSquared() > SquaredF(45.0f))
		{
			desired = (toEnemy + (ebot_prediction.GetBool() ?
				PredictedOffset(m_enemy->v.velocity.SkipZ(), 0.28f, 84.0f) : nullvec)).Normalize2D();
			action = LocalAction::Pursue;
			reason = "visible opponent";
		}
		else if (!m_isZombieBot && (toEnemy.GetLengthSquared() < SquaredF(ProfileDistance(112.0f)) ||
			(m_isReloading && ClosingDuringReload(toEnemy))))
		{
			desired = toEnemy.Normalize2D() * -1.0f;
			action = LocalAction::Retreat;
			reason = m_isReloading ? "reloading under pressure" : "nearby zombie";
		}
	}
	else if (m_isZombieBot)
	{
		if (m_localNavigation.seenUntil > now && (m_localNavigation.lastSeen - pev->origin).GetLengthSquared2D() > SquaredF(24.0f))
		{
			desired = (m_localNavigation.lastSeen - pev->origin).Normalize2D();
			action = LocalAction::Search;
			reason = "last seen position";
		}
		else
		{
			if (m_localNavigation.nextExplore <= now)
			{
				MakeVectors(Vector(0.0f, pev->v_angle.y + CRandomFloat(-90.0f, 90.0f), 0.0f));
				m_localNavigation.exploreDirection = g_pGlobals->v_forward;
				m_localNavigation.nextExplore = now + 1.2f;
			}
			desired = m_localNavigation.exploreDirection;
			action = LocalAction::Explore;
			reason = "no visible opponent";
		}
	}

	if (m_order.id && action != LocalAction::Retreat)
	{
		const Vector delta = m_order.target - pev->origin;
		desired = delta.GetLengthSquared() <= SquaredF(m_order.radius) ? nullvec : delta.Normalize2D();
		action = LocalAction::Pursue;
		reason = "plugin movement goal";
	}
	if (desired == nullvec)
	{
		m_localNavigation.stuckSince = 0.0f;
		SetLocalAction(action, reason);
		m_localNavigation.nextProgressCheck = 0.0f;
		if (!seesEnemy)
		{
			MakeVectors(Vector(0.0f, pev->v_angle.y, 0.0f));
			m_lookAt = EyePosition() + g_pGlobals->v_forward * 64.0f;
		}
		return;
	}

	if (now >= m_localNavigation.nextProgressCheck)
	{
		if (m_localNavigation.nextProgressCheck > 0.0f && previousDirection != nullvec && IsOnFloor())
		{
			if ((pev->origin - m_localNavigation.progressOrigin).GetLengthSquared2D() >= SquaredF(14.0f))
			{
				m_localNavigation.stuckSince = 0.0f;
				m_localNavigation.safeOrigin = m_localNavigation.progressOrigin;
				m_localNavigation.hasSafeOrigin = true;
			}
			else
			{
				if (m_localNavigation.stuckSince == 0.0f)
					m_localNavigation.stuckSince = now;
				m_localNavigation.detourSide = -m_localNavigation.detourSide;
				m_localNavigation.backtrackUntil = now + 0.35f;
			}
		}
		m_localNavigation.progressOrigin = pev->origin;
		m_localNavigation.nextProgressCheck = now + 0.65f;
	}

	const float step = cclampf(pev->maxspeed * 0.20f, 24.0f, 64.0f);
	edict_t* blockingEntity = nullptr;
	bool laserBlocked = false;
	if (m_localNavigation.backtrackUntil > now && m_localNavigation.hasSafeOrigin)
	{
		const Vector back = m_localNavigation.safeOrigin - pev->origin;
		if (CanStepLocally(back.Normalize2D(), cminf(step, back.GetLength2D())))
			m_localNavigation.moveDirection = back.Normalize2D();
	}
	bool damageOnly = false;
	const bool directStep = m_localNavigation.moveDirection == nullvec &&
		CanStepLocally(desired, step, &blockingEntity, &laserBlocked, &damageOnly);
	if (directStep && !IsSupportStepCrowded(desired, step))
	{
		m_localNavigation.detourSide = 0;
		m_localNavigation.moveDirection = desired;
	}
	if (m_localNavigation.moveDirection == nullvec)
	{
		const Vector right(desired.y, -desired.x, 0.0f);
		const int side = m_localNavigation.detourSide != 0 ? m_localNavigation.detourSide : ((GetIndex() % 2) != 0 ? 1 : -1);
		for (int choice : {side, -side})
		{
			const Vector detour = desired * 0.5f + right * (choice * 0.8660254f);
			const Vector end = pev->origin + detour * step;
			if (!IsSupportStepCrowded(detour, step) && CanStepLocally(detour, step) &&
				(!damageOnly || CanStepFrom(end, desired, step)))
			{
				m_localNavigation.detourSide = choice;
				m_localNavigation.moveDirection = detour;
				break;
			}
		}
	}
	if (m_localNavigation.moveDirection == nullvec && (directStep || laserBlocked || damageOnly))
		m_localNavigation.moveDirection = desired;
	if (m_localNavigation.moveDirection == nullvec)
	{
		if (blockingEntity != nullptr && (!seesEnemy || (m_isZombieBot && !IsOnAttackDistance(m_enemy, 72.0f))) &&
			CanAttackBreakable(blockingEntity))
		{
			const int serial = blockingEntity->serialnumber;
			TraceResult aimTrace{};
			if (LocalHullTrace(EyePosition(), GetEntityOrigin(blockingEntity), false, point_hull, GetEntity(), aimTrace) &&
				aimTrace.pHit == blockingEntity && blockingEntity->serialnumber == serial && CanAttackBreakable(blockingEntity))
			{
				SetBreakableTarget(blockingEntity, aimTrace.vecEndPos);
				m_lookAt = m_breakable;
				if ((m_isZombieBot || m_currentWeapon == WEAPON_KNIFE) && CanStepLocally(desired, step * 0.5f))
					m_localNavigation.moveDirection = desired;
				TryFire(AimReady(m_lookAt));
				SetLocalAction(m_localNavigation.moveDirection == nullvec ? LocalAction::Hold : action,
					"configured breakable blocks movement");
				return;
			}
		}
		if (action == LocalAction::Explore)
			m_localNavigation.nextExplore = now;
		SetLocalAction(LocalAction::Hold, "no supported step");
	}
	else
		SetLocalAction(action, reason);
	if (!seesEnemy)
		m_lookAt = EyePosition() + (m_localNavigation.moveDirection != nullvec ? m_localNavigation.moveDirection : desired) * 64.0f;
}

void Bot::PrepareLocalMovement(void)
{
	const int team = GetTeam(GetEntity());
	const bool alive = ::IsAlive(GetEntity());
	if (team != m_team || alive != m_isAlive)
	{
		ResetLocalNavigation();
		m_thinkDelay = engine->GetTime();
	}
	if (m_enemy != nullptr && (!IsLocalOpponent(m_enemy) || m_enemy->serialnumber != m_localNavigation.enemySerial))
	{
		SetEnemy(nullptr);
		m_localNavigation.nextScan = 0.0f;
		m_localNavigation.seenUntil = 0.0f;
		pev->button &= ~(IN_ATTACK | IN_ATTACK2);
	}
	if (m_breakableEntity != nullptr && !HasLiveBreakable())
	{
		m_breakableEntity = nullptr;
		m_breakable = nullvec;
		pev->button &= ~(IN_ATTACK | IN_ATTACK2);
	}

	m_moveAngles = pev->v_angle;
	m_moveSpeed = m_strafeSpeed = 0.0f;
	pev->button &= ~(IN_FORWARD | IN_BACK | IN_MOVERIGHT | IN_MOVELEFT | IN_JUMP);
	extern ConVar ebot_stopbots;
	if (!alive || g_roundEnded || pev->maxspeed < 10.0f || ebot_stopbots.GetBool())
	{
		m_localNavigation.moveDirection = nullvec;
		pev->button &= ~(IN_ATTACK | IN_ATTACK2);
		return;
	}
	if (!(pev->flags & FL_ONGROUND) || m_localNavigation.moveDirection == nullvec)
		return;

	// Map a checked world-space move onto the view-relative controls passed to HLDS.
	MakeVectors(Vector(0.0f, m_moveAngles.y, 0.0f));
	const float speed = cminf(pev->maxspeed, 320.0f);
	m_moveSpeed = (m_localNavigation.moveDirection | g_pGlobals->v_forward) * speed;
	m_strafeSpeed = (m_localNavigation.moveDirection | g_pGlobals->v_right) * speed;
	MoveAction();
}
