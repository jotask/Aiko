#pragma once

#include "road_network.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <random>

namespace ts
{
    // Reproducible, editable traffic playground. Randomize only within a
    // connected grid so there are no accidental crossings or isolated islands.
    inline void buildDemoRoadNetwork(RoadNetwork& network, unsigned seed = 42)
    {
        std::mt19937 random(seed);
        std::uniform_real_distribution<float> jitter(-3.0f, 3.0f);
        std::uniform_real_distribution<float> bend(4.0f, 7.0f);
        constexpr int Size      = 3;
        constexpr float Spacing = 52.0f;
        std::array<std::array<NodeId, Size>, Size> ids{};
        std::array<std::array<aiko::vec2, Size>, Size> points{};
        for (int y = 0; y < Size; ++y)
        {
            for (int x = 0; x < Size; ++x)
            {
                const aiko::vec2 p{(x - 1) * Spacing + jitter(random), (y - 1) * Spacing + jitter(random)};
                points[y][x] = p;
                ids[y][x]    = network.addNode(p);
            }
        }
        RoadProfile profile{};
        profile.forwardLaneCount  = 1;
        profile.backwardLaneCount = 1;
        const auto connect        = [&](int ax, int ay, int bx, int by, bool curved)
        {
            RoadCurve curve{};
            if (curved)
            {
                const auto chord   = points[by][bx] - points[ay][ax];
                const float length = std::hypot(chord.x, chord.y);
                const aiko::vec2 n{-chord.y / length, chord.x / length};
                const float amount       = bend(random) * ((ax + ay) % 2 == 0 ? 1.0f : -1.0f);
                curve.type               = RoadCurveType::CubicBezier;
                curve.startControlOffset = chord * (1.0f / 3.0f) + n * amount;
                curve.endControlOffset   = chord * (-1.0f / 3.0f) + n * amount;
            }
            if (network.addSegment(ids[ay][ax], ids[by][bx], profile, curve) == InvalidSegmentId && curved)
                network.addSegment(ids[ay][ax], ids[by][bx], profile);
        };
        for (int y = 0; y < Size; ++y)
            for (int x = 0; x + 1 < Size; ++x)
                connect(x, y, x + 1, y, y != 1 && x == 0);
        for (int x = 0; x < Size; ++x)
            for (int y = 0; y + 1 < Size; ++y)
                connect(x, y, x, y + 1, x != 1 && y == 1);

        // Four dead-end access roads are convenient locations for demand.
        const NodeId west  = network.addNode({-130.0f, 0.0f});
        const NodeId east  = network.addNode({130.0f, 0.0f});
        const NodeId south = network.addNode({0.0f, -130.0f});
        const NodeId north = network.addNode({0.0f, 130.0f});
        // Widen the straight access roads for the lane-change laboratory.
        // If a wider profile fails geometry validation, keep the old road.
        RoadProfile access       = profile;
        access.forwardLaneCount  = 2;
        access.backwardLaneCount = 2;
        const auto addAccess     = [&](NodeId start, NodeId end)
        {
            if (network.addSegment(start, end, access) == InvalidSegmentId)
                network.addSegment(start, end, profile);
        };
        addAccess(west, ids[1][0]);
        addAccess(ids[1][2], east);
        addAccess(south, ids[0][1]);
        addAccess(ids[2][1], north);
    }
}
