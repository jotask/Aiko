#include "lane_connection_builder.h"

#include "geometry/cubic_bezier.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace ts
{
    namespace
    {
        constexpr float Epsilon              = 0.000001f;
        constexpr float ContainmentTolerance = 0.0001f;

        float cross2(aiko::vec2 a, aiko::vec2 b)
        {
            return a.x * b.y - a.y * b.x;
        }

        bool pointInTriangle(aiko::vec2 point, aiko::vec2 a, aiko::vec2 b, aiko::vec2 c)
        {
            const float ab = cross2(b - a, point - a);
            const float bc = cross2(c - b, point - b);
            const float ca = cross2(a - c, point - c);

            const bool negative = ab < -ContainmentTolerance || bc < -ContainmentTolerance || ca < -ContainmentTolerance;

            const bool positive = ab > ContainmentTolerance || bc > ContainmentTolerance || ca > ContainmentTolerance;

            return !(negative && positive);
        }

        bool pointInsideJunction(aiko::vec2 point, const RoadJunctionGeometry& junction)
        {
            for (const auto& triangle: junction.triangles)
            {
                if (pointInTriangle(point, triangle[0], triangle[1], triangle[2]))
                {
                    return true;
                }
            }

            return false;
        }

        uint32_t mapLaneIndex(uint32_t index, uint32_t sourceCount, uint32_t targetCount)
        {
            if (sourceCount <= 1 || targetCount <= 1)
            {
                return 0;
            }

            const float normalized = static_cast<float>(index) / static_cast<float>(sourceCount - 1);

            return static_cast<uint32_t>(std::round(normalized * static_cast<float>(targetCount - 1)));
        }

        uint32_t countDirectionalLanes(const LaneNetwork& network, const LaneId& id)
        {
            uint32_t count = 0;

            for (const Lane& lane: network.lanes())
            {
                if (lane.id.segmentId == id.segmentId && lane.id.direction == id.direction)
                {
                    ++count;
                }
            }

            return count;
        }

        bool validSettings(const LaneConnectionSettings& settings)
        {
            return std::isfinite(settings.sampleSpacing) && settings.sampleSpacing > 0.0f &&

                   std::isfinite(settings.handleScale) && settings.handleScale > 0.0f &&

                   std::isfinite(settings.straightAngleThreshold) && std::isfinite(settings.uTurnAngleThreshold) &&

                   settings.straightAngleThreshold >= 0.0f && settings.uTurnAngleThreshold <= 180.0f &&

                   settings.straightAngleThreshold < settings.uTurnAngleThreshold &&

                   settings.minimumSamples >= 2 && settings.maximumSamples >= settings.minimumSamples && settings.maximumSamples <= 4096;
        }
    }

    std::optional<LaneConnection> LaneConnectionBuilder::buildManualConnection(const Lane& from, const Lane& to, const RoadJunctionGeometry& junction, const LaneConnectionSettings& settings)
    {
        if (!validSettings(settings) || from.id == to.id || from.samples.size() < 2 || to.samples.size() < 2 || from.endNodeId != junction.nodeId || to.startNodeId != junction.nodeId)
        {
            return std::nullopt;
        }

        const float angle = calculateTurnAngle(from, to);

        if (!std::isfinite(angle))
        {
            return std::nullopt;
        }

        const LaneTurnType type = from.id.segmentId == to.id.segmentId ? LaneTurnType::UTurn : classifyTurn(angle, settings);

        LaneConnectionSettings manualSettings = settings;

        // Manual rules bypass automatic traffic restrictions,
        // but never bypass junction containment validation.
        manualSettings.validateJunctionContainment = true;

        return buildConnection(from, to, junction, type, angle, manualSettings);
    }

    float LaneConnectionBuilder::calculateTurnAngle(const Lane& from, const Lane& to)
    {
        const aiko::vec2 incoming = from.samples.back().tangent;

        const aiko::vec2 outgoing = to.samples.front().tangent;

        const float dot = aiko::math::dot(incoming, outgoing);

        const float cross = cross2(incoming, outgoing);

        return std::atan2(cross, dot) * (180.0f / std::numbers::pi_v<float>);
    }

    LaneTurnType LaneConnectionBuilder::classifyTurn(float angle, const LaneConnectionSettings& settings)
    {
        const float absoluteAngle = std::abs(angle);

        if (absoluteAngle >= settings.uTurnAngleThreshold)
        {
            return LaneTurnType::UTurn;
        }

        if (absoluteAngle <= settings.straightAngleThreshold)
        {
            return LaneTurnType::Straight;
        }

        return angle > 0.0f ? LaneTurnType::Left : LaneTurnType::Right;
    }

    bool LaneConnectionBuilder::isTurnAllowed(LaneTurnType type, const LaneConnectionSettings& settings)
    {
        switch (type)
        {
            case LaneTurnType::Straight:
                return settings.allowStraight;

            case LaneTurnType::Left:
                return settings.allowLeftTurns;

            case LaneTurnType::Right:
                return settings.allowRightTurns;

            case LaneTurnType::UTurn:
                return settings.allowUTurns;
        }

        return false;
    }

    bool LaneConnectionBuilder::shouldConnect(const Lane& from, const Lane& to, uint32_t incomingLaneCount, uint32_t outgoingLaneCount, LaneTurnType type)
    {
        if (incomingLaneCount == 0 || outgoingLaneCount == 0 || from.id.index >= incomingLaneCount || to.id.index >= outgoingLaneCount)
        {
            return false;
        }

        switch (type)
        {
            case LaneTurnType::Straight:
            {
                const uint32_t mappedOutgoing = mapLaneIndex(from.id.index, incomingLaneCount, outgoingLaneCount);

                const uint32_t mappedIncoming = mapLaneIndex(to.id.index, outgoingLaneCount, incomingLaneCount);

                return mappedOutgoing == to.id.index || mappedIncoming == from.id.index;
            }

            case LaneTurnType::Left:
            {
                return from.id.index == 0 && to.id.index == 0;
            }

            case LaneTurnType::Right:
            {
                return from.id.index == incomingLaneCount - 1 && to.id.index == outgoingLaneCount - 1;
            }

            case LaneTurnType::UTurn:
            {
                return from.id.index == 0 && to.id.index == 0;
            }
        }

        return false;
    }

    std::optional<LaneConnection> LaneConnectionBuilder::buildConnection(const Lane& from, const Lane& to, const RoadJunctionGeometry& junction, LaneTurnType type, float angle, const LaneConnectionSettings& settings)
    {
        if (from.samples.empty() || to.samples.empty())
        {
            return std::nullopt;
        }

        const LaneSample& start = from.samples.back();
        const LaneSample& end   = to.samples.front();

        const float chordLength = aiko::math::length(end.position - start.position);

        if (!std::isfinite(chordLength) || chordLength <= Epsilon)
        {
            return std::nullopt;
        }

        float baseHandleLength = chordLength / 3.0f;

        // Estimate a suitable handle length using
        // the intersection of the endpoint tangent lines.
        const float denominator = cross2(start.tangent, end.tangent);

        if (std::abs(denominator) > Epsilon)
        {
            const aiko::vec2 delta = end.position - start.position;

            const float distanceA = cross2(delta, end.tangent) / denominator;

            const float distanceB = cross2(start.tangent, delta) / denominator;

            if (distanceA > 0.0f && distanceB > 0.0f)
            {
                baseHandleLength = std::min(distanceA, distanceB) * 0.55f;
            }
        }

        baseHandleLength = std::clamp(baseHandleLength * settings.handleScale, chordLength * 0.05f, chordLength * 2.0f);

        constexpr float AttemptScales[] = {1.0f, 0.75f, 0.5f, 0.25f, 1.25f, 1.5f};

        for (float scale: AttemptScales)
        {
            const float handleLength = baseHandleLength * scale;

            const CubicBezier curve{.p0 = start.position,

                                    .p1 = start.position + start.tangent * handleLength,

                                    .p2 = end.position - end.tangent * handleLength,

                                    .p3 = end.position};

            const float estimatedLength = aiko::math::length(curve.p1 - curve.p0) + aiko::math::length(curve.p2 - curve.p1) + aiko::math::length(curve.p3 - curve.p2);

            if (!std::isfinite(estimatedLength))
            {
                continue;
            }

            const uint32_t subdivisions = static_cast<uint32_t>(std::clamp(std::ceil(estimatedLength / settings.sampleSpacing), static_cast<float>(settings.minimumSamples), static_cast<float>(settings.maximumSamples)));

            LaneConnection connection;

            connection.id = {.from = from.id, .to = to.id};

            connection.nodeId    = junction.nodeId;
            connection.turnType  = type;
            connection.turnAngle = angle;

            connection.samples.reserve(subdivisions + 1);

            bool valid = true;

            float accumulatedDistance = 0.0f;

            for (uint32_t i = 0; i <= subdivisions; ++i)
            {
                const float t = static_cast<float>(i) / static_cast<float>(subdivisions);

                const aiko::vec2 position = curve.evaluate(t);

                const aiko::vec2 derivative = curve.derivative(t);

                const float derivativeLength = aiko::math::length(derivative);

                if (!aiko::math::isfinite(position) || !std::isfinite(derivativeLength) || derivativeLength <= Epsilon)
                {
                    valid = false;
                    break;
                }

                const aiko::vec2 tangent = derivative / derivativeLength;

                if (settings.validateJunctionContainment && !pointInsideJunction(position, junction))
                {
                    valid = false;
                    break;
                }

                if (!connection.samples.empty())
                {
                    const auto& previous = connection.samples.back();

                    const float distance = aiko::math::length(position - previous.position);

                    if (!std::isfinite(distance) || distance <= Epsilon)
                    {
                        valid = false;
                        break;
                    }

                    // Also validate the middle of the
                    // generated polyline segment.
                    if (settings.validateJunctionContainment)
                    {
                        const auto midpoint = (previous.position + position) * 0.5f;

                        if (!pointInsideJunction(midpoint, junction))
                        {
                            valid = false;
                            break;
                        }
                    }

                    const float nextDistance = accumulatedDistance + distance;

                    if (!std::isfinite(nextDistance) || nextDistance <= accumulatedDistance)
                    {
                        valid = false;
                        break;
                    }

                    accumulatedDistance = nextDistance;
                }

                connection.samples.push_back({.position = position, .tangent = tangent, .distance = accumulatedDistance});
            }

            if (!valid || connection.samples.size() < 2 || accumulatedDistance <= Epsilon)
            {
                continue;
            }

            connection.length = accumulatedDistance;

            return connection;
        }

        // No suitable connection was found.
        return std::nullopt;
    }

    void LaneConnectionBuilder::build(LaneNetwork& network, const RoadLayout& layout, const LaneConnectionSettings& settings, TrafficManager& traffic)
    {
        network.clearConnections();

        if (!validSettings(settings))
        {
            return;
        }

        for (const RoadJunctionGeometry& junction: layout.junctions)
        {

            const JunctionConnections* stored = traffic.getJunction(junction.nodeId);

            const bool automatic = stored == nullptr || stored->automatic;
            const auto contains  = [](const auto& definitions, const LaneConnectionId& id) { return std::any_of(definitions.begin(), definitions.end(), [&](const auto& definition) { return definition.id == id; }); };

            std::vector<const Lane*> incoming;
            std::vector<const Lane*> outgoing;

            for (const Lane& lane: network.lanes())
            {
                if (lane.samples.size() < 2)
                {
                    continue;
                }

                if (lane.endNodeId == junction.nodeId)
                {
                    incoming.push_back(&lane);
                }

                if (lane.startNodeId == junction.nodeId)
                {
                    outgoing.push_back(&lane);
                }
            }

            if (automatic)
                for (const Lane* from: incoming)
                {
                    const uint32_t incomingLaneCount = countDirectionalLanes(network, from->id);

                    for (const Lane* to: outgoing)
                    {
                        if (from->id == to->id)
                        {
                            continue;
                        }

                        const LaneConnectionId id{.from = from->id, .to = to->id};
                        if (stored && (contains(stored->disabledOverrides, id) || contains(stored->enabledOverrides, id)))
                            continue;

                        const float angle = calculateTurnAngle(*from, *to);

                        if (!std::isfinite(angle))
                        {
                            continue;
                        }

                        const bool sameSegment = from->id.segmentId == to->id.segmentId;

                        const LaneTurnType type = sameSegment ? LaneTurnType::UTurn : classifyTurn(angle, settings);

                        if (!isTurnAllowed(type, settings))
                        {
                            continue;
                        }

                        const uint32_t outgoingLaneCount = countDirectionalLanes(network, to->id);

                        if (!shouldConnect(*from, *to, incomingLaneCount, outgoingLaneCount, type))
                        {
                            continue;
                        }

                        auto connection = buildConnection(*from, *to, junction, type, angle, settings);

                        if (connection)
                        {
                            network.addConnection(std::move(*connection));
                        }
                    }
                }

            // Explicit additions bypass automatic turn selection, but still
            // use the existing manual geometry validation.
            if (stored)
            {
                for (const auto& definition: stored->enabledOverrides)
                {
                    const auto* from = network.getLane(definition.id.from);
                    const auto* to   = network.getLane(definition.id.to);
                    if (!from || !to)
                        continue;
                    if (auto connection = buildManualConnection(*from, *to, junction, settings))
                        network.addConnection(std::move(*connection));
                }
            }
            traffic.refreshJunction(junction.nodeId, network.connections());
        }
    }
}
