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
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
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
ConVar ebot_analyze_optimize_open("ebot_analyze_optimize_open", "0");
ConVar ebot_analyze_optimize_spacing("ebot_analyze_optimize_spacing", "0");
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
    m_sgdMenuHoldStart = 0.0f;
    m_sgdMenuHandled = false;
}

void Waypoint::ClearGraph(void)
{
    CancelAnalysis();
    CancelEditDraft();
    ++m_activeGraphRevision;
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

    CancelEditDraft();
    ++m_activeGraphRevision;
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

void CreateWaypoint(Vector Next, float range, float minimumHeight = std::numeric_limits<float>::lowest())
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
    if (TargetPosition.z < minimumHeight)
        return;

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
    m_analysisOptimizeNode = -1;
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
    m_analysisPruned = 0;
    m_analysisLegacy = ebot_use_old_analyzer.GetBool();
    m_analysisAdaptiveSpacing = ebot_analyze_optimize_spacing.GetBool();
    if (seed)
    {
        SetAnalysisWorkspace(true);
        CreateBasic();
        SetAnalysisWorkspace(false);
    }

    m_analysisSeedCount = m_analysisCount;
    g_analyzewaypoints = m_analysisCount > 0;
    m_analysisResult = g_analyzewaypoints ? "running" : "no seed waypoints";
    return g_analyzewaypoints;
}

static float AnalysisSpacing()
{
    const float configured = ebot_analyze_distance.GetFloat();
    return std::isfinite(configured) && configured > 0.0f ? cminf(configured, 128.0f) : 40.0f;
}

static bool HasClearLevelWalk(const Vector& a, const Vector& b, edict_t* world, edict_t* ignoreEntity);

static float AdaptiveAnalysisSpacing(const Path& source, const Vector& direction, float range)
{
    if (range >= 64.0f || source.flags != 0)
        return range;
    edict_t* world = INDEXENT(0);
    if (world == nullptr)
        return range;

    const float wider = cminf(64.0f, range * 1.6f);
    const Vector forward = direction * wider;
    const Vector lateral(-24.0f * direction.y, 24.0f * direction.x, 0.0f);
    const Vector& from = source.origin;
    const Vector to = from + forward;
    // Keep the base probe layout where a raised probe might reach another floor.
    const Vector baseTarget = from + direction * range;
    TraceResult above{};
    TraceHull(baseTarget + Vector(0.0f, 0.0f, 147.0f), baseTarget, true, head_hull, g_hostEntity, &above);
    if (above.fStartSolid || above.fAllSolid || above.flFraction != 1.0f)
        return range;
    if (HasClearLevelWalk(from, to, world, g_hostEntity) &&
        HasClearLevelWalk(from - lateral, to - lateral, world, g_hostEntity) &&
        HasClearLevelWalk(from + lateral, to + lateral, world, g_hostEntity))
        return wider;
    return range;
}

void Waypoint::Analyze(void)
{
    if (!g_analyzewaypoints)
        return;

    if (FNullEnt(g_hostEntity) && !IsDedicatedServer())
        return;

    if (m_analysisOptimizeNode >= 0)
    {
        OptimizeAnalysis();
        return;
    }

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
            const Vector& offset = offsets[m_analysisDirection];
            constexpr int horizontalProbes = 4;
            if (!m_analysisAdaptiveSpacing)
                CreateWaypoint(origin + offset, range);
            else if (m_analysisDirection < horizontalProbes)
            {
                const Vector direction(offset.x / range, offset.y / range, 0.0f);
                const float step = AdaptiveAnalysisSpacing(*m_paths[m_analysisNode], direction, range);
                m_analysisWideProbe[m_analysisDirection] = step > range;
                CreateWaypoint(origin + direction * step, step);
            }
            else
            {
                // A raised probe can still find another floor. Avoid refilling
                // the flat ground that its matching horizontal probe sampled.
                const bool wide = m_analysisWideProbe[m_analysisDirection - horizontalProbes];
                const float minimumHeight = wide ? origin.z + 18.0f : std::numeric_limits<float>::lowest();
                CreateWaypoint(origin + offset, range, minimumHeight);
            }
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

template <typename GetNode>
static void ProtectOpenGroundLinks(int count, bool* keep, const GetNode& getNode)
{
    std::fill(keep, keep + count, false);
    for (int index = 0; index < count; ++index)
    {
        const Path* path = getNode(index);
        if (path == nullptr)
            continue;
        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            const int next = path->index[slot];
            const Path* target = getNode(next);
            if (target == nullptr)
                continue;
            bool reciprocal = false;
            for (int reverse = 0; reverse < Const_MaxPathIndex; ++reverse)
                if (target->index[reverse] == index && target->connectionFlags[reverse] == 0)
                    reciprocal = true;
            if (!reciprocal || path->connectionFlags[slot] != 0)
            {
                keep[index] = true;
                keep[next] = true;
            }
        }
    }
}

void Waypoint::FinishAnalysis(void)
{
    if (!g_analyzewaypoints || m_analysisOptimizeNode >= 0)
        return;

    SetAnalysisWorkspace(true);
    SetGoals();
    if (ebot_analyze_optimize_open.GetBool() && m_analysisSeedCount < g_numWaypoints)
    {
        m_analysisOptimizeNode = m_analysisSeedCount;
        ProtectOpenGroundLinks(g_numWaypoints, m_analysisKeep, [&](int index) { return GetPath(index); });
        m_analysisResult = "optimizing open ground";
    }
    SetAnalysisWorkspace(false);

    if (m_analysisOptimizeNode < 0)
        PublishAnalysis();
}

void Waypoint::PublishAnalysis(void)
{
    SetAnalysisWorkspace(true);
    const bool compacted = CompactAnalysisGraph();
    const bool saved = compacted && g_numWaypoints > 0 && Save();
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
        if (ebot_analyze_optimize_open.GetBool() || m_analysisPruned > 0)
            ServerPrint("Open-ground optimization removed %d redundant waypoints.", m_analysisPruned);
    }
    else
    {
        m_analysisResult = compacted ? "finished without publishing a graph" : "failed to compact the generated graph";
        ServerPrint(compacted ? "Waypoint analysis produced no usable file. Keeping the active graph."
            : "Could not compact the generated waypoints. Keeping the active graph.");
    }

    g_waypointOn = false;
    g_editNoclip = false;
    if (!FNullEnt(g_hostEntity))
    {
        g_hostEntity->v.movetype = MOVETYPE_WALK;
        ServerCommand("ebot wp mdl off");
    }
}

static bool IsOrdinaryWalkWaypoint(const Path& path)
{
    return path.flags == 0 && path.mesh == 0 && path.gravity == 0.0f;
}

static bool HasClearLevelWalk(const Vector& a, const Vector& b, edict_t* world, edict_t* ignoreEntity)
{
    if (world == nullptr)
        return false;
    const Vector lift(0.0f, 0.0f, 1.0f);
    TraceResult trace{};
    TraceHull(a + lift, b + lift, true, human_hull, ignoreEntity, &trace);
    if (trace.fStartSolid || trace.fAllSolid || trace.flFraction != 1.0f)
        return false;

    const Vector delta = b - a;
    const int steps = cmax(1, static_cast<int>(std::ceil(delta.GetLength() / 16.0f)));
    for (int i = 0; i <= steps; ++i)
    {
        const Vector sample = a + delta * (static_cast<float>(i) / steps);
        if (POINT_CONTENTS(sample - Vector(0.0f, 0.0f, 28.0f)) != CONTENTS_EMPTY)
            return false;

        TraceHull(sample + lift, sample - Vector(0.0f, 0.0f, 10.0f), true, human_hull, ignoreEntity, &trace);
        if (trace.fStartSolid || trace.fAllSolid || !(trace.flFraction >= 0.0f && trace.flFraction < 1.0f) ||
            trace.pHit != world || !(trace.vecPlaneNormal.z >= 0.98f))
            return false;
    }
    return true;
}

struct OpenWaypointChoice
{
    int neighbors[Const_MaxPathIndex];
    int count{};
    int retained{-1};
    float detour{};
};

template <typename GetNode>
static bool FindRedundantOpenWaypoint(int index, const GetNode& getNode, edict_t* editor,
    bool checkAlternateGeometry, OpenWaypointChoice& choice)
{
    const Path* candidate = getNode(index);
    if (candidate == nullptr || !IsOrdinaryWalkWaypoint(*candidate))
        return false;

    constexpr float maxNeighborDistance = 96.0f;
    constexpr float maxCoverageDistance = 64.0f;
    constexpr float maxHeightDifference = 4.0f;
    constexpr float maxDetour = 64.0f;
    int* neighbors = choice.neighbors;
    float distances[Const_MaxPathIndex];
    int& count = choice.count;
    int& nearest = choice.retained;
    float nearestDistance = maxCoverageDistance;
    for (const int next : candidate->index)
    {
        const Path* neighbor = getNode(next);
        if (neighbor == nullptr)
            continue;

        const Vector offset = neighbor->origin - candidate->origin;
        const float distance = offset.GetLength();
        if (!IsOrdinaryWalkWaypoint(*neighbor) || next == index ||
            std::find(neighbors, neighbors + count, next) != neighbors + count ||
            !(distance <= maxNeighborDistance) || !(cabsf(offset.z) <= maxHeightDifference))
            return false;

        neighbors[count] = next;
        distances[count++] = distance;
        if (distance <= nearestDistance)
        {
            nearest = next;
            nearestDistance = distance;
        }
    }
    if (count < 2 || nearest < 0)
        return false;

    // Every neighbor pair must retain a short two-way route within the local graph.
    // Using only this neighborhood keeps the search bounded by the waypoint link limit.
    float edges[Const_MaxPathIndex][Const_MaxPathIndex];
    for (int i = 0; i < count; ++i)
    {
        const Path& source = *getNode(neighbors[i]);
        for (int j = 0; j < count; ++j)
        {
            float& distance = edges[i][j];
            distance = std::numeric_limits<float>::infinity();
            if (i == j)
            {
                distance = 0.0f;
                continue;
            }

            const Path& target = *getNode(neighbors[j]);
            const Vector offset = source.origin - target.origin;
            if (!(cabsf(offset.z) <= maxHeightDifference) || !(offset.GetLengthSquared() <= SquaredF(maxNeighborDistance)))
                continue;

            const auto forward = std::find(source.index, source.index + Const_MaxPathIndex, neighbors[j]);
            const auto reverse = std::find(target.index, target.index + Const_MaxPathIndex, neighbors[i]);
            if (forward != source.index + Const_MaxPathIndex && reverse != target.index + Const_MaxPathIndex &&
                source.connectionFlags[forward - source.index] == 0 && target.connectionFlags[reverse - target.index] == 0)
                distance = offset.GetLength();
        }
    }
    const auto checkDetours = [&]() {
        float routes[Const_MaxPathIndex][Const_MaxPathIndex];
        for (int i = 0; i < count; ++i)
            std::copy(edges[i], edges[i] + count, routes[i]);
        for (int k = 0; k < count; ++k)
            for (int i = 0; i < count; ++i)
                for (int j = 0; j < count; ++j)
                    routes[i][j] = cminf(routes[i][j], routes[i][k] + routes[k][j]);

        choice.detour = 0.0f;
        for (int i = 0; i < count; ++i)
            for (int j = i + 1; j < count; ++j)
            {
                const float direct = distances[i] + distances[j];
                if (routes[i][j] > direct + maxDetour)
                    return false;
                choice.detour = cmaxf(choice.detour, routes[i][j] - direct);
            }
        return true;
    };
    if (!checkDetours())
        return false;

    edict_t* world = INDEXENT(0);
    if (world == nullptr || !HasClearLevelWalk(candidate->origin, getNode(nearest)->origin, world, editor))
        return false;

    // Four diagonal sweeps keep waypoints at walls, corners, and ledges.
    for (const float dx : {-24.0f, 24.0f})
        for (const float dy : {-24.0f, 24.0f})
            if (!HasClearLevelWalk(candidate->origin, candidate->origin + Vector(dx, dy, 0.0f), world, editor))
                return false;

    if (checkAlternateGeometry)
    {
        for (int i = 0; i < count; ++i)
            for (int j = i + 1; j < count; ++j)
                if (std::isfinite(edges[i][j]) &&
                    !HasClearLevelWalk(getNode(neighbors[i])->origin, getNode(neighbors[j])->origin, world, editor))
                    edges[i][j] = edges[j][i] = std::numeric_limits<float>::infinity();
        if (!checkDetours())
            return false;
    }
    return true;
}

bool Waypoint::PruneOpenWaypoint(int index)
{
    OpenWaypointChoice choice;
    if (m_analysisKeep[index] ||
        !FindRedundantOpenWaypoint(index, [&](int node) { return GetPath(node); }, g_hostEntity, false, choice))
        return false;
    for (int i = 0; i < choice.count; ++i)
    {
        const int next = choice.neighbors[i];
        Path& neighbor = *m_paths[next];
        // Keep the complete set of waypoints that justified this removal.
        m_analysisKeep[next] = true;
        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            if (neighbor.index[slot] == index)
            {
                neighbor.index[slot] = -1;
                neighbor.connectionFlags[slot] = 0;
            }
        }
    }
    delete m_paths[index];
    m_paths[index] = nullptr;
    return true;
}

void Waypoint::OptimizeAnalysis(void)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
    SetAnalysisWorkspace(true);
    for (int visits = 0; visits < 24 && m_analysisOptimizeNode < g_numWaypoints; ++visits)
    {
        if (PruneOpenWaypoint(m_analysisOptimizeNode++))
            ++m_analysisPruned;
        if (std::chrono::steady_clock::now() >= deadline)
            break;
    }
    SetAnalysisWorkspace(false);
    if (m_analysisOptimizeNode >= m_analysisCount)
        PublishAnalysis();
}

void Waypoint::AnalyzeDeleteUselessWaypoints(void)
{
    if (!CompactAnalysisGraph())
        ServerPrint("Could not compact the generated waypoints.");
}

bool Waypoint::CompactAnalysisGraph()
{
    const int previousCount = g_numWaypoints;
    if (previousCount < 0 || previousCount > Const_MaxWaypoints)
        return false;
    if (previousCount == 0)
    {
        RefreshNavigation();
        return true;
    }
    std::unique_ptr<int[]> remap(new(std::nothrow) int[previousCount]{});
    if (!remap)
        return false;

    // Mark nodes with a valid incoming or outgoing link before assigning their new indices.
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
                remap[i] = 1;
                remap[destination] = 1;
            }
        }
    }

    int count = 0;
    for (int i = 0; i < previousCount; ++i)
        remap[i] = remap[i] != 0 ? count++ : -1;

    for (int i = 0; i < previousCount; ++i)
    {
        Path* path = m_paths[i];
        if (path == nullptr)
            continue;

        const int newIndex = remap[i];
        if (newIndex < 0)
        {
            delete path;
            continue;
        }

        for (int16& destination : path->index)
        {
            if (destination >= 0)
                destination = static_cast<int16>(remap[destination]);
        }
        m_paths[newIndex] = path;
    }
    for (int i = count; i < previousCount; ++i)
        m_paths[i] = nullptr;
    g_numWaypoints = count;

    RefreshNavigation();
    return true;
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
    if (count == nullptr)
        return;
    const int maxCount = *count;
    if (holdTab == nullptr || maxCount <= 0)
    {
        *count = -1;
        return;
    }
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
        m_sgdMenuHoldStart = 0.0f;
        m_sgdMenuHandled = false;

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
    if (index < 0 || index >= g_numWaypoints || g_numWaypoints > Const_MaxWaypoints)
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
    TeleportToWaypoint(g_hostEntity, m_facingAtIndex);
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
    Path* const path = GetPath(index);
    if (path == nullptr)
        return;

    if ((path->flags & (WAYPOINT_LADDER | WAYPOINT_GOAL | WAYPOINT_CAMP | WAYPOINT_RESCUE | WAYPOINT_CROUCH)) || m_learnJumpWaypoint)
    {
        path->radius = 0;
        return;
    }
    const Vector start = path->origin;
    const uint32 revision = m_activeGraphRevision;

    for (const auto& link : path->index)
    {
        const Path* neighbor = GetPath(link);
        if (neighbor != nullptr && (neighbor->flags & (WAYPOINT_LADDER | WAYPOINT_JUMP)))
        {
            path->radius = 0;
            return;
        }
    }

    TraceResult tr{};
    Vector direction;
    bool wayBlocked = false;
    int finalRadius = 0;

    uint8_t scanDistance;
    uint16_t circleRadius;
    for (scanDistance = 32; scanDistance < 128; scanDistance += 16)
    {
        const float scan = static_cast<float>(scanDistance);

        MakeVectors(nullvec);
        direction = g_pGlobals->v_forward * scan;
        direction = direction.ToAngles();

        finalRadius = scanDistance;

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

    // Engine tracing can invoke hooks. Only update the graph we started with.
    Path* const current = GetPath(index);
    if (current != nullptr && current == path && m_activeGraphRevision == revision)
        current->radius = static_cast<uint8_t>(cclamp(finalRadius - 16, 0, 255));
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
        Path path{};
        if (compressed)
            path = decoded[i];
        else if (header.fileVersion == FV_WAYPOINT ? file.Read(&path, recordSize) != 1 :
            !ReadLegacyWaypoint(file, header.fileVersion, path))
            return "could not read waypoint record";

        const char* error = ValidateWaypoint(path, i, header.pointNumber);
        if (error != nullptr)
            return error;
        Path* const node = new(std::nothrow) Path(path);
        if (node == nullptr)
            return "could not allocate waypoint";
        nodes[i].reset(node);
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
    using OwnedPath = std::unique_ptr<Path>;
    std::unique_ptr<OwnedPath[]> nodes(new(std::nothrow) OwnedPath[Const_MaxWaypoints]);
    const char* error = nodes ? ReadWaypointGraph(file, header, nodes.get(), &m_loadStatus.headerRead) :
        "could not allocate a waypoint load workspace";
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

    InstallGraph(nodes.get(), header.pointNumber, downloaded ? "download" : "local file");
    snprintf(m_infoBuffer, sizeof(m_infoBuffer), "Using waypoint file by %.32s", header.author);
    m_loadStatus.loadedNodes = g_numWaypoints;
    m_loadStatus.result = "loaded";
    if (downloaded)
        m_loadStatus.downloadResult = "installed";
    return true;
}

void Waypoint::InstallGraph(std::unique_ptr<Path>* nodes, int count, const char* source)
{
    ClearGraph();
    g_numWaypoints = count;
    for (int i = 0; i < count; ++i)
    {
        m_activePaths[i] = nodes[i].release();
        m_waypointDisplayTime[i] = 0.0f;
    }
    m_activeGraphSource = source;
    InitTypes();
    g_botManager->InvalidateWaypointRoutes();
    m_pathDisplayTime = 0.0f;
    m_arrowDisplayTime = 0.0f;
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

bool Waypoint::OwnsEditDraft(edict_t* player) const
{
    return m_editDraft && player != nullptr && m_editDraft->ownerIndex == ENTINDEX(player) &&
        m_editDraft->ownerSerial == player->serialnumber;
}

WaypointDraftStatus Waypoint::GetDraftStatus(edict_t* player) const
{
    if (!OwnsEditDraft(player))
        return {m_editDraft != nullptr, false, 0, false, false, -1, 0, 0, -1, 0};

    const EditDraft& draft = *m_editDraft;
    int placements = 0;
    for (int i = draft.baseCount; i < draft.count; ++i)
        placements += !draft.deleted[i];
    return {true, true, placements,
        draft.historyCursor > 0, draft.historyCursor < draft.history.GetElementNumber(),
        draft.marked, draft.marked >= 0 ? draft.paths[draft.marked].flags : 0,
        static_cast<int>(std::count(draft.selected, draft.selected + draft.count, true)), draft.routeEnd, draft.areaMarks};
}

void Waypoint::CancelEditDraft(edict_t* owner)
{
    if (owner == nullptr || OwnsEditDraft(owner))
        m_editDraft.reset();
}

bool Waypoint::StartEditDraft(edict_t* player)
{
    if (m_editDraft)
    {
        PrintWaypointLine(player, OwnsEditDraft(player) ? "You already have a waypoint draft." :
            "Another admin is editing a waypoint draft.");
        return false;
    }
    if (g_analyzewaypoints || m_paths != m_activePaths)
    {
        PrintWaypointLine(player, "Wait for waypoint analysis to finish before starting a draft.");
        return false;
    }

    std::unique_ptr<EditDraft> draft(new(std::nothrow) EditDraft);
    if (!draft)
    {
        PrintWaypointLine(player, "Could not allocate a waypoint draft.");
        return false;
    }
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        const Path* path = GetActivePath(i);
        if (path == nullptr)
        {
            PrintWaypointLine(player, "Could not copy waypoint #%d into the draft.", i);
            return false;
        }
        draft->paths[i] = *path;
    }
    draft->ownerIndex = ENTINDEX(player);
    draft->ownerSerial = player->serialnumber;
    draft->baseCount = draft->count = g_numWaypoints;
    draft->historyCursor = 0;
    draft->marked = -1;
    m_editDraft = std::move(draft);
    PrintWaypointLine(player, "Waypoint draft started with %d active waypoints.", g_numWaypoints);
    return true;
}

bool Waypoint::GetDraftPlacement(edict_t* player, bool crouched, Vector& origin) const
{
    if (player->v.deadflag != DEAD_NO || !(player->v.health > 0.0f) ||
        !(player->v.flags & FL_ONGROUND) || player->v.movetype != MOVETYPE_WALK)
    {
        PrintWaypointLine(player, "Stand on walkable ground to place or move a draft waypoint.");
        return false;
    }
    origin = GetEntityOrigin(player);
    const bool playerCrouched = (player->v.flags & FL_DUCKING) != 0;
    if (crouched != playerCrouched)
        origin.z += crouched ? -18.0f : 18.0f;
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z))
    {
        PrintWaypointLine(player, "Cannot place a waypoint at an invalid position.");
        return false;
    }
    TraceResult trace{};
    TraceHull(origin, origin, true, crouched ? head_hull : human_hull, player, &trace);
    if (trace.fStartSolid || trace.fAllSolid || trace.flFraction != 1.0f)
    {
        PrintWaypointLine(player, "There is not enough clearance to place a waypoint here.");
        return false;
    }
    return true;
}

bool Waypoint::PlaceDraftWaypoint(edict_t* player)
{
    Vector origin;
    const bool crouched = (player->v.flags & FL_DUCKING) != 0;
    if (!GetDraftPlacement(player, crouched, origin) || !OwnsEditDraft(player))
        return false;
    if (m_editDraft->count >= Const_MaxWaypoints)
    {
        PrintWaypointLine(player, "The waypoint draft has reached its node limit.");
        return false;
    }

    EditDraft& draft = *m_editDraft;
    const uint32 flags = crouched ? WAYPOINT_CROUCH : 0;
    for (int i = 0; i < draft.count; ++i)
    {
        const Path& existing = draft.paths[i];
        if (!draft.deleted[i] && existing.flags == flags && (existing.origin - origin).GetLengthSquared() <= SquaredF(4.0f))
        {
            PrintWaypointLine(player, "Waypoint #%d already covers this position.", i);
            return false;
        }
    }

    const int index = draft.count;
    if (!RecordDraftEdit(player, DraftEdit{}))
        return false;
    Path& path = draft.paths[index];
    path = Path{};
    draft.deleted[index] = false;
    path.origin = origin;
    path.flags = flags;
    std::fill(path.index, path.index + Const_MaxPathIndex, int16{-1});
    ++draft.count;
    PrintWaypointLine(player, "Placed draft waypoint #%d (%.1f, %.1f, %.1f).", index, origin.x, origin.y, origin.z);
    return true;
}

bool Waypoint::RecordDraftEdit(edict_t* player, const DraftEdit& edit)
{
    EditDraft& draft = *m_editDraft;
    constexpr int editLimit = 2 * Const_MaxWaypoints;
    if (draft.historyCursor >= editLimit)
    {
        PrintWaypointLine(player, "Draft edit limit reached. Undo an edit, apply, or discard the draft.");
        return false;
    }
    if (!draft.history.SetAt(draft.historyCursor, edit))
    {
        PrintWaypointLine(player, "Could not record the draft edit.");
        return false;
    }
    ++draft.historyCursor;
    draft.history.RemoveAt(draft.historyCursor, draft.history.GetElementNumber() - draft.historyCursor);
    return true;
}

void Waypoint::ReplayDraftHistory(bool redo)
{
    EditDraft& draft = *m_editDraft;
    const int boundary = redo ? draft.historyCursor : draft.historyCursor - 1;
    const int edits = cmax(1, draft.history[boundary].batchSize);
    for (int i = 0; i < edits; ++i)
    {
        const int index = redo ? draft.historyCursor++ : --draft.historyCursor;
        ReplayDraftEdit(draft.history[index], redo);
    }
}

void Waypoint::ReplayDraftEdit(const DraftEdit& edit, bool redo)
{
    EditDraft& draft = *m_editDraft;
    if (edit.kind == DraftEditKind::Place)
    {
        draft.count += redo ? 1 : -1;
        if (draft.marked >= draft.count)
            draft.marked = -1;
        if (!redo)
        {
            draft.selected[draft.count] = false;
            if (draft.routeEnd >= draft.count)
                draft.routeEnd = -1;
        }
        return;
    }
    if (edit.kind == DraftEditKind::Delete)
    {
        draft.deleted[edit.index] = redo;
        if (redo && draft.marked == edit.index)
            draft.marked = -1;
        if (redo)
        {
            draft.selected[edit.index] = false;
            if (draft.routeEnd == edit.index)
                draft.routeEnd = -1;
        }
        return;
    }
    if (edit.kind == DraftEditKind::Update)
    {
        Path& path = draft.paths[edit.index];
        path.origin = redo ? edit.afterOrigin : edit.beforeOrigin;
        path.flags = redo ? edit.afterFlags : edit.beforeFlags;
        path.radius = redo ? edit.afterRadius : edit.beforeRadius;
        return;
    }
    for (int i = 0; i < edit.linkCount; ++i)
    {
        const DraftLink& link = edit.links[i];
        Path& path = draft.paths[link.source];
        path.index[link.slot] = redo ? link.after : link.before;
        path.connectionFlags[link.slot] = redo ? link.afterFlags : link.beforeFlags;
    }
}

int Waypoint::SelectDraftWaypoint(edict_t* player, const char* argument) const
{
    const EditDraft& draft = *m_editDraft;
    if (!IsNullString(argument))
    {
        char* end = nullptr;
        const long index = strtol(argument, &end, 10);
        return end != argument && *end == '\0' && index >= 0 && index < draft.count && !draft.deleted[index] ?
            static_cast<int>(index) : -1;
    }

    const Vector eye = GetEntityOrigin(player) + player->v.view_ofs;
    MakeVectors(player->v.v_angle);
    const Vector forward = g_pGlobals->v_forward;
    int target = -1;
    float closest = SquaredF(18.0f);
    float nearestAlong = 500.0f;
    for (int i = 0; i < draft.count; ++i)
    {
        if (draft.deleted[i])
            continue;
        const Vector origin = draft.paths[i].origin;
        const Vector offset = origin - eye;
        const float along = offset | forward;
        if (!(along > 0.0f && along <= 500.0f))
            continue;

        const float distance = (offset - forward * along).GetLengthSquared();
        if (!(distance < closest || (target >= 0 && distance == closest && along < nearestAlong)))
            continue;

        TraceResult trace{};
        TraceLine(eye, origin, true, false, player, &trace);
        if (!trace.fStartSolid && !trace.fAllSolid && trace.flFraction == 1.0f)
        {
            target = i;
            closest = distance;
            nearestAlong = along;
        }
    }
    return target;
}

static bool CanWalkDraftLink(const Path& source, const Path& target, edict_t* player)
{
    const auto flags = source.flags | target.flags;
    if (flags & (WAYPOINT_LADDER | WAYPOINT_LIFT))
        return false;

    // Navigation chooses its walking stance from the destination waypoint.
    const bool crouch = (target.flags & WAYPOINT_CROUCH) && !(target.flags & WAYPOINT_CAMP);
    const int hull = crouch ? head_hull : human_hull;
    const Vector lower(0.0f, 0.0f, 18.0f);
    const auto originForHull = [&](const Path& path) {
        const bool originCrouched = (path.flags & WAYPOINT_CROUCH) != 0;
        if (crouch == originCrouched)
            return path.origin;
        return crouch ? path.origin - lower : path.origin + lower;
    };
    const Vector from = originForHull(source);
    const Vector to = originForHull(target);
    const Vector delta = to - from;
    const float length = delta.GetLength();
    if (!(length > 1.0f && length <= 256.0f))
        return false;

    const Vector lift(0.0f, 0.0f, 2.0f);
    TraceResult trace{};
    TraceHull(from + lift, to + lift, true, hull, player, &trace);
    if (trace.fStartSolid || trace.fAllSolid || trace.flFraction != 1.0f)
        return false;

    const int steps = static_cast<int>(std::ceil(length / 16.0f));
    float previousGround = 0.0f;
    for (int i = 0; i <= steps; ++i)
    {
        const Vector sample = from + delta * (static_cast<float>(i) / steps);
        TraceHull(sample + lift, sample - lower, true, hull, player, &trace);
        if (trace.fStartSolid || trace.fAllSolid || !(trace.flFraction >= 0.0f && trace.flFraction < 1.0f) ||
            !(trace.vecPlaneNormal.z >= 0.7f) || !std::isfinite(trace.vecEndPos.z))
            return false;
        if (i > 0 && cabsf(trace.vecEndPos.z - previousGround) > 18.0f)
            return false;
        previousGround = trace.vecEndPos.z;
    }
    return true;
}

static Vector JumpHullOrigin(const Vector& origin, uint32 flags)
{
    return (flags & WAYPOINT_CROUCH) ? origin : origin - Vector(0.0f, 0.0f, 18.0f);
}

static bool DraftTraversalSweep(const Vector& from, const Vector& to, int hull, edict_t* player)
{
    const Vector lift(0.0f, 0.0f, 1.0f);
    TraceResult trace{};
    TraceHull(from + lift, to + lift, true, hull, player, &trace);
    return !trace.fStartSolid && !trace.fAllSolid && trace.flFraction == 1.0f;
}

static bool HasDraftRouteGround(const Path& path, edict_t* player)
{
    TraceResult trace{};
    const Vector origin = path.origin + Vector(0.0f, 0.0f, 2.0f);
    const int hull = (path.flags & WAYPOINT_CROUCH) ? head_hull : human_hull;
    TraceHull(origin, origin, true, hull, player, &trace);
    if (trace.fStartSolid || trace.fAllSolid || trace.flFraction != 1.0f)
        return false;
    TraceHull(origin, origin - Vector(0.0f, 0.0f, 14.0f), true, hull, player, &trace);
    return !trace.fStartSolid && !trace.fAllSolid && trace.flFraction >= 0.0f && trace.flFraction < 1.0f &&
        trace.vecPlaneNormal.z >= 0.7f;
}

static bool FindDraftFloor(const Vector& nearFloor, float rise, float drop, edict_t* player, Vector& floor)
{
    edict_t* world = INDEXENT(0);
    TraceResult trace{};
    TraceLine(nearFloor + Vector(0.0f, 0.0f, rise), nearFloor - Vector(0.0f, 0.0f, drop),
        true, false, player, &trace);
    if (world == nullptr || trace.pHit != world || trace.fStartSolid || trace.fAllSolid ||
        !(trace.flFraction >= 0.0f && trace.flFraction < 1.0f) || !(trace.vecPlaneNormal.z >= 0.7f))
        return false;
    floor = trace.vecEndPos;
    return POINT_CONTENTS(floor + Vector(0.0f, 0.0f, 4.0f)) == CONTENTS_EMPTY;
}

static bool CanJumpDraftLink(const Path& source, const Path& target, edict_t* player)
{
    if ((source.flags | target.flags) & (WAYPOINT_LADDER | WAYPOINT_LIFT))
        return false;
    const Vector from = JumpHullOrigin(source.origin, source.flags);
    const Vector to = JumpHullOrigin(target.origin, target.flags);
    const Vector delta = to - from;
    const float gap = delta.GetLengthSquared2D();
    const float configured = ebot_analyze_max_jump_height.GetFloat();
    const float heightLimit = std::isfinite(configured) && configured > 0.0f ? cminf(configured, 80.0f) : 62.0f;
    if (!(gap >= SquaredF(16.0f) && gap <= SquaredF(250.0f)) || !(delta.z >= -48.0f && delta.z < heightLimit))
        return false;

    if (!HasDraftRouteGround(source, player) || !HasDraftRouteGround(target, player))
        return false;

    // Check a crouched jump arc for clearance. The bot still executes its existing jump movement.
    const float rise = cmaxf(cminf(44.0f, heightLimit), cmaxf(0.0f, delta.z) + 6.0f);
    if (rise > heightLimit)
        return false;
    const float ascent = std::sqrt(rise);
    const float flight = ascent + std::sqrt(rise - delta.z);
    constexpr int steps = 16;
    Vector previous = from;
    for (int i = 1; i <= steps; ++i)
    {
        const float fraction = static_cast<float>(i) / steps;
        Vector point = from + delta * fraction;
        point.z = i == steps ? to.z : from.z + rise - SquaredF(ascent - flight * fraction);
        if (!DraftTraversalSweep(previous, point, head_hull, player))
            return false;
        previous = point;
    }
    return true;
}

static bool CanDropDraftLink(const Path& source, const Path& target, edict_t* player)
{
    if ((source.flags | target.flags) & (WAYPOINT_LADDER | WAYPOINT_LIFT))
        return false;
    const Vector from = JumpHullOrigin(source.origin, source.flags);
    const Vector to = JumpHullOrigin(target.origin, target.flags);
    const Vector delta = to - from;
    const float fall = -delta.z;
    constexpr float maxHorizontal = 112.0f;
    constexpr float maxDrop = 160.0f;
    constexpr float maxImpactSpeed = 520.0f;
    const float gravity = static_cast<float>(engine->GetGravity());
    if (!(fall >= 32.0f && fall <= maxDrop) || !(delta.GetLengthSquared2D() <= SquaredF(maxHorizontal)) ||
        !(gravity > 0.0f && 2.0f * gravity * fall <= SquaredF(maxImpactSpeed)) ||
        !HasDraftRouteGround(source, player) || !HasDraftRouteGround(target, player))
        return false;

    const bool crouched = (target.flags & WAYPOINT_CROUCH) != 0;
    const int hull = crouched ? head_hull : human_hull;
    const Vector stance(0.0f, 0.0f, crouched ? 0.0f : 18.0f);
    for (int step = 1; step <= 4; ++step)
    {
        const Vector lip = from + Vector(delta.x, delta.y, 0.0f) * (static_cast<float>(step) / 4.0f);
        if (DraftTraversalSweep(from + stance, lip + stance, hull, player) &&
            DraftTraversalSweep(lip + stance, to + stance, hull, player))
            return true;
    }
    return false;
}

static bool IsNearLadderBrush(const Vector& point, const edict_t* ladder)
{
    const Vector& minimum = ladder->v.absmin;
    const Vector& maximum = ladder->v.absmax;
    return point.x >= minimum.x - 28.0f && point.x <= maximum.x + 28.0f &&
        point.y >= minimum.y - 28.0f && point.y <= maximum.y + 28.0f &&
        point.z >= minimum.z - 36.0f && point.z <= maximum.z + 36.0f;
}

static bool CanClimbDraftLink(const Path& source, const Path& target, edict_t* player)
{
    const bool fromLadder = (source.flags & WAYPOINT_LADDER) != 0;
    const bool toLadder = (target.flags & WAYPOINT_LADDER) != 0;
    const bool alongLadder = fromLadder && toLadder;
    if ((!fromLadder && !toLadder) || ((source.flags | target.flags) & WAYPOINT_LIFT) ||
        g_engfuncs.pfnFindEntityByString == nullptr)
        return false;

    const Vector stand(0.0f, 0.0f, 18.0f);
    const Vector from = JumpHullOrigin(source.origin, source.flags) + stand;
    const Vector to = JumpHullOrigin(target.origin, target.flags) + stand;
    const Vector delta = to - from;
    if (!(delta.GetLengthSquared2D() <= SquaredF(alongLadder ? 48.0f : 80.0f)) ||
        !(cabsf(delta.z) <= (alongLadder ? 768.0f : 48.0f)))
        return false;
    if (!alongLadder && !HasDraftRouteGround(fromLadder ? target : source, player))
        return false;

    edict_t* ladder = nullptr;
    for (int scan = 0; scan < g_pGlobals->maxEntities; ++scan)
    {
        ladder = FIND_ENTITY_BY_CLASSNAME(ladder, "func_ladder");
        if (FNullEnt(ladder))
            return false;
        if ((!fromLadder || IsNearLadderBrush(from, ladder)) && (!toLadder || IsNearLadderBrush(to, ladder)))
            return DraftTraversalSweep(from, to, human_hull, player);
    }
    return false;
}

static const char* DraftTraversalName(uint16 flags)
{
    switch (flags)
    {
    case 0: return "walk";
    case PATHFLAG_JUMP: return "jump";
    case PATHFLAG_DROP: return "drop";
    case PATHFLAG_LADDER: return "ladder";
    default: return "special traversal";
    }
}

static bool CheckDraftTraversal(const Path& source, const Path& target, uint16 flags, edict_t* player)
{
    switch (flags)
    {
    case 0: return CanWalkDraftLink(source, target, player);
    case PATHFLAG_JUMP: return CanJumpDraftLink(source, target, player);
    case PATHFLAG_DROP: return CanDropDraftLink(source, target, player);
    case PATHFLAG_LADDER: return CanClimbDraftLink(source, target, player);
    default: return false;
    }
}

int Waypoint::FindDraftLinkSlot(const Path& path, const bool* deleted)
{
    const auto* end = path.index + Const_MaxPathIndex;
    const auto* free = std::find_if(path.index, end, [&](int index) { return index < 0 || deleted[index]; });
    return free == end ? -1 : static_cast<int>(free - path.index);
}

bool Waypoint::EditDraftLink(edict_t* player, int target, bool bothWays, bool disconnect)
{
    EditDraft& draft = *m_editDraft;
    const int from = draft.marked;
    if (from == target)
    {
        PrintWaypointLine(player, "Choose a waypoint other than the marked one.");
        return false;
    }

    DraftEdit edit{};
    edit.kind = DraftEditKind::Links;
    const int sources[] = {from, target};
    const int targets[] = {target, from};
    for (int direction = 0; direction < (bothWays ? 2 : 1); ++direction)
    {
        const int source = sources[direction];
        const int destination = targets[direction];
        const Path& path = draft.paths[source];
        if (disconnect)
        {
            for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
                if (path.index[slot] == destination)
                    edit.links[edit.linkCount++] = {source, slot, path.index[slot], -1, path.connectionFlags[slot], 0};
            continue;
        }

        const auto* end = path.index + Const_MaxPathIndex;
        if (std::find(path.index, end, destination) != end)
            continue;
        const int slot = FindDraftLinkSlot(path, draft.deleted);
        if (slot < 0)
        {
            PrintWaypointLine(player, "Waypoint #%d has no free outgoing link slot.", source);
            return false;
        }
        const auto& other = draft.paths[destination];
        const bool climb = ((path.flags | other.flags) & WAYPOINT_LADDER) &&
            CanClimbDraftLink(path, other, player);
        if (!climb && !CanWalkDraftLink(path, other, player))
        {
            PrintWaypointLine(player, "Cannot walk from #%d to #%d. Check clearance, ground, or spacing.", source, destination);
            return false;
        }
        edit.links[edit.linkCount++] = {source, slot, path.index[slot], static_cast<int16>(destination),
            path.connectionFlags[slot], static_cast<uint16>(climb ? PATHFLAG_LADDER : 0)};
    }
    if (edit.linkCount == 0)
    {
        PrintWaypointLine(player, disconnect ? "No matching draft links to disconnect." : "Those draft links already exist.");
        return false;
    }
    if (!RecordDraftEdit(player, edit))
        return false;
    ReplayDraftEdit(edit, true);
    PrintWaypointLine(player, "%s #%d %s #%d in the draft.", disconnect ? "Disconnected" : "Connected",
        from, bothWays ? "<->" : "->", target);
    return true;
}

bool Waypoint::PreviewDraftRoutes(edict_t* player, int target)
{
    const EditDraft& draft = *m_editDraft;
    if (draft.count <= 0 || draft.count > Const_MaxWaypoints || draft.marked < 0 || draft.marked >= draft.count ||
        target < 0 || target >= draft.count)
        return false;
    if (target == draft.marked)
    {
        PrintWaypointLine(player, "Choose a different waypoint for the route end.");
        return false;
    }

    std::unique_ptr<int[]> workspace(new(std::nothrow) int[2 * draft.count]);
    if (!workspace)
    {
        PrintWaypointLine(player, "Could not allocate the route preview workspace.");
        return false;
    }
    int* parent = workspace.get();
    int* queue = parent + draft.count;
    const auto preview = [&](int start, int end, bool reverse) {
        std::fill(parent, parent + draft.count, -1);
        parent[start] = start;
        queue[0] = start;
        int size = 1;
        for (int cursor = 0; cursor < size && parent[end] < 0; ++cursor)
        {
            const int index = queue[cursor];
            if (index < 0 || index >= draft.count || index >= Const_MaxWaypoints)
                return false;
            for (const int next : draft.paths[index].index)
            {
                if (next < 0 || next >= draft.count || draft.deleted[next] || parent[next] >= 0)
                    continue;
                parent[next] = index;
                queue[size++] = next;
            }
        }
        if (parent[end] < 0)
        {
            PrintWaypointLine(player, "No directed draft route from #%d to #%d.", start, end);
            return false;
        }

        int hops = 0;
        int blocked = 0;
        int unverified = 0;
        int jumps = 0;
        int drops = 0;
        int ladders = 0;
        int count = 0;
        for (int index = end; index != start; index = parent[index])
        {
            if (index < 0 || index >= draft.count || count >= draft.count)
                return false;
            queue[count++] = index;
        }
        for (int i = count - 1; i >= 0; --i)
        {
            const int from = parent[queue[i]];
            const int to = queue[i];
            const Path& source = draft.paths[from];
            const Path& destination = draft.paths[to];
            const auto* slot = std::find(source.index, source.index + Const_MaxPathIndex, to);
            if (slot == source.index + Const_MaxPathIndex)
                return false;
            const uint16 flags = source.connectionFlags[slot - source.index];
            jumps += flags == PATHFLAG_JUMP;
            drops += flags == PATHFLAG_DROP;
            ladders += flags == PATHFLAG_LADDER;
            constexpr int checkLimit = 128;
            const bool checked = hops < checkLimit && (flags == 0 || flags == PATHFLAG_JUMP ||
                flags == PATHFLAG_DROP || flags == PATHFLAG_LADDER);
            const bool clear = checked && CheckDraftTraversal(source, destination, flags, player);
            if (!checked)
                ++unverified;
            else if (!clear)
                ++blocked;
            if (hops < 32 && g_sendMessage && g_modelIndexArrow > 0)
            {
                const Vector lift(0.0f, 0.0f, reverse ? 12.0f : 4.0f);
                const Color color = !checked ? Color(205, 205, 205, 255) : !clear ? Color(255, 64, 64, 255) :
                    reverse ? Color(255, 182, 64, 255) : Color(64, 210, 255, 255);
                engine->DrawLine(player, source.origin + lift, destination.origin + lift, color, 6, 0, 0, 35, LINE_ARROW);
            }
            if ((!checked || !clear || flags != 0) && hops < 32)
                PrintWaypointLine(player, "#%d -> #%d: %s (%s).", from, to, DraftTraversalName(flags),
                    !checked ? "unchecked" : clear ? "clear" : "blocked");
            ++hops;
        }
        PrintWaypointLine(player, "Route #%d -> #%d: %d links, %d jumps, %d drops, %d ladder links, %d blocked, %d unchecked.",
            start, end, hops, jumps, drops, ladders, blocked, unverified);
        return true;
    };
    const bool forward = preview(draft.marked, target, false);
    const bool backward = preview(target, draft.marked, true);
    return forward || backward;
}

WaypointRouteStatus Waypoint::GetRouteStatus(edict_t* player) const
{
    if (!OwnsEditDraft(player))
        return {WaypointRouteState::Idle, 0, false, false, false};
    const RouteRecording& route = m_editDraft->route;
    return {route.state, route.count, route.plan != nullptr,
        route.state == WaypointRouteState::Paused && route.count < RouteRecording::SampleLimit,
        route.state == WaypointRouteState::Ready && route.traversals.GetElementNumber() > 0};
}

edict_t* Waypoint::GetRouteRecorderPlayer() const
{
    if (!m_editDraft || m_editDraft->route.state != WaypointRouteState::Recording)
        return nullptr;
    edict_t* player = INDEXENT(m_editDraft->ownerIndex);
    return OwnsEditDraft(player) ? player : nullptr;
}

bool Waypoint::GetRouteSample(edict_t* player, RouteSample& sample)
{
    if (!IsValidPlayer(player) || player->v.deadflag != DEAD_NO || !(player->v.health > 0.0f) ||
        !(player->v.flags & FL_ONGROUND) || player->v.movetype != MOVETYPE_WALK || player->v.waterlevel >= 2)
        return false;
    sample.origin = GetEntityOrigin(player);
    sample.flags = (player->v.flags & FL_DUCKING) ? WAYPOINT_CROUCH : 0;
    sample.startsSegment = false;
    sample.traversal = -1;
    return std::isfinite(sample.origin.x) && std::isfinite(sample.origin.y) && std::isfinite(sample.origin.z);
}

void Waypoint::AddRouteSample(RouteRecording& route, const RouteSample& sample)
{
    if (route.count >= RouteRecording::SampleLimit)
        return;
    if (route.count > 0 && !sample.startsSegment && sample.traversal < 0)
    {
        const RouteSample& previous = route.samples[route.count - 1];
        if (previous.flags == sample.flags && (sample.origin - previous.origin).GetLengthSquared() <= 1.0f)
            return;
    }
    route.samples[route.count++] = sample;
}

void Waypoint::EndRouteSegment(RouteRecording& route)
{
    if (route.observing)
        AddRouteSample(route, route.last);
    route.observing = false;
    route.jumpPressed = false;
    route.pending.kind = TraversalKind::Walk;
}

bool Waypoint::CaptureTraversalFrame(RecordedTraversal& pending, edict_t* player, float now, bool landed)
{
    const auto flags = (player->v.flags & FL_DUCKING) ? WAYPOINT_CROUCH : 0;
    Vector point = JumpHullOrigin(GetEntityOrigin(player), flags);
    const bool ladder = pending.kind == TraversalKind::Ladder;
    if (ladder)
        point.z += 18.0f;
    const float elapsed = now - pending.observedAt;
    if (!(elapsed >= 0.0f && elapsed <= 0.25f) || !(now - pending.startedAt <= (ladder ? 3.5f : 1.25f)) ||
        !((point - pending.lastPosition).GetLengthSquared() <= SquaredF(cmaxf(48.0f, elapsed * 1024.0f))))
        return false;
    if (landed || (ladder && pending.count == 1) ||
        (point - pending.points[pending.count - 1]).GetLengthSquared() >= SquaredF(ladder ? 12.0f : 8.0f))
    {
        if (pending.count >= RecordedTraversal::PointLimit)
            return false;
        pending.points[pending.count++] = point;
    }
    pending.lastPosition = point;
    pending.observedAt = now;
    return true;
}

bool Waypoint::CompleteRecordedTraversal(RouteRecording& route, RouteSample& landing, edict_t* player)
{
    const RecordedTraversal& pending = route.pending;
    if (route.count >= RouteRecording::SampleLimit || pending.count < 3)
        return false;
    const Vector delta = pending.points[pending.count - 1] - pending.points[0];
    switch (pending.kind)
    {
    case TraversalKind::Jump:
        if (!(delta.GetLengthSquared2D() >= SquaredF(16.0f) && delta.GetLengthSquared2D() <= SquaredF(250.0f)) ||
            !(delta.z >= -48.0f))
            return false;
        break;
    case TraversalKind::Ladder:
        if (pending.count < 4 || cabsf(pending.points[pending.count - 2].z - pending.points[1].z) < 24.0f)
            return false;
        break;
    case TraversalKind::Drop:
        if (!(delta.z <= -32.0f && delta.z >= -160.0f) || !(player->v.health >= pending.health))
            return false;
        break;
    case TraversalKind::Walk:
        return false;
    }
    if (!route.traversals.Push(pending))
        return false;
    landing.traversal = route.traversals.GetElementNumber() - 1;
    return true;
}

void Waypoint::SampleWaypointRoute(edict_t* player, bool authorized)
{
    if (!OwnsEditDraft(player) || m_editDraft->route.state != WaypointRouteState::Recording)
        return;
    RouteRecording& route = m_editDraft->route;
    if (!authorized)
    {
        EndRouteSegment(route);
        route.state = WaypointRouteState::Paused;
        return;
    }
    const float now = engine->GetTime();
    RouteSample sample{};
    const bool grounded = GetRouteSample(player, sample);
    if (!grounded)
    {
        const bool eligible = IsValidPlayer(player) && player->v.deadflag == DEAD_NO && player->v.health > 0.0f &&
            player->v.waterlevel < 2;
        const bool climbing = eligible && player->v.movetype == MOVETYPE_FLY;
        const bool airborne = eligible && player->v.movetype == MOVETYPE_WALK && !(player->v.flags & FL_ONGROUND);
        RecordedTraversal& pending = route.pending;
        const float elapsed = now - route.observedAt;
        TraversalKind kind = TraversalKind::Walk;
        if (climbing)
            kind = TraversalKind::Ladder;
        else if (airborne && (route.jumpPressed || (player->v.button & IN_JUMP)) && player->v.velocity.z > 0.0f)
            kind = TraversalKind::Jump;
        else if (airborne && player->v.velocity.z <= 0.0f)
            kind = TraversalKind::Drop;
        if (pending.kind == TraversalKind::Walk && kind != TraversalKind::Walk && route.observing &&
            elapsed >= 0.0f && elapsed <= 0.25f && route.count < RouteRecording::SampleLimit - 1)
        {
            AddRouteSample(route, route.last);
            pending = RecordedTraversal{};
            pending.kind = kind;
            pending.takeoff = route.count - 1;
            const RouteSample& start = route.samples[pending.takeoff];
            pending.lastPosition = JumpHullOrigin(start.origin, start.flags);
            if (kind == TraversalKind::Ladder)
                pending.lastPosition.z += 18.0f;
            pending.points[pending.count++] = pending.lastPosition;
            pending.startedAt = pending.observedAt = route.observedAt;
            pending.health = player->v.health;
            route.observing = false;
        }
        if (pending.kind == TraversalKind::Ladder && airborne && now - pending.observedAt <= 0.25f)
            return; // Brief airborne transition from top rung to the landing.
        const bool onTraversal = pending.kind == TraversalKind::Ladder ? climbing :
            pending.kind != TraversalKind::Walk && airborne;
        if (!onTraversal || !CaptureTraversalFrame(pending, player, now, false))
            EndRouteSegment(route);
        return;
    }

    if (route.pending.kind != TraversalKind::Walk)
    {
        const bool complete = CaptureTraversalFrame(route.pending, player, now, true) &&
            CompleteRecordedTraversal(route, sample, player);
        route.pending.kind = TraversalKind::Walk;
        route.observing = complete;
        route.observedAt = now;
        route.last = sample;
    }
    const float elapsed = now - route.observedAt;
    if (route.observing && (!(elapsed >= 0.0f && elapsed <= 0.25f) ||
        (sample.origin - route.last.origin).GetLengthSquared() > SquaredF(cmaxf(48.0f, 1024.0f * elapsed))))
        EndRouteSegment(route);

    sample.startsSegment = !route.observing;
    if (sample.startsSegment || sample.traversal >= 0 || route.last.flags != sample.flags ||
        (sample.origin - route.samples[route.count - 1].origin).GetLengthSquared() >= SquaredF(20.0f))
        AddRouteSample(route, sample);
    route.last = sample;
    route.last.startsSegment = false;
    route.last.traversal = -1;
    route.observing = true;
    route.jumpPressed = (player->v.button & IN_JUMP) != 0;
    route.observedAt = now;
    if (route.count >= RouteRecording::SampleLimit)
    {
        EndRouteSegment(route);
        route.state = WaypointRouteState::Paused;
        PrintWaypointLine(player, "Route sampling limit reached. Finish or discard the recording.");
    }
}

std::unique_ptr<Waypoint::RoutePlan> Waypoint::BuildRoutePlan(edict_t* player)
{
    EditDraft& draft = *m_editDraft;
    RouteRecording& route = draft.route;
    std::unique_ptr<RoutePlan> plan(new(std::nothrow) RoutePlan);
    if (plan)
        plan->paths.reset(new(std::nothrow) Path[Const_MaxWaypoints]);
    if (!plan || !plan->paths)
    {
        PrintWaypointLine(player, "Could not allocate a route preview.");
        return nullptr;
    }
    Path* paths = plan->paths.get();
    std::copy(draft.paths, draft.paths + draft.count, paths);
    plan->count = draft.count;
    plan->addedLinks = 0;
    plan->jumpLegs = 0;
    plan->ladderLegs = 0;
    plan->dropLegs = 0;

    const auto samplePath = [&](int sample) {
        Path path{};
        path.origin = route.samples[sample].origin;
        path.flags = route.samples[sample].flags;
        std::fill(path.index, path.index + Const_MaxPathIndex, int16{-1});
        return path;
    };
    const auto resolve = [&](const Path& path, float reuseRadius) {
        int nearest = -1;
        float distance = SquaredF(reuseRadius);
        for (int i = 0; i < plan->count; ++i)
        {
            const Path& candidate = paths[i];
            if (draft.deleted[i] || (candidate.flags & WAYPOINT_LIFT) ||
                ((candidate.flags ^ path.flags) & (WAYPOINT_CROUCH | WAYPOINT_LADDER)) ||
                cabsf(candidate.origin.z - path.origin.z) > 12.0f)
                continue;
            const float separation = (candidate.origin - path.origin).GetLengthSquared();
            if (separation <= distance && (separation <= 1.0f ||
                (CanWalkDraftLink(path, candidate, player) && CanWalkDraftLink(candidate, path, player))))
            {
                distance = separation;
                nearest = i;
            }
        }
        if (nearest >= 0)
            return nearest;
        if (plan->count >= Const_MaxWaypoints || !plan->edits.Push(DraftEdit{}))
            return -1;
        paths[plan->count] = path;
        return plan->count++;
    };

    edict_t* world = INDEXENT(0);
    for (int start = 0; start < route.count;)
    {
        int end = start + 1;
        while (end < route.count && !route.samples[end].startsSegment)
            ++end;
        const int last = end - 1;
        if (last == start)
        {
            start = end;
            continue;
        }

        const int previousCount = plan->count;
        const int previousEdits = plan->edits.GetElementNumber();
        const int previousLegs = plan->legs.GetElementNumber();
        int from = resolve(samplePath(start), route.samples[start + 1].traversal >= 0 ? 1.0f : 40.0f);
        if (from < 0)
        {
            PrintWaypointLine(player, "Could not add the start of a recorded segment to the draft.");
            return nullptr;
        }
        for (int anchor = start; anchor < last;)
        {
            const Path origin = samplePath(anchor);
            const Vector forward = (route.samples[anchor + 1].origin - origin.origin).Normalize();
            const Vector side(-forward.y * 32.0f, forward.x * 32.0f, 0.0f);
            const bool open = world != nullptr && origin.flags == 0 && side.GetLengthSquared() > 1.0f &&
                HasClearLevelWalk(origin.origin, origin.origin + side, world, player) &&
                HasClearLevelWalk(origin.origin, origin.origin - side, world, player);
            const float spacing = open ? 144.0f : 72.0f;
            int next = anchor + 1;
            while (next < last)
            {
                const RouteSample& before = route.samples[next - 1];
                const RouteSample& current = route.samples[next];
                const RouteSample& after = route.samples[next + 1];
                const Vector in = current.origin - before.origin;
                const Vector out = after.origin - current.origin;
                if (before.flags != current.flags || current.flags != after.flags ||
                    current.traversal >= 0 || after.traversal >= 0 ||
                    cabsf(out.z) > 12.0f || (in.Normalize() | out.Normalize()) < 0.82f ||
                    (after.origin - origin.origin).GetLengthSquared() > SquaredF(spacing))
                    break;
                ++next;
            }
            while (next > anchor + 1 && route.samples[next].traversal < 0 && !CanWalkDraftLink(origin, samplePath(next), player))
                --next;

            const int traversalIndex = route.samples[next].traversal;
            const RecordedTraversal* traversal = traversalIndex >= 0 ? &route.traversals[traversalIndex] : nullptr;
            const auto kind = traversal ? traversal->kind : TraversalKind::Walk;
            const bool nextIsTakeoff = next < last && route.samples[next + 1].traversal >= 0;
            const int to = resolve(samplePath(next), traversal || nextIsTakeoff ? 1.0f : next == last ? 40.0f : 16.0f);
            if (to < 0)
            {
                PrintWaypointLine(player, "Could not add a recorded waypoint to the draft.");
                return nullptr;
            }
            anchor = next;
            if (from == to)
                continue;
            DraftEdit edit{};
            edit.kind = DraftEditKind::Links;
            const auto addLink = [&](int source, int target, uint16 flags, bool required) {
                Path& path = paths[source];
                auto* limit = path.index + Const_MaxPathIndex;
                const auto* existing = std::find(path.index, limit, target);
                if (existing != limit)
                    return flags == 0 || path.connectionFlags[existing - path.index] == flags ||
                        (flags == PATHFLAG_LADDER && path.connectionFlags[existing - path.index] == 0);
                const int slot = FindDraftLinkSlot(path, draft.deleted);
                if (slot < 0)
                    return !required;
                edit.links[edit.linkCount++] = {source, slot, path.index[slot], static_cast<int16>(target),
                    path.connectionFlags[slot], flags};
                path.index[slot] = static_cast<int16>(target);
                path.connectionFlags[slot] = flags;
                return true;
            };
            if (kind == TraversalKind::Ladder)
            {
                Path body = samplePath(next);
                body.flags = WAYPOINT_LADDER;
                body.origin = traversal->points[1];
                const int mount = resolve(body, 1.0f);
                body.origin = traversal->points[traversal->count - 2];
                const int dismount = resolve(body, 1.0f);
                if (mount < 0 || dismount < 0 || mount == dismount)
                {
                    PrintWaypointLine(player, "Could not place both ladder anchors.");
                    return nullptr;
                }
                const int chain[] = {from, mount, dismount, to};
                for (int i = 1; i < ARRAYSIZE_HLSDK(chain); ++i)
                {
                    const int a = chain[i - 1];
                    const int b = chain[i];
                    if (!CanClimbDraftLink(paths[a], paths[b], player) || !addLink(a, b, PATHFLAG_LADDER, true))
                    {
                        PrintWaypointLine(player, "Recorded ladder segment #%d -> #%d has a blocked or invalid mount, climb, or exit.", a, b);
                        return nullptr;
                    }
                    if (CanClimbDraftLink(paths[b], paths[a], player))
                        addLink(b, a, PATHFLAG_LADDER, false);
                }
            }
            else
            {
                uint16 flags = 0;
                if (traversal)
                {
                    const bool jump = kind == TraversalKind::Jump;
                    flags = jump ? PATHFLAG_JUMP : PATHFLAG_DROP;
                    bool clear = jump ? CanJumpDraftLink(paths[from], paths[to], player) :
                        CanDropDraftLink(paths[from], paths[to], player);
                    const bool crouch = jump || (paths[to].flags & WAYPOINT_CROUCH);
                    const Vector stance(0.0f, 0.0f, crouch ? 0.0f : 18.0f);
                    for (int i = 1; clear && i < traversal->count; ++i)
                        clear = DraftTraversalSweep(traversal->points[i - 1] + stance, traversal->points[i] + stance,
                            crouch ? head_hull : human_hull, player);
                    if (!clear)
                    {
                        PrintWaypointLine(player, "Recorded %s #%d -> #%d lacks clearance or exceeds the %s limits.",
                            jump ? "jump" : "drop", from, to, jump ? "jump" : "drop");
                        return nullptr;
                    }
                }
                else if (!CanWalkDraftLink(paths[from], paths[to], player))
                {
                    PrintWaypointLine(player, "Recorded leg #%d -> #%d is blocked. Record a clearer route or split the segment.", from, to);
                    return nullptr;
                }
                if (!addLink(from, to, flags, true))
                {
                    PrintWaypointLine(player, "Waypoint #%d has no compatible outgoing slot for this link to #%d.", from, to);
                    return nullptr;
                }
                if (!traversal && CanWalkDraftLink(paths[to], paths[from], player))
                    addLink(to, from, 0, false);
            }
            if ((edit.linkCount != 0 && !plan->edits.Push(edit)) || !plan->legs.Push(RouteLeg{from, to, traversalIndex}))
            {
                PrintWaypointLine(player, "Could not store the recorded route preview.");
                return nullptr;
            }
            plan->addedLinks += edit.linkCount;
            plan->jumpLegs += kind == TraversalKind::Jump;
            plan->dropLegs += kind == TraversalKind::Drop;
            plan->ladderLegs += kind == TraversalKind::Ladder;
            from = to;
        }
        if (plan->legs.GetElementNumber() == previousLegs)
        {
            plan->count = previousCount;
            plan->edits.RemoveAt(previousEdits, plan->edits.GetElementNumber() - previousEdits);
        }
        start = end;
    }
    if (plan->legs.IsEmpty())
    {
        PrintWaypointLine(player, "The recording has no route legs to accept. Record more movement.");
        return nullptr;
    }
    return plan;
}

bool Waypoint::ShowRoutePlan(edict_t* player)
{
    EditDraft& draft = *m_editDraft;
    RoutePlan& plan = *draft.route.plan;
    constexpr int displayLimit = 24;
    PrintWaypointLine(player, "Route preview: %d legs, %d new waypoints, %d new directed links. Showing up to %d beams.",
        plan.legs.GetElementNumber(), plan.count - draft.count, plan.addedLinks, displayLimit);
    if (plan.jumpLegs > 0)
        PrintWaypointLine(player, "%d recorded one-way jump links. Jump arcs are shown in amber.", plan.jumpLegs);
    if (plan.ladderLegs > 0)
        PrintWaypointLine(player, "%d recorded ladders. Ladder routes are shown in green.", plan.ladderLegs);
    if (plan.dropLegs > 0)
        PrintWaypointLine(player, "%d recorded one-way drops. Drop routes are shown in magenta.", plan.dropLegs);
    if (g_sendMessage && g_modelIndexArrow > 0)
    {
        int displayed = 0;
        for (int i = 0; i < plan.legs.GetElementNumber() && displayed < displayLimit; ++i)
        {
            const RouteLeg& leg = plan.legs[i];
            if (leg.traversal < 0)
                continue;
            const RecordedTraversal& traversal = draft.route.traversals[leg.traversal];
            const Color color = traversal.kind == TraversalKind::Ladder ? Color(90, 255, 110, 255) :
                traversal.kind == TraversalKind::Drop ? Color(255, 100, 220, 255) : Color(255, 192, 60, 255);
            for (int step = 1; step <= 4 && displayed < displayLimit; ++step)
            {
                const int first = (step - 1) * (traversal.count - 1) / 4;
                const int last = step * (traversal.count - 1) / 4;
                if (first != last)
                {
                    engine->DrawLine(player, traversal.points[first], traversal.points[last],
                        color, 5, 0, 0, 35, LINE_ARROW);
                    ++displayed;
                }
            }
        }
        for (int i = 0; i < plan.legs.GetElementNumber() && displayed < displayLimit; ++i)
        {
            const RouteLeg& leg = plan.legs[i];
            if (leg.traversal >= 0)
                continue;
            engine->DrawLine(player, plan.paths[leg.from].origin, plan.paths[leg.to].origin,
                Color(80, 220, 255, 255), 5, 0, 0, 35, LINE_ARROW);
            ++displayed;
        }
    }
    return true;
}

bool Waypoint::RetryRecordedTraversal(edict_t* player)
{
    RouteRecording& route = m_editDraft->route;
    const int index = route.traversals.GetElementNumber() - 1;
    const RecordedTraversal& last = route.traversals[index];
    const int takeoffIndex = last.takeoff;
    const char* label = last.kind == TraversalKind::Ladder ? "ladder approach" :
        last.kind == TraversalKind::Drop ? "drop ledge" : "jump takeoff";
    const RouteSample takeoff = route.samples[takeoffIndex];
    RouteSample current{};
    if (!GetRouteSample(player, current) || current.flags != takeoff.flags ||
        (current.origin - takeoff.origin).GetLengthSquared() > SquaredF(24.0f))
    {
        PrintWaypointLine(player, "Return to the last %s at (%.1f, %.1f, %.1f) to retry it.",
            label, takeoff.origin.x, takeoff.origin.y, takeoff.origin.z);
        return false;
    }
    route.count = takeoffIndex + 1;
    route.traversals.RemoveAt(index);
    route.plan.reset();
    route.state = WaypointRouteState::Recording;
    route.observedAt = engine->GetTime();
    route.last = takeoff;
    route.last.startsSegment = false;
    route.last.traversal = -1;
    route.observing = true;
    route.jumpPressed = false;
    route.pending.kind = TraversalKind::Walk;
    PrintWaypointLine(player, "Retrying from the last %s. The route up to that point is kept.", label);
    return true;
}

bool Waypoint::AcceptRoutePlan(edict_t* player)
{
    EditDraft& draft = *m_editDraft;
    RoutePlan& plan = *draft.route.plan;
    if (plan.edits.IsEmpty())
    {
        draft.route = RouteRecording{};
        PrintWaypointLine(player, "The draft already covers this route.");
        return true;
    }
    if (!CommitDraftPlan(player, plan))
        return false;
    draft.route = RouteRecording{};
    PrintWaypointLine(player, "Accepted the route as one draft edit. Review and apply the draft to publish it.");
    return true;
}

bool Waypoint::CommitDraftPlan(edict_t* player, DraftPlan& plan)
{
    EditDraft& draft = *m_editDraft;
    const int count = plan.edits.GetElementNumber();
    if (count == 0)
        return false;
    if (count > 2 * Const_MaxWaypoints - draft.historyCursor)
    {
        PrintWaypointLine(player, "The proposed changes would exceed the draft edit limit.");
        return false;
    }
    plan.edits[0].batchSize = count;
    plan.edits[count - 1].batchSize = count;
    if (!draft.history.InsertAt(draft.historyCursor, plan.edits))
    {
        PrintWaypointLine(player, "Could not add the proposed changes to the draft history.");
        return false;
    }
    const int start = draft.historyCursor;
    const int finish = start + count;
    draft.history.RemoveAt(finish, draft.history.GetElementNumber() - finish);
    if (plan.count > draft.count)
        std::copy(plan.paths.get() + draft.count, plan.paths.get() + plan.count, draft.paths + draft.count);
    ReplayDraftHistory(true);
    return true;
}

bool Waypoint::PerformRouteAction(edict_t* player, WaypointRouteAction action)
{
    if (!IsValidPlayer(player) || (player->v.flags & FL_FAKECLIENT))
    {
        PrintWaypointLine(player, "Use ebot wp record from an in-game admin console.");
        return false;
    }
    if (action == WaypointRouteAction::Start && !m_editDraft)
    {
        RouteSample sample{};
        if (!GetRouteSample(player, sample))
        {
            PrintWaypointLine(player, "Stand on walkable ground before starting a route recording.");
            return false;
        }
        if (!StartEditDraft(player))
            return false;
    }
    if (!OwnsEditDraft(player))
    {
        PrintWaypointLine(player, "Only the waypoint draft owner can record a route.");
        return false;
    }

    RouteRecording& route = m_editDraft->route;
    if ((m_editDraft->fill.plan || m_editDraft->optimization) && action == WaypointRouteAction::Start)
    {
        PrintWaypointLine(player, "Accept or discard the pending fill or optimization before recording a route.");
        return false;
    }
    switch (action)
    {
    case WaypointRouteAction::Start:
    case WaypointRouteAction::Resume:
    {
        const bool start = action == WaypointRouteAction::Start;
        if ((start && route.state != WaypointRouteState::Idle) ||
            (!start && (route.state != WaypointRouteState::Paused || route.count >= RouteRecording::SampleLimit)))
            break;
        RouteSample sample{};
        if (!GetRouteSample(player, sample))
        {
            PrintWaypointLine(player, "Stand on walkable ground to record a route.");
            return false;
        }
        route.state = WaypointRouteState::Recording;
        SampleWaypointRoute(player, true);
        PrintWaypointLine(player, start ? "Route recording started." : "Route recording resumed on a new segment.");
        return true;
    }
    case WaypointRouteAction::Pause:
        if (route.state != WaypointRouteState::Recording)
            break;
        EndRouteSegment(route);
        route.state = WaypointRouteState::Paused;
        PrintWaypointLine(player, "Route recording paused.");
        return true;
    case WaypointRouteAction::Finish:
        if (route.state != WaypointRouteState::Recording && route.state != WaypointRouteState::Paused)
            break;
        if (route.state == WaypointRouteState::Recording)
            SampleWaypointRoute(player, true);
        EndRouteSegment(route);
        route.state = WaypointRouteState::Ready;
        route.plan = BuildRoutePlan(player);
        return route.plan && ShowRoutePlan(player);
    case WaypointRouteAction::Preview:
        if (route.state != WaypointRouteState::Ready)
            break;
        if (!route.plan)
            route.plan = BuildRoutePlan(player);
        return route.plan && ShowRoutePlan(player);
    case WaypointRouteAction::Accept:
        if (route.state == WaypointRouteState::Ready && route.plan)
            return AcceptRoutePlan(player);
        break;
    case WaypointRouteAction::Discard:
        if (route.state == WaypointRouteState::Idle)
            break;
        route = RouteRecording{};
        PrintWaypointLine(player, "Route recording discarded.");
        return true;
    case WaypointRouteAction::RetryTraversal:
        if (route.state == WaypointRouteState::Ready && !route.traversals.IsEmpty())
            return RetryRecordedTraversal(player);
        break;
    }
    PrintWaypointLine(player, "That action is unavailable in the current recording state.");
    return false;
}

static constexpr float FillGridSpacing = 32.0f;
static constexpr float FillHeightMargin = 24.0f;
static constexpr int FillBlocked = -1;
static constexpr int FillAllocationFailed = -2;

static bool PointInBounds(const Vector& minimum, const Vector& maximum, const Vector& point)
{
    return point.x >= minimum.x && point.x <= maximum.x && point.y >= minimum.y && point.y <= maximum.y &&
        point.z >= minimum.z && point.z <= maximum.z;
}

bool Waypoint::GetDraftAimFloor(edict_t* player, Vector& floor)
{
    if (player->v.deadflag != DEAD_NO || !(player->v.health > 0.0f))
        return false;
    const Vector eye = GetEntityOrigin(player) + player->v.view_ofs;
    MakeVectors(player->v.v_angle);
    TraceResult trace{};
    TraceLine(eye, eye + g_pGlobals->v_forward * 2048.0f, true, false, player, &trace);
    const edict_t* world = INDEXENT(0);
    floor = trace.vecEndPos;
    return world != nullptr && trace.pHit == world && !trace.fStartSolid && !trace.fAllSolid &&
        trace.flFraction >= 0.0f && trace.flFraction < 1.0f && trace.vecPlaneNormal.z >= 0.7f &&
        cabsf(floor.x) <= 32768.0f && cabsf(floor.y) <= 32768.0f && cabsf(floor.z) <= 32768.0f;
}

bool Waypoint::MarkDraftAreaCorner(edict_t* player)
{
    Vector corner;
    if (!GetDraftAimFloor(player, corner))
    {
        PrintWaypointLine(player, "Aim at a solid map floor to mark an area corner.");
        return false;
    }
    if (!OwnsEditDraft(player))
        return false;
    EditDraft& draft = *m_editDraft;
    if (draft.areaMarks == 2)
        draft.areaMarks = 0;
    draft.areaCorners[draft.areaMarks++] = corner;
    PrintWaypointLine(player, "Marked area corner %d of 2 at (%.1f, %.1f, %.1f).",
        draft.areaMarks, corner.x, corner.y, corner.z);
    if (g_sendMessage && g_modelIndexLaser > 0)
        engine->DrawLine(player, corner, corner + Vector(0.0f, 0.0f, 32.0f),
            Color(80, 220, 255, 255), 6, 0, 0, 30, LINE_SIMPLE);
    return true;
}

bool Waypoint::UseDraftArea(edict_t* player, bool floorOnly, bool select)
{
    EditDraft& draft = *m_editDraft;
    if (draft.areaMarks != 2)
    {
        PrintWaypointLine(player, "Mark two opposite corners first.");
        return false;
    }
    const Vector& a = draft.areaCorners[0];
    const Vector& b = draft.areaCorners[1];
    constexpr float floorTolerance = 18.0f;
    constexpr float boxTolerance = 4.0f;
    const Vector minimum(cminf(a.x, b.x), cminf(a.y, b.y),
        floorOnly ? a.z - floorTolerance : cminf(a.z, b.z) - boxTolerance);
    const Vector maximum(cmaxf(a.x, b.x), cmaxf(a.y, b.y),
        floorOnly ? a.z + floorTolerance : cmaxf(a.z, b.z) + boxTolerance);
    if (minimum.x == maximum.x || minimum.y == maximum.y)
    {
        PrintWaypointLine(player, "The corners must span an area in both horizontal directions.");
        return false;
    }

    int matches = 0;
    for (int i = 0; i < draft.count; ++i)
    {
        const Path& path = draft.paths[i];
        const float hullHeight = (path.flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f;
        const bool inside = !draft.deleted[i] &&
            PointInBounds(minimum, maximum, path.origin - Vector(0.0f, 0.0f, hullHeight));
        matches += inside;
        if (select)
            draft.selected[i] = inside;
    }
    PrintWaypointLine(player, select ? "Selected %d waypoints in the %s." : "%d waypoints in the %s.",
        matches, floorOnly ? "area around the first corner's floor" : "marked box");
    if (g_sendMessage && g_modelIndexLaser > 0)
    {
        const Vector bottom[] = {minimum, Vector(maximum.x, minimum.y, minimum.z),
            Vector(maximum.x, maximum.y, minimum.z), Vector(minimum.x, maximum.y, minimum.z)};
        const Vector height(0.0f, 0.0f, maximum.z - minimum.z);
        const Color color(80, 220, 255, 255);
        for (int i = 0; i < 4; ++i)
        {
            const Vector& from = bottom[i];
            const Vector& to = bottom[(i + 1) % 4];
            engine->DrawLine(player, from, to, color, 4, 0, 0, 30, LINE_SIMPLE);
            engine->DrawLine(player, from + height, to + height, color, 4, 0, 0, 30, LINE_SIMPLE);
            engine->DrawLine(player, from, from + height, color, 4, 0, 0, 30, LINE_SIMPLE);
        }
    }
    return true;
}

bool Waypoint::SampleFillFloor(edict_t* player, const Vector& floor, Path& path)
{
    const Vector above(0.0f, 0.0f, 4.0f);
    if (POINT_CONTENTS(floor + above) != CONTENTS_EMPTY)
        return false;

    path = Path{};
    std::fill(path.index, path.index + Const_MaxPathIndex, int16{-1});
    path.origin = floor + Vector(0.0f, 0.0f, 36.0f);
    if (HasDraftRouteGround(path, player))
        return true;
    path.origin.z -= 18.0f;
    path.flags = WAYPOINT_CROUCH;
    return HasDraftRouteGround(path, player);
}

bool Waypoint::PrepareDraftWalkPair(edict_t* player, const Path* paths, const bool* deleted, int from, int to, DraftEdit& edit)
{
    if (from == to)
        return true;
    if (!CanWalkDraftLink(paths[from], paths[to], player) || !CanWalkDraftLink(paths[to], paths[from], player))
        return false;

    edit.kind = DraftEditKind::Links;
    const int nodes[] = {from, to};
    for (int direction = 0; direction < 2; ++direction)
    {
        const int source = nodes[direction];
        const int target = nodes[1 - direction];
        const Path& path = paths[source];
        const auto* end = path.index + Const_MaxPathIndex;
        const auto* existing = std::find(path.index, end, target);
        if (existing != end)
        {
            if (path.connectionFlags[existing - path.index] != 0)
                return false;
            continue;
        }
        const int slot = FindDraftLinkSlot(path, deleted);
        if (slot < 0)
            return false;
        edit.links[edit.linkCount++] = {source, slot, path.index[slot], static_cast<int16>(target),
            path.connectionFlags[slot], 0};
    }
    return true;
}

bool Waypoint::StageDraftLinks(DraftPlan& plan, const DraftEdit& edit)
{
    if (edit.linkCount == 0)
        return true;
    if (!plan.edits.Push(edit))
        return false;
    for (int i = 0; i < edit.linkCount; ++i)
    {
        const DraftLink& link = edit.links[i];
        Path& source = plan.paths[link.source];
        source.index[link.slot] = link.after;
        source.connectionFlags[link.slot] = link.afterFlags;
    }
    plan.addedLinks += edit.linkCount;
    return true;
}

bool Waypoint::BridgeDraftWaypoints(edict_t* player, int target)
{
    const EditDraft& draft = *m_editDraft;
    const int start = draft.marked;
    const auto floorOf = [](const Path& path) {
        return path.origin - Vector(0.0f, 0.0f, (path.flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f);
    };
    const Vector from = floorOf(draft.paths[start]);
    const Vector delta = floorOf(draft.paths[target]) - from;
    const float length = delta.GetLength();
    if (!(length > 1.0f && length <= 768.0f))
    {
        PrintWaypointLine(player, "A walking bridge needs different endpoints within 768 units.");
        return false;
    }
    const int legs = static_cast<int>(std::ceil(length / 96.0f));
    if (legs - 1 > Const_MaxWaypoints - draft.count)
    {
        PrintWaypointLine(player, "The bridge would exceed the waypoint limit.");
        return false;
    }

    DraftPlan plan{};
    plan.count = draft.count;
    plan.paths.reset(new(std::nothrow) Path[draft.count + legs - 1]);
    if (!plan.paths)
    {
        PrintWaypointLine(player, "Could not allocate the bridge workspace.");
        return false;
    }
    std::copy(draft.paths, draft.paths + draft.count, plan.paths.get());
    int previous = start;
    for (int step = 1; step <= legs; ++step)
    {
        int next = target;
        if (step < legs)
        {
            Vector floor;
            const Vector expected = from + delta * (static_cast<float>(step) / static_cast<float>(legs));
            next = plan.count;
            if (!FindDraftFloor(expected, 24.0f, 32.0f, player, floor) ||
                !SampleFillFloor(player, floor, plan.paths[next]))
            {
                PrintWaypointLine(player, "Bridge step %d has no supported walking position.", step);
                return false;
            }
            if (!plan.edits.Push(DraftEdit{}))
            {
                PrintWaypointLine(player, "Could not stage the bridge.");
                return false;
            }
            ++plan.count;
        }
        DraftEdit links{};
        if (!PrepareDraftWalkPair(player, plan.paths.get(), draft.deleted, previous, next, links))
        {
            PrintWaypointLine(player, "Bridge segment %d needs a clear two-way walk and available link slots.", step);
            return false;
        }
        if (!StageDraftLinks(plan, links))
        {
            PrintWaypointLine(player, "Could not stage the bridge links.");
            return false;
        }
        previous = next;
    }
    if (plan.edits.IsEmpty())
    {
        PrintWaypointLine(player, "The endpoints already have a two-way walking link.");
        return false;
    }
    if (!CommitDraftPlan(player, plan))
        return false;
    PrintWaypointLine(player, "Bridged #%d and #%d with %d intermediate waypoints in one draft edit.", start, target, legs - 1);
    return true;
}

int Waypoint::StageFillCell(edict_t* player, FillPlan& plan, const Path& sample, int parent, float reuse)
{
    int nearest = -1;
    float nearestDistance = SquaredF(reuse);
    for (int i = 0; i < plan.count; ++i)
    {
        const Path& existing = plan.paths[i];
        const Vector floor = existing.origin - Vector(0.0f, 0.0f, (existing.flags & WAYPOINT_CROUCH) ? 18.0f : 36.0f);
        if (m_editDraft->deleted[i] || (existing.flags & (WAYPOINT_LADDER | WAYPOINT_LIFT | WAYPOINT_JUMP)) ||
            ((existing.flags ^ sample.flags) & WAYPOINT_CROUCH) ||
            !PointInBounds(plan.minimum, plan.maximum, floor) ||
            cabsf(existing.origin.z - sample.origin.z) > 12.0f)
            continue;
        const float distance = (existing.origin - sample.origin).GetLengthSquared();
        if (distance <= nearestDistance)
        {
            nearest = i;
            nearestDistance = distance;
        }
    }

    if (nearest >= 0)
    {
        const Path& candidate = plan.paths[nearest];
        const bool walkable = nearestDistance <= 1.0f ||
            (CanWalkDraftLink(sample, candidate, player) && CanWalkDraftLink(candidate, sample, player));
        DraftEdit links{};
        if (walkable && (parent < 0 || PrepareDraftWalkPair(player, plan.paths.get(), m_editDraft->deleted, parent, nearest, links)))
            return StageDraftLinks(plan, links) ? nearest : FillAllocationFailed;
        if (nearestDistance <= SquaredF(4.0f))
            return FillBlocked;
    }
    if (plan.count >= Const_MaxWaypoints)
    {
        plan.capacityLimited = true;
        return FillBlocked;
    }

    const int index = plan.count;
    plan.paths[index] = sample;
    DraftEdit links{};
    if (parent >= 0 && !PrepareDraftWalkPair(player, plan.paths.get(), m_editDraft->deleted, parent, index, links))
        return FillBlocked;
    if (!plan.edits.Push(DraftEdit{}) || !StageDraftLinks(plan, links))
        return FillAllocationFailed;
    ++plan.count;
    return index;
}

bool Waypoint::StartFillPreview(edict_t* player, const Vector& seed)
{
    EditDraft& draft = *m_editDraft;
    FillSelection& fill = draft.fill;
    const Vector& a = fill.corners[0];
    const Vector& b = fill.corners[1];
    const Vector minimum(cminf(a.x, b.x), cminf(a.y, b.y), cminf(a.z, b.z) - FillHeightMargin);
    const Vector maximum(cmaxf(a.x, b.x), cmaxf(a.y, b.y), cmaxf(a.z, b.z) + FillHeightMargin);
    const float maxSpan = FillGridSpacing * (FillPlan::AxisLimit - 1);
    const Vector size = maximum - minimum;
    if (size.x < FillGridSpacing || size.y < FillGridSpacing || size.x > maxSpan || size.y > maxSpan)
    {
        PrintWaypointLine(player, "Mark opposite corners with sides between %.0f and %.0f units.", FillGridSpacing, maxSpan);
        return false;
    }
    if (!PointInBounds(minimum, maximum, seed))
    {
        PrintWaypointLine(player, "Aim at a walkable floor inside the marked area.");
        return false;
    }
    Path path{};
    if (!SampleFillFloor(player, seed, path))
    {
        PrintWaypointLine(player, "The seed has no supported standing or crouching position.");
        return false;
    }

    std::unique_ptr<FillPlan> plan(new(std::nothrow) FillPlan);
    if (plan)
        plan->paths.reset(new(std::nothrow) Path[Const_MaxWaypoints]);
    if (!plan || !plan->paths)
    {
        PrintWaypointLine(player, "Could not allocate the waypoint fill preview.");
        return false;
    }
    plan->seed = seed;
    plan->minimum = minimum;
    plan->maximum = maximum;
    plan->firstX = static_cast<int>(std::ceil((minimum.x - seed.x) / FillGridSpacing));
    plan->firstY = static_cast<int>(std::ceil((minimum.y - seed.y) / FillGridSpacing));
    plan->width = static_cast<int>(std::floor((maximum.x - seed.x) / FillGridSpacing)) - plan->firstX + 1;
    plan->height = static_cast<int>(std::floor((maximum.y - seed.y) / FillGridSpacing)) - plan->firstY + 1;
    if (plan->width < 1 || plan->width > FillPlan::AxisLimit || plan->height < 1 || plan->height > FillPlan::AxisLimit)
        return false;
    plan->count = draft.count;
    plan->addedLinks = 0;
    std::copy(draft.paths, draft.paths + draft.count, plan->paths.get());

    const int origin = -plan->firstY * plan->width - plan->firstX;
    const int anchor = StageFillCell(player, *plan, path, -1, 32.0f);
    if (anchor < 0)
    {
        PrintWaypointLine(player, "Could not place or reuse a waypoint at the fill seed.");
        return false;
    }
    plan->cells[origin].sample = path;
    plan->cells[origin].floor = seed.z;
    plan->cells[origin].anchor = anchor;
    plan->queue[plan->visited++] = origin;
    fill.plan = std::move(plan);
    PrintWaypointLine(player, "Building the waypoint fill preview.");
    return true;
}

WaypointFillStatus Waypoint::GetFillStatus(edict_t* player) const
{
    if (!OwnsEditDraft(player))
        return {0, false, false, false};
    const FillSelection& fill = m_editDraft->fill;
    const FillPlan* plan = fill.plan.get();
    return {fill.count, plan && plan->building, plan && !plan->building,
        plan && !plan->building && plan->edits.GetElementNumber() > 0};
}

edict_t* Waypoint::GetFillPlayer() const
{
    if (!m_editDraft || !m_editDraft->fill.plan || !m_editDraft->fill.plan->building)
        return nullptr;
    edict_t* player = INDEXENT(m_editDraft->ownerIndex);
    return OwnsEditDraft(player) ? player : nullptr;
}

bool Waypoint::AdvanceFill(edict_t* player, bool authorized)
{
    if (!OwnsEditDraft(player) || !m_editDraft->fill.plan || !m_editDraft->fill.plan->building)
        return false;
    if (!authorized)
    {
        m_editDraft->fill.plan.reset();
        return true;
    }
    FillPlan& plan = *m_editDraft->fill.plan;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
    edict_t* world = INDEXENT(0);
    constexpr int directions[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int processed = 0; processed < 4 && plan.cursor < plan.visited; ++processed)
    {
        const int current = plan.queue[plan.cursor++];
        const FillCell& cell = plan.cells[current];
        const int x = current % plan.width;
        const int y = current / plan.width;
        bool open = world != nullptr && !(cell.sample.flags & WAYPOINT_CROUCH);
        for (const auto& direction : directions)
        {
            const Vector offset(direction[0] * 28.0f, direction[1] * 28.0f, 0.0f);
            if (open)
                open = HasClearLevelWalk(cell.sample.origin, cell.sample.origin + offset, world, player);
        }
        for (const auto& direction : directions)
        {
            for (int stride = open ? 2 : 1; stride > 0; --stride)
            {
                const int nextX = x + direction[0] * stride;
                const int nextY = y + direction[1] * stride;
                if (nextX < 0 || nextX >= plan.width || nextY < 0 || nextY >= plan.height)
                    continue;
                const int next = nextY * plan.width + nextX;
                FillCell& target = plan.cells[next];
                int anchor = target.anchor;
                if (anchor < 0)
                {
                    const Vector probe(plan.seed.x + (plan.firstX + nextX) * FillGridSpacing,
                        plan.seed.y + (plan.firstY + nextY) * FillGridSpacing, cell.floor);
                    TraceResult floor{};
                    TraceLine(probe + Vector(0.0f, 0.0f, 18.0f), probe - Vector(0.0f, 0.0f, 22.0f),
                        true, false, player, &floor);
                    if (floor.pHit != world || world == nullptr || floor.fStartSolid || floor.fAllSolid ||
                        !(floor.flFraction >= 0.0f && floor.flFraction < 1.0f) || !(floor.vecPlaneNormal.z >= 0.7f) ||
                        !PointInBounds(plan.minimum, plan.maximum, floor.vecEndPos))
                        continue;
                    Path sample{};
                    if (!SampleFillFloor(player, floor.vecEndPos, sample) ||
                        !CanWalkDraftLink(cell.sample, sample, player) || !CanWalkDraftLink(sample, cell.sample, player))
                        continue;
                    anchor = StageFillCell(player, plan, sample, cell.anchor, stride == 2 ? 32.0f : 20.0f);
                    if (anchor >= 0)
                    {
                        target.sample = sample;
                        target.floor = floor.vecEndPos.z;
                        target.anchor = anchor;
                        plan.queue[plan.visited++] = next;
                    }
                }
                else
                {
                    if (cabsf(cell.floor - target.floor) > 22.0f)
                        continue;
                    DraftEdit links{};
                    if (!PrepareDraftWalkPair(player, plan.paths.get(), m_editDraft->deleted, cell.anchor, anchor, links))
                        continue;
                    if (!StageDraftLinks(plan, links))
                        anchor = FillAllocationFailed;
                }
                if (anchor == FillAllocationFailed)
                {
                    m_editDraft->fill.plan.reset();
                    PrintWaypointLine(player, "Fill preview ran out of memory. The draft is unchanged.");
                    return true;
                }
                if (anchor >= 0)
                    break;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline)
            break;
    }
    if (plan.cursor < plan.visited)
        return false;
    if (plan.visited == 1 && plan.addedLinks == 0)
    {
        plan.count = m_editDraft->count;
        plan.edits.RemoveAt(0, plan.edits.GetElementNumber());
    }
    plan.building = false;
    ShowFillPreview(player);
    return true;
}

bool Waypoint::ShowFillPreview(edict_t* player)
{
    const EditDraft& draft = *m_editDraft;
    FillPlan& plan = *draft.fill.plan;
    PrintWaypointLine(player, "Fill preview: %d reachable cells, %d new waypoints, %d new directed links.",
        plan.visited, plan.count - draft.count, plan.addedLinks);
    if (plan.capacityLimited)
        PrintWaypointLine(player, "The waypoint limit left part of the area without new points.");

    if (g_sendMessage && g_modelIndexArrow > 0)
    {
        constexpr int displayLimit = 20;
        int beams = 0;
        for (int i = 0; i < plan.edits.GetElementNumber() && beams < displayLimit; ++i)
        {
            const DraftEdit& edit = plan.edits[i];
            if (edit.linkCount == 0)
                continue;
            const DraftLink& link = edit.links[0];
            engine->DrawLine(player, plan.paths[link.source].origin, plan.paths[link.after].origin,
                Color(80, 255, 180, 255), 5, 0, 0, 35, LINE_ARROW);
            ++beams;
        }
    }
    return true;
}

bool Waypoint::PerformFillAction(edict_t* player, WaypointFillAction action)
{
    if (!IsValidPlayer(player) || (player->v.flags & FL_FAKECLIENT))
    {
        PrintWaypointLine(player, "Use ebot wp fill from an in-game admin console.");
        return false;
    }
    Vector aimedFloor;
    if (action == WaypointFillAction::Mark || action == WaypointFillAction::Seed)
    {
        if (!GetDraftAimFloor(player, aimedFloor))
        {
            PrintWaypointLine(player, "Aim at a solid map floor for this fill action.");
            return false;
        }
    }
    if (!m_editDraft && action == WaypointFillAction::Mark && !StartEditDraft(player))
        return false;
    if (!OwnsEditDraft(player))
    {
        PrintWaypointLine(player, "Only the waypoint draft owner can fill an area. Mark a corner to start a draft.");
        return false;
    }
    if (m_editDraft->route.state != WaypointRouteState::Idle || m_editDraft->optimization)
    {
        PrintWaypointLine(player, "Accept or discard the pending route or optimization before filling an area.");
        return false;
    }
    FillSelection& fill = m_editDraft->fill;
    switch (action)
    {
    case WaypointFillAction::Mark:
        fill.plan.reset();
        if (fill.count == 2)
            fill.count = 0;
        fill.corners[fill.count++] = aimedFloor;
        PrintWaypointLine(player, fill.count == 1 ? "First fill corner marked. Mark the opposite corner." :
            "Fill area marked. Aim inside it to choose the seed.");
        if (g_sendMessage && g_modelIndexLaser > 0)
            engine->DrawLine(player, aimedFloor, aimedFloor + Vector(0.0f, 0.0f, 32.0f),
                Color(80, 255, 180, 255), 6, 0, 0, 25, LINE_SIMPLE);
        return true;
    case WaypointFillAction::Seed:
        if (fill.count == 2)
            return StartFillPreview(player, aimedFloor);
        PrintWaypointLine(player, "Mark two opposite corners before seeding the fill.");
        return false;
    case WaypointFillAction::Preview:
        if (fill.plan && !fill.plan->building)
            return ShowFillPreview(player);
        break;
    case WaypointFillAction::Accept:
        if (fill.plan && !fill.plan->building && !fill.plan->edits.IsEmpty())
        {
            if (!CommitDraftPlan(player, *fill.plan))
                return false;
            fill = FillSelection{};
            PrintWaypointLine(player, "Accepted the fill as one draft edit. Review and apply the draft to publish it.");
            return true;
        }
        break;
    case WaypointFillAction::Discard:
        fill = FillSelection{};
        PrintWaypointLine(player, "Waypoint fill discarded.");
        return true;
    }
    PrintWaypointLine(player, "That action is unavailable in the current fill state.");
    return false;
}

const char* Waypoint::GetOptimizationPassName(WaypointOptimizationPass pass)
{
    switch (pass)
    {
    case WaypointOptimizationPass::Open: return "open";
    case WaypointOptimizationPass::Corridor: return "corridor";
    case WaypointOptimizationPass::Duplicates: return "duplicates";
    case WaypointOptimizationPass::Radius: return "radius";
    case WaypointOptimizationPass::Links: return "links";
    case WaypointOptimizationPass::All: return "all";
    }
    return "";
}

WaypointOptimizationStatus Waypoint::GetOptimizationStatus(edict_t* player) const
{
    if (!OwnsEditDraft(player) || !m_editDraft->optimization)
        return {false, false, 0, 0.0f, 0, false, false};
    const OptimizationPlan& plan = *m_editDraft->optimization;
    return {plan.building, !plan.building, plan.removals, plan.maxDetour,
        plan.changes.GetElementNumber(), !m_editDraft->optimization->edits.IsEmpty(), plan.selection != nullptr};
}

bool Waypoint::GetOptimizationChange(edict_t* player, int row, WaypointOptimizationChange& change) const
{
    if (!OwnsEditDraft(player) || !m_editDraft->optimization || m_editDraft->optimization->building)
        return false;
    return m_editDraft->optimization->changes.GetAt(row, change);
}

edict_t* Waypoint::GetOptimizationPlayer() const
{
    if (!m_editDraft || !m_editDraft->optimization || !m_editDraft->optimization->building)
        return nullptr;
    edict_t* player = INDEXENT(m_editDraft->ownerIndex);
    return OwnsEditDraft(player) ? player : nullptr;
}

bool Waypoint::StartOptimizationPreview(edict_t* player, const char* passArgument, bool selectedOnly)
{
    if (g_analyzewaypoints || m_paths != m_activePaths)
    {
        PrintWaypointLine(player, "Wait for waypoint analysis to finish before optimizing.");
        return false;
    }
    auto pass = WaypointOptimizationPass::Open;
    if (!IsNullString(passArgument))
    {
        int i = 0;
        const int last = static_cast<int>(WaypointOptimizationPass::All);
        while (i <= last && cstricmp(passArgument, GetOptimizationPassName(static_cast<WaypointOptimizationPass>(i))) != 0)
            ++i;
        if (i > last)
        {
            PrintWaypointLine(player, "Choose open, corridor, duplicates, radius, links, or all.");
            return false;
        }
        pass = static_cast<WaypointOptimizationPass>(i);
    }
    EditDraft& draft = *m_editDraft;
    if (selectedOnly && std::find(draft.selected, draft.selected + draft.count, true) == draft.selected + draft.count)
    {
        PrintWaypointLine(player, "Select waypoints before starting a selection-only optimizer pass.");
        return false;
    }
    std::unique_ptr<OptimizationPlan> plan(new(std::nothrow) OptimizationPlan);
    if (!plan)
    {
        PrintWaypointLine(player, "Could not allocate the optimizer preview.");
        return false;
    }
    plan->count = draft.count;
    plan->pass = pass;
    plan->stage = pass == WaypointOptimizationPass::All ? WaypointOptimizationPass::Open : pass;
    plan->paths.reset(new(std::nothrow) Path[draft.count]);
    if (!plan->paths)
    {
        PrintWaypointLine(player, "Could not allocate the optimizer workspace.");
        return false;
    }
    if (selectedOnly)
    {
        plan->selection.reset(new(std::nothrow) bool[draft.count]);
        if (!plan->selection)
        {
            PrintWaypointLine(player, "Could not copy the waypoint selection.");
            return false;
        }
        std::copy(draft.selected, draft.selected + draft.count, plan->selection.get());
    }
    std::copy(draft.paths, draft.paths + draft.count, plan->paths.get());
    std::copy(draft.deleted, draft.deleted + draft.count, plan->remove);
    ProtectOpenGroundLinks(draft.count, plan->protectedLinks, [&](int index) -> const Path* {
        return index >= 0 && index < draft.count && !draft.deleted[index] ? &draft.paths[index] : nullptr;
    });
    std::copy(plan->protectedLinks, plan->protectedLinks + draft.count, plan->keep);
    draft.optimization = std::move(plan);
    PrintWaypointLine(player, "Building the %s optimizer preview for %s.",
        GetOptimizationPassName(pass), selectedOnly ? "the selected waypoints" : "the whole draft");
    return true;
}

bool Waypoint::StageOptimizationRemoval(edict_t* player, OptimizationPlan& plan, int index, bool duplicates)
{
    const Path& candidate = plan.paths[index];
    if (plan.keep[index] || !IsOrdinaryWalkWaypoint(candidate))
        return true;

    int neighbors[Const_MaxPathIndex];
    int count = 0;
    int retained = -1;
    float nearest = SquaredF(12.0f);
    const auto considerDuplicate = [&](int next) {
        if (next < 0 || next == index || plan.remove[next] || !IsOrdinaryWalkWaypoint(plan.paths[next]))
            return;
        const Vector offset = plan.paths[next].origin - candidate.origin;
        const float distance = offset.GetLengthSquared();
        if (distance <= nearest && cabsf(offset.z) <= 4.0f)
        {
            nearest = distance;
            retained = next;
        }
    };
    for (const int next : candidate.index)
    {
        if (next < 0 || plan.remove[next])
            continue;
        const Path& path = plan.paths[next];
        if (!IsOrdinaryWalkWaypoint(path) || cabsf(path.origin.z - candidate.origin.z) > 4.0f ||
            std::find(neighbors, neighbors + count, next) != neighbors + count)
            return true;
        neighbors[count++] = next;
        if (duplicates)
            considerDuplicate(next);
    }
    if (duplicates)
    {
        // Points can overlap without a direct link between them. A shared walking
        // neighbor gives a local candidate without merging separate route networks.
        if (retained < 0)
            for (int i = 0; i < count; ++i)
                for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
                    if (plan.paths[neighbors[i]].connectionFlags[slot] == 0)
                        considerDuplicate(plan.paths[neighbors[i]].index[slot]);
        if (retained < 0 || !HasDraftRouteGround(candidate, player) || !HasDraftRouteGround(plan.paths[retained], player) ||
            (nearest > 1.0f && !HasClearLevelWalk(candidate.origin, plan.paths[retained].origin, INDEXENT(0), player)))
            return true;
    }
    else
    {
        if (count != 2)
            return true;
        const Vector first = plan.paths[neighbors[0]].origin - candidate.origin;
        const Vector second = plan.paths[neighbors[1]].origin - candidate.origin;
        if (first.GetLengthSquared() < SquaredF(12.0f) || second.GetLengthSquared() < SquaredF(12.0f) ||
            (first.Normalize() | second.Normalize()) > -0.985f)
            return true;
        retained = neighbors[0];
        const Vector& from = plan.paths[retained].origin;
        const Vector& to = plan.paths[neighbors[1]].origin;
        if ((to - from).GetLengthSquared() > SquaredF(144.0f) || !HasClearLevelWalk(from, to, INDEXENT(0), player))
            return true;
    }

    DraftEdit replacement{};
    replacement.kind = DraftEditKind::Links;
    const Path original = plan.paths[retained];
    plan.remove[index] = true;
    bool canReplace = true;
    for (int i = 0; i < count && canReplace; ++i)
    {
        if (neighbors[i] == retained)
            continue;
        DraftEdit pair{};
        canReplace = PrepareDraftWalkPair(player, plan.paths.get(), plan.remove, retained, neighbors[i], pair);
        if (!canReplace)
            break;
        for (int j = 0; j < pair.linkCount; ++j)
        {
            const DraftLink& link = pair.links[j];
            replacement.links[replacement.linkCount++] = link;
            if (link.source == retained)
            {
                plan.paths[retained].index[link.slot] = link.after;
                plan.paths[retained].connectionFlags[link.slot] = link.afterFlags;
            }
        }
    }
    plan.paths[retained] = original;
    if (!canReplace)
    {
        plan.remove[index] = false;
        return true;
    }

    float detour = 0.0f;
    for (int i = 0; i < count; ++i)
        for (int j = i + 1; j < count; ++j)
        {
            const Vector a = plan.paths[neighbors[i]].origin;
            const Vector b = plan.paths[neighbors[j]].origin;
            const float before = (a - candidate.origin).GetLength() + (b - candidate.origin).GetLength();
            const float after = (a - original.origin).GetLength() + (b - original.origin).GetLength();
            detour = cmaxf(detour, after - before);
        }
    DraftEdit removal{};
    removal.kind = DraftEditKind::Delete;
    removal.index = index;
    if (!StageDraftLinks(plan, replacement) || !plan.edits.Push(removal) ||
        !plan.changes.Push(WaypointOptimizationChange{index, retained, detour, WaypointOptimizationChangeKind::Remove}))
        return false;
    for (int i = 0; i < count; ++i)
        plan.keep[neighbors[i]] = true;
    plan.keep[retained] = true;
    ++plan.removals;
    plan.maxDetour = cmaxf(plan.maxDetour, detour);
    return true;
}

bool Waypoint::StageOptimizationRadius(edict_t* player, OptimizationPlan& plan, int index)
{
    Path& path = plan.paths[index];
    edict_t* world = INDEXENT(0);
    if (world == nullptr || plan.protectedLinks[index] || !IsOrdinaryWalkWaypoint(path))
        return true;
    float limit = 64.0f;
    bool linked = false;
    for (const int next : path.index)
    {
        if (next < 0 || plan.remove[next])
            continue;
        linked = true;
        limit = cminf(limit, (plan.paths[next].origin - path.origin).GetLength() * 0.5f);
    }
    if (!linked)
        return true;
    for (const int radius : {64, 48, 32, 16, 8})
    {
        if (radius > limit || radius <= path.radius)
            continue;
        bool clear = true;
        // Navigation chooses targets in a square, so check the corners and the floor between them.
        for (int y = -radius; y <= radius && clear; y += 16)
        {
            const float x = static_cast<float>(radius);
            const float row = static_cast<float>(y);
            const Vector from = path.origin + Vector(-x, row, 0.0f);
            const Vector to = path.origin + Vector(x, row, 0.0f);
            clear = HasClearLevelWalk(path.origin, from, world, player) &&
                HasClearLevelWalk(from, to, world, player);
        }
        if (!clear)
            continue;
        DraftEdit edit = MakeDraftUpdate(index, path);
        edit.afterRadius = static_cast<uint8_t>(radius);
        if (!plan.edits.Push(edit) || !plan.changes.Push(WaypointOptimizationChange{index, path.radius,
                static_cast<float>(radius), WaypointOptimizationChangeKind::Radius}))
            return false;
        path.radius = edit.afterRadius;
        break;
    }
    return true;
}

bool Waypoint::InspectOptimizationLinks(edict_t* player, OptimizationPlan& plan, int index)
{
    const Path& from = plan.paths[index];
    constexpr uint32 traversalFlags = WAYPOINT_LADDER | WAYPOINT_LIFT | WAYPOINT_JUMP;
    for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
    {
        const int next = from.index[slot];
        if (next < 0 || plan.remove[next] || from.connectionFlags[slot] != 0)
            continue;
        const Path& to = plan.paths[next];
        const Vector offset = to.origin - from.origin;
        if (((from.flags | to.flags) & traversalFlags) || offset.GetLengthSquared() > SquaredF(256.0f))
            continue;
        if (!CanWalkDraftLink(from, to, player))
        {
            if (!plan.changes.Push(WaypointOptimizationChange{index, next, 0.0f, WaypointOptimizationChangeKind::BlockedLink}))
                return false;
        }
        else if (cabsf(offset.z) <= 4.0f && FindDraftLinkSlot(to, plan.remove) >= 0 &&
            std::find(to.index, to.index + Const_MaxPathIndex, index) == to.index + Const_MaxPathIndex &&
            CanWalkDraftLink(to, from, player))
        {
            if (!plan.changes.Push(WaypointOptimizationChange{next, index, 0.0f, WaypointOptimizationChangeKind::MissingReverse}))
                return false;
        }
    }
    return true;
}

bool Waypoint::AdvanceOptimization(edict_t* player, bool authorized)
{
    if (!OwnsEditDraft(player) || !m_editDraft->optimization || !m_editDraft->optimization->building)
        return false;
    EditDraft& draft = *m_editDraft;
    if (!authorized)
    {
        draft.optimization.reset();
        return true;
    }
    OptimizationPlan& plan = *draft.optimization;
    const auto getNode = [&](int index) -> const Path* {
        return index >= 0 && index < plan.count && !plan.remove[index] ? &plan.paths[index] : nullptr;
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
    for (int visits = 0; visits < 24 && plan.cursor < plan.count; ++visits)
    {
        const int index = plan.cursor++;
        bool staged = true;
        if (!plan.remove[index] && (!plan.selection || plan.selection[index]))
        {
            switch (plan.stage)
            {
            case WaypointOptimizationPass::Open:
            {
                OpenWaypointChoice choice;
                if (plan.keep[index] || !FindRedundantOpenWaypoint(index, getNode, player, true, choice))
                    break;
                DraftEdit edit{};
                edit.kind = DraftEditKind::Delete;
                edit.index = index;
                staged = plan.edits.Push(edit) && plan.changes.Push(WaypointOptimizationChange{index, choice.retained,
                    choice.detour, WaypointOptimizationChangeKind::Remove});
                plan.remove[index] = true;
                for (int i = 0; i < choice.count; ++i)
                    plan.keep[choice.neighbors[i]] = true;
                ++plan.removals;
                plan.maxDetour = cmaxf(plan.maxDetour, choice.detour);
                break;
            }
            case WaypointOptimizationPass::Corridor:
            case WaypointOptimizationPass::Duplicates:
                staged = StageOptimizationRemoval(player, plan, index, plan.stage == WaypointOptimizationPass::Duplicates);
                break;
            case WaypointOptimizationPass::Radius:
                staged = StageOptimizationRadius(player, plan, index);
                break;
            case WaypointOptimizationPass::Links:
                staged = InspectOptimizationLinks(player, plan, index);
                break;
            case WaypointOptimizationPass::All:
                break;
            }
        }
        if (!staged)
        {
            draft.optimization.reset();
            PrintWaypointLine(player, "Optimizer preview ran out of memory. The draft is unchanged.");
            return true;
        }
        if (std::chrono::steady_clock::now() >= deadline)
            break;
    }
    if (plan.cursor < plan.count)
        return false;
    if (plan.pass == WaypointOptimizationPass::All && plan.stage != WaypointOptimizationPass::Links)
    {
        plan.stage = static_cast<WaypointOptimizationPass>(static_cast<int>(plan.stage) + 1);
        plan.cursor = 0;
        return false;
    }
    plan.building = false;
    ShowOptimizationPreview(player, nullptr);
    return true;
}

bool Waypoint::ShowOptimizationPreview(edict_t* player, const char* pageArgument)
{
    EditDraft& draft = *m_editDraft;
    OptimizationPlan& plan = *draft.optimization;
    const int count = plan.changes.GetElementNumber();
    const int pages = cmax(1, (count + WaypointOptimizationPageSize - 1) / WaypointOptimizationPageSize);
    long page = 1;
    if (!IsNullString(pageArgument))
    {
        char* end = nullptr;
        page = strtol(pageArgument, &end, 10);
        if (end == pageArgument || *end != '\0' || page < 1 || page > pages)
        {
            PrintWaypointLine(player, "Choose an optimizer preview page from 1 to %d.", pages);
            return false;
        }
    }
    const int start = (static_cast<int>(page) - 1) * WaypointOptimizationPageSize;
    for (int i = start; i < cmin(start + WaypointOptimizationPageSize, count); ++i)
    {
        const WaypointOptimizationChange& change = plan.changes[i];
        const bool isLink = change.kind == WaypointOptimizationChangeKind::BlockedLink ||
            change.kind == WaypointOptimizationChangeKind::MissingReverse;
        switch (change.kind)
        {
        case WaypointOptimizationChangeKind::Remove:
            PrintWaypointLine(player, "Remove #%d, keep nearby #%d. Longest added local detour: %.1f units.",
                change.index, change.target, change.value);
            break;
        case WaypointOptimizationChangeKind::Radius:
            PrintWaypointLine(player, "Waypoint #%d radius %d -> %.0f.", change.index, change.target, change.value);
            break;
        case WaypointOptimizationChangeKind::BlockedLink:
            PrintWaypointLine(player, "Review #%d -> #%d. The link failed the walking check.", change.index, change.target);
            break;
        case WaypointOptimizationChangeKind::MissingReverse:
            PrintWaypointLine(player, "Review missing reverse #%d -> #%d. Both directions pass the walking check.",
                change.index, change.target);
            break;
        }
        if (g_sendMessage && g_modelIndexLaser > 0)
        {
            const Vector origin = draft.paths[change.index].origin;
            const Vector offset(0.0f, 0.0f, 18.0f);
            if (isLink)
                engine->DrawLine(player, origin + offset, draft.paths[change.target].origin + offset,
                    Color(255, 165, 64, 255), 7, 0, 0, 35, LINE_SIMPLE);
            else
                engine->DrawLine(player, origin - offset, origin + offset,
                    change.kind == WaypointOptimizationChangeKind::Radius ? Color(80, 220, 255, 255) : Color(255, 80, 80, 255),
                    7, 0, 0, 35, LINE_SIMPLE);
        }
    }
    PrintWaypointLine(player, "Optimizer preview: %d findings, %d removals, max local detour %.1f units (page %d of %d).",
        count, plan.removals, plan.maxDetour, static_cast<int>(page), pages);
    return true;
}

bool Waypoint::PerformOptimizationAction(edict_t* player, WaypointOptimizationAction action, const char* page)
{
    if (!IsValidPlayer(player) || (player->v.flags & FL_FAKECLIENT))
    {
        PrintWaypointLine(player, "Use ebot wp optimize from an in-game admin console.");
        return false;
    }
    if (action == WaypointOptimizationAction::Spacing)
    {
        bool enabled = !ebot_analyze_optimize_spacing.GetBool();
        if (!IsNullString(page))
        {
            if (cstricmp(page, "on") == 0)
                enabled = true;
            else if (cstricmp(page, "off") == 0)
                enabled = false;
            else
            {
                PrintWaypointLine(player, "Usage: ebot wp optimize spacing [on|off]");
                return false;
            }
        }
        ebot_analyze_optimize_spacing.SetInt(enabled ? 1 : 0);
        PrintWaypointLine(player, "Adaptive spacing %s for the next waypoint analysis.", enabled ? "enabled" : "disabled");
        return true;
    }
    if (!m_editDraft && action == WaypointOptimizationAction::Preview && !StartEditDraft(player))
        return false;
    if (!OwnsEditDraft(player))
    {
        PrintWaypointLine(player, "Only the waypoint draft owner can optimize the draft.");
        return false;
    }
    EditDraft& draft = *m_editDraft;
    if (draft.route.state != WaypointRouteState::Idle || draft.fill.plan)
    {
        PrintWaypointLine(player, "Accept or discard the pending route or fill before optimizing.");
        return false;
    }
    switch (action)
    {
    case WaypointOptimizationAction::Preview:
    case WaypointOptimizationAction::PreviewSelected:
        return StartOptimizationPreview(player, page, action == WaypointOptimizationAction::PreviewSelected);
    case WaypointOptimizationAction::Show:
        if (draft.optimization && !draft.optimization->building)
            return ShowOptimizationPreview(player, page);
        break;
    case WaypointOptimizationAction::Accept:
        if (draft.optimization && !draft.optimization->building && !draft.optimization->edits.IsEmpty())
        {
            if (!CommitDraftPlan(player, *draft.optimization))
                return false;
            draft.optimization.reset();
            PrintWaypointLine(player, "Accepted the optimizer changes as one draft edit. Review and apply the draft to publish it.");
            return true;
        }
        break;
    case WaypointOptimizationAction::Discard:
        if (draft.optimization)
        {
            draft.optimization.reset();
            PrintWaypointLine(player, "Optimizer preview discarded.");
            return true;
        }
        break;
    case WaypointOptimizationAction::Spacing:
        break;
    }
    if (!draft.optimization)
        PrintWaypointLine(player, "Build an optimizer preview first.");
    else if (draft.optimization->building)
        PrintWaypointLine(player, "The optimizer preview is still building.");
    else
        PrintWaypointLine(player, "This preview has no edits to accept.");
    return false;
}

bool Waypoint::ValidateEditDraft(edict_t* player)
{
    EditDraft& draft = *m_editDraft;
    const int count = draft.count;
    int survivingBaseNodes = 0;
    int live = 0;
    int first = -1;
    for (int i = 0; i < count; ++i)
    {
        if (draft.deleted[i])
            continue;
        ++live;
        survivingBaseNodes += i < draft.baseCount;
        if (first < 0)
            first = i;
    }
    if (live < 2)
    {
        PrintWaypointLine(player, "Link at least two waypoints before applying a new graph.");
        return false;
    }
    // Each reverse entry refers to an outgoing slot. Division gives its source.
    std::unique_ptr<int[]> reverse(new(std::nothrow) int[count * (2 + Const_MaxPathIndex)]);
    std::unique_ptr<bool[]> visited(new(std::nothrow) bool[count]);
    if (!reverse || !visited)
    {
        PrintWaypointLine(player, "Could not allocate draft validation workspace.");
        return false;
    }
    int* heads = reverse.get();
    int* next = heads + count;
    int* queue = next + count * Const_MaxPathIndex;
    const auto sameGeometry = [](const Path& original, const Path& current) {
        constexpr uint32 geometryFlags = WAYPOINT_CROUCH | WAYPOINT_LADDER | WAYPOINT_LIFT;
        const auto changes = original.flags ^ current.flags;
        return original.origin == current.origin && !(changes & geometryFlags) &&
            !((current.flags & WAYPOINT_CROUCH) && (changes & WAYPOINT_CAMP));
    };
    std::fill(heads, heads + count, -1);
    for (int i = 0; i < count; ++i)
    {
        if (draft.deleted[i])
            continue;
        const Path& path = draft.paths[i];
        if (const char* error = ValidateWaypoint(path, i, count))
        {
            PrintWaypointLine(player, "Invalid draft waypoint #%d: %s.", i, error);
            return false;
        }
        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            const int destination = path.index[slot];
            if (destination < 0 || draft.deleted[destination])
                continue;
            const int edge = i * Const_MaxPathIndex + slot;
            next[edge] = heads[destination];
            heads[destination] = edge;

            const Path& target = draft.paths[destination];
            if (i < draft.baseCount && destination < draft.baseCount)
            {
                const Path& original = *m_activePaths[i];
                const Path& originalTarget = *m_activePaths[destination];
                if (original.index[slot] == destination && original.connectionFlags[slot] == path.connectionFlags[slot] &&
                    sameGeometry(original, path) && sameGeometry(originalTarget, target))
                    continue;
            }
            const uint16 flags = path.connectionFlags[slot];
            if (flags != 0 && flags != PATHFLAG_JUMP && flags != PATHFLAG_DROP && flags != PATHFLAG_LADDER)
            {
                PrintWaypointLine(player, "Draft link #%d -> #%d requires special traversal. Restore the endpoints or edit the link.", i, destination);
                return false;
            }
            if (!CheckDraftTraversal(path, target, flags, player))
            {
                const char* kind = flags == 0 ? "link" : flags == PATHFLAG_LADDER ? "ladder link" : DraftTraversalName(flags);
                PrintWaypointLine(player, "Draft %s #%d -> #%d is blocked or no longer walkable.",
                    kind, i, destination);
                return false;
            }
        }
    }

    const auto firstUnreachable = [&](bool backwards) {
        std::fill(visited.get(), visited.get() + count, false);
        int size = 0;
        const auto enqueue = [&](int index) {
            if (!visited[index])
            {
                visited[index] = true;
                queue[size++] = index;
            }
        };
        if (survivingBaseNodes > 0)
        {
            for (int i = 0; i < draft.baseCount; ++i)
                if (!draft.deleted[i])
                    enqueue(i);
        }
        else
            enqueue(first);
        for (int cursor = 0; cursor < size; ++cursor)
        {
            const int index = queue[cursor];
            if (backwards)
            {
                for (int edge = heads[index]; edge >= 0; edge = next[edge])
                    enqueue(edge / Const_MaxPathIndex);
            }
            else
            {
                for (const int destination : draft.paths[index].index)
                    if (destination >= 0 && !draft.deleted[destination])
                        enqueue(destination);
            }
        }
        for (int i = survivingBaseNodes > 0 ? draft.baseCount : 0; i < count; ++i)
            if (!draft.deleted[i] && !visited[i])
                return i;
        return -1;
    };
    const int unreachable = firstUnreachable(false);
    const int noReturn = firstUnreachable(true);
    if (unreachable >= 0 || noReturn >= 0)
    {
        if (unreachable >= 0)
            PrintWaypointLine(player, "No route to new draft waypoint #%d.", unreachable);
        if (noReturn >= 0)
            PrintWaypointLine(player, "No return route from new draft waypoint #%d.", noReturn);
        return false;
    }
    if (!ValidateDraftOriginalRoutes(player))
        return false;
    PrintWaypointLine(player, "Waypoint draft is valid (%d waypoints).", live);
    return true;
}

bool Waypoint::ValidateDraftOriginalRoutes(edict_t* player) const
{
    const EditDraft& draft = *m_editDraft;
    std::unique_ptr<bool[]> marks(new(std::nothrow) bool[draft.count * 2]);
    std::unique_ptr<int[]> pending(new(std::nothrow) int[draft.count]);
    if (!marks || !pending)
    {
        PrintWaypointLine(player, "Could not allocate the existing route validation workspace.");
        return false;
    }
    auto* seen = marks.get();
    auto* required = seen + draft.count;
    auto* queue = pending.get();
    for (int source = 0; source < draft.baseCount; ++source)
    {
        if (draft.deleted[source])
            continue;

        const Path& original = *m_activePaths[source];
        const Path& current = draft.paths[source];
        const auto changed = [&](int target) {
            return target >= 0 && (draft.deleted[target] ||
                std::find(current.index, current.index + Const_MaxPathIndex, target) == current.index + Const_MaxPathIndex);
        };
        if (!std::any_of(original.index, original.index + Const_MaxPathIndex, changed))
            continue;

        // Collapse each old path through deleted waypoints to its surviving endpoint.
        std::fill(seen, required + draft.count, false);
        int size = 0;
        int requirements = 0;
        const auto require = [&](int index) {
            if (index < 0 || seen[index])
                return;
            seen[index] = true;
            if (draft.deleted[index])
                queue[size++] = index;
            else
            {
                required[index] = true;
                ++requirements;
            }
        };
        for (const int target : original.index)
            if (changed(target))
                require(target);
        for (int cursor = 0; cursor < size; ++cursor)
            for (const int target : m_activePaths[queue[cursor]]->index)
                require(target);
        if (requirements == 0)
            continue;

        size = 0;
        std::fill(seen, seen + draft.count, false);
        const auto visit = [&](int index) {
            if (index >= 0 && !draft.deleted[index] && !seen[index])
            {
                seen[index] = true;
                queue[size++] = index;
                requirements -= required[index];
            }
        };
        visit(source);
        for (int cursor = 0; cursor < size && requirements > 0; ++cursor)
            for (const int target : draft.paths[queue[cursor]].index)
                visit(target);
        if (requirements == 0)
            continue;
        for (int i = 0; i < draft.baseCount; ++i)
        {
            if (required[i] && !seen[i])
            {
                PrintWaypointLine(player, "Draft would remove the existing route from #%d to #%d.", source, i);
                return false;
            }
        }
    }
    return true;
}

bool Waypoint::ApplyEditDraft(edict_t* player)
{
    if (g_analyzewaypoints || m_paths != m_activePaths)
    {
        PrintWaypointLine(player, "Wait for waypoint analysis to finish before applying the draft.");
        return false;
    }
    if (m_editDraft->historyCursor == 0)
    {
        PrintWaypointLine(player, "The waypoint draft has no edits to apply.");
        return false;
    }
    if (!ValidateEditDraft(player))
        return false;

    const EditDraft& draft = *m_editDraft;
    std::unique_ptr<int[]> remap(new(std::nothrow) int[draft.count]);
    if (!remap)
    {
        PrintWaypointLine(player, "Could not allocate the draft index map.");
        return false;
    }
    int count = 0;
    for (int i = 0; i < draft.count; ++i)
        remap[i] = draft.deleted[i] ? -1 : count++;
    std::unique_ptr<Path[]> compact(new(std::nothrow) Path[count]);
    using OwnedPath = std::unique_ptr<Path>;
    std::unique_ptr<OwnedPath[]> nodes(new(std::nothrow) OwnedPath[count]);
    if (!compact || !nodes)
    {
        PrintWaypointLine(player, "Could not compact the waypoint draft.");
        return false;
    }
    for (int i = 0; i < draft.count; ++i)
    {
        const int index = remap[i];
        if (index < 0)
            continue;
        Path& path = compact[index];
        path = draft.paths[i];
        uint16 remainingFlags = 0;
        for (int slot = 0; slot < Const_MaxPathIndex; ++slot)
        {
            if (path.index[slot] >= 0)
                path.index[slot] = static_cast<int16>(remap[path.index[slot]]);
            if (path.index[slot] < 0)
                path.connectionFlags[slot] = 0;
            remainingFlags |= path.connectionFlags[slot];
        }
        uint16 originalFlags = 0;
        if (i < draft.baseCount)
        {
            for (const uint16 flags : m_activePaths[i]->connectionFlags)
                originalFlags |= flags;
            if ((originalFlags & PATHFLAG_JUMP) && !(remainingFlags & PATHFLAG_JUMP))
                path.flags &= ~WAYPOINT_JUMP;
            if ((originalFlags & PATHFLAG_DOUBLE) && !(remainingFlags & PATHFLAG_DOUBLE))
                path.flags &= ~WAYPOINT_DJUMP;
        }
        if ((remainingFlags & PATHFLAG_JUMP) && !(originalFlags & PATHFLAG_JUMP))
        {
            path.flags |= WAYPOINT_JUMP;
            path.radius = 0;
        }
        nodes[index].reset(new(std::nothrow) Path(path));
        if (!nodes[index])
        {
            PrintWaypointLine(player, "Could not prepare the draft for publication.");
            return false;
        }
    }
    if (!SaveGraph(compact.get(), count, player))
    {
        PrintWaypointLine(player, "Could not save the waypoint draft. The draft and active graph are unchanged.");
        return false;
    }
    InstallGraph(nodes.get(), count, "editor draft");
    PrintWaypointLine(player, "Applied waypoint draft. The active graph now has %d waypoints.", count);
    return true;
}

bool Waypoint::PerformDraftAction(edict_t* player, WaypointDraftAction action, const char* target)
{
    if (!IsValidPlayer(player) || (player->v.flags & FL_FAKECLIENT))
    {
        PrintWaypointLine(player, "Use ebot wp edit from an in-game admin console.");
        return false;
    }
    if (action == WaypointDraftAction::Start)
        return StartEditDraft(player);
    if (!OwnsEditDraft(player))
    {
        PrintWaypointLine(player, m_editDraft ? "Another admin is editing a waypoint draft." :
            "Start a waypoint draft first.");
        return false;
    }

    EditDraft& draft = *m_editDraft;
    if ((draft.route.state != WaypointRouteState::Idle || draft.fill.plan || draft.optimization) &&
        action != WaypointDraftAction::Discard &&
        action != WaypointDraftAction::Mark && action != WaypointDraftAction::Preview &&
        action != WaypointDraftAction::PreviewLink && action != WaypointDraftAction::Validate &&
        action != WaypointDraftAction::Select && action != WaypointDraftAction::ClearSelection &&
        action != WaypointDraftAction::MarkRouteEnd && action != WaypointDraftAction::PreviewRoutes &&
        action != WaypointDraftAction::MarkAreaCorner && action != WaypointDraftAction::PreviewArea &&
        action != WaypointDraftAction::SelectArea && action != WaypointDraftAction::SelectAreaFloor &&
        action != WaypointDraftAction::ResetArea)
    {
        PrintWaypointLine(player, "Accept or discard the pending preview before changing the draft.");
        return false;
    }
    switch (action)
    {
    case WaypointDraftAction::Start:
        break;
    case WaypointDraftAction::Place:
        return PlaceDraftWaypoint(player);
    case WaypointDraftAction::Undo:
        if (draft.historyCursor == 0)
        {
            PrintWaypointLine(player, "There is no draft edit to undo.");
            return false;
        }
        ReplayDraftHistory(false);
        PrintWaypointLine(player, "Undid the latest draft edit.");
        return true;
    case WaypointDraftAction::Redo:
        if (draft.historyCursor == draft.history.GetElementNumber())
        {
            PrintWaypointLine(player, "There is no draft edit to redo.");
            return false;
        }
        ReplayDraftHistory(true);
        PrintWaypointLine(player, "Restored the draft edit.");
        return true;
    case WaypointDraftAction::Preview:
    {
        int index = draft.count - 1;
        while (index >= draft.baseCount && draft.deleted[index])
            --index;
        if (index < draft.baseCount)
        {
            PrintWaypointLine(player, "There are no new waypoints in the draft.");
            return false;
        }
        const Vector origin = draft.paths[index].origin;
        PrintWaypointLine(player, "%d new waypoints in the draft. Latest is #%d (%.1f, %.1f, %.1f).",
            GetDraftStatus(player).placements, index, origin.x, origin.y, origin.z);
        if (g_sendMessage && g_modelIndexLaser > 0)
        {
            const Vector height(0.0f, 0.0f, 16.0f);
            engine->DrawLine(player, origin - height, origin + height, Color(80, 220, 255, 255),
                8, 0, 0, 25, LINE_SIMPLE);
        }
        return true;
    }
    case WaypointDraftAction::Discard:
        CancelEditDraft(player);
        PrintWaypointLine(player, "Waypoint draft discarded.");
        return true;
    case WaypointDraftAction::Validate:
        return ValidateEditDraft(player);
    case WaypointDraftAction::Apply:
        return ApplyEditDraft(player);
    case WaypointDraftAction::ClearSelection:
        std::fill(draft.selected, draft.selected + draft.count, false);
        PrintWaypointLine(player, "Cleared the draft selection.");
        return true;
    case WaypointDraftAction::MarkAreaCorner:
        return MarkDraftAreaCorner(player);
    case WaypointDraftAction::PreviewArea:
        if (IsNullString(target) || cstricmp(target, "floor") == 0)
            return UseDraftArea(player, !IsNullString(target), false);
        PrintWaypointLine(player, "Usage: ebot wp area preview [floor]");
        return false;
    case WaypointDraftAction::SelectArea:
    case WaypointDraftAction::SelectAreaFloor:
        return UseDraftArea(player, action == WaypointDraftAction::SelectAreaFloor, true);
    case WaypointDraftAction::ResetArea:
        draft.areaMarks = 0;
        PrintWaypointLine(player, "Cleared the area corners.");
        return true;
    case WaypointDraftAction::SetSelectedFlag:
    case WaypointDraftAction::ClearSelectedFlag:
        return EditSelectedDraftFlags(player, target, action == WaypointDraftAction::SetSelectedFlag);
    case WaypointDraftAction::Move:
    case WaypointDraftAction::Snap:
    case WaypointDraftAction::Delete:
    case WaypointDraftAction::ToggleFlag:
    {
        const int selected = action == WaypointDraftAction::ToggleFlag || IsNullString(target) ?
            draft.marked : SelectDraftWaypoint(player, target);
        if (selected < 0)
        {
            PrintWaypointLine(player, "Mark a waypoint or choose a valid waypoint index.");
            return false;
        }
        return UpdateDraftWaypoint(player, selected, action, target);
    }
    case WaypointDraftAction::Mark:
    case WaypointDraftAction::Connect:
    case WaypointDraftAction::ConnectBoth:
    case WaypointDraftAction::Disconnect:
    case WaypointDraftAction::DisconnectBoth:
    case WaypointDraftAction::PreviewLink:
    case WaypointDraftAction::Select:
    case WaypointDraftAction::MarkRouteEnd:
    case WaypointDraftAction::PreviewRoutes:
    case WaypointDraftAction::Bridge:
        break;
    }
    const int index = action == WaypointDraftAction::PreviewRoutes && IsNullString(target) && draft.routeEnd >= 0 ?
        draft.routeEnd : SelectDraftWaypoint(player, target);
    if (index < 0)
    {
        PrintWaypointLine(player, IsNullString(target) ? "Aim at a waypoint or pass its index." : "Invalid draft waypoint index.");
        return false;
    }
    if (action == WaypointDraftAction::Mark)
    {
        draft.marked = index;
        PrintWaypointLine(player, "Marked draft waypoint #%d.", index);
        return true;
    }
    if (action == WaypointDraftAction::MarkRouteEnd)
    {
        draft.routeEnd = index;
        PrintWaypointLine(player, "Marked draft waypoint #%d as the route end.", index);
        return true;
    }
    if (action == WaypointDraftAction::Select)
    {
        draft.selected[index] = !draft.selected[index];
        PrintWaypointLine(player, "%s draft waypoint #%d.", draft.selected[index] ? "Selected" : "Deselected", index);
        return true;
    }
    if (draft.marked < 0)
    {
        PrintWaypointLine(player, "Mark a source waypoint first.");
        return false;
    }
    if (action == WaypointDraftAction::Bridge)
        return BridgeDraftWaypoints(player, index);
    if (action == WaypointDraftAction::PreviewRoutes)
        return PreviewDraftRoutes(player, index);
    if (action != WaypointDraftAction::PreviewLink)
        return EditDraftLink(player, index,
            action == WaypointDraftAction::ConnectBoth || action == WaypointDraftAction::DisconnectBoth,
            action == WaypointDraftAction::Disconnect || action == WaypointDraftAction::DisconnectBoth);

    const int marked = draft.marked;
    const Path& source = draft.paths[marked];
    const Path& destination = draft.paths[index];
    const auto* forward = std::find(source.index, source.index + Const_MaxPathIndex, index);
    const auto* backward = std::find(destination.index, destination.index + Const_MaxPathIndex, marked);
    const bool outgoing = forward != source.index + Const_MaxPathIndex;
    const bool incoming = backward != destination.index + Const_MaxPathIndex;
    const Vector from = source.origin;
    const Vector to = destination.origin;
    PrintWaypointLine(player, "Draft link #%d to #%d: %s (outgoing %s, incoming %s).", marked, index,
        outgoing && incoming ? "two-way" : outgoing ? "outgoing only" : incoming ? "incoming only" : "no link",
        outgoing ? DraftTraversalName(source.connectionFlags[forward - source.index]) : "none",
        incoming ? DraftTraversalName(destination.connectionFlags[backward - destination.index]) : "none");
    if (g_sendMessage && g_modelIndexArrow > 0)
    {
        if (outgoing)
            engine->DrawLine(player, from, to, Color(80, 220, 255, 255), 6, 0, 0, 25, LINE_ARROW);
        if (incoming)
        {
            const Vector lift(0.0f, 0.0f, 6.0f);
            engine->DrawLine(player, to + lift, from + lift, Color(255, 208, 0, 255), 6, 0, 0, 25, LINE_ARROW);
        }
    }
    return true;
}

void Waypoint::TeleportToWaypoint(edict_t* recipient, const char* indexText) const
{
    if (IsNullString(indexText))
    {
        PrintWaypointLine(recipient, "Usage: ebot wp teleport <index>");
        return;
    }

    char* end = nullptr;
    const long index = strtol(indexText, &end, 10);
    const bool validIndex = end != indexText && *end == '\0' && index >= 0 && index < Const_MaxWaypoints;
    TeleportToWaypoint(recipient, validIndex ? static_cast<int>(index) : -1);
}

const Path* Waypoint::GetActivePath(int index) const
{
    return m_paths == m_activePaths && IsValidWaypoint(index) ? m_activePaths[index] : nullptr;
}

void Waypoint::TeleportToWaypoint(edict_t* recipient, int index) const
{
    if (!IsValidPlayer(recipient) || (recipient->v.flags & FL_FAKECLIENT))
    {
        PrintWaypointLine(recipient, "Use ebot wp teleport <index> from an in-game admin console.");
        return;
    }

    if (recipient->v.deadflag != DEAD_NO || !(recipient->v.health > 0.0f))
    {
        PrintWaypointLine(recipient, "You must be alive to teleport to a waypoint.");
        return;
    }

    if (m_paths != m_activePaths)
    {
        PrintWaypointLine(recipient, "The active waypoint graph is busy. Try again.");
        return;
    }

    const Path* path = GetActivePath(index);
    if (path == nullptr)
    {
        PrintWaypointLine(recipient, "Invalid waypoint index. Use ebot wp search to find an active waypoint.");
        return;
    }

    const Vector destination = path->origin;
    const int hull = (recipient->v.flags & FL_DUCKING) ? head_hull : human_hull;
    TraceResult trace{};
    TraceHull(destination, destination, false, hull, recipient, &trace);
    if (trace.fStartSolid || trace.fAllSolid || !(trace.flFraction >= 1.0f))
    {
        PrintWaypointLine(recipient, "Waypoint #%d is blocked for your current player hull.", index);
        return;
    }

    recipient->v.velocity = nullvec;
    recipient->v.basevelocity = nullvec;
    recipient->v.clbasevelocity = nullvec;
    recipient->v.groundentity = nullptr;
    recipient->v.flags &= ~(FL_ONGROUND | FL_PARTIALGROUND | FL_BASEVELOCITY);
    if (OwnsEditDraft(recipient) && m_editDraft->route.state == WaypointRouteState::Recording)
        EndRouteSegment(m_editDraft->route);
    g_engfuncs.pfnSetOrigin(recipient, destination);
    PrintWaypointLine(recipient, "Teleported to waypoint #%d (%.1f, %.1f, %.1f).",
        index, destination.x, destination.y, destination.z);
}

void Waypoint::ShowDirectionToWaypoint(edict_t* recipient, int index) const
{
    const Path* path = GetActivePath(index);
    if (path == nullptr || !IsValidPlayer(recipient) || !g_sendMessage || g_modelIndexArrow <= 0)
    {
        PrintWaypointLine(recipient, "Waypoint direction is unavailable.");
        return;
    }

    const Vector origin = GetEntityOrigin(recipient);
    const Vector offset = path->origin - origin;
    const float distance = offset.GetLength();
    if (!std::isfinite(distance) || distance < 1.0f)
    {
        PrintWaypointLine(recipient, "No direction to show for waypoint #%d.", index);
        return;
    }

    const Vector direction = offset / distance;
    const Vector anchor = origin + Vector(0.0f, 0.0f, 16.0f);
    engine->DrawLine(recipient, anchor + direction * cminf(8.0f, distance * 0.25f),
        anchor + direction * cminf(96.0f, distance), Color(255, 208, 0, 255), 6, 0, 0, 20, LINE_ARROW);
}

void Waypoint::PrintStatus(edict_t* recipient) const
{
    PrintWaypointLine(recipient, "Waypoint status for %s", GetMapName());
    PrintWaypointLine(recipient, "Active graph: %s, %d nodes", m_activeGraphSource, g_numWaypoints);
    PrintWaypointLine(recipient, "Active map lasers tracked: %d", GetActiveMapLaserCount());
    if (GetActivePluginLaserHazardCount() > 0)
        PrintWaypointLine(recipient, "Active plugin laser hazards: %d", GetActivePluginLaserHazardCount());
    if (CanUseWaypointFreeNavigation())
        PrintWaypointLine(recipient, "Waypoint-free Zombie Mod: %s, peak local trace budget used: %d",
            g_numWaypoints <= 0 ? "active" : "available", GetLocalNavigationTracePeak());
    if (g_analyzewaypoints)
        PrintWaypointLine(recipient, "Analyzer: %s (%d draft nodes)", m_analysisResult, m_analysisCount - m_analysisPruned);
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

bool Waypoint::IsDraftFlagEditable(int filter) const
{
    constexpr uint32 specialized = WAYPOINT_JUMP | WAYPOINT_DJUMP | WAYPOINT_LIFT |
        WAYPOINT_LADDER | WAYPOINT_SPECIFICGRAVITY | WAYPOINT_HMCAMPMESH;
    return filter >= 2 && filter < GetFlagFilterCount() && !(waypointFlags[filter - 2].bit & specialized);
}

Waypoint::DraftEdit Waypoint::MakeDraftUpdate(int index, const Path& path)
{
    DraftEdit edit{};
    edit.kind = DraftEditKind::Update;
    edit.index = index;
    edit.beforeOrigin = edit.afterOrigin = path.origin;
    edit.beforeFlags = edit.afterFlags = path.flags;
    edit.beforeRadius = edit.afterRadius = path.radius;
    return edit;
}

int Waypoint::GetEditableDraftFlag(const char* name) const
{
    for (int filter = 2; !IsNullString(name) && filter < GetFlagFilterCount(); ++filter)
        if (IsDraftFlagEditable(filter) && cstricmp(name, GetFlagFilterName(filter)) == 0)
            return filter;
    return -1;
}

bool Waypoint::PrepareDraftFlagEdit(edict_t* player, int index, uint32 bit, bool enabled, DraftEdit& edit)
{
    edit = MakeDraftUpdate(index, m_editDraft->paths[index]);
    if (((edit.beforeFlags & bit) != 0) == enabled)
        return true;

    if (enabled)
        edit.afterFlags |= bit;
    else
        edit.afterFlags &= ~bit;
    if (bit == WAYPOINT_SNIPER && enabled && !(edit.afterFlags & WAYPOINT_CAMP))
    {
        PrintWaypointLine(player, "Enable camp before setting sniper on #%d.", index);
        return false;
    }
    if (bit == WAYPOINT_CAMP && !enabled)
        edit.afterFlags &= ~WAYPOINT_SNIPER;
    if (bit == WAYPOINT_CROUCH)
    {
        edit.afterOrigin.z += enabled ? -18.0f : 18.0f;
        TraceResult trace{};
        TraceHull(edit.afterOrigin, edit.afterOrigin, true, enabled ? head_hull : human_hull, player, &trace);
        if (trace.fStartSolid || trace.fAllSolid || trace.flFraction != 1.0f)
        {
            PrintWaypointLine(player, "Waypoint #%d has insufficient clearance for that stance.", index);
            return false;
        }
    }
    if ((edit.afterFlags & (WAYPOINT_CROUCH | WAYPOINT_GOAL | WAYPOINT_CAMP | WAYPOINT_RESCUE)) || bit == WAYPOINT_CROUCH)
        edit.afterRadius = 0;
    return true;
}

bool Waypoint::EditSelectedDraftFlags(edict_t* player, const char* name, bool enabled)
{
    const int filter = GetEditableDraftFlag(name);
    if (filter < 0)
    {
        PrintWaypointLine(player, "Choose an editable flag from the batch flag menu.");
        return false;
    }
    const uint32 bit = waypointFlags[filter - 2].bit;
    const EditDraft& draft = *m_editDraft;
    DraftPlan plan{};
    plan.count = draft.count;
    for (int index = 0; index < draft.count; ++index)
    {
        if (!draft.selected[index])
            continue;
        DraftEdit edit{};
        if (!PrepareDraftFlagEdit(player, index, bit, enabled, edit))
            return false;
        if (edit.beforeFlags != edit.afterFlags && !plan.edits.Push(edit))
        {
            PrintWaypointLine(player, "Could not stage the batch flag edit.");
            return false;
        }
    }
    if (plan.edits.IsEmpty())
    {
        PrintWaypointLine(player, "Select waypoints that need this flag change.");
        return false;
    }
    if (!CommitDraftPlan(player, plan))
        return false;
    PrintWaypointLine(player, "%s %s on %d selected waypoints in one draft edit.",
        enabled ? "Set" : "Cleared", name, plan.edits.GetElementNumber());
    return true;
}

bool Waypoint::UpdateDraftWaypoint(edict_t* player, int index, WaypointDraftAction action, const char* argument)
{
    const Path& path = m_editDraft->paths[index];
    DraftEdit edit{};
    edit.index = index;
    if (action == WaypointDraftAction::Delete)
    {
        edit.kind = DraftEditKind::Delete;
        if (!RecordDraftEdit(player, edit))
            return false;
        ReplayDraftEdit(edit, true);
        PrintWaypointLine(player, "Deleted draft waypoint #%d and its links.", index);
        return true;
    }

    if (action == WaypointDraftAction::Move || action == WaypointDraftAction::Snap)
    {
        edit = MakeDraftUpdate(index, path);
        if (path.flags & (WAYPOINT_LADDER | WAYPOINT_LIFT))
        {
            PrintWaypointLine(player, "Moving waypoint #%d requires ladder or lift editing.", index);
            return false;
        }
        const bool crouched = (path.flags & WAYPOINT_CROUCH) != 0;
        if (action == WaypointDraftAction::Snap)
        {
            const Vector offset(0.0f, 0.0f, crouched ? 18.0f : 36.0f);
            Vector floor;
            Path snapped = path;
            if (!FindDraftFloor(path.origin - offset, 24.0f, 64.0f, player, floor))
            {
                PrintWaypointLine(player, "Waypoint #%d has no nearby walkable floor.", index);
                return false;
            }
            snapped.origin = floor + offset;
            if (!HasDraftRouteGround(snapped, player))
            {
                PrintWaypointLine(player, "Waypoint #%d has insufficient clearance at the floor.", index);
                return false;
            }
            edit.afterOrigin = snapped.origin;
        }
        else if (!GetDraftPlacement(player, crouched, edit.afterOrigin))
            return false;
        if (edit.afterOrigin == edit.beforeOrigin)
        {
            PrintWaypointLine(player, "Waypoint #%d is already at this position.", index);
            return false;
        }
        edit.afterRadius = 0;
    }
    else
    {
        const int filter = GetEditableDraftFlag(argument);
        if (filter < 0)
        {
            PrintWaypointLine(player, "Choose an editable waypoint flag from the draft flag menu.");
            return false;
        }

        const uint32 bit = waypointFlags[filter - 2].bit;
        if (!PrepareDraftFlagEdit(player, index, bit, !(path.flags & bit), edit))
            return false;
    }

    if (!OwnsEditDraft(player) || !RecordDraftEdit(player, edit))
        return false;
    ReplayDraftEdit(edit, true);
    if (action == WaypointDraftAction::Move)
        PrintWaypointLine(player, "Moved waypoint #%d in the draft.", index);
    else if (action == WaypointDraftAction::Snap)
        PrintWaypointLine(player, "Snapped waypoint #%d to the floor in the draft.", index);
    else
        PrintWaypointLine(player, "Toggled %s on waypoint #%d in the draft.", argument, index);
    return true;
}

int Waypoint::GetFlagFilterCount() const
{
    return ARRAYSIZE_HLSDK(waypointFlags) + 2;
}

const char* Waypoint::GetFlagFilterName(int filter) const
{
    if (filter < 0 || filter >= GetFlagFilterCount())
        return nullptr;
    if (filter == 0)
        return "all";
    if (filter == 1)
        return "unflagged";
    return waypointFlags[filter - 2].name;
}

bool Waypoint::MatchesFlagFilter(uint32 flags, int filter) const
{
    if (filter < 0 || filter >= GetFlagFilterCount())
        return false;
    if (filter == 0)
        return true;
    if (filter == 1)
        return flags == 0;
    return (flags & waypointFlags[filter - 2].bit) != 0;
}

void Waypoint::FormatFlags(uint32 flags, char* names, size_t capacity) const
{
    if (capacity == 0)
        return;
    if (flags == 0)
    {
        snprintf(names, capacity, "unflagged");
        return;
    }

    names[0] = '\0';
    size_t used = 0;
    uint32 remainingFlags = flags;
    for (const auto& flag : waypointFlags)
    {
        if (!(flags & flag.bit))
            continue;

        const size_t available = capacity - used;
        const int length = snprintf(names + used, available, "%s%s", used ? ", " : "", flag.name);
        if (length > 0)
            used += static_cast<size_t>(length) < available ? static_cast<size_t>(length) : available - 1;
        remainingFlags &= ~flag.bit;
    }
    if (remainingFlags)
        snprintf(names + used, capacity - used, "%sunknown 0x%08lx",
            used ? ", " : "", static_cast<unsigned long>(remainingFlags));
}

void Waypoint::PrintFlagCounts(edict_t* recipient) const
{
    int counts[ARRAYSIZE_HLSDK(waypointFlags)]{};
    int unflagged = 0;
    int total = 0;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        const Path* path = GetActivePath(i);
        if (path == nullptr)
            continue;
        ++total;
        const uint32 flags = path->flags;
        if (flags == 0)
            ++unflagged;
        for (size_t flag = 0; flag < ARRAYSIZE_HLSDK(waypointFlags); ++flag)
        {
            if (flags & waypointFlags[flag].bit)
                ++counts[flag];
        }
    }

    PrintWaypointLine(recipient, "Active graph: %d waypoints, %d unflagged", total, unflagged);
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

    int filter = 1;
    for (; filter < GetFlagFilterCount(); ++filter)
    {
        if (cstricmp(flagName, GetFlagFilterName(filter)) == 0)
            break;
    }

    const char* matchedName = GetFlagFilterName(filter);
    if (matchedName == nullptr)
    {
        PrintWaypointLine(recipient, "Unknown waypoint flag. See ebot wp counts for flag names.");
        return;
    }

    constexpr int pageSize = 8;
    int matches = 0;
    for (int i = 0; i < g_numWaypoints; ++i)
    {
        const Path* path = GetActivePath(i);
        if (path != nullptr && MatchesFlagFilter(path->flags, filter))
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
        const Path* path = GetActivePath(i);
        if (path == nullptr || !MatchesFlagFilter(path->flags, filter))
            continue;
        if (skip > 0)
        {
            --skip;
            continue;
        }

        char names[320]{};
        FormatFlags(path->flags, names, sizeof(names));
        PrintWaypointLine(recipient, "#%d (%.1f, %.1f, %.1f)  %s",
            i, path->origin.x, path->origin.y, path->origin.z, names);
        ++shown;
    }
}

bool Waypoint::Save(void)
{
    return SaveGraph(nullptr, g_numWaypoints);
}

bool Waypoint::SaveGraph(const Path* draftPaths, int count, edict_t* editor)
{
    const String destination = WaypointFilePath("ewp");
    const String temporary = WaypointFilePath("ewp.tmp", true);
    if (destination.IsEmpty() || temporary.IsEmpty())
    {
        AddLogEntry(LOG_ERROR, "Cannot save waypoints: could not resolve a safe waypoint path");
        return false;
    }

    WaypointHeader header{};
    edict_t* author = editor != nullptr ? editor : g_hostEntity;
    snprintf(header.author, sizeof(header.author), "%s",
        FNullEnt(author) ? "E-Bot Waypoint Analyzer" : GetEntityName(author));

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
    header.pointNumber = count;

    if (count <= 0)
    {
        AddLogEntry(LOG_ERROR, "Cannot save an empty waypoint graph for '%s'", GetMapName());
        return false;
    }

    File fp(temporary, "wb");
    bool written = fp.IsValid() && fp.Write(&header, sizeof(header), 1) == 1;
    for (int i = 0; written && i < count; ++i)
    {
        const Path* path = draftPaths != nullptr ? &draftPaths[i] : GetPath(i);
        written = path != nullptr && ValidateWaypoint(*path, i, count) == nullptr &&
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
            record.connectionFlags[slot] = source.connectionFlags[slot] & ~(PATHFLAG_DROP | PATHFLAG_LADDER);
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
    if (!std::isfinite(distance) || !(distance <= SquaredF(g_autoPathDistance)))
        return false;

    TraceResult tr{};

    // check if we go through a func_illusionary, in which case return false
    TraceHull(src, destination, NO_BOTH, HULL_HEAD, g_hostEntity, &tr);

    if (tr.pHit != nullptr && !FNullEnt(tr.pHit) && cstrcmp("func_illusionary", STRING(tr.pHit->v.classname)) == 0)
        return false; // don't add pathnodes through func_illusionaries

    // check if this waypoint is "visible"...
    TraceLine(src, destination, true, false, g_hostEntity, &tr);

    // if waypoint is visible from current position (even behind head)...
    bool goBehind = false;
    if (tr.flFraction >= 1.0f || (goBehind = tr.pHit != nullptr && !FNullEnt(tr.pHit) &&
        (IsBreakable(tr.pHit) || cstrncmp("func_door", STRING(tr.pHit->v.classname), 9) == 0)))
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
            const float remaining = (destination - check).GetLengthSquared();
            if (!(remaining < distance))
                return false;
            distance = remaining;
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
    if (!std::isfinite(distance) || !(distance <= SquaredF(g_autoPathDistance)))
        return false;

    TraceResult tr{};

    // check if we go through a func_illusionary, in which case return false
    TraceHull(src, destination, true, head_hull, g_hostEntity, &tr);

    if (tr.pHit != nullptr && !FNullEnt(tr.pHit) && cstrcmp("func_illusionary", STRING(tr.pHit->v.classname)) == 0)
        return false; // don't add pathnodes through func_illusionaries

    // check if this waypoint is "visible"...
    TraceLine(src, destination, true, false, g_hostEntity, &tr);

    // if waypoint is visible from current position (even behind head)...
    bool goBehind = false;
    if (tr.flFraction >= 1.0f || (goBehind = tr.pHit != nullptr && !FNullEnt(tr.pHit) &&
        (IsBreakable(tr.pHit) || cstrncmp("func_door", STRING(tr.pHit->v.classname), 9) == 0)))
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
            const float remaining = (destination - check).GetLengthSquared();
            if (!(remaining < distance))
                return false;
            distance = remaining;
        }

        return true;
    }

    return false;
}

// this function returns path information for waypoint pointed by id
const char* Waypoint::GetWaypointInfo(int id)
{
    const Path* path = GetPath(id);
    if (path == nullptr)
        return "";

    bool jumpPoint = false;

    // iterate through connections and find, if it's a jump path
    int i;
    for (i = 0; i < Const_MaxPathIndex; i++)
    {
        // check if we got a valid connection
        if (path->index[i] != -1 && (path->connectionFlags[i] & PATHFLAG_JUMP))
            jumpPoint = true;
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

        if (!(g_hostEntity->v.button & IN_USE))
        {
            m_sgdMenuHoldStart = 0.0f;
            m_sgdMenuHandled = false;
        }
        else if (!(g_hostEntity->v.flags & FL_ONGROUND))
            m_sgdMenuHoldStart = 0.0f;
        else if (!m_sgdMenuHandled)
        {
            const float now = engine->GetTime();
            if (m_sgdMenuHoldStart == 0.0f)
                m_sgdMenuHoldStart = now;
            else if (m_sgdMenuHoldStart + 1.0f < now)
            {
                const int index = ENTINDEX(g_hostEntity) - 1;
                if (index >= 0 && index < engine->GetMaxClients() && g_clients[index].menu == nullptr)
                    DisplayMenuToClient(g_hostEntity, &g_menus[21]);
                m_sgdMenuHoldStart = 0.0f;
                m_sgdMenuHandled = true;
            }
        }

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
            else if (m_sgdMenuHoldStart != 0.0f)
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
