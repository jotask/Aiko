#include "road_network.h"

#include "road_geometry_builder.h"

#include <algorithm>

namespace ts
{

    RoadNetwork::RoadNetwork()
    {

    }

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
        m_nodes.push_back({
            .id = m_nextNodeId++,
            .position = position
        });
        return m_nodes.back().id;
    }

    const RoadNode* RoadNetwork::getNode(NodeId id) const
    {
        for (const RoadNode& node : m_nodes)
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
        const RoadNode* endNode = getNode(end);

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

        for (const RoadSegment& segment : m_segments)
        {
            const bool sameDirection = segment.startId == start && segment.endId == end;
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
            .id = m_nextSegmentId++,
            .startId = start,
            .endId = end,
            .profile = profile,
            .curve = curve,
        });
        return m_segments.back().id;
    }

    const RoadSegment* RoadNetwork::getSegment(SegmentId id) const
    {
        for (const RoadSegment& segment : m_segments)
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
        for (RoadNode& node : m_nodes)
        {
            if (node.id != id)
            {
                continue;
            }

            for (const RoadSegment& segment : m_segments)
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
                const RoadNode* end = getNode(segment.endId);

                if (start == nullptr || end == nullptr)
                {
                    return false;
                }

                const aiko::vec2 startPosition = segment.startId == id ? position : start->position;
                const aiko::vec2 endPosition = segment.endId == id ? position : end->position;

                if (RoadGeometryBuilder::build(startPosition, endPosition,segment.profile,segment.curve) == std::nullopt)
                {
                    return false;
                }
            }
            node.position = position;
            return true;
        }
        return false;
    }

    bool RoadNetwork::setCurve(SegmentId id,const RoadCurve& curve)
    {
        const auto it = std::find_if(
            m_segments.begin(),
            m_segments.end(),
            [id](const RoadSegment& segment)
            {
                return segment.id == id;
            });

        if (it == m_segments.end())
        {
            return false;
        }

        const RoadNode* start = getNode(it->startId);
        const RoadNode* end = getNode(it->endId);

        if (start == nullptr || end == nullptr)
        {
            return false;
        }

        if (RoadGeometryBuilder::build(start->position, end->position, it->profile, curve) == std::nullopt)
        {
            return false;
        }

        it->curve = curve;

        return true;
    }

    bool RoadNetwork::setProfile(
        SegmentId id,
        const RoadProfile& profile)
    {
        const auto it = std::find_if(
            m_segments.begin(),
            m_segments.end(),
            [id](const RoadSegment& segment)
            {
                return segment.id == id;
            });

        if (it == m_segments.end())
        {
            return false;
        }

        const RoadNode* start = getNode(it->startId);
        const RoadNode* end = getNode(it->endId);

        if (start == nullptr || end == nullptr)
        {
            return false;
        }

        if (!RoadGeometryBuilder::build(
                start->position,
                end->position,
                profile,
                it->curve))
        {
            return false;
        }

        it->profile = profile;

        return true;
    }

    bool RoadNetwork::removeNode(NodeId id)
    {
        if (id == InvalidNodeId)
        {
            return false;
        }
        auto toErase = std::find_if(m_nodes.begin(), m_nodes.end(), [id](const RoadNode& other){ return other.id == id; });
        if (toErase == m_nodes.end())
        {
            return false;
        }
        auto eraseIf = [id](const RoadSegment& segment) -> bool { return segment.startId == id || segment.endId == id;};
        std::erase_if(m_segments, eraseIf);
        m_nodes.erase(toErase);
        return true;
    }

    bool RoadNetwork::removeSegment(SegmentId id)
    {
        if (id == InvalidSegmentId)
        {
            return false;
        }
        auto toErase = std::find_if(m_segments.begin(), m_segments.end(), [id](const RoadSegment& other){ return other.id == id; });
        if (toErase == m_segments.end())
        {
            return false;
        }
        m_segments.erase(toErase);
        return true;
    }

    void RoadNetwork::clear()
    {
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
