#include "lane_network.h"

#include "math/math.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ts
{
    void LaneNetwork::clear()
    {
        m_connections.clear();
        m_lanes.clear();
    }

    bool LaneNetwork::addLane(Lane lane)
    {
        if (!lane.id.isValid() ||
            lane.startNodeId == InvalidNodeId ||
            lane.endNodeId == InvalidNodeId ||
            lane.startNodeId == lane.endNodeId ||
            lane.samples.size() < 2)
        {
            return false;
        }

        if (!std::isfinite(lane.length) ||
            lane.length <= 0.0f ||
            !std::isfinite(lane.width) ||
            lane.width <= 0.0f)
        {
            return false;
        }

        if (getLane(lane.id) != nullptr)
        {
            return false;
        }

        m_lanes.push_back(std::move(lane));

        return true;
    }

    const Lane* LaneNetwork::getLane(const LaneId& id) const
    {
        const auto it = std::find_if(
            m_lanes.begin(),
            m_lanes.end(),
            [&id](const Lane& lane)
            {
                return lane.id == id;
            });

        return it != m_lanes.end()
            ? &(*it)
            : nullptr;
    }

    void LaneNetwork::clearConnections()
{
    m_connections.clear();
}

const LaneConnection* LaneNetwork::getConnection(
    const LaneConnectionId& id) const
{
    const auto it = std::find_if(
        m_connections.begin(),
        m_connections.end(),
        [&id](const LaneConnection& connection)
        {
            return connection.id == id;
        });

    return it != m_connections.end()
        ? &(*it)
        : nullptr;
}

bool LaneNetwork::addConnection(
    LaneConnection connection)
{
    if (!connection.id.from.isValid() ||
        !connection.id.to.isValid() ||
        connection.id.from == connection.id.to ||
        connection.nodeId == InvalidNodeId ||
        connection.samples.size() < 2)
    {
        return false;
    }

    if (!std::isfinite(connection.length) ||
        connection.length <= 0.0f ||
        !std::isfinite(connection.turnAngle))
    {
        return false;
    }

    const Lane* from = getLane(connection.id.from);
    const Lane* to = getLane(connection.id.to);

    if (from == nullptr || to == nullptr)
    {
        return false;
    }

    if (from->endNodeId != connection.nodeId ||
        to->startNodeId != connection.nodeId)
    {
        return false;
    }

    if (getConnection(connection.id) != nullptr)
    {
        return false;
    }

    constexpr float EndpointTolerance = 0.001f;

    if (aiko::math::distanceSquared(
            connection.samples.front().position,
            from->samples.back().position)
            > EndpointTolerance * EndpointTolerance ||
        aiko::math::distanceSquared(
            connection.samples.back().position,
            to->samples.front().position)
            > EndpointTolerance * EndpointTolerance)
    {
        return false;
    }

    if (connection.samples.front().distance != 0.0f)
    {
        return false;
    }

    float previousDistance = -1.0f;

    for (const LaneSample& sample : connection.samples)
    {
        if (!aiko::math::isfinite(sample.position) ||
            !aiko::math::isfinite(sample.tangent) ||
            !std::isfinite(sample.distance) ||
            sample.distance <= previousDistance)
        {
            return false;
        }

        previousDistance = sample.distance;
    }

    if (std::abs(previousDistance - connection.length)
        > EndpointTolerance)
    {
        return false;
    }

    m_connections.push_back(std::move(connection));

    return true;
}
}