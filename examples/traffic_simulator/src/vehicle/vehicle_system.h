#pragma once

#include "city/city_traffic_models.h"
#include "city/roundabout_topology.h"
#include "diagnostics/vehicle_diagnostics.h"
#include "driving_speed.h"
#include "intelligent_driver_model.h"
#include "junction_approach_model.h"
#include "junction_conflict_matrix.h"
#include "junction_flow_model.h"
#include "junction_right_of_way.h"
#include "junction_traffic_rules.h"
#include "lane_change_planner.h"
#include "mobil_model.h"
#include "movement_signal_program.h"
#include "navigation/congestion_router.h"
#include "navigation/lane_sampler.h"
#include "navigation/network_edit_reconciliation.h"
#include "policy/driving_policy.h"
#include "road_continuation_model.h"
#include "traffic_flow_policy.h"
#include "vehicle.h"
#include "pedestrian/pedestrian_network.h"
#include "vehicle_dynamics.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <type_traits>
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
                if (!isFreeContinuation(node))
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
        void restartScenarioTraffic() { clear();
            m_citizenGates.clear();
            m_cancelled          = 0;
            m_nextId             = 1;
            m_laneChangesStarted = m_laneChangesCompleted = 0;
            m_strategicLaneChanges = m_congestionReroutes = 0;
            m_rerouteCursor                               = 0;
            m_lastMergeFrom.clear();
            for (auto& [node, c]: m_crossings)
            {
                (void) node;
                c.restart();
            }
            m_testLaneChange              = false;
            m_lastTestAccepted            = false;
            m_maxConcurrentJunctionGrants = 0;
            m_priorityTick                = 0;
            for (auto& [node, controller]: m_signals)
            {
                (void) node;
                controller.elapsed = 0;
                controller.effectiveProgram.reset();
                controller.transitionRed = controller.program && !controller.program->phases.empty() ? std::max(2.0f, controller.program->phases.front().allRed) : 0.0f;
            }
        }
        const TrafficCalibration& calibration() const
        {
            return m_calibration;
        }
        bool setCalibration(const TrafficCalibration& value)
        {
            if (!TrafficCalibration::valid(value))
                return false;
            m_calibration = value;
            for (auto& v: m_vehicles)
                v.driver = m_calibration.apply(vehicleProperties(v.type, v.style).driver);
            return true;
        }
        VehicleProperties calibratedProperties(VehicleType type, DriverStyle style) const
        {
            auto p   = vehicleProperties(type, style);
            p.driver = m_calibration.apply(p.driver);
            return p;
        }
        std::uint64_t strategicLaneChanges() const
        {
            return m_strategicLaneChanges;
        }
        std::uint64_t congestionReroutes() const
        {
            return m_congestionReroutes;
        }
        const std::map<NodeId, PedestrianCrossing>& pedestrianCrossings() const
        {
            return m_crossings;
        }
        const PedestrianCrossing* pedestrianCrossing(NodeId node) const
        {
            const auto i = m_crossings.find(node);
            return i == m_crossings.end() ? nullptr : &i->second;
        }
        bool setPedestrianCrossing(NodeId node, bool enabled, const LaneNetwork& network, float interval = 12, float duration = 8)
        {
            if (!enabled)
            {
                const auto i = m_crossings.find(node);
                if (i != m_crossings.end() && i->second.walking)
                    return false;
                m_crossings.erase(node);
                return true;
            }
            if (!PedestrianCrossing::valid(interval, duration) || std::none_of(network.connections().begin(), network.connections().end(), [&](const auto& c) { return c.nodeId == node; }))
                return false;
            auto& c           = m_crossings[node];
            c.arrivalInterval = interval;
            c.walkingSeconds  = duration;
            return true;
        }
        bool requestPedestrianCrossing(NodeId node)
        {
            auto i = m_crossings.find(node);
            if (i == m_crossings.end())
                return false;
            i->second.request();
            return true;
        }
        void setCitizenCrossingDemand(const std::map<NodeId,std::pair<unsigned,unsigned>>& demand)
        {
            for(auto& [node,gate]:m_citizenGates)
            {
                auto i=demand.find(node);const unsigned active=i==demand.end()?0:i->second.second;
                if(gate.active&&!active){gate.open=false;gate.vehicleWindow=3;}
                gate.active=active;gate.waiting=i==demand.end()?0:i->second.first;
            }
            for(const auto& [node,counts]:demand)if(!m_citizenGates.contains(node))
            {auto& g=m_citizenGates[node];g.waiting=counts.first;g.active=counts.second;}
            std::erase_if(m_citizenGates,[](const auto& p){return !p.second.waiting&&!p.second.active&&!p.second.open&&p.second.vehicleWindow<=0;});
        }
        bool citizenMayCross(NodeId node) const
        {const auto i=m_citizenGates.find(node);return i!=m_citizenGates.end()&&i->second.open&&!i->second.active;}
        bool citizenCrossingActive(NodeId node) const
        {const auto i=m_citizenGates.find(node);return i!=m_citizenGates.end()&&(i->second.open||i->second.active);}
        bool pedestrianHeld(NodeId node) const
        {
            const auto* c = pedestrianCrossing(node);
            const auto g=m_citizenGates.find(node);
            return (c&&c->holdsTraffic())||(g!=m_citizenGates.end()&&g->second.held());
        }
        const DrivingPolicy& drivingPolicy() const
        {
            return m_drivingPolicy;
        }
        bool setDrivingPolicy(const DrivingPolicy& p)
        {
            if (!p.valid())
                return false;
            m_drivingPolicy = p;
            return true;
        }
        const RoundaboutRegistry& roundabouts() const
        {
            return m_roundabouts;
        }
        RoundaboutDefinition detectRoundabout(NodeId node, const LaneNetwork& network) const
        {
            return RoundaboutTopology::detect(network, node, [&](NodeId n, const LaneConnectionId& id) { return m_conflictMatrix.validMovement(n, id); });
        }
        bool registerRoundabout(NodeId node, const LaneNetwork& network)
        {
            auto ring = detectRoundabout(node, network);
            if (ring.sectors.empty())
                return false;
            for (const auto& [key, old]: m_roundabouts)
            {
                (void) key;
                const auto overlap = std::count_if(ring.sectors.begin(), ring.sectors.end(), [&](const auto& sector) { return old.contains(sector.representative); });
                if (overlap)
                    return static_cast<std::size_t>(overlap) == ring.sectors.size() && old.sectors.size() == ring.sectors.size();
            }
            m_roundabouts.emplace(node, std::move(ring));
            return true;
        }
        bool unregisterRoundabout(NodeId node)
        {
            for (auto i = m_roundabouts.begin(); i != m_roundabouts.end(); ++i)
                if (i->second.containsNode(node))
                {
                    m_roundabouts.erase(i);
                    return true;
                }
            return false;
        }
        std::optional<TrafficRoute> applyDrivingPolicy(const TrafficRoute& route, const LaneNetwork& network, unsigned roll, VehicleType type) const
        {
            return planPolicyRoute(route, network, m_roundabouts, m_drivingPolicy, roll, type, [&](NodeId n, const LaneConnectionId& id) { return m_conflictMatrix.validMovement(n, id); });
        }
        bool configureRoundabout(NodeId node, const LaneNetwork& network)
        {
            auto ring = detectRoundabout(node, network);
            if (ring.sectors.empty())
                return false;
            for (const auto& sector: ring.sectors)
            {
                if (signalEnabled(sector.end))
                    return false;
                for (const auto& incoming: network.lanes())
                    if (incoming.endNodeId == sector.end && approachSign(sector.end, incoming.id) == JunctionSign::Stop)
                        return false;
            }
            if (!registerRoundabout(node, network))
                return false;
            for (const auto& sector: ring.sectors)
                for (const auto& incoming: network.lanes())
                    if (incoming.endNodeId == sector.end)
                    {
                        const bool circulating = ring.contains(incoming.id);
                        setApproachPriority(sector.end, incoming.id, circulating ? ApproachPriority::Priority : ApproachPriority::Yield);
                        setApproachSign(sector.end, incoming.id, circulating ? JunctionSign::None : JunctionSign::Yield);
                    }
            return true;
        }
        // Bounded, hysteretic live rerouting. A route replacement cannot move
        // the vehicle centre or invalidate a committed/rear-clearance grant.
        void rerouteCongestion(const CongestionRouter& router, const LaneNetwork& network)
        {
            if (m_vehicles.empty())
                return;
            const auto budget = std::min<std::size_t>(16, m_vehicles.size());
            for (std::size_t i = 0; i < budget; ++i)
            {
                auto& v = m_vehicles[m_rerouteCursor++ % m_vehicles.size()];
                if (v.laneChange || v.part != VehiclePathPart::Lane || v.laneIndex + 1 >= v.trip.route.lanes.size())
                    continue;
                const auto* lane = network.getLane(v.trip.route.lanes[v.laneIndex]);
                const auto* dest = network.getLane(v.trip.route.lanes.back());
                if (!lane || !dest || dest->length <= 0 || v.distance < v.length + 2 || lane->length - v.distance < 35)
                    continue;
                bool reserved = false;
                for (const auto& [node, grants]: m_reservations)
                {
                    (void) node;
                    if (std::any_of(grants.begin(), grants.end(), [&](const auto& g) { return g.vehicle == v.id; }))
                    {
                        reserved = true;
                        break;
                    }
                }
                if (reserved)
                    continue;
                const TrafficEndpoint from{0, lane->id, v.distance / lane->length, true};
                const TrafficEndpoint to{v.receiver, dest->id, v.trip.endDistance / dest->length, true};
                auto next = router.find(m_laneChangeGraph, network, from, to);
                if (!next || next->route.connections.empty())
                    continue;
                next = applyDrivingPolicy(*next, network, v.policyRoll, v.type);
                if (!next)
                    continue;
                const double current     = router.estimate(network, v.trip, v.laneIndex, v.distance);
                const double alternative = router.estimate(network, *next, 0, v.distance);
                if (!std::isfinite(current) || !std::isfinite(alternative) || current - alternative < std::max(5.0, current * .15))
                    continue;
                v.trip      = std::move(*next);
                v.laneIndex = 0;
                ++m_congestionReroutes;
            }
        }
        bool isFreeContinuation(NodeId node) const
        {
            if (!m_roadContinuations.contains(node) || signalEnabled(node) || m_crossings.contains(node) || m_citizenGates.contains(node))
                return false;
            const auto hasControl = [node](const auto& controls) { return std::any_of(controls.begin(), controls.end(), [node](const auto& entry) { return std::get<0>(entry.first) == node; }); };
            return !hasControl(m_approachSigns);
        }
        std::size_t freeContinuationCount() const
        {
            return static_cast<std::size_t>(std::count_if(m_roadContinuations.nodes().begin(), m_roadContinuations.nodes().end(), [this](NodeId node) { return isFreeContinuation(node); }));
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
                it->second.plan = plan;
                if (!it->second.program)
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
            if (pedestrianHeld(node))
                return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
            const auto it = m_signals.find(node);
            if (it == m_signals.end())
                return {JunctionSignal::Green, JunctionTrafficRules::Unknown, 0.0f};
            // This overload is legacy approach state only. Custom phases must query an exact movement.
            if (it->second.program)
                return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
            if (it->second.transitionRed > 0)
            {
                const auto next = JunctionTrafficRules::signal(it->second.plan, 0, signalGroup(node, lane));
                return {JunctionSignal::Red, it->second.transitionRed + next.untilGreen, it->second.transitionRed + next.untilGreen};
            }
            return JunctionTrafficRules::signal(it->second.plan, it->second.elapsed, signalGroup(node, lane));
        }
        const MovementSignalProgram* movementSignalProgram(NodeId node) const
        {
            const auto it = m_signals.find(node);
            return it == m_signals.end() || !it->second.program ? nullptr : &*it->second.program;
        }
        bool movementSignalProgramValid(NodeId node) const
        {
            const auto it = m_signals.find(node);
            return it != m_signals.end() && it->second.program && it->second.programValid;
        }
        std::string validateSignalProgram(NodeId node, const MovementSignalProgram& p, const LaneNetwork& network) const
        {
            return MovementSignalModel::validate(p, node, network, m_conflictMatrix);
        }
        MovementSignalProgram automaticSignalProgram(NodeId node, const LaneNetwork& network) const
        {
            return MovementSignalModel::automatic(node, network, m_conflictMatrix);
        }
        bool setMovementSignalProgram(NodeId node, const MovementSignalProgram& p, const LaneNetwork& network)
        {
            if (!validateSignalProgram(node, p, network).empty())
                return false;
            auto& controller = m_signals[node];
            if (controller.program && *controller.program == p && controller.programValid)
                return true;
            controller.program = p;
            controller.effectiveProgram.reset();
            controller.programValid  = true;
            controller.elapsed       = 0;
            controller.transitionRed = std::max(2.0f, p.phases.front().allRed);
            return true;
        }
        void clearMovementSignalProgram(NodeId node)
        {
            const auto it = m_signals.find(node);
            if (it == m_signals.end() || !it->second.program)
                return;
            auto& c = it->second;
            c.program.reset();
            c.effectiveProgram.reset();
            c.programValid  = false;
            c.elapsed       = 0;
            c.transitionRed = std::max(2.0f, c.plan.allRed);
        }
        MovementSignalPosition movementSignalPosition(NodeId node) const
        {
            const auto it = m_signals.find(node);
            if (it == m_signals.end() || !it->second.program || !it->second.programValid)
                return {};
            const auto& c = it->second;
            if (pedestrianHeld(node))
                return {0, JunctionSignal::Red, 0};
            if (c.transitionRed > 0)
                return {0, JunctionSignal::Red, c.transitionRed};
            return MovementSignalModel::position(c.effectiveProgram ? *c.effectiveProgram : *c.program, c.elapsed);
        }
        JunctionSignalState signalState(NodeId node, const Lane& lane, const LaneConnectionId& movement) const
        {
            if (pedestrianHeld(node))
                return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
            const auto it = m_signals.find(node);
            if (it == m_signals.end())
                return {JunctionSignal::Green, JunctionTrafficRules::Unknown, 0};
            const auto& c = it->second;
            if (!c.program)
                return signalState(node, lane);
            if (!c.programValid)
                return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
            if (c.transitionRed > 0)
            {
                const auto next = MovementSignalModel::signal(c.effectiveProgram ? *c.effectiveProgram : *c.program, 0, movement);
                return {JunctionSignal::Red, c.transitionRed + next.untilGreen, c.transitionRed + next.untilGreen};
            }
            return MovementSignalModel::signal(c.effectiveProgram ? *c.effectiveProgram : *c.program, c.elapsed, movement);
        }
        void resetTrafficControls()
        {
            m_roundabouts.clear();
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
            m_citizenGates.clear();
            m_lastMergeFrom.clear();
            std::erase_if(m_crossings, [&](const auto& entry) { return std::none_of(next.connections().begin(), next.connections().end(), [&](const auto& link) { return link.nodeId == entry.first; }); });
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
            // Revalidate explicitly registered rings after topology edits.
            const auto previousRings = std::move(m_roundabouts);
            m_roundabouts.clear();
            for (const auto& [anchor, ring]: previousRings)
            {
                (void) ring;
                registerRoundabout(anchor, next);
            }
            // Topology edits cannot silently authorize a newly conflicting path.
            // An invalid custom program remains installed, but holds all red.
            for (auto& [node, c]: m_signals)
                if (c.program)
                {
                    const bool valid = validateSignalProgram(node, *c.program, next).empty();
                    if (valid && !c.programValid)
                    {
                        c.elapsed = 0;
                        c.effectiveProgram.reset();
                        c.transitionRed = std::max(2.0f, c.program->phases.front().allRed);
                    }
                    c.programValid = valid;
                }
            // Keep short intermediate lanes on controlled traversal: their
            // front/rear occupancy may span more than one node in one tick.
            m_roadContinuations.rebuild(next, m_conflictMatrix, maxLength + 4.0f);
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
                    {
                        separation = std::abs(other.distance - distance);
                        if (other.laneChange)
                            separation -= other.length * .5f * std::max(0.0f, 1.0f / other.laneChange->stationMap.minScale - 1.0f);
                    }
                    if (other.laneChange && other.laneChange->targetTrip.route.lanes.front() == id)
                        separation = std::min(separation, std::abs(other.laneChange->targetDistance(other.distance) - distance) - other.length * .5f * std::max(0.0f, other.laneChange->stationMap.maxScale - 1.0f));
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

        bool spawn(TrafficRoute trip, TrafficEndpointId source, TrafficEndpointId receiver, float desiredSpeed, const LaneNetwork& network, VehicleType type = VehicleType::Car, DriverStyle style = DriverStyle::Normal, unsigned policyRoll = 0)
        {
            const auto properties = calibratedProperties(type, style);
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
            m_vehicles.push_back({.id = m_nextId++, .source = source, .receiver = receiver, .trip = std::move(trip), .distance = distance, .speed = 0.0f, .desiredSpeed = std::min(desiredSpeed, properties.maximumSpeed), .length = properties.length, .width = properties.width, .type = type, .style = style, .driver = properties.driver, .lateralAcceleration = properties.lateralAcceleration, .policyRoll = policyRoll % 100});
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
            if (!std::isfinite(dt) || dt <= 0.0f || (m_vehicles.empty() && m_signals.empty() && m_crossings.empty() && m_citizenGates.empty()))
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
            bool rearGhost = false;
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

        // Visit upcoming connection entries in route-distance order, including
        // those beyond free continuations or a connection currently occupied.
        template<class Visit>
        static void walkUpcoming(const Vehicle& v, const LaneNetwork& network, float horizon, Visit&& visit)
        {
            const auto& route = v.trip.route;
            auto index        = v.laneIndex;
            float distance    = 0.0f;
            if (v.part == VehiclePathPart::Connection)
            {
                if (index >= route.connections.size())
                    return;
                const auto* link = network.getConnection(route.connections[index]);
                if (!link)
                    return;
                distance = std::max(0.0f, link->length - v.distance);
                ++index;
            }
            for (; index < route.connections.size(); ++index)
            {
                const auto* lane = network.getLane(route.lanes[index]);
                const auto* link = network.getConnection(route.connections[index]);
                const auto* next = network.getLane(route.lanes[index + 1]);
                if (!lane || !link || !next)
                    return;
                const float local = v.part == VehiclePathPart::Lane && index == v.laneIndex ? v.distance : 0.0f;
                distance += std::max(0.0f, lane->length - local);
                if (distance > horizon || !visit(index, *lane, *link, *next, distance))
                    return;
                distance += link->length;
            }
        }

        // Distance of the vehicle centre beyond earlier path ends. Preserve
        // physical rear occupancy even across very short intermediate paths.
        template<class Visit>
        static void walkBehind(const Vehicle& v, const LaneNetwork& network, float horizon, Visit&& visit)
        {
            const auto& route = v.trip.route;
            std::size_t index = v.laneIndex;
            auto part         = v.part;
            float past        = v.distance;
            while (past <= horizon)
            {
                if (part == VehiclePathPart::Lane)
                {
                    if (index == 0)
                        break;
                    --index;
                    const auto* link = network.getConnection(route.connections[index]);
                    if (!link)
                        break;
                    visit(connectionKey(link->id), link, past, link->length);
                    past += link->length;
                    part = VehiclePathPart::Connection;
                }
                else
                {
                    const auto* lane = network.getLane(route.lanes[index]);
                    if (!lane)
                        break;
                    visit(laneKey(lane->id), static_cast<const LaneConnection*>(nullptr), past, lane->length);
                    past += lane->length;
                    part = VehiclePathPart::Lane;
                }
            }
        }

        // Same movement is a longitudinal car-following problem. Distinct
        // movements (including forks/merges) retain the swept conflict matrix.
        bool admissionConflict(NodeId node, const LaneConnectionId& a, const LaneConnectionId& b) const
        {
            if (a == b && m_conflictMatrix.validMovement(node, a))
                return false;
            return m_conflictMatrix.conflicts(node, a, b);
        }

        const Occupant* approachLeader(const Vehicle& v, const LaneNetwork& network, const Occupancy& occupancy, std::size_t targetIndex) const
        {
            const auto& route = v.trip.route;
            for (std::size_t i = v.laneIndex; i <= targetIndex; ++i)
            {
                if (i != v.laneIndex || v.part == VehiclePathPart::Lane)
                {
                    const float local = i == v.laneIndex ? v.distance : 0.0f;
                    if (const auto* ahead = firstAhead(occupancy, laneKey(route.lanes[i]), local, v.id, false))
                        return ahead;
                }
                if (i == targetIndex)
                    break;
                const float local = i == v.laneIndex && v.part == VehiclePathPart::Connection ? v.distance : 0.0f;
                if (!network.getConnection(route.connections[i]))
                    break;
                if (const auto* ahead = firstAhead(occupancy, connectionKey(route.connections[i]), local, v.id, false))
                    return ahead;
            }
            return nullptr;
        }

        Occupancy makeOccupancy(const LaneNetwork& network) const
        {
            Occupancy result;
            for (const auto& v: m_vehicles)
            {
                const auto path = v.part == VehiclePathPart::Lane ? laneKey(v.trip.route.lanes[v.laneIndex]) : connectionKey(v.trip.route.connections[v.laneIndex]);
                Occupant car{v.id, v.distance, v.speed, v.length, v.desiredSpeed, v.driver};
                if (v.laneChange)
                    car.length *= std::max(1.0f, 1.0f / v.laneChange->stationMap.minScale);
                result[path].push_back(car);
                walkBehind(v, network, v.length * 0.5f + StopLineMargin + 4.0f,
                           [&](const PathKey& prior, const LaneConnection*, float past, float length)
                           {
                               auto ghost      = car;
                               ghost.distance  = length + past;
                               ghost.rearGhost = true;
                               result[prior].push_back(ghost);
                           });
                if (v.laneChange)
                {
                    auto target     = car;
                    target.distance = v.laneChange->targetDistance(v.distance);
                    target.length   = v.length * std::max(1.0f, v.laneChange->stationMap.maxScale);
                    target.speed    = v.speed * std::min(1.0f, v.laneChange->stationMap.minScale);
                    result[laneKey(v.laneChange->targetTrip.route.lanes.front())].push_back(target);
                }
            }
            for (auto& [path, cars]: result)
            {
                (void) path;
                std::sort(cars.begin(), cars.end(), [](const auto& a, const auto& b) { return std::tie(a.distance, a.id) < std::tie(b.distance, b.id); });
            }
            return result;
        }

        static const Occupant* firstAhead(const Occupancy& occupancy, const PathKey& path, float distance, VehicleId self, bool includeGhosts = true)
        {
            const auto it = occupancy.find(path);
            if (it == occupancy.end())
                return nullptr;
            const auto& cars = it->second;
            auto car         = std::lower_bound(cars.begin(), cars.end(), distance, [](const Occupant& a, float d) { return a.distance < d; });
            while (car != cars.end() && (car->id == self || (!includeGhosts && car->rearGhost)))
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
                if (car.id == self || car.rearGhost)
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

        static MobilSituation mobilSituation(const Occupant& ego, const Occupant& targetEgo, const Neighbors& old, const Neighbors& target, float oldLimit, float newLimit)
        {
            MobilSituation result;
            result.ego = {localAcceleration(ego, old.ahead, oldLimit), localAcceleration(targetEgo, target.ahead, newLimit)};
            if (old.behind)
                result.oldFollower = MobilAccelerationPair{localAcceleration(*old.behind, &ego, oldLimit), localAcceleration(*old.behind, old.ahead, oldLimit)};
            if (target.behind)
                result.newFollower = MobilAccelerationPair{localAcceleration(*target.behind, target.ahead, newLimit), localAcceleration(*target.behind, &targetEgo, newLimit)};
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

        std::optional<LaneChange> proposeLaneChange(const Vehicle& v, const Lane& from, const Lane& to, const LaneNetwork& network, float length, bool& strategic) const
        {
            return LaneChangePlanner::propose(v, from, to, network, length, strategic, m_laneChangeGraph, m_calibration, RequestDistance, m_drivingPolicy, m_roundabouts, [&](NodeId n, const LaneConnectionId& id) { return m_conflictMatrix.validMovement(n, id); });
        }

        void startLaneChanges(float dt, const LaneNetwork& network, Occupancy& occupancy)
        {
            const bool test = std::exchange(m_testLaneChange, false);
            bool testUsed   = false;
            for (auto& v: m_vehicles)
            {
                v.laneChangeCooldown = std::max(0.0f, v.laneChangeCooldown - dt);
                if ((!m_mobilEnabled && !m_calibration.mandatoryLanes && m_drivingPolicy.roundabout == RoundaboutLanePolicy::Legacy && !m_drivingPolicy.keepRight && (!test || testUsed)) || v.laneChange || v.part != VehiclePathPart::Lane || v.laneChangeCooldown > 0.0f || v.speed < 2.0f || v.distance < v.length * 0.5f + 5.0f)
                    continue;
                if (!m_mobilEnabled && (!test || testUsed) && (m_priorityTick + static_cast<std::uint64_t>(v.id)) % 10 != 0)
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
                bool bestStrategic = false;
                float bestScore    = -Infinity;
                const bool manual  = test && !testUsed;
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
                    bool strategic = false;
                    auto change    = proposeLaneChange(v, *from, *to, network, length, strategic);
                    if (!change)
                        continue;
                    auto targetEgo     = ego;
                    targetEgo.distance = change->targetDistance(v.distance);
                    targetEgo.length *= std::max(1.0f, change->stationMap.maxScale);
                    targetEgo.speed *= std::min(1.0f, change->stationMap.minScale);
                    auto fastEgo   = targetEgo;
                    fastEgo.speed  = v.speed * std::max(1.0f, change->stationMap.maxScale);
                    auto sourceEgo = ego;
                    sourceEgo.length *= std::max(1.0f, 1.0f / change->stationMap.minScale);
                    if (old.ahead && !sufficientClearance(sourceEgo, *old.ahead))
                        continue;
                    if (old.behind && sourceEgo.length > ego.length + .01f && !sufficientClearance(*old.behind, sourceEgo))
                        continue;
                    const auto target = neighbors(occupancy, to->id, targetEgo.distance, v.id);
                    if (target.ahead && !sufficientClearance(fastEgo, *target.ahead))
                        continue;
                    if (target.behind && !sufficientClearance(*target.behind, targetEgo))
                        continue;
                    const auto situation = mobilSituation(sourceEgo, targetEgo, old, target, from->speedLimit, to->speedLimit);
                    if (situation.newFollower && situation.newFollower->after < -4.0f)
                        continue;
                    if (manual)
                    {
                        best          = std::move(change);
                        bestStrategic = strategic;
                        break;
                    }
                    if (strategic)
                    {
                        if (!bestStrategic || change->targetTrip.route.length < best->targetTrip.route.length)
                        {
                            best          = std::move(change);
                            bestStrategic = true;
                        }
                        continue;
                    }
                    if (!m_mobilEnabled || bestStrategic)
                        continue;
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
                    if (bestStrategic)
                        ++m_strategicLaneChanges;
                    if (manual)
                        testUsed = true;
                    // Publish both occupied lanes before evaluating another
                    // candidate. Do not retain neighbor pointers across rebuild.
                    occupancy = makeOccupancy(network);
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
        JunctionApproachInput routeApproachInput(const Vehicle& v, float distance, const LaneNetwork& network) const
        {
            distance = std::max(0.0f, distance);
            return {distance, std::max(0.0f, distance - v.length * 0.5f - StopLineMargin), v.speed, targetDrivingSpeed(v, network, [this](NodeId node) {return isFreeContinuation(node); }), v.driver.acceleration, v.driver.comfortableBraking};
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
                if (isFreeContinuation(node))
                    continue;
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
                        if (v.part == VehiclePathPart::Connection && route.connections[v.laneIndex] == g.movement)
                            remaining = link->length - v.distance + rear;
                        if (remaining < 0.0f)
                            walkBehind(v, network, rear,
                                       [&](const auto&, const LaneConnection* prior, float past, float)
                                       {
                                           if (prior && prior->id == g.movement)
                                               remaining = std::max(0.0f, rear - past);
                                       });
                        if (remaining < 0.0f)
                            walkUpcoming(v, network, m_approachParameters.maximumRequestDistance,
                                         [&](std::size_t, const Lane&, const LaneConnection& upcoming, const Lane&, float distance)
                                         {
                                             if (upcoming.id != g.movement)
                                                 return true;
                                             remaining = distance + upcoming.length + rear;
                                             return false;
                                         });
                        if (remaining >= 0.0f && v.speed > 0.15f)
                        {
                            const float turnLimit     = link->turnType == LaneTurnType::Straight ? 50.0f / 3.6f : 20.0f / 3.6f;
                            const float crossingSpeed = std::min({v.speed, turnLimit, targetDrivingSpeed(v, network, [this](NodeId node) { return isFreeContinuation(node); })});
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
                if (f.vehicle == self || !admissionConflict(node, movement, f.movement))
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
                bool mayRevoke      = false;
                VehicleId preceding = 0;
            };
            std::vector<Request> requests;
            const auto protect = [&](NodeId node, const LaneConnectionId& movement, VehicleId id)
            {
                if (!hasGrant(result, node, movement, id))
                    result[node].push_back({movement, id});
            };
            const auto compatible = [&](const Request& request)
            {
                if (request.preceding && !hasGrant(result, request.node, request.grant.movement, request.preceding))
                    return false;
                const auto it = result.find(request.node);
                if (it == result.end())
                    return true;
                for (const auto& g: it->second)
                    if (g.vehicle != request.grant.vehicle && admissionConflict(request.node, g.movement, request.grant.movement))
                        return false;
                return true;
            };
            // Install all physical occupancy before any speculative decision.
            // A short lane may leave a vehicle spanning more than two nodes.
            for (const auto& v: m_vehicles)
            {
                auto& d           = m_diagnostics[v.id];
                d.junction        = JunctionDecision::None;
                const auto& route = v.trip.route;
                const float rear  = v.length * 0.5f + StopLineMargin;
                if (v.part == VehiclePathPart::Connection)
                {
                    if (const auto* link = network.getConnection(route.connections[v.laneIndex]))
                    {
                        protect(link->nodeId, link->id, v.id);
                        d.junction = isFreeContinuation(link->nodeId) ? JunctionDecision::Continuation : JunctionDecision::Crossing;
                    }
                }
                walkBehind(v, network, rear,
                           [&](const auto&, const LaneConnection* link, float, float)
                           {
                               if (link)
                                   protect(link->nodeId, link->id, v.id);
                           });
                const float reach = std::max(0.0f, v.speed) * MaxStep + 0.5f * std::max(0.0f, v.driver.acceleration) * MaxStep * MaxStep + 0.01f;
                if (!v.laneChange)
                    walkUpcoming(v, network, rear + reach,
                                 [&](std::size_t, const Lane&, const LaneConnection& link, const Lane&, float distance)
                                 {
                                     if (isFreeContinuation(link.nodeId) || (distance <= rear && hasGrant(m_reservations, link.nodeId, link.id, v.id)))
                                     {
                                         protect(link.nodeId, link.id, v.id);
                                         return true;
                                     }
                                     return false;
                                 });
            }

            // Explicit priority traffic can be visible on upstream segments,
            // not merely after its centre enters the final approach lane.
            // This is a forecast only; it can never authorize a conflicting entry.
            // Crossing requests drain the junction before a WALK batch starts.
            // A revocable speculative grant does not count as occupancy.
            if (!m_crossings.empty() || !m_citizenGates.empty())
            {
                for (const auto& v: m_vehicles)
                {
                    if (v.laneChange)
                        continue;
                    walkUpcoming(v, network, m_approachParameters.maximumRequestDistance,
                                 [&](std::size_t, const Lane&, const LaneConnection& link, const Lane&, float distance)
                                 {
                                     if (isFreeContinuation(link.nodeId) || hasGrant(result, link.nodeId, link.id, v.id))
                                         return true;
                                     const auto it = m_crossings.find(link.nodeId);
                                     if (((it != m_crossings.end() && !it->second.walking) || m_citizenGates.contains(link.nodeId)) && !citizenCrossingActive(link.nodeId) && !(it!=m_crossings.end()&&it->second.walking) && hasGrant(m_reservations, link.nodeId, link.id, v.id))
                                     {
                                         const float stop  = std::max(0.0f, distance - v.length * .5f - StopLineMargin);
                                         const auto yellow = m_yellowCommitments.find(v.id);
                                         if (!JunctionFlowModel::canRevoke(v.speed, stop, v.driver.comfortableBraking) || (yellow != m_yellowCommitments.end() && yellow->second == link.id))
                                             protect(link.nodeId, link.id, v.id);
                                     }
                                     return false;
                                 });
                }
                for (auto& [node, c]: m_crossings)
                {
                    const auto i = result.find(node);
                    c.tick(dt, (i != result.end() && !i->second.empty())||citizenCrossingActive(node));
                }
            }
            for(auto& [node,g]:m_citizenGates)
            {
                const auto i=result.find(node);const auto* legacy=pedestrianCrossing(node);
                g.tick(dt,i!=result.end()&&!i->second.empty(),legacy&&legacy->walking);
            }
            struct Intent
            {
                LaneConnectionId movement;
                VehicleId vehicle;
                float eta;
            };
            std::map<NodeId, std::vector<Intent>> priorityIntents;
            if (m_rightOfWayEnabled && m_predictiveApproachEnabled)
                for (const auto& v: m_vehicles)
                {
                    if (v.laneChange)
                        continue;
                    walkUpcoming(v, network, m_approachParameters.maximumRequestDistance,
                                 [&](std::size_t, const Lane& lane, const LaneConnection& link, const Lane& next, float distance)
                                 {
                                     if (isFreeContinuation(link.nodeId))
                                         return true;
                                     // Never predict circulating priority from a car still
                                     // waiting to ENTER the roundabout at an earlier yield.
                                     // Past an unresolved controlled movement its arrival is
                                     // unknown, not an approaching priority vehicle.
                                     if (hasGrant(result, link.nodeId, link.id, v.id))
                                         return true;
                                     if (!signalEnabled(link.nodeId) && approachSign(link.nodeId, lane.id) == JunctionSign::None && approachPriority(link.nodeId, lane.id) == ApproachPriority::Priority && TrafficFlowPolicy::forecastRelevant(v.speed, distance))
                                     {
                                         const auto* ahead  = firstAhead(occupancy, laneKey(next.id), 0.0f, v.id);
                                         const bool blocked = ahead && ahead->speed < 0.5f && ahead->distance < v.length + ahead->length * 0.5f + std::max(v.driver.minimumGap, ahead->driver.minimumGap) + StopLineMargin;
                                         if (!blocked)
                                         {
                                             auto input         = routeApproachInput(v, distance, network);
                                             input.desiredSpeed = std::max(input.desiredSpeed, input.speed);
                                             const float eta    = JunctionApproachModel::arrivalTime(input);
                                             if (std::isfinite(eta) && eta <= m_calibration.priorityHorizon)
                                                 priorityIntents[link.nodeId].push_back({link.id, v.id, eta});
                                         }
                                     }
                                     return false;
                                 });
                }
            for (const auto& v: m_vehicles)
            {
                auto& diagnostic = m_diagnostics[v.id];
                if (v.laneChange)
                {
                    diagnostic.junction = JunctionDecision::LaneChanging;
                    continue;
                }
                const Lane* lane           = nullptr;
                const LaneConnection* link = nullptr;
                const Lane* next           = nullptr;
                std::size_t approachIndex  = 0;
                float distance             = 0.0f;
                const float horizonLimit   = m_predictiveApproachEnabled ? m_approachParameters.maximumRequestDistance : RequestDistance;
                walkUpcoming(v, network, horizonLimit,
                             [&](std::size_t index, const Lane& from, const LaneConnection& movement, const Lane& to, float remaining)
                             {
                                 if (isFreeContinuation(movement.nodeId))
                                 {
                                     if (diagnostic.junction == JunctionDecision::None)
                                         diagnostic.junction = JunctionDecision::Continuation;
                                     return true;
                                 }
                                 // If the nose is already committed to the first movement,
                                 // prepare the following controlled node without releasing it.
                                 if (hasGrant(result, movement.nodeId, movement.id, v.id))
                                     return true;
                                 lane          = &from;
                                 link          = &movement;
                                 next          = &to;
                                 approachIndex = index;
                                 distance      = remaining;
                                 return false;
                             });
                if (!lane || !link || !next)
                    continue;
                diagnostic.junction = JunctionDecision::BeyondRequestHorizon;
                if (pedestrianHeld(link->nodeId))
                {
                    diagnostic.junction = JunctionDecision::PedestrianHeld;
                    continue;
                }
                const auto input = routeApproachInput(v, distance, network);
                float eta        = JunctionApproachModel::arrivalTime(input);
                if (!std::isfinite(eta) || eta < 0.0f)
                    eta = JunctionApproachModel::Unknown;
                float horizon = RequestDistance;
                if (m_predictiveApproachEnabled)
                {
                    const float prediction = JunctionApproachModel::requestDistance(input, m_approachParameters);
                    if (std::isfinite(prediction))
                        horizon = std::clamp(prediction, RequestDistance, m_approachParameters.maximumRequestDistance);
                    // A near-term arrival should not need to be almost stopped
                    // before requesting permission. Bound speculative holding time.
                    horizon = std::min(horizonLimit, std::max(horizon, v.speed * 2.0f + v.length));
                    if (distance > RequestDistance && eta > m_approachParameters.maximumGrantLeadTime)
                        continue;
                }
                if (distance > horizon)
                    continue;
                VehicleId preceding = 0;
                if (const auto* ahead = approachLeader(v, network, occupancy, approachIndex))
                {
                    // A follower may use the same validated movement, but must
                    // never reserve a different path in front of its leader.
                    if (!m_conflictMatrix.validMovement(link->nodeId, link->id) || (!hasGrant(m_reservations, link->nodeId, link->id, ahead->id) && !hasGrant(result, link->nodeId, link->id, ahead->id)))
                    {
                        diagnostic.junction = JunctionDecision::FollowingApproach;
                        continue;
                    }
                    preceding = ahead->id;
                }
                const bool signalled = signalEnabled(link->nodeId);
                const auto sign      = signalled ? JunctionSign::None : approachSign(link->nodeId, lane->id);
                if (sign == JunctionSign::Stop)
                {
                    JunctionStopProgress progress{};
                    if (const auto it = m_stopProgress.find(v.id); it != m_stopProgress.end() && it->second.movement == link->id)
                        progress = it->second.progress;
                    // IDM stops at its minimum gap from a virtual leader.
                    // Accept that position rather than requiring exact zero gap.
                    const bool onApproach = v.part == VehiclePathPart::Lane && v.laneIndex == approachIndex;
                    if (!onApproach)
                        progress = JunctionStopProgress{};
                    else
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
                    const auto state      = signalState(link->nodeId, *lane, link->id);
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
                const bool canBrake = JunctionFlowModel::canRevoke(v.speed, input.stopDistance, v.driver.comfortableBraking);
                if (const auto* ahead = firstAhead(occupancy, laneKey(next->id), 0.0f, v.id))
                {
                    const float required = (v.length + ahead->length) * 0.5f + std::max(v.driver.minimumGap, ahead->driver.minimumGap) + v.length * 0.5f + StopLineMargin;
                    if (!TrafficFlowPolicy::exitAvailable(ahead->distance, required, ahead->speed, eta, canBrake && m_predictiveApproachEnabled && !signalled && sign != JunctionSign::Stop))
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
                        crossing.speed        = std::min(crossing.desiredSpeed, std::sqrt(std::max(0.0f, input.speed * input.speed + 2.0f * std::max(0.0f, input.acceleration) * input.stopDistance)));
                        const float duration  = JunctionApproachModel::arrivalTime(crossing);
                        if (std::isfinite(duration))
                            priority.clearAt = priority.eta + duration;
                    }
                    priority.vehicle          = static_cast<std::uint64_t>(v.id);
                    const auto last           = m_lastMergeFrom.find(std::tuple{link->nodeId, link->id.to.segmentId, link->id.to.direction, link->id.to.index});
                    priority.zipperLastServed = m_calibration.zipperMerges && last != m_lastMergeFrom.end() && last->second == link->id.from;
                    priority.waitingSince     = m_priorityTick;
                    const auto it             = m_priorityWaiting.find(v.id);
                    if (it != m_priorityWaiting.end() && it->second.movement == link->id)
                        priority.waitingSince = it->second.since;
                    currentWaiting.emplace(v.id, PriorityWait{link->id, priority.waitingSince});
                }
                const bool mayRevoke = m_rightOfWayEnabled && !signalled && sign != JunctionSign::Stop && canBrake;
                const bool locked    = hasGrant(m_reservations, link->nodeId, link->id, v.id) && !mayRevoke;
                bool mustYield       = false;
                if (!locked && m_rightOfWayEnabled && !signalled && priority.priority < ApproachPriority::Priority)
                    if (const auto it = priorityIntents.find(link->nodeId); it != priorityIntents.end())
                        for (const auto& other: it->second)
                            if (other.vehicle != v.id && admissionConflict(link->nodeId, link->id, other.movement) && (!m_gapAcceptanceEnabled || !JunctionTrafficRules::fitsGap(priority.clearAt, other.eta, m_calibration.yieldGap)))
                            {
                                mustYield = true;
                                break;
                            }
                if (mustYield)
                {
                    diagnostic.junction = JunctionDecision::Precedence;
                    ++m_junctionWaitingCount;
                    ++m_junctionPrecedenceWaitingCount;
                    continue;
                }
                requests.push_back({link->nodeId, {link->id, v.id}, distance, priority, mayRevoke, preceding});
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
                    const auto order = RightOfWayModel::order(
                            candidates, [&](std::size_t a, std::size_t b) { return admissionConflict(node, requests[indices[a]].grant.movement, requests[indices[b]].grant.movement); }, m_gapAcceptanceEnabled && m_predictiveApproachEnabled, &m_gapOpportunityCount,
                            [&](std::size_t a, std::size_t b)
                            {
                                const auto& x = requests[indices[a]];
                                const auto& y = requests[indices[b]];
                                if (signalEnabled(node) || x.grant.movement.from == y.grant.movement.from || x.grant.movement.to != y.grant.movement.to || x.priority.priority != ApproachPriority::Normal || y.priority.priority != ApproachPriority::Normal || approachSign(node, x.grant.movement.from) != JunctionSign::None || approachSign(node, y.grant.movement.from) != JunctionSign::None)
                                    return false;
                                // Near-line, same-direction merges use waiting order
                                // instead of permanently favoring one geometric arm.
                                return m_calibration.zipperMerges && TrafficFlowPolicy::equalMerge(x.priority.headingX, x.priority.headingY, y.priority.headingX, y.priority.headingY, x.priority.eta, y.priority.eta);
                            });
                    for (const auto i: order)
                        ordered.push_back(requests[indices[i]]);
                }
                requests.swap(ordered);
            }
            else
            {
                std::sort(requests.begin(), requests.end(), [](const auto& a, const auto& b) { return std::tie(a.grant.vehicle, a.distance) < std::tie(b.grant.vehicle, b.distance); });
            }
            // Keep stable grants, except a safely revocable lower-priority
            // speculative grant when a conflicting higher-priority request is
            // ordered first. The protected occupancy pass above never revokes.
            for (std::size_t i = 0; i < requests.size(); ++i)
            {
                const auto& r = requests[i];
                if (!hasGrant(m_reservations, r.node, r.grant.movement, r.grant.vehicle) || !compatible(r))
                    continue;
                const bool zipperBlocked = r.mayRevoke && r.priority.zipperLastServed && r.priority.priority == ApproachPriority::Normal && approachSign(r.node, r.grant.movement.from) == JunctionSign::None && std::any_of(requests.begin(), requests.begin() + i, [&](const auto& other) { return other.node == r.node && other.priority.priority == ApproachPriority::Normal && !other.priority.zipperLastServed && other.grant.movement.from != r.grant.movement.from && other.grant.movement.to == r.grant.movement.to && approachSign(r.node, other.grant.movement.from) == JunctionSign::None && TrafficFlowPolicy::equalMerge(r.priority.headingX, r.priority.headingY, other.priority.headingX, other.priority.headingY, r.priority.eta, other.priority.eta); });
                if (zipperBlocked)
                    continue;
                if (JunctionFlowModel::retainSpeculativeGrant(requests, i, [&](const auto& a, const auto& b) { return admissionConflict(a.node, a.grant.movement, b.grant.movement); }))
                    protect(r.node, r.grant.movement, r.grant.vehicle);
            }
            // Earlier denied requests block later conflicting requests. Respect
            // the precedence order without bypassing any protected occupancy.
            std::vector<Request> waiting;
            for (const auto& r: requests)
            {
                if (hasGrant(result, r.node, r.grant.movement, r.grant.vehicle))
                    continue;
                const bool precedenceWaiting = std::any_of(waiting.begin(), waiting.end(), [&](const Request& w) { return w.node == r.node && admissionConflict(r.node, w.grant.movement, r.grant.movement) && (!m_rightOfWayEnabled || w.priority.priority >= r.priority.priority); });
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
            for (const auto& r: requests)
                if (hasGrant(result, r.node, r.grant.movement, r.grant.vehicle))
                    m_diagnostics[r.grant.vehicle].junction = JunctionDecision::Granted;
            return result;
        }

        Leader findLeader(const Vehicle& v, const LaneNetwork& network, const Occupancy& occupancy) const
        {
            Leader leader;
            const auto& route = v.trip.route;
            std::size_t index = v.laneIndex;
            auto part         = v.part;
            float local = v.distance, traversed = 0.0f;
            const auto consider = [&](float gap, float speed, float minClearance)
            {
                if (gap < leader.gap)
                {
                    leader.gap   = gap;
                    leader.speed = speed;
                }
                leader.travelLimit = std::min(leader.travelLimit, std::max(0.0f, gap - minClearance));
            };
            if (v.laneChange)
            {
                const auto& targetId    = v.laneChange->targetTrip.route.lanes.front();
                const float localTarget = v.laneChange->targetDistance(v.distance);
                const float scale       = std::max(1.0f, v.laneChange->stationMap.maxScale);
                if (const auto* ahead = firstAhead(occupancy, laneKey(targetId), localTarget, v.id))
                    consider((ahead->distance - localTarget - (v.length * scale + ahead->length) * .5f) / scale, ahead->speed / scale, std::max(v.driver.minimumGap, ahead->driver.minimumGap) / scale);
            }
            while (index < route.lanes.size() && traversed < LookAhead)
            {
                const bool onLane    = part == VehiclePathPart::Lane;
                const bool finalLane = onLane && index + 1 == route.lanes.size();
                float end            = 0.0f;
                PathKey path{};
                const Lane* lane = nullptr;
                if (onLane)
                {
                    lane = network.getLane(route.lanes[index]);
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
                    consider(traversed + ahead->distance - local - (v.length * (v.laneChange ? std::max(1.0f, 1.0f / v.laneChange->stationMap.minScale) : 1.0f) + ahead->length) * .5f, ahead->speed, std::max(v.driver.minimumGap, ahead->driver.minimumGap));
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
                    // A route-aware grant can cover the next controlled node
                    // across a free transition or a connection being traversed.
                    if (!isFreeContinuation(link->nodeId) && !hasGrant(m_reservations, link->nodeId, link->id, v.id))
                    {
                        const float gap          = traversed - v.length * 0.5f;
                        const float stopDistance = std::max(0.0f, gap - StopLineMargin);
                        leader.travelLimit       = std::min(leader.travelLimit, stopDistance);
                        const bool mustStop      = !signalEnabled(link->nodeId) && approachSign(link->nodeId, lane->id) == JunctionSign::Stop && [&]
                        {
                            const auto it = m_stopProgress.find(v.id);
                            return it == m_stopProgress.end() || it->second.movement != link->id || !it->second.progress.satisfied;
                        }();
                        if (mustStop)
                            consider(gap, 0.0f, StopLineMargin);
                        else
                        {
                            // No fictitious stationary leader for an ordinary
                            // yield or an intersection outside request range.
                            const float brake = std::max(0.1f, v.driver.comfortableBraking);
                            float cap         = TrafficFlowPolicy::approachCap(stopDistance, brake);
                            if (m_predictiveApproachEnabled && !v.laneChange)
                            {
                                float clear = conflictingClearanceTime(link->nodeId, link->id, v.id);
                                if (signalEnabled(link->nodeId))
                                {
                                    const auto state = signalState(link->nodeId, *lane, link->id);
                                    if (state.aspect != JunctionSignal::Green && std::isfinite(state.untilGreen))
                                        clear = std::isfinite(clear) ? std::max(clear, state.untilGreen) : state.untilGreen;
                                }
                                if (std::isfinite(clear))
                                {
                                    const auto input  = routeApproachInput(v, traversed, network);
                                    const float paced = JunctionApproachModel::pacedSpeed(input, clear, m_approachParameters);
                                    if (std::isfinite(paced) && paced > 0.0f)
                                        cap = std::min(cap, paced);
                                }
                            }
                            if (cap < v.desiredSpeed)
                                leader.approachSpeedLimit = std::min(leader.approachSpeedLimit, cap);
                        }
                        break;
                    }
                    part = VehiclePathPart::Connection;
                }
                else
                {
                    part = VehiclePathPart::Lane;
                    ++index;
                }
                local = 0.0f;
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
                    v.distance  = v.laneChange->targetDistance(v.distance);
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
                if (v.part == VehiclePathPart::Lane)
                {
                    const auto* link = network.getConnection(route.connections[v.laneIndex]);
                    if (!link)
                        return Result::Invalid;
                    if (!isFreeContinuation(link->nodeId) && !hasGrant(m_reservations, link->nodeId, link->id, v.id))
                    {
                        v.distance = std::max(v.distance, std::max(0.0f, limit - v.length * 0.5f - StopLineMargin));
                        v.speed    = 0.0f;
                        return Result::Moving;
                    }
                }
                if (v.part == VehiclePathPart::Lane)
                {
                    const auto* link = network.getConnection(route.connections[v.laneIndex]);
                    if (link && !signalEnabled(link->nodeId) && approachPriority(link->nodeId, link->id.from) == ApproachPriority::Normal && approachSign(link->nodeId, link->id.from) == JunctionSign::None)
                        m_lastMergeFrom.insert_or_assign(std::tuple{link->nodeId, link->id.to.segmentId, link->id.to.direction, link->id.to.index}, link->id.from);
                }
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
            auto occupancy = makeOccupancy(network);
            startLaneChanges(dt, network, occupancy);
            for (auto& [node, controller]: m_signals)
            {
                (void) node;
                if (pedestrianHeld(node))
                    continue;
                double advance = dt;
                if (controller.transitionRed > 0)
                {
                    const float used = std::min(controller.transitionRed, dt);
                    controller.transitionRed -= used;
                    advance -= used;
                }
                if (controller.program)
                {
                    if (controller.programValid)
                    {
                        const double cycle = MovementSignalModel::cycleLength(controller.effectiveProgram ? *controller.effectiveProgram : *controller.program);
                        controller.elapsed += advance;
                        if (controller.elapsed >= cycle)
                        {
                            controller.elapsed -= cycle;
                            controller.effectiveProgram.reset();
                            if (m_calibration.adaptiveSignals)
                            {
                                auto effective = *controller.program;
                                std::vector<float> pressure(effective.phases.size());
                                for (const auto& v: m_vehicles)
                                {
                                    if (v.laneChange)
                                        continue;
                                    walkUpcoming(v, network, 60.0f,
                                                 [&](std::size_t, const Lane&, const LaneConnection& link, const Lane&, float)
                                                 {
                                                     if (link.nodeId == node)
                                                     {
                                                         for (std::size_t k = 0; k < effective.phases.size(); ++k)
                                                             if (MovementSignalModel::contains(effective.phases[k], link.id))
                                                                 pressure[k] += v.speed < 2.0f ? 2.0f : 1.0f;
                                                         return false;
                                                     }
                                                     return isFreeContinuation(link.nodeId) || hasGrant(m_reservations, link.nodeId, link.id, v.id);
                                                 });
                                }
                                const float largest = *std::max_element(pressure.begin(), pressure.end());
                                for (std::size_t k = 0; k < effective.phases.size(); ++k)
                                    effective.phases[k].green = CityFlowPolicy::adaptiveGreen(effective.phases[k].green, pressure[k], largest);
                                controller.effectiveProgram = std::move(effective);
                            }
                        }
                    }
                }
                else
                    controller.elapsed = std::fmod(controller.elapsed + advance, JunctionTrafficRules::cycleLength(controller.plan));
            }
            m_reservations = reserveJunctions(network, occupancy, dt);
            updateClearanceForecasts(network);
            m_junctionPacedCount = 0;
            for (const auto& [node, grants]: m_reservations)
            {
                if (!isFreeContinuation(node))
                    m_maxConcurrentJunctionGrants = std::max(m_maxConcurrentJunctionGrants, grants.size());
            }
            std::vector<Motion> motions;
            motions.reserve(m_vehicles.size());
            // Read only the old state until all decisions have been calculated.
            for (const auto& v: m_vehicles)
            {
                const auto leader = findLeader(v, network, occupancy);
                float target      = targetDrivingSpeed(v, network, [this](NodeId node) { return isFreeContinuation(node); });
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
                const float lateralRemaining = v.laneChange ? std::max(0.0f, v.laneChange->startDistance + v.laneChange->length - v.distance) : Infinity;
                const auto integrated        = integrateVehicle(dt, v.speed, target, leader.gap, leader.speed, v.driver, leader.travelLimit, lateralRemaining);
                const float nextSpeed = integrated.speed, travel = integrated.distance;
                const bool hardLimited    = integrated.hardLimited;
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
                              {
                                  if constexpr (std::is_invocable_v<Arrival&, const Vehicle&>)
                                      arrival(static_cast<const Vehicle&>(v));
                                  else if constexpr (std::is_invocable_v<Arrival&, TrafficEndpointId, VehicleType>)
                                      arrival(v.receiver, v.type);
                                  else
                                      arrival(v.receiver);
                              }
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
        TrafficCalibration m_calibration{};
        DrivingPolicy m_drivingPolicy{};
        RoundaboutRegistry m_roundabouts;
        std::map<NodeId, PedestrianCrossing> m_crossings;
        std::map<NodeId, PedestrianGate> m_citizenGates;
        std::map<std::tuple<NodeId, SegmentId, LaneDirection, unsigned>, LaneId> m_lastMergeFrom;
        std::uint64_t m_strategicLaneChanges = 0, m_congestionReroutes = 0;
        std::size_t m_rerouteCursor = 0;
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
            std::optional<MovementSignalProgram> program;
            std::optional<MovementSignalProgram> effectiveProgram;
            bool programValid   = false;
            float transitionRed = 0.0f;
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
        RoadContinuationModel m_roadContinuations;
        std::size_t m_maxConcurrentJunctionGrants = 0;
        Reservations m_reservations;
        std::vector<Vehicle> m_vehicles;
        VehicleId m_nextId        = 1;
        std::uint64_t m_cancelled = 0;
    };
}
