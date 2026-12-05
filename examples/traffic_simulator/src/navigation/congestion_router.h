#pragma once
#include "city/city_traffic_models.h"
#include "navigation/traffic_route.h"

#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <tuple>

namespace ts
{
    class CongestionRouter
    {
        using Key = std::tuple<SegmentId, LaneDirection, unsigned>;
        struct Observation
        {
            float count = 0, speed = 0, occupied = 0;
        };
        static Key key(const LaneId& l)
        {
            return {l.segmentId, l.direction, l.index};
        }

    public:
        void clear()
        {
            m_seconds.clear();
            m_age = 0;
        }
        template<class Vehicles>
        void update(float dt, const LaneNetwork& network, const Vehicles& vehicles)
        {
            m_age += dt;
            if (m_age < 1.0f && !m_seconds.empty())
                return;
            m_age = 0;
            std::map<Key, Observation> samples;
            for (const auto& v: vehicles)
            {
                if (v.laneIndex >= v.trip.route.lanes.size())
                    continue;
                const auto& id = v.trip.route.lanes[v.laneIndex];
                auto& s        = samples[key(id)];
                s.count += 1;
                s.speed += v.speed;
                s.occupied += v.length + v.driver.minimumGap;
            }
            std::map<Key, double> next;
            for (const auto& l: network.lanes())
            {
                const auto it       = samples.find(key(l.id));
                const auto s        = it == samples.end() ? Observation{} : it->second;
                const float speed   = s.count > 0 ? s.speed / s.count : l.speedLimit;
                const float density = std::clamp(s.occupied / std::max(1.0f, l.length), 0.0f, 1.0f);
                const double cost   = CityFlowPolicy::travelSeconds(l.length, l.speedLimit, speed, density);
                const auto old      = m_seconds.find(key(l.id));
                next.emplace(key(l.id), old == m_seconds.end() ? cost : .7 * old->second + .3 * cost);
            }
            m_seconds.swap(next);
        }
        double seconds(const Lane& l) const
        {
            const auto i = m_seconds.find(key(l.id));
            return i == m_seconds.end() ? double(l.length) / std::max(1.0f, l.speedLimit) : i->second;
        }
        double estimate(const LaneNetwork& network, const TrafficRoute& trip, std::size_t index, float local) const
        {
            double total      = 0;
            const auto& route = trip.route;
            for (std::size_t i = index; i < route.lanes.size(); ++i)
            {
                const auto* l = network.getLane(route.lanes[i]);
                if (!l || l->length <= 0)
                    return std::numeric_limits<double>::infinity();
                const float end = i + 1 == route.lanes.size() ? trip.endDistance : l->length;
                total += seconds(*l) * std::max(0.0f, end - (i == index ? local : 0.0f)) / l->length;
                if (i < route.connections.size())
                {
                    const auto* c = network.getConnection(route.connections[i]);
                    if (!c)
                        return std::numeric_limits<double>::infinity();
                    total += c->length / (c->turnType == LaneTurnType::Straight ? 13.89 : 5.56);
                }
            }
            return total;
        }
        // Route optimization uses seconds, but LaneRoute::length remains metres.
        // Never feed weighted costs into path geometry/reconciliation.
        std::optional<TrafficRoute> find(const LaneGraph& graph, const LaneNetwork& network, const TrafficEndpoint& from, const TrafficEndpoint& to) const
        {
            const auto* a    = network.getLane(from.lane);
            const auto* b    = network.getLane(to.lane);
            const auto start = graph.indexOf(from.lane), goal = graph.indexOf(to.lane);
            if (!a || !b || !start || !goal)
                return std::nullopt;
            if (*start == *goal)
                return findTrafficRoute(graph, network, from, to);
            const auto& vs = graph.vertices();
            std::vector<double> cost(vs.size(), std::numeric_limits<double>::infinity());
            struct Prev
            {
                std::size_t vertex;
                LaneConnectionId movement;
            };
            std::vector<std::optional<Prev>> previous(vs.size());
            using Entry = std::pair<double, std::size_t>;
            std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> q;
            cost[*start] = 0;
            q.push({0, *start});
            while (!q.empty())
            {
                const auto [d, i] = q.top();
                q.pop();
                if (d > cost[i])
                    continue;
                if (i == *goal)
                    break;
                for (const auto& e: vs[i].outgoing)
                {
                    const auto* l = network.getLane(vs[e.target].id);
                    const auto* c = network.getConnection(e.connection);
                    if (!l || !c)
                        continue;
                    const double portion   = e.target == *goal ? std::clamp(to.fraction, 0.0f, 1.0f) : 1.0;
                    const double turnSpeed = c->turnType == LaneTurnType::Straight ? std::min(13.89f, l->speedLimit) : std::min(5.56f, l->speedLimit);
                    const double candidate = d + seconds(*l) * portion + c->length / std::max(1.0, turnSpeed);
                    if (candidate >= cost[e.target])
                        continue;
                    cost[e.target]     = candidate;
                    previous[e.target] = Prev{i, e.connection};
                    q.push({candidate, e.target});
                }
            }
            if (!std::isfinite(cost[*goal]))
                return std::nullopt;
            LaneRoute route;
            route.length = 0;
            auto i       = *goal;
            route.lanes.push_back(vs[i].id);
            while (i != *start)
            {
                if (!previous[i])
                    return std::nullopt;
                const auto& p = *previous[i];
                const auto* c = network.getConnection(p.movement);
                if (!c)
                    return std::nullopt;
                route.length += c->length;
                route.connections.push_back(p.movement);
                i = p.vertex;
                route.lanes.push_back(vs[i].id);
            }
            std::reverse(route.lanes.begin(), route.lanes.end());
            std::reverse(route.connections.begin(), route.connections.end());
            for (const auto& id: route.lanes)
            {
                const auto* l = network.getLane(id);
                if (!l)
                    return std::nullopt;
                route.length += l->length;
            }
            const float begin = std::clamp(from.fraction, 0.0f, 1.0f) * a->length, end = std::clamp(to.fraction, 0.0f, 1.0f) * b->length;
            route.length -= begin + b->length - end;
            if (!std::isfinite(route.length) || route.length <= .001)
                return std::nullopt;
            return TrafficRoute{std::move(route), begin, end};
        }

    private:
        float m_age = 0;
        std::map<Key, double> m_seconds;
    };
}
