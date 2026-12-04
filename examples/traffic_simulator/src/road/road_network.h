#pragma once

#include "road_node.h"
#include "road_profile.h"
#include "road_segment.h"
#include "road_types.h"

#include <span>
#include <vector>

namespace ts
{
    class RoadNetwork
    {
    public:
        RoadNetwork();
        ~RoadNetwork();

        NodeId addNode(aiko::vec2 position);
        const RoadNode* getNode(NodeId id) const;

        SegmentId addSegment(NodeId start, NodeId end, RoadProfile profile, const RoadCurve& curve = {});
        const RoadSegment* getSegment(SegmentId id) const;

        std::span<const RoadNode> nodes() const
        {
            return m_nodes;
        }
        std::span<const RoadSegment> segments() const
        {
            return m_segments;
        }

        bool setPosition(NodeId id, aiko::vec2 position);
        bool setCurve(SegmentId id, const RoadCurve& curve);
        bool setProfile(SegmentId id, const RoadProfile& profile);

        bool removeNode(NodeId id);
        bool removeSegment(SegmentId id);

        void clear();

    private:
        static bool isValidPosition(aiko::vec2 position);
        static bool isValidSegmentLength(aiko::vec2 start, aiko::vec2 end);

        std::vector<RoadNode> m_nodes;
        std::vector<RoadSegment> m_segments;

        NodeId m_nextNodeId       = 1;
        SegmentId m_nextSegmentId = 1;
    };
}
