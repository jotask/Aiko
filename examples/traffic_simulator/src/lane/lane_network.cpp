#include "lane_network.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ts
{
    void LaneNetwork::clear()
    {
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
}