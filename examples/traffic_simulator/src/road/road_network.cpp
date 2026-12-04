#include "road_network.h"
#include <cmath>

#include "road_geometry_builder.h"

#include <algorithm>

namespace ts
{

    RoadNetwork::RoadNetwork()
    {}

    RoadNetwork::~RoadNetwork()
    {
        clear();
    }

    NodeId RoadNetwork::addNode(aiko::vec2 position)
    {
        if (isValidPosition(position) == false)
        {
            return InvalidNodeId;
        }
        if (m_nextNodeId == InvalidNodeId)
        {
            return InvalidNodeId;
        }
        m_nodes.push_back({.id = m_nextNodeId++, .position = position});
        ++m_revision;
        return m_nodes.back().id;
    }

    const RoadNode* RoadNetwork::getNode(NodeId id) const
    {
        for (const RoadNode& node: m_nodes)
        {
            if (node.id == id)
            {
                return &node;
            }
        }
        return nullptr;
    }

    SegmentId RoadNetwork::addSegment(NodeId start, NodeId end, RoadProfile profile, const RoadCurve& curve)
    {
        if (start == end)
        {
            return InvalidSegmentId;
        }

        const RoadNode* startNode = getNode(start);
        const RoadNode* endNode   = getNode(end);

        if (startNode == nullptr || endNode == nullptr)
        {
            return InvalidSegmentId;
        }

        if (profile.isValid() == false)
        {
            return InvalidSegmentId;
        }

        if (isValidSegmentLength(startNode->position, endNode->position) == false)
        {
            return InvalidSegmentId;
        }

        for (const RoadSegment& segment: m_segments)
        {
            const bool sameDirection     = segment.startId == start && segment.endId == end;
            const bool oppositeDirection = segment.startId == end && segment.endId == start;
            if (sameDirection || oppositeDirection)
            {
                return InvalidSegmentId;
            }
        }

        if (m_nextSegmentId == InvalidSegmentId)
        {
            return InvalidSegmentId;
        }

        if (RoadGeometryBuilder::build(startNode->position, endNode->position, profile, curve) == std::nullopt)
        {
            return InvalidSegmentId;
        }

        m_segments.push_back({
                .id      = m_nextSegmentId++,
                .startId = start,
                .endId   = end,
                .profile = profile,
                .curve   = curve,
        });
        ++m_revision;
        return m_segments.back().id;
    }

    const RoadSegment* RoadNetwork::getSegment(SegmentId id) const
    {
        for (const RoadSegment& segment: m_segments)
        {
            if (segment.id == id)
            {
                return &segment;
            }
        }
        return nullptr;
    }

    bool RoadNetwork::setPosition(NodeId id, aiko::vec2 position)
    {
        if (isValidPosition(position) == false)
        {
            return false;
        }
        for (RoadNode& node: m_nodes)
        {
            if (node.id != id)
            {
                continue;
            }

            for (const RoadSegment& segment: m_segments)
            {
                NodeId otherId = InvalidNodeId;

                if (segment.startId == id)
                {
                    otherId = segment.endId;
                }
                else if (segment.endId == id)
                {
                    otherId = segment.startId;
                }
                else
                {
                    continue;
                }

                const RoadNode* other = getNode(otherId);

                if (other == nullptr)
                {
                    return false;
                }

                if (isValidSegmentLength(position, other->position) == false)
                {
                    return false;
                }

                const RoadNode* start = getNode(segment.startId);
                const RoadNode* end   = getNode(segment.endId);

                if (start == nullptr || end == nullptr)
                {
                    return false;
                }

                const aiko::vec2 startPosition = segment.startId == id ? position : start->position;
                const aiko::vec2 endPosition   = segment.endId == id ? position : end->position;

                if (RoadGeometryBuilder::build(startPosition, endPosition, segment.profile, segment.curve) == std::nullopt)
                {
                    return false;
                }
            }
            if (node.position.x == position.x &&
                node.position.y == position.y)
            {
                return true;
            }
            node.position = position;
            ++m_revision;
            return true;
        }
        return false;
    }

    bool RoadNetwork::setCurve(SegmentId id, const RoadCurve& curve)
    {
        const auto it = std::find_if(m_segments.begin(), m_segments.end(), [id](const RoadSegment& segment) { return segment.id == id; });

        if (it == m_segments.end())
        {
            return false;
        }

        const RoadNode* start = getNode(it->startId);
        const RoadNode* end   = getNode(it->endId);

        if (start == nullptr || end == nullptr)
        {
            return false;
        }

        if (RoadGeometryBuilder::build(start->position, end->position, it->profile, curve) == std::nullopt)
        {
            return false;
        }

        if (it->curve.type == curve.type &&
            it->curve.startControlOffset.x == curve.startControlOffset.x &&
            it->curve.startControlOffset.y == curve.startControlOffset.y &&
            it->curve.endControlOffset.x == curve.endControlOffset.x &&
            it->curve.endControlOffset.y == curve.endControlOffset.y)
        {
            return true;
        }
        it->curve = curve;
        ++m_revision;

        return true;
    }

    bool RoadNetwork::setProfile(SegmentId id, const RoadProfile& profile)
    {
        const auto it = std::find_if(m_segments.begin(), m_segments.end(), [id](const RoadSegment& segment) { return segment.id == id; });

        if (it == m_segments.end())
        {
            return false;
        }

        const RoadNode* start = getNode(it->startId);
        const RoadNode* end   = getNode(it->endId);

        if (start == nullptr || end == nullptr)
        {
            return false;
        }

        if (!RoadGeometryBuilder::build(start->position, end->position, profile, it->curve))
        {
            return false;
        }

        if (it->profile.forwardLaneCount == profile.forwardLaneCount &&
            it->profile.backwardLaneCount == profile.backwardLaneCount &&
            it->profile.laneWidth == profile.laneWidth &&
            it->profile.shoulderWidth == profile.shoulderWidth)
        {
            return true;
        }
        it->profile = profile;
        ++m_revision;

        return true;
    }

    bool RoadNetwork::removeNode(NodeId id)
    {
        if (id == InvalidNodeId)
        {
            return false;
        }
        auto toErase = std::find_if(m_nodes.begin(), m_nodes.end(), [id](const RoadNode& other) { return other.id == id; });
        if (toErase == m_nodes.end())
        {
            return false;
        }
        auto eraseIf = [id](const RoadSegment& segment) -> bool { return segment.startId == id || segment.endId == id; };
        std::erase_if(m_segments, eraseIf);
        m_nodes.erase(toErase);
        ++m_revision;
        return true;
    }

    std::optional<RoadSplitResult> RoadNetwork::splitSegment(SegmentId id, float t)
    {
        const RoadSegment* segment = getSegment(id);
        if (segment == nullptr || !std::isfinite(t) || t <= 0.001f || t >= 0.999f)
        {
            return std::nullopt;
        }

        // Copy values before adding anything to the vectors.
        const RoadSegment old = *segment;
        const RoadNode* start = getNode(old.startId);
        const RoadNode* end = getNode(old.endId);
        if (start == nullptr || end == nullptr)
        {
            return std::nullopt;
        }
        const auto p0 = start->position;
        const auto p3 = end->position;
        const auto lerp = [t](aiko::vec2 a, aiko::vec2 b) { return a + (b - a) * t; };
        auto position = lerp(p0, p3);
        RoadCurve first = old.curve;
        RoadCurve second = old.curve;
        if (old.curve.type == RoadCurveType::CubicBezier)
        {
            const auto p1 = p0 + old.curve.startControlOffset;
            const auto p2 = p3 + old.curve.endControlOffset;
            const auto a = lerp(p0, p1);
            const auto b = lerp(p1, p2);
            const auto c = lerp(p2, p3);
            const auto d = lerp(a, b);
            const auto e = lerp(b, c);
            position = lerp(d, e);
            first.startControlOffset = a - p0;
            first.endControlOffset = d - position;
            second.startControlOffset = e - position;
            second.endControlOffset = c - p3;
        }
        if (!isValidSegmentLength(p0, position) || !isValidSegmentLength(position, p3) ||
            !RoadGeometryBuilder::build(p0, position, old.profile, first) ||
            !RoadGeometryBuilder::build(position, p3, old.profile, second))
        {
            return std::nullopt;
        }
        const NodeId node = addNode(position);
        if (node == InvalidNodeId) return std::nullopt;
        const SegmentId firstId = addSegment(old.startId, node, old.profile, first);
        const SegmentId secondId = firstId == InvalidSegmentId ? InvalidSegmentId :
            addSegment(node, old.endId, old.profile, second);
        if (firstId == InvalidSegmentId || secondId == InvalidSegmentId || !removeSegment(id))
        {
            removeNode(node);
            return std::nullopt;
        }
        return RoadSplitResult{.originalId = id, .firstId = firstId, .secondId = secondId,
            .startId = old.startId, .endId = old.endId, .nodeId = node};
    }

    bool RoadNetwork::removeSegment(SegmentId id)
    {
        if (id == InvalidSegmentId)
        {
            return false;
        }
        auto toErase = std::find_if(m_segments.begin(), m_segments.end(), [id](const RoadSegment& other) { return other.id == id; });
        if (toErase == m_segments.end())
        {
            return false;
        }
        m_segments.erase(toErase);
        ++m_revision;
        return true;
    }

    void RoadNetwork::clear()
    {
        ++m_revision;
        m_nodes.clear();
        m_segments.clear();
    }

    bool RoadNetwork::isValidPosition(aiko::vec2 position)
    {
        return aiko::math::isfinite(position);
    }

    bool RoadNetwork::isValidSegmentLength(aiko::vec2 start, aiko::vec2 end)
    {
        const float distanceSquared = aiko::math::distanceSquared(start, end);
        return aiko::math::isfinite(distanceSquared) && distanceSquared >= MinSegmentLength * MinSegmentLength;
    }

}
