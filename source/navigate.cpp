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
// all copies or substantial portions of the Software.ebot_aim_spring_stiffness_y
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
#include <algorithm>

ConVar ebot_aimbot("ebot_aimbot", "0");
ConVar ebot_zombies_as_path_cost("ebot_zombie_count_as_path_cost", "1");
ConVar ebot_ping_affects_aim("ebot_ping_affects_aim", "0");
ConVar ebot_aim_type("ebot_aim_type", "1");
ConVar ebot_use_old_jump_method("ebot_use_old_jump_method", "0");
ConVar ebot_has_semiclip("ebot_has_semiclip", "0");
ConVar ebot_breakable_health_limit("ebot_breakable_health_limit", "3000.0");
ConVar ebot_breakable_classnames("ebot_breakable_classnames", "");
ConVar ebot_breakable_enemy_only_classnames("ebot_breakable_enemy_only_classnames", "");
ConVar ebot_path_smoothing("ebot_path_smoothing", "0");
ConVar ebot_stuck_detect_height("ebot_stuck_detect_height", "54.0");

int Bot::FindGoal(void)
{
	if (IsZombieMode())
	{
		if (m_isZombieBot)
		{
			if (g_waypoint->m_terrorPoints.IsEmpty())
				return m_chosenGoalIndex = CRandomInt(0, g_numWaypoints - 1);

			return m_chosenGoalIndex = g_waypoint->m_terrorPoints.GetRandomElement();
		}

		if (IsValidWaypoint(m_myMeshWaypoint))
			return m_chosenGoalIndex = m_myMeshWaypoint;

		if (IsValidWaypoint(m_zhCampPointIndex))
			return m_chosenGoalIndex = m_zhCampPointIndex;

		if (!g_waypoint->m_zmHmPoints.IsEmpty())
			return m_chosenGoalIndex = g_waypoint->m_zmHmPoints.GetRandomElement();

		return m_chosenGoalIndex = CRandomInt(0, g_numWaypoints - 1);
	}
	else if (GetGameMode() == MODE_BASE)
	{
		if (g_mapType & MAP_DE)
		{
			if (g_bombPlanted)
			{
				const bool noTimeLeft = OutOfBombTimer();

				if (GetCurrentTaskID() != TASK_ESCAPEFROMBOMB)
				{
					if (noTimeLeft)
					{
						TaskComplete();
						PushTask(TASK_ESCAPEFROMBOMB, TASKPRI_ESCAPEFROMBOMB, -1, 2.0f, true);
					}
					else if (m_team == TEAM_COUNTER)
					{
						const Vector bombOrigin = g_waypoint->GetBombPosition();
						if (bombOrigin != nullvec)
						{
							if (IsBombDefusing(bombOrigin))
							{
								if (GetCurrentTaskID() != TASK_CAMP && GetCurrentTaskID() != TASK_GOINGFORCAMP)
								{
									m_chosenGoalIndex = FindDefendWaypoint(bombOrigin);
									if (IsValidWaypoint(m_chosenGoalIndex))
									{
										m_campposition = g_waypoint->GetPath(m_chosenGoalIndex)->origin;
										PushTask(TASK_GOINGFORCAMP, TASKPRI_GOINGFORCAMP, m_chosenGoalIndex, GetBombTimeleft(), true);
										m_campButtons |= IN_DUCK;
										return m_chosenGoalIndex;
									}
								}
								else
									return m_chosenGoalIndex;
							}
							else
							{
								if (GetCurrentTaskID() == TASK_CAMP || GetCurrentTaskID() == TASK_GOINGFORCAMP)
									TaskComplete();
								else if (g_bombSayString)
								{
									ChatMessage(CHAT_PLANTBOMB);
									g_bombSayString = false;
								}

								m_chosenGoalIndex = g_waypoint->FindNearest(bombOrigin, 999999.0f);
								if (IsValidWaypoint(m_chosenGoalIndex))
									return m_chosenGoalIndex;
							}
						}
					}
					else
					{
						const Vector bombOrigin = g_waypoint->GetBombPosition();
						if (bombOrigin != nullvec)
						{
							if (IsBombDefusing(bombOrigin))
							{
								if (GetCurrentTaskID() == TASK_CAMP || GetCurrentTaskID() == TASK_GOINGFORCAMP)
									TaskComplete();

								m_chosenGoalIndex = g_waypoint->FindNearest(bombOrigin, 999999.0f);
								if (IsValidWaypoint(m_chosenGoalIndex))
									return m_chosenGoalIndex;
							}
							else
							{
								if (GetCurrentTaskID() != TASK_CAMP && GetCurrentTaskID() != TASK_GOINGFORCAMP)
								{
									m_chosenGoalIndex = FindDefendWaypoint(bombOrigin);
									if (IsValidWaypoint(m_chosenGoalIndex))
									{
										m_campposition = g_waypoint->GetPath(m_chosenGoalIndex)->origin;
										PushTask(TASK_GOINGFORCAMP, TASKPRI_GOINGFORCAMP, m_chosenGoalIndex, GetBombTimeleft(), true);
										m_campButtons |= IN_DUCK;
										return m_chosenGoalIndex;
									}
								}
								else
									return m_chosenGoalIndex;
							}
						}
					}
				}
			}
			else
			{
				if (m_isSlowThink)
					m_loosedBombWptIndex = FindLoosedBomb();

				if (IsValidWaypoint(m_loosedBombWptIndex))
				{
					if (m_team == TEAM_COUNTER)
					{
						if (GetCurrentTaskID() != TASK_CAMP && GetCurrentTaskID() != TASK_GOINGFORCAMP)
						{
							m_chosenGoalIndex = FindDefendWaypoint(g_waypoint->GetPath(m_loosedBombWptIndex)->origin);
							if (IsValidWaypoint(m_chosenGoalIndex))
							{
								m_campposition = g_waypoint->GetPath(m_chosenGoalIndex)->origin;
								PushTask(TASK_GOINGFORCAMP, TASKPRI_GOINGFORCAMP, m_chosenGoalIndex, GetBombTimeleft(), true);
								m_campButtons |= IN_DUCK;
								return m_chosenGoalIndex;
							}
						}
						else
							return m_chosenGoalIndex;
					}
					else
						return m_chosenGoalIndex = m_loosedBombWptIndex;
				}
				else
				{
					if (m_team == TEAM_COUNTER)
					{
						if (!g_waypoint->m_ctPoints.IsEmpty())
						{
							m_chosenGoalIndex = g_waypoint->m_ctPoints.GetRandomElement();
							if (IsValidWaypoint(m_chosenGoalIndex))
								return m_chosenGoalIndex;
						}
					}
					else
					{
						if (m_isBomber)
						{
							m_loosedBombWptIndex = -1;
							if (!IsValidWaypoint(m_chosenGoalIndex) || !(g_waypoint->GetPath(m_chosenGoalIndex)->flags & WAYPOINT_GOAL))
							{
								if (!g_waypoint->m_goalPoints.IsEmpty())
									return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
							}
						}
						else if (!g_waypoint->m_terrorPoints.IsEmpty())
						{
							m_chosenGoalIndex = g_waypoint->m_terrorPoints.GetRandomElement();
							if (IsValidWaypoint(m_chosenGoalIndex))
								return m_chosenGoalIndex;
						}
					}
				}
			}
		}
		else if (g_mapType & MAP_CS)
		{
			static bool ohShit;
			if (m_team == TEAM_COUNTER)
			{
				ohShit = false;
				if (!g_waypoint->m_rescuePoints.IsEmpty() && HasHostage())
				{
					ohShit = true;
					if (!IsValidWaypoint(m_chosenGoalIndex) || !(g_waypoint->GetPath(m_chosenGoalIndex)->flags & WAYPOINT_RESCUE))
						return m_chosenGoalIndex = g_waypoint->m_rescuePoints.GetRandomElement();
				}
				else
				{
					if (!g_waypoint->m_ctPoints.IsEmpty() && CRandomInt(1, 2) == 1)
						return m_chosenGoalIndex = g_waypoint->m_ctPoints.GetRandomElement();
					else if (!g_waypoint->m_goalPoints.IsEmpty())
						return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
				}
			}
			else
			{
				if (!g_waypoint->m_rescuePoints.IsEmpty() && (ohShit || CRandomInt(1, 11) == 1))
					return m_chosenGoalIndex = g_waypoint->m_rescuePoints.GetRandomElement();
				else if (!g_waypoint->m_goalPoints.IsEmpty())
					return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
			}
		}
		else if (g_mapType & MAP_AS)
		{
			if (m_team == TEAM_COUNTER)
			{
				if (m_isVIP && !g_waypoint->m_goalPoints.IsEmpty())
					return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
				else
				{
					if (!g_waypoint->m_goalPoints.IsEmpty() && CRandomInt(1, 2) == 1)
						return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
					else if (!g_waypoint->m_ctPoints.IsEmpty())
						return m_chosenGoalIndex = g_waypoint->m_ctPoints.GetRandomElement();
				}
			}
			else
			{
				if (!g_waypoint->m_goalPoints.IsEmpty() && CRandomInt(1, 11) == 1)
					return m_chosenGoalIndex = g_waypoint->m_goalPoints.GetRandomElement();
				else if (!g_waypoint->m_terrorPoints.IsEmpty())
					return m_chosenGoalIndex = g_waypoint->m_terrorPoints.GetRandomElement();
			}
		}
	}

	if (!FNullEnt(m_lastEnemy) && IsAlive(m_lastEnemy))
	{
		const Vector origin = GetEntityOrigin(m_lastEnemy);
		if (origin != nullvec)
		{
			m_chosenGoalIndex = g_waypoint->FindNearest(origin, 9999999.0f, -1, m_lastEnemy);
			if (IsValidWaypoint(m_chosenGoalIndex))
				return m_chosenGoalIndex;
		}
	}

	return m_chosenGoalIndex = g_waypoint->m_otherPoints.IsEmpty() ? -1 : g_waypoint->m_otherPoints.GetRandomElement();
}

bool Bot::GoalIsValid(void)
{
	const int goal = GetCurrentGoalID();
	if (!IsValidWaypoint(goal)) // not decided about a goal
		return false;
	else if (goal == m_currentWaypointIndex) // no nodes needed
		return true;
	else if (m_navNode.IsEmpty()) // no path calculated
		return false;

	return goal == m_navNode.Last();
}

float Bot::JumpHorizon(const Vector& target, bool crouched) const
{
	if (!ebot_jump_safety.GetBool())
		return 1.0f;
	const float gravity = cmaxf(1.0f, engine->GetGravity() * (pev->gravity > 0 ? pev->gravity : 1.0f));
	const float dz = target.z - (crouched ? 18 : 36) - pev->origin.z + ((pev->flags & FL_DUCKING) ? 18 : 36);
	const float vertical = (pev->flags & (FL_ONGROUND | FL_PARTIALGROUND)) ? 268.0f : pev->velocity.z;
	const float descent = (vertical + csqrtf(cmaxf(0.0f, vertical * vertical - 2 * gravity * dz))) / gravity;
	const float travel = (target - pev->origin).GetLength2D() / cmaxf(1.0f, cmaxf(pev->maxspeed, pev->velocity.GetLength2D()));
	return cclampf(cmaxf(travel, descent) + 0.15f, 0.15f, 4.0f);
}

bool Bot::HasLandingSupport(const Vector& center, bool crouched, int* reason) const
{
	TraceResult ground{};
	// Hull origins sit at the player's center. Limit the trace to one step below it.
	TraceHull(center + Vector(0, 0, 2), center - Vector(0, 0, 18), true,
		crouched ? head_hull : human_hull, pev->pContainingEntity, &ground);
	if (!ground.fStartSolid && !ground.fAllSolid && ground.flFraction < 1.0f &&
		ground.vecPlaneNormal.z >= 0.7f)
	{
		const float horizon = JumpHorizon(center, crouched);
		bool supported = !PlatformExpiring(ground.pHit, horizon);
		if (ebot_jump_safety.GetBool() && ground.pHit != nullptr && !FNullEnt(ground.pHit) && ground.pHit->v.movetype == MOVETYPE_PUSH &&
			ground.pHit->v.velocity.GetLengthSquared() > 1)
		{
			const auto& platform = ground.pHit->v;
			const Vector relative = center - platform.velocity * (horizon - 0.15f);
			supported = supported && relative.x >= platform.absmin.x && relative.x <= platform.absmax.x &&
				relative.y >= platform.absmin.y && relative.y <= platform.absmax.y &&
				cabsf(platform.velocity.z * (horizon - 0.15f)) <= 18;
		}
		if (supported)
			return true;
	}
	if (reason)
	{
		TraceResult below{};
		TraceHull(center, center - Vector(0, 0, 256), true, crouched ? head_hull : human_hull,
			pev->pContainingEntity, &below);
		*reason = ground.flFraction >= 1.0f && below.flFraction < 1.0f ? 2 : 1;
	}
	return false;
}

bool Bot::FailedLink(int from, int to) const
{
	for (const auto& edge : m_safety.edges)
		if (edge.from == from && edge.to == to && edge.until > engine->GetTime())
			return true;
	return false;
}

void Bot::RememberFailure(int from, int to)
{
	if (!IsValidWaypoint(from) || !IsValidWaypoint(to) || from == to)
		return;
	const float now = engine->GetTime();
	RouteFailure* entry = nullptr;
	for (auto& edge : m_safety.edges)
		if (edge.from == from && edge.to == to)
		{
			if (edge.until > now)
				return;
			entry = &edge;
			break;
		}
	if (!entry)
	{
		entry = &m_safety.edges[m_safety.next];
		m_safety.next = (m_safety.next + 1) % ARRAYSIZE_HLSDK(m_safety.edges);
		*entry = RouteFailure{};
	}
	entry->from = from;
	entry->to = to;
	entry->strikes = ebot_failure_memory.GetBool() && now < entry->until + 60 ?
		cmin(entry->strikes + 1, 4) : 1;
	entry->until = now + static_cast<float>(4 << (entry->strikes - 1));
	RecordNavigation(to, from, true);
	++m_failures;
}

void Bot::RejectLink(int from, int to, bool missed)
{
	const float now = engine->GetTime();
	if (IsValidWaypoint(to))
		m_rejectedLanding = g_waypoint->GetPath(to)->origin;
	RememberFailure(from, to);
	m_safety.jumpTo = -1;
	m_safety.brakeUntil = now + 0.2f;
	m_currentTravelFlags = 0;
	m_jumpFinished = false;
	m_jumpTime = 0.0f;
	m_moveSpeed = m_strafeSpeed = 0.0f;
	m_moveToGoal = m_checkTerrain = false;
	pev->button &= ~IN_JUMP;
	DeleteSearchNodes();

	int anchor = from;
	if (missed)
	{
		// Reattach to the actual floor, even when a higher node is closer in 3D.
		anchor = -1;
		float best = SquaredF(384.0f);
		const float feet = pev->origin.z - ((pev->flags & FL_DUCKING) ? 18.0f : 36.0f);
		for (int i = 0; i < g_numWaypoints; ++i)
		{
			const auto* node = g_waypoint->GetPath(i);
			if (!node || i == to || (node->flags & (m_isZombieBot ? WAYPOINT_HUMANONLY : WAYPOINT_ZOMBIEONLY)))
				continue;
			const float floor = node->origin.z - ((node->flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f);
			const float distance = (node->origin - pev->origin).GetLengthSquared();
			if (distance >= best || cabsf(floor - feet) > 24.0f ||
				!g_waypoint->IsNodeReachable(pev->origin, node->origin))
				continue;
			best = distance;
			anchor = i;
		}
	}
	m_currentWaypointIndex = -1;
	m_cachedWaypointIndex = anchor;
	ChangeWptIndex(anchor);
	m_navTimeset = now;
	m_waypointOrigin = m_destOrigin = IsValidWaypoint(anchor) ? m_waypoint.origin : pev->origin;
}

void Bot::CheckJumpRecovery()
{
	const int to = m_safety.jumpTo;
	if (!m_isAlive || m_localNavigation.active || !IsValidWaypoint(to) || IsInWater() || IsOnLadder())
	{
		m_safety.jumpTo = -1;
		return;
	}
	if (!IsOnFloor())
	{
		m_safety.airborne = true;
		if (ebot_jump_safety.GetBool() && engine->GetTime() >= m_safety.nextAirCheck)
		{
			m_safety.nextAirCheck = engine->GetTime() + 0.12f;
			m_safety.divert = false;
			const auto* landing = g_waypoint->GetPath(to);
			if (!(landing->flags & (WAYPOINT_LADDER | WAYPOINT_LIFT)) &&
				!HasLandingSupport(landing->origin, (landing->flags & WAYPOINT_CROUCH) != 0))
			{
				float best = SquaredF(256.0f);
				// Only consider the takeoff node and neighbors of the planned landing.
				for (int i = -1; i < Const_MaxPathIndex; ++i)
				{
					const int index = i < 0 ? m_safety.jumpFrom : landing->index[i];
					if (!IsValidWaypoint(index) || index == to)
						continue;
					const auto* ledge = g_waypoint->GetPath(index);
					const Vector delta = ledge->origin - pev->origin;
					const float range = delta.GetLengthSquared2D();
					const bool low = (ledge->flags & WAYPOINT_CROUCH) != 0;
					if (range >= best || delta.z < -112 || delta.z > 32 ||
						(ledge->flags & (m_isZombieBot ? WAYPOINT_HUMANONLY : WAYPOINT_ZOMBIEONLY)) ||
						ZoneBlocks(pev->origin, ledge->origin, LaserTeamMask()) ||
						MapLaserBlocksMovement(GetBottomOrigin(GetEntity()), ledge->origin - Vector(0,0,low ? 18 : 36), low, true, LaserTeamMask()))
						continue;
					const float g = cmaxf(1, engine->GetGravity() * (pev->gravity > 0 ? pev->gravity : 1));
					const float dz = delta.z + ((pev->flags & FL_DUCKING) ? 18 : 36) - (low ? 18 : 36);
					const float disc = SquaredF(pev->velocity.z) - 2 * g * dz;
					if (disc < 0)
						continue;
					const float time = (pev->velocity.z + csqrtf(disc)) / g;
					if (time <= 0 || (delta - pev->velocity * time).GetLengthSquared2D() >
						SquaredF(24 + pev->maxspeed * time * 0.6f) || !HasLandingSupport(ledge->origin, low) ||
						DangerousGround(ledge->origin, ledge->origin, low))
						continue;
					TraceResult clear{};
					TraceHull(pev->origin, ledge->origin, true, low ? head_hull : human_hull, GetEntity(), &clear);
					if (clear.fStartSolid || clear.fAllSolid || clear.flFraction < 1)
						continue;
					best = range;
					m_safety.divert = true;
					m_safety.airTarget = ledge->origin;
				}
			}
		}
		return;
	}
	if (!m_safety.airborne && engine->GetTime() < m_safety.takeoff + 0.4f)
		return;
	m_safety.jumpTo = -1;
	const auto* node = g_waypoint->GetPath(to);
	const float feet = pev->origin.z - ((pev->flags & FL_DUCKING) ? 18.0f : 36.0f);
	const float target = node->origin.z - ((node->flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f);
	if (feet < target - 24.0f || (pev->origin - node->origin).GetLengthSquared2D() >
		SquaredF(cmaxf(64.0f, static_cast<float>(node->radius))))
		RejectLink(m_safety.jumpFrom, to, true);
}

void Bot::SteerToLedge(float& forward, float& strafe)
{
	if (!m_safety.divert || m_safety.jumpTo < 0 || !m_isAlive || IsOnFloor() ||
		!ebot_jump_safety.GetBool() || m_script.moveUntil > engine->GetTime())
		return;
	const Vector delta = m_safety.airTarget - pev->origin - pev->velocity * 0.12f;
	if (delta.GetLengthSquared2D() < 4)
		return;
	MakeVectors(Vector(0, m_moveAngles.y, 0));
	const Vector steer = delta.Normalize2D() * pev->maxspeed;
	forward = steer | g_pGlobals->v_forward;
	strafe = steer | g_pGlobals->v_right;
}

void Bot::GuardRetreat(float& forward, float& strafe, int& buttons)
{
	if (!m_isAlive || m_localNavigation.active || !IsOnFloor() || IsInWater() || IsOnLadder())
		return;
	if (m_safety.brakeUntil <= engine->GetTime())
	{
		if (forward >= 0.0f || (m_currentTravelFlags & (PATHFLAG_JUMP | PATHFLAG_DROP)) ||
			(FNullEnt(m_enemy) && !m_isReloading))
			return;
		MakeVectors(Vector(0, m_moveAngles.y, 0));
		const Vector wish = g_pGlobals->v_forward * forward + g_pGlobals->v_right * strafe;
		const Vector step = wish.Normalize2D() * cclampf(wish.GetLength2D() * 0.23f, 24.0f, 80.0f);
		const bool ducking = (pev->flags & FL_DUCKING) != 0;
		if (HasLandingSupport(pev->origin + step * 0.5f, ducking) && HasLandingSupport(pev->origin + step, ducking) &&
			(!m_navNode.IsEmpty() || !DangerousGround(pev->origin, pev->origin + step, ducking)))
			return;
	}
	forward = strafe = 0.0f;
	buttons &= ~(IN_JUMP | IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT);
}

// this function is a main path navigation
bool Bot::DoWaypointNav(void)
{
	if (m_script.pathPaused)
	{
		m_moveToGoal = m_checkTerrain = false;
		m_moveSpeed = m_strafeSpeed = 0.0f;
		m_navTimeset = engine->GetTime();
		return false;
	}
	// check if we need to find a waypoint...
	if (!IsValidWaypoint(m_currentWaypointIndex))
		GetValidWaypoint();
	else if (m_waypointOrigin != nullvec)
	{
		m_cachedWaypointIndex = m_currentWaypointIndex;
		m_destOrigin = m_waypointOrigin;

		if (!(m_waypointFlags & WAYPOINT_LADDER) && cabsf(m_destOrigin.z - pev->origin.z) > ebot_stuck_detect_height.GetFloat())
		{
			m_isStuck = true;
			DeleteSearchNodes();
			m_currentWaypointIndex = -1;
			FindWaypoint(false);
			SetWaypointOrigin();
			return false;
		}
	}

	if (!m_jumpFinished && (m_currentTravelFlags & PATHFLAG_JUMP) && IsOnFloor() &&
		!(m_waypointFlags & (WAYPOINT_LADDER | WAYPOINT_LIFT)) &&
		!HasLandingSupport(m_destOrigin, (m_waypointFlags & WAYPOINT_CROUCH) != 0, &m_rejectReason))
	{
		RejectLink(m_prevWptIndex, m_currentWaypointIndex, false);
		return false;
	}

	// this waypoint has additional travel flags - care about them
	if (!m_jumpFinished && m_currentTravelFlags & PATHFLAG_JUMP && !m_isSlowThink &&
		(IsOnFloor() || IsOnLadder() || IsInWater()) &&
		!MapLaserBlocksMovement(pev->origin + Vector(0.0f, 0.0f, (pev->flags & FL_DUCKING) ? VEC_DUCK_HULL_MIN.z : VEC_HULL_MIN.z),
			m_destOrigin + Vector(0.0f, 0.0f, (m_waypointFlags & WAYPOINT_CROUCH) ? VEC_DUCK_HULL_MIN.z : VEC_HULL_MIN.z),
			false, true, LaserTeamMask()))
	{
		// cheating for jump, bots cannot do some hard jumps and double jumps too
		// who cares about double jump for bots? :)

		auto jump = [&](void)
		{
			IgnoreCollisionShortly();
			if (ebot_use_old_jump_method.GetBool())
			{
				pev->velocity.x = (m_destOrigin.x - pev->origin.x) * (1.0f + (pev->maxspeed / 500.0f) + pev->gravity);
				pev->velocity.y = (m_destOrigin.y - pev->origin.y) * (1.0f + (pev->maxspeed / 500.0f) + pev->gravity);
			}
			else
			{
				const Vector myOrigin = GetBottomOrigin(GetEntity());
				Vector waypointOrigin = m_destOrigin;

				Vector walkableOrigin1 = GetWalkablePosition(waypointOrigin + pev->velocity * m_frameInterval, GetEntity(), true);
				Vector walkableOrigin2 = GetWalkablePosition(waypointOrigin + pev->velocity * -m_frameInterval, GetEntity(), true);

				if (m_waypointFlags & WAYPOINT_CROUCH)
					waypointOrigin.z -= 18.0f;
				else
					waypointOrigin.z -= 36.0f;

				if (walkableOrigin1 != nullvec && (waypointOrigin - walkableOrigin1).GetLengthSquared() < SquaredF(8.0f))
					waypointOrigin = walkableOrigin1;
				else if (walkableOrigin2 != nullvec && (waypointOrigin - walkableOrigin2).GetLengthSquared() < SquaredF(8.0f))
					waypointOrigin = walkableOrigin2;

				const float heightDifference = waypointOrigin.z - myOrigin.z;
				if (pev->maxspeed <= 0.0f)
					return;
				const float timeToReachWaypoint = csqrtf(SquaredF(waypointOrigin.x - myOrigin.x) + SquaredF(waypointOrigin.y - myOrigin.y) + SquaredF(waypointOrigin.z - myOrigin.z)) / pev->maxspeed;
				if (timeToReachWaypoint <= 0.0f)
					return;
				pev->velocity.x = (waypointOrigin.x - myOrigin.x) / timeToReachWaypoint;
				pev->velocity.y = (waypointOrigin.y - myOrigin.y) / timeToReachWaypoint;
				pev->velocity.z = (heightDifference * pev->gravity * SquaredF(timeToReachWaypoint)) / timeToReachWaypoint;
			}
		};

		jump();
		pev->button |= (IN_DUCK | IN_JUMP);
		jump();

		m_safety.jumpFrom = m_prevWptIndex;
		m_safety.jumpTo = m_currentWaypointIndex;
		m_safety.takeoff = engine->GetTime();
		m_safety.airborne = m_safety.divert = false;
		m_safety.nextAirCheck = 0;
		m_jumpFinished = true;
		m_checkTerrain = false;
	}
	else if (m_waypointFlags & WAYPOINT_CROUCH && !(m_waypointFlags & WAYPOINT_CAMP))
		pev->button |= IN_DUCK;

	const float inter = (m_frameInterval + g_pGlobals->frametime) * 0.54f;
	float waypointDistance = 0.0f;
	float waypointDistance2 = 0.0f;
	const Vector origin = pev->origin + pev->velocity * inter;
	const Vector wpOrigin = m_destOrigin + pev->velocity * -inter;

	if (m_waypointFlags & WAYPOINT_LADDER || IsOnLadder())
	{
		waypointDistance = (origin - wpOrigin).GetLengthSquared();
		waypointDistance2 = (pev->origin - m_destOrigin).GetLengthSquared();
		m_aimStopTime = 0.0f;
		if (m_destOrigin.z >= (origin.z + 16.0f))
			m_destOrigin = m_waypoint.origin + Vector(0, 0, 16.0f);
		else if (m_destOrigin.z < origin.z + 16.0f && !IsOnLadder() && IsOnFloor())
		{
			m_moveSpeed = csqrtf(waypointDistance);
			if (m_moveSpeed < 150.0f)
				m_moveSpeed = 150.0f;
			else if (m_moveSpeed > pev->maxspeed)
				m_moveSpeed = pev->maxspeed;
		}
	}
	else if (!(pev->flags & FL_ONGROUND) && m_jumpTime > engine->GetTime()) // jumping
	{
		waypointDistance = (origin - wpOrigin).GetLengthSquared();
		waypointDistance2 = (pev->origin - m_destOrigin).GetLengthSquared();
	}
	else
	{
		waypointDistance = (origin - wpOrigin).GetLengthSquared2D();
		waypointDistance2 = (pev->origin - m_destOrigin).GetLengthSquared2D();
	}

	float desiredDistance;

	// initialize the radius for a special waypoint type, where the wpt is considered to be reached
	const bool dropping = (m_currentTravelFlags & PATHFLAG_DROP) != 0;
	if (dropping)
	{
		if (!IsOnFloor() || cabsf(pev->origin.z - m_destOrigin.z) > 24.0f)
			return false;
		desiredDistance = SquaredF(16.0f);
	}
	else if (m_currentTravelFlags & PATHFLAG_JUMP)
		desiredDistance = SquaredF(4.0f);
	else if (m_waypointFlags & WAYPOINT_LIFT)
		desiredDistance = SquaredF(48.0f);
	else if (m_waypointFlags & WAYPOINT_LADDER)
		desiredDistance = SquaredF(24.0f);
	else if (m_waypoint.radius > 4)
		desiredDistance = SquaredI(m_waypoint.radius);
	else
		desiredDistance = SquaredF(4.0f);

	if (m_jumpTime + 0.5f > engine->GetTime() && !IsOnFloor() && !IsOnLadder() && !IsInWater())
		waypointDistance = 9999999999.0f;
	else if (!dropping)
		desiredDistance += cmax(inter, 68.0f - static_cast<float>(m_waypoint.radius)) / inter;

	if (waypointDistance < desiredDistance || waypointDistance2 < desiredDistance)
	{
		// did we reach a destination waypoint?
		if (GetCurrentGoalID() == m_currentWaypointIndex)
			return true;
		else if (m_navNode.IsEmpty())
			return false;

		if ((g_mapType & MAP_DE) && g_bombPlanted && m_team == TEAM_COUNTER && GetCurrentTaskID() != TASK_ESCAPEFROMBOMB && IsValidWaypoint(GetCurrentGoalID()))
		{
			const Vector bombOrigin = CheckBombAudible();

			// bot within 'hearable' bomb tick noises?
			if (bombOrigin != nullvec)
			{
				if ((bombOrigin - g_waypoint->GetPath(GetCurrentGoalID())->origin).GetLengthSquared() > SquaredF(512.0f))
					g_waypoint->SetGoalVisited(GetCurrentGoalID()); // doesn't hear so not a good goal
			}
			else
				g_waypoint->SetGoalVisited(GetCurrentGoalID()); // doesn't hear so not a good goal
		}

		HeadTowardWaypoint(); // do the actual movement checking
		return false;
	}

	return false;
}

class PriorityQueue
{
public:
	PriorityQueue(void);
	~PriorityQueue(void);

	inline bool IsEmpty(void) { return !m_size; }
	inline int Size(void) { return m_size; }
	bool Insert(const int value, const float priority);
	int Remove(void);

private:
	struct HeapNode
	{
		int id;
		float priority;
	} *m_heap = nullptr;

	int m_size;
	int m_heapSize;

	void HeapSiftDown(const int subRoot);
	void HeapSiftUp(void);
};

PriorityQueue::PriorityQueue(void)
{
	m_size = 0;
	m_heapSize = g_numWaypoints * 2;
	m_heap = static_cast<HeapNode*>(malloc(sizeof(HeapNode) * m_heapSize));
	if (m_heap == nullptr)
		m_heapSize = 0;
}

PriorityQueue::~PriorityQueue(void)
{
	free(m_heap);
}

// inserts a value into the priority queue
bool PriorityQueue::Insert(const int value, const float priority)
{
	if (m_size >= m_heapSize)
	{
		const int capacity = m_heapSize + 100;
		auto* resized = static_cast<HeapNode*>(realloc(m_heap, sizeof(HeapNode) * capacity));
		if (resized == nullptr)
			return false;

		m_heap = resized;
		m_heapSize = capacity;
	}

	m_heap[m_size].priority = priority;
	m_heap[m_size].id = value;

	m_size++;
	HeapSiftUp();
	return true;
}

// removes the smallest item from the priority queue
int PriorityQueue::Remove(void)
{
	if (m_size == 0)
		return -1;

	const int retID = m_heap[0].id;
	m_size--;
	m_heap[0] = m_heap[m_size];
	HeapSiftDown(0);
	return retID;
}

void PriorityQueue::HeapSiftDown(const int subRoot)
{
	if (m_heap == nullptr)
		return;

	int parent = subRoot;
	int child = (2 * parent) + 1;

	const HeapNode ref = m_heap[parent];

	while (child < m_size)
	{
		const int rightChild = (2 * parent) + 2;
		if (rightChild < m_size)
		{
			if (m_heap[rightChild].priority < m_heap[child].priority)
				child = rightChild;
		}

		if (ref.priority <= m_heap[child].priority)
			break;

		m_heap[parent] = m_heap[child];
		parent = child;
		child = (2 * parent) + 1;
	}

	m_heap[parent] = ref;
}

void PriorityQueue::HeapSiftUp(void)
{
	if (m_heap == nullptr)
		return;

	int child = m_size - 1;

	while (child)
	{
		const int parent = (child - 1) / 2;
		if (m_heap[parent].priority <= m_heap[child].priority)
			break;

		const HeapNode temp = m_heap[child];
		m_heap[child] = m_heap[parent];
		m_heap[parent] = temp;
		child = parent;
	}
}

inline const float GF_CostHuman(const int index, const int parent, const int team, const float gravity, const bool isZombie)
{
	const Path* path = g_waypoint->GetPath(index);
	if (path == nullptr)
		return 65355.0f;

	if (path->flags & WAYPOINT_AVOID)
		return 65355.0f;

	if (isZombie)
	{
		if (path->flags & WAYPOINT_HUMANONLY)
			return 65355.0f;
	}
	else
	{
		if (path->flags & WAYPOINT_ZOMBIEONLY)
			return 65355.0f;

		if (path->flags & WAYPOINT_DJUMP)
			return 65355.0f;
	}

	if (path->flags & WAYPOINT_ONLYONE)
	{
		for (const auto& client : g_clients)
		{
			if (FNullEnt(client.ent))
				continue;

			if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || team != client.team)
				continue;

			const float distance = (client.origin - path->origin).GetLengthSquared();
			if (distance < SquaredI(path->radius + 64))
				return 65355.0f;
		}
	}

	int count = 0;
	float totalDistance = 0.0f;
	const Vector waypointOrigin = path->origin;
	for (const auto& client : g_clients)
	{
		if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || team == client.team || !IsZombieEntity(client.ent))
			continue;

		const float distance = ((client.ent->v.origin + client.ent->v.velocity * g_pGlobals->frametime) - waypointOrigin).GetLengthSquared();
		if (distance < SquaredI(path->radius + 128))
			count++;

		totalDistance += distance;
	}

	if (count > 0 && totalDistance > 0.0f)
	{
		float baseCost = g_waypoint->GetPathDistance(index, parent);
		baseCost *= count;
		baseCost += totalDistance;
		return baseCost;
	}

	return 1.0f;
}

inline const float GF_CostCareful(const int index, const int parent, const int team, const float gravity, const bool isZombie)
{
	const Path* path = g_waypoint->GetPath(index);
	if (path == nullptr)
		return 65355.0f;

	if (path->flags & WAYPOINT_AVOID)
		return 65355.0f;

	if (isZombie)
	{
		if (path->flags & WAYPOINT_HUMANONLY)
			return 65355.0f;
	}
	else
	{
		if (path->flags & WAYPOINT_ZOMBIEONLY)
			return 65355.0f;

		if (path->flags & WAYPOINT_DJUMP)
			return 65355.0f;
	}

	if (path->flags & WAYPOINT_ONLYONE)
	{
		for (const auto& client : g_clients)
		{
			if (FNullEnt(client.ent))
				continue;

			if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || team != client.team)
				continue;

			const float distance = (client.origin - path->origin).GetLengthSquared();
			if (distance < SquaredI(path->radius + 64))
				return 65355.0f;
		}
	}

	if (isZombie)
	{
		if (path->flags & WAYPOINT_DJUMP)
		{
			int count = 0;
			for (const auto& client : g_clients)
			{
				if (FNullEnt(client.ent))
					continue;

				if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || client.team != team)
					continue;

				if ((client.origin - path->origin).GetLengthSquared() < SquaredI(512 + path->radius))
					count++;
				else if (IsVisible(path->origin, client.ent))
					count++;
			}

			// don't count me
			if (count < 2)
				return 65355.0f;

			float baseCost = g_waypoint->GetPathDistance(index, parent);
			baseCost /= count;
			return baseCost;
		}
	}

	return 1.0f;
}

inline const float GF_CostNormal(const int index, const int parent, const int team, const float gravity, const bool isZombie)
{
	const Path* path = g_waypoint->GetPath(index);
	if (path == nullptr)
		return 65355.0f;

	if (path->flags & WAYPOINT_AVOID)
		return 65355.0f;

	if (isZombie)
	{
		if (path->flags & WAYPOINT_HUMANONLY)
			return 65355.0f;
	}
	else
	{
		if (path->flags & WAYPOINT_ZOMBIEONLY)
			return 65355.0f;

		if (path->flags & WAYPOINT_DJUMP)
			return 65355.0f;
	}

	if (path->flags & WAYPOINT_ONLYONE)
	{
		for (const auto& client : g_clients)
		{
			if (FNullEnt(client.ent))
				continue;

			if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || team != client.team)
				continue;

			const float distance = (client.origin - path->origin).GetLengthSquared();
			if (distance < SquaredI(path->radius + 64))
				return 65355.0f;
		}
	}

	if (isZombie)
	{
		if (path->flags & WAYPOINT_DJUMP)
		{
			int count = 0;
			for (const auto& client : g_clients)
			{
				if (FNullEnt(client.ent))
					continue;

				if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || client.team != team)
					continue;

				if ((client.origin - path->origin).GetLengthSquared() < SquaredI(512 + path->radius))
					count++;
				else if (IsVisible(path->origin, client.ent))
					count++;
			}

			// don't count me
			if (count < 2)
				return 65355.0f;

			float baseCost = g_waypoint->GetPathDistance(index, parent);
			baseCost /= count;
			return baseCost;
		}
	}

	if (path->flags & WAYPOINT_LADDER)
		return g_waypoint->GetPathDistance(index, parent);

	return 1.0f;
}

inline const float GF_CostRusher(const int index, const int parent, const int team, const float gravity, const bool isZombie)
{
	const Path* path = g_waypoint->GetPath(index);
	if (path == nullptr)
		return 65355.0f;

	if (path->flags & WAYPOINT_AVOID)
		return 65355.0f;

	if (isZombie)
	{
		if (path->flags & WAYPOINT_HUMANONLY)
			return 65355.0f;
	}
	else
	{
		if (path->flags & WAYPOINT_ZOMBIEONLY)
			return 65355.0f;

		if (path->flags & WAYPOINT_DJUMP)
			return 65355.0f;
	}

	if (path->flags & WAYPOINT_ONLYONE)
	{
		for (const auto& client : g_clients)
		{
			if (FNullEnt(client.ent))
				continue;

			if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || team != client.team)
				continue;

			const float distance = (client.origin - path->origin).GetLengthSquared();
			if (distance < SquaredI(path->radius + 64))
				return 65355.0f;
		}
	}

	// rusher bots never wait for boosting
	if (path->flags & WAYPOINT_DJUMP)
		return 65355.0f;

	const float baseCost = g_waypoint->GetPathDistance(index, parent);
	if (path->flags & WAYPOINT_CROUCH)
		return baseCost;

	return 1.0f;
}

inline const float GF_CostNoHostage(const int index, const int parent, const int team, const float gravity, const bool isZombie)
{
	const Path* path = g_waypoint->GetPath(parent);
	if (path == nullptr)
		return 65355.0f;

	if (path->flags & WAYPOINT_SPECIFICGRAVITY)
		return 65355.0f;

	if (path->flags & WAYPOINT_CROUCH)
		return 65355.0f;

	if (path->flags & WAYPOINT_LADDER)
		return 65355.0f;

	if (path->flags & WAYPOINT_AVOID)
		return 65355.0f;

	if (path->flags & WAYPOINT_WAITUNTIL)
		return 65355.0f;

	if (path->flags & WAYPOINT_JUMP)
		return 65355.0f;

	if (path->flags & WAYPOINT_DJUMP)
		return 65355.0f;

	const Path* source = g_waypoint->GetPath(index);
	if (source == nullptr)
		return 65355.0f;

	for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
	{
		if (source->index[slot] == parent &&
			(source->connectionFlags[slot] & (PATHFLAG_JUMP | PATHFLAG_DOUBLE)))
			return 65355.0f;
	}

	return g_waypoint->GetPathDistance(index, parent);
}

inline const float HF_Distance(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return (startOrigin - goalOrigin).GetLengthSquared();
}

inline const float HF_Distance2D(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return (startOrigin - goalOrigin).GetLengthSquared2D();
}

inline const float HF_Chebyshev(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return cmaxf(cmaxf(cabsf(startOrigin.x - goalOrigin.x), cabsf(startOrigin.y - goalOrigin.y)), cabsf(startOrigin.z - goalOrigin.z));
}

inline const float HF_Chebyshev2D(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return cmaxf(cabsf(startOrigin.x - goalOrigin.x), cabsf(startOrigin.y - goalOrigin.y));
}

inline const float HF_Manhattan(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return cabsf(startOrigin.x - goalOrigin.x) + cabsf(startOrigin.y - goalOrigin.y) + cabsf(startOrigin.z - goalOrigin.z);
}

inline const float HF_Manhattan2D(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;
	return cabsf(startOrigin.x - goalOrigin.x) + cabsf(startOrigin.y - goalOrigin.y);
}

inline const float HF_Euclidean(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;

	return (startOrigin - goalOrigin).GetLength();
}

inline const float HF_Euclidean2D(const int start, const int goal)
{
	const Vector startOrigin = g_waypoint->GetPath(start)->origin;
	const Vector goalOrigin = g_waypoint->GetPath(goal)->origin;

	return (startOrigin - goalOrigin).GetLength2D();
}

// this function finds a path from srcIndex to destIndex
int Bot::FallbackWaypoint(const Vector& threat, float limit)
{
	const int start = g_waypoint->FindNearestInCircle(pev->origin, 512.0f);
	if (!IsValidWaypoint(start))
		return -1;
	std::unique_ptr<float[]> distance(new(std::nothrow) float[g_numWaypoints]);
	if (!distance)
		return -1;
	std::fill(distance.get(), distance.get() + g_numWaypoints, FLT_MAX);
	distance[start] = 0;
	PriorityQueue queue;
	if (!queue.Insert(start, 0))
		return -1;
	float score = (threat - pev->origin).GetLength();
	int best = -1;
	while (!queue.IsEmpty())
	{
		const int index = queue.Remove();
		const auto* node = g_waypoint->GetPath(index);
		int exits = 0;
		for (int next : node->index)
		{
			if (!IsValidWaypoint(next) || FailedLink(index, next))
				continue;
			const auto* target = g_waypoint->GetPath(next);
			if ((target->flags & (m_isZombieBot ? WAYPOINT_HUMANONLY : WAYPOINT_ZOMBIEONLY)) ||
				ZoneBlocks(node->origin, target->origin, LaserTeamMask()))
				continue;
			++exits;
			const float cost = distance[index] + (target->origin - node->origin).GetLength();
			if (cost <= limit && cost < distance[next])
			{
				distance[next] = cost;
				if (!queue.Insert(next, cost))
					return -1;
			}
		}
		const float candidate = (node->origin - threat).GetLength() - distance[index] * 0.2f;
		if (exits && candidate > score && !IsWaypointOccupied(index))
		{
			score = candidate;
			best = index;
		}
	}
	return best;
}

float Waypoint::GetGraphPathDistance(int source, int destination)
{
	if (!IsValidWaypoint(source) || !IsValidWaypoint(destination))
		return -1.0f;
	struct CachedDistance { uint32 revision; int source, destination; float distance; bool valid; };
	static CachedDistance cache[128]{};
	auto& entry = cache[(source * 31 + destination) % 128];
	if (m_paths == m_activePaths && entry.valid && entry.revision == m_activeGraphRevision &&
		entry.source == source && entry.destination == destination)
		return entry.distance;
	const int count = g_numWaypoints;
	std::unique_ptr<float[]> distance(new(std::nothrow) float[count]);
	std::unique_ptr<bool[]> visited(new(std::nothrow) bool[count]{});
	if (!distance || !visited)
		return -1.0f;
	for (int index = 0; index < count; ++index)
		distance[index] = FLT_MAX;
	distance[source] = 0.0f;

	PriorityQueue queue;
	if (!queue.Insert(source, 0.0f))
		return -1.0f;
	while (!queue.IsEmpty())
	{
		const int index = queue.Remove();
		if (index == destination)
		{
			if (m_paths == m_activePaths)
				entry = {m_activeGraphRevision, source, destination, distance[index], true};
			return distance[index];
		}
		if (visited[index])
			continue;
		visited[index] = true;
		const Path* current = GetPath(index);
		for (int next : current->index)
		{
			if (!IsValidWaypoint(next) || visited[next])
				continue;
			const float cost = distance[index] + (GetPath(next)->origin - current->origin).GetLength();
			if (cost < distance[next])
			{
				distance[next] = cost;
				if (!queue.Insert(next, cost))
					return -1.0f;
			}
		}
	}
	return -1.0f;
}

void Bot::FindPath(int srcIndex, int destIndex)
{
	if (g_pathTimer > engine->GetTime() && !m_navNode.IsEmpty())
		return;

	if (g_gameVersion == HALFLIFE)
	{
		FindShortestPath(srcIndex, destIndex);
		return;
	}

	// if we're stuck, find nearest waypoint
	if (!IsValidWaypoint(srcIndex))
	{
		const int index = FindWaypoint(false);
		if (IsValidWaypoint(index))
			srcIndex = index;
		else
		{
			const int secondIndex = g_waypoint->FindNearest(pev->origin + pev->velocity * m_frameInterval, 1024.0f, -1, GetEntity());
			if (IsValidWaypoint(secondIndex))
				srcIndex = secondIndex;
			else
				return;
		}
	}

	if (!IsValidWaypoint(destIndex))
	{
		if (g_waypoint->m_otherPoints.IsEmpty())
			return;

		destIndex = g_waypoint->m_otherPoints.GetRandomElement();
	}
	if (g_waypoint->GetPath(srcIndex) == nullptr || g_waypoint->GetPath(destIndex) == nullptr)
		return;

	if (m_safety.unreachable.from == srcIndex && m_safety.unreachable.to == destIndex &&
		m_safety.unreachable.until > engine->GetTime())
		return;
	if (srcIndex == destIndex)
	{
		DeleteSearchNodes();
		m_navNode.Add(destIndex);
		return;
	}

	const int laserTeamMask = LaserTeamMask();
	const float (*gcalc) (const int, const int, const int, const float, const bool) = nullptr;
	const float (*hcalc) (const int, const int) = nullptr;
	bool useSeed = true;

	if (IsZombieMode() && ebot_zombies_as_path_cost.GetBool() && !m_isZombieBot)
		gcalc = GF_CostHuman;
	else if (m_isBomber || m_isVIP || (g_bombPlanted && m_inBombZone))
	{
		// move faster...
		if (g_timeRoundMid < engine->GetTime())
			gcalc = GF_CostRusher;
		else
			gcalc = GF_CostCareful;
	}
	else if (g_bombPlanted && m_team == TEAM_COUNTER)
		gcalc = GF_CostRusher;
	else if (HasHostage())
	{
		useSeed = false;
		gcalc = GF_CostNoHostage;
	}
	else if (m_personality == PERSONALITY_CAREFUL)
		gcalc = GF_CostCareful;
	else if (m_personality == PERSONALITY_RUSHER)
		gcalc = GF_CostRusher;
	else
		gcalc = GF_CostNormal;

	if (gcalc == nullptr)
		return;

	if (m_2dH)
	{
		switch (m_heuristic)
		{
		case 1:
			hcalc = HF_Distance2D;
			break;
		case 2:
			hcalc = HF_Manhattan2D;
			break;
		case 3:
			hcalc = HF_Chebyshev2D;
			break;
		case 4:
			hcalc = HF_Euclidean2D;
			break;
		default:
			hcalc = HF_Distance2D;
			break;
		}
	}
	else
	{
		switch (m_heuristic)
		{
		case 1:
			hcalc = HF_Distance;
			break;
		case 2:
			hcalc = HF_Manhattan;
			break;
		case 3:
			hcalc = HF_Chebyshev;
			break;
		case 4:
			hcalc = HF_Euclidean;
			break;
		default:
			hcalc = HF_Distance;
			break;
		}
	}

	if (hcalc == nullptr)
		return;

	int i;
	const int waypointCount = g_numWaypoints;
	if (!TakePathSearch())
	{
		++m_deferred;
		return;
	}
	++m_searches;
	std::unique_ptr<AStar_t[]> waypoints(new(std::nothrow) AStar_t[waypointCount]);
	if (!waypoints)
		return;
	for (i = 0; i < waypointCount; i++)
	{
		waypoints[i].g = 0;
		waypoints[i].f = 0;
		waypoints[i].parent = -1;
		waypoints[i].state = State::New;
	}

	// put start node into open list
	const auto srcWaypoint = &waypoints[srcIndex];
	srcWaypoint->g = gcalc(srcIndex, -1, m_team, pev->gravity, m_isZombieBot);
	srcWaypoint->f = srcWaypoint->g + hcalc(srcIndex, destIndex);
	srcWaypoint->state = State::Open;

	PriorityQueue openList;
	if (!openList.Insert(srcIndex, srcWaypoint->f))
		return;
	while (!openList.IsEmpty())
	{
		// remove the first node from the open list
		int currentIndex = openList.Remove();
		if (!IsValidWaypoint(currentIndex))
			break;

		// is the current node the goal node?
		if (currentIndex == destIndex)
		{
			// delete path for new one
			DeleteSearchNodes();

			// set the chosen goal value
			m_chosenGoalIndex = destIndex;

			int hops = 0;
			while (currentIndex >= 0 && currentIndex < waypointCount && hops++ < waypointCount)
			{
				if (!m_navNode.Add(currentIndex))
				{
					DeleteSearchNodes();
					return;
				}
				if (currentIndex == srcIndex)
					break;
				currentIndex = waypoints[currentIndex].parent;
			}
			if (currentIndex != srcIndex)
			{
				DeleteSearchNodes();
				return;
			}

			m_navNode.Reverse();
			m_currentTravelFlags = 0;
			ChangeWptIndex(m_navNode.First());
			SetWaypointOrigin();
			m_destOrigin = m_waypointOrigin;
			m_jumpFinished = false;
			g_pathTimer = engine->GetTime() + 0.25f;
			IgnoreCollisionShortly();

			return;
		}

		const auto currWaypoint = &waypoints[currentIndex];
		if (currWaypoint->state != State::Open)
			continue;

		// put current node into Closed list
		currWaypoint->state = State::Closed;

		// now expand the current node
		for (i = 0; i < Const_MaxPathIndex; i++)
		{
			const int self = g_waypoint->GetPath(currentIndex)->index[i];
			if (!IsValidWaypoint(self) || FailedLink(currentIndex, self) ||
				ZoneBlocks(g_waypoint->GetPath(currentIndex)->origin, g_waypoint->GetPath(self)->origin, laserTeamMask))
				continue;

			const int32 flags = g_waypoint->GetPath(self)->flags;
			if (flags & WAYPOINT_FALLCHECK)
			{
				TraceResult tr{};
				const Vector origin = g_waypoint->GetPath(self)->origin;
				TraceLine(origin, origin - Vector(0.0f, 0.0f, 60.0f), false, false, GetEntity(), &tr);
				if (tr.flFraction == 1.0f)
					continue;
			}
			else if (flags & WAYPOINT_SPECIFICGRAVITY)
			{
				if (pev->gravity * (1600.0f - engine->GetGravity()) < g_waypoint->GetPath(self)->gravity)
					continue;
			}

			// calculate the F value as F = G + H
			const float crowdCost = m_behaviorProfile == BotBehaviorProfile::Support && self != destIndex &&
				IsWaypointOccupied(self) ? 384.0f : 0.0f;
			const float g = currWaypoint->g + gcalc(currentIndex, self, m_team, pev->gravity, m_isZombieBot) +
				MapLaserWaypointCost(*g_waypoint->GetPath(currentIndex), *g_waypoint->GetPath(self), laserTeamMask) +
				DamageTriggerCost(*g_waypoint->GetPath(currentIndex), *g_waypoint->GetPath(self)) + crowdCost;
			const float h = hcalc(self, destIndex);
			const float f = g + h;

			const auto childWaypoint = &waypoints[self];
			if (childWaypoint->state == State::New || childWaypoint->f > f)
			{
				// put the current child into open list
				childWaypoint->parent = currentIndex;
				childWaypoint->state = State::Open;
				childWaypoint->g = g;
				childWaypoint->f = f;
				if (!openList.Insert(self, childWaypoint->f))
					return;
			}
		}
	}

	m_safety.unreachable.from = srcIndex;
	m_safety.unreachable.to = destIndex;
	m_safety.unreachable.until = engine->GetTime() + 1.0f;
	// Try a reachable alternative.
	Array <int> PossiblePath;
	for (i = 0; i < g_numWaypoints; i++)
	{
		if (i != srcIndex && waypoints[i].state == State::Closed)
			PossiblePath.Push(i);
	}
	waypoints.reset();
	
	if (!PossiblePath.IsEmpty())
	{
		FindShortestPath(srcIndex, PossiblePath.GetRandomElement());
		return;
	}

	DeleteSearchNodes();
	m_safety.brakeUntil = engine->GetTime() + 0.2f;
}

void Bot::FindShortestPath(int srcIndex, int destIndex)
{
	const int laserTeamMask = LaserTeamMask();
	// if we're stuck, find nearest waypoint
	if (!IsValidWaypoint(srcIndex))
	{
		const int index = FindWaypoint(false);
		if (IsValidWaypoint(index))
			srcIndex = index;
		else
		{
			const int secondIndex = g_waypoint->FindNearest(pev->origin + pev->velocity * m_frameInterval, 1024.0f, -1, GetEntity());
			if (IsValidWaypoint(secondIndex))
				srcIndex = secondIndex;
			else
				return;
		}
	}

	if (g_waypoint->GetPath(srcIndex) == nullptr || g_waypoint->GetPath(destIndex) == nullptr)
		return;

	if (m_safety.unreachable.from == srcIndex && m_safety.unreachable.to == destIndex &&
		m_safety.unreachable.until > engine->GetTime())
		return;
	if (srcIndex == destIndex)
	{
		DeleteSearchNodes();
		m_navNode.Add(destIndex);
		return;
	}

	const int waypointCount = g_numWaypoints;
	if (!TakePathSearch())
	{
		++m_deferred;
		return;
	}
	++m_searches;
	std::unique_ptr<AStar_t[]> waypoints(new(std::nothrow) AStar_t[waypointCount]);
	if (!waypoints)
		return;
	int i;
	for (i = 0; i < waypointCount; i++)
	{
		waypoints[i].f = 0;
		waypoints[i].g = 0;
		waypoints[i].parent = -1;
		waypoints[i].state = State::New;
	}

	// put start node into open list
	const auto srcWaypoint = &waypoints[srcIndex];
	srcWaypoint->f = HF_Chebyshev2D(srcIndex, destIndex);
	srcWaypoint->state = State::Open;

	PriorityQueue openList;
	if (!openList.Insert(srcIndex, srcWaypoint->f))
		return;
	while (!openList.IsEmpty())
	{
		// remove the first node from the open list
		int currentIndex = openList.Remove();
		if (!IsValidWaypoint(currentIndex))
			break;

		// is the current node the goal node?
		if (currentIndex == destIndex)
		{
			// delete path for new one
			DeleteSearchNodes();

			// set the chosen goal value
			m_chosenGoalIndex = destIndex;

			int hops = 0;
			while (currentIndex >= 0 && currentIndex < waypointCount && hops++ < waypointCount)
			{
				if (!m_navNode.Add(currentIndex))
				{
					DeleteSearchNodes();
					return;
				}
				if (currentIndex == srcIndex)
					break;
				currentIndex = waypoints[currentIndex].parent;
			}
			if (currentIndex != srcIndex)
			{
				DeleteSearchNodes();
				return;
			}

			m_navNode.Reverse();
			m_currentTravelFlags = 0;
			ChangeWptIndex(m_navNode.First());
			SetWaypointOrigin();
			m_destOrigin = m_waypointOrigin;
			m_jumpFinished = false;
			g_pathTimer = engine->GetTime() + 0.25f;
			IgnoreCollisionShortly();

			return;
		}

		const auto currWaypoint = &waypoints[currentIndex];
		if (currWaypoint->state != State::Open)
			continue;

		// put current node into Closed list
		currWaypoint->state = State::Closed;

		// now expand the current node
		for (i = 0; i < Const_MaxPathIndex; i++)
		{
			const int self = g_waypoint->GetPath(currentIndex)->index[i];
			if (!IsValidWaypoint(self) || FailedLink(currentIndex, self) ||
				ZoneBlocks(g_waypoint->GetPath(currentIndex)->origin, g_waypoint->GetPath(self)->origin, laserTeamMask))
				continue;

			const int32 flags = g_waypoint->GetPath(self)->flags;
			if (flags & WAYPOINT_FALLCHECK)
			{
				TraceResult tr{};
				const Vector origin = g_waypoint->GetPath(self)->origin;
				TraceLine(origin, origin - Vector(0.0f, 0.0f, 60.0f), false, false, GetEntity(), &tr);
				if (tr.flFraction == 1.0f)
					continue;
			}
			else if (flags & WAYPOINT_SPECIFICGRAVITY)
			{
				if (pev->gravity * (1600.0f - engine->GetGravity()) < g_waypoint->GetPath(self)->gravity)
					continue;
			}

			const float crowdCost = m_behaviorProfile == BotBehaviorProfile::Support && self != destIndex &&
				IsWaypointOccupied(self) ? 384.0f : 0.0f;
			const float cost = currWaypoint->g + HF_Chebyshev2D(currentIndex, self) +
				MapLaserWaypointCost(*g_waypoint->GetPath(currentIndex), *g_waypoint->GetPath(self), laserTeamMask) +
				DamageTriggerCost(*g_waypoint->GetPath(currentIndex), *g_waypoint->GetPath(self)) + crowdCost;
			const float f = HF_Chebyshev2D(self, destIndex) + cost;
			const auto childWaypoint = &waypoints[self];
			if (childWaypoint->state == State::New || childWaypoint->f > f)
			{
				// put the current child into open list
				childWaypoint->parent = currentIndex;
				childWaypoint->state = State::Open;
				childWaypoint->g = cost;
				childWaypoint->f = f;
				if (!openList.Insert(self, childWaypoint->f))
					return;
			}
		}
	}
	m_safety.unreachable.from = srcIndex;
	m_safety.unreachable.to = destIndex;
	m_safety.unreachable.until = engine->GetTime() + 1.0f;
}

void Bot::DeleteSearchNodes(void)
{
	m_navNode.Clear();
}

namespace
{
struct EntityBreakableEntry
{
	int index;
	int serial;
	EntityBreakableRule rule;
	const void* owner;
};

Array<EntityBreakableEntry> entityBreakableRules;

bool BreakableClassListed(const char* entry, const char* classname)
{
	if (*entry == '\0' || *classname == '\0')
		return false;
	const size_t classnameLength = cstrlen(classname);
	constexpr char separators[] = " ,\t\r\n";
	while (*entry != '\0')
	{
		entry += strspn(entry, separators);
		const size_t length = strcspn(entry, separators);
		if (length == classnameLength && cstrncmp(entry, classname, length) == 0)
			return true;
		entry += length;
	}
	return false;
}

bool HasEnemyOnlyBreakableRule(const edict_t* entity)
{
	return BreakableClassListed(ebot_breakable_enemy_only_classnames.GetString(), STRING(entity->v.classname));
}

int GetBreakableTeam(edict_t* entity)
{
	edict_t* owner = entity->v.owner;
	if (IsValidPlayer(owner) && !(owner->v.flags & FL_KILLME))
		return GetTeam(owner);

	// GoldSrc's Counter-Strike team numbers are 1 for T and 2 for CT.
	if (entity->v.team == 1)
		return TEAM_TERRORIST;
	if (entity->v.team == 2)
		return TEAM_COUNTER;
	return TEAM_COUNT;
}

bool BreakableRuleAllowsTeam(EntityBreakableRule rule, edict_t* entity, int botTeam)
{
	switch (rule)
	{
	case EntityBreakableRule::Default:
	case EntityBreakableRule::EitherTeam:
		return true;
	case EntityBreakableRule::Never:
		return false;
	case EntityBreakableRule::TerroristsOnly:
		return GetActiveBotTeamMask(botTeam) == HAZARD_TEAM_T;
	case EntityBreakableRule::CounterTerroristsOnly:
		return GetActiveBotTeamMask(botTeam) == HAZARD_TEAM_CT;
	case EntityBreakableRule::EnemyOnly:
	{
		const int botMask = GetActiveBotTeamMask(botTeam);
		if (botMask == 0)
			return false;
		const int ownerMask = GetActiveBotTeamMask(GetBreakableTeam(entity));
		return ownerMask != 0 && ownerMask != botMask;
	}
	}
	return false;
}
}

void PrunePluginRules()
{
	for (int i = entityBreakableRules.GetElementNumber() - 1; i >= 0; --i)
		if (BridgeOwnerGone(entityBreakableRules[i].owner))
			entityBreakableRules.RemoveAt(i);
}

bool SetEntityBreakableRule(edict_t* entity, EntityBreakableRule rule, const void* owner)
{
	if (entity == nullptr || FNullEnt(entity) || entity->free || (entity->v.flags & FL_KILLME) ||
		IsValidPlayer(entity) || rule < EntityBreakableRule::Default || rule > EntityBreakableRule::CounterTerroristsOnly)
		return false;
	const int index = ENTINDEX(entity);
	for (int slot = 0; slot < entityBreakableRules.GetElementNumber(); ++slot)
	{
		EntityBreakableEntry& entry = entityBreakableRules[slot];
		if (entry.index != index)
			continue;
		if (rule == EntityBreakableRule::Default)
			return entityBreakableRules.RemoveAt(slot);
		entry = EntityBreakableEntry{index, entity->serialnumber, rule, owner};
		return true;
	}
	return rule == EntityBreakableRule::Default || entityBreakableRules.Push(EntityBreakableEntry{index, entity->serialnumber, rule, owner});
}

EntityBreakableRule GetEntityBreakableRule(edict_t* entity)
{
	if (entityBreakableRules.IsEmpty() || entity == nullptr || FNullEnt(entity) || entity->free || (entity->v.flags & FL_KILLME))
		return EntityBreakableRule::Default;
	const int index = ENTINDEX(entity);
	for (int slot = 0; slot < entityBreakableRules.GetElementNumber(); ++slot)
	{
		const EntityBreakableEntry& entry = entityBreakableRules[slot];
		if (entry.index == index && entry.serial == entity->serialnumber)
			return entry.rule;
	}
	return EntityBreakableRule::Default;
}

void ClearEntityBreakableRules()
{
	entityBreakableRules.RemoveAll();
}

bool Bot::AllowsEntityBreakableRule(edict_t* entity) const
{
	return BreakableRuleAllowsTeam(GetEntityBreakableRule(entity), entity, m_team);
}

bool Bot::CanAttackBreakable(edict_t* entity, bool stockBreakable) const
{
	if (entity == nullptr || entity->free || FNullEnt(entity) || (entity->v.flags & FL_KILLME) ||
		entity->v.takedamage == DAMAGE_NO || !(entity->v.health > 0.0f))
		return false;

	const float healthLimit = ebot_breakable_health_limit.GetFloat();
	if (stockBreakable ? !(entity->v.health < healthLimit) : !(entity->v.health <= healthLimit))
		return false;
	if (!stockBreakable &&
		((entity->v.flags & (FL_CLIENT | FL_FAKECLIENT)) ||
			(entity->v.solid != SOLID_BBOX && entity->v.solid != SOLID_SLIDEBOX && entity->v.solid != SOLID_BSP)))
		return false;

	const EntityBreakableRule rule = GetEntityBreakableRule(entity);
	if (rule != EntityBreakableRule::Default)
		return BreakableRuleAllowsTeam(rule, entity, m_team);
	if (HasEnemyOnlyBreakableRule(entity))
		return BreakableRuleAllowsTeam(EntityBreakableRule::EnemyOnly, entity, m_team);
	return stockBreakable || BreakableClassListed(ebot_breakable_classnames.GetString(), STRING(entity->v.classname));
}

bool Bot::HasLiveBreakable() const
{
	return m_breakableEntity != nullptr && !m_breakableEntity->free &&
		m_breakableEntity->serialnumber == m_breakableSerial && CanAttackBreakable(m_breakableEntity, m_stockBreakable);
}

void Bot::SetBreakableTarget(edict_t* entity, const Vector& aim, bool stockBreakable)
{
	m_breakableEntity = entity;
	m_breakableSerial = entity->serialnumber;
	m_stockBreakable = stockBreakable;
	m_breakable = aim;
}

void Bot::CheckTouchEntity(edict_t* entity)
{
	if (entity == nullptr || entity->free || FNullEnt(entity) || (entity->v.flags & FL_KILLME))
		return;

	// if we won't be able to break it, don't try
	if (entity->v.takedamage == DAMAGE_NO)
	{
		// defuse bomb
		if (m_team == TEAM_COUNTER && cstrcmp(GetWorldModelName(entity), "c4.mdl") == 0)
		{
			if (GetCurrentTaskID() != TASK_DEFUSEBOMB)
			{
				// notify team of defusing
				if (m_numFriendsLeft > 0)
					RadioMessage(Radio_CoverMe);

				m_moveToGoal = false;
				m_checkTerrain = false;

				m_moveSpeed = 0.0f;
				m_strafeSpeed = 0.0f;

				PushTask(TASK_DEFUSEBOMB, TASKPRI_DEFUSEBOMB, -1, 0.0f, false);
			}
		}

		return;
	}

	// see if it's breakable
	const bool stockBreakable = FClassnameIs(entity, "func_breakable") ||
		(FClassnameIs(entity, "func_pushable") && (entity->v.spawnflags & SF_PUSH_BREAKABLE)) || FClassnameIs(entity, "func_wall");
	if (!stockBreakable && m_localNavigation.active)
		return;

	if (CanAttackBreakable(entity, stockBreakable))
	{
		const int serial = entity->serialnumber;
		edict_t* me = pev->pContainingEntity;
		TraceResult tr{};
		TraceHull(EyePosition(), m_destOrigin, false, point_hull, me, &tr);

		TraceResult tr2{};
		TraceHull(pev->origin, m_destOrigin, false, head_hull, me, &tr2);

		// double check
		if ((tr.pHit == entity || tr2.pHit == entity) && entity->serialnumber == serial &&
			CanAttackBreakable(entity, stockBreakable))
		{
			SetBreakableTarget(entity, tr.pHit == entity ? tr.vecEndPos : GetEntityOrigin(entity) * 0.5f + tr2.vecEndPos * 0.5f, stockBreakable);
			m_destOrigin = m_breakable;

			if (pev->origin.z > m_breakable.z)
				m_campButtons = IN_DUCK;
			else
				m_campButtons = pev->button & IN_DUCK;

			PushTask(TASK_DESTROYBREAKABLE, TASKPRI_SHOOTBREAKABLE, -1, 1.0f, false);
			if (!stockBreakable || GetEntityBreakableRule(entity) != EntityBreakableRule::Default || HasEnemyOnlyBreakableRule(entity))
				return;

			if (pev->origin.z > m_breakable.z) // make bots smarter
			{
				// tell my enemies to destroy it, so i will fall
				for (const auto& enemy : g_botManager->m_bots)
				{
					if (enemy == nullptr)
						continue;

					if (m_team == enemy->m_team)
						continue;

					if (!enemy->m_isAlive)
						continue;

					if (enemy->m_isZombieBot)
						continue;

					if (enemy->m_currentWeapon == WEAPON_KNIFE)
						continue;

					edict_t* ent = enemy->pev->pContainingEntity;
					if (ent == nullptr)
						continue;

					TraceHull(enemy->EyePosition(), m_breakable, false, point_hull, ent, &tr);
					TraceHull(ent->v.origin, m_breakable, false, head_hull, ent, &tr2);

					if ((!FNullEnt(tr.pHit) && tr.pHit == entity) || (!FNullEnt(tr2.pHit) && tr2.pHit == entity))
					{
						enemy->SetBreakableTarget(entity, tr.pHit == entity ? tr.vecEndPos : GetEntityOrigin(entity) * 0.5f + tr2.vecEndPos * 0.5f, true);

						if (enemy->pev->origin.z > enemy->m_breakable.z)
							enemy->m_campButtons = IN_DUCK;
						else
							enemy->m_campButtons = enemy->pev->button & IN_DUCK;

						enemy->PushTask(TASK_DESTROYBREAKABLE, TASKPRI_SHOOTBREAKABLE, -1, 1.0f, false);
					}
				}
			}
			else if (!m_isZombieBot)
			{
				for (const auto& bot : g_botManager->m_bots)
				{
					if (bot == nullptr)
						continue;

					if (m_team != bot->m_team)
						continue;

					if (!bot->m_isAlive)
						continue;

					if (bot->m_isZombieBot)
						continue;

					edict_t* ent = bot->pev->pContainingEntity;
					if (ent == nullptr)
						continue;

					if (me == ent)
						continue;

					TraceHull(bot->EyePosition(), m_breakable, false, point_hull, ent, &tr);
					TraceHull(ent->v.origin, m_breakable, false, head_hull, ent, &tr2);

					if ((!FNullEnt(tr.pHit) && tr.pHit == entity) || (!FNullEnt(tr2.pHit) && tr2.pHit == entity))
					{
						bot->SetBreakableTarget(entity, tr.pHit == entity ? tr.vecEndPos : GetEntityOrigin(entity) * 0.5f + tr2.vecEndPos * 0.5f, true);

						if (bot->m_currentWeapon == WEAPON_KNIFE)
							bot->m_destOrigin = bot->m_breakable;

						if (bot->pev->origin.z > bot->m_breakable.z)
							bot->m_campButtons = IN_DUCK;
						else
							bot->m_campButtons = bot->pev->button & IN_DUCK;

						bot->PushTask(TASK_DESTROYBREAKABLE, TASKPRI_SHOOTBREAKABLE, -1, 1.0f, false);
					}
				}
			}
		}
	}
}

void Bot::SetEnemy(edict_t* entity)
{
	if (FNullEnt(entity) || IsAmxxUserIgnored(entity) || !AllowsEntityBreakableRule(entity))
	{
		m_enemy = nullptr;
		m_enemyOrigin = nullvec;
		return;
	}

	if (!IsAlive(entity))
		return;

	if (m_team == GetTeam(entity))
		return;

	m_enemy = entity;
}

void Bot::SetLastEnemy(edict_t* entity)
{
	if (FNullEnt(entity) || IsAmxxUserIgnored(entity) || !AllowsEntityBreakableRule(entity))
	{
		m_lastEnemy = nullptr;
		m_lastEnemyOrigin = nullvec;
		return;
	}

	if (!IsAlive(entity))
		return;

	if (m_team == GetTeam(entity))
		return;

	m_lastEnemy = entity;
	m_lastEnemyOrigin = GetEntityOrigin(entity);
}

void Bot::SetMoveTarget(edict_t* entity)
{
	if (FNullEnt(entity) || !IsAlive(entity) || m_team == GetTeam(entity))
	{
		m_moveTargetEntity = nullptr;
		m_moveTargetOrigin = nullvec;

		if (GetCurrentTaskID() == TASK_MOVETOTARGET)
		{
			RemoveCertainTask(TASK_MOVETOTARGET);
			m_prevGoalIndex = -1;
			GetCurrentTask()->data = -1;
		}

		return;
	}

	m_moveTargetOrigin = GetEntityOrigin(entity);
	m_states &= ~STATE_SEEINGENEMY;
	SetEnemy(nullptr);
	SetLastEnemy(nullptr);
	m_enemyUpdateTime = 0.0f;
	m_aimFlags &= ~AIM_ENEMY;

	if (m_moveTargetEntity == entity)
		return;

	SetEntityWaypoint(entity);
	SetEntityWaypoint(GetEntity(), GetEntityWaypoint(entity));

	m_moveTargetEntity = entity;
	PushTask(TASK_MOVETOTARGET, TASKPRI_MOVETOTARGET, -1, 0.0, true);
}

// this function find a node in the near of the bot if bot had lost his path of pathfinder needs
// to be restarted over again
int Bot::FindWaypoint(bool skipLag)
{
	if (skipLag && !m_isSlowThink && IsValidWaypoint(m_cachedWaypointIndex))
		return m_cachedWaypointIndex;

	int busy = -1;
	float lessDist[3] = {65355.0f, 65355.0f, 65355.0f};
	int lessIndex[3] = {-1, -1, -1};

	int at;
	for (at = 0; at < g_numWaypoints; at++)
	{
		if (m_team == TEAM_COUNTER && g_waypoint->GetPath(at)->flags & WAYPOINT_ZOMBIEONLY)
			continue;
		else if (m_team == TEAM_TERRORIST && g_waypoint->GetPath(at)->flags & WAYPOINT_HUMANONLY)
			continue;

		bool skip = at == m_currentWaypointIndex;

		// skip current and recent previous nodes
		if (at == m_prevWptIndex)
			skip = true;

		// skip the current node, if any
		if (skip)
			continue;

		// cts with hostages should not pick
		if (m_team == TEAM_COUNTER && HasHostage())
			continue;

		// check we're have link to it
		if (IsValidWaypoint(m_currentWaypointIndex) && !g_waypoint->IsConnected(m_currentWaypointIndex, at))
			continue;

		// Cull disconnected and noncompetitive nodes before any visibility trace.
		const float distance = (pev->origin - g_waypoint->GetPath(at)->origin).GetLengthSquared();
		if ((lessIndex[0] >= 0 && distance >= lessDist[2]) ||
			!IsVisible(g_waypoint->GetPath(at)->origin, GetEntity()))
			continue;
		if (!g_waypoint->IsNodeReachable(m_waypoint.origin, g_waypoint->GetPath(at)->origin))
			continue;

		// check if node is already used by another bot...
		if (IsWaypointOccupied(at))
		{
			busy = at;
			continue;
		}

		if (distance < lessDist[0])
		{
			lessDist[2] = lessDist[1];
			lessIndex[2] = lessIndex[1];

			lessDist[1] = lessDist[0];
			lessIndex[1] = lessIndex[0];

			lessDist[0] = distance;
			lessIndex[0] = at;
		}
		else if (distance < lessDist[1])
		{
			lessDist[2] = lessDist[1];
			lessIndex[2] = lessIndex[1];

			lessDist[1] = distance;
			lessIndex[1] = at;
		}
		else if (distance < lessDist[2])
		{
			lessDist[2] = distance;
			lessIndex[2] = at;
		}
	}

	int selected = -1;

	// now pick random one from choosen
	int index = 0;

	// choice from found
	if (IsValidWaypoint(lessIndex[2]))
		index = CRandomInt(0, 2);
	else if (IsValidWaypoint(lessIndex[1]))
		index = CRandomInt(0, 1);
	else if (IsValidWaypoint(lessIndex[0])) 
		index = 0;

	selected = lessIndex[index];

	// if we're still have no node and have busy one (by other bot) pick it up
	if (!IsValidWaypoint(selected) && IsValidWaypoint(busy)) 
		selected = busy;

	// worst case... find atleast something
	if (!IsValidWaypoint(selected))
		selected = g_waypoint->FindNearest(pev->origin + pev->velocity, 9999.0f, -1, GetEntity());

	ChangeWptIndex(selected);
	return selected;
}

void Bot::IgnoreCollisionShortly(void)
{
	m_lastCollTime = engine->GetTime() + 1.0f;
	m_isStuck = false;
	m_checkTerrain = false;
}

Vector Smooth(const Vector& one, const Vector& second)
{
	return (one + second) * 0.5f;
}

Vector SmoothMax(const Vector& one, const Vector& second, const Vector& third, const Vector& last)
{
	return (one + second + third + last) * 0.25f;
}

Vector SmoothMaxMax(const Vector& one, const Vector& second, const Vector& third, const Vector& last, const Vector& onemore)
{
	return (one + second + third + last + onemore) * 0.20f;
}

void Bot::SetWaypointOrigin(void)
{
	m_waypointOrigin = m_waypoint.origin;
	const bool preciseTraversal = (m_currentTravelFlags & (PATHFLAG_JUMP | PATHFLAG_DROP | PATHFLAG_LADDER)) != 0;
	if (ebot_path_smoothing.GetBool() && !preciseTraversal)
	{
		bool isSmooth = false;
		if (IsOnLadder())
		{
			m_aimStopTime = 0.0f;
			TraceResult tr{};
			TraceLine(Vector(pev->origin.x, pev->origin.y, pev->absmin.z), m_waypointOrigin, true, true, GetEntity(), &tr);

			if (tr.flFraction < 1.0f)
				m_waypointOrigin = m_waypointOrigin + (pev->origin - m_waypointOrigin) * 0.5f + Vector(0.0f, 0.0f, 32.0f);
		}
		else
		{
			const auto myFlags = m_waypoint.flags;
			const int length = m_navNode.Length();
			if (length > 2 && !(myFlags & WAYPOINT_JUMP) && !(myFlags & WAYPOINT_LADDER) && !(myFlags & WAYPOINT_FALLCHECK) && !(myFlags & WAYPOINT_FALLRISK))
			{
				if (length > 3)
				{
					const Path* first = g_waypoint->GetPath(m_navNode.First());
					if (first != nullptr && IsVisible(first->origin, GetEntity()))
					{
						const Path* second = g_waypoint->GetPath(m_navNode.Next());
						if (second != nullptr && IsVisible(second->origin, GetEntity()))
						{
							const Path* third = g_waypoint->GetPath(m_navNode.At(2));
							if (third != nullptr && IsVisible(third->origin, GetEntity()))
								m_waypointOrigin = SmoothMaxMax(m_prevOrigin, m_waypointOrigin, first->origin, second->origin, third->origin);
							else
								m_waypointOrigin = SmoothMax(m_prevOrigin, m_waypointOrigin, first->origin, second->origin);
						}
						else
							m_waypointOrigin = Smooth(m_waypointOrigin, first->origin);
						isSmooth = true;
					}
				}
				else
				{
					const Path* next = g_waypoint->GetPath(m_navNode.Next());
					if (next != nullptr && IsVisible(next->origin, GetEntity()))
					{
						isSmooth = true;
						m_waypointOrigin = Smooth(m_waypointOrigin, next->origin);
					}
				}
			}
		}

		if (isSmooth)
			return;
	}

	const float radius = static_cast<float>(m_waypoint.radius);
	if (radius > 0.0f && !preciseTraversal)
	{
		MakeVectors(Vector(pev->angles.x, AngleNormalize(pev->angles.y + CRandomFloat(-90.0f, 90.0f)), 0.0f));
		int sPoint = -1;

		if (m_navNode.HasNext())
		{
			Vector waypointOrigin[5];
			for (int i = 0; i < 5; i++)
			{
				waypointOrigin[i] = m_waypointOrigin;
				waypointOrigin[i] += Vector(CRandomFloat(-radius, radius), CRandomFloat(-radius, radius), 0.0f);
			}

			float sDistance = 65355.0f;
			for (int i = 0; i < 5; i++)
			{
				const float distance = (pev->origin - waypointOrigin[i]).GetLengthSquared();
				if (distance < sDistance)
				{
					sPoint = i;
					sDistance = distance;
				}
			}

			if (sPoint != -1)
				m_waypointOrigin = waypointOrigin[sPoint];
		}

		if (sPoint == -1)
			m_waypointOrigin = m_waypointOrigin + pev->view_ofs + g_pGlobals->v_forward;
	}

	if (IsOnLadder())
	{
		m_aimStopTime = 0.0f;
		TraceResult tr{};
		TraceLine(Vector(pev->origin.x, pev->origin.y, pev->absmin.z), m_waypointOrigin, true, true, GetEntity(), &tr);

		if (tr.flFraction < 1.0f)
			m_waypointOrigin = m_waypointOrigin + (pev->origin - m_waypointOrigin) * 0.5f + Vector(0.0f, 0.0f, 32.0f);
	}
}

// checks if the last waypoint the bot was heading for is still valid
void Bot::GetValidWaypoint(void)
{
	bool needFindWaypont = false;
	if (!IsValidWaypoint(m_currentWaypointIndex))
		needFindWaypont = true;
	else if ((m_navTimeset + GetEstimatedReachTime() < engine->GetTime()))
		needFindWaypont = true;
	else
	{
		int waypointIndex1, waypointIndex2;
		const int client = ENTINDEX(GetEntity()) - 1;
		waypointIndex1 = g_clients[client].wpIndex;
		waypointIndex2 = g_clients[client].wpIndex2;

		if (m_currentWaypointIndex != waypointIndex1 && m_currentWaypointIndex != waypointIndex2 && (m_waypoint.origin - pev->origin).GetLengthSquared() > SquaredF(600.0f) && !g_waypoint->Reachable(GetEntity(), m_currentWaypointIndex))
			needFindWaypont = true;
	}

	if (needFindWaypont)
	{
		DeleteSearchNodes();
		m_currentWaypointIndex = -1;
		FindWaypoint(false);
		SetWaypointOrigin();
	}
}

// get the current waypoint and flags
void Bot::GetWaypoint(void)
{
	if (IsValidWaypoint(m_currentWaypointIndex))
	{
		const Path* pointer = g_waypoint->GetPath(m_currentWaypointIndex);
		if (pointer != nullptr)
		{
			m_waypoint.origin = pointer->origin;
			m_waypoint.flags = pointer->flags;
			m_waypoint.gravity = pointer->gravity;
			m_waypoint.mesh = pointer->mesh;
			m_waypoint.origin = pointer->origin;
			m_waypoint.radius = pointer->radius;

			int C;
			for (C = 0; C < Const_MaxPathIndex; C++)
			{
				m_waypoint.index[C] = pointer->index[C];
				m_waypoint.connectionFlags[C] = pointer->connectionFlags[C];
			}

			m_waypointFlags = m_waypoint.flags;
		}
	}
	else
		m_waypointFlags = 0;
}

void Bot::ChangeWptIndex(const int waypointIndex)
{
	// no current waypoint = no check
	if (!IsValidWaypoint(m_currentWaypointIndex))
	{
		m_currentWaypointIndex = waypointIndex;
		m_prevWptIndex = -1;
		GetWaypoint();
		return;
	}

	bool badPrevWpt = true;
	for (const auto link : m_waypoint.index)
	{
		if (link == waypointIndex)
			badPrevWpt = false;
	}

	if (badPrevWpt)
		m_prevWptIndex = -1;
	else
		m_prevWptIndex = m_currentWaypointIndex;

	m_currentWaypointIndex = waypointIndex;
	m_navTimeset = engine->GetTime();
	GetWaypoint();
}

int Bot::ChooseBombWaypoint(void)
{
	// this function finds the best goal (bomb) waypoint for CTs when searching for a planted bomb.

	if (g_waypoint->m_goalPoints.IsEmpty())
		return g_numWaypoints > 0 ? CRandomInt(0, g_numWaypoints - 1) : -1;

	Vector bombOrigin = CheckBombAudible();

	// if bomb returns no valid vector, return the current bot pos
	if (bombOrigin == nullvec)
		bombOrigin = pev->origin;

	Array <int> goals;

	int goal = -1, count = 0;
	float lastDistance = FLT_MAX;

	// find nearest goal waypoint either to bomb (if "heard" or player)
	ITERATE_ARRAY(g_waypoint->m_goalPoints, i)
	{
		const Path* path = g_waypoint->GetPath(g_waypoint->m_goalPoints[i]);
		if (path == nullptr)
			continue;
		const float distance = (path->origin - bombOrigin).GetLengthSquared2D();

		// check if we got more close distance
		if (distance < lastDistance)
		{
			goal = g_waypoint->m_goalPoints[i];
			lastDistance = distance;

			goals.Push(goal);
		}
	}

	while (!goals.IsEmpty() && g_waypoint->IsGoalVisited(goal))
	{
		if (g_waypoint->m_goalPoints.GetElementNumber() == 1)
			goal = g_waypoint->m_goalPoints[0];
		else
			goal = goals.GetRandomElement();

		if (count++ >= goals.GetElementNumber())
			break;
	}

	return goal;
}

int Bot::FindDefendWaypoint(Vector origin)
{
	// where to defend?
	if (origin == nullvec)
		return -1;

	// no camp waypoints
	if (g_waypoint->m_campPoints.IsEmpty())
		return g_waypoint->FindNearest(origin, 99999.0f, -1, GetEntity());

	// invalid index
	if (!IsValidWaypoint(m_currentWaypointIndex))
		return g_waypoint->m_campPoints.GetRandomElement();

	Array <int> BestSpots;
	Array <int> OkSpots;
	Array <int> WorstSpots;

	for (int i = 0; i < g_waypoint->m_campPoints.GetElementNumber(); i++)
	{
		int index = -1;
		g_waypoint->m_campPoints.GetAt(i, index);

		if (!IsValidWaypoint(index))
			continue;

		if (g_waypoint->GetPath(index)->flags & WAYPOINT_LADDER)
			continue;

		if (GetGameMode() == MODE_BASE)
		{
			if (m_team == TEAM_COUNTER && g_waypoint->GetPath(index)->flags & WAYPOINT_TERRORIST)
				continue;
			else if (g_waypoint->GetPath(index)->flags & WAYPOINT_COUNTER)
				continue;
		}

		if (!IsWaypointOccupied(index))
		{
			TraceResult tr{};
			TraceLine(g_waypoint->GetPath(index)->origin, origin, true, true, GetEntity(), &tr);

			if (tr.flFraction == 1.0f) // distance isn't matter
				BestSpots.Push(index);
			else if ((g_waypoint->GetPath(index)->origin - origin).GetLengthSquared() <= SquaredF(1024.0f))
				OkSpots.Push(index);
			else
				WorstSpots.Push(index);
		}
	}

	int BestIndex = -1;

	if (!BestSpots.IsEmpty() && !IsValidWaypoint(BestIndex))
		BestIndex = BestSpots.GetRandomElement();
	else if (!OkSpots.IsEmpty() && !IsValidWaypoint(BestIndex))
		BestIndex = OkSpots.GetRandomElement();
	else if (!WorstSpots.IsEmpty() && !IsValidWaypoint(BestIndex))
		BestIndex = WorstSpots.GetRandomElement();
	
	if (IsValidWaypoint(BestIndex))
		return BestIndex;

	return -1;
}

int Bot::FindCoverWaypoint(float maxDistance)
{
	// really?
	if (maxDistance < SquaredF(512.0f))
		maxDistance = SquaredF(512.0f);

	// do not move to a position near to the enemy
	const float enemydist = (m_lastEnemyOrigin - pev->origin).GetLengthSquared2D();
	if (maxDistance > enemydist)
		maxDistance = enemydist;

	Array <int> BestSpots;
	Array <int> OkSpots;

	int ChoosenIndex = -1;

	for (int i = 0; i < g_numWaypoints; i++)
	{
		if (g_waypoint->GetPath(i)->flags & WAYPOINT_LADDER)
			continue;

		if (g_waypoint->GetPath(i)->flags & WAYPOINT_AVOID)
			continue;

		if (g_waypoint->GetPath(i)->flags & WAYPOINT_FALLCHECK)
			continue;

		if (!IsWaypointOccupied(i))
		{
			TraceResult tr{};
			Vector origin = !FNullEnt(m_enemy) ? GetPlayerHeadOrigin(m_enemy) : m_lastEnemyOrigin;
			TraceLine(g_waypoint->GetPath(i)->origin, origin, true, true, GetEntity(), &tr);

			if (tr.flFraction != 1.0f)
			{
				if ((g_waypoint->GetPath(i)->origin - origin).GetLengthSquared2D() <= SquaredF(maxDistance))
					BestSpots.Push(i);
				else
					OkSpots.Push(i);
			}
		}
	}

	if (!BestSpots.IsEmpty() && !IsValidWaypoint(ChoosenIndex))
	{
		float maxdist = maxDistance;

		for (int i = 0; i < BestSpots.GetElementNumber(); i++)
		{
			if (!IsValidWaypoint(i))
				continue;

			const float distance = (pev->origin - g_waypoint->GetPath(i)->origin).GetLengthSquared2D();
			if (distance < maxdist)
			{
				ChoosenIndex = i;
				maxdist = distance;
			}
		}
	}
	else if (!OkSpots.IsEmpty() && !IsValidWaypoint(ChoosenIndex))
	{
		float maxdist = 65355.0f;
		for (int i = 0; i < OkSpots.GetElementNumber(); i++)
		{
			if (!IsValidWaypoint(i))
				continue;

			const float distance = (pev->origin - g_waypoint->GetPath(i)->origin).GetLengthSquared2D();
			if (distance < maxdist)
			{
				ChoosenIndex = i;
				maxdist = distance;
			}
		}
	}

	if (IsValidWaypoint(ChoosenIndex))
		return ChoosenIndex;

	return -1; // do not use random points
}

// advances in our pathfinding list and sets the appropiate destination origins for this bot
bool Bot::HeadTowardWaypoint(void)
{
	// no waypoints from pathfinding?
	if (m_navNode.IsEmpty())
		return false;

	RecordNavigation(m_currentWaypointIndex, m_prevWptIndex, false);
	++m_visits;
	m_navNode.Shift(); // advance in list
	m_currentTravelFlags = 0; // reset travel flags (jumping etc)

	// we're not at the end of the list?
	if (!m_navNode.IsEmpty())
	{
		const int destIndex = m_navNode.First();
		if (g_waypoint->GetPath(destIndex) == nullptr)
		{
			DeleteSearchNodes();
			return false;
		}

		// find out about connection flags
		int i;
		for (i = 0; i < Const_MaxPathIndex; i++)
		{
			if (m_waypoint.index[i] == destIndex)
			{
				m_currentTravelFlags = m_waypoint.connectionFlags[i];
				m_jumpFinished = false;
				break;
			}
		}

		if (FailedLink(m_currentWaypointIndex, destIndex) ||
			((m_currentTravelFlags & PATHFLAG_JUMP) && !(g_waypoint->GetPath(destIndex)->flags & (WAYPOINT_LADDER | WAYPOINT_LIFT)) &&
			!HasLandingSupport(g_waypoint->GetPath(destIndex)->origin, (g_waypoint->GetPath(destIndex)->flags & WAYPOINT_CROUCH) != 0, &m_rejectReason)))
		{
			RejectLink(m_currentWaypointIndex, destIndex, false);
			return false;
		}
		ChangeWptIndex(destIndex);
		SetWaypointOrigin();

		if (IsOnLadder())
		{
			TraceResult tr{};
			TraceLine(Vector(pev->origin.x, pev->origin.y, pev->absmin.z), m_waypointOrigin, false, false, GetEntity(), &tr);
			if (tr.flFraction < 1.0f)
			{
				if (m_waypointOrigin.z >= pev->origin.z)
					m_waypointOrigin += tr.vecPlaneNormal;
				else
					m_waypointOrigin -= tr.vecPlaneNormal;
			}
		}
	}

	m_navTimeset = engine->GetTime();

	return true;
}

// checks if bot is blocked in his movement direction (excluding doors)
bool Bot::CantMoveForward(const Vector normal, TraceResult* tr)
{
	// first do a trace from the bot's eyes forward...
	Vector src = EyePosition();
	Vector forward = src + normal * 24.0f;

	MakeVectors(Vector(0.0f, pev->angles.y, 0.0f));

	// trace from the bot's eyes straight forward...
	TraceLine(src, forward, true, pev->pContainingEntity, tr);

	// check if the trace hit something...
	if (tr->flFraction < 1.0f)
	{
		if (cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) == 0)
			return false;

		return true;  // bot's head will hit something
	}

	// bot's head is clear, check at shoulder level...
	// trace from the bot's shoulder left diagonal forward to the right shoulder...
	src = EyePosition() + Vector(0.0f, 0.0f, -16.0f) - g_pGlobals->v_right * 16.0f;
	forward = EyePosition() + Vector(0.0f, 0.0f, -16.0f) + g_pGlobals->v_right * 16.0f + normal * 24.0f;

	TraceLine(src, forward, true, pev->pContainingEntity, tr);

	// check if the trace hit something...
	if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
		return true;  // bot's body will hit something

	// bot's head is clear, check at shoulder level...
	// trace from the bot's shoulder right diagonal forward to the left shoulder...
	src = EyePosition() + Vector(0.0f, 0.0f, -16.0f) + g_pGlobals->v_right * 16.0f;
	forward = EyePosition() + Vector(0.0f, 0.0f, -16.0f) - g_pGlobals->v_right * 16.0f + normal * 24.0f;

	TraceLine(src, forward, true, pev->pContainingEntity, tr);

	// check if the trace hit something...
	if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
		return true;  // bot's body will hit something

	// now check below waist
	if (pev->flags & FL_DUCKING)
	{
		src = pev->origin + Vector(0.0f, 0.0f, -19.0f + 19.0f);
		forward = src + Vector(0.0f, 0.0f, 10.0f) + normal * 24.0f;

		TraceLine(src, forward, true, pev->pContainingEntity, tr);

		// check if the trace hit something...
		if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
			return true;  // bot's body will hit something

		src = pev->origin;
		forward = src + normal * 24.0f;

		TraceLine(src, forward, true, pev->pContainingEntity, tr);

		// check if the trace hit something...
		if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
			return true;  // bot's body will hit something
	}
	else
	{
		// trace from the left waist to the right forward waist pos
		src = pev->origin + Vector(0.0f, 0.0f, -17.0f) - g_pGlobals->v_right * 16.0f;
		forward = pev->origin + Vector(0.0f, 0.0f, -17.0f) + g_pGlobals->v_right * 16.0f + normal * 24.0f;

		// trace from the bot's waist straight forward...
		TraceLine(src, forward, true, pev->pContainingEntity, tr);

		// check if the trace hit something...
		if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
			return true;  // bot's body will hit something

		// trace from the left waist to the right forward waist pos
		src = pev->origin + Vector(0.0f, 0.0f, -17.0f) + g_pGlobals->v_right * 16.0f;
		forward = pev->origin + Vector(0.0f, 0.0f, -17.0f) - g_pGlobals->v_right * 16.0f + normal * 24.0f;

		TraceLine(src, forward, true, pev->pContainingEntity, tr);

		// check if the trace hit something...
		if (tr->flFraction < 1.0f && cstrncmp("func_door", STRING(tr->pHit->v.classname), 9) != 0)
			return true;  // bot's body will hit something
	}

	return false;  // bot can move forward, return false
}

// this function check if bot can jump over some obstacle
bool Bot::CanJumpUp(const Vector normal)
{
	// can't jump if not on ground and not on ladder/swimming
	if (!IsOnFloor() && (IsOnLadder() || !IsInWater()))
		return false;

	TraceResult tr{};
	MakeVectors(Vector(0.0f, pev->angles.y, 0.0f));

	// check for normal jump height first...
	Vector src = pev->origin + Vector(0.0f, 0.0f, -36.0f + 45.0f);
	Vector dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	if (tr.flFraction < 1.0f)
		goto CheckDuckJump;
	else
	{
		// now trace from jump height upward to check for obstructions...
		src = dest;
		dest.z = dest.z + 37.0f;

		TraceLine(src, dest, true, pev->pContainingEntity, &tr);

		if (tr.flFraction < 1.0f)
			return false;
	}

	// now check same height to one side of the bot...
	src = pev->origin + g_pGlobals->v_right * 16.0f + Vector(0.0f, 0.0f, -36.0f + 45.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		goto CheckDuckJump;

	// now trace from jump height upward to check for obstructions...
	src = dest;
	dest.z = dest.z + 37.0f;

	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	// now check same height on the other side of the bot...
	src = pev->origin + (-g_pGlobals->v_right * 16.0f) + Vector(0.0f, 0.0f, -36.0f + 45.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		goto CheckDuckJump;

	// now trace from jump height upward to check for obstructions...
	src = dest;
	dest.z = dest.z + 37.0f;

	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	return tr.flFraction > 1.0f;

	// here we check if a duck jump would work...
CheckDuckJump:
	// use center of the body first... maximum duck jump height is 62, so check one unit above that (63)
	src = pev->origin + Vector(0.0f, 0.0f, -36.0f + 63.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	if (tr.flFraction < 1.0f)
		return false;
	else
	{
		// now trace from jump height upward to check for obstructions...
		src = dest;
		dest.z = dest.z + 37.0f;

		TraceLine(src, dest, true, pev->pContainingEntity, &tr);

		// if trace hit something, check duckjump
		if (tr.flFraction < 1.0f)
			return false;
	}

	// now check same height to one side of the bot...
	src = pev->origin + g_pGlobals->v_right * 16.0f + Vector(0.0f, 0.0f, -36.0f + 63.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	// now trace from jump height upward to check for obstructions...
	src = dest;
	dest.z = dest.z + 37.0f;

	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	// now check same height on the other side of the bot...
	src = pev->origin + (-g_pGlobals->v_right * 16.0f) + Vector(0.0f, 0.0f, -36.0f + 63.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at maximum jump height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	// now trace from jump height upward to check for obstructions...
	src = dest;
	dest.z = dest.z + 37.0f;

	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	return tr.flFraction > 1.0f;
}

// this function check if bot can duck under obstacle
bool Bot::CanDuckUnder(const Vector normal)
{
	TraceResult tr{};
	Vector baseHeight;

	// use center of the body first...
	if (pev->flags & FL_DUCKING)
		baseHeight = pev->origin + Vector(0.0f, 0.0f, -17.0f);
	else
		baseHeight = pev->origin;

	Vector src = baseHeight;
	Vector dest = src + normal * 32.0f;

	// trace a line forward at duck height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	MakeVectors(Vector(0.0f, pev->angles.y, 0.0f));

	// now check same height to one side of the bot...
	src = baseHeight + g_pGlobals->v_right * 16.0f;
	dest = src + normal * 32.0f;

	// trace a line forward at duck height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	if (tr.flFraction < 1.0f)
		return false;

	// now check same height on the other side of the bot...
	src = baseHeight + (-g_pGlobals->v_right * 16.0f);
	dest = src + normal * 32.0f;

	// trace a line forward at duck height...
	TraceLine(src, dest, true, pev->pContainingEntity, &tr);

	// if trace hit something, return false
	return tr.flFraction > 1.0f;
}

bool Bot::CheckWallOnBehind(void)
{
	TraceResult tr{};
	MakeVectors(pev->angles);

	// do a trace to the left...
	TraceLine(pev->origin, pev->origin - g_pGlobals->v_forward * 54.0f, false, false, GetEntity(), &tr);

	// check if the trace hit something...
	if (tr.flFraction != 1.0f)
	{
		m_lastWallOrigin = tr.flFraction;
		return true;
	}
	else
	{
		TraceResult tr2;
		TraceLine(tr.vecEndPos, tr.vecEndPos - g_pGlobals->v_up * 54.0f, false, false, GetEntity(), &tr2);

		// we don't want fall
		if (tr2.flFraction == 1.0f)
		{
			m_lastWallOrigin = pev->origin;
			return true;
		}
	}

	return false;
}

bool Bot::CheckWallOnLeft(void)
{
	TraceResult tr{};
	MakeVectors(pev->angles);

	// do a trace to the left...
	TraceLine(pev->origin, pev->origin - g_pGlobals->v_right * 54.0f, false, false, GetEntity(), &tr);

	// check if the trace hit something...
	if (tr.flFraction != 1.0f)
	{
		m_lastWallOrigin = tr.flFraction;
		return true;
	}
	else
	{
		TraceResult tr2;
		TraceLine(tr.vecEndPos, tr.vecEndPos - g_pGlobals->v_up * 54.0f, false, false, GetEntity(), &tr2);

		// we don't want fall
		if (tr2.flFraction == 1.0f)
		{
			m_lastWallOrigin = pev->origin;
			return true;
		}
	}

	return false;
}

bool Bot::CheckWallOnRight(void)
{
	TraceResult tr{};
	MakeVectors(pev->angles);

	// do a trace to the right...
	TraceLine(pev->origin, pev->origin + g_pGlobals->v_right * 54.0f, false, false, GetEntity(), &tr);

	// check if the trace hit something...
	if (tr.flFraction != 1.0f)
	{
		m_lastWallOrigin = tr.flFraction;
		return true;
	}
	else
	{
		TraceResult tr2;
		TraceLine(tr.vecEndPos, tr.vecEndPos - g_pGlobals->v_up * 54.0f, false, false, GetEntity(), &tr2);

		// we don't want fall
		if (tr2.flFraction == 1.0f)
		{
			m_lastWallOrigin = pev->origin;
			return true;
		}
	}

	return false;
}

// this function eturns if given location would hurt Bot with falling damage
bool Bot::IsDeadlyDrop(Vector targetOriginPos)
{
	Vector botPos = pev->origin;
	TraceResult tr{};

	const Vector move((targetOriginPos - botPos).ToYaw(), 0.0f, 0.0f);
	MakeVectors(move);

	Vector direction = (targetOriginPos - botPos).Normalize();  // 1 unit long
	Vector check = botPos;
	Vector down = botPos;

	down.z = down.z - 1000.0f;  // straight down 1000 units

	TraceHull(check, down, true, head_hull, GetEntity(), &tr);

	if (tr.flFraction > 0.036f) // We're not on ground anymore?
		tr.flFraction = 0.036f;

	float height;
	float lastHeight = tr.flFraction * 1000.0f;  // height from ground

	float distance = (targetOriginPos - check).GetLengthSquared();  // distance from goal

	while (distance > SquaredF(16.0f))
	{
		check = check + direction * 16.0f; // move 10 units closer to the goal...

		down = check;
		down.z = down.z - 1000.0f;  // straight down 1000 units

		TraceHull(check, down, true, head_hull, GetEntity(), &tr);

		if (tr.fStartSolid) // Wall blocking?
			return false;

		height = tr.flFraction * 1000.0f;  // height from ground

		if (lastHeight < height - 100.0f) // Drops more than 100 Units?
			return true;

		lastHeight = height;
		distance = (targetOriginPos - check).GetLengthSquared();  // distance from goal
	}

	return false;
}

void Bot::CheckCloseAvoidance(const Vector& dirNormal)
{
	if (ebot_has_semiclip.GetBool())
		return;

	if (GetGameMode() == MODE_DM)
		return;

	if (GetGameMode() == MODE_NOTEAM)
		return;

	if (pev->solid == SOLID_NOT)
		return;

	float distance = SquaredF(512.0f);
	const float maxSpeed = SquaredF(pev->maxspeed);
	m_avoid = nullptr;

	// get our priority
	const unsigned int myPri = GetPlayerPriority(pev->pContainingEntity);

	// find nearest player to bot
	for (const auto& client : g_clients)
	{
		// only valid meat
		if (client.index < 0)
			continue;

		// only valid meat
		if (FNullEnt(client.ent))
			continue;

		// need only good meat
		if (!(client.flags & CFLAG_USED))
			continue;

		// and still alive meat
		if (!(client.flags & CFLAG_ALIVE))
			continue;

		// our team, alive and not myself?
		if (client.team != m_team || client.ent == pev->pContainingEntity)
			continue;

		// get priority of other player
		const unsigned int otherPri = GetPlayerPriority(client.ent);

		// if our priority is better, don't budge
		if (myPri < otherPri)
			continue;

		// they are higher priority - make way, unless we're already making way for someone more important
		if (!FNullEnt(m_avoid) && m_avoid != client.ent)
		{
			const unsigned int avoidPri = GetPlayerPriority(m_avoid);
			if (avoidPri < otherPri) // ignore because we're already avoiding someone better
				continue;
		}

		const float nearest = (pev->origin - client.ent->v.origin).GetLengthSquared();
		if (nearest < maxSpeed && nearest < distance)
		{
			m_avoid = client.ent;
			distance = nearest;
		}
	}

	// found somebody?
	if (FNullEnt(m_avoid))
		return;

	// don't get stuck in small areas, follow the same goal
	if (m_isStuck)
	{
		Bot* otherBot = g_botManager->GetBot(m_avoid);
		if (otherBot != nullptr)
		{
			m_prevGoalIndex = otherBot->m_prevGoalIndex;
			m_chosenGoalIndex = otherBot->m_chosenGoalIndex;

			int index = m_chosenGoalIndex;
			if (index == -1)
				index = m_prevGoalIndex;

			if (index != -1)
			{
				FindPath(m_currentWaypointIndex, index);
				otherBot->FindPath(m_currentWaypointIndex, index);
			}
		}
	}

	const float interval = (m_frameInterval * 4.0f) + g_pGlobals->frametime;

	// use our movement angles, try to predict where we should be next frame
	Vector right, forward;
	m_moveAngles.BuildVectors(&forward, &right, nullptr);

	Vector predict = pev->origin + forward * m_moveSpeed * interval;

	predict += right * m_strafeSpeed * interval;
	predict += pev->velocity * interval;

	const float movedDistance = (predict - m_avoid->v.origin).GetLengthSquared();
	const float nextFrameDistance = (pev->origin - (m_avoid->v.origin + m_avoid->v.velocity * interval)).GetLengthSquared();

	// is player that near now or in future that we need to steer away?
	if (movedDistance < SquaredF(72.0f) || (distance < SquaredF(80.0f) && nextFrameDistance < distance))
	{
		const Vector dir = (pev->origin - m_avoid->v.origin).Normalize2D();

		// to start strafing, we have to first figure out if the target is on the left side or right side
		if ((dir | right.Normalize2D()) > 0.0f)
			SetStrafeSpeed(dirNormal, pev->maxspeed);
		else
			SetStrafeSpeed(dirNormal, -pev->maxspeed);

		if (distance < SquaredF(72.0f))
		{
			if ((dir | forward.Normalize2D()) < 0.0f)
				m_moveSpeed = -pev->maxspeed;
			else
				m_moveSpeed = pev->maxspeed;
		}
	}
}

int Bot::GetCampAimingWaypoint(void)
{
	Array <int> BestWaypoints;
	Array <int> OkWaypoints;

	int currentWay = m_currentWaypointIndex;

	if (!IsValidWaypoint(currentWay))
		currentWay = g_waypoint->FindNearest(pev->origin);

	int DangerWaypoint = -1;
	for (int i = 0; i < g_numWaypoints; i++)
	{
		if (!IsValidWaypoint(i))
			continue;

		if (currentWay == i)
			continue;

		if (!IsVisible(g_waypoint->GetPath(i)->origin, GetEntity()))
			continue;

		if ((g_waypoint->GetPath(i)->origin - pev->origin).GetLengthSquared() > SquaredF(512.0f))
			BestWaypoints.Push(i);
		else
			OkWaypoints.Push(i);
	}

	if (!BestWaypoints.IsEmpty())
		return BestWaypoints.GetRandomElement();
	else if (!OkWaypoints.IsEmpty())
		return OkWaypoints.GetRandomElement();

	return g_waypoint->m_otherPoints.IsEmpty() ? -1 : g_waypoint->m_otherPoints.GetRandomElement();
}

void Bot::FacePosition(void)
{
	if (!m_isAlive)
		return;
	
	// Derive each frame from the latest aim sample, never from a previous lead.
	Vector aim = m_lookAt;
	if ((m_aimFlags & AIM_ENEMY) && !FNullEnt(m_enemy) && m_script.aimUntil <= engine->GetTime())
	{
		extern ConVar ebot_ping;
		const float now = engine->GetTime();
		const bool delayed = ebot_ping.GetBool() && ebot_ping_affects_aim.GetBool();
		if (delayed)
		{
			if (m_trackTime <= now || m_trackedEnemy.Resolve() != m_enemy)
			{
				m_trackedEnemy.Set(m_enemy);
				m_tempAim = aim;
				m_tempVel = m_enemy->v.velocity;
				m_trackTime = now + cclampf(float(m_ping[2]) * 0.0025f, 0, 0.35f);
			}
			else
			{
				const Vector vel = m_personality == PERSONALITY_CAREFUL ? m_tempVel : m_tempVel.SkipZ();
				m_tempAim += vel * g_pGlobals->frametime;
			}
			aim = m_tempAim;
		}
		if (ebot_prediction.GetBool())
		{
			const Vector velocity = delayed ? m_tempVel : m_enemy->v.velocity;
			const float lead = cclampf(g_pGlobals->frametime, 0, 0.05f) + cclampf(m_skill * 0.0005f, 0, 0.05f);
			aim += PredictedOffset(velocity, lead, 24.0f);
		}
		else if (!delayed)
			aim += m_enemy->v.velocity * g_pGlobals->frametime;
		m_playerTargetTime = now;
	}
	else
		m_trackTime = 0;

	// no spinbot please...
	if (m_lastAimTime < engine->GetTime() - 1.0f)
		m_lastAimTime = engine->GetTime();

	m_aimInterval = engine->GetTime() - m_lastAimTime;
	m_lastAimTime = engine->GetTime();

	if (ebot_aim_type.GetInt() == 2)
	{
		m_idealAngles = pev->v_angle;
		Vector direction = (aim - EyePosition()).ToAngles() + pev->punchangle;
		direction.x = -direction.x; // invert for engine

		const float aimSpeed = ((m_skill * 0.033f) + 9.0f) * m_aimInterval;

		m_idealAngles.x += AngleNormalize(direction.x - m_idealAngles.x) * aimSpeed;
		m_idealAngles.y += AngleNormalize(direction.y - m_idealAngles.y) * aimSpeed;

		if (m_idealAngles.x < -89.0f)
			m_idealAngles.x = -89.0f;
		else if (m_idealAngles.x > 89.0f)
			m_idealAngles.x = 89.0f;

		pev->v_angle = m_idealAngles;
		pev->angles.x = -pev->v_angle.x * 0.33333333333f;
		pev->angles.y = pev->v_angle.y;
		return;
	}

	if (FNullEnt(m_enemy) && !HasLiveBreakable())
	{
		if (IsOnLadder() || m_waypointFlags & WAYPOINT_LADDER)
			m_aimStopTime = 0.0f;

		if (m_aimStopTime > engine->GetTime())
			return;
	}
	else
		m_aimStopTime = 0.0f;

	// adjust all body and view angles to face an absolute vector
	Vector direction = (aim - EyePosition()).ToAngles() + pev->punchangle;
	direction.x = -direction.x; // invert for engine

	float accelerate = float(m_skill) * 40.0f;
	float stiffness = float(m_skill) * 4.0f;
	float damping = float(m_skill) * 0.4f;

	m_idealAngles = pev->v_angle;

	const float angleDiffPitch = AngleNormalize(direction.x - m_idealAngles.x);
	const float angleDiffYaw = AngleNormalize(direction.y - m_idealAngles.y);
	const float lockn = 0.111f / m_aimInterval;

	if (angleDiffYaw < lockn && angleDiffYaw > -lockn)
	{
		m_lookYawVel = 0.0f;
		m_idealAngles.y = direction.y;
		m_aimStopTime = AddTime(CRandomFloat(0.25f, 1.25f));
	}
	else
	{
		const float accel = cclampf((stiffness * angleDiffYaw) - (damping * m_lookYawVel), -accelerate, accelerate);
		m_lookYawVel += m_aimInterval * accel;
		m_idealAngles.y += m_aimInterval * m_lookYawVel;
	}

	if (angleDiffPitch < lockn && angleDiffPitch > -lockn)
	{
		m_lookPitchVel = 0.0f;
		m_idealAngles.x = direction.x;
	}
	else
	{
		const float accel = cclampf(2.0f * stiffness * angleDiffPitch - (damping * m_lookPitchVel), -accelerate, accelerate);
		m_lookPitchVel += m_aimInterval * accel;
		m_idealAngles.x += m_aimInterval * m_lookPitchVel;
	}

	if (m_idealAngles.x < -89.0f)
		m_idealAngles.x = -89.0f;
	else if (m_idealAngles.x > 89.0f)
		m_idealAngles.x = 89.0f;

	pev->v_angle = m_idealAngles;

	// set the body angles to point the gun correctly
	pev->angles.x = -pev->v_angle.x * 0.33333333333f;
	pev->angles.y = pev->v_angle.y;
}

void Bot::SetStrafeSpeed(Vector moveDir, float strafeSpeed)
{
	MakeVectors(pev->angles);

	const Vector los = (moveDir - pev->origin).Normalize2D();
	const float dot = los | g_pGlobals->v_forward.SkipZ();

	if (CheckWallOnBehind())
	{
		if (CheckWallOnRight())
			m_tempstrafeSpeed = -strafeSpeed;
		else if (CheckWallOnLeft())
			m_tempstrafeSpeed = strafeSpeed;
		
		m_strafeSpeed = m_tempstrafeSpeed;

		if ((m_isStuck || pev->speed >= pev->maxspeed) && !IsOnLadder() && m_jumpTime + 5.0f < engine->GetTime() && IsOnFloor())
			pev->button |= IN_JUMP;
	}
	else if (dot > 0 && !CheckWallOnRight())
		m_strafeSpeed = strafeSpeed;
	else if (!CheckWallOnLeft())
		m_strafeSpeed = -strafeSpeed;
	else if (GetCurrentTaskID() == TASK_CAMP)
		m_lastEnemy = nullptr;
}

// find hostage improve
int Bot::FindHostage(void)
{
	if (m_team != TEAM_COUNTER || !(g_mapType & MAP_CS) || m_isZombieBot)
		return -1;

	edict_t* ent = nullptr;
	while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "hostage_entity")))
	{
		bool canF = true;

		for (const auto& bot : g_botManager->m_bots)
		{
			if (bot != nullptr && bot->m_isAlive)
			{
				for (int j = 0; j < Const_MaxHostages; j++)
				{
					if (bot->m_hostages[j] == ent)
						canF = false;
				}
			}
		}

		const Vector entOrigin = GetEntityOrigin(ent);
		const int nearestIndex = g_waypoint->FindNearest(entOrigin, 512.0f, -1, ent);

		if (IsValidWaypoint(nearestIndex) && canF)
			return nearestIndex;
		else
		{
			// do we need second try?
			const int nearestIndex2 = g_waypoint->FindNearest(entOrigin);

			if (IsValidWaypoint(nearestIndex2) && canF)
				return nearestIndex2;
		}
	}

	return -1;
}

int Bot::FindLoosedBomb(void)
{
	if (GetGameMode() != MODE_BASE || m_team != TEAM_TERRORIST || !(g_mapType & MAP_DE))
		return -1; // don't search for bomb if the player is CT, or it's not defusing bomb

	edict_t* bombEntity = nullptr; // temporaly pointer to bomb

	// search the bomb on the map
	while (!FNullEnt(bombEntity = FIND_ENTITY_BY_CLASSNAME(bombEntity, "weaponbox")))
	{
		if (cstrcmp(GetWorldModelName(bombEntity), "backpack.mdl") == 0)
		{
			const Vector bombOrigin = GetEntityOrigin(bombEntity);
			const int nearestIndex = g_waypoint->FindNearest(bombOrigin, 512.0f, -1, bombEntity);
			if (IsValidWaypoint(nearestIndex))
				return nearestIndex;
			else
			{
				// do we need second try?
				const int nearestIndex2 = g_waypoint->FindNearest(bombOrigin);

				if (IsValidWaypoint(nearestIndex2))
					return nearestIndex2;
			}

			break;
		}
	}

	return -1;
}

bool Bot::IsWaypointOccupied(const int index)
{
	if (pev->solid == SOLID_NOT)
		return false;

	for (const auto& client : g_clients)
	{
		if (client.index < 0)
			continue;

		if (FNullEnt(client.ent))
			continue;

		if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || client.team != m_team || client.ent == GetEntity())
			continue;

		auto bot = g_botManager->GetBot(client.index);
		if (bot != nullptr)
		{
			if (bot->m_chosenGoalIndex == index)
				return true;

			if (bot->m_currentWaypointIndex == index)
				return true;

			if (bot->m_prevWptIndex == index)
				return true;
		}
		else
		{
			const Path* pointer = g_waypoint->GetPath(index);
			if (pointer && ((client.ent->v.origin + client.ent->v.velocity * m_frameInterval) - pointer->origin).GetLengthSquared() < SquaredI(pointer->radius + 54))
				return true;
		}
	}

	return false;
}

// this function tries to find nearest to current bot button, and returns pointer to
// it's entity, also here must be specified the target, that button must open
edict_t* Bot::FindNearestButton(const char* className)
{
	if (IsNullString(className))
		return nullptr;

	float nearestDistance = 65355.0f;
	edict_t* searchEntity = nullptr;
	edict_t* foundEntity = nullptr;

	// find the nearest button which can open our target
	while (!FNullEnt(searchEntity = FIND_ENTITY_BY_TARGET(searchEntity, className)))
	{
		float distance = (pev->origin - GetEntityOrigin(searchEntity)).GetLengthSquared();
		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			foundEntity = searchEntity;
		}
	}

	return foundEntity;
}
