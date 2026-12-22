#include <core.h>
#include <cmath>

ConVar ebot_avoid_map_lasers("ebot_avoid_map_lasers", "1");

namespace
{
// GoldSrc's persistent CBeam encoding. Temporary effects have no such entity.
constexpr int BeamPoints = 0;
constexpr int BeamPointEntity = 1;
constexpr int BeamEntities = 2;
constexpr int BeamTypeMask = 0x0f;
constexpr int BeamEntityMask = 0xfff;
constexpr float StandingHalfHeight = 36.0f;
constexpr float CrouchingHalfHeight = 18.0f;
constexpr float LaserMargin = 5.0f;

struct BeamHandle
{
	int index;
	int serial;
};

struct LaserBeam
{
	Vector start;
	Vector end;
	int teams;
	int emitter;
};

struct PluginLaser
{
	BeamHandle handle;
	LaserBeam beam;
	const void* owner;
};

Array<BeamHandle> mapBeamEntities;
Array<LaserBeam> activeMapBeams;
Array<PluginLaser> pluginLasers;
int activeMapBeamCount = 0;
float nextBeamScan = 0.0f;
int laserTraceBudget = 0;

bool FinitePoint(const Vector& point)
{
	return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

bool ValidBeam(const Vector& start, const Vector& end)
{
	const float lengthSquared = (end - start).GetLengthSquared();
	return FinitePoint(start) && FinitePoint(end) && std::isfinite(lengthSquared) && lengthSquared > SquaredF(1.0f);
}

edict_t* BeamEdict(int index)
{
	if (index <= 0 || index >= g_pGlobals->maxEntities)
		return nullptr;
	edict_t* entity = INDEXENT(index);
	return entity != nullptr && !entity->free && !(entity->v.flags & FL_KILLME) ? entity : nullptr;
}

bool ReadMapBeam(const edict_t& entity, LaserBeam& beam)
{
	const entvars_t& vars = entity.v;
	if (!(vars.flags & FL_CUSTOMENTITY) || (vars.effects & EF_NODRAW) || vars.modelindex <= 0 ||
		!std::isfinite(vars.dmg) || vars.dmg <= 0.0f || vars.nextthink <= 0.0f)
		return false;

	beam.start = vars.origin;
	beam.end = vars.angles;
	beam.teams = HAZARD_TEAM_BOTH;
	const int type = vars.rendermode & BeamTypeMask;
	if (type == BeamEntities)
	{
		const edict_t* start = BeamEdict(vars.sequence & BeamEntityMask);
		if (start == nullptr || start != vars.owner)
			return false;
		beam.start = start->v.origin;
	}
	if (type == BeamEntities || type == BeamPointEntity)
	{
		const edict_t* end = BeamEdict(vars.skin & BeamEntityMask);
		if (end == nullptr || end != vars.aiment)
			return false;
		beam.end = end->v.origin;
	}
	else if (type != BeamPoints)
		return false;

	return ValidBeam(beam.start, beam.end);
}

void FindMapBeamEntities()
{
	mapBeamEntities.RemoveAll();
	for (const char* classname : {"env_laser", "env_beam", "env_lightning"})
	{
		edict_t* entity = nullptr;
		for (int examined = 0; examined < g_pGlobals->maxEntities; ++examined)
		{
			entity = FIND_ENTITY_BY_CLASSNAME(entity, classname);
			if (FNullEnt(entity))
				break;
			const int index = ENTINDEX(entity);
			if (index > 0 && index < g_pGlobals->maxEntities && !entity->free &&
				!mapBeamEntities.Push(BeamHandle{index, entity->serialnumber}))
				return;
		}
	}
}

Vector Cross(const Vector& a, const Vector& b)
{
	return Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

bool Separates(const Vector& axis, const Vector& offset, const Vector& travel, const Vector& beam, const Vector& hull)
{
	const float hullExtent = cabsf(axis.x) * hull.x + cabsf(axis.y) * hull.y + cabsf(axis.z) * hull.z;
	return cabsf(offset | axis) > cabsf(travel | axis) + cabsf(beam | axis) + hullExtent;
}

bool IntersectsSweptHull(const LaserBeam& beam, const Vector& from, const Vector& to, float halfHeight)
{
	const Vector travel = (to - from) * 0.5f;
	const Vector length = (beam.end - beam.start) * 0.5f;
	const Vector offset = (beam.start + length) - (from + travel + Vector(0.0f, 0.0f, halfHeight));
	const Vector hull(16.0f + LaserMargin, 16.0f + LaserMargin, halfHeight + LaserMargin);

	// Test the beam against the swept box using the separating axes of both segments and the box.
	const Vector axes[] = {Vector(1.0f, 0.0f, 0.0f), Vector(0.0f, 1.0f, 0.0f), Vector(0.0f, 0.0f, 1.0f)};
	for (const Vector& axis : axes)
	{
		if (Separates(axis, offset, travel, length, hull))
			return false;
	}
	for (const Vector& axis : axes)
	{
		if (Separates(Cross(travel, axis), offset, travel, length, hull) ||
			Separates(Cross(length, axis), offset, travel, length, hull))
			return false;
	}
	return !Separates(Cross(travel, length), offset, travel, length, hull);
}

bool TraceLaserClearance(const Vector& start, const Vector& end, int hull, edict_t* bot, TraceResult& trace)
{
	if (laserTraceBudget <= 0)
		return false;
	--laserTraceBudget;
	TraceHull(start, end, false, hull, bot, &trace);
	return !trace.fStartSolid && !trace.fAllSolid;
}

bool CanCrouchUnderBeam(const Vector& from, const Vector& to, edict_t* bot)
{
	const Vector center(0.0f, 0.0f, CrouchingHalfHeight + 2.0f);
	TraceResult trace{};
	return TraceLaserClearance(from + center, to + center, head_hull, bot, trace) && trace.flFraction == 1.0f;
}

bool CanJumpOverBeam(const Vector& feet, const Vector& velocity, float gravity, edict_t* bot, int teamMask)
{
	// A normal GoldSrc jump gives about 268 units/sec of vertical speed at default gravity.
	constexpr float jumpSpeed = 268.328f;
	constexpr int arcSteps = 8;
	if (gravity < 400.0f || gravity > 1600.0f || !std::isfinite(gravity))
		return false;
	const float airTime = 2.0f * jumpSpeed / gravity;
	const Vector landing = feet + velocity * airTime;
	if (!MapLaserBlocksMovement(feet, landing, false, false, teamMask))
		return false;

	Vector points[arcSteps + 1];
	points[0] = feet;
	for (int step = 1; step <= arcSteps; ++step)
	{
		const float time = airTime * (static_cast<float>(step) / arcSteps);
		const float rise = cmaxf(0.0f, time * (jumpSpeed - 0.5f * gravity * time));
		points[step] = feet + velocity * time + Vector(0.0f, 0.0f, rise);
		if (MapLaserBlocksMovement(points[step - 1], points[step], false, false, teamMask))
			return false;
	}

	const Vector center(0.0f, 0.0f, StandingHalfHeight + 2.0f);
	for (int step = 1; step <= arcSteps; ++step)
	{
		TraceResult clearance{};
		if (!TraceLaserClearance(points[step - 1] + center, points[step] + center, human_hull, bot, clearance) ||
			clearance.flFraction < 1.0f)
			return false;
	}
	TraceResult ground{};
	return TraceLaserClearance(landing + center, landing + center - Vector(0.0f, 0.0f, 18.0f), human_hull, bot, ground) &&
		ground.flFraction < 1.0f && ground.vecPlaneNormal.z >= 0.7f && !PlatformExpiring(ground.pHit);
}
}

void ResetMapLasers()
{
	ResetDangerScan();
	mapBeamEntities.RemoveAll();
	activeMapBeams.RemoveAll();
	activeMapBeamCount = 0;
	nextBeamScan = 0.0f;
}

bool SetPluginLaserHazard(edict_t* emitter, const Vector& start, const Vector& end, int teams, bool updateOnly, const void* owner)
{
	if (FNullEnt(emitter) || emitter->free || (emitter->v.flags & FL_KILLME) || IsValidPlayer(emitter) ||
		(teams & ~HAZARD_TEAM_BOTH) != 0 || !ValidBeam(start, end))
		return false;
	const int index = ENTINDEX(emitter);
	const PluginLaser replacement{{index, emitter->serialnumber}, {start, end, teams, index}, owner};
	for (int slot = 0; slot < pluginLasers.GetElementNumber(); ++slot)
	{
		PluginLaser& existing = pluginLasers[slot];
		if (existing.handle.index != index)
			continue;
		if (updateOnly && existing.handle.serial != replacement.handle.serial)
			return false;
		existing = replacement;
		return true;
	}
	return !updateOnly && pluginLasers.Push(replacement);
}

bool RemovePluginLaserHazard(edict_t* emitter)
{
	if (FNullEnt(emitter) || emitter->free)
		return false;
	const int index = ENTINDEX(emitter);
	for (int slot = 0; slot < pluginLasers.GetElementNumber(); ++slot)
	{
		const BeamHandle& handle = pluginLasers[slot].handle;
		if (handle.index == index && handle.serial == emitter->serialnumber)
			return pluginLasers.RemoveAt(slot);
	}
	return false;
}

void PrunePluginLasers()
{
	for (int i = pluginLasers.GetElementNumber() - 1; i >= 0; --i)
		if (BridgeOwnerGone(pluginLasers[i].owner))
			pluginLasers.RemoveAt(i);
}

void ClearPluginLaserHazards()
{
	pluginLasers.RemoveAll();
	const int activePluginCount = activeMapBeams.GetElementNumber() - activeMapBeamCount;
	if (activePluginCount > 0)
		activeMapBeams.RemoveAt(activeMapBeamCount, activePluginCount);
}

void UpdateMapLasers()
{
	activeMapBeams.RemoveAll();
	activeMapBeamCount = 0;
	laserTraceBudget = 64;
	if (g_engfuncs.pfnPEntityOfEntIndex == nullptr || g_pGlobals == nullptr)
	{
		nextBeamScan = 0.0f;
		return;
	}

	if (ebot_avoid_map_lasers.GetBool() && g_engfuncs.pfnFindEntityByString != nullptr)
	{
		const float now = engine->GetTime();
		if (now >= nextBeamScan)
		{
			FindMapBeamEntities();
			nextBeamScan = now + 0.5f;
		}
		for (int index = 0; index < mapBeamEntities.GetElementNumber(); ++index)
		{
			const BeamHandle& handle = mapBeamEntities[index];
			const edict_t* entity = BeamEdict(handle.index);
			LaserBeam beam{};
			beam.emitter = handle.index;
			if (entity != nullptr && entity->serialnumber == handle.serial && ReadMapBeam(*entity, beam) &&
				!activeMapBeams.Push(beam))
				break;
		}
		activeMapBeamCount = activeMapBeams.GetElementNumber();
	}
	else
		nextBeamScan = 0.0f;

	for (int index = pluginLasers.GetElementNumber() - 1; index >= 0; --index)
	{
		const PluginLaser& laser = pluginLasers[index];
		const edict_t* emitter = BeamEdict(laser.handle.index);
		if (emitter == nullptr || emitter->serialnumber != laser.handle.serial)
			pluginLasers.RemoveAt(index);
		else if (laser.beam.teams != 0 && !activeMapBeams.Push(laser.beam))
			return;
	}
}

int GetActiveMapLaserCount()
{
	return activeMapBeamCount;
}

int GetActivePluginLaserHazardCount()
{
	return activeMapBeams.GetElementNumber() - activeMapBeamCount;
}

bool MapLaserBlocksMovement(const Vector& from, const Vector& to, bool crouched, bool allowExit, int teamMask, int* emitter)
{
	if (activeMapBeams.IsEmpty())
		return false;

	const float halfHeight = crouched ? CrouchingHalfHeight : StandingHalfHeight;
	for (int index = 0; index < activeMapBeams.GetElementNumber(); ++index)
	{
		const LaserBeam& beam = activeMapBeams[index];
		if ((beam.teams & teamMask) && IntersectsSweptHull(beam, from, to, halfHeight) &&
			!(allowExit && IntersectsSweptHull(beam, from, from, halfHeight) &&
				!IntersectsSweptHull(beam, to, to, halfHeight)))
		{
			if (emitter)
				*emitter = beam.emitter;
			return true;
		}
	}
	return false;
}

float MapLaserWaypointCost(const Path& from, const Path& to, int teamMask)
{
	if (activeMapBeams.IsEmpty())
		return 0.0f;

	const bool crouched = (from.flags & WAYPOINT_CROUCH) && (to.flags & WAYPOINT_CROUCH);
	const Vector start = from.origin - Vector(0.0f, 0.0f, (from.flags & WAYPOINT_CROUCH) ? CrouchingHalfHeight : StandingHalfHeight);
	const Vector end = to.origin - Vector(0.0f, 0.0f, (to.flags & WAYPOINT_CROUCH) ? CrouchingHalfHeight : StandingHalfHeight);
	return MapLaserBlocksMovement(start, end, crouched, true, teamMask) ? 4096.0f : 0.0f;
}

int Bot::LaserTeamMask() const
{
	const int teamMask = GetActiveBotTeamMask(m_team);
	return teamMask != 0 ? teamMask : HAZARD_TEAM_BOTH;
}

void Bot::AvoidMapLasers(float& forward, float& strafe, int& buttons)
{
	m_blockingHazard = m_hazardAction = 0;
	if ((!HasAvoidZones() && activeMapBeams.IsEmpty()) || !m_isAlive || IsOnLadder() || IsInWater() ||
		!IsOnFloor() || (forward == 0.0f && strafe == 0.0f))
		return;

	MakeVectors(Vector(0.0f, m_moveAngles.y, 0.0f));
	const Vector wish = g_pGlobals->v_forward * forward + g_pGlobals->v_right * strafe;
	const Vector direction = wish.Normalize2D();
	const Vector velocity(pev->velocity.x, pev->velocity.y, 0.0f);
	const bool crouching = (pev->flags & FL_DUCKING) != 0;
	const Vector feet = pev->origin - Vector(0.0f, 0.0f, crouching ? CrouchingHalfHeight : StandingHalfHeight);
	const float speed = cmaxf(velocity.GetLength2D(), cminf(wish.GetLength2D(), pev->maxspeed));
	const Vector ahead = feet + direction * cclampf(speed * 0.48f, 48.0f, 144.0f);
	const int teamMask = LaserTeamMask();
	if (ZoneBlocks(pev->origin, pev->origin + (ahead - feet), teamMask))
	{
		m_hazardAction = 3;
		forward = strafe = 0;
		buttons &= ~(IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT | IN_JUMP);
		return;
	}
	if (!MapLaserBlocksMovement(feet, ahead, false, true, teamMask, &m_blockingHazard))
		return;

	m_hazardAction = 3;
	const Vector brakingPoint = feet + direction * cmaxf(26.0f, speed * 0.27f);
	if (!MapLaserBlocksMovement(feet, ahead, true, true, teamMask) && CanCrouchUnderBeam(feet, brakingPoint, GetEntity()))
	{
		m_hazardAction = 2;
		buttons |= IN_DUCK;
		buttons &= ~IN_JUMP;
		if (crouching || !MapLaserBlocksMovement(feet, brakingPoint, false, true, teamMask))
			return;
	}
	else
	{
		const float gravity = engine->GetGravity() * (pev->gravity > 0.0f ? pev->gravity : 1.0f);
		if (!crouching && !((buttons | pev->oldbuttons) & (IN_DUCK | IN_JUMP)) &&
			(velocity | direction) > 130.0f && (velocity.Normalize2D() | direction) > 0.97f &&
			CanJumpOverBeam(feet, velocity, gravity, GetEntity(), teamMask))
		{
			m_hazardAction = 1;
			buttons |= IN_JUMP;
			return;
		}
		if (!MapLaserBlocksMovement(feet, brakingPoint, crouching, true, teamMask))
			return;

		if (!m_localNavigation.active && engine->GetTime() >= m_nextMapLaserRepath)
		{
			m_nextMapLaserRepath = engine->GetTime() + 0.75f;
			const int goal = m_navNode.Last();
			const auto* previous = g_waypoint->GetPath(m_prevWptIndex);
			if (IsValidWaypoint(goal) && previous != nullptr && m_prevWptIndex != goal)
			{
				// Replan from the last waypoint on this side of the beam.
				const Vector previousFeet = previous->origin -
					Vector(0.0f, 0.0f, (previous->flags & WAYPOINT_CROUCH) ? CrouchingHalfHeight : StandingHalfHeight);
				if (!MapLaserBlocksMovement(feet, previousFeet, crouching, true, teamMask))
				{
					DeleteSearchNodes();
					FindPath(m_prevWptIndex, goal);
				}
			}
		}
	}

	forward = strafe = 0.0f;
	buttons &= ~(IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT | IN_JUMP);
}
