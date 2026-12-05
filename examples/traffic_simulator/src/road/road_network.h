#pragma once

#include "road_node.h"
#include "road_profile.h"
#include "road_segment.h"
#include "road_types.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ts
{
    struct RoadSplitResult
    {
        SegmentId originalId = InvalidSegmentId;
        SegmentId firstId    = InvalidSegmentId;
        SegmentId secondId   = InvalidSegmentId;
        NodeId startId       = InvalidNodeId;
        NodeId endId         = InvalidNodeId;
        NodeId nodeId        = InvalidNodeId;
    };

    class RoadNetwork
    {
    public:
        [[nodiscard]] std::uint64_t revision() const
        {
            return m_revision;
        }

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
        std::optional<RoadSplitResult> splitSegment(SegmentId id, float t);

        void clear();
        std::span<const RoadSplitResult> pendingSplits() const
        {
            return m_pendingSplits;
        }
        void clearPendingSplits()
        {
            m_pendingSplits.clear();
        }
        bool setJunctionCornerRadius(float radius);
        [[nodiscard]] float junctionCornerRadius() const
        {
            return m_junctionCornerRadius;
        }

    private:
        std::uint64_t m_revision     = 0;
        float m_junctionCornerRadius = 3.0f;
        bool hasValidLayout() const;

        static bool isValidPosition(aiko::vec2 position);
        static bool isValidSegmentLength(aiko::vec2 start, aiko::vec2 end);

        std::vector<RoadSplitResult> m_pendingSplits;
        std::vector<RoadNode> m_nodes;
        std::vector<RoadSegment> m_segments;

        NodeId m_nextNodeId       = 1;
        SegmentId m_nextSegmentId = 1;
    };
}
