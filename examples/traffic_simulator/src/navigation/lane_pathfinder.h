#pragma once

#include "lane_graph.h"
#include "lane_route.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <queue>
#include <utility>

namespace ts
{
    class LanePathfinder
    {
    public:
        // Route from the beginning of the origin lane to the end of the destination lane.
        static std::optional<LaneRoute> find(const LaneGraph& graph, const LaneId& origin, const LaneId& destination)
        {
            const auto start = graph.indexOf(origin);
            const auto goal  = graph.indexOf(destination);
            if (!start || !goal)
                return std::nullopt;
            const auto& vertices = graph.vertices();
            const auto count     = vertices.size();
            const auto infinity  = std::numeric_limits<double>::infinity();
            std::vector<double> distance(count, infinity);
            struct Predecessor
            {
                std::size_t vertex;
                LaneConnectionId connection;
            };
            std::vector<std::optional<Predecessor>> previous(count);
            using Entry = std::pair<double, std::size_t>;
            std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> queue;
            distance[*start] = vertices[*start].length;
            queue.emplace(distance[*start], *start);
            while (!queue.empty())
            {
                const auto [cost, current] = queue.top();
                queue.pop();
                if (cost > distance[current])
                    continue;
                if (current == *goal)
                    break;
                for (const auto& edge: vertices[current].outgoing)
                {
                    const double candidate = cost + edge.cost;
                    if (candidate >= distance[edge.target])
                        continue;
                    distance[edge.target] = candidate;
                    previous[edge.target] = Predecessor{current, edge.connection};
                    queue.emplace(candidate, edge.target);
                }
            }
            if (!std::isfinite(distance[*goal]))
                return std::nullopt;
            LaneRoute route;
            route.length = distance[*goal];
            auto current = *goal;
            route.lanes.push_back(vertices[current].id);
            while (current != *start)
            {
                if (!previous[current])
                    return std::nullopt;
                route.connections.push_back(previous[current]->connection);
                current = previous[current]->vertex;
                route.lanes.push_back(vertices[current].id);
            }
            std::reverse(route.lanes.begin(), route.lanes.end());
            std::reverse(route.connections.begin(), route.connections.end());
            return route;
        }
    };
}
