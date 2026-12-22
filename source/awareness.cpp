#include <core.h>
#include <cmath>

ConVar ebot_prediction("ebot_prediction", "1");
ConVar ebot_smart_ammo("ebot_smart_ammo", "1");
ConVar ebot_jump_safety("ebot_jump_safety", "1");
ConVar ebot_failure_memory("ebot_failure_memory", "1");
ConVar ebot_profile_t("ebot_profile_t", "default");
ConVar ebot_profile_ct("ebot_profile_ct", "default");
ConVar ebot_grenade_awareness("ebot_grenade_awareness", "1");
ConVar ebot_environment("ebot_environment", "1");

namespace
{
struct DamageVolume { Vector low, high; };
DamageVolume volumes[128];
Vector blasts[32];
int volumeCount{}, blastCount{};
float nextScan{};

bool InVolume(const Vector& point, const DamageVolume& volume, float height)
{
	return point.x >= volume.low.x - 16 && point.x <= volume.high.x + 16 &&
		point.y >= volume.low.y - 16 && point.y <= volume.high.y + 16 &&
		point.z >= volume.low.z - height && point.z <= volume.high.z + height;
}

bool EntersVolume(const Vector& from, const Vector& to, const DamageVolume& volume, float height)
{
	if (InVolume(from, volume, height))
		return from == to;
	float enter = 0, leave = 1;
	for (int axis = 0; axis < 3; ++axis)
	{
		const float extent = axis == 2 ? height : 16;
		const float low = volume.low[axis] - extent - from[axis];
		const float high = volume.high[axis] + extent - from[axis];
		const float delta = to[axis] - from[axis];
		if (cabsf(delta) < 0.0001f)
		{
			if (low > 0 || high < 0)
				return false;
			continue;
		}
		enter = cmaxf(enter, (delta > 0 ? low : high) / delta);
		leave = cminf(leave, (delta > 0 ? high : low) / delta);
		if (enter > leave)
			return false;
	}
	return true;
}

bool Liquid(Vector point, float height)
{
	if (!g_engfuncs.pfnPointContents)
		return false;
	point.z -= height - 2;
	const int contents = POINT_CONTENTS(point);
	return contents == CONTENTS_LAVA || contents == CONTENTS_SLIME;
}
}

void ResetDangerScan()
{
	blastCount = volumeCount = 0;
	nextScan = 0;
}

// Keep position snapshots only. A grenade or trigger can be removed between frames.
void UpdateDangerScan()
{
	const float now = engine->GetTime();
	if (now < nextScan && nextScan - now <= 0.11f)
		return;
	ResetDangerScan();
	nextScan = now + 0.1f;
	if (!g_engfuncs.pfnFindEntityByString)
		return;
	if (ebot_environment.GetBool())
	{
		edict_t* item = nullptr;
		for (int i = 0; i < g_pGlobals->maxEntities && volumeCount < ARRAYSIZE_HLSDK(volumes); ++i)
		{
			item = FIND_ENTITY_BY_CLASSNAME(item, "trigger_hurt");
			if (FNullEnt(item))
				break;
			if (!item->free && item->v.solid == SOLID_TRIGGER && item->v.dmg > 0 &&
				!(item->v.spawnflags & 8) && !(item->v.flags & FL_KILLME))
				volumes[volumeCount++] = {item->v.absmin, item->v.absmax};
		}
	}
	if (!ebot_grenade_awareness.GetBool())
		return;
	edict_t* item = nullptr;
	for (int i = 0; i < g_pGlobals->maxEntities && blastCount < ARRAYSIZE_HLSDK(blasts); ++i)
	{
		item = FIND_ENTITY_BY_CLASSNAME(item, "grenade");
		if (FNullEnt(item))
			break;
		if (item->free || item->v.flags & FL_KILLME || item->v.effects & EF_NODRAW ||
			item->v.dmgtime <= now || item->v.dmgtime > now + 1.6f)
			continue;
		const char* model = GetWorldModelName(item);
		if (cstricmp(model, "hegrenade.mdl") && cstricmp(model, "flashbang.mdl"))
			continue;
		Vector end = item->v.origin;
		if (!(item->v.flags & FL_ONGROUND))
		{
			const float dt = cminf(item->v.dmgtime - now, 0.35f);
			end += item->v.velocity * dt;
			end.z -= 0.5f * engine->GetGravity() * (item->v.gravity > 0 ? item->v.gravity : 1.0f) * dt * dt;
			TraceResult tr{};
			TraceLine(item->v.origin, end, true, false, item, &tr);
			if (tr.flFraction < 1)
				end = tr.vecEndPos;
		}
		blasts[blastCount++] = end;
	}
}

bool DangerousGround(const Vector& from, const Vector& to, bool crouched)
{
	if (!ebot_environment.GetBool())
		return false;
	const float height = crouched ? 18.0f : 36.0f;
	const Vector mid = (from + to) * 0.5f;
	for (int i = 0; i < volumeCount; ++i)
		if (EntersVolume(from, to, volumes[i], height))
			return true;
	if (from == to)
		return Liquid(to, height);
	return (Liquid(mid, height) || Liquid(to, height)) && !Liquid(from, height);
}

float DamageTriggerCost(const Path& from, const Path& to)
{
	if (!volumeCount || !ebot_environment.GetBool())
		return 0;
	const float height = (from.flags & WAYPOINT_CROUCH) && (to.flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f;
	for (int i = 0; i < volumeCount; ++i)
		if (EntersVolume(from.origin, to.origin, volumes[i], height) || InVolume(to.origin, volumes[i], height))
			return 4096.0f;
	return 0;
}

bool Bot::EscapeDanger(float& forward, float& strafe, int& buttons)
{
	extern ConVar ebot_stopbots;
	if (!m_isAlive || m_notStarted || !ebot_environment.GetBool() || ebot_stopbots.GetBool() ||
		pev->maxspeed < 10 || IsOnLadder() || m_script.pathPaused || m_script.moveUntil > engine->GetTime())
		return false;

	const float now = engine->GetTime();
	const bool crouched = (pev->flags & FL_DUCKING) != 0;
	const float height = crouched ? 18.0f : 36.0f;
	const Vector origin = pev->origin;
	const bool recentHit = now < m_safety.hurtUntil &&
		(origin - m_safety.hurtSpot).GetLengthSquared() < SquaredF(80.0f);
	if (!recentHit && !DangerousGround(origin, origin, crouched))
	{
		m_safety.escape = nullvec;
		m_safety.nextEscape = 0;
		m_safety.crossingCheck = 0;
		m_safety.crossingStalled = false;
		return false;
	}

	// Swim toward the surface. Leave airborne jumps and ladder movement intact.
	if (IsInWater())
	{
		buttons |= IN_JUMP;
		return true;
	}
	if (!(pev->flags & FL_ONGROUND))
		return false;

	// Let a moving bot finish crossing. Once stalled, keep escaping until clear.
	if (!m_safety.crossingStalled && forward * forward + strafe * strafe > 1)
	{
		if (now >= m_safety.crossingCheck)
		{
			m_safety.crossingStalled = m_safety.crossingCheck > 0 &&
				(origin - m_safety.crossingOrigin).GetLengthSquared2D() < SquaredF(4.0f);
			m_safety.crossingOrigin = origin;
			m_safety.crossingCheck = now + 0.25f;
		}
		if (!m_safety.crossingStalled)
		{
			m_safety.escape = nullvec;
			m_safety.nextEscape = 0;
			return false;
		}
	}

	MakeVectors(Vector(0, m_moveAngles.y, 0));
	const Vector front = g_pGlobals->v_forward, right = g_pGlobals->v_right;
	if (now >= m_safety.nextEscape)
	{
		m_safety.nextEscape = now + 0.10f;
		Vector preferred = m_safety.escape == nullvec ? nullvec : m_safety.escape.Normalize2D();
		if (preferred == nullvec)
			preferred = pev->velocity.GetLengthSquared2D() > 1 ? pev->velocity.Normalize2D() * -1 : front;
		// Rank before tracing so the shared trace budget is spent on likely exits first.
		struct Candidate { Vector dir; float score; };
		Candidate choices[8];
		int count = 0;
		const bool liquid = Liquid(origin, height);
		for (int x = -1; x <= 1; ++x)
			for (int y = -1; y <= 1; ++y)
			{
				if (!x && !y)
					continue;
				const Vector dir = Vector(float(x), float(y), 0).Normalize2D();
				const Vector end = origin + dir * 48;
				float score = dir | preferred;
				if (recentHit)
					score += (end - m_safety.hurtSpot).GetLength2D() * 0.05f;
				if (liquid && !Liquid(end, height))
					score += 256;
				for (int i = 0; i < volumeCount; ++i)
				{
					const auto& v = volumes[i];
					if (!InVolume(origin, v, height))
						continue;
					// Negative depth rewards clearance beyond the edge of the brush.
					const float depth = cminf(cminf(end.x - v.low.x, v.high.x - end.x),
						cminf(end.y - v.low.y, v.high.y - end.y)) + 16;
					score += (depth < 0 ? 256.0f : 0.0f) - depth;
				}
				int slot = count++;
				while (slot && choices[slot - 1].score < score)
				{
					choices[slot] = choices[slot - 1];
					--slot;
				}
				choices[slot] = {dir, score};
			}
		m_safety.escape = nullvec;
		for (float distance : {48.0f, 24.0f})
		{
			for (const auto& choice : choices)
				if (CanStepLocally(choice.dir, distance))
				{
					m_safety.escape = choice.dir * distance;
					m_safety.dodgeUntil = 0;
					break;
				}
			if (m_safety.escape != nullvec)
				break;
		}
	}
	if (m_safety.escape == nullvec || DangerousGround(origin, origin + m_safety.escape, crouched))
		return false;
	buttons &= ~(IN_JUMP | IN_USE | IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT);
	const Vector velocity = m_safety.escape.Normalize2D() * cminf(pev->maxspeed, m_safety.escape.GetLength2D() * 10);
	forward = velocity | front;
	strafe = velocity | right;
	return true;
}

void Bot::AvoidDanger(float& forward, float& strafe, int& buttons)
{
	extern ConVar ebot_stopbots;
	if (!m_isAlive || m_notStarted || g_roundEnded || ebot_stopbots.GetBool() || pev->maxspeed < 10 ||
		!IsOnFloor() || IsOnLadder() || IsInWater() || m_safety.brakeUntil > engine->GetTime() ||
		(m_currentTravelFlags & PATHFLAG_JUMP && !m_localNavigation.active))
		return;
	const float now = engine->GetTime();
	const bool crouched = (pev->flags & FL_DUCKING) != 0;
	MakeVectors(Vector(0, m_moveAngles.y, 0));
	const Vector front = g_pGlobals->v_forward, right = g_pGlobals->v_right;
	const Vector wish = front * forward + right * strafe;
	const Vector ahead = wish.GetLengthSquared2D() < 1 ? nullvec : wish.Normalize2D() * cclampf(wish.GetLength2D() * 0.26f, 32, 80);
	// Waypoint-free movement has already checked its direct step and detours.
	const bool unsafe = !m_localNavigation.active && wish.GetLengthSquared2D() > 1 &&
		DangerousGround(pev->origin, pev->origin + ahead, crouched);
	const auto task = GetCurrentTaskID();
	const bool canDodge = task != TASK_PLANTBOMB && task != TASK_DEFUSEBOMB && !m_script.pathPaused &&
		m_script.moveUntil <= now && !(buttons & IN_USE);
	if (!unsafe && !blastCount && now >= m_safety.dodgeUntil)
		return;
	if (canDodge && now >= m_safety.nextDodge)
	{
		m_safety.nextDodge = now + 0.12f;
		m_safety.dodgeUntil = 0;
		float closest = SquaredF(360.0f);
		Vector away{};
		for (int i = 0; i < blastCount; ++i)
		{
			const Vector delta = pev->origin - blasts[i];
			if (delta.GetLengthSquared() >= closest)
				continue;
			TraceResult tr{};
			TraceLine(EyePosition(), blasts[i], true, false, GetEntity(), &tr);
			if (tr.flFraction < 0.96f && (tr.vecEndPos - blasts[i]).GetLengthSquared() > SquaredF(16.0f))
				continue;
			closest = delta.GetLengthSquared();
			away = delta.GetLengthSquared2D() > 1 ? delta.Normalize2D() : front * -1;
		}
		if (unsafe || away != nullvec)
		{
			const Vector base = away != nullvec ? away : ahead.Normalize2D();
			const Vector side(-base.y, base.x, 0);
			const Vector options[] = {base, (base + side).Normalize2D(), (base - side).Normalize2D(), side, side * -1};
			// A detour must make forward progress and clear the obstacle ahead.
			// Otherwise preserve the planned route, even when it costs health.
			for (int i = away == nullvec ? 1 : 0; i < (away == nullvec ? 3 : 5); ++i)
			{
				const Vector step = options[i];
				const Vector end = pev->origin + step * 64;
				if (away == nullvec && DangerousGround(end, end, crouched))
					continue;
				bool closer = false;
				for (int j = 0; j < blastCount; ++j)
					if ((pev->origin + step * 64 - blasts[j]).GetLengthSquared() < closest)
						closer = true;
				if (closer || !CanStepLocally(step, 64) ||
					(away == nullvec && !CanStepFrom(end, base, ahead.GetLength2D())))
					continue;
				m_safety.dodge = step;
				m_safety.dodgeUntil = now + 0.16f;
				break;
			}
		}
	}
	const bool dodge = canDodge && now < m_safety.dodgeUntil &&
		!DangerousGround(pev->origin, pev->origin + m_safety.dodge * 48, crouched);
	if (dodge)
	{
		buttons &= ~(IN_JUMP | IN_FORWARD | IN_BACK | IN_MOVELEFT | IN_MOVERIGHT);
		forward = (m_safety.dodge | front) * pev->maxspeed;
		strafe = (m_safety.dodge | right) * pev->maxspeed;
	}
}

void Bot::ConfigureProfile(int value)
{
	if (value < -1 || value > 3)
		return;
	m_scriptProfile = false;
	m_profileOverride = value;
	RefreshProfile();
}

void Bot::RefreshProfile()
{
	if (m_scriptProfile)
		return;
	int value = m_profileOverride;
	if (value < 0)
	{
		const char* mode = m_team == TEAM_TERRORIST ? ebot_profile_t.GetString() :
			m_team == TEAM_COUNTER ? ebot_profile_ct.GetString() : "";
		if (!cstricmp(mode, "mixed"))
			value = 1 + (GetIndex() - 1) % 3;
		else if (!cstricmp(mode, "aggressive"))
			value = 1;
		else if (!cstricmp(mode, "defensive"))
			value = 2;
		else if (!cstricmp(mode, "support"))
			value = 3;
		else
			value = 0;
	}
	SetBehaviorProfile(static_cast<BotBehaviorProfile>(value));
}

float Bot::ProfileDistance(float distance) const
{
	if (distance <= 0)
		return distance;
	switch (m_behaviorProfile)
	{
	case BotBehaviorProfile::Aggressive: return distance * 0.75f;
	case BotBehaviorProfile::Defensive: return distance * 1.4f;
	case BotBehaviorProfile::Support: return distance * 1.15f;
	default: return distance;
	}
}

float Bot::ThreatScore(const Vector& target, float distance) const
{
	if (m_behaviorProfile == BotBehaviorProfile::Support && distance > SquaredF(128.0f))
	{
		for (const auto& ally : g_clients)
			if ((ally.flags & CFLAG_ALIVE) && ally.team == m_team && ally.ent != pev->pContainingEntity &&
				!FNullEnt(ally.ent) && !ally.ent->free && ally.ent->serialnumber == ally.serial &&
				(ally.origin - target).GetLengthSquared() < SquaredF(192.0f))
				return distance * 0.55f;
	}
	return distance;
}

Vector Bot::PredictedOffset(const Vector& velocity, float seconds, float limit) const
{
	const float speed = velocity.GetLengthSquared();
	if (!std::isfinite(speed) || speed < 1 || !std::isfinite(seconds) || seconds <= 0)
		return nullvec;
	return velocity * cminf(seconds, limit / csqrtf(speed));
}
