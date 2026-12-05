#pragma once

#include "diagnostics/vehicle_diagnostics.h"
#include "driving_speed.h"
#include "intelligent_driver_model.h"
#include "junction_approach_model.h"
#include "junction_conflict_matrix.h"
#include "junction_right_of_way.h"
#include "junction_traffic_rules.h"
#include "mobil_model.h"
#include "navigation/lane_sampler.h"
#include "navigation/network_edit_reconciliation.h"
#include "vehicle.h"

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
        static constexpr float MaxStep           = 0.05f;
        const std::vector<Vehicle>& vehicles() const
        {
            return m_vehicles;
        }
        std::uint64_t cancelled() const
        {
            return m_cancelled;
        }
        std::size_t junctionConflictPairs() const
        {
            return m_conflictMatrix.conflictCount();
        }
        std::size_t junctionMovementPairs() const
        {
            return m_conflictMatrix.pairCount();
        }
        std::size_t junctionGrantCount() const
        {
            std::size_t count = 0;
            for (const auto& [node, grants]: m_reservations)
            {
                (void) node;
                count += grants.size();
            }
            return count;
        }
        std::size_t maxConcurrentJunctionGrants() const
        {
            return m_maxConcurrentJunctionGrants;
        }
        const VehicleDiagnostics* diagnostics(VehicleId id) const
        {
            const auto it = m_diagnostics.find(id);
            return it == m_diagnostics.end() ? nullptr : &it->second;
        }
        void restartScenarioTraffic()
        {
            clear();
            m_cancelled          = 0;
            m_nextId             = 1;
            m_laneChangesStarted = m_laneChangesCompleted = 0;
            m_testLaneChange                              = false;
            m_lastTestAccepted                            = false;
            m_maxConcurrentJunctionGrants                 = 0;
            m_priorityTick                                = 0;
            for (auto& [node, controller]: m_signals)
            {
                (void) node;
                controller.elapsed = 0;
            }
        }
        bool gapAcceptanceEnabled() const
        {
            return m_gapAcceptanceEnabled;
        }
        void setGapAcceptanceEnabled(bool enabled)
        {
            m_gapAcceptanceEnabled = enabled;
        }
        std::size_t junctionGapOpportunityCount() const
        {
            return m_gapOpportunityCount;
        }
        std::size_t junctionStopWaitingCount() const
        {
            return m_stopWaitingCount;
        }
        std::size_t junctionSignalWaitingCount() const
        {
            return m_signalWaitingCount;
        }
        JunctionSign approachSign(NodeId node, const LaneId& from) const
        {
            const auto it = m_approachSigns.find({node, from.segmentId, from.direction});
            return it == m_approachSigns.end() ? JunctionSign::None : it->second;
        }
        void setApproachSign(NodeId node, const LaneId& from, JunctionSign sign)
        {
            const auto key = std::tuple{node, from.segmentId, from.direction};
            if (sign == JunctionSign::None)
                m_approachSigns.erase(key);
            else
                m_approachSigns[key] = sign;
            m_stopProgress.clear();
        }
        bool signalEnabled(NodeId node) const
        {
            return m_signals.contains(node);
        }
        void setSignalEnabled(NodeId node, bool enabled)
        {
            if (enabled)
                m_signals.try_emplace(node);
            else
                m_signals.erase(node);
        }
        JunctionSignalPlan signalPlan(NodeId node) const
        {
            const auto it = m_signals.find(node);
            return it == m_signals.end() ? JunctionSignalPlan{} : it->second.plan;
        }
        void setSignalPlan(NodeId node, const JunctionSignalPlan& plan)
        {
            if (auto it = m_signals.find(node); it != m_signals.end() && JunctionTrafficRules::valid(plan))
            {
                it->second.plan    = plan;
                it->second.elapsed = std::fmod(it->second.elapsed, JunctionTrafficRules::cycleLength(plan));
            }
        }
        int signalGroup(NodeId node, const Lane& lane) const
        {
            const auto it = m_signalGroups.find({node, lane.id.segmentId, lane.id.direction});
            if (it != m_signalGroups.end())
                return it->second;
            if (lane.samples.empty())
                return 0;
            const auto& t = lane.samples.back().tangent;
            return std::abs(t.x) >= std::abs(t.y) ? 0 : 1;
        }
        void setSignalGroup(NodeId node, const LaneId& from, int group)
        {
            if (group == 0 || group == 1)
                m_signalGroups[{node, from.segmentId, from.direction}] = group;
        }
        JunctionSignalState signalState(NodeId node, const Lane& lane) const
        {
            const auto it = m_signals.find(node);
            if (it == m_signals.end())
                return {JunctionSignal::Green, JunctionTrafficRules::Unknown, 0.0f};
            return JunctionTrafficRules::signal(it->second.plan, it->second.elapsed, signalGroup(node, lane));
        }
        void resetTrafficControls()
        {
            m_approachSigns.clear();
            m_signalGroups.clear();
            m_signals.clear();
            m_stopProgress.clear();
            m_yellowCommitments.clear();
        }
        bool rightOfWayEnabled() const
        {
            return m_rightOfWayEnabled;
        }
        void setRightOfWayEnabled(bool enabled)
        {
            if (m_rightOfWayEnabled != enabled)
                m_priorityWaiting.clear();
            m_rightOfWayEnabled = enabled;
        }
        ApproachPriority approachPriority(NodeId node, const LaneId& from) const
        {
            const auto it = m_approachPriorities.find({node, from.segmentId, from.direction});
            return it == m_approachPriorities.end() ? ApproachPriority::Normal : it->second;
        }
        void setApproachPriority(NodeId node, const LaneId& from, ApproachPriority priority)
        {
            const auto id = std::tuple{node, from.segmentId, from.direction};
            if (priority == ApproachPriority::Normal)
                m_approachPriorities.erase(id);
            else
                m_approachPriorities[id] = priority;
        }
        void resetApproachPriorities()
        {
            m_approachPriorities.clear();
        }
        std::size_t junctionPrecedenceWaitingCount() const
        {
            return m_junctionPrecedenceWaitingCount;
        }
        bool predictiveApproachEnabled() const
        {
            return m_predictiveApproachEnabled;
        }
        void setPredictiveApproachEnabled(bool enabled)
        {
            m_predictiveApproachEnabled = enabled;
        }
        std::size_t junctionPacedCount() const
        {
            return m_junctionPacedCount;
        }
        std::size_t junctionBlockedExitCount() const
        {
            return m_junctionBlockedExitCount;
        }
        std::size_t junctionWaitingCount() const
        {
            return m_junctionWaitingCount;
        }
        bool mobilEnabled() const
        {
            return m_mobilEnabled;
        }
        void setMobilEnabled(bool enabled)
        {
            m_mobilEnabled = enabled;
        }
        void requestTestLaneChange()
        {
            m_testLaneChange = true;
        }
        bool lastTestAccepted() const
        {
            return m_lastTestAccepted;
        }
        std::uint64_t laneChangesStarted() const
        {
            return m_laneChangesStarted;
        }
        std::uint64_t laneChangesCompleted() const
        {
            return m_laneChangesCompleted;
        }
        void clear()
        {
            m_diagnostics.clear();
            m_cancelled += m_vehicles.size();
            m_vehicles.clear();
            m_reservations.clear();
            m_clearanceForecasts.clear();
            m_priorityWaiting.clear();
            m_stopProgress.clear();
            m_yellowCommitments.clear();
            m_gapOpportunityCount = m_stopWaitingCount = m_signalWaitingCount = 0;
            m_junctionPrecedenceWaitingCount                                  = 0;
            m_junctionPacedCount = m_junctionBlockedExitCount = m_junctionWaitingCount = 0;
        }

        // Reconcile before publishing the replacement lane network. Retain the
        // current path only when its geometry is unchanged; do not teleport cars.
        template<class ReceiverLookup>
        void networkChanged(const LaneNetwork& previous, const LaneNetwork& next, const LaneGraph& graph, ReceiverLookup&& receiverLookup)
        {
            m_laneChangeGraph = graph;
            m_diagnostics.clear();
            m_stopProgress.clear();
            m_yellowCommitments.clear();
            const auto removedApproach = [&](const auto& entry) { return std::none_of(next.connections().begin(), next.connections().end(), [&](const auto& link) { return entry.first == std::tuple{link.nodeId, link.id.from.segmentId, link.id.from.direction}; }); };
            std::erase_if(m_approachSigns, removedApproach);
            std::erase_if(m_signalGroups, removedApproach);
            std::erase_if(m_signals, [&](const auto& entry) { return std::none_of(next.connections().begin(), next.connections().end(), [&](const auto& link) { return link.nodeId == entry.first; }); });
            m_priorityWaiting.clear();
            // Keep surviving configured approaches. Removed/split approaches
            // need to be configured again; no scenario persistence yet.
            std::erase_if(m_approachPriorities, [&](const auto& entry) { return std::none_of(next.connections().begin(), next.connections().end(), [&](const LaneConnection& link) { return entry.first == std::tuple{link.nodeId, link.id.from.segmentId, link.id.from.direction}; }); });
            float maxLength = 0.0f, maxWidth = 0.0f;
            for (const auto type: {VehicleType::Car, VehicleType::Van, VehicleType::LightTruck})
            {
                const auto p = vehicleProperties(type, DriverStyle::Normal);
                maxLength    = std::max(maxLength, p.length);
                maxWidth     = std::max(maxWidth, p.width);
            }
            m_conflictMatrix.rebuild(next, maxLength, maxWidth, StopLineMargin);
            const auto oldSize = m_vehicles.size();
            std::erase_if(m_vehicles,
                          [&](Vehicle& v)
                          {
                              // Safe initial policy: cancel a transition if a network rebuild
                              // occurs. Seamless relocation during edits remains future work.
                              if (v.laneChange)
                                  return true;
                              auto& trip           = v.trip;
                              auto& route          = trip.route;
                              const auto* receiver = receiverLookup(v.receiver);
                              if (!receiver || !receiver->enabled || v.laneIndex >= route.lanes.size())
                                  return true;
                              const auto* destination = next.getLane(receiver->lane);
                              if (!destination)
                                  return true;
                              const float end      = std::clamp(receiver->fraction, 0.0f, 1.0f) * destination->length;
                              const auto currentId = route.lanes[v.laneIndex];
                              const auto* current  = next.getLane(currentId);
                              if (v.part == VehiclePathPart::Lane)
                              {
                                  if (!samePathGeometry(previous.getLane(currentId), current))
                                      return true;
                                  if (v.laneIndex < route.connections.size() && current->length - v.distance < v.length * 0.5f + StopLineMargin)
                                  {
                                      const auto& movement = route.connections[v.laneIndex];
                                      const auto* oldLink  = previous.getConnection(movement);
                                      const auto* newLink  = next.getConnection(movement);
                                      if (oldLink && hasGrant(m_reservations, oldLink->nodeId, movement, v.id) && (!samePathGeometry(oldLink, newLink) || oldLink->nodeId != newLink->nodeId || !samePathGeometry(previous.getLane(movement.to), next.getLane(movement.to))))
                                          return true;
                                  }
                                  // A rear bumper can still occupy the previous connection.
                                  if (v.laneIndex > 0 && v.distance < v.length * 0.5f + StopLineMargin)
                                  {
                                      const auto& prior = route.connections[v.laneIndex - 1];
                                      if (!samePathGeometry(previous.getConnection(prior), next.getConnection(prior)))
                                          return true;
                                  }
                              }
                              else
                              {
                                  if (v.laneIndex >= route.connections.size())
                                      return true;
                                  const auto& id      = route.connections[v.laneIndex];
                                  const auto* oldLink = previous.getConnection(id);
                                  const auto* newLink = next.getConnection(id);
                                  if (!samePathGeometry(oldLink, newLink) || oldLink->nodeId != newLink->nodeId)
                                      return true;
                                  if (!samePathGeometry(previous.getLane(id.to), next.getLane(id.to)))
                                      return true;
                                  if (v.laneIndex > 0 && current && current->length + v.distance < v.length * 0.5f + StopLineMargin)
                                  {
                                      const auto& prior = route.connections[v.laneIndex - 1];
                                      if (!samePathGeometry(previous.getLane(currentId), current) || !samePathGeometry(previous.getConnection(prior), next.getConnection(prior)))
                                          return true;
                                  }
                              }

                              bool valid = route.lanes.back() == receiver->lane;
                              for (std::size_t i = v.laneIndex; valid && i < route.lanes.size(); ++i)
                              {
                                  if (!next.getLane(route.lanes[i]))
                                      valid = false;
                                  if (i < route.connections.size() && !next.getConnection(route.connections[i]))
                                      valid = false;
                              }
                              if (v.part == VehiclePathPart::Lane && v.laneIndex + 1 == route.lanes.size() && end < v.distance)
                                  valid = false;
                              if (valid)
                              {
                                  trip.endDistance = end;
                                  return false;
                              }

                              // A committed nose cannot be rerouted onto a different movement.
                              if (v.part == VehiclePathPart::Lane && v.laneIndex < route.connections.size() && current && current->length - v.distance < v.length * 0.5f + StopLineMargin)
                              {
                                  const auto& movement = route.connections[v.laneIndex];
                                  const auto* link     = previous.getConnection(movement);
                                  if (link && hasGrant(m_reservations, link->nodeId, movement, v.id))
                                      return true;
                              }
                              // Reroute from the occupied lane; if on a connection, finish it
                              // first and reroute from its outgoing lane. Retain the prefix so
                              // existing junction rear-clearance tracking remains intact.
                              const bool onConnection      = v.part == VehiclePathPart::Connection;
                              const std::size_t startIndex = v.laneIndex + (onConnection ? 1 : 0);
                              if (startIndex >= route.lanes.size())
                                  return true;
                              const auto* start = next.getLane(route.lanes[startIndex]);
                              if (!start || start->length <= 0.0f)
                                  return true;
                              const float fraction = onConnection ? 0.0f : v.distance / start->length;
                              TrafficEndpoint origin{0, start->id, fraction, true};
                              auto replacement = findTrafficRoute(graph, next, origin, *receiver);
                              if (!replacement)
                                  return true;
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
            // Keep exact committed grants for surviving vehicles. The next
            // tick reconstructs all grants against the new conflict matrix.
            pruneGrants();
        }

        void cancelForReceiver(TrafficEndpointId id)
        {
            m_diagnostics.clear();
            m_cancelled += std::erase_if(m_vehicles, [id](const Vehicle& v) { return v.receiver == id; });
            // Do not revoke unrelated committed approaches.
            pruneGrants();
        }

        // The spawn position must have room for the entire vehicle and its gap.
        bool canSpawn(const LaneNetwork& network, const LaneId& id, float distance, float length = Vehicle::DefaultLength, float minimumGap = 2.0f) const
        {
            const auto* lane = network.getLane(id);
            if (!lane || !std::isfinite(distance) || distance < 0.0f || distance > lane->length)
                return false;
            // A spawner must not insert a vehicle into the protected junction mouth.
            const float clearance = length * 0.5f + StopLineMargin;
            if ((distance > lane->length - clearance || distance < clearance) && std::any_of(network.connections().begin(), network.connections().end(), [&](const LaneConnection& link) { return (distance > lane->length - clearance && link.id.from == id) || (distance < clearance && link.id.to == id); }))
                return false;
            for (const auto& other: m_vehicles)
            {
                float separation = Infinity;
                if (other.part == VehiclePathPart::Lane)
                {
                    if (other.trip.route.lanes[other.laneIndex] == id)
                        separation = std::abs(other.distance - distance);
                    if (other.laneChange && other.laneChange->targetTrip.route.lanes.front() == id)
                        separation = std::min(separation, std::abs(other.distance - distance));
                    // A car just beyond an incoming/outgoing connection can still
                    // have its rear/front at the junction mouth. Adjacent path
                    // checks below and reservations cover the connection itself.
                }
                else
                {
                    const auto& key  = other.trip.route.connections[other.laneIndex];
                    const auto* link = network.getConnection(key);
                    if (!link)
                        continue;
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

        bool spawn(TrafficRoute trip, TrafficEndpointId source, TrafficEndpointId receiver, float desiredSpeed, const LaneNetwork& network, VehicleType type = VehicleType::Car, DriverStyle style = DriverStyle::Normal)
        {
            const auto properties = vehicleProperties(type, style);
            if (m_vehicles.size() >= MaxVehicles || trip.route.lanes.empty() || trip.route.connections.size() + 1 != trip.route.lanes.size() || !std::isfinite(desiredSpeed) || desiredSpeed <= 0.0f || !std::isfinite(trip.endDistance) || !canSpawn(network, trip.route.lanes.front(), trip.startDistance, properties.length, properties.driver.minimumGap))
                return false;
            const auto* finalLane = network.getLane(trip.route.lanes.back());
            if (!finalLane || trip.endDistance < 0.0f || trip.endDistance > finalLane->length || !std::isfinite(trip.route.length) || trip.route.length <= 0.0)
                return false;
            for (std::size_t i = 0; i < trip.route.connections.size(); ++i)
            {
                const auto& link = trip.route.connections[i];
                if (link.from != trip.route.lanes[i] || link.to != trip.route.lanes[i + 1] || !network.getLane(link.from) || !network.getConnection(link))
                    return false;
            }
            if (trip.route.lanes.size() == 1 && trip.endDistance <= trip.startDistance)
                return false;
            const float distance = trip.startDistance;
            m_vehicles.push_back({.id = m_nextId++, .source = source, .receiver = receiver, .trip = std::move(trip), .distance = distance, .speed = 0.0f, .desiredSpeed = std::min(desiredSpeed, properties.maximumSpeed), .length = properties.length, .width = properties.width, .type = type, .style = style, .driver = properties.driver, .lateralAcceleration = properties.lateralAcceleration});
            return true;
        }

        static std::optional<LaneSample> pose(const Vehicle& v, const LaneNetwork& network)
        {
            if (v.laneIndex >= v.trip.route.lanes.size())
                return std::nullopt;
            if (v.part == VehiclePathPart::Lane)
            {
                const auto* lane = network.getLane(v.trip.route.lanes[v.laneIndex]);
                if (lane && v.laneChange)
                {
                    const auto* target = network.getLane(v.laneChange->targetTrip.route.lanes.front());
                    if (target)
                        return sampleLaneChange(*lane, *target, *v.laneChange, v.distance);
                }
                return lane ? LaneSampler::sample(lane->samples, v.distance) : std::nullopt;
            }
            if (v.laneIndex >= v.trip.route.connections.size())
                return std::nullopt;
            const auto* link = network.getConnection(v.trip.route.connections[v.laneIndex]);
            return link ? LaneSampler::sample(link->samples, v.distance) : std::nullopt;
        }

        template<class Arrival>
        void update(float dt, const LaneNetwork& network, Arrival&& arrival)
        {
            if (!std::isfinite(dt) || dt <= 0.0f || (m_vehicles.empty() && m_signals.empty()))
                return;
            // Fixed upper bound on the integration interval, including time scaling.
            dt               = std::min(dt, 0.5f);
            const int steps  = std::max(1, static_cast<int>(std::ceil(dt / MaxStep)));
            const float step = dt / static_cast<float>(steps);
            for (int i = 0; i < steps; ++i)
                tick(step, network, arrival);
        }

    private:
        static constexpr float Infinity        = std::numeric_limits<float>::infinity();
        static constexpr float LookAhead       = 150.0f;
        static constexpr float RequestDistance = 10.0f;
        static constexpr float StopLineMargin  = 0.25f;
        using LaneKey                          = std::tuple<SegmentId, LaneDirection, unsigned int>;
        using PathKey                          = std::tuple<bool, LaneKey, LaneKey>;
        static LaneKey key(const LaneId& id)
        {
            return {id.segmentId, id.direction, id.index};
        }
        static PathKey laneKey(const LaneId& id)
        {
            return {false, key(id), key(id)};
        }
        static PathKey connectionKey(const LaneConnectionId& id)
        {
            return {true, key(id.from), key(id.to)};
        }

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
        struct JunctionGrant
        {
            LaneConnectionId movement;
            VehicleId vehicle;
        };
        using Reservations = std::map<NodeId, std::vector<JunctionGrant>>;
        struct Leader
        {
            float gap                = Infinity;
            float speed              = 0.0f;
            float travelLimit        = Infinity;
            float approachSpeedLimit = Infinity;
        };
        struct Motion
        {
            float speed    = 0.0f;
            float distance = 0.0f;
        };
        enum class Result
        {
            Moving,
            Arrived,
            Invalid
        };

        Occupancy makeOccupancy() const
        {
            Occupancy result;
            for (const auto& v: m_vehicles)
            {
                const auto path = v.part == VehiclePathPart::Lane ? laneKey(v.trip.route.lanes[v.laneIndex]) : connectionKey(v.trip.route.connections[v.laneIndex]);
                const Occupant car{v.id, v.distance, v.speed, v.length, v.desiredSpeed, v.driver};
                result[path].push_back(car);
                if (v.laneChange)
                    result[laneKey(v.laneChange->targetTrip.route.lanes.front())].push_back(car);
            }
            for (auto& [path, cars]: result)
            {
                (void) path;
                std::sort(cars.begin(), cars.end(), [](const auto& a, const auto& b) { return std::tie(a.distance, a.id) < std::tie(b.distance, b.id); });
            }
            return result;
        }

        static const Occupant* firstAhead(const Occupancy& occupancy, const PathKey& path, float distance, VehicleId self)
        {
            const auto it = occupancy.find(path);
            if (it == occupancy.end())
                return nullptr;
            const auto& cars = it->second;
            auto car         = std::lower_bound(cars.begin(), cars.end(), distance, [](const Occupant& a, float d) { return a.distance < d; });
            while (car != cars.end() && car->id == self)
                ++car;
            return car == cars.end() ? nullptr : &*car;
        }

        struct Neighbors
        {
            const Occupant* ahead  = nullptr;
            const Occupant* behind = nullptr;
        };

        static Neighbors neighbors(const Occupancy& occupancy, const LaneId& lane, float distance, VehicleId self)
        {
            Neighbors result;
            const auto it = occupancy.find(laneKey(lane));
            if (it == occupancy.end())
                return result;
            for (const auto& car: it->second)
            {
                if (car.id == self)
                    continue;
                if (car.distance < distance)
                    result.behind = &car;
                else
                {
                    result.ahead = &car;
                    break;
                }
            }
            return result;
        }

        static float bumperGap(const Occupant& follower, const Occupant& leader)
        {
            return leader.distance - follower.distance - (leader.length + follower.length) * 0.5f;
        }

        // Local hypothetical IDM acceleration. No mutation of any vehicle.
        static float localAcceleration(const Occupant& car, const Occupant* ahead, float limit)
        {
            return IntelligentDriverModel::acceleration(car.speed, std::min(car.desiredSpeed, limit), ahead ? bumperGap(car, *ahead) : Infinity, ahead ? ahead->speed : 0.0f, car.driver);
        }

        static MobilSituation mobilSituation(const Occupant& ego, const Neighbors& old, const Neighbors& target, float oldLimit, float newLimit)
        {
            MobilSituation result;
            result.ego = {localAcceleration(ego, old.ahead, oldLimit), localAcceleration(ego, target.ahead, newLimit)};
            if (old.behind)
                result.oldFollower = MobilAccelerationPair{localAcceleration(*old.behind, &ego, oldLimit), localAcceleration(*old.behind, old.ahead, oldLimit)};
            if (target.behind)
                result.newFollower = MobilAccelerationPair{localAcceleration(*target.behind, target.ahead, newLimit), localAcceleration(*target.behind, &ego, newLimit)};
            return result;
        }

        // Independent, conservative geometric and closing-speed guard, even
        // when the manual test button bypasses the student's decision model.
        static bool sufficientClearance(const Occupant& follower, const Occupant& leader)
        {
            const float closing  = std::max(0.0f, follower.speed - leader.speed);
            const float gap      = std::max(follower.driver.minimumGap, leader.driver.minimumGap);
            const float required = gap + follower.speed * 0.5f + closing * closing / (2.0f * std::max(0.1f, follower.driver.comfortableBraking));
            return bumperGap(follower, leader) >= required;
        }

        std::optional<LaneChange> proposeLaneChange(const Vehicle& v, const Lane& from, const Lane& to, const LaneNetwork& network, float length) const
        {
            if (!compatibleLaneChangeGeometry(from, to) || v.width > to.width || v.distance + length + RequestDistance + v.length * 0.5f > std::min(from.length, to.length))
                return std::nullopt;
            const auto& route = v.trip.route;
            if (v.laneIndex + 1 >= route.lanes.size())
                return std::nullopt;
            const auto* destination = network.getLane(route.lanes.back());
            if (!destination || destination->length <= 0.0f)
                return std::nullopt;
            const TrafficEndpoint origin{0, to.id, v.distance / to.length, true};
            const TrafficEndpoint receiver{v.receiver, destination->id, v.trip.endDistance / destination->length, true};
            auto trip = findTrafficRoute(m_laneChangeGraph, network, origin, receiver);
            if (!trip || trip->route.lanes.size() < 2)
                return std::nullopt;
            // Preserve the intended next road. No discretionary detours or
            // mandatory turn-lane planning in this first milestone.
            const auto next        = route.lanes[v.laneIndex + 1];
            const auto replacement = trip->route.lanes[1];
            if (next.segmentId != replacement.segmentId || next.direction != replacement.direction)
                return std::nullopt;
            return LaneChange{std::move(*trip), v.distance, length};
        }

        void startLaneChanges(float dt, const LaneNetwork& network, Occupancy& occupancy)
        {
            const bool test = std::exchange(m_testLaneChange, false);
            bool testUsed   = false;
            for (auto& v: m_vehicles)
            {
                v.laneChangeCooldown = std::max(0.0f, v.laneChangeCooldown - dt);
                if ((!m_mobilEnabled && (!test || testUsed)) || v.laneChange || v.part != VehiclePathPart::Lane || v.laneChangeCooldown > 0.0f || v.speed < 2.0f || v.distance < v.length * 0.5f + 5.0f)
                    continue;
                const auto* from = network.getLane(v.trip.route.lanes[v.laneIndex]);
                if (!from)
                    continue;
                // Serialize lateral transitions on each road, including
                // opposite directions. Conservative conflict avoidance.
                if (std::any_of(m_vehicles.begin(), m_vehicles.end(), [&](const Vehicle& other) { return other.laneChange && other.trip.route.lanes[other.laneIndex].segmentId == from->id.segmentId; }))
                    continue;
                const float length = std::max(12.0f, 2.5f * v.speed);
                const Occupant ego{v.id, v.distance, v.speed, v.length, v.desiredSpeed, v.driver};
                const auto old = neighbors(occupancy, from->id, v.distance, v.id);
                if (old.ahead && !sufficientClearance(ego, *old.ahead))
                    continue;
                std::optional<LaneChange> best;
                float bestScore   = -Infinity;
                const bool manual = test && !testUsed;
                for (const int side: {-1, 1})
                {
                    if (side < 0 && from->id.index == 0)
                        continue;
                    if (side > 0 && from->id.index == std::numeric_limits<std::uint32_t>::max())
                        continue;
                    auto targetId = from->id;
                    if (side < 0)
                        --targetId.index;
                    else
                        ++targetId.index;
                    const auto* to = network.getLane(targetId);
                    if (!to)
                        continue;
                    auto change = proposeLaneChange(v, *from, *to, network, length);
                    if (!change)
                        continue;
                    const auto target = neighbors(occupancy, to->id, v.distance, v.id);
                    if (target.ahead && !sufficientClearance(ego, *target.ahead))
                        continue;
                    if (target.behind && !sufficientClearance(*target.behind, ego))
                        continue;
                    const auto situation = mobilSituation(ego, old, target, from->speedLimit, to->speedLimit);
                    if (situation.newFollower && situation.newFollower->after < -4.0f)
                        continue;
                    if (manual)
                    {
                        best = std::move(change);
                        break;
                    }
                    const auto decision = MobilModel::evaluate(situation, m_mobilParameters);
                    if (decision.accepted && std::isfinite(decision.incentive) && decision.incentive > bestScore)
                    {
                        bestScore = decision.incentive;
                        best      = std::move(change);
                    }
                }
                if (best)
                {
                    v.laneChange = std::move(best);
                    ++m_laneChangesStarted;
                    if (manual)
                        testUsed = true;
                    // Publish both occupied lanes before evaluating another
                    // candidate. Do not retain neighbor pointers across rebuild.
                    occupancy = makeOccupancy();
                }
            }
            if (test)
                m_lastTestAccepted = testUsed;
        }

        // A grant belongs to an exact movement, not the whole intersection.
        // Committed approaches, crossing vehicles and rear-clearance occupants
        // are installed first. A committed vehicle must never lose its grant.
        static bool hasGrant(const Reservations& grants, NodeId node, const LaneConnectionId& movement, VehicleId id)
        {
            const auto it = grants.find(node);
            return it != grants.end() && std::any_of(it->second.begin(), it->second.end(), [&](const JunctionGrant& g) { return g.vehicle == id && g.movement == movement; });
        }

        void pruneGrants()
        {
            for (auto it = m_reservations.begin(); it != m_reservations.end();)
            {
                std::erase_if(it->second, [&](const JunctionGrant& g) { return std::none_of(m_vehicles.begin(), m_vehicles.end(), [&](const Vehicle& v) { return v.id == g.vehicle; }); });
                if (it->second.empty())
                    it = m_reservations.erase(it);
                else
                    ++it;
            }
        }

        // A forecast is advisory. Only the exact conflict-free grant can
        // authorize crossing the protected stop line.
        JunctionApproachInput approachInput(const Vehicle& v, const Lane& lane, const LaneNetwork& network) const
        {
            const float distance = std::max(0.0f, lane.length - v.distance);
            return {distance, std::max(0.0f, distance - v.length * 0.5f - StopLineMargin), v.speed, targetDrivingSpeed(v, network), v.driver.acceleration, v.driver.comfortableBraking};
        }

        struct ClearanceForecast
        {
            LaneConnectionId movement;
            VehicleId vehicle;
            float seconds;
        };
        using ClearanceForecasts = std::map<NodeId, std::vector<ClearanceForecast>>;

        void updateClearanceForecasts(const LaneNetwork& network)
        {
            m_clearanceForecasts.clear();
            if (!m_predictiveApproachEnabled)
                return;
            // Look up owners once; never scan all vehicles for each approach.
            std::map<VehicleId, const Vehicle*> owners;
            for (const auto& v: m_vehicles)
                owners.emplace(v.id, &v);
            for (const auto& [node, grants]: m_reservations)
            {
                for (const auto& g: grants)
                {
                    float seconds    = JunctionApproachModel::Unknown;
                    const auto it    = owners.find(g.vehicle);
                    const auto* link = network.getConnection(g.movement);
                    if (it != owners.end() && link)
                    {
                        const auto& v     = *it->second;
                        const auto& route = v.trip.route;
                        const float rear  = v.length * 0.5f + StopLineMargin;
                        float remaining   = -1.0f;
                        if (v.laneIndex < route.connections.size() && route.connections[v.laneIndex] == g.movement)
                        {
                            if (v.part == VehiclePathPart::Connection)
                                remaining = link->length - v.distance + rear;
                            else if (const auto* lane = network.getLane(g.movement.from))
                                remaining = lane->length - v.distance + link->length + rear;
                        }
                        else if (v.laneIndex > 0 && route.connections[v.laneIndex - 1] == g.movement)
                        {
                            if (v.part == VehiclePathPart::Lane)
                                remaining = rear - v.distance;
                            else if (const auto* lane = network.getLane(route.lanes[v.laneIndex]))
                                remaining = rear - lane->length - v.distance;
                        }
                        // A stopped owner may be gridlocked. Do not promise its release.
                        if (remaining >= 0.0f && v.speed > 0.15f)
                        {
                            const float turnLimit     = link->turnType == LaneTurnType::Straight ? 50.0f / 3.6f : 20.0f / 3.6f;
                            const float crossingSpeed = std::min({v.speed, turnLimit, targetDrivingSpeed(v, network)});
                            const float estimate      = JunctionApproachModel::clearanceTime({remaining, v.speed, crossingSpeed});
                            if (std::isfinite(estimate) && estimate >= 0.0f)
                                seconds = estimate;
                        }
                    }
                    m_clearanceForecasts[node].push_back({g.movement, g.vehicle, seconds});
                }
            }
        }

        float conflictingClearanceTime(NodeId node, const LaneConnectionId& movement, VehicleId self) const
        {
            const auto group = m_clearanceForecasts.find(node);
            if (group == m_clearanceForecasts.end())
                return JunctionApproachModel::Unknown;
            float seconds = 0.0f;
            bool found    = false;
            for (const auto& f: group->second)
            {
                if (f.vehicle == self || !m_conflictMatrix.conflicts(node, movement, f.movement))
                    continue;
                found = true;
                if (!std::isfinite(f.seconds))
                    return JunctionApproachModel::Unknown;
                seconds = std::max(seconds, f.seconds);
            }
            return found ? seconds : JunctionApproachModel::Unknown;
        }

        Reservations reserveJunctions(const LaneNetwork& network, const Occupancy& occupancy, float dt)
        {
            Reservations result;
            m_junctionBlockedExitCount       = 0;
            m_junctionWaitingCount           = 0;
            m_junctionPrecedenceWaitingCount = 0;
            ++m_priorityTick;
            std::map<VehicleId, PriorityWait> currentWaiting;
            std::map<VehicleId, StopRecord> currentStops;
            std::map<VehicleId, LaneConnectionId> currentYellow;
            m_gapOpportunityCount = m_stopWaitingCount = m_signalWaitingCount = 0;
            struct Request
            {
                NodeId node;
                JunctionGrant grant;
                float distance;
                RightOfWayRequest priority;
            };
            std::vector<Request> requests;
            const auto protect = [&](NodeId node, const LaneConnectionId& movement, VehicleId id)
            {
                if (!hasGrant(result, node, movement, id))
                    result[node].push_back({movement, id});
            };
            const auto compatible = [&](const Request& request)
            {
                const auto it = result.find(request.node);
                if (it == result.end())
                    return true;
                for (const auto& g: it->second)
                    if (g.vehicle != request.grant.vehicle && m_conflictMatrix.conflicts(request.node, g.movement, request.grant.movement))
                        return false;
                return true;
            };
            for (const auto& v: m_vehicles)
            {
                auto& diagnostic    = m_diagnostics[v.id];
                diagnostic.junction = JunctionDecision::None;
                const auto& route   = v.trip.route;
                if (v.part == VehiclePathPart::Connection)
                {
                    diagnostic.junction = JunctionDecision::Crossing;
                    if (const auto* link = network.getConnection(route.connections[v.laneIndex]))
                        protect(link->nodeId, link->id, v.id);
                    if (v.laneIndex > 0)
                    {
                        const auto* lane = network.getLane(route.lanes[v.laneIndex]);
                        if (lane && lane->length + v.distance < v.length * 0.5f + StopLineMargin)
                            if (const auto* prior = network.getConnection(route.connections[v.laneIndex - 1]))
                                protect(prior->nodeId, prior->id, v.id);
                    }
                    continue;
                }
                if (v.laneIndex > 0 && v.distance < v.length * 0.5f + StopLineMargin)
                {
                    if (const auto* prior = network.getConnection(route.connections[v.laneIndex - 1]))
                        protect(prior->nodeId, prior->id, v.id);
                }
                if (v.laneChange)
                {
                    diagnostic.junction = JunctionDecision::LaneChanging;
                    continue;
                }
                if (v.laneIndex >= route.connections.size())
                    continue;
                diagnostic.junction = JunctionDecision::BeyondRequestHorizon;
                const auto* lane    = network.getLane(route.lanes[v.laneIndex]);
                const auto* link    = network.getConnection(route.connections[v.laneIndex]);
                const auto* next    = network.getLane(route.lanes[v.laneIndex + 1]);
                if (!lane || !link || !next)
                    continue;
                const float distance = lane->length - v.distance;
                if (distance < v.length * 0.5f + StopLineMargin && hasGrant(m_reservations, link->nodeId, link->id, v.id))
                {
                    protect(link->nodeId, link->id, v.id);
                    continue;
                }
                if (distance > (m_predictiveApproachEnabled ? m_approachParameters.maximumRequestDistance : RequestDistance))
                    continue;
                float eta     = JunctionApproachModel::Unknown;
                float horizon = RequestDistance;
                if (m_predictiveApproachEnabled)
                {
                    const auto input       = approachInput(v, *lane, network);
                    const float prediction = JunctionApproachModel::requestDistance(input, m_approachParameters);
                    if (std::isfinite(prediction))
                        horizon = std::clamp(prediction, RequestDistance, m_approachParameters.maximumRequestDistance);
                    eta = JunctionApproachModel::arrivalTime(input);
                    if (!std::isfinite(eta) || eta < 0.0f)
                        eta = JunctionApproachModel::Unknown;
                    // Limit early exclusive grants, but preserve legacy near-line requests
                    // even when arrival prediction is unavailable or the car is stopped.
                    if (distance > RequestDistance && eta > m_approachParameters.maximumGrantLeadTime)
                        continue;
                }
                if (distance > horizon)
                    continue;
                if (firstAhead(occupancy, laneKey(lane->id), v.distance, v.id))
                {
                    diagnostic.junction = JunctionDecision::FollowingApproach;
                    continue;
                }
                // Signals take precedence over static signs. Vehicles with a
                // committed nose were protected above and never revoked here.
                const auto input     = approachInput(v, *lane, network);
                const bool signalled = signalEnabled(link->nodeId);
                const auto sign      = signalled ? JunctionSign::None : approachSign(link->nodeId, lane->id);
                if (sign == JunctionSign::Stop)
                {
                    JunctionStopProgress progress{};
                    if (const auto it = m_stopProgress.find(v.id); it != m_stopProgress.end() && it->second.movement == link->id)
                        progress = it->second.progress;
                    // IDM stops at its minimum gap from a virtual leader.
                    // Accept that position rather than requiring exact zero gap.
                    progress = JunctionTrafficRules::updateStop(progress, v.speed, input.stopDistance, std::max(0.5f, v.driver.minimumGap + 0.5f), dt);
                    currentStops.emplace(v.id, StopRecord{link->id, progress});
                    if (!progress.satisfied)
                    {
                        diagnostic.junction = JunctionDecision::StopRequired;
                        ++m_stopWaitingCount;
                        continue;
                    }
                }
                if (signalled)
                {
                    const auto state      = signalState(link->nodeId, *lane);
                    const bool existing   = hasGrant(m_reservations, link->nodeId, link->id, v.id);
                    const auto old        = m_yellowCommitments.find(v.id);
                    const bool committed  = existing && old != m_yellowCommitments.end() && old->second == link->id;
                    const bool greenEntry = JunctionTrafficRules::mayStartGreen(state, JunctionApproachModel::arrivalTime(input));
                    const bool dilemma    = existing && state.aspect != JunctionSignal::Red && !greenEntry && JunctionTrafficRules::cannotStopComfortably(v.speed, input.stopDistance, v.driver.comfortableBraking);
                    // Do not create a new yellow/red grant. Preserve a vehicle
                    // committed during yellow until it enters or loses eligibility.
                    if (committed || dilemma)
                        currentYellow.emplace(v.id, link->id);
                    else if (!greenEntry)
                    {
                        diagnostic.junction = JunctionDecision::SignalHeld;
                        ++m_signalWaitingCount;
                        continue;
                    }
                }
                if (const auto* ahead = firstAhead(occupancy, laneKey(next->id), 0.0f, v.id))
                {
                    const float required = (v.length + ahead->length) * 0.5f + std::max(v.driver.minimumGap, ahead->driver.minimumGap);
                    if (ahead->distance < required + (m_predictiveApproachEnabled ? v.length * 0.5f + StopLineMargin : 0.0f))
                    {
                        diagnostic.junction = JunctionDecision::ExitBlocked;
                        ++m_junctionBlockedExitCount;
                        continue;
                    }
                }
                RightOfWayRequest priority{};
                if (m_rightOfWayEnabled)
                {
                    priority.priority = signalled ? ApproachPriority::Normal : approachPriority(link->nodeId, lane->id);
                    if (sign != JunctionSign::None)
                        priority.priority = ApproachPriority::Yield;
                    priority.stopControlled = sign == JunctionSign::Stop;
                    switch (link->turnType)
                    {
                        case LaneTurnType::Left:
                            priority.turn = RightOfWayTurn::Left;
                            break;
                        case LaneTurnType::Right:
                            priority.turn = RightOfWayTurn::Right;
                            break;
                        case LaneTurnType::UTurn:
                            priority.turn = RightOfWayTurn::UTurn;
                            break;
                        default:
                            break;
                    }
                    if (!lane->samples.empty())
                    {
                        priority.headingX = lane->samples.back().tangent.x;
                        priority.headingY = lane->samples.back().tangent.y;
                    }
                    priority.eta = m_predictiveApproachEnabled ? eta : JunctionApproachModel::arrivalTime(input);
                    if (m_gapAcceptanceEnabled && std::isfinite(priority.eta))
                    {
                        // Estimate centre travel from front stop line until rear
                        // clears the outgoing mouth. Include the whole movement.
                        const float turnCap   = link->turnType == LaneTurnType::Straight ? 50.0f / 3.6f : 20.0f / 3.6f;
                        auto crossing         = input;
                        crossing.stopDistance = link->length + v.length + 2.0f * StopLineMargin;
                        crossing.desiredSpeed = std::min({input.desiredSpeed, lane->speedLimit, next->speedLimit, turnCap});
                        crossing.speed        = std::min(input.speed, crossing.desiredSpeed);
                        const float duration  = JunctionApproachModel::arrivalTime(crossing);
                        if (std::isfinite(duration))
                            priority.clearAt = priority.eta + duration;
                    }
                    priority.vehicle      = static_cast<std::uint64_t>(v.id);
                    priority.waitingSince = m_priorityTick;
                    const auto it         = m_priorityWaiting.find(v.id);
                    if (it != m_priorityWaiting.end() && it->second.movement == link->id)
                        priority.waitingSince = it->second.since;
                    currentWaiting.emplace(v.id, PriorityWait{link->id, priority.waitingSince});
                }
                requests.push_back({link->nodeId, {link->id, v.id}, distance, priority});
            }
            m_priorityWaiting.swap(currentWaiting);
            m_stopProgress.swap(currentStops);
            m_yellowCommitments.swap(currentYellow);
            if (m_rightOfWayEnabled)
            {
                // Group by junction: pairwise tests never compare different nodes.
                std::map<NodeId, std::vector<std::size_t>> groups;
                for (std::size_t i = 0; i < requests.size(); ++i)
                    groups[requests[i].node].push_back(i);
                std::vector<Request> ordered;
                ordered.reserve(requests.size());
                for (const auto& [node, indices]: groups)
                {
                    std::vector<RightOfWayRequest> candidates;
                    candidates.reserve(indices.size());
                    for (const auto i: indices)
                        candidates.push_back(requests[i].priority);
                    const auto order = RightOfWayModel::order(candidates, [&](std::size_t a, std::size_t b) { return m_conflictMatrix.conflicts(node, requests[indices[a]].grant.movement, requests[indices[b]].grant.movement); }, m_gapAcceptanceEnabled && m_predictiveApproachEnabled, &m_gapOpportunityCount);
                    for (const auto i: order)
                        ordered.push_back(requests[indices[i]]);
                }
                requests.swap(ordered);
            }
            else
            {
                std::sort(requests.begin(), requests.end(), [](const auto& a, const auto& b) { return std::tie(a.grant.vehicle, a.distance) < std::tie(b.grant.vehicle, b.distance); });
            }
            // Preserve eligible uncommitted grants unless now conflicting with
            // protected occupants (e.g. after network reconciliation).
            for (const auto& r: requests)
                if (hasGrant(m_reservations, r.node, r.grant.movement, r.grant.vehicle) && compatible(r))
                    protect(r.node, r.grant.movement, r.grant.vehicle);
            // Earlier denied requests block later conflicting requests. Respect
            // the precedence order without bypassing any protected occupancy.
            std::vector<Request> waiting;
            for (const auto& r: requests)
            {
                if (hasGrant(result, r.node, r.grant.movement, r.grant.vehicle))
                    continue;
                const bool precedenceWaiting = std::any_of(waiting.begin(), waiting.end(), [&](const Request& w) { return w.node == r.node && m_conflictMatrix.conflicts(r.node, w.grant.movement, r.grant.movement); });
                if (!precedenceWaiting && compatible(r))
                    protect(r.node, r.grant.movement, r.grant.vehicle);
                else
                {
                    m_diagnostics[r.grant.vehicle].junction = precedenceWaiting ? JunctionDecision::Precedence : JunctionDecision::Conflict;
                    waiting.push_back(r);
                    ++m_junctionWaitingCount;
                    if (m_rightOfWayEnabled && precedenceWaiting)
                        ++m_junctionPrecedenceWaitingCount;
                }
            }
            for (const auto& v: m_vehicles)
            {
                if (v.part != VehiclePathPart::Lane || v.laneIndex >= v.trip.route.connections.size())
                    continue;
                const auto* link = network.getConnection(v.trip.route.connections[v.laneIndex]);
                if (link && hasGrant(result, link->nodeId, link->id, v.id))
                    m_diagnostics[v.id].junction = JunctionDecision::Granted;
            }
            return result;
        }

        Leader findLeader(const Vehicle& v, const LaneNetwork& network, const Occupancy& occupancy) const
        {
            Leader leader;
            const auto& route   = v.trip.route;
            std::size_t index   = v.laneIndex;
            auto part           = v.part;
            float local         = v.distance;
            float traversed     = 0.0f;
            bool firstPart      = true;
            const auto consider = [&](float gap, float speed, float minClearance)
            {
                if (gap < leader.gap)
                {
                    leader.gap   = gap;
                    leader.speed = speed;
                }
                // An independent hard limit uses the old snapshot, not an
                // optimistic prediction that the leading vehicle will move.
                leader.travelLimit = std::min(leader.travelLimit, std::max(0.0f, gap - minClearance));
            };
            if (v.laneChange)
            {
                const auto& targetId = v.laneChange->targetTrip.route.lanes.front();
                if (const auto* ahead = firstAhead(occupancy, laneKey(targetId), v.distance, v.id))
                    consider(ahead->distance - v.distance - (v.length + ahead->length) * 0.5f, ahead->speed, std::max(v.driver.minimumGap, ahead->driver.minimumGap));
            }
            while (index < route.lanes.size() && traversed < LookAhead)
            {
                const bool onLane    = part == VehiclePathPart::Lane;
                const bool finalLane = onLane && index + 1 == route.lanes.size();
                float end            = 0.0f;
                PathKey path{};
                if (onLane)
                {
                    const auto* lane = network.getLane(route.lanes[index]);
                    if (!lane)
                    {
                        leader.travelLimit = 0.0f;
                        break;
                    }
                    end  = finalLane ? v.trip.endDistance : lane->length;
                    path = laneKey(lane->id);
                }
                else
                {
                    const auto* link = network.getConnection(route.connections[index]);
                    if (!link)
                    {
                        leader.travelLimit = 0.0f;
                        break;
                    }
                    end  = link->length;
                    path = connectionKey(link->id);
                }
                if (const auto* ahead = firstAhead(occupancy, path, local, v.id))
                {
                    // A leader just beyond our receiver can still occupy it.
                    const float gap = traversed + ahead->distance - local - (v.length + ahead->length) * 0.5f;
                    consider(gap, ahead->speed, std::max(v.driver.minimumGap, ahead->driver.minimumGap));
                }
                if (finalLane)
                    break;
                traversed += std::max(0.0f, end - local);
                if (onLane)
                {
                    const auto* link = network.getConnection(route.connections[index]);
                    if (!link)
                    {
                        leader.travelLimit = 0.0f;
                        break;
                    }
                    // A grant only authorizes the immediate upcoming connection.
                    // Never cross a second junction in the same substep.
                    if (!firstPart || !hasGrant(m_reservations, link->nodeId, link->id, v.id))
                    {
                        const float gap = traversed - v.length * 0.5f;
                        bool paced      = false;
                        if (m_predictiveApproachEnabled && firstPart && !v.laneChange)
                        {
                            const auto* lane = network.getLane(route.lanes[index]);
                            float clear      = conflictingClearanceTime(link->nodeId, link->id, v.id);
                            if (lane && signalEnabled(link->nodeId))
                            {
                                const auto state = signalState(link->nodeId, *lane);
                                if (state.aspect != JunctionSignal::Green && std::isfinite(state.untilGreen))
                                    clear = std::isfinite(clear) ? std::max(clear, state.untilGreen) : state.untilGreen;
                            }
                            else if (lane && approachSign(link->nodeId, lane->id) == JunctionSign::Stop)
                            {
                                const auto stopped = m_stopProgress.find(v.id);
                                if (stopped == m_stopProgress.end() || stopped->second.movement != link->id || !stopped->second.progress.satisfied)
                                    clear = JunctionApproachModel::Unknown;
                            }
                            if (lane && std::isfinite(clear))
                            {
                                const auto input  = approachInput(v, *lane, network);
                                const float speed = JunctionApproachModel::pacedSpeed(input, clear, m_approachParameters);
                                if (std::isfinite(speed) && speed > 0.0f && input.stopDistance > 0.0f)
                                {
                                    // Independently bound comfortable stopping speed. Never
                                    // let a forecast authorize even the front bumper to enter.
                                    const float brake         = std::max(0.1f, v.driver.comfortableBraking);
                                    const float stoppingSpeed = std::sqrt(2.0f * brake * input.stopDistance);
                                    leader.approachSpeedLimit = std::min({speed, stoppingSpeed, input.desiredSpeed});
                                    leader.travelLimit        = std::min(leader.travelLimit, input.stopDistance);
                                    paced                     = true;
                                }
                            }
                        }
                        if (!paced)
                            consider(gap, 0.0f, StopLineMargin);
                        break;
                    }
                    part = VehiclePathPart::Connection;
                }
                else
                {
                    part = VehiclePathPart::Lane;
                    ++index;
                }
                local     = 0.0f;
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
                    v.trip      = std::move(v.laneChange->targetTrip);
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
                float limit          = 0.0f;
                if (v.part == VehiclePathPart::Lane)
                {
                    const auto* lane = network.getLane(route.lanes[v.laneIndex]);
                    if (!lane)
                        return Result::Invalid;
                    limit = finalLane ? v.trip.endDistance : lane->length;
                }
                else
                {
                    const auto* link = network.getConnection(route.connections[v.laneIndex]);
                    if (!link)
                        return Result::Invalid;
                    limit = link->length;
                }
                if (!std::isfinite(limit) || limit < v.distance)
                    return Result::Invalid;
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
                if (v.part == VehiclePathPart::Lane && finalLane)
                    return Result::Arrived;
                v.distance = 0.0f;
                if (v.part == VehiclePathPart::Lane)
                    v.part = VehiclePathPart::Connection;
                else
                {
                    v.part = VehiclePathPart::Lane;
                    ++v.laneIndex;
                }
            }
            return Result::Invalid;
        }

        template<class Arrival>
        void tick(float dt, const LaneNetwork& network, Arrival& arrival)
        {
            auto occupancy = makeOccupancy();
            startLaneChanges(dt, network, occupancy);
            for (auto& [node, controller]: m_signals)
            {
                (void) node;
                controller.elapsed = std::fmod(controller.elapsed + dt, JunctionTrafficRules::cycleLength(controller.plan));
            }
            m_reservations = reserveJunctions(network, occupancy, dt);
            updateClearanceForecasts(network);
            m_junctionPacedCount = 0;
            for (const auto& [node, grants]: m_reservations)
            {
                (void) node;
                m_maxConcurrentJunctionGrants = std::max(m_maxConcurrentJunctionGrants, grants.size());
            }
            std::vector<Motion> motions;
            motions.reserve(m_vehicles.size());
            // Read only the old state until all decisions have been calculated.
            for (const auto& v: m_vehicles)
            {
                const auto leader = findLeader(v, network, occupancy);
                float target      = targetDrivingSpeed(v, network);
                if (std::isfinite(leader.approachSpeedLimit))
                {
                    target = std::max(0.1f, std::min(target, leader.approachSpeedLimit));
                    ++m_junctionPacedCount;
                }
                if (v.laneChange)
                {
                    const auto* lane = network.getLane(v.laneChange->targetTrip.route.lanes.front());
                    if (lane)
                        target = std::min(target, lane->speedLimit);
                }
                const float a   = IntelligentDriverModel::acceleration(v.speed, target, leader.gap, leader.speed, v.driver);
                float nextSpeed = std::max(0.0f, v.speed + a * dt);
                if (v.speed <= target)
                    nextSpeed = std::min(nextSpeed, target);
                float travel           = (v.speed + nextSpeed) * 0.5f * dt;
                const bool hardLimited = travel > leader.travelLimit;
                if (hardLimited)
                {
                    travel = leader.travelLimit;
                    // Hard safety guard may brake more strongly than IDM.
                    nextSpeed = std::min(nextSpeed, travel / dt);
                }
                if (v.laneChange)
                {
                    const float remaining = std::max(0.0f, v.laneChange->startDistance + v.laneChange->length - v.distance);
                    travel                = std::min(travel, remaining);
                }
                auto& diagnostic          = m_diagnostics[v.id];
                diagnostic.targetSpeed    = target;
                diagnostic.leaderGap      = leader.gap;
                diagnostic.travelLimit    = leader.travelLimit;
                diagnostic.paced          = std::isfinite(leader.approachSpeedLimit);
                diagnostic.hardLimited    = hardLimited;
                diagnostic.stoppedSeconds = nextSpeed < 0.15f ? diagnostic.stoppedSeconds + dt : 0.0f;
                motions.push_back({nextSpeed, travel});
            }
            const auto beforeMotion = m_vehicles.size();
            std::size_t i           = 0;
            std::erase_if(m_vehicles,
                          [&](Vehicle& v)
                          {
                              const auto motion = motions[i++];
                              v.acceleration    = (motion.speed - v.speed) / dt;
                              v.speed           = motion.speed;
                              const auto result = advance(v, motion.distance, network);
                              if (result == Result::Arrived)
                                  arrival(v.receiver);
                              if (result == Result::Invalid)
                                  ++m_cancelled;
                              return result != Result::Moving;
                          });
            if (m_vehicles.size() != beforeMotion)
            {
                pruneGrants();
                std::erase_if(m_diagnostics, [&](const auto& entry) { return std::none_of(m_vehicles.begin(), m_vehicles.end(), [&](const auto& v) { return v.id == entry.first; }); });
            }
        }

        std::map<VehicleId, VehicleDiagnostics> m_diagnostics;
        LaneGraph m_laneChangeGraph;
        MobilParameters m_mobilParameters{};
        bool m_mobilEnabled                  = false;
        bool m_testLaneChange                = false;
        bool m_lastTestAccepted              = false;
        std::uint64_t m_laneChangesStarted   = 0;
        std::uint64_t m_laneChangesCompleted = 0;
        struct PriorityWait
        {
            LaneConnectionId movement;
            std::uint64_t since;
        };
        std::map<VehicleId, PriorityWait> m_priorityWaiting;
        std::map<std::tuple<NodeId, SegmentId, LaneDirection>, ApproachPriority> m_approachPriorities;
        std::uint64_t m_priorityTick                 = 0;
        std::size_t m_junctionPrecedenceWaitingCount = 0;
        bool m_rightOfWayEnabled                     = true;
        struct SignalController
        {
            JunctionSignalPlan plan{};
            double elapsed = 0.0;
        };
        struct StopRecord
        {
            LaneConnectionId movement;
            JunctionStopProgress progress;
        };
        using ApproachControlKey = std::tuple<NodeId, SegmentId, LaneDirection>;
        std::map<NodeId, SignalController> m_signals;
        std::map<ApproachControlKey, int> m_signalGroups;
        std::map<ApproachControlKey, JunctionSign> m_approachSigns;
        std::map<VehicleId, StopRecord> m_stopProgress;
        std::map<VehicleId, LaneConnectionId> m_yellowCommitments;
        bool m_gapAcceptanceEnabled       = true;
        std::size_t m_gapOpportunityCount = 0;
        std::size_t m_stopWaitingCount    = 0;
        std::size_t m_signalWaitingCount  = 0;
        JunctionApproachParameters m_approachParameters{};
        bool m_predictiveApproachEnabled = true;
        ClearanceForecasts m_clearanceForecasts;
        std::size_t m_junctionPacedCount       = 0;
        std::size_t m_junctionBlockedExitCount = 0;
        std::size_t m_junctionWaitingCount     = 0;
        JunctionConflictMatrix m_conflictMatrix;
        std::size_t m_maxConcurrentJunctionGrants = 0;
        Reservations m_reservations;
        std::vector<Vehicle> m_vehicles;
        VehicleId m_nextId        = 1;
        std::uint64_t m_cancelled = 0;
    };
}
