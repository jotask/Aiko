#include "road_layout_builder.h"

#include "road_geometry_builder.h"
#include "geometry/cubic_bezier.h"

#include <math/math.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <optional>

namespace ts
{
    namespace
    {
        constexpr float Epsilon = 0.00001f;
        constexpr int CornerSubdivisions = 12;

        struct JunctionArm
        {
            size_t segmentIndex = 0;
            bool atStart = false;

            float halfWidth = 0.0f;
            float angle = 0.0f;
            float trim = 0.0f;

            aiko::vec2 tangent = {0.0f};
            aiko::vec2 left = {0.0f};
            aiko::vec2 right = {0.0f};
        };

        float cross2(aiko::vec2 a, aiko::vec2 b)
        {
            return a.x * b.y - a.y * b.x;
        }

        aiko::vec2 normalOf(aiko::vec2 direction)
        {
            return {-direction.y, direction.x};
        }

        float orient(
            aiko::vec2 a,
            aiko::vec2 b,
            aiko::vec2 c)
        {
            return cross2(b - a, c - a);
        }

        bool onSegment(
            aiko::vec2 a,
            aiko::vec2 b,
            aiko::vec2 point)
        {
            return std::abs(orient(a, b, point)) <= Epsilon &&
                point.x >= std::min(a.x, b.x) - Epsilon &&
                point.x <= std::max(a.x, b.x) + Epsilon &&
                point.y >= std::min(a.y, b.y) - Epsilon &&
                point.y <= std::max(a.y, b.y) + Epsilon;
        }

        bool edgesIntersect(
            aiko::vec2 a,
            aiko::vec2 b,
            aiko::vec2 c,
            aiko::vec2 d)
        {
            const float abC = orient(a, b, c);
            const float abD = orient(a, b, d);

            const float cdA = orient(c, d, a);
            const float cdB = orient(c, d, b);

            const bool oppositeAB =
                (abC > Epsilon && abD < -Epsilon) ||
                (abC < -Epsilon && abD > Epsilon);

            const bool oppositeCD =
                (cdA > Epsilon && cdB < -Epsilon) ||
                (cdA < -Epsilon && cdB > Epsilon);

            if (oppositeAB && oppositeCD)
            {
                return true;
            }

            return onSegment(a, b, c) ||
                   onSegment(a, b, d) ||
                   onSegment(c, d, a) ||
                   onSegment(c, d, b);
        }

        bool isSimplePolygon(
            const std::vector<aiko::vec2>& polygon)
        {
            const size_t count = polygon.size();

            for (size_t i = 0; i < count; ++i)
            {
                const size_t nextI = (i + 1) % count;

                for (size_t j = i + 1; j < count; ++j)
                {
                    const size_t nextJ = (j + 1) % count;

                    // Adjacent edges share a vertex.
                    if (nextI == j || nextJ == i)
                    {
                        continue;
                    }

                    if (edgesIntersect(
                            polygon[i],
                            polygon[nextI],
                            polygon[j],
                            polygon[nextJ]))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        bool pointInTriangle(
            aiko::vec2 point,
            aiko::vec2 a,
            aiko::vec2 b,
            aiko::vec2 c)
        {
            return orient(a, b, point) >= -Epsilon &&
                   orient(b, c, point) >= -Epsilon &&
                   orient(c, a, point) >= -Epsilon;
        }

        void cleanPolygon(
            std::vector<aiko::vec2>& polygon)
        {
            bool changed = true;

            while (changed && polygon.size() > 3)
            {
                changed = false;

                for (size_t i = 0; i < polygon.size(); ++i)
                {
                    const size_t previous =
                        (i + polygon.size() - 1) %
                        polygon.size();

                    const size_t next =
                        (i + 1) % polygon.size();

                    const auto a = polygon[previous];
                    const auto b = polygon[i];
                    const auto c = polygon[next];

                    const bool duplicate =
                        aiko::math::distanceSquared(a, b) <=
                        Epsilon * Epsilon;

                    const bool collinear =
                        std::abs(orient(a, b, c)) <= Epsilon &&
                        aiko::math::dot(b - a, c - b) >= 0.0f;

                    if (duplicate || collinear)
                    {
                        polygon.erase(polygon.begin() + i);
                        changed = true;
                        break;
                    }
                }
            }
        }

        bool triangulate(
            std::vector<aiko::vec2> polygon,
            RoadJunctionGeometry& junction)
        {
            cleanPolygon(polygon);

            if (polygon.size() < 3 ||
                !isSimplePolygon(polygon))
            {
                return false;
            }

            float area = 0.0f;

            // Relative coordinates improve numerical stability.
            const aiko::vec2 origin = polygon.front();

            for (size_t i = 0; i < polygon.size(); ++i)
            {
                area += cross2(
                    polygon[i] - origin,
                    polygon[(i + 1) % polygon.size()] - origin);
            }

            if (!std::isfinite(area) ||
                std::abs(area) <= Epsilon)
            {
                return false;
            }

            if (area < 0.0f)
            {
                std::reverse(
                    polygon.begin(), polygon.end());
            }

            std::vector<size_t> indices(polygon.size());

            std::iota(indices.begin(), indices.end(), 0);

            while (indices.size() > 3)
            {
                bool foundEar = false;

                for (size_t i = 0; i < indices.size(); ++i)
                {
                    const size_t ia = indices[
                        (i + indices.size() - 1) %
                        indices.size()];

                    const size_t ib = indices[i];

                    const size_t ic = indices[
                        (i + 1) % indices.size()];

                    const auto a = polygon[ia];
                    const auto b = polygon[ib];
                    const auto c = polygon[ic];

                    if (orient(a, b, c) <= Epsilon)
                    {
                        continue;
                    }

                    bool containsVertex = false;

                    for (size_t index : indices)
                    {
                        if (index == ia ||
                            index == ib ||
                            index == ic)
                        {
                            continue;
                        }

                        if (pointInTriangle(
                                polygon[index], a, b, c))
                        {
                            containsVertex = true;
                            break;
                        }
                    }

                    if (containsVertex)
                    {
                        continue;
                    }

                    // Clockwise winding for Aiko.
                    junction.triangles.push_back({a, c, b});

                    indices.erase(indices.begin() + i);

                    foundEar = true;
                    break;
                }

                if (!foundEar)
                {
                    junction.triangles.clear();
                    return false;
                }
            }

            const auto a = polygon[indices[0]];
            const auto b = polygon[indices[1]];
            const auto c = polygon[indices[2]];

            if (orient(a, b, c) <= Epsilon)
            {
                junction.triangles.clear();
                return false;
            }

            junction.triangles.push_back({a, c, b});

            return true;
        }

        std::optional<RoadJunctionGeometry> buildJunction(
            const RoadNode& node,
            RoadLayout& layout,
            float cornerRadius)
        {
            std::vector<JunctionArm> arms;

            // Collect the roads connected to this node.
            for (size_t i = 0; i < layout.segments.size(); ++i)
            {
                const RoadLayoutSegment& segment =
                    layout.segments[i];

                const bool atStart =
                    segment.startId == node.id;

                const bool atEnd =
                    segment.endId == node.id;

                if (!atStart && !atEnd)
                {
                    continue;
                }

                const RoadSample& sample = atStart
                    ? segment.geometry.samples.front()
                    : segment.geometry.samples.back();

                const aiko::vec2 outward = atStart
                    ? sample.tangent
                    : sample.tangent * -1.0f;

                arms.push_back({
                    .segmentIndex = i,
                    .atStart = atStart,
                    .halfWidth = segment.geometry.width * 0.5f,
                    .angle = std::atan2(outward.y, outward.x),
                    .trim = 0.0f,
                    .tangent = outward
                });
            }

            // Dead ends do not require a junction.
            if (arms.size() < 2)
            {
                return std::nullopt;
            }

            std::sort(
                arms.begin(),
                arms.end(),
                [](const JunctionArm& a, const JunctionArm& b)
                {
                    return a.angle < b.angle;
                });

            float largestHalfWidth = 0.0f;

            for (const JunctionArm& arm : arms)
            {
                largestHalfWidth = std::max(
                    largestHalfWidth, arm.halfWidth);
            }

            for (JunctionArm& arm : arms)
            {
                arm.trim = largestHalfWidth + cornerRadius;
            }

            // Calculate extra setbacks for acute road angles.
            for (size_t i = 0; i < arms.size(); ++i)
            {
                JunctionArm& a = arms[i];
                JunctionArm& b =
                    arms[(i + 1) % arms.size()];

                const float denominator =
                    cross2(a.tangent, b.tangent);

                // Only the smaller CCW angular gap needs
                // this particular edge-intersection test.
                if (denominator <= Epsilon)
                {
                    continue;
                }

                const aiko::vec2 edgeA =
                    normalOf(a.tangent) * a.halfWidth;

                const aiko::vec2 edgeB =
                    normalOf(b.tangent) * -b.halfWidth;

                const aiko::vec2 delta = edgeB - edgeA;

                const float distanceA =
                    cross2(delta, b.tangent) / denominator;

                const float distanceB =
                    cross2(delta, a.tangent) / denominator;

                a.trim = std::max(
                    a.trim, distanceA + cornerRadius);

                b.trim = std::max(
                    b.trim, distanceB + cornerRadius);
            }

            // Find the actual road mouths after trimming.
            for (JunctionArm& arm : arms)
            {
                const RoadGeometry& geometry =
                    layout.segments[arm.segmentIndex].geometry;

                arm.trim = std::min(
                    arm.trim, geometry.length * 0.4f);

                if (arm.trim <= Epsilon)
                {
                    return std::nullopt;
                }

                const float distance = arm.atStart
                    ? arm.trim
                    : geometry.length - arm.trim;

                const RoadSample mouth =
                    RoadGeometryBuilder::sampleAtDistance(
                        geometry, distance);

                arm.tangent = arm.atStart
                    ? mouth.tangent
                    : mouth.tangent * -1.0f;

                // At the road's end, outward orientation
                // reverses the meanings of left and right.
                arm.left = arm.atStart
                    ? mouth.left
                    : mouth.right;

                arm.right = arm.atStart
                    ? mouth.right
                    : mouth.left;
            }

            RoadJunctionGeometry junction;
            junction.nodeId = node.id;

            std::vector<aiko::vec2> polygon;

            for (size_t i = 0; i < arms.size(); ++i)
            {
                const JunctionArm& a = arms[i];
                const JunctionArm& b =
                    arms[(i + 1) % arms.size()];

                polygon.push_back(a.right);
                polygon.push_back(a.left);

                const float chordLength =
                    aiko::math::length(b.right - a.left);

                if (!std::isfinite(chordLength) ||
                    chordLength <= Epsilon)
                {
                    return std::nullopt;
                }

                float handleA = chordLength / 3.0f;
                float handleB = chordLength / 3.0f;

                const float denominator =
                    cross2(a.tangent, b.tangent);

                if (std::abs(denominator) > Epsilon)
                {
                    const aiko::vec2 delta =
                        a.left - b.right;

                    const float distanceA =
                        cross2(delta, b.tangent) /
                        denominator;

                    const float distanceB =
                        cross2(delta, a.tangent) /
                        denominator;

                    if (distanceA > 0.0f &&
                        distanceB > 0.0f)
                    {
                        handleA = std::min(
                            distanceA * 0.55f,
                            chordLength * 2.0f);

                        handleB = std::min(
                            distanceB * 0.55f,
                            chordLength * 2.0f);
                    }
                }

                const CubicBezier corner{
                    .p0 = a.left,
                    .p1 = a.left - a.tangent * handleA,
                    .p2 = b.right - b.tangent * handleB,
                    .p3 = b.right
                };

                std::vector<aiko::vec2> cornerPoints;

                for (int step = 0;
                     step <= CornerSubdivisions;
                     ++step)
                {
                    const float t =
                        static_cast<float>(step) /
                        CornerSubdivisions;

                    const auto point = corner.evaluate(t);

                    if (!aiko::math::isfinite(point))
                    {
                        return std::nullopt;
                    }

                    cornerPoints.push_back(point);

                    // Mouth endpoints are already represented
                    // by the adjacent arms.
                    if (step > 0 &&
                        step < CornerSubdivisions)
                    {
                        polygon.push_back(point);
                    }
                }

                junction.corners.push_back(
                    std::move(cornerPoints));
            }

            if (!triangulate(std::move(polygon), junction))
            {
                // Invalid intersection: retain original roads.
                return std::nullopt;
            }

            // Commit trims only after junction generation succeeds.
            for (const JunctionArm& arm : arms)
            {
                RoadLayoutSegment& segment =
                    layout.segments[arm.segmentIndex];

                if (arm.atStart)
                {
                    segment.startTrim = arm.trim;
                }
                else
                {
                    segment.endTrim = arm.trim;
                }
            }

            return junction;
        }
    }

    RoadLayout RoadLayoutBuilder::build(
        const RoadNetwork& network,
        float cornerRadius)
    {
        RoadLayout layout;

        if (!std::isfinite(cornerRadius))
        {
            cornerRadius = 3.0f;
        }

        cornerRadius = std::max(0.0f, cornerRadius);

        // First generate every complete road.
        for (const RoadSegment& segment : network.segments())
        {
            const RoadNode* start =
                network.getNode(segment.startId);

            const RoadNode* end =
                network.getNode(segment.endId);

            if (start == nullptr || end == nullptr)
            {
                continue;
            }

            auto geometry = RoadGeometryBuilder::build(
                start->position,
                end->position,
                segment.profile,
                segment.curve);

            if (!geometry)
            {
                continue;
            }

            layout.segments.push_back({
                .id = segment.id,
                .startId = segment.startId,
                .endId = segment.endId,
                .profile = segment.profile,
                .geometry = std::move(*geometry)
            });
        }

        // Calculate junction geometry before trimming the roads.
        for (const RoadNode& node : network.nodes())
        {
            auto junction = buildJunction(
                node, layout, cornerRadius);

            if (junction)
            {
                layout.junctions.push_back(
                    std::move(*junction));
            }
        }

        // Trim all successful junction approaches.
        for (RoadLayoutSegment& segment : layout.segments)
        {
            if (segment.startTrim > 0.0f ||
                segment.endTrim > 0.0f)
            {
                segment.geometry = RoadGeometryBuilder::trim(
                    segment.geometry,
                    segment.startTrim,
                    segment.endTrim);
            }
        }

        return layout;
    }
}