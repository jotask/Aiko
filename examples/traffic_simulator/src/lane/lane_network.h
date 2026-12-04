#pragma once

#include "lane.h"

#include <span>
#include <vector>

namespace ts
{
    class LaneNetwork
    {
    public:
        void clear();

        bool addLane(Lane lane);

        const Lane* getLane(const LaneId& id) const;

        std::span<const Lane> lanes() const { return m_lanes; }

    private:
        std::vector<Lane> m_lanes;
    };
}