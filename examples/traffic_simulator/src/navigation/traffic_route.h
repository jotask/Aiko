#pragma once

#include "demand/traffic_endpoint.h"
#include "lane_pathfinder.h"

#include <optional>

namespace ts
{
    struct TrafficRoute
    {
        LaneRoute route;
        float startDistance = 0.0f;
        float endDistance   = 0.0f;
    };

    // Existing Dijkstra minimizes full lane distances. For distinct fixed
    // endpoints, the omitted start/end portions are constant across routes.
    inline std::optional<TrafficRoute> findTrafficRoute(const LaneGraph& graph, const LaneNetwork& network, const TrafficEndpoint& from, const TrafficEndpoint& to)
    {
        const auto* a = network.getLane(from.lane);
        const auto* b = network.getLane(to.lane);
        if (!a || !b || !graph.indexOf(from.lane) || !graph.indexOf(to.lane))
            return std::nullopt;
        const float start = std::clamp(from.fraction, 0.0f, 1.0f) * a->length;
        const float end   = std::clamp(to.fraction, 0.0f, 1.0f) * b->length;
        std::optional<LaneRoute> route;
        if (from.lane != to.lane || end > start + 0.001f)
        {
            route = LanePathfinder::find(graph, from.lane, to.lane);
        }
        else if (end < start - 0.001f)
        {
            // A destination behind us requires a real directed cycle.
            const auto index = *graph.indexOf(from.lane);
            for (const auto& edge: graph.vertices()[index].outgoing)
            {
                auto tail              = LanePathfinder::find(graph, graph.vertices()[edge.target].id, to.lane);
                const auto* connection = network.getConnection(edge.connection);
                if (!tail || !connection)
                    continue;
                tail->length += a->length + connection->length;
                tail->lanes.insert(tail->lanes.begin(), from.lane);
                tail->connections.insert(tail->connections.begin(), edge.connection);
                if (!route || tail->length < route->length)
                    route = std::move(tail);
            }
        }
        if (!route)
            return std::nullopt;
        route->length -= start + (b->length - end);
        if (!std::isfinite(route->length) || route->length <= 0.001)
            return std::nullopt;
        return TrafficRoute{std::move(*route), start, end};
    }
}
