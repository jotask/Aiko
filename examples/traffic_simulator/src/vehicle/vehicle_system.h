#pragma once

#include "vehicle.h"
#include "intelligent_driver_model.h"
#include "driving_speed.h"
#include "mobil_model.h"
#include "navigation/lane_sampler.h"
#include "navigation/network_edit_reconciliation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace ts
{
    class VehicleSystem
    {
    public:
        static constexpr std::size_t MaxVehicles = 1000;
        static constexpr float MaxStep = 0.05f;
        const std::vector<Vehicle>& vehicles() const { return m_vehicles; }
        std::uint64_t cancelled() const { return m_cancelled; }
        bool mobilEnabled() const { return m_mobilEnabled; }
        void setMobilEnabled(bool enabled) { m_mobilEnabled = enabled; }
        void requestTestLaneChange() { m_testLaneChange = true; }
        bool lastTestAccepted() const { return m_lastTestAccepted; }
        std::uint64_t laneChangesStarted() const { return m_laneChangesStarted; }
        std::uint64_t laneChangesCompleted() const { return m_laneChangesCompleted; }
        void clear()
        {
            m_cancelled += m_vehicles.size();
            m_vehicles.clear();
            m_reservations.clear();
        }

        // Reconcile before publishing the replacement lane network. Retain the
        // current path only when its geometry is unchanged; do not teleport cars.
        template<class ReceiverLookup>
        void networkChanged(const LaneNetwork& previous, const LaneNetwork& next,
                            const LaneGraph& graph, ReceiverLookup&& receiverLookup)
        {
            m_laneChangeGraph = graph;
            const auto oldSize = m_vehicles.size();
            std::erase_if(m_vehicles, [&](Vehicle& v)
            {
                // Safe initial policy: cancel a transition if a network rebuild
                // occurs. Seamless relocation during edits remains future work.
                if (v.laneChange) return true;
                auto& trip = v.trip;
                auto& route = trip.route;
                const auto* receiver = receiverLookup(v.receiver);
                if (!receiver || !receiver->enabled || v.laneIndex >= route.lanes.size()) return true;
                const auto* destination = next.getLane(receiver->lane);
                if (!destination) return true;
                const float end = std::clamp(receiver->fraction, 0.0f, 1.0f) * destination->length;
                const auto currentId = route.lanes[v.laneIndex];
                const auto* current = next.getLane(currentId);
                if (v.part == VehiclePathPart::Lane)
                {
                    if (!samePathGeometry(previous.getLane(currentId), current)) return true;
                    // A rear bumper can still occupy the previous connection.
                    if (v.laneIndex > 0 && v.distance < v.length * 0.5f + StopLineMargin)
                    {
                        const auto& prior = route.connections[v.laneIndex-1];
                        if (!samePathGeometry(previous.getConnection(prior), next.getConnection(prior))) return true;
                    }
                }
                else
                {
                    if (v.laneIndex >= route.connections.size()) return true;
                    const auto& id = route.connections[v.laneIndex];
                    const auto* oldLink = previous.getConnection(id);
                    const auto* newLink = next.getConnection(id);
                    if (!samePathGeometry(oldLink, newLink) || oldLink->nodeId != newLink->nodeId) return true;
                    if (!samePathGeometry(previous.getLane(id.to), next.getLane(id.to))) return true;
                }

                bool valid = route.lanes.back() == receiver->lane;
                for (std::size_t i = v.laneIndex; valid && i < route.lanes.size(); ++i)
                {
                    if (!next.getLane(route.lanes[i])) valid = false;
                    if (i < route.connections.size() && !next.getConnection(route.connections[i])) valid = false;
                }
                if (v.part == VehiclePathPart::Lane && v.laneIndex + 1 == route.lanes.size() && end < v.distance)
                    valid = false;
                if (valid)
                {
                    trip.endDistance = end;
                    return false;
                }

                // Reroute from the occupied lane; if on a connection, finish it
                // first and reroute from its outgoing lane. Retain the prefix so
                // existing junction rear-clearance tracking remains intact.
                const bool onConnection = v.part == VehiclePathPart::Connection;
                const std::size_t startIndex = v.laneIndex + (onConnection ? 1 : 0);
                if (startIndex >= route.lanes.size()) return true;
                const auto* start = next.getLane(route.lanes[startIndex]);
                if (!start || start->length <= 0.0f) return true;
                const float fraction = onConnection ? 0.0f : v.distance / start->length;
                TrafficEndpoint origin{0, start->id, fraction, true};
                auto replacement = findTrafficRoute(graph, next, origin, *receiver);
                if (!replacement) return true;
                route.lanes.resize(startIndex);
                route.connections.resize(startIndex);
                route.lanes.insert(route.lanes.end(), replacement->route.lanes.begin(), replacement->route.lanes.end());
                route.connections.insert(route.connections.end(), replacement->route.connections.begin(), replacement->route.connections.end());
                trip.endDistance = replacement->endDistance;
                // The original trip's historic start is no longer meaningful
                // after rerouting; length is the remaining planned distance.
                route.length = replacement->route.length;
                if (onConnection)
                    route.length += next.getConnection(route.connections[v.laneIndex])->length - v.distance;
                return false;
            });
            m_cancelled += oldSize - m_vehicles.size();
            // Recompute grants from surviving occupants on the next tick.
            m_reservations.clear();
        }

        void cancelForReceiver(TrafficEndpointId id)
        {
            m_cancelled += std::erase_if(m_vehicles, [id](const Vehicle& v) { return v.receiver == id; });
            m_reservations.clear();
        }

        // The spawn position must have room for the entire vehicle and its gap.
        bool canSpawn(const LaneNetwork& network, const LaneId& id, float distance,
                      float length = Vehicle::DefaultLength, float minimumGap = 2.0f) const
        {
            const auto* lane = network.getLane(id);
            if (!lane || !std::isfinite(distance) || distance < 0.0f || distance > lane->length)
                return false;
            for (const auto& other : m_vehicles)
            {
                float separation = Infinity;
                if (other.part == VehiclePathPart::Lane)
                {
                    if (other.trip.route.lanes[other.laneIndex] == id)
                        separation = std::abs(other.distance - distance);
                    if (other.laneChange && other.laneChange->targetTrip.route.lanes.front() == id)
                        separation = std::min(separation, std::abs(other.distance-distance));
                    // A car just beyond an incoming/outgoing connection can still
                    // have its rear/front at the junction mouth. Adjacent path
                    // checks below and reservations cover the connection itself.
                }
                else
                {
                    const auto& key = other.trip.route.connections[other.laneIndex];
                    const auto* link = network.getConnection(key);
                    if (!link) continue;
                    if (key.from == id)
                        separation = std::min(separation, lane->length - distance + other.distance);
                    if (key.to == id)
                        separation = std::min(separation, link->length - other.distance + distance);
                }
                if (separation < (length + other.length) * 0.5f + std::max(minimumGap, other.driver.minimumGap))
                    return false;
            }
            return true;
        }

        bool spawn(TrafficRoute trip, TrafficEndpointId source, TrafficEndpointId receiver,
                   float desiredSpeed, const LaneNetwork& network,
                   VehicleType type = VehicleType::Car, DriverStyle style = DriverStyle::Normal)
        {
            const auto properties = vehicleProperties(type, style);
            if (m_vehicles.size() >= MaxVehicles || trip.route.lanes.empty() ||
                trip.route.connections.size() + 1 != trip.route.lanes.size() ||
                !std::isfinite(desiredSpeed) || desiredSpeed <= 0.0f ||
                !std::isfinite(trip.endDistance) ||
                !canSpawn(network, trip.route.lanes.front(), trip.startDistance, properties.length, properties.driver.minimumGap)) return false;
            const auto* finalLane = network.getLane(trip.route.lanes.back());
            if (!finalLane || trip.endDistance < 0.0f || trip.endDistance > finalLane->length ||
                !std::isfinite(trip.route.length) || trip.route.length <= 0.0) return false;
            for (std::size_t i = 0; i < trip.route.connections.size(); ++i)
            {
                const auto& link = trip.route.connections[i];
                if (link.from != trip.route.lanes[i] || link.to != trip.route.lanes[i+1] ||
                    !network.getLane(link.from) || !network.getConnection(link)) return false;
            }
            if (trip.route.lanes.size() == 1 && trip.endDistance <= trip.startDistance) return false;
            const float distance = trip.startDistance;
            m_vehicles.push_back({.id = m_nextId++, .source = source, .receiver = receiver,
                .trip = std::move(trip), .distance = distance, .speed = 0.0f,
                .desiredSpeed = std::min(desiredSpeed, properties.maximumSpeed),
                .length = properties.length, .width = properties.width, .type = type, .style = style,
                .driver = properties.driver, .lateralAcceleration = properties.lateralAcceleration});
            return true;
        }

        static std::optional<LaneSample> pose(const Vehicle& v, const LaneNetwork& network)
        {
            if (v.laneIndex >= v.trip.route.lanes.size()) return std::nullopt;
            if (v.part == VehiclePathPart::Lane)
            {
                const auto* lane = network.getLane(v.trip.route.lanes[v.laneIndex]);
                if (lane && v.laneChange)
                {
                    const auto* target = network.getLane(v.laneChange->targetTrip.route.lanes.front());
                    if (target) return sampleLaneChange(*lane, *target, *v.laneChange, v.distance);
                }
                return lane ? LaneSampler::sample(lane->samples, v.distance) : std::nullopt;
            }
            if (v.laneIndex >= v.trip.route.connections.size()) return std::nullopt;
            const auto* link = network.getConnection(v.trip.route.connections[v.laneIndex]);
            return link ? LaneSampler::sample(link->samples, v.distance) : std::nullopt;
        }

        template<class Arrival>
        void update(float dt, const LaneNetwork& network, Arrival&& arrival)
        {
            if (m_vehicles.empty() || !std::isfinite(dt) || dt <= 0.0f) return;
            // Fixed upper bound on the integration interval, including time scaling.
            dt = std::min(dt, 0.5f);
            const int steps = std::max(1, static_cast<int>(std::ceil(dt / MaxStep)));
            const float step = dt / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i) tick(step, network, arrival);
        }

    private:
        static constexpr float Infinity = std::numeric_limits<float>::infinity();
        static constexpr float LookAhead = 150.0f;
        static constexpr float RequestDistance = 10.0f;
        static constexpr float StopLineMargin = 0.25f;
        using LaneKey = std::tuple<SegmentId, LaneDirection, unsigned int>;
        using PathKey = std::tuple<bool, LaneKey, LaneKey>;
        static LaneKey key(const LaneId& id) { return {id.segmentId, id.direction, id.index}; }
        static PathKey laneKey(const LaneId& id) { return {false, key(id), key(id)}; }
        static PathKey connectionKey(const LaneConnectionId& id) { return {true, key(id.from), key(id.to)}; }

        struct Occupant
        {
            VehicleId id;
            float distance;
            float speed;
            float length;
            float desiredSpeed;
            DriverParameters driver;
        };
        using Occupancy = std::map<PathKey, std::vector<Occupant>>;
        using Reservations = std::map<NodeId, VehicleId>;
        struct Leader
        {
            float gap = Infinity;
            float speed = 0.0f;
            float travelLimit = Infinity;
        };
        struct Motion { float speed = 0.0f; float distance = 0.0f; };
        enum class Result { Moving, Arrived, Invalid };

        Occupancy makeOccupancy() const
        {
            Occupancy result;
            for (const auto& v : m_vehicles)
            {
                const auto path = v.part == VehiclePathPart::Lane ?
                    laneKey(v.trip.route.lanes[v.laneIndex]) :
                    connectionKey(v.trip.route.connections[v.laneIndex]);
                const Occupant car{v.id, v.distance, v.speed, v.length, v.desiredSpeed, v.driver};
                result[path].push_back(car);
                if (v.laneChange)
                    result[laneKey(v.laneChange->targetTrip.route.lanes.front())].push_back(car);
            }
            for (auto& [path, cars] : result)
            {
                (void)path;
                std::sort(cars.begin(), cars.end(), [](const auto& a, const auto& b)
                {
                    return std::tie(a.distance, a.id) < std::tie(b.distance, b.id);
                });
            }
            return result;
        }

        static const Occupant* firstAhead(const Occupancy& occupancy, const PathKey& path,
                                         float distance, VehicleId self)
        {
            const auto it = occupancy.find(path);
            if (it == occupancy.end()) return nullptr;
            const auto& cars = it->second;
            auto car = std::lower_bound(cars.begin(), cars.end(), distance,
                [](const Occupant& a, float d) { return a.distance < d; });
            while (car != cars.end() && car->id == self) ++car;
            return car == cars.end() ? nullptr : &*car;
        }

        struct Neighbors
        {
            const Occupant* ahead = nullptr;
            const Occupant* behind = nullptr;
        };

        static Neighbors neighbors(const Occupancy& occupancy, const LaneId& lane,
                                   float distance, VehicleId self)
        {
            Neighbors result;
            const auto it = occupancy.find(laneKey(lane));
            if (it == occupancy.end()) return result;
            for (const auto& car : it->second)
            {
                if (car.id == self) continue;
                if (car.distance < distance) result.behind = &car;
                else { result.ahead = &car; break; }
            }
            return result;
        }

        static float bumperGap(const Occupant& follower, const Occupant& leader)
        {
            return leader.distance - follower.distance - (leader.length + follower.length)*0.5f;
        }

        // Local hypothetical IDM acceleration. No mutation of any vehicle.
        static float localAcceleration(const Occupant& car, const Occupant* ahead, float limit)
        {
            return IntelligentDriverModel::acceleration(car.speed, std::min(car.desiredSpeed, limit),
                ahead ? bumperGap(car, *ahead) : Infinity, ahead ? ahead->speed : 0.0f, car.driver);
        }

        static MobilSituation mobilSituation(const Occupant& ego, const Neighbors& old,
            const Neighbors& target, float oldLimit, float newLimit)
        {
            MobilSituation result;
            result.ego = {localAcceleration(ego, old.ahead, oldLimit),
                          localAcceleration(ego, target.ahead, newLimit)};
            if (old.behind)
                result.oldFollower = MobilAccelerationPair{
                    localAcceleration(*old.behind, &ego, oldLimit),
                    localAcceleration(*old.behind, old.ahead, oldLimit)};
            if (target.behind)
                result.newFollower = MobilAccelerationPair{
                    localAcceleration(*target.behind, target.ahead, newLimit),
                    localAcceleration(*target.behind, &ego, newLimit)};
            return result;
        }

        // Independent, conservative geometric and closing-speed guard, even
        // when the manual test button bypasses the student's decision model.
        static bool sufficientClearance(const Occupant& follower, const Occupant& leader)
        {
            const float closing = std::max(0.0f, follower.speed-leader.speed);
            const float gap = std::max(follower.driver.minimumGap, leader.driver.minimumGap);
            const float required = gap + follower.speed*0.5f +
                closing*closing/(2.0f*std::max(0.1f, follower.driver.comfortableBraking));
            return bumperGap(follower, leader) >= required;
        }

        std::optional<LaneChange> proposeLaneChange(const Vehicle& v, const Lane& from,
            const Lane& to, const LaneNetwork& network, float length) const
        {
            if (!compatibleLaneChangeGeometry(from, to) || v.width > to.width ||
                v.distance + length + RequestDistance + v.length*0.5f > std::min(from.length, to.length))
                return std::nullopt;
            const auto& route = v.trip.route;
            if (v.laneIndex + 1 >= route.lanes.size()) return std::nullopt;
            const auto* destination = network.getLane(route.lanes.back());
            if (!destination || destination->length <= 0.0f) return std::nullopt;
            const TrafficEndpoint origin{0, to.id, v.distance/to.length, true};
            const TrafficEndpoint receiver{v.receiver, destination->id,
                v.trip.endDistance/destination->length, true};
            auto trip = findTrafficRoute(m_laneChangeGraph, network, origin, receiver);
            if (!trip || trip->route.lanes.size() < 2) return std::nullopt;
            // Preserve the intended next road. No discretionary detours or
            // mandatory turn-lane planning in this first milestone.
            const auto next = route.lanes[v.laneIndex+1];
            const auto replacement = trip->route.lanes[1];
            if (next.segmentId != replacement.segmentId || next.direction != replacement.direction)
                return std::nullopt;
            return LaneChange{std::move(*trip), v.distance, length};
        }

        void startLaneChanges(float dt, const LaneNetwork& network, Occupancy& occupancy)
        {
            const bool test = std::exchange(m_testLaneChange, false);
            bool testUsed = false;
            for (auto& v : m_vehicles)
            {
                v.laneChangeCooldown = std::max(0.0f, v.laneChangeCooldown-dt);
                if ((!m_mobilEnabled && (!test || testUsed)) || v.laneChange ||
                    v.part != VehiclePathPart::Lane || v.laneChangeCooldown > 0.0f ||
                    v.speed < 2.0f || v.distance < v.length*0.5f + 5.0f) continue;
                const auto* from = network.getLane(v.trip.route.lanes[v.laneIndex]);
                if (!from) continue;
                // Serialize lateral transitions on each road, including
                // opposite directions. Conservative conflict avoidance.
                if (std::any_of(m_vehicles.begin(), m_vehicles.end(), [&](const Vehicle& other)
                    { return other.laneChange && other.trip.route.lanes[other.laneIndex].segmentId == from->id.segmentId; })) continue;
                const float length = std::max(12.0f, 2.5f*v.speed);
                const Occupant ego{v.id, v.distance, v.speed, v.length, v.desiredSpeed, v.driver};
                const auto old = neighbors(occupancy, from->id, v.distance, v.id);
                if (old.ahead && !sufficientClearance(ego, *old.ahead)) continue;
                std::optional<LaneChange> best;
                float bestScore = -Infinity;
                const bool manual = test && !testUsed;
                for (const int side : {-1, 1})
                {
                    if (side < 0 && from->id.index == 0) continue;
                    if (side > 0 && from->id.index == std::numeric_limits<std::uint32_t>::max()) continue;
                    auto targetId = from->id;
                    if (side < 0) --targetId.index; else ++targetId.index;
                    const auto* to = network.getLane(targetId);
                    if (!to) continue;
                    auto change = proposeLaneChange(v, *from, *to, network, length);
                    if (!change) continue;
                    const auto target = neighbors(occupancy, to->id, v.distance, v.id);
                    if (target.ahead && !sufficientClearance(ego, *target.ahead)) continue;
                    if (target.behind && !sufficientClearance(*target.behind, ego)) continue;
                    const auto situation = mobilSituation(ego, old, target, from->speedLimit, to->speedLimit);
                    if (situation.newFollower && situation.newFollower->after < -4.0f) continue;
                    if (manual) { best = std::move(change); break; }
                    const auto decision = MobilModel::evaluate(situation, m_mobilParameters);
                    if (decision.accepted && std::isfinite(decision.incentive) && decision.incentive > bestScore)
                    {
                        bestScore = decision.incentive;
                        best = std::move(change);
                    }
                }
                if (best)
                {
                    v.laneChange = std::move(best);
                    ++m_laneChangesStarted;
                    if (manual) testUsed = true;
                    // Publish both occupied lanes before evaluating another
                    // candidate. Do not retain neighbor pointers across rebuild.
                    occupancy = makeOccupancy();
                }
            }
            if (test) m_lastTestAccepted = testUsed;
        }

        // One owner per junction, including the time needed for the rear bumper
        // to clear the outgoing mouth. This is intentionally more conservative
        // than a full conflict matrix or priority/signalling system.
        Reservations reserveJunctions(const LaneNetwork& network, const Occupancy& occupancy) const
        {
            Reservations result;
            struct Request { NodeId node; VehicleId id; float distance; };
            std::vector<Request> requests;
            for (const auto& v : m_vehicles)
            {
                const auto& route = v.trip.route;
                if (v.part == VehiclePathPart::Connection)
                {
                    if (const auto* link = network.getConnection(route.connections[v.laneIndex]))
                        result.try_emplace(link->nodeId, v.id);
                    continue;
                }
                if (v.laneIndex > 0 && v.distance < v.length * 0.5f + StopLineMargin)
                {
                    if (const auto* previous = network.getConnection(route.connections[v.laneIndex - 1]))
                        result.try_emplace(previous->nodeId, v.id);
                }
                if (v.laneChange || v.laneIndex >= route.connections.size()) continue;
                const auto* lane = network.getLane(route.lanes[v.laneIndex]);
                const auto* link = network.getConnection(route.connections[v.laneIndex]);
                const auto* next = network.getLane(route.lanes[v.laneIndex + 1]);
                if (!lane || !link || !next) continue;
                const float distance = lane->length - v.distance;
                if (distance > RequestDistance) continue;
                // Only the first car of each approach can request admission.
                if (firstAhead(occupancy, laneKey(lane->id), v.distance, v.id)) continue;
                // Do not block a junction if there is no space at its exit.
                if (const auto* ahead = firstAhead(occupancy, laneKey(next->id), 0.0f, v.id))
                {
                    const float required = (v.length + ahead->length) * 0.5f + v.driver.minimumGap;
                    if (ahead->distance < required) continue;
                }
                requests.push_back({link->nodeId, v.id, distance});
            }
            // Retain a previous grant while its owner is still eligible. This
            // avoids switching back and forth every simulation substep.
            for (const auto& request : requests)
            {
                const auto previous = m_reservations.find(request.node);
                if (previous != m_reservations.end() && previous->second == request.id)
                    result.try_emplace(request.node, request.id);
            }
            // Deterministic arbitration: oldest active trip first, then distance.
            // This is a test policy, not real-world right-of-way.
            std::sort(requests.begin(), requests.end(), [](const auto& a, const auto& b)
            {
                return std::tie(a.id, a.distance) < std::tie(b.id, b.distance);
            });
            for (const auto& request : requests) result.try_emplace(request.node, request.id);
            return result;
        }

        Leader findLeader(const Vehicle& v, const LaneNetwork& network, const Occupancy& occupancy) const
        {
            Leader leader;
            const auto& route = v.trip.route;
            std::size_t index = v.laneIndex;
            auto part = v.part;
            float local = v.distance;
            float traversed = 0.0f;
            bool firstPart = true;
            const auto consider = [&](float gap, float speed, float minClearance)
            {
                if (gap < leader.gap) { leader.gap = gap; leader.speed = speed; }
                // An independent hard limit uses the old snapshot, not an
                // optimistic prediction that the leading vehicle will move.
                leader.travelLimit = std::min(leader.travelLimit, std::max(0.0f, gap - minClearance));
            };
            if (v.laneChange)
            {
                const auto& targetId = v.laneChange->targetTrip.route.lanes.front();
                if (const auto* ahead = firstAhead(occupancy, laneKey(targetId), v.distance, v.id))
                    consider(ahead->distance-v.distance-(v.length+ahead->length)*0.5f,
                        ahead->speed, std::max(v.driver.minimumGap, ahead->driver.minimumGap));
            }
            while (index < route.lanes.size() && traversed < LookAhead)
            {
                const bool onLane = part == VehiclePathPart::Lane;
                const bool finalLane = onLane && index + 1 == route.lanes.size();
                float end = 0.0f;
                PathKey path{};
                if (onLane)
                {
                    const auto* lane = network.getLane(route.lanes[index]);
                    if (!lane) { leader.travelLimit = 0.0f; break; }
                    end = finalLane ? v.trip.endDistance : lane->length;
                    path = laneKey(lane->id);
                }
                else
                {
                    const auto* link = network.getConnection(route.connections[index]);
                    if (!link) { leader.travelLimit = 0.0f; break; }
                    end = link->length;
                    path = connectionKey(link->id);
                }
                if (const auto* ahead = firstAhead(occupancy, path, local, v.id))
                {
                    // A leader just beyond our receiver can still occupy it.
                    const float gap = traversed + ahead->distance - local - (v.length + ahead->length) * 0.5f;
                    consider(gap, ahead->speed, std::max(v.driver.minimumGap, ahead->driver.minimumGap));
                }
                if (finalLane) break;
                traversed += std::max(0.0f, end - local);
                if (onLane)
                {
                    const auto* link = network.getConnection(route.connections[index]);
                    if (!link) { leader.travelLimit = 0.0f; break; }
                    const auto grant = m_reservations.find(link->nodeId);
                    // A grant only authorizes the immediate upcoming connection.
                    // Never cross a second junction in the same substep.
                    if (!firstPart || grant == m_reservations.end() || grant->second != v.id)
                    {
                        consider(traversed - v.length * 0.5f, 0.0f, StopLineMargin);
                        break;
                    }
                    part = VehiclePathPart::Connection;
                }
                else { part = VehiclePathPart::Lane; ++index; }
                local = 0.0f;
                firstPart = false;
            }
            return leader;
        }

        Result advance(Vehicle& v, float remaining, const LaneNetwork& network)
        {
            if (v.laneChange)
            {
                // A changing vehicle cannot reach a junction before completing
                // the maneuver: the motion step is capped at its end distance.
                v.distance += remaining;
                if (v.distance >= v.laneChange->startDistance + v.laneChange->length - 0.0001f)
                {
                    v.trip = std::move(v.laneChange->targetTrip);
                    v.laneIndex = 0;
                    v.laneChange.reset();
                    v.laneChangeCooldown = 4.0f;
                    ++m_laneChangesCompleted;
                }
                return Result::Moving;
            }
            const auto& route = v.trip.route;
            while (v.laneIndex < route.lanes.size())
            {
                const bool finalLane = v.laneIndex + 1 == route.lanes.size();
                float limit = 0.0f;
                if (v.part == VehiclePathPart::Lane)
                {
                    const auto* lane = network.getLane(route.lanes[v.laneIndex]);
                    if (!lane) return Result::Invalid;
                    limit = finalLane ? v.trip.endDistance : lane->length;
                }
                else
                {
                    const auto* link = network.getConnection(route.connections[v.laneIndex]);
                    if (!link) return Result::Invalid;
                    limit = link->length;
                }
                if (!std::isfinite(limit) || limit < v.distance) return Result::Invalid;
                const float available = limit - v.distance;
                // With zero movement, stay on the current part (unless already
                // at the final receiver). In particular do not enter a locked
                // junction from a spawn exactly at the end of its lane.
                if (remaining <= 0.0f && !(v.part == VehiclePathPart::Lane && finalLane && available == 0.0f))
                    return Result::Moving;
                if (remaining < available)
                {
                    v.distance += remaining;
                    return Result::Moving;
                }
                remaining -= available;
                if (v.part == VehiclePathPart::Lane && finalLane) return Result::Arrived;
                v.distance = 0.0f;
                if (v.part == VehiclePathPart::Lane) v.part = VehiclePathPart::Connection;
                else { v.part = VehiclePathPart::Lane; ++v.laneIndex; }
            }
            return Result::Invalid;
        }

        template<class Arrival>
        void tick(float dt, const LaneNetwork& network, Arrival& arrival)
        {
            auto occupancy = makeOccupancy();
            startLaneChanges(dt, network, occupancy);
            m_reservations = reserveJunctions(network, occupancy);
            std::vector<Motion> motions;
            motions.reserve(m_vehicles.size());
            // Read only the old state until all decisions have been calculated.
            for (const auto& v : m_vehicles)
            {
                const auto leader = findLeader(v, network, occupancy);
                float target = targetDrivingSpeed(v, network);
                if (v.laneChange)
                {
                    const auto* lane = network.getLane(v.laneChange->targetTrip.route.lanes.front());
                    if (lane) target = std::min(target, lane->speedLimit);
                }
                const float a = IntelligentDriverModel::acceleration(v.speed, target,
                    leader.gap, leader.speed, v.driver);
                float nextSpeed = std::max(0.0f, v.speed + a * dt);
                if (v.speed <= target) nextSpeed = std::min(nextSpeed, target);
                float travel = (v.speed + nextSpeed) * 0.5f * dt;
                if (travel > leader.travelLimit)
                {
                    travel = leader.travelLimit;
                    // Hard safety guard may brake more strongly than IDM.
                    nextSpeed = std::min(nextSpeed, travel / dt);
                }
                if (v.laneChange)
                {
                    const float remaining = std::max(0.0f, v.laneChange->startDistance +
                        v.laneChange->length - v.distance);
                    travel = std::min(travel, remaining);
                }
                motions.push_back({nextSpeed, travel});
            }
            std::size_t i = 0;
            std::erase_if(m_vehicles, [&](Vehicle& v)
            {
                const auto motion = motions[i++];
                v.acceleration = (motion.speed - v.speed) / dt;
                v.speed = motion.speed;
                const auto result = advance(v, motion.distance, network);
                if (result == Result::Arrived) arrival(v.receiver);
                if (result == Result::Invalid) ++m_cancelled;
                return result != Result::Moving;
            });
        }

        LaneGraph m_laneChangeGraph;
        MobilParameters m_mobilParameters{};
        bool m_mobilEnabled = false;
        bool m_testLaneChange = false;
        bool m_lastTestAccepted = false;
        std::uint64_t m_laneChangesStarted = 0;
        std::uint64_t m_laneChangesCompleted = 0;
        Reservations m_reservations;
        std::vector<Vehicle> m_vehicles;
        VehicleId m_nextId = 1;
        std::uint64_t m_cancelled = 0;
    };
}
