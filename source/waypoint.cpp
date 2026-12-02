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
#include <cmath>
#include <chrono>
#include <cstring>
#include <memory>
#include <utility>
#ifndef PLATFORM_WIN32
#include <cerrno>
#include <spawn.h>
#include <signal.h>
#include <sys/wait.h>

extern char** environ;
#endif

ConVar ebot_analyze_distance("ebot_analyze_distance", "40");
ConVar ebot_analyze_disable_fall_connections("ebot_analyze_disable_fall_connections", "0");
ConVar ebot_analyze_max_jump_height("ebot_analyze_max_jump_height", "62");
ConVar ebot_use_old_analyzer("ebot_use_old_analyzer", "0");
ConVar ebot_analyzer_min_fps("ebot_analyzer_min_fps", "30.0");
ConVar ebot_analyze_auto_start("ebot_analyze_auto_start", "1");
ConVar ebot_download_waypoints("ebot_download_waypoints", "1");
ConVar ebot_download_waypoints_from("ebot_download_waypoints_from", "https://github.com/EfeDursun125/EBOT-WP/raw/main");
ConVar ebot_waypoint_size("ebot_waypoint_size", "7");
ConVar ebot_waypoint_r("ebot_waypoint_r", "0");
ConVar ebot_waypoint_g("ebot_waypoint_g", "255");
ConVar ebot_waypoint_b("ebot_waypoint_b", "0");

// this function initialize the waypoint structures..
void Waypoint::Initialize(void)
{
    ClearGraph();
    m_loadStatus = LoadStatus{};
    m_analysisResult = "not run";
}

void Waypoint::ClearGraph(void)
{
    CancelAnalysis();
    for (auto& path : m_activePaths)
    {
        delete path;
        path = nullptr;
    }

    g_numWaypoints = 0;
    m_activeGraphSource = "none";
    m_lastWaypoint = nullvec;
    m_cacheWaypointIndex = m_findWPIndex = m_facingAtIndex = m_lastJumpWaypoint = m_lastFallWaypoint = -1;
    InitTypes();
}

void Waypoint::RefreshNavigation(void)
{
    if (m_paths != m_activePaths)
        return;

    if (g_analyzewaypoints)
        CancelAnalysis();
    m_activeGraphSource = g_numWaypoints > 0 ? "edited in memory" : "none";
    InitTypes();
    g_botManager->InvalidateWaypointRoutes();
}

void SetFlags(const char* className, const int index, const int flag, bool checkEffect = false)
{
    Path* pointer = g_waypoint->GetPath(index);
    if (pointer == nullptr)
        return;

    edict_t* ent = nullptr;
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, className)))
    {
        if (checkEffect && ((ent->v.effects & EF_NODRAW) || ent->v.speed > 0.0f))
            continue;

        if (!Math::BBoxIntersects(ent->v.absmin, pointer->origin, ent->v.absmax, pointer->origin))
            continue;
        
        pointer->flags |= flag;
    }
}

void SetGoals(void)
{
    int i;
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (g_mapType & MAP_DE)
        {
            SetFlags("func_bomb_target", i, WAYPOINT_GOAL);
            SetFlags("info_bomb_target", i, WAYPOINT_GOAL);
        }
        else if (g_mapType & MAP_CS)
        {
            SetFlags("monster_scientist", i, WAYPOINT_GOAL, true);
            SetFlags("hostage_entity", i, WAYPOINT_GOAL, true);
            SetFlags("info_hostage_rescue", i, WAYPOINT_RESCUE);
            SetFlags("func_hostage_rescue", i, WAYPOINT_RESCUE);
        }
        else if (g_mapType & MAP_AS)
        {
            SetFlags("func_escapezone", i, WAYPOINT_GOAL);
            SetFlags("func_vip_safetyzone", i, WAYPOINT_GOAL);
        }
    }
}

bool CheckCrouchRequirement(const Vector TargetPosition)
{
    TraceResult upcheck{};
    const Vector TargetPosition2 = Vector(TargetPosition.x, TargetPosition.y, (TargetPosition.z + 36.0f));
    TraceHull(TargetPosition, TargetPosition2, true, point_hull, g_hostEntity, &upcheck);
    return upcheck.flFraction != 1.0f;
}

void CreateWaypoint(Vector Next, float range)
{
    Next.z += 19.0f;
    TraceResult tr{};
    TraceHull(Next, Next, NO_BOTH, HULL_HEAD, g_hostEntity, &tr);
    Next.z -= 19.0f;

    range *= 0.75f;
    if (tr.flFraction != 1.0f && !IsBreakable(tr.pHit))
        return;

    const int startindex = g_waypoint->FindNearestInCircle(tr.vecEndPos, range);
    if (IsValidWaypoint(startindex))
        return;

    TraceResult tr2{};
    TraceHull(tr.vecEndPos, Vector(tr.vecEndPos.x, tr.vecEndPos.y, (tr.vecEndPos.z - 800.0f)), NO_BOTH, HULL_HEAD, g_hostEntity, &tr2);

    if (tr2.flFraction == 1.0f)
        return;

    const bool isBreakable = IsBreakable(tr.pHit);
    Vector TargetPosition = tr2.vecEndPos;
    TargetPosition.z = TargetPosition.z + 19.0f;

    const int endindex = g_waypoint->FindNearestInCircle(TargetPosition, range);
    if (IsValidWaypoint(endindex))
        return;

    const int parent = g_waypoint->FindNearestInCircle(TargetPosition, 256.0f);
    if (!IsValidWaypoint(parent))
        return;

    const Vector targetOrigin = g_waypoint->GetPath(parent)->origin;
    g_analyzeputrequirescrouch = CheckCrouchRequirement(TargetPosition);
    if (g_waypoint->IsNodeReachable(targetOrigin, TargetPosition))
        g_waypoint->Add(isBreakable ? 1 : -1, g_analyzeputrequirescrouch ? Vector(TargetPosition.x, TargetPosition.y, (TargetPosition.z - 18.0f)) : TargetPosition);
}

void Waypoint::SetAnalysisWorkspace(bool active)
{
    m_paths = active ? m_analysisPaths : m_activePaths;
    std::swap(g_numWaypoints, m_analysisCount);
    std::swap(m_lastWaypoint, m_analysisLastWaypoint);
}

void Waypoint::CancelAnalysis(void)
{
    if (g_analyzewaypoints)
        m_analysisResult = "canceled";
    for (auto& path : m_analysisPaths)
    {
        delete path;
        path = nullptr;
    }
    m_analysisCount = 0;
    g_analyzewaypoints = false;
}

bool Waypoint::StartAnalysis(bool seed)
{
    if (g_analyzewaypoints)
        return false;

    for (int i = 0; i < g_numWaypoints; ++i)
    {
        m_analysisPaths[i] = new(std::nothrow) Path(*m_paths[i]);
        if (m_analysisPaths[i] == nullptr)
        {
            CancelAnalysis();
            m_analysisResult = "failed to allocate workspace";
            AddLogEntry(LOG_ERROR, "Could not allocate waypoint analysis workspace");
            return false;
        }
    }

    m_analysisCount = g_numWaypoints;
    m_analysisLastWaypoint = m_lastWaypoint;
    m_analysisNode = 0;
    m_analysisDirection = 0;
    m_analysisLegacy = ebot_use_old_analyzer.GetBool();
    if (seed)
    {
        SetAnalysisWorkspace(true);
        CreateBasic();
        SetAnalysisWorkspace(false);
    }

    g_analyzewaypoints = m_analysisCount > 0;
    m_analysisResult = g_analyzewaypoints ? "running" : "no seed waypoints";
    return g_analyzewaypoints;
}

static float AnalysisSpacing()
{
    const float configured = ebot_analyze_distance.GetFloat();
    return std::isfinite(configured) && configured > 0.0f ? cminf(configured, 128.0f) : 40.0f;
}

void Waypoint::Analyze(void)
{
    if (!g_analyzewaypoints)
        return;

    if (FNullEnt(g_hostEntity) && !IsDedicatedServer())
        return;

    constexpr int normalProbes = 4;
    const float minimumFps = ebot_analyzer_min_fps.GetFloat();
    const int probeLimit = minimumFps > 0.0f && g_pGlobals->frametime > 1.0f / minimumFps ? 1 : normalProbes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
    const float range = AnalysisSpacing();
    const Vector offsets[] = {
        Vector(range, 0, 0), Vector(-range, 0, 0), Vector(0, range, 0), Vector(0, -range, 0),
        Vector(range, 0, 128), Vector(-range, 0, 128), Vector(0, range, 128), Vector(0, -range, 128)
    };

    SetAnalysisWorkspace(true);
    for (int probes = 0; probes < probeLimit && m_analysisNode < g_numWaypoints; ++probes)
    {
        const Vector origin = m_paths[m_analysisNode]->origin;
        if (m_analysisLegacy)
        {
            CreateWaypoint(origin + Vector(CRandomFloat(-range - 5.0f, range + 5.0f),
                CRandomFloat(-range - 5.0f, range + 5.0f), CRandomFloat(1.0f, cmaxf(1.0f, range))), range);
            ++m_analysisNode;
        }
        else
        {
            CreateWaypoint(origin + offsets[m_analysisDirection], range);
            if (++m_analysisDirection == ARRAYSIZE_HLSDK(offsets))
            {
                m_analysisDirection = 0;
                ++m_analysisNode;
            }
        }

        if (std::chrono::steady_clock::now() >= deadline)
            break;
    }
    g_analyzeputrequirescrouch = false;
    SetAnalysisWorkspace(false);

    if (m_analysisNode >= m_analysisCount)
    {
        if (m_analysisLegacy)
            m_analysisNode = 0; // The legacy analyzer runs until explicitly stopped.
        else
            FinishAnalysis();
    }
}

void Waypoint::FinishAnalysis(void)
{
    if (!g_analyzewaypoints)
        return;

    SetAnalysisWorkspace(true);
    AnalyzeDeleteUselessWaypoints();
    SetGoals();
    const bool saved = g_numWaypoints > 0 && Save();
    SetAnalysisWorkspace(false);

    if (saved)
    {
        for (int i = 0; i < Const_MaxWaypoints; ++i)
            std::swap(m_activePaths[i], m_analysisPaths[i]);
        g_numWaypoints = m_analysisCount;
    }

    CancelAnalysis();
    if (saved)
    {
        m_cacheWaypointIndex = m_findWPIndex = m_facingAtIndex = m_lastJumpWaypoint = m_lastFallWaypoint = -1;
        RefreshNavigation();
        m_analysisResult = "published";
        m_activeGraphSource = "analyzer";
        ServerPrint("Waypoint analysis finished. Installed %d nodes.", g_numWaypoints);
    }
    else
    {
        m_analysisResult = "finished without publishing a graph";
        ServerPrint("Waypoint analysis produced no usable file. Keeping the active graph.");
    }

    g_waypointOn = false;
    g_editNoclip = false;
    if (!FNullEnt(g_hostEntity))
    {
        g_hostEntity->v.movetype = MOVETYPE_WALK;
        ServerCommand("ebot wp mdl off");
    }
}

void Waypoint::AnalyzeDeleteUselessWaypoints(void)
{
    bool connected[Const_MaxWaypoints]{};
    int remap[Const_MaxWaypoints];
    const int previousCount = g_numWaypoints;
    for (int i = 0; i < previousCount; ++i)
    {
        Path* path = m_paths[i];
        if (path == nullptr)
            continue;

        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            const int destination = path->index[slot];
            if (destination == i || GetPath(destination) == nullptr)
            {
                path->index[slot] = -1;
                path->connectionFlags[slot] = 0;
            }
            else
            {
                connected[i] = true;
                connected[destination] = true;
            }
        }
    }

    int count = 0;
    for (int i = 0; i < previousCount; ++i)
    {
        remap[i] = -1;
        if (connected[i])
        {
            remap[i] = count;
            m_paths[count++] = m_paths[i];
        }
        else
            delete m_paths[i];
    }
    for (int i = count; i < previousCount; ++i)
        m_paths[i] = nullptr;
    g_numWaypoints = count;

    for (int i = 0; i < count; ++i)
    {
        for (int16& destination : m_paths[i]->index)
        {
            if (destination >= 0)
                destination = static_cast<int16>(remap[destination]);
        }
    }

    RefreshNavigation();
}

void Waypoint::AddPath(const int addIndex, const int pathIndex, const int type)
{
    Path* path = GetPath(addIndex);
    const Path* destination = GetPath(pathIndex);
    if (path == nullptr || destination == nullptr || addIndex == pathIndex)
        return;

    int slot = -1;
    int farthest = -1;
    float farthestDistance = (path->origin - destination->origin).GetLengthSquared();
    for (int i = 0; i < Const_MaxPathIndex; ++i)
    {
        const int index = path->index[i];
        if (index == pathIndex)
            return;

        const Path* other = GetPath(index);
        if (other == nullptr)
        {
            if (slot < 0)
                slot = i;
            continue;
        }

        const float distance = (path->origin - other->origin).GetLengthSquared();
        if (distance > farthestDistance)
        {
            farthestDistance = distance;
            farthest = i;
        }
    }

    if (slot < 0)
        slot = farthest;
    if (slot < 0)
        return;

    const uint16 previousFlags = path->connectionFlags[slot];
    path->index[slot] = static_cast<int16>(pathIndex);
    path->connectionFlags[slot] = type == 1 ? PATHFLAG_JUMP : type == 2 ? PATHFLAG_DOUBLE : 0;

    uint16 linkFlags = 0;
    for (const uint16 flags : path->connectionFlags)
        linkFlags |= flags;

    if (linkFlags & PATHFLAG_JUMP)
    {
        path->flags |= WAYPOINT_JUMP;
        path->radius = 0;
    }
    else if (previousFlags & PATHFLAG_JUMP)
        path->flags &= ~WAYPOINT_JUMP;

    if (linkFlags & PATHFLAG_DOUBLE)
        path->flags |= WAYPOINT_DJUMP;
    else if (previousFlags & PATHFLAG_DOUBLE)
        path->flags &= ~WAYPOINT_DJUMP;
}

// find the farest node to that origin, and return the index to this node
int Waypoint::FindFarest(const Vector& origin, float maxDistance)
{
    float squaredDistance = SquaredF(maxDistance);
    float distance;
    int index = -1, i;
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        distance = (m_paths[i]->origin - origin).GetLengthSquared();
        if (distance > squaredDistance)
        {
            index = i;
            squaredDistance = distance;
        }
    }

    return index;
}

// find the farest node to that origin, and return the index to this node
int Waypoint::FindNearestInCircle(const Vector& origin, float maxDistance)
{
    float distance;
    float maxDist = SquaredF(maxDistance);
    int index = -1, i;
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        distance = (m_paths[i]->origin - origin).GetLengthSquared();
        if (distance < maxDist)
        {
            index = i;
            maxDist = distance;
        }
    }

    return index;
}

void Waypoint::ChangeZBCampPoint(Vector origin)
{
    if (origin == nullvec)
        return;

    int point[2] = { -1, -1 };
    if (!m_zmHmPoints.IsEmpty())
    {
        for (int i = m_zmHmPoints.GetElementNumber(); i >= 0; i--)
        {
            int wpIndex;
            if (m_zmHmPoints.GetAt(i, wpIndex) && IsValidWaypoint(wpIndex))
            {
                if (point[0] == -1)
                    point[0] = wpIndex;
                else if (point[1] == -1 && wpIndex != point[0])
                    point[1] = wpIndex;
            }

            if (point[0] != -1 && point[1] != -1)
                break;
        }
    }

    m_zmHmPoints.Destroy();

    if (point[1] != -1)
        m_zmHmPoints.Push(point[1]);
    if (point[0] != -1)
        m_zmHmPoints.Push(point[0]);

    int newPoint = FindNearest(origin);
    if (newPoint != -1 && newPoint != point[0] && newPoint != point[1])
        m_zmHmPoints.Push(newPoint);
}

bool Waypoint::IsZBCampPoint(const int pointID, const bool checkMesh)
{
    if (g_waypoint->m_zmHmPoints.IsEmpty())
        return false;

    for (int i = 0; i < m_zmHmPoints.GetElementNumber(); i++)
    {
        int wpIndex;
        m_zmHmPoints.GetAt(i, wpIndex);

        if (pointID == wpIndex)
            return true;
    }

    if (checkMesh && !g_waypoint->m_hmMeshPoints.IsEmpty())
    {
        for (int i = 0; i < m_hmMeshPoints.GetElementNumber(); i++)
        {
            int wpIndex;
            if (m_hmMeshPoints.GetAt(i, wpIndex) && pointID == wpIndex)
                return true;
        }
    }

    return false;
}

int Waypoint::FindNearest(Vector origin, float minDistance, int flags, edict_t* entity, int* findWaypointPoint, int mode)
{
    if (findWaypointPoint != nullptr && findWaypointPoint != (int*)-2)
        *findWaypointPoint = -1;
    float squaredMinDistance = SquaredF(minDistance);
    const int checkPoint = 20;
    float wpDistance[checkPoint];
    int wpIndex[checkPoint];

    int i, y, z;
    for (i = 0; i < checkPoint; i++)
    {
        wpIndex[i] = -1;
        wpDistance[i] = FLT_MAX;
    }

    for (i = 0; i < g_numWaypoints; i++)
    {
        if (!IsValidWaypoint(i) || m_paths[i] == nullptr)
            continue;

        if (flags != -1 && !(m_paths[i]->flags & flags))
            continue;

        const float distance = (m_paths[i]->origin - origin).GetLengthSquared();
        if (distance > squaredMinDistance)
            continue;

        const Vector dest = m_paths[i]->origin;
        const float distance2D = (dest - origin).GetLengthSquared2D();
        if (((dest.z > origin.z + 62.0f || dest.z < origin.z - 100.0f) && !(m_paths[i]->flags & WAYPOINT_LADDER)) && distance2D < SquaredF(30.0f))
            continue;

        for (y = 0; y < checkPoint; y++)
        {
            if (distance > wpDistance[y])
                continue;

            for (z = checkPoint - 1; z > y; --z)
            {
                wpIndex[z] = wpIndex[z - 1];
                wpDistance[z] = wpDistance[z - 1];
            }

            wpIndex[y] = i;
            wpDistance[y] = distance;
            break;
        }
    }

    // move target improve
    if (IsValidWaypoint(mode))
    {
        int cdWPIndex[checkPoint];
        float cdWPDistance[checkPoint];
        for (i = 0; i < checkPoint; i++)
        {
            cdWPIndex[i] = -1;
            cdWPDistance[i] = FLT_MAX;
        }

        for (i = 0; i < checkPoint; i++)
        {
            if (!IsValidWaypoint(wpIndex[i]))
                continue;

            const float distance = g_waypoint->GetPathDistance(wpIndex[i], mode);
            for (y = 0; y < checkPoint; y++)
            {
                if (distance > cdWPDistance[y])
                    continue;

                for (z = checkPoint - 1; z > y; --z)
                {
                    cdWPIndex[z] = cdWPIndex[z - 1];
                    cdWPDistance[z] = cdWPDistance[z - 1];
                }

                cdWPIndex[y] = wpIndex[i];
                cdWPDistance[y] = distance;
                break;
            }
        }

        for (i = 0; i < checkPoint; i++)
        {
            wpIndex[i] = cdWPIndex[i];
            wpDistance[i] = cdWPDistance[i];
        }
    }

    int firsIndex = -1;
    if (!FNullEnt(entity))
    {
        for (i = 0; i < checkPoint; i++)
        {
            if (!IsValidWaypoint(wpIndex[i]))
                continue;

            const Path* path = g_waypoint->GetPath(wpIndex[i]);
            if (path == nullptr)
                continue;

            // Use the path variable in the condition     
            if (wpDistance[i] > SquaredF(path->radius) && !Reachable(entity, wpIndex[i]))
                continue;

            if (findWaypointPoint == (int*)-2)
                return wpIndex[i];

            if (firsIndex == -1)
            {
                firsIndex = wpIndex[i];
                continue;
            }

            if (findWaypointPoint && findWaypointPoint != (int*)-2)
                *findWaypointPoint = wpIndex[i];

            return firsIndex;
        }
    }

    if (!IsValidWaypoint(firsIndex))
        firsIndex = wpIndex[0];

    return firsIndex;
}

// returns all waypoints within radius from position
void Waypoint::FindInRadius(Vector origin, float radius, int* holdTab, int* count)
{
    const int maxCount = *count;
    const float rad = SquaredF(radius);
    *count = 0;
    int i;
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        if ((m_paths[i]->origin - origin).GetLengthSquared() < rad)
        {
            *holdTab++ = i;
            *count += 1;

            if (*count >= maxCount)
                break;
        }
    }

    *count -= 1;
}

void Waypoint::FindInRadius(Array <int>& queueID, float radius, Vector origin)
{
    int i;
    const float rad = SquaredF(radius);
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        if ((m_paths[i]->origin - origin).GetLengthSquared() < rad)
            queueID.Push(i);
    }
}

void Waypoint::SgdWp_Set(const char* modset)
{
    if (cstricmp(modset, "on") == 0)
    {
        ServerCommand("mp_roundtime 9");
        ServerCommand("sv_restart 1");
        ServerCommand("mp_timelimit 0");
        ServerCommand("mp_freezetime 0");

        g_waypointOn = true;
        g_autoWaypoint = false;
        g_sgdWaypoint = true;
        g_sautoWaypoint = false;

        if (g_numWaypoints < 1)
            CreateBasic();

        ChartPrint("[SgdWP] Hold 'E' Call [SgdWP] Menu *******");
    }
    else if (cstricmp(modset, "off") == 0)
    {
        g_sautoWaypoint = false;
        g_sgdWaypoint = false;
        g_waypointOn = false;
    }
    else if ((cstricmp(modset, "save") == 0 || cstricmp(modset, "save_non-check") == 0) && g_sgdWaypoint)
    {
        if (cstricmp(modset, "save_non-check") == 0 || g_waypoint->NodesValid())
        {
            Save();
            g_sautoWaypoint = false;
            g_sgdWaypoint = false;
            g_waypointOn = false;

            ChartPrint("[SgdWP] Save your waypoint - Finsh *******");
            ChartPrint("[SgdWP] Please waypoints and restart the map *******");
        }
        else
        {
            g_editNoclip = false;
            ChartPrint("[SgdWP] Cannot Save your waypoint, Your waypoint has the problems!");
        }
    }

    edict_t* spawnEntity = nullptr;
    while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_start")))
    {
        if (g_sgdWaypoint)
            spawnEntity->v.effects &= ~EF_NODRAW;
        else
            spawnEntity->v.effects |= EF_NODRAW;
    }

    while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_player_deathmatch")))
    {
        if (g_sgdWaypoint)
            spawnEntity->v.effects &= ~EF_NODRAW;
        else
            spawnEntity->v.effects |= EF_NODRAW;
    }

    while (!FNullEnt(spawnEntity = FIND_ENTITY_BY_CLASSNAME(spawnEntity, "info_vip_start")))
    {
        if (g_sgdWaypoint)
            spawnEntity->v.effects &= ~EF_NODRAW;
        else
            spawnEntity->v.effects |= EF_NODRAW;
    }
}

void Waypoint::Add(int flags, Vector waypointOrigin)
{
    int index = -1, i;
    float distance;

    Vector forward = nullvec;
    Path* path = nullptr;

    bool placeNew = true;
    Vector newOrigin = waypointOrigin;

    if (waypointOrigin == nullvec)
    {
        if (FNullEnt(g_hostEntity))
            return;
        
        newOrigin = GetEntityOrigin(g_hostEntity);
    }

    switch (flags)
    {
    case 9:
        newOrigin = m_learnPosition;
        break;
    case 10:
        index = FindNearest(GetEntityOrigin(g_hostEntity), 25.0f);
        if (IsValidWaypoint(index))
        {
            if ((m_paths[index]->origin - GetEntityOrigin(g_hostEntity)).GetLengthSquared() <= SquaredF(25.0f))
            {
                placeNew = false;
                path = m_paths[index];
                if (path == nullptr)
                    break;

                int accumFlags = 0;
                for (i = 0; i < Const_MaxPathIndex; i++)
                    accumFlags += path->connectionFlags[i];

                if (accumFlags == 0)
                    path->origin = (path->origin + GetEntityOrigin(g_hostEntity)) * 0.5f;
            }
        }
        break;
    }

    m_lastDeclineWaypoint = index;

    if (placeNew)
    {
        if (g_numWaypoints >= Const_MaxWaypoints)
            return;

        index = g_numWaypoints;

        m_paths[index] = new(std::nothrow) Path;

        path = m_paths[index];
        if (path == nullptr)
            return;

        // increment total number of waypoints
        g_numWaypoints++;

        if (flags == 1)
            path->flags = WAYPOINT_FALLCHECK;
        else
            path->flags = 0;

        // store the origin (location) of this waypoint
        path->origin = newOrigin;
        path->gravity = 0;
        path->mesh = 0;

        for (i = 0; i < Const_MaxPathIndex; i++)
        {
            path->index[i] = -1;
            path->connectionFlags[i] = 0;
        }

        // store the last used waypoint for the auto waypoint code...
        m_lastWaypoint = GetEntityOrigin(g_hostEntity);
    }

    // set the time that this waypoint was originally displayed...
    m_waypointDisplayTime[index] = 0;

    if (flags == 9)
        m_lastJumpWaypoint = index;
    else if (flags == 10)
    {
        AddPath(m_lastJumpWaypoint, index, 1);

        CalculateWayzone(index);
        RefreshNavigation();
        return;
    }

    // disable autocheck if we're analyzing
    if ((m_paths == m_activePaths && !FNullEnt(g_hostEntity) && (g_hostEntity->v.flags & FL_DUCKING)) || g_analyzeputrequirescrouch)
        path->flags |= WAYPOINT_CROUCH;  // set a crouch waypoint

    if (m_paths == m_activePaths && !FNullEnt(g_hostEntity) && g_hostEntity->v.movetype == MOVETYPE_FLY)
        path->flags |= WAYPOINT_LADDER;
    else if (m_isOnLadder)
        path->flags |= WAYPOINT_LADDER;

    switch (flags)
    {
    case 1:
        path->flags |= WAYPOINT_CROSSING;
        path->flags |= WAYPOINT_TERRORIST;
        break;

    case 2:
        path->flags |= WAYPOINT_CROSSING;
        path->flags |= WAYPOINT_COUNTER;
        break;

    case 3:
        path->flags |= WAYPOINT_AVOID;
        break;

    case 4:
        path->flags |= WAYPOINT_RESCUE;
        break;

    case 5:
        path->flags |= WAYPOINT_CAMP;
        break;

    case 6: // use button waypoints
        path->flags |= WAYPOINT_USEBUTTON;
        break;

    case 100:
        path->flags |= WAYPOINT_GOAL;
        break;
    }

    if (flags == 102)
        m_lastFallWaypoint = index;
    else if (flags == 103 && m_lastFallWaypoint != -1)
    {
        AddPath(m_lastFallWaypoint, index);
        m_lastFallWaypoint = -1;
    }

    if (flags == 104)
        path->flags |= WAYPOINT_ZMHMCAMP;
    else if (flags == 105)
        path->flags |= WAYPOINT_HMCAMPMESH;

    // Ladder waypoints need careful connections
    if (path->flags & WAYPOINT_LADDER)
    {
        float minDistance = FLT_MAX;
        int destIndex = -1;

        TraceResult tr{};

        // calculate all the paths to this new waypoint
        for (i = 0; i < g_numWaypoints; i++)
        {
            if (i == index)
                continue; // skip the waypoint that was just added

            if (m_paths[i] == nullptr)
                continue;

             // Other ladder waypoints should connect to this
            if (m_paths[i]->flags & WAYPOINT_LADDER)
            {
                if (cabsf(newOrigin.x - m_paths[i]->origin.x) >= 64.0f ||
                    cabsf(newOrigin.y - m_paths[i]->origin.y) >= 64.0f ||
                    cabsf(newOrigin.z - m_paths[i]->origin.z) >= g_autoPathDistance)
                    continue;

                // check if the waypoint is reachable from the new one
                TraceLine(newOrigin, m_paths[i]->origin, true, g_hostEntity, &tr);

                if (tr.flFraction == 1.0f)
                {
                    AddPath(index, i);
                    AddPath(i, index);
                }
            }
            else
            {
                distance = (m_paths[i]->origin - newOrigin).GetLengthSquared2D();

                if (distance < minDistance)
                {
                    destIndex = i;
                    minDistance = distance;
                }

            }
        }

        if (IsValidWaypoint(destIndex))
        {
            if (IsNodeReachable(newOrigin, m_paths[destIndex]->origin))
                AddPath(index, destIndex);

            if (IsNodeReachable(m_paths[destIndex]->origin, newOrigin))
                AddPath(destIndex, index);
        }
    }
    else if (m_paths == m_analysisPaths)
    {
        // Limit the number of neighbors that require engine traces for one probe.
        constexpr int neighborLimit = Const_MaxPathIndex * 2;
        int neighbors[neighborLimit];
        float distances[neighborLimit];
        int count = 0;
        const float range = AnalysisSpacing() * 2.0f;
        const float maxDistance = SquaredF(range);
        for (i = 0; i < g_numWaypoints; ++i)
        {
            if (i == index || m_paths[i] == nullptr)
                continue;

            const float candidateDistance = (m_paths[i]->origin - newOrigin).GetLengthSquared();
            if (candidateDistance >= maxDistance ||
                (count == neighborLimit && candidateDistance >= distances[count - 1]))
                continue;

            int slot = cmin(count, neighborLimit - 1);
            while (slot > 0 && candidateDistance < distances[slot - 1])
            {
                distances[slot] = distances[slot - 1];
                neighbors[slot] = neighbors[slot - 1];
                --slot;
            }
            distances[slot] = candidateDistance;
            neighbors[slot] = i;
            count = cmin(count + 1, neighborLimit);
        }

        const bool allowDrops = !ebot_analyze_disable_fall_connections.GetBool();
        for (int slot = 0; slot < count; ++slot)
        {
            const int otherIndex = neighbors[slot];
            const Path& other = *m_paths[otherIndex];
            const bool walkOut = IsNodeReachable(newOrigin, other.origin);
            const bool walkIn = IsNodeReachable(other.origin, newOrigin);
            if ((other.flags & WAYPOINT_LADDER) &&
                (walkOut || IsNodeReachableWithJump(newOrigin, other.origin, 0)))
            {
                AddPath(index, otherIndex);
                AddPath(otherIndex, index);
                continue;
            }

            if (walkOut && (walkIn || (allowDrops && newOrigin.z > other.origin.z)))
                AddPath(index, otherIndex);
            else if (!walkOut && IsNodeReachableWithJump(newOrigin, other.origin, other.flags))
                AddPath(index, otherIndex, 1);

            if (walkIn && (walkOut || (allowDrops && other.origin.z > newOrigin.z)))
                AddPath(otherIndex, index);
            else if (!walkIn && IsNodeReachableWithJump(other.origin, newOrigin, path->flags))
                AddPath(otherIndex, index, 1);
        }
    }
    else
    {
        for (int other = 0; other < g_numWaypoints; ++other)
        {
            if (other == index || m_paths[other] == nullptr)
                continue;

            if (IsNodeReachable(newOrigin, m_paths[other]->origin))
                AddPath(index, other);

            if (IsNodeReachable(m_paths[other]->origin, newOrigin))
                AddPath(other, index);
        }
    }

    CalculateWayzone(index); // calculate the wayzone of this waypoint
    if (m_paths == m_activePaths)
        PlaySound(g_hostEntity, "weapons/xbow_hit1.wav");
    RefreshNavigation();
}

void Waypoint::Delete(void)
{
    if (!FNullEnt(g_hostEntity))
        DeleteByIndex(FindNearest(GetEntityOrigin(g_hostEntity), 75.0f));
}

void Waypoint::DeleteByIndex(const int index)
{
    if (index < 0 || g_numWaypoints > Const_MaxWaypoints || !IsValidWaypoint(index))
        return;

    for (int i = 0; i < g_numWaypoints; ++i)
    {
        Path* path = m_paths[i];
        if (path == nullptr)
            continue;

        for (int j = 0; j < Const_MaxPathIndex; ++j)
        {
            if (path->index[j] == index)
            {
                path->index[j] = -1;
                path->connectionFlags[j] = 0;
            }
            else if (path->index[j] > index)
                --path->index[j];
        }
    }

    delete m_paths[index];
    for (int i = index; i < g_numWaypoints - 1; ++i)
    {
        m_paths[i] = m_paths[i + 1];
        m_waypointDisplayTime[i] = m_waypointDisplayTime[i + 1];
    }

    --g_numWaypoints;
    m_paths[g_numWaypoints] = nullptr;
    m_waypointDisplayTime[g_numWaypoints] = 0;
    m_cacheWaypointIndex = m_findWPIndex = m_facingAtIndex = m_lastJumpWaypoint = m_lastFallWaypoint = -1;
    RefreshNavigation();
    PlaySound(g_hostEntity, "weapons/mine_activate.wav");
}

void Waypoint::DeleteFlags(void)
{
    const int index = FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
    if (!IsValidWaypoint(index))
        return;
    
    if (m_paths[index] == nullptr)
        return;

    m_paths[index]->flags = 0;
    RefreshNavigation();
    PlaySound(g_hostEntity, "common/wpn_hudon.wav");
}

// this function allow manually changing flags
void Waypoint::ToggleFlags(const int toggleFlag)
{
    const int index = FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
    if (!IsValidWaypoint(index))
        return;

    if (m_paths[index] == nullptr)
        return;

    if (m_paths[index]->flags & toggleFlag)
        m_paths[index]->flags &= ~toggleFlag;
    else if (!(m_paths[index]->flags & toggleFlag))
    {
        if (toggleFlag == WAYPOINT_SNIPER && !(m_paths[index]->flags & WAYPOINT_CAMP))
        {
            AddLogEntry(LOG_ERROR, "Cannot assign sniper flag to waypoint #%d. This is not camp waypoint", index);
            return;
        }

        m_paths[index]->flags |= toggleFlag;
    }

    RefreshNavigation();
    // play "done" sound...
    PlaySound(g_hostEntity, "common/wpn_hudon.wav");
}

// this function allow manually setting the zone radius
void Waypoint::SetRadius(const int radius)
{
    if (radius < 0 || radius > 255)
        return;

    const int index = FindNearestInCircle(GetEntityOrigin(g_hostEntity), 75.0f);
    if (!IsValidWaypoint(index))
        return;

    if (m_paths[index] == nullptr)
        return;

    if (g_sautoWaypoint)
    {
        m_sautoRadius = radius;
        ChartPrint("[SgdWP Auto] Waypoint Radius is: %d ", m_sautoRadius);
    }

    if (g_sautoWaypoint && m_paths[index]->radius > 0)
        return;

    m_paths[index]->radius = static_cast<uint8_t>(radius);
    RefreshNavigation();
    PlaySound(g_hostEntity, "common/wpn_hudon.wav");
}

// this function checks if waypoint A has a connection to waypoint B
bool Waypoint::IsConnected(const int pointA, const int16 pointB)
{
    if (!IsValidWaypoint(pointA) || !IsValidWaypoint(pointB))
        return false;

    if (m_paths[pointA] == nullptr)
        return false;

    for (const auto& connection : m_paths[pointA]->index)
    {
        if (connection == pointB)
            return true;
    }

    return false;
}

// this function finds waypoint the user is pointing at
int Waypoint::GetFacingIndex(void)
{
    if (FNullEnt(g_hostEntity))
        return -1;

    int pointedIndex = -1;
    float range = 5.32f;
    const int nearestWaypoint = FindNearest(g_hostEntity->v.origin, 54.0f);

    // check bounds from eyes of editor
    const Vector eyePosition = g_hostEntity->v.origin + g_hostEntity->v.view_ofs;

    int i;
    for (i = 0; i < g_numWaypoints; i++)
    {
        const Path* path = m_paths[i];
        if (path == nullptr)
            continue;

        // skip nearest waypoint to editor, since this used mostly for adding / removing paths
        if (nearestWaypoint == i)
            continue;

        const Vector to = path->origin - g_hostEntity->v.origin;
        Vector angles = (to.ToAngles() - g_hostEntity->v.v_angle);
        angles.ClampAngles();

        // skip the waypoints that are too far away from us, and we're not looking at them directly
        if (to.GetLengthSquared() > SquaredF(500.0f) || cabsf(angles.y) > range)
            continue;

        // check if visible, (we're not using visiblity tables here, as they not valid at time of waypoint editing)
        TraceResult tr{};
        TraceLine(eyePosition, path->origin, false, false, g_hostEntity, &tr);

        if (tr.flFraction != 1.0f)
            continue;

        const float bestAngle = angles.y;

        angles = -g_hostEntity->v.v_angle;
        angles.x = -angles.x;
        angles += ((path->origin - Vector(0.0f, 0.0f, (path->flags & WAYPOINT_CROUCH) ? 17.0f : 34.0f)) - eyePosition).ToAngles();
        angles.ClampAngles();

        if (angles.x > 0.0f)
            continue;

        pointedIndex = i;
        range = bestAngle;
    }

    return pointedIndex;
}

// this function allow player to manually create a path from one waypoint to another
void Waypoint::CreatePath(char dir)
{
    const int nodeFrom = FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
    if (nodeFrom == -1)
    {
        CenterPrint("Unable to find nearest waypoint in 75 units");
        return;
    }

   int nodeTo = m_facingAtIndex;
    if (!IsValidWaypoint(nodeTo))
    {
        if (IsValidWaypoint(m_cacheWaypointIndex))
            nodeTo = m_cacheWaypointIndex;
        else
        {
            CenterPrint("Unable to find destination waypoint");
            return;
        }
    }

    if (nodeTo == nodeFrom)
    {
        CenterPrint("Unable to connect waypoint with itself");
        return;
    }

    if (dir == PATHCON_OUTGOING)
        AddPath(nodeFrom, nodeTo);
    else if (dir == PATHCON_INCOMING)
        AddPath(nodeTo, nodeFrom);
    else if (dir == PATHCON_JUMPING)
        AddPath(nodeFrom, nodeTo, 1);
    else if (dir == PATHCON_BOOSTING)
        AddPath(nodeFrom, nodeTo, 2);
    else if (dir == PATHCON_VISIBLE)
        AddPath(nodeFrom, nodeTo, 3);
    else
    {
        AddPath(nodeFrom, nodeTo);
        AddPath(nodeTo, nodeFrom);
    }

    PlaySound(g_hostEntity, "common/wpn_hudon.wav");
    RefreshNavigation();
}

void Waypoint::TeleportWaypoint(void)
{
    m_facingAtIndex = GetFacingIndex();
    if (!IsValidWaypoint(m_facingAtIndex))
        return;

    if (m_paths[m_facingAtIndex] == nullptr)
        return;

    (*g_engfuncs.pfnSetOrigin) (g_hostEntity, m_paths[m_facingAtIndex]->origin);
}

// this function allow player to manually remove a path from one waypoint to another
void Waypoint::DeletePath(void)
{
    int nodeFrom = FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
    int index = 0;

    if (!IsValidWaypoint(nodeFrom))
    {
        CenterPrint("Unable to find nearest waypoint in 75 units");
        return;
    }

    int nodeTo = m_facingAtIndex;
    if (!IsValidWaypoint(nodeTo))
    {
        if (IsValidWaypoint(m_cacheWaypointIndex))
            nodeTo = m_cacheWaypointIndex;
        else
        {
            CenterPrint("Unable to find destination waypoint");
            return;
        }
    }

    for (index = 0; index < Const_MaxPathIndex; index++)
    {
        if (m_paths[nodeFrom] == nullptr)
            continue;

        if (m_paths[nodeFrom]->index[index] == nodeTo)
        {
            m_paths[nodeFrom]->index[index] = -1; // unassign this path
            m_paths[nodeFrom]->connectionFlags[index] = 0;

            RefreshNavigation();
            PlaySound(g_hostEntity, "weapons/mine_activate.wav");
            return;
        }
    }

    // not found this way ? check for incoming connections then
    index = nodeFrom;
    nodeFrom = nodeTo;
    nodeTo = index;

    for (index = 0; index < Const_MaxPathIndex; index++)
    {
        if (m_paths[nodeFrom] == nullptr)
            continue;

        if (m_paths[nodeFrom]->index[index] == nodeTo)
        {
            m_paths[nodeFrom]->index[index] = -1; // unassign this path
            m_paths[nodeFrom]->connectionFlags[index] = 0;

            RefreshNavigation();
            PlaySound(g_hostEntity, "weapons/mine_activate.wav");
            return;
        }
    }

    CenterPrint("There is already no path on this waypoint");
}

void Waypoint::CacheWaypoint(void)
{
    const int node = FindNearest(GetEntityOrigin(g_hostEntity), 75.0f);
    if (!IsValidWaypoint(node))
    {
        m_cacheWaypointIndex = -1;
        CenterPrint("Cached waypoint cleared (nearby point not found in 75 units range)");
        return;
    }

    m_cacheWaypointIndex = node;
    CenterPrint("Waypoint #%d has been put into memory", m_cacheWaypointIndex);
}

// calculate "wayzones" for the nearest waypoint to pentedict (meaning a dynamic distance area to vary waypoint origin)
void Waypoint::CalculateWayzone(const int index)
{
    if (!IsValidWaypoint(index))
        return;

    Path* path = m_paths[index];
    if (path == nullptr)
        return;

    if ((path->flags & (WAYPOINT_LADDER | WAYPOINT_GOAL | WAYPOINT_CAMP | WAYPOINT_RESCUE | WAYPOINT_CROUCH)) || m_learnJumpWaypoint)
    {
        path->radius = 0;
        return;
    }

    for (const auto& link : path->index)
    {
        if (!IsValidWaypoint(link))
            continue;

        Path* pointer = m_paths[link];
        if (pointer == nullptr)
            continue;

        if (pointer->flags & (WAYPOINT_LADDER | WAYPOINT_JUMP))
        {
            path->radius = 0;
            return;
        }
    }

    TraceResult tr{};
    Vector start, direction;
    bool wayBlocked = false;
    int finalRadius = 0;

    uint8_t scanDistance;
    uint16_t circleRadius;
    for (scanDistance = 32; scanDistance < 128; scanDistance += 16)
    {
        const float scan = static_cast<float>(scanDistance);
        start = path->origin;

        MakeVectors(nullvec);
        direction = g_pGlobals->v_forward * scan;
        direction = direction.ToAngles();

        finalRadius = scan;

        for (circleRadius = 0; circleRadius < 360; circleRadius += 20)
        {
            MakeVectors(direction);
            Vector radiusStart = start + g_pGlobals->v_forward * scan;
            Vector radiusEnd = start + g_pGlobals->v_forward * scan;

            TraceHull(radiusStart, radiusEnd, true, head_hull, g_hostEntity, &tr);
            if (tr.flFraction < 1.0f)
            {
                TraceLine(radiusStart, radiusEnd, true, false, g_hostEntity, &tr);
                if (!FNullEnt(tr.pHit) && (FClassnameIs(tr.pHit, "func_door") || FClassnameIs(tr.pHit, "func_door_rotating")))
                {
                    finalRadius = 0;
                    wayBlocked = true;
                    break;
                }

                wayBlocked = true;
                finalRadius -= 16;
                break;
            }

            Vector dropStart = start + g_pGlobals->v_forward * scan;
            Vector dropEnd = dropStart - Vector(0.0f, 0.0f, scan + 60.0f);

            TraceHull(dropStart, dropEnd, true, head_hull, g_hostEntity, &tr);
            if (tr.flFraction >= 1.0f)
            {
                wayBlocked = true;
                finalRadius -= 16;
                break;
            }

            dropStart = start - g_pGlobals->v_forward * scan;
            dropEnd = dropStart - Vector(0.0f, 0.0f, scan + 60.0f);

            TraceHull(dropStart, dropEnd, true, head_hull, g_hostEntity, &tr);
            if (tr.flFraction >= 1.0f)
            {
                wayBlocked = true;
                finalRadius -= 16;
                break;
            }

            radiusEnd.z += 34.0f;
            TraceHull(radiusStart, radiusEnd, true, head_hull, g_hostEntity, &tr);
            if (tr.flFraction < 1.0f)
            {
                wayBlocked = true;
                finalRadius -= 16;
                break;
            }

            direction.y = AngleNormalize(direction.y + static_cast<float>(circleRadius));
        }

        if (wayBlocked)
            break;
    }

    finalRadius -= 16;
    path->radius = static_cast<uint8_t>(cclamp(finalRadius, 0, 255));
}

Vector Waypoint::GetBottomOrigin(const Path* waypoint)
{
    Vector waypointOrigin = waypoint->origin;
    if (waypoint->flags & WAYPOINT_CROUCH)
        waypointOrigin.z -= 18.0f;
    else
        waypointOrigin.z -= 36.0f;

    return waypointOrigin;
}

void Waypoint::InitTypes()
{
    m_terrorPoints.Destroy();
    m_ctPoints.Destroy();
    m_goalPoints.Destroy();
    m_campPoints.Destroy();
    m_rescuePoints.Destroy();
    m_sniperPoints.Destroy();
    m_visitedGoals.Destroy();
    m_zmHmPoints.Destroy();
    m_hmMeshPoints.Destroy();
    m_otherPoints.Destroy();

    for (int i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i]->flags & WAYPOINT_GOAL)
            m_goalPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_CAMP)
            m_campPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_SNIPER)
            m_sniperPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_RESCUE)
            m_rescuePoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_ZMHMCAMP)
            m_zmHmPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_HMCAMPMESH)
            m_hmMeshPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_TERRORIST)
            m_terrorPoints.Push(i);
        else if (m_paths[i]->flags & WAYPOINT_COUNTER)
            m_ctPoints.Push(i);
        else if (m_paths[i]->flags == 0)
            m_otherPoints.Push(i);
    }
}

static bool IsWaypointFilenameComponent(const char* name)
{
    if (IsNullString(name) || name[0] == '.' || name[0] == ' ')
        return false;

    const size_t length = cstrlen(name);
    if (name[length - 1] == '.' || name[length - 1] == ' ')
        return false;

    for (const char* next = name; *next != '\0'; ++next)
    {
        const auto byte = static_cast<unsigned char>(*next);
        if (byte < 32 || byte == 127 || std::strchr("/\\:*?\"<>|", *next) != nullptr)
            return false;
    }
    return true;
}

static String WaypointFilePath(const char* extension, bool forWriting = false)
{
    const char* mod = GetModName();
    const char* map = GetMapName();
    if (!IsWaypointFilenameComponent(mod) || !IsWaypointFilenameComponent(map))
        return "";

    char directory[512];
    const int directoryLength = snprintf(directory, sizeof(directory), "%s/addons/ebot/waypoints", mod);
    if (directoryLength < 0 || static_cast<size_t>(directoryLength) >= sizeof(directory))
        return "";

    char path[1024];
    const int length = snprintf(path, sizeof(path), "%s/%s.%s", directory, map, extension);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(path))
        return "";

    if (forWriting)
        CreatePath(directory);
    return path;
}

static bool DownloadWaypoint(const char* destination)
{
    char url[512];
    const int length = snprintf(url, sizeof(url), "%s/%s.ewp",
        ebot_download_waypoints_from.GetString(), GetMapName());
    if (length < 0 || static_cast<size_t>(length) >= sizeof(url))
    {
        ServerPrint("Waypoint download URL is too long");
        return false;
    }

#ifdef PLATFORM_WIN32
    const HMODULE library = LoadLibrary("urlmon.dll");
    if (library == nullptr)
    {
        ServerPrint("Waypoint downloads require urlmon.dll");
        return false;
    }

    typedef HRESULT(WINAPI* DownloadFile)(LPUNKNOWN, LPCSTR, LPCSTR, DWORD, LPBINDSTATUSCALLBACK);
    const auto download = reinterpret_cast<DownloadFile>(GetProcAddress(library, "URLDownloadToFileA"));
    const bool success = download != nullptr && SUCCEEDED(download(nullptr, url, destination, 0, nullptr));
    FreeLibrary(library);
    return success;
#else
    char program[] = "wget";
    char output[] = "-O";
    char retries[] = "--tries=1";
    char timeout[] = "--timeout=5";
    char endOptions[] = "--";
    char* arguments[] = {program, retries, timeout, output, const_cast<char*>(destination), endOptions, url, nullptr};
    pid_t child;
    const int error = posix_spawnp(&child, program, nullptr, nullptr, arguments, environ);
    if (error != 0)
    {
        ServerPrint("Could not start wget for waypoint download (error %d)", error);
        return false;
    }

    timespec start{};
    const bool timed = clock_gettime(CLOCK_MONOTONIC, &start) == 0;
    int status{};
    for (;;)
    {
        const pid_t result = waitpid(child, &status, timed ? WNOHANG : 0);
        if (result == child)
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR)
            return false;
        if (!timed)
            continue;
        timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) != 0 ||
            (now.tv_sec - start.tv_sec > 5) ||
            (now.tv_sec - start.tv_sec == 5 && now.tv_nsec >= start.tv_nsec))
        {
            kill(child, SIGKILL);
            while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
            ServerPrint("Waypoint download exceeded its 5-second limit");
            return false;
        }
        usleep(25000);
    }
#endif
}

static bool ReadLegacyWaypoint(File& file, int version, Path& path)
{
    if (version == 125)
    {
        PathOLD2 old{};
        if (file.Read(&old, sizeof(old)) != 1)
            return false;

        path.origin = old.origin;
        path.flags = static_cast<uint32>(cmax(0, old.flags));
        path.radius = static_cast<uint8_t>(cclamp(old.radius, 0, 255));
        path.mesh = static_cast<uint8_t>(cclamp(old.mesh, 0, 255));
        path.gravity = old.gravity;
        cmemcpy(path.index, old.index, sizeof(path.index));
        cmemcpy(path.connectionFlags, old.connectionFlags, sizeof(path.connectionFlags));
        return true;
    }

    PathOLD old{};
    if (file.Read(&old, sizeof(old)) != 1 ||
        !std::isfinite(old.radius) || !std::isfinite(old.campStartX))
        return false;

    path.origin = old.origin;
    path.flags = static_cast<uint32>(cmax(0, old.flags));
    path.radius = static_cast<uint8_t>(cclampf(old.radius, 0.0f, 255.0f));
    path.mesh = static_cast<uint8_t>(cclampf(old.campStartX, 0.0f, 255.0f));
    path.gravity = old.campStartY;
    cmemcpy(path.index, old.index, sizeof(path.index));
    cmemcpy(path.connectionFlags, old.connectionFlags, sizeof(path.connectionFlags));
    return true;
}

static const char* ValidateWaypoint(const Path& path, int index, int count)
{
    if (!std::isfinite(path.origin.x) || !std::isfinite(path.origin.y) ||
        !std::isfinite(path.origin.z) || !std::isfinite(path.gravity))
        return "non-finite waypoint coordinates or gravity";

    for (const int destination : path.index)
    {
        if (destination < -1 || destination >= count || destination == index)
            return "invalid waypoint connection";
    }
    return nullptr;
}

// Version 127 uses the same waypoint records in an LZSS stream.
static bool ReadCompressedWaypoints(File& file, Path* paths, int count)
{
    static_assert(sizeof(Path) == 56, "Version 127 waypoint records must be 56 bytes");
    constexpr int windowSize = 4096;
    constexpr int windowMask = windowSize - 1;
    constexpr int initialPosition = windowSize - 18;
    uint8_t window[windowSize]{};
    bool initialized[windowSize]{};
    for (int i = 0; i < initialPosition; ++i)
    {
        window[i] = ' ';
        initialized[i] = true;
    }

    auto* output = reinterpret_cast<uint8_t*>(paths);
    const int outputSize = count * sizeof(Path);
    int written = 0;
    int next = initialPosition;
    const auto append = [&](uint8_t byte)
    {
        output[written++] = byte;
        window[next] = byte;
        initialized[next] = true;
        next = (next + 1) & windowMask;
    };

    while (written < outputSize)
    {
        const int control = file.GetCharacter();
        if (control == EOF)
            return false;

        for (int bit = 0; bit < 8 && written < outputSize; ++bit)
        {
            const int low = file.GetCharacter();
            if (low == EOF)
                return false;

            if (control & (1 << bit))
            {
                append(static_cast<uint8_t>(low));
                continue;
            }

            const int packed = file.GetCharacter();
            if (packed == EOF)
                return false;

            const int length = (packed & 0x0f) + 3;
            if (length > outputSize - written)
                return false;

            int source = low | ((packed & 0xf0) << 4);
            for (int i = 0; i < length; ++i)
            {
                if (!initialized[source])
                    return false;
                append(window[source]);
                source = (source + 1) & windowMask;
            }
        }
    }

    return file.GetCharacter() == EOF;
}

static const char* ReadWaypointGraph(File& file, WaypointHeader& header, std::unique_ptr<Path>* nodes,
    bool* headerRead = nullptr)
{
    if (file.Read(&header, sizeof(header)) != 1)
        return "incomplete header";
    if (headerRead != nullptr)
        *headerRead = true;

    constexpr int compressedVersion = 127;
    constexpr char compressedSignature[] = "EBOTWP!";
    const bool ebotSignature = cstrncmp(header.header, FH_WAYPOINT_NEW, sizeof(FH_WAYPOINT_NEW)) == 0;
    const bool compressed = header.fileVersion == compressedVersion &&
        (ebotSignature || cstrncmp(header.header, compressedSignature, sizeof(compressedSignature)) == 0);

    int recordSize = sizeof(Path);
    if (ebotSignature && header.fileVersion == 125)
        recordSize = sizeof(PathOLD2);
    else if (cstrncmp(header.header, FH_WAYPOINT, sizeof(FH_WAYPOINT)) == 0 && header.fileVersion == 7)
        recordSize = sizeof(PathOLD);
    else if (!compressed && !(ebotSignature && header.fileVersion == FV_WAYPOINT))
        return ebotSignature ? "unsupported eBot waypoint format" : "unrecognized waypoint format";

    if (header.pointNumber <= 0 || header.pointNumber > Const_MaxWaypoints)
        return "invalid waypoint count";

    const int expectedSize = sizeof(header) + header.pointNumber * recordSize;
    if (!compressed && file.GetSize() != expectedSize)
        return "file size does not match waypoint count and format";

    std::unique_ptr<Path[]> decoded;
    if (compressed)
    {
        decoded.reset(new(std::nothrow) Path[header.pointNumber]{});
        if (!decoded)
            return "could not allocate compressed waypoints";
        if (!ReadCompressedWaypoints(file, decoded.get(), header.pointNumber))
            return "invalid compressed waypoint data or node count";
    }

    for (int i = 0; i < header.pointNumber; ++i)
    {
        nodes[i].reset(new(std::nothrow) Path{});
        if (!nodes[i])
            return "could not allocate waypoint";

        Path& path = *nodes[i];
        if (compressed)
            path = decoded[i];
        else if (header.fileVersion == FV_WAYPOINT ? file.Read(&path, recordSize) != 1 :
            !ReadLegacyWaypoint(file, header.fileVersion, path))
            return "could not read waypoint record";

        const char* error = ValidateWaypoint(path, i, header.pointNumber);
        if (error != nullptr)
            return error;
    }

    return nullptr;
}

bool Waypoint::Load(void)
{
    const String fileName = CheckSubfolderFile();
    m_loadStatus = LoadStatus{};
    m_loadStatus.attempted = true;
    m_loadStatus.resolvedPath = fileName;
    m_loadStatus.downloadEnabled = ebot_download_waypoints.GetBool();
    m_loadStatus.autoAnalyzeEnabled = ebot_analyze_auto_start.GetBool();

    if (fileName.IsEmpty())
    {
        m_loadStatus.result = "rejected";
        m_loadStatus.reason = "could not resolve a safe waypoint path";
        AddLogEntry(LOG_ERROR, "%s", m_loadStatus.reason);
        return false;
    }

    File file(fileName, "rb");
    m_loadStatus.localOpened = file.IsValid();
    if (m_loadStatus.localOpened)
        m_loadStatus.openedPath = fileName;

    String temporaryPath;
    bool downloaded = false;
    if (!file.IsValid() && m_loadStatus.downloadEnabled)
    {
        temporaryPath = WaypointFilePath("ewp.download", true);
        downloaded = !temporaryPath.IsEmpty() && DownloadWaypoint(temporaryPath.GetBuffer()) && file.Open(temporaryPath, "rb");
        if (downloaded)
        {
            m_loadStatus.openedPath = temporaryPath;
            m_loadStatus.downloadResult = "received";
        }
        else
        {
            m_loadStatus.downloadResult = "failed";
            if (!temporaryPath.IsEmpty())
                remove(temporaryPath.GetBuffer());
            AddLogEntry(LOG_ERROR, "Waypoint download failed for %.128s", GetMapName());
        }
    }

    if (!file.IsValid())
    {
        m_loadStatus.result = "no file loaded";
        if (m_loadStatus.autoAnalyzeEnabled && g_numWaypoints == 0 && StartAnalysis(true))
            m_loadStatus.result = "no file loaded, analysis started";

        if (!g_analyzewaypoints)
        {
            snprintf(m_infoBuffer, sizeof(m_infoBuffer), "No waypoint file for %.128s", GetMapName());
            AddLogEntry(LOG_ERROR, "%s", m_infoBuffer);
        }
        return false;
    }

    WaypointHeader& header = m_loadStatus.header;
    std::unique_ptr<Path> nodes[Const_MaxWaypoints];
    const char* error = ReadWaypointGraph(file, header, nodes, &m_loadStatus.headerRead);
    file.Close();
    if (error != nullptr)
    {
        m_loadStatus.result = "rejected";
        m_loadStatus.reason = error;
        if (downloaded)
            remove(temporaryPath.GetBuffer());
        snprintf(m_infoBuffer, sizeof(m_infoBuffer), "Rejected waypoints for %.128s (format %d): %s",
            GetMapName(), static_cast<int>(header.fileVersion), error);
        AddLogEntry(LOG_ERROR, "%s", m_infoBuffer);
        return false;
    }

    if (downloaded && rename(temporaryPath.GetBuffer(), fileName.GetBuffer()) != 0)
    {
        m_loadStatus.result = "download could not be installed";
        remove(temporaryPath.GetBuffer());
        AddLogEntry(LOG_ERROR, "Could not install downloaded waypoints for %.128s", GetMapName());
        return false;
    }

    ClearGraph();
    g_numWaypoints = header.pointNumber;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        m_paths[i] = nodes[i].release();
        m_waypointDisplayTime[i] = 0.0f;
    }

    snprintf(m_infoBuffer, sizeof(m_infoBuffer), "Using waypoint file by %.32s", header.author);
    m_loadStatus.loadedNodes = g_numWaypoints;
    m_loadStatus.result = "loaded";
    if (downloaded)
        m_loadStatus.downloadResult = "installed";
    m_activeGraphSource = downloaded ? "download" : "local file";
    InitTypes();
    g_botManager->InvalidateWaypointRoutes();
    m_pathDisplayTime = 0.0f;
    m_arrowDisplayTime = 0.0f;
    return true;
}

static void PrintWaypointLine(edict_t* recipient, const char* format, ...)
{
    char line[768];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (FNullEnt(recipient) || recipient == g_hostEntity)
        ServerPrintNoTag("%s", line);
    else
        ClientPrint(recipient, print_console, "%s", line);
}

void Waypoint::PrintStatus(edict_t* recipient) const
{
    PrintWaypointLine(recipient, "Waypoint status for %s", GetMapName());
    PrintWaypointLine(recipient, "Active graph: %s, %d nodes", m_activeGraphSource, g_numWaypoints);
    if (CanUseWaypointFreeNavigation())
        PrintWaypointLine(recipient, "Waypoint-free Zombie Mod: %s, peak local trace budget used: %d",
            g_numWaypoints <= 0 ? "active" : "available", GetLocalNavigationTracePeak());
    if (g_analyzewaypoints)
        PrintWaypointLine(recipient, "Analyzer: %s (%d draft nodes)", m_analysisResult, m_analysisCount);
    else
        PrintWaypointLine(recipient, "Analyzer: %s", m_analysisResult);

    if (!m_loadStatus.attempted)
    {
        PrintWaypointLine(recipient, "No waypoint file load has run for this map");
        return;
    }

    PrintWaypointLine(recipient, "Resolved path: %s", m_loadStatus.resolvedPath.GetBuffer());
    if (!m_loadStatus.openedPath.IsEmpty())
        PrintWaypointLine(recipient, "Opened path: %s", m_loadStatus.openedPath.GetBuffer());
    PrintWaypointLine(recipient, "At load: ebot_download_waypoints %d, ebot_analyze_auto_start %d",
        static_cast<int>(m_loadStatus.downloadEnabled), static_cast<int>(m_loadStatus.autoAnalyzeEnabled));
    PrintWaypointLine(recipient, "Local file: %s, download: %s",
        m_loadStatus.localOpened ? "opened" : "unavailable",
        m_loadStatus.downloadEnabled ? m_loadStatus.downloadResult : "disabled");
    if (m_loadStatus.headerRead)
        PrintWaypointLine(recipient, "File format: %d, declared nodes: %d",
            static_cast<int>(m_loadStatus.header.fileVersion), static_cast<int>(m_loadStatus.header.pointNumber));
    else
        PrintWaypointLine(recipient, "File format and declared node count: unavailable");
    PrintWaypointLine(recipient, "Last load: %s, loaded nodes: %d", m_loadStatus.result, m_loadStatus.loadedNodes);
    if (m_loadStatus.reason != nullptr)
        PrintWaypointLine(recipient, "Reason: %s", m_loadStatus.reason);
}

static constexpr struct
{
    const char* name;
    uint32 bit;
} waypointFlags[] = {
    {"lift", WAYPOINT_LIFT},
    {"crouch", WAYPOINT_CROUCH},
    {"crossing", WAYPOINT_CROSSING},
    {"goal", WAYPOINT_GOAL},
    {"ladder", WAYPOINT_LADDER},
    {"rescue", WAYPOINT_RESCUE},
    {"camp", WAYPOINT_CAMP},
    {"djump", WAYPOINT_DJUMP},
    {"zmhmcamp", WAYPOINT_ZMHMCAMP},
    {"avoid", WAYPOINT_AVOID},
    {"usebutton", WAYPOINT_USEBUTTON},
    {"hmcampmesh", WAYPOINT_HMCAMPMESH},
    {"zombieonly", WAYPOINT_ZOMBIEONLY},
    {"humanonly", WAYPOINT_HUMANONLY},
    {"zombiepush", WAYPOINT_ZOMBIEPUSH},
    {"fallrisk", WAYPOINT_FALLRISK},
    {"specificgravity", WAYPOINT_SPECIFICGRAVITY},
    {"onlyone", WAYPOINT_ONLYONE},
    {"waituntil", WAYPOINT_WAITUNTIL},
    {"fallcheck", WAYPOINT_FALLCHECK},
    {"jump", WAYPOINT_JUMP},
    {"sniper", WAYPOINT_SNIPER},
    {"terrorist", WAYPOINT_TERRORIST},
    {"counter", WAYPOINT_COUNTER}
};

void Waypoint::PrintFlagCounts(edict_t* recipient) const
{
    int counts[ARRAYSIZE_HLSDK(waypointFlags)]{};
    int unflagged = 0;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        const uint32 flags = m_activePaths[i]->flags;
        if (flags == 0)
            ++unflagged;
        for (size_t flag = 0; flag < ARRAYSIZE_HLSDK(waypointFlags); ++flag)
        {
            if (flags & waypointFlags[flag].bit)
                ++counts[flag];
        }
    }

    PrintWaypointLine(recipient, "Active graph: %d waypoints, %d unflagged", g_numWaypoints, unflagged);
    for (size_t flag = 0; flag < ARRAYSIZE_HLSDK(waypointFlags); ++flag)
        PrintWaypointLine(recipient, "%s: %d", waypointFlags[flag].name, counts[flag]);
}

void Waypoint::PrintFlagSearch(edict_t* recipient, const char* flagName, const char* pageText) const
{
    if (IsNullString(flagName))
    {
        PrintWaypointLine(recipient, "Usage: ebot wp search <flag|unflagged> [page]. See ebot wp counts for flag names.");
        return;
    }

    uint32 mask = 0;
    const char* matchedName = nullptr;
    if (cstricmp(flagName, "unflagged") == 0)
        matchedName = "unflagged";
    else
    {
        for (const auto& flag : waypointFlags)
        {
            if (cstricmp(flagName, flag.name) == 0)
            {
                mask = flag.bit;
                matchedName = flag.name;
                break;
            }
        }
    }

    if (matchedName == nullptr)
    {
        PrintWaypointLine(recipient, "Unknown waypoint flag. See ebot wp counts for flag names.");
        return;
    }

    constexpr int pageSize = 8;
    const auto matchesFlag = [mask](uint32 flags) { return mask == 0 ? flags == 0 : (flags & mask) != 0; };
    int matches = 0;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        if (matchesFlag(m_activePaths[i]->flags))
            ++matches;
    }

    const int pages = cmax(1, (matches + pageSize - 1) / pageSize);
    int page = 1;
    if (!IsNullString(pageText))
    {
        char* end = nullptr;
        const long value = strtol(pageText, &end, 10);
        if (end == pageText || *end != 0 || value < 1 || value > pages)
        {
            PrintWaypointLine(recipient, "Invalid page for %s. Choose a page from 1 to %d.", matchedName, pages);
            return;
        }
        page = static_cast<int>(value);
    }

    PrintWaypointLine(recipient, "%s: %d matches (page %d of %d)", matchedName, matches, page, pages);
    int skip = (page - 1) * pageSize;
    int shown = 0;
    for (int i = 0; i < g_numWaypoints && shown < pageSize; ++i)
    {
        const Path& path = *m_activePaths[i];
        if (!matchesFlag(path.flags))
            continue;
        if (skip > 0)
        {
            --skip;
            continue;
        }

        char names[320]{};
        size_t used = 0;
        uint32 remainingFlags = path.flags;
        for (const auto& flag : waypointFlags)
        {
            if (path.flags & flag.bit)
            {
                const size_t available = sizeof(names) - used;
                const int length = snprintf(names + used, available, "%s%s", used ? ", " : "", flag.name);
                if (length > 0)
                    used += length < available ? length : available - 1;
                remainingFlags &= ~flag.bit;
            }
        }
        if (remainingFlags)
            snprintf(names + used, sizeof(names) - used, "%sunknown 0x%08lx",
                used ? ", " : "", static_cast<unsigned long>(remainingFlags));

        PrintWaypointLine(recipient, "#%d (%.1f, %.1f, %.1f)  %s",
            i, path.origin.x, path.origin.y, path.origin.z, path.flags ? names : "unflagged");
        ++shown;
    }
}

bool Waypoint::Save(void)
{
    const String destination = WaypointFilePath("ewp");
    const String temporary = WaypointFilePath("ewp.tmp", true);
    if (destination.IsEmpty() || temporary.IsEmpty())
    {
        AddLogEntry(LOG_ERROR, "Cannot save waypoints: could not resolve a safe waypoint path");
        return false;
    }

    WaypointHeader header{};
    snprintf(header.author, sizeof(header.author), "%s",
        FNullEnt(g_hostEntity) ? "E-Bot Waypoint Analyzer" : GetEntityName(g_hostEntity));

    // remember the original waypoint author
    File rf(CheckSubfolderFile(), "rb");
    if (rf.IsValid())
    {
        WaypointHeader existing{};
        if (rf.Read(&existing, sizeof(existing)) == 1)
            snprintf(header.author, sizeof(header.author), "%.31s", existing.author);
        rf.Close();
    }

    cstrcpy(header.header, FH_WAYPOINT_NEW);
    cstrncpy(header.mapName, GetMapName(), 31);

    header.mapName[31] = 0;
    header.fileVersion = FV_WAYPOINT;
    header.pointNumber = g_numWaypoints;

    if (g_numWaypoints <= 0)
    {
        AddLogEntry(LOG_ERROR, "Cannot save an empty waypoint graph for '%s'", GetMapName());
        return false;
    }

    File fp(temporary, "wb");
    bool written = fp.IsValid() && fp.Write(&header, sizeof(header), 1) == 1;
    for (int i = 0; written && i < g_numWaypoints; ++i)
    {
        Path* path = GetPath(i);
        written = path != nullptr && ValidateWaypoint(*path, i, g_numWaypoints) == nullptr &&
            fp.Write(path, sizeof(Path), 1) == 1;
    }
    written = written && fp.Flush();
    written = fp.Close() && written;

#ifdef PLATFORM_WIN32
    const bool installed = written && MoveFileExA(temporary.GetBuffer(), destination.GetBuffer(), MOVEFILE_REPLACE_EXISTING);
#else
    const bool installed = written && rename(temporary.GetBuffer(), destination.GetBuffer()) == 0;
#endif
    if (!installed)
    {
        remove(temporary.GetBuffer());
        AddLogEntry(LOG_ERROR, "Error writing '%s' waypoint file", GetMapName());
    }
    return installed;
}

void Waypoint::SaveOLD(void)
{
    const String fileName = WaypointFilePath("pwf");
    const String temporary = WaypointFilePath("pwf.tmp", true);
    if (fileName.IsEmpty() || temporary.IsEmpty())
    {
        AddLogEntry(LOG_ERROR, "Cannot export waypoints: could not resolve a safe waypoint path");
        return;
    }

    WaypointHeader header{};
    snprintf(header.author, sizeof(header.author), "%s",
        FNullEnt(g_hostEntity) ? "E-Bot Waypoint Analyzer" : GetEntityName(g_hostEntity));

    // remember the original waypoint author
    File rf(fileName, "rb");
    if (rf.IsValid())
    {
        WaypointHeader existing{};
        if (rf.Read(&existing, sizeof(existing)) == 1)
            snprintf(header.author, sizeof(header.author), "%.31s", existing.author);
        rf.Close();
    }

    cstrcpy(header.header, FH_WAYPOINT);
    cstrncpy(header.mapName, GetMapName(), 31);

    header.mapName[31] = 0;
    header.fileVersion = 7;
    header.pointNumber = cmin(g_numWaypoints, 1024);
    if (header.pointNumber <= 0)
        return;

    File fp(temporary, "wb");

    bool written = fp.IsValid() && fp.Write(&header, sizeof(header)) == 1;
    for (int i = 0; written && i < header.pointNumber; ++i)
    {
        const Path* sourcePath = GetPath(i);
        if (sourcePath == nullptr || ValidateWaypoint(*sourcePath, i, g_numWaypoints) != nullptr)
        {
            written = false;
            break;
        }

        const Path& source = *sourcePath;
        PathOLD record{};
        record.pathNumber = i;
        record.origin = source.origin;
        record.flags = static_cast<int32>(source.flags);
        record.radius = static_cast<float>(source.radius);

        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            record.index[slot] = -1;
            const int index = source.index[slot];
            if (index < 0 || index >= header.pointNumber || index == i)
                continue;

            const Path* destinationPath = GetPath(index);
            if (destinationPath == nullptr)
            {
                written = false;
                break;
            }
            const Path& destination = *destinationPath;
            record.index[slot] = static_cast<int16>(index);
            record.connectionFlags[slot] = source.connectionFlags[slot];
            record.distances[slot] = static_cast<int32>((source.origin - destination.origin).GetLength());

            if (source.connectionFlags[slot] & PATHFLAG_JUMP)
            {
                const Vector offset = GetBottomOrigin(&destination) - GetBottomOrigin(&source);
                const float travelTime = offset.GetLength() / 250.0f;
                if (travelTime > 0.0f)
                    record.connectionVelocity[slot] =
                        Vector(offset.x / travelTime, offset.y / travelTime, offset.z * travelTime);
            }
        }

        written = written && fp.Write(&record, sizeof(record)) == 1;
    }
    written = written && fp.Flush();
    written = fp.Close() && written;
#ifdef PLATFORM_WIN32
    const bool installed = written && MoveFileExA(temporary.GetBuffer(), fileName.GetBuffer(), MOVEFILE_REPLACE_EXISTING);
#else
    const bool installed = written && rename(temporary.GetBuffer(), fileName.GetBuffer()) == 0;
#endif
    if (!installed)
    {
        remove(temporary.GetBuffer());
        AddLogEntry(LOG_ERROR, "Error writing '%s' waypoint file", GetMapName());
    }
}

String Waypoint::CheckSubfolderFile(void)
{
    const String current = WaypointFilePath("ewp");
    if (current.IsEmpty() || TryFileOpen(current))
        return current;

    const String legacy = WaypointFilePath("pwf");
    return !legacy.IsEmpty() && TryFileOpen(legacy) ? legacy : current;
}

// this function returns 2D traveltime to a position
float Waypoint::GetTravelTime(const float maxSpeed, const Vector src, const Vector origin)
{
    // give 10 sec...
    if (src == nullvec || origin == nullvec)
        return 10.0f;

    return (origin - src).GetLengthSquared2D() / SquaredF(cabsf(maxSpeed));
}

bool Waypoint::Reachable(edict_t* entity, const int index)
{
    if (FNullEnt(entity))
        return false;

    if (!IsValidWaypoint(index))
        return false;

    if (m_paths[index] == nullptr)
        return false;

    const Vector src = GetEntityOrigin(entity);
    const Vector dest = m_paths[index]->origin;

    if ((dest - src).GetLengthSquared() > SquaredF(1200.0f))
        return false;

    if (entity->v.waterlevel != 2 && entity->v.waterlevel != 3)
    {
        if ((dest.z > src.z + 62.0f || dest.z < src.z - 100.0f) && (!(GetPath(index)->flags & WAYPOINT_LADDER) || (dest - src).GetLengthSquared2D() > SquaredF(120.0f)))
            return false;
    }

    TraceResult tr{};
    TraceHull(src, dest, true, human_hull, entity, &tr);
    if (tr.flFraction == 1.0f)
        return true;

    return false;
}

bool Waypoint::IsNodeReachable(const Vector src, const Vector destination)
{
    float distance = (destination - src).GetLengthSquared();

    // is the destination not close enough?
    if (distance > SquaredF(g_autoPathDistance))
        return false;

    TraceResult tr{};

    // check if we go through a func_illusionary, in which case return false
    TraceHull(src, destination, NO_BOTH, HULL_HEAD, g_hostEntity, &tr);

    if (!FNullEnt(tr.pHit) && cstrcmp("func_illusionary", STRING(tr.pHit->v.classname)) == 0)
        return false; // don't add pathnodes through func_illusionaries

    // check if this waypoint is "visible"...
    TraceLine(src, destination, true, false, g_hostEntity, &tr);

    // if waypoint is visible from current position (even behind head)...
    bool goBehind = false;
    if (tr.flFraction >= 1.0f || (goBehind = IsBreakable(tr.pHit)) || (goBehind = (!FNullEnt(tr.pHit) && cstrncmp("func_door", STRING(tr.pHit->v.classname), 9) == 0)))
    {
        // if it's a door check if nothing blocks behind
        if (goBehind == true)
        {
            TraceLine(tr.vecEndPos, destination, true, true, tr.pHit, &tr);

            if (tr.flFraction < 1.0f)
                return false;
        }

        // check for special case of both nodes being in water...
        if (POINT_CONTENTS(src) == CONTENTS_WATER && POINT_CONTENTS(destination) == CONTENTS_WATER)
            return true; // then they're reachable each other

        // is dest node higher than src? (45 is max jump height)
        if (destination.z > src.z + 44.0f)
        {
            Vector sourceNew = destination;
            Vector destinationNew = destination;
            destinationNew.z = destinationNew.z - 50.0f; // straight down 50 units

            TraceLine(sourceNew, destinationNew, true, true, g_hostEntity, &tr);

            // check if we didn't hit anything, if not then it's in mid-air
            if (tr.flFraction >= 1.0)
                return false; // can't reach this one
        }

        // check if distance to ground drops more than step height at points between source and destination...
        Vector direction = (destination - src).Normalize(); // 1 unit long
        Vector check = src, down = src;

        down.z = down.z - 1000.0f; // straight down 1000 units

        TraceLine(check, down, true, true, g_hostEntity, &tr);

        float lastHeight = tr.flFraction * 1000.0f; // height from ground
        distance = (destination - check).GetLengthSquared(); // distance from goal

        while (distance > SquaredF(10.0f))
        {
            // move 10 units closer to the goal...
            check = check + (direction * 10.0f);

            down = check;
            down.z = down.z - 1000.0f; // straight down 1000 units

            TraceLine(check, down, true, true, g_hostEntity, &tr);

            float height = tr.flFraction * 1000.0f; // height from ground

            // is the current height greater than the step height?
            if (height < lastHeight - 18.0f)
                return false; // can't get there without jumping...

            lastHeight = height;
            distance = (destination - check).GetLengthSquared(); // distance from goal
        }

        return true;
    }

    return false;
}

bool Waypoint::IsNodeReachableWithJump(const Vector src, const Vector destination, const int flags)
{
    if (flags > 0)
        return false;

    float distance = (destination - src).GetLengthSquared();

    // is the destination not close enough?
    if (distance > SquaredF(g_autoPathDistance))
        return false;

    TraceResult tr{};

    // check if we go through a func_illusionary, in which case return false
    TraceHull(src, destination, true, head_hull, g_hostEntity, &tr);

    if (!FNullEnt(tr.pHit) && cstrcmp("func_illusionary", STRING(tr.pHit->v.classname)) == 0)
        return false; // don't add pathnodes through func_illusionaries

    // check if this waypoint is "visible"...
    TraceLine(src, destination, true, false, g_hostEntity, &tr);

    // if waypoint is visible from current position (even behind head)...
    bool goBehind = false;
    if (tr.flFraction >= 1.0f || (goBehind = IsBreakable(tr.pHit)) || (goBehind = (!FNullEnt(tr.pHit) && cstrncmp("func_door", STRING(tr.pHit->v.classname), 9) == 0)))
    {
        // if it's a door check if nothing blocks behind
        if (goBehind == true)
        {
            TraceLine(tr.vecEndPos, destination, true, true, tr.pHit, &tr);
            if (tr.flFraction < 1.0f)
                return false;
        }

        // check for special case of both nodes being in water...
        if (POINT_CONTENTS(src) == CONTENTS_WATER && POINT_CONTENTS(destination) == CONTENTS_WATER)
            return true; // then they're reachable each other

        // is dest node higher than src? (45 is max jump height)
        if (destination.z > src.z + 44.0f)
        {
            Vector sourceNew = destination;
            Vector destinationNew = destination;
            destinationNew.z = destinationNew.z - 50.0f; // straight down 50 units

            TraceLine(sourceNew, destinationNew, true, true, g_hostEntity, &tr);

            // check if we didn't hit anything, if not then it's in mid-air
            if (tr.flFraction >= 1.0)
                return false; // can't reach this one
        }

        // check if distance to ground drops more than step height at points between source and destination...
        Vector direction = (destination - src).Normalize(); // 1 unit long
        Vector check = src, down = src;

        down.z = down.z - 1000.0f; // straight down 1000 units

        TraceLine(check, down, true, true, g_hostEntity, &tr);

        float lastHeight = tr.flFraction * 1000.0f; // height from ground
        distance = (destination - check).GetLengthSquared(); // distance from goal

        while (distance > SquaredF(10.0f))
        {
            // move 10 units closer to the goal...
            check = check + (direction * 10.0f);

            down = check;
            down.z = down.z - 1000.0f; // straight down 1000 units

            TraceLine(check, down, true, true, g_hostEntity, &tr);

            float height = tr.flFraction * 1000.0f; // height from ground

            // is the current height greater than the step height?
            if (height < lastHeight - ebot_analyze_max_jump_height.GetFloat())
                return false; // can't get there without jumping...

            lastHeight = height;
            distance = (destination - check).GetLengthSquared(); // distance from goal
        }

        return true;
    }

    return false;
}

// this function returns path information for waypoint pointed by id
const char* Waypoint::GetWaypointInfo(int id)
{
    Path* path = GetPath(id);
    if (path == nullptr)
        return "";

    bool jumpPoint = false;

    // iterate through connections and find, if it's a jump path
    int i;
    for (i = 0; i < Const_MaxPathIndex; i++)
    {
        // check if we got a valid connection
        if (path->index[i] != -1 && (path->connectionFlags[i] & PATHFLAG_JUMP))
        {
            jumpPoint = true;

            if (!(path->flags & WAYPOINT_JUMP))
                path->flags |= WAYPOINT_JUMP;
        }
    }

    static char messageBuffer[1024];
    snprintf(messageBuffer, sizeof(messageBuffer), "%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s",
        (path->flags == 0 && !jumpPoint) ? "(none)" : "", 
        path->flags & WAYPOINT_LIFT ? "LIFT " : "", 
        path->flags & WAYPOINT_CROUCH ? "CROUCH " : "", 
        path->flags & WAYPOINT_CROSSING ? "CROSSING " : "", 
        path->flags & WAYPOINT_CAMP ? "CAMP " : "", 
        path->flags & WAYPOINT_TERRORIST ? "TR " : "", 
        path->flags & WAYPOINT_COUNTER ? "CT " : "", 
        path->flags & WAYPOINT_SNIPER ? "SNIPER " : "", 
        path->flags & WAYPOINT_GOAL ? "GOAL " : "", 
        path->flags & WAYPOINT_LADDER ? "LADDER " : "", 
        path->flags & WAYPOINT_RESCUE ? "RESCUE " : "", 
        path->flags & WAYPOINT_DJUMP ? "ZOMBIE BOOST " : "", 
        path->flags & WAYPOINT_AVOID ? "AVOID " : "", 
        path->flags & WAYPOINT_USEBUTTON ? "USE BUTTON " : "", 
        path->flags & WAYPOINT_FALLCHECK ? "FALL CHECK " : "", 
        jumpPoint ? "JUMP " : "", 
        path->flags & WAYPOINT_ZMHMCAMP ? "HUMAN CAMP " : "", 
        path->flags & WAYPOINT_HMCAMPMESH ? "HUMAN MESH " : "",
        path->flags & WAYPOINT_ZOMBIEONLY ? "ZOMBIE ONLY " : "",
        path->flags & WAYPOINT_HUMANONLY ? "HUMAN ONLY " : "",
        path->flags & WAYPOINT_ZOMBIEPUSH ? "ZOMBIE PUSH " : "",
        path->flags & WAYPOINT_FALLRISK ? "FALL RISK " : "",
        path->flags & WAYPOINT_SPECIFICGRAVITY ? "SPECIFIC GRAVITY " : "",
        path->flags & WAYPOINT_WAITUNTIL ? "WAIT UNTIL GROUND " : "",
        path->flags & WAYPOINT_ONLYONE ? "ONLY ONE BOT " : "");

    // return the message buffer
    return messageBuffer;
}

// this function executes frame of waypoint operation code.
void Waypoint::Think(void)
{
    if (FNullEnt(g_hostEntity))
        return; // this function is only valid on listenserver, and in waypoint enabled mode

    ShowWaypointMsg();

    float nearestDistance = FLT_MAX;
    if (m_learnJumpWaypoint)
    {
        if (!m_endJumpPoint)
        {
            if (g_hostEntity->v.button & IN_JUMP)
            {
                Add(9);
                m_timeJumpStarted = engine->GetTime();
                m_endJumpPoint = true;
            }
            else
            {
                m_learnVelocity = g_hostEntity->v.velocity;
                m_learnPosition = GetEntityOrigin(g_hostEntity);
            }
        }
        else if (((g_hostEntity->v.flags & FL_PARTIALGROUND) || g_hostEntity->v.movetype == MOVETYPE_FLY) && m_timeJumpStarted + 0.1 < engine->GetTime())
        {
            Add(10);
            m_learnJumpWaypoint = false;
            m_endJumpPoint = false;
        }
    }

    if (g_sgdWaypoint)
    {
        if (g_autoWaypoint)
            g_autoWaypoint = false;

        g_hostEntity->v.health = 255.0f;

        if (g_hostEntity->v.button & IN_USE && (g_hostEntity->v.flags & FL_ONGROUND))
        {
            if (m_timeGetProTarGet == 0.0f)
                m_timeGetProTarGet = engine->GetTime();
            else if (m_timeGetProTarGet + 1.0 < engine->GetTime())
            {
                DisplayMenuToClient(g_hostEntity, &g_menus[21]);
                m_timeGetProTarGet = 0.0f;
            }
        }
        else
            m_timeGetProTarGet = 0.0f;

        if (g_sautoWaypoint)
        {
            if (!m_ladderPoint)
            {
                if ((g_hostEntity->v.movetype == MOVETYPE_FLY) && !(g_hostEntity->v.flags & (FL_ONGROUND | FL_PARTIALGROUND)))
                {
                    if (FindNearest(GetEntityOrigin(g_hostEntity), 75.0f, WAYPOINT_LADDER) == -1)
                    {
                        Add(3);
                        SetRadius(0);
                    }

                    m_ladderPoint = true;
                }
            }
            else
            {
                if ((g_hostEntity->v.movetype == MOVETYPE_FLY) && !(g_hostEntity->v.flags & (FL_ONGROUND | FL_PARTIALGROUND)))
                {
                    if (FindNearest(GetEntityOrigin(g_hostEntity), 75.0f, WAYPOINT_LADDER) == -1)
                    {
                        Add(3);
                        SetRadius(0);
                    }
                }
            }

            if (g_hostEntity->v.flags & (FL_ONGROUND | FL_PARTIALGROUND))
            {
                if (m_ladderPoint && !(g_hostEntity->v.movetype == MOVETYPE_FLY))
                {
                    Add(0);
                    SetRadius(m_sautoRadius);
                    m_ladderPoint = false;
                }

                if (m_fallPosition != nullvec && m_fallPoint)
                {
                    if (m_fallPosition.z > (GetEntityOrigin(g_hostEntity).z + 150.0f))
                    {
                        Add(102, m_fallPosition);
                        SetRadius(m_sautoRadius);
                        Add(103);
                        SetRadius(m_sautoRadius);
                    }

                    m_fallPoint = false;
                    m_fallPosition = nullvec;
                }

                if (g_hostEntity->v.button & IN_DUCK)
                {
                    if (m_timeCampWaypoint == 0.0f)
                        m_timeCampWaypoint = engine->GetTime();
                    else if (m_timeCampWaypoint + 2.5 < engine->GetTime())
                    {
                        m_timeCampWaypoint = 0.0f;
                        DisplayMenuToClient(g_hostEntity, &g_menus[22]);
                    }
                }
                else
                    m_timeCampWaypoint = 0.0f;

                float distance = (m_lastWaypoint - GetEntityOrigin(g_hostEntity)).GetLengthSquared();
                int newWaypointDistance = (g_numWaypoints >= 800) ? 16384 : 12000;

                const Path* previous = GetPath(FindNearest(m_lastWaypoint, 10.0f));
                if (previous != nullptr && previous->radius == 0)
                    newWaypointDistance = 10000;

                if (distance > newWaypointDistance)
                {
                    int i;
                    for (i = 0; i < g_numWaypoints; i++)
                    {
                        if (m_paths[i] == nullptr)
                            continue;

                        if (IsNodeReachable(GetEntityOrigin(g_hostEntity), m_paths[i]->origin))
                        {
                            distance = (m_paths[i]->origin - GetEntityOrigin(g_hostEntity)).GetLengthSquared();

                            if (distance < nearestDistance)
                                nearestDistance = distance;
                        }
                    }

                    if (nearestDistance >= newWaypointDistance)
                    {
                        Add(0);
                        SetRadius(m_sautoRadius);
                    }
                }

                m_fallPosition = GetEntityOrigin(g_hostEntity);
                m_learnJumpWaypoint = true;
            }
            else if (m_timeGetProTarGet != 0.0f)
                m_learnJumpWaypoint = false;
            else
                m_fallPoint = true;
        }
    }

    // check if it's a autowaypoint mode enabled
    if (g_autoWaypoint && (g_hostEntity->v.flags & (FL_ONGROUND | FL_PARTIALGROUND)))
    {
        // find the distance from the last used waypoint
        float distance = (m_lastWaypoint - GetEntityOrigin(g_hostEntity)).GetLengthSquared();

        if (distance > 16384)
        {
            // check that no other reachable waypoints are nearby...
            int i;
            for (i = 0; i < g_numWaypoints; i++)
            {
                if (m_paths[i] == nullptr)
                    continue;

                if (IsNodeReachable(GetEntityOrigin(g_hostEntity), m_paths[i]->origin))
                {
                    distance = (m_paths[i]->origin - GetEntityOrigin(g_hostEntity)).GetLengthSquared();

                    if (distance < nearestDistance)
                        nearestDistance = distance;
                }
            }

            // make sure nearest waypoint is far enough away...
            if (nearestDistance >= 16384)
                Add(0);  // place a waypoint here
        }
    }
}

void Waypoint::ShowWaypointMsg(void)
{
    m_facingAtIndex = GetFacingIndex();

    // reset the minimal distance changed before
    float nearestDistance = FLT_MAX;
    int nearestIndex = -1;

    auto update = [&](const int i)
        {
            if (m_paths[i] == nullptr)
                return;

            const float distance = (m_paths[i]->origin - GetEntityOrigin(g_hostEntity)).GetLengthSquared();

            // check if waypoint is whitin a distance, and is visible
            if ((distance < SquaredF(640.0f) && ::IsVisible(m_paths[i]->origin, g_hostEntity) && IsInViewCone(m_paths[i]->origin, g_hostEntity)) || distance < SquaredF(48.0f))
            {
                // check the distance
                if (distance < nearestDistance)
                {
                    nearestIndex = i;
                    nearestDistance = distance;
                }

                // draw mesh links
                if (m_paths[nearestIndex]->mesh != 0 && IsInViewCone(m_paths[nearestIndex]->origin, g_hostEntity) && (m_paths[nearestIndex]->flags & WAYPOINT_HMCAMPMESH || m_paths[nearestIndex]->flags & WAYPOINT_ZMHMCAMP))
                {
                    for (int x = 0; x < g_numWaypoints; x++)
                    {
                        if (!(m_paths[nearestIndex]->flags & WAYPOINT_HMCAMPMESH) && !(m_paths[nearestIndex]->flags & WAYPOINT_ZMHMCAMP))
                            continue;

                        if (m_paths[nearestIndex]->mesh != m_paths[x]->mesh)
                            continue;

                        if (!IsInViewCone(m_paths[x]->origin, g_hostEntity))
                            continue;

                        const Vector& src = m_paths[nearestIndex]->origin + Vector(0, 0, (m_paths[nearestIndex]->flags & WAYPOINT_CROUCH) ? 9.0f : 18.0f);
                        const Vector& dest = m_paths[x]->origin + Vector(0, 0, (m_paths[x]->flags & WAYPOINT_CROUCH) ? 9.0f : 18.0f);

                        // draw links
                        engine->DrawLine(g_hostEntity, src, dest, Color(0, 0, 255, 255), 5, 0, 0, 10);
                    }
                }

                if (m_waypointDisplayTime[i] + 1.0f < engine->GetTime())
                {
                    float nodeHeight = (m_paths[i]->flags & WAYPOINT_CROUCH) ? 36.0f : 72.0f; // check the node height
                    float nodeHalfHeight = nodeHeight * 0.5f;

                    // all waypoints are by default are green
                    Color nodeColor = Color(ebot_waypoint_r.GetFloat(), ebot_waypoint_g.GetFloat(), ebot_waypoint_b.GetFloat(), 255);

                    // colorize all other waypoints
                    if (m_paths[i]->flags & WAYPOINT_CAMP)
                        nodeColor = Color(0, 255, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_GOAL)
                        nodeColor = Color(128, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_LADDER)
                        nodeColor = Color(128, 64, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_RESCUE)
                        nodeColor = Color(255, 255, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_AVOID)
                        nodeColor = Color(255, 0, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_FALLCHECK)
                        nodeColor = Color(128, 128, 128, 255);
                    else if (m_paths[i]->flags & WAYPOINT_USEBUTTON)
                        nodeColor = Color(0, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZMHMCAMP)
                        nodeColor = Color(199, 69, 209, 255);
                    else if (m_paths[i]->flags & WAYPOINT_HMCAMPMESH)
                        nodeColor = Color(50, 125, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZOMBIEONLY)
                        nodeColor = Color(255, 0, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_HUMANONLY)
                        nodeColor = Color(0, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZOMBIEPUSH)
                        nodeColor = Color(250, 75, 150, 255);
                    else if (m_paths[i]->flags & WAYPOINT_FALLRISK)
                        nodeColor = Color(128, 128, 128, 255);
                    else if (m_paths[i]->flags & WAYPOINT_SPECIFICGRAVITY)
                        nodeColor = Color(128, 128, 128, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ONLYONE)
                        nodeColor = Color(255, 255, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_WAITUNTIL)
                        nodeColor = Color(0, 0, 255, 255);

                    // colorize additional flags
                    Color nodeFlagColor = Color(-1, -1, -1, 0);

                    // check the colors
                    if (m_paths[i]->flags & WAYPOINT_SNIPER)
                        nodeFlagColor = Color(130, 87, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_TERRORIST)
                        nodeFlagColor = Color(255, 0, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_COUNTER)
                        nodeFlagColor = Color(0, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZMHMCAMP)
                        nodeFlagColor = Color(0, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_HMCAMPMESH)
                        nodeFlagColor = Color(0, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZOMBIEONLY)
                        nodeFlagColor = Color(255, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_HUMANONLY)
                        nodeFlagColor = Color(255, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_ZOMBIEPUSH)
                        nodeFlagColor = Color(255, 0, 0, 255);
                    else if (m_paths[i]->flags & WAYPOINT_FALLRISK)
                        nodeFlagColor = Color(250, 75, 150, 255);
                    else if (m_paths[i]->flags & WAYPOINT_SPECIFICGRAVITY)
                        nodeFlagColor = Color(128, 0, 255, 255);
                    else if (m_paths[i]->flags & WAYPOINT_WAITUNTIL)
                        nodeFlagColor = Color(250, 75, 150, 255);

                    nodeColor.alpha = 255;
                    nodeFlagColor.alpha = 255;

                    // draw node without additional flags
                    if (nodeFlagColor.red == -1)
                        engine->DrawLine(g_hostEntity, m_paths[i]->origin - Vector(0.0f, 0.0f, nodeHalfHeight), m_paths[i]->origin + Vector(0.0f, 0.0f, nodeHalfHeight), nodeColor, ebot_waypoint_size.GetFloat(), 0, 0, 10);
                    else // draw node with flags
                    {
                        engine->DrawLine(g_hostEntity, m_paths[i]->origin - Vector(0.0f, 0.0f, nodeHalfHeight), m_paths[i]->origin - Vector(0.0f, 0.0f, nodeHalfHeight - nodeHeight * 0.75f), nodeColor, ebot_waypoint_size.GetFloat(), 0, 0, 10); // draw basic path
                        engine->DrawLine(g_hostEntity, m_paths[i]->origin - Vector(0.0f, 0.0f, nodeHalfHeight - nodeHeight * 0.75f), m_paths[i]->origin + Vector(0.0f, 0.0f, nodeHalfHeight), nodeFlagColor, ebot_waypoint_size.GetFloat(), 0, 0, 10); // draw additional path
                    }

                    if (m_paths[i]->flags & WAYPOINT_FALLCHECK || m_paths[i]->flags & WAYPOINT_WAITUNTIL)
                    {
                        TraceResult tr{};
                        TraceLine(m_paths[i]->origin, m_paths[i]->origin - Vector(0.0f, 0.0f, 60.0f), false, false, g_hostEntity, &tr);

                        if (tr.flFraction == 1.0f)
                            engine->DrawLine(g_hostEntity, m_paths[i]->origin, m_paths[i]->origin - Vector(0.0f, 0.0f, 60.0f), Color(255, 0, 0, 255), ebot_waypoint_size.GetFloat() - 1.0f, 0, 0, 10);
                        else
                            engine->DrawLine(g_hostEntity, m_paths[i]->origin, m_paths[i]->origin - Vector(0.0f, 0.0f, 60.0f), Color(0, 0, 255, 255), ebot_waypoint_size.GetFloat() - 1.0f, 0, 0, 10);
                    }

                    m_waypointDisplayTime[i] = engine->GetTime();
                }
                else if (m_waypointDisplayTime[i] + 2.0f > engine->GetTime()) // what???
                    m_waypointDisplayTime[i] = 0.0f;
            }
        };

    // now iterate through all waypoints in a map, and draw required ones
    const int random = CRandomInt(1, 2);
    if (random == 1)
    {
        for (int i = 0; i < g_numWaypoints; i++)
            update(i);
    }
    else
    {
        for (int i = (g_numWaypoints - 1); i > 0; i--)
            update(i);
    }

    if (nearestIndex == -1)
        return;

    // draw arrow to a some importaint waypoints
    if (IsValidWaypoint(m_findWPIndex) || IsValidWaypoint(m_cacheWaypointIndex) || IsValidWaypoint(m_facingAtIndex))
    {
        // check for drawing code
        if (m_arrowDisplayTime + 0.5 < engine->GetTime())
        {
            // finding waypoint - pink arrow
            if (IsValidWaypoint(m_findWPIndex))
                engine->DrawLine(g_hostEntity, m_paths[m_findWPIndex]->origin, GetEntityOrigin(g_hostEntity), Color(128, 0, 128, 255), 10, 0, 0, 5, LINE_ARROW);

            // cached waypoint - yellow arrow
            if (IsValidWaypoint(m_cacheWaypointIndex))
                engine->DrawLine(g_hostEntity, m_paths[m_cacheWaypointIndex]->origin, GetEntityOrigin(g_hostEntity), Color(255, 255, 0, 255), 10, 0, 0, 5, LINE_ARROW);

            // waypoint user facing at - white arrow
            if (IsValidWaypoint(m_facingAtIndex))
                engine->DrawLine(g_hostEntity, m_paths[m_facingAtIndex]->origin, GetEntityOrigin(g_hostEntity), Color(255, 255, 255, 255), 10, 0, 0, 5, LINE_ARROW);

            m_arrowDisplayTime = engine->GetTime();
        }
        else if (m_arrowDisplayTime + 1.0 > engine->GetTime()) // what???
            m_arrowDisplayTime = 0.0f;
    }

    // create path pointer for faster access
    Path* path = m_paths[nearestIndex];
    if (path == nullptr)
        return;

    // draw a paths, camplines and danger directions for nearest waypoint
    if (nearestDistance < SquaredF(2048) && m_pathDisplayTime < engine->GetTime())
    {
        m_pathDisplayTime = AddTime(1.0f);

        // draw the connections
        int i;
        for (i = 0; i < Const_MaxPathIndex; i++)
        {
            if (path->index[i] == -1)
                continue;

            if (m_paths[path->index[i]] == nullptr)
                continue;

            // jump connection
            if (path->connectionFlags[i] & PATHFLAG_JUMP)
                engine->DrawLine(g_hostEntity, path->origin, m_paths[path->index[i]]->origin, Color(255, 0, 0, 255), 5, 0, 0, 10);
            // boosting friend connection
            else if (path->connectionFlags[i] & PATHFLAG_DOUBLE)
                engine->DrawLine(g_hostEntity, path->origin, m_paths[path->index[i]]->origin, Color(0, 0, 255, 255), 5, 0, 0, 10);
            else if (IsConnected(path->index[i], nearestIndex)) // twoway connection
                engine->DrawLine(g_hostEntity, path->origin, m_paths[path->index[i]]->origin, Color(255, 255, 0, 255), 5, 0, 0, 10);
            else // oneway connection
                engine->DrawLine(g_hostEntity, path->origin, m_paths[path->index[i]]->origin, Color(250, 250, 250, 255), 5, 0, 0, 10);
        }

        // now look for oneway incoming connections
        for (i = 0; i < g_numWaypoints; i++)
        {
            if (IsConnected(i, nearestIndex) && !IsConnected(nearestIndex, i))
                engine->DrawLine(g_hostEntity, path->origin, m_paths[i]->origin, Color(0, 192, 96, 255), 5, 0, 0, 10);
        }

        // draw the radius circle
        const Vector origin = (path->flags & WAYPOINT_CROUCH) ? path->origin : path->origin - Vector(0, 0, 18.0f);

        // if radius is nonzero, draw a square
        if (path->radius > 4)
        {
            const float root = static_cast<float>(path->radius);
            const Color& def = Color(0, 0, 255, 255);

            engine->DrawLine(g_hostEntity, origin + Vector(root, root, 0), origin + Vector(-root, root, 0), def, 5, 0, 0, 10);
            engine->DrawLine(g_hostEntity, origin + Vector(root, root, 0), origin + Vector(root, -root, 0), def, 5, 0, 0, 10);
            engine->DrawLine(g_hostEntity, origin + Vector(-root, -root, 0), origin + Vector(root, -root, 0), def, 5, 0, 0, 10);
            engine->DrawLine(g_hostEntity, origin + Vector(-root, -root, 0), origin + Vector(-root, root, 0), def, 5, 0, 0, 10);
        }
        else
        {
            const float root = 5.0f;
            const Color& def = Color(0, 0, 255, 255);

            engine->DrawLine(g_hostEntity, origin + Vector(root, -root, 0), origin + Vector(-root, root, 0), def, 5, 0, 0, 10);
            engine->DrawLine(g_hostEntity, origin + Vector(-root, -root, 0), origin + Vector(root, root, 0), def, 5, 0, 0, 10);
        }

        // display some information
        char tempMessage[4096];
        int length;

        // show the information about that point
        if (path->flags & WAYPOINT_SPECIFICGRAVITY)
        {
            length = sprintf(tempMessage, "\n\n\n\n\n\n\n    Waypoint Information:\n\n"
                "      Waypoint %d of %d, Radius: %d\n"
                "      Flags: %s\n\n      %s %f\n      Waypoint Gravity: %f", nearestIndex, g_numWaypoints, path->radius, GetWaypointInfo(nearestIndex), "Your Gravity:", (g_hostEntity->v.gravity * 800.0f), path->gravity);
        }
        else if (path->flags & WAYPOINT_ZMHMCAMP || path->flags & WAYPOINT_HMCAMPMESH)
        {
            length = sprintf(tempMessage, "\n\n\n\n\n\n\n    Waypoint Information:\n\n"
                "      Waypoint %d of %d, Radius: %d\n"
                "      Flags: %s\n\n      %s %d\n", nearestIndex, g_numWaypoints, path->radius, GetWaypointInfo(nearestIndex), "Human Camp Mesh ID:", static_cast<int> (path->mesh));
        }
        else
        {
            length = sprintf(tempMessage, "\n\n\n\n\n\n\n    Waypoint Information:\n\n"
                "      Waypoint %d of %d, Radius: %d\n"
                "      Flags: %s\n\n", nearestIndex, g_numWaypoints, path->radius, GetWaypointInfo(nearestIndex));
        }

        // check if we need to show the cached point index
        const Path* cachedPath = GetPath(m_cacheWaypointIndex);
        if (cachedPath != nullptr)
        {
            length += sprintf(&tempMessage[length], "\n    Cached Waypoint Information:\n\n"
                "      Waypoint %d of %d, Radius: %d\n"
                "      Flags: %s\n", m_cacheWaypointIndex, g_numWaypoints, cachedPath->radius, GetWaypointInfo(m_cacheWaypointIndex));
            if (cachedPath->flags & (WAYPOINT_HMCAMPMESH | WAYPOINT_ZMHMCAMP))
                length += sprintf(&tempMessage[length], "      Mesh ID: %d\n", static_cast<int>(cachedPath->mesh));
        }

        // check if we need to show the facing point index, only if no menu to show
        const Path* facingPath = GetPath(m_facingAtIndex);
        const int hostIndex = ENTINDEX(g_hostEntity) - 1;
        if (facingPath != nullptr && hostIndex >= 0 && hostIndex < engine->GetMaxClients() &&
            g_clients[hostIndex].menu == nullptr)
        {
            sprintf(&tempMessage[length], "\n    Facing Waypoint Information:\n\n"
                "      Waypoint %d of %d, Radius: %d\n"
                "      Flags: %s\n", m_facingAtIndex, g_numWaypoints, facingPath->radius, GetWaypointInfo(m_facingAtIndex));
        }

        // draw entire message
        if (g_sendMessage)
        {
            MESSAGE_BEGIN(MSG_ONE_UNRELIABLE, SVC_TEMPENTITY, nullptr, g_hostEntity);
            WRITE_BYTE(TE_TEXTMESSAGE);
            WRITE_BYTE(4); // channel
            WRITE_SHORT(FixedSigned16(0, 1 << 13)); // x
            WRITE_SHORT(FixedSigned16(0, 1 << 13)); // y
            WRITE_BYTE(0); // effect
            WRITE_BYTE(255); // r1
            WRITE_BYTE(255); // g1
            WRITE_BYTE(255); // b1
            WRITE_BYTE(1); // a1
            WRITE_BYTE(255); // r2
            WRITE_BYTE(255); // g2
            WRITE_BYTE(255); // b2
            WRITE_BYTE(255); // a2
            WRITE_SHORT(0); // fadeintime
            WRITE_SHORT(0); // fadeouttime
            WRITE_SHORT(FixedUnsigned16(1.1f, 1 << 8)); // holdtime
            WRITE_STRING(tempMessage);
            MESSAGE_END();
        }
    }
    else if (m_pathDisplayTime + 2.0f > engine->GetTime()) // what???
        m_pathDisplayTime = 0.0f;
}

bool Waypoint::IsConnected(const int index)
{
    int i, j;
    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        if (i != index)
        {
            for (j = 0; j < Const_MaxPathIndex; j++)
            {
                if (m_paths[i]->index[j] == index)
                    return true;
            }
        }
    }

    return false;
}

bool Waypoint::NodesValid(void)
{
    int terrPoints = 0;
    int ctPoints = 0;
    int goalPoints = 0;
    int rescuePoints = 0;
    int connections;
    int i, j;

    bool haveError = false;

    for (i = 0; i < g_numWaypoints; i++)
    {
        if (m_paths[i] == nullptr)
            continue;

        connections = 0;

        for (j = 0; j < Const_MaxPathIndex; j++)
        {
            if (m_paths[i]->index[j] != -1)
            {
                if (m_paths[i]->index[j] > g_numWaypoints)
                {
                    AddLogEntry(LOG_WARNING, "Waypoint %d connected with invalid Waypoint #%d!", i, m_paths[i]->index[j]);
                    (*g_engfuncs.pfnSetOrigin) (g_hostEntity, m_paths[i]->origin);
                    haveError = true;
                    if (g_sgdWaypoint)
                        ChartPrint("[SgdWP] Waypoint %d connected with invalid Waypoint #%d!", i, m_paths[i]->index[j]);
                }

                connections++;
                break;
            }
        }

        if (connections == 0)
        {
            if (!IsConnected(i))
            {
                AddLogEntry(LOG_WARNING, "Waypoint %d isn't connected with any other Waypoint!", i);
                (*g_engfuncs.pfnSetOrigin) (g_hostEntity, m_paths[i]->origin);
                haveError = true;
                if (g_sgdWaypoint)
                    ChartPrint("[SgdWP] Waypoint %d isn't connected with any other Waypoint!", i);
            }
        }

        if (GetGameMode() != MODE_BASE)
        {
            if (m_paths[i]->flags & WAYPOINT_TERRORIST)
                terrPoints++;
            else if (m_paths[i]->flags & WAYPOINT_COUNTER)
                ctPoints++;
            else if (m_paths[i]->flags & WAYPOINT_GOAL)
                goalPoints++;
            else if (m_paths[i]->flags & WAYPOINT_RESCUE)
                rescuePoints++;
        }

        for (int k = 0; k < Const_MaxPathIndex; k++)
        {
            if (m_paths[i]->index[k] != -1)
            {
                if (m_paths[i]->index[k] >= g_numWaypoints || m_paths[i]->index[k] < -1)
                {
                    AddLogEntry(LOG_WARNING, "Waypoint %d - Pathindex %d out of Range!", i, k);
                    (*g_engfuncs.pfnSetOrigin) (g_hostEntity, m_paths[i]->origin);

                    g_waypointOn = true;
                    g_editNoclip = true;

                    haveError = true;
                    if (g_sgdWaypoint)
                        ChartPrint("[SgdWP] Waypoint %d - Pathindex %d out of Range!", i, k);
                }
                else if (m_paths[i]->index[k] == i)
                {
                    AddLogEntry(LOG_WARNING, "Waypoint %d - Pathindex %d points to itself!", i, k);
                    (*g_engfuncs.pfnSetOrigin) (g_hostEntity, m_paths[i]->origin);

                    g_waypointOn = true;
                    g_editNoclip = true;

                    haveError = true;
                    if (g_sgdWaypoint)
                        ChartPrint("[SgdWP] Waypoint %d - Pathindex %d points to itself!", i, k);
                }
            }
        }
    }

    if (g_mapType & MAP_CS && GetGameMode() == MODE_BASE)
    {
        if (rescuePoints == 0)
        {
            AddLogEntry(LOG_WARNING, "You didn't set a Rescue Point!");
            haveError = true;
            if (g_sgdWaypoint)
                ChartPrint("[SgdWP] You didn't set a Rescue Point!");
        }
    }

    if (terrPoints == 0 && GetGameMode() == MODE_BASE)
    {
        AddLogEntry(LOG_WARNING, "You didn't set any Terrorist Important Point!");
        haveError = true;
        if (g_sgdWaypoint)
            ChartPrint("[SgdWP] You didn't set any Terrorist Important Point!");
    }
    else if (ctPoints == 0 && GetGameMode() == MODE_BASE)
    {
        AddLogEntry(LOG_WARNING, "You didn't set any CT Important Point!");
        haveError = true;
        if (g_sgdWaypoint)
            ChartPrint("[SgdWP] You didn't set any CT Important Point!");
    }
    else if (goalPoints == 0 && GetGameMode() == MODE_BASE)
    {
        AddLogEntry(LOG_WARNING, "You didn't set any Goal Point!");
        haveError = true;
        if (g_sgdWaypoint)
            ChartPrint("[SgdWP] You didn't set any Goal Point!");
    }

    CenterPrint("Waypoints are saved!");

    return haveError ? false : true;
}

float Waypoint::GetPathDistance(const int srcIndex, const int destIndex)
{
    if (!IsValidWaypoint(srcIndex) || !IsValidWaypoint(destIndex))
        return FLT_MAX;

    if (srcIndex == destIndex)
        return 1.0f;

    if (m_paths[srcIndex] == nullptr)
        return FLT_MAX;

    if (m_paths[destIndex] == nullptr)
        return FLT_MAX;

    return (m_paths[srcIndex]->origin - m_paths[destIndex]->origin).GetLengthSquared2D();
}

void Waypoint::SetGoalVisited(const int index)
{
    if (!IsValidWaypoint(index))
        return;

    if (m_paths[index] == nullptr)
        return;

    if (!IsGoalVisited(index) && (m_paths[index]->flags & WAYPOINT_GOAL))
    {
        const int bombPoint = FindNearest(GetBombPosition());
        if (IsValidWaypoint(bombPoint) && bombPoint != index)
            m_visitedGoals.Push(index);
    }
}

bool Waypoint::IsGoalVisited(const int index)
{
    ITERATE_ARRAY(m_visitedGoals, i)
    {
        if (m_visitedGoals[i] == index)
            return true;
    }

    return false;
}

// this function creates basic waypoint types on map - raeyid was here :)
void Waypoint::CreateBasic(void)
{
    edict_t* ent = nullptr;

    // first of all, if map contains ladder points, create it
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "func_ladder")))
    {
        Vector ladderLeft = ent->v.absmin;
        Vector ladderRight = ent->v.absmax;
        ladderLeft.z = ladderRight.z;

        TraceResult tr{};
        Vector up, down, front, back;

        const Vector diff = ((ladderLeft - ladderRight) ^ Vector(0.0f, 0.0f, 1.0f)).Normalize() * 15.0f;
        front = back = GetEntityOrigin(ent);

        front = front + diff; // front
        back = back - diff; // back

        up = down = front;
        down.z = ent->v.absmax.z;

        TraceHull(down, up, true, point_hull, g_hostEntity, &tr);

        if (tr.flFraction != 1.0f || POINT_CONTENTS(up) == CONTENTS_SOLID)
        {
            up = down = back;
            down.z = ent->v.absmax.z;
        }

        TraceHull(down, up - Vector(0.0f, 0.0f, 1000.0f), true, point_hull, g_hostEntity, &tr);
        up = tr.vecEndPos;

        Vector pointOrigin = up + Vector(0.0f, 0.0f, 39.0f);
        m_isOnLadder = true;

        do
        {
            if (FindNearest(pointOrigin, 50.0f) == -1)
                Add(-1, pointOrigin);

                pointOrigin.z += 160.0f;
        } while (pointOrigin.z < down.z - 40.0f);

        pointOrigin = down + Vector(0.0f, 0.0f, 38.0f);

        if (FindNearest(pointOrigin, 50.0f) == -1)
            Add(-1, pointOrigin);

        m_isOnLadder = false;
    }

    // then terrortist spawnpoints
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "info_player_deathmatch")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(0, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // then add ct spawnpoints
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "info_player_start")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(0, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // then vip spawnpoint
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "info_vip_start")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(0, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // hostage rescue zone
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "func_hostage_rescue")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(4, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // hostage rescue zone (same as above)
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "info_hostage_rescue")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(4, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // bombspot zone
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "func_bomb_target")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(100, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // bombspot zone (same as above)
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "info_bomb_target")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(100, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // hostage entities
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "hostage_entity")))
    {
        // if already saved || moving skip it
        if (ent->v.effects & EF_NODRAW && ent->v.speed > 0.0f)
            continue;

        Vector origin = GetEntityOrigin(ent);

        if (m_paths == m_analysisPaths && FindNearest(origin, 250.0f) == -1)
            Add(2, Vector(origin.x, origin.y, (origin.z + 36.0f))); // goal waypoints will be added by analyzer
        else if (FindNearest(origin, 50.0f) == -1)
            Add(100, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // vip rescue (safety) zone
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "func_vip_safetyzone")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(100, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // terrorist escape zone
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "func_escapezone")))
    {
        Vector origin = GetWalkablePosition(GetEntityOrigin(ent), ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(100, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }

    // weapons on the map?
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "armoury_entity")))
    {
        Vector origin = GetEntityOrigin(ent);

        if (FindNearest(origin, 50.0f) == -1)
            Add(0, Vector(origin.x, origin.y, (origin.z + 36.0f)));
    }
}

Path* Waypoint::GetPath(const int id)
{
    return IsValidWaypoint(id) ? m_paths[id] : nullptr;
}

// this function stores the bomb position as a vector
void Waypoint::SetBombPosition(const bool shouldReset)
{
    if (shouldReset)
    {
        m_foundBombOrigin = nullvec;
        g_bombPlanted = false;
        return;
    }

    edict_t* ent = nullptr;
    while (!FNullEnt(ent = FIND_ENTITY_BY_CLASSNAME(ent, "grenade")))
    {
        if (cstrcmp(GetWorldModelName(ent), "c4.mdl") == 0)
        {
            m_foundBombOrigin = GetEntityOrigin(ent);
            break;
        }
    }
}

void Waypoint::SetLearnJumpWaypoint(const int mod)
{
    if (mod == -1)
        m_learnJumpWaypoint = (m_learnJumpWaypoint ? false : true);
    else
        m_learnJumpWaypoint = (mod == 1 ? true : false);
}

void Waypoint::SetFindIndex(const int index)
{
    if (IsValidWaypoint(index))
    {
        m_findWPIndex = index;
        ServerPrint("Showing Direction to Waypoint #%d", m_findWPIndex);
    }
}

int Waypoint::AddGoalScore(int index, int other[4])
{
    if (GetPath(index) == nullptr)
        return -1;
    Array <int> left;

    if (m_goalsScore[index] < 1024.0f)
        left.Push(index);

    int alternatives[4];
    int count = 0;
    for (int i = 0; other != nullptr && i < 4; ++i)
    {
        if (GetPath(other[i]) == nullptr)
            continue;
        alternatives[count++] = other[i];
        if (i < 3 && m_goalsScore[other[i]] < 1024.0f)
            left.Push(other[i]);
    }

    if (!left.IsEmpty())
        index = left.GetRandomElement();
    else if (count != 0)
        index = alternatives[CRandomInt(0, count - 1)];

    if (m_paths[index]->flags & WAYPOINT_GOAL)
        m_goalsScore[index] += 384.0f;
    else if (m_paths[index]->flags & (WAYPOINT_COUNTER | WAYPOINT_TERRORIST))
        m_goalsScore[index] += 768.0f;
    else if (m_paths[index]->flags & WAYPOINT_CAMP)
        m_goalsScore[index] += 1024.0f;

    return index;
}

void Waypoint::ClearGoalScore(void)
{
    // iterate though all waypoints
    for (int i = 0; i < Const_MaxWaypoints; i++)
        m_goalsScore[i] = 0.0f;
}

Waypoint::Waypoint(void)
{
    m_endJumpPoint = false;
    m_learnJumpWaypoint = false;
    m_timeJumpStarted = 0.0f;

    m_learnVelocity = nullvec;
    m_learnPosition = nullvec;
    m_lastJumpWaypoint = -1;
    m_cacheWaypointIndex = -1;
    m_findWPIndex = -1;

    m_lastDeclineWaypoint = -1;

    m_lastWaypoint = nullvec;
    m_isOnLadder = false;

    m_pathDisplayTime = 0.0f;
    m_arrowDisplayTime = 0.0f;

    m_terrorPoints.Destroy();
    m_ctPoints.Destroy();
    m_goalPoints.Destroy();
    m_campPoints.Destroy();
    m_rescuePoints.Destroy();
    m_sniperPoints.Destroy();
    m_otherPoints.Destroy();
}

Waypoint::~Waypoint(void)
{
    Initialize();
}
