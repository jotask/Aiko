#pragma once
#include "scenario_world.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <system_error>
#include <tuple>

namespace ts
{
    // Versioned scenario definitions, not live vehicle save states. IDs are
    // remapped on import; route graphs and reservation caches are rebuilt.
    class ScenarioPersistence
    {
    public:
        static bool save(const std::filesystem::path& file, const RoadNetwork& roads, const TrafficManager& traffic, const LaneNetwork& lanes, const TrafficDemandSystem& demand, const VehicleSystem& vehicles, const LaneConnectionSettings& c, std::string& error)
        {
            if (file.empty())
            {
                error = "Empty scenario path";
                return false;
            }
            for (const auto& r: demand.receivers())
                if (!lanes.getLane(r.endpoint.lane))
                {
                    error = "Remove or relocate invalid receivers before saving";
                    return false;
                }
            for (const auto& s: demand.spawners())
            {
                if (!lanes.getLane(s.endpoint.lane))
                {
                    error = "Remove or relocate invalid spawners before saving";
                    return false;
                }
                if (s.destination && std::none_of(demand.receivers().begin(), demand.receivers().end(), [&](const auto& r) { return r.endpoint.id == s.destination; }))
                {
                    error = "Spawner destination is missing; reassign before saving";
                    return false;
                }
            }
            for (const auto& link: lanes.connections())
                if (vehicles.movementSignalProgram(link.nodeId) && !vehicles.movementSignalProgramValid(link.nodeId))
                {
                    error = "Repair invalid movement signal programs before saving";
                    return false;
                }
            for(const auto& [id,b]:demand.city().buildings())
                if(!demand.city().validDefinition(b)||!demand.city().fits(b,lanes))
                {error="Relocate overlapping or disconnected buildings before saving";return false;}
            auto temp = file;
            temp += ".tmp";
            // Avoid truncating an existing file or another writer's temporary file.
            std::error_code ec;
            if (std::filesystem::exists(temp, ec) || ec)
            {
                error = "Temporary scenario file exists or is inaccessible";
                return false;
            }
            std::ofstream out(temp);
            if (!out)
            {
                error = "Cannot open temporary scenario file";
                return false;
            }
            out << std::setprecision(std::numeric_limits<double>::max_digits10);
            out << "AIKO_TRAFFIC_SCENARIO 7\nSETTINGS " << roads.junctionCornerRadius() << ' ' << c.allowStraight << ' ' << c.allowLeftTurns << ' ' << c.allowRightTurns << ' ' << c.allowUTurns << ' ' << c.validateJunctionContainment << ' ' << c.straightAngleThreshold << ' ' << c.uTurnAngleThreshold << ' ' << c.handleScale << ' ' << c.sampleSpacing << ' ' << c.minimumSamples << ' ' << c.maximumSamples << ' ' << vehicles.mobilEnabled() << ' ' << vehicles.predictiveApproachEnabled() << ' ' << vehicles.rightOfWayEnabled() << ' ' << vehicles.gapAcceptanceEnabled() << '\n';
            out << "NODES " << roads.nodes().size() << '\n';
            for (const auto& n: roads.nodes())
                out << n.id << ' ' << n.position.x << ' ' << n.position.y << '\n';
            out << "ROADS " << roads.segments().size() << '\n';
            for (const auto& s: roads.segments())
                out << s.id << ' ' << s.startId << ' ' << s.endId << ' ' << s.profile.forwardLaneCount << ' ' << s.profile.backwardLaneCount << ' ' << s.profile.laneWidth << ' ' << s.profile.shoulderWidth << ' ' << s.profile.speedLimitKmh << ' ' << static_cast<int>(s.curve.type) << ' ' << s.curve.startControlOffset.x << ' ' << s.curve.startControlOffset.y << ' ' << s.curve.endControlOffset.x << ' ' << s.curve.endControlOffset.y << '\n';
            const auto writeLane = [&](const LaneId& l) { out << l.segmentId << ' ' << static_cast<int>(l.direction) << ' ' << l.index << ' '; };
            out << "POLICIES " << traffic.junctions().size() << '\n';
            for (const auto& j: traffic.junctions())
            {
                out << j.nodeId << ' ' << j.automatic << ' ' << j.enabledOverrides.size() << ' ' << j.disabledOverrides.size() << '\n';
                for (const auto* defs: {&j.enabledOverrides, &j.disabledOverrides})
                    for (const auto& d: *defs)
                    {
                        writeLane(d.id.from);
                        writeLane(d.id.to);
                        out << '\n';
                    }
            }
            out << "RECEIVERS " << demand.receivers().size() << '\n';
            for (const auto& r: demand.receivers())
            {
                out << r.endpoint.id << ' ';
                writeLane(r.endpoint.lane);
                out << r.endpoint.fraction << ' ' << r.endpoint.enabled << '\n';
            }
            out << "SPAWNERS " << demand.spawners().size() << '\n';
            for (const auto& s: demand.spawners())
            {
                writeLane(s.endpoint.lane);
                out << s.endpoint.fraction << ' ' << s.endpoint.enabled << ' ' << s.interval << ' ' << s.speedKmh << ' ' << s.destination << ' ' << static_cast<int>(s.vehicleType) << ' ' << static_cast<int>(s.driverStyle) << '\n';
            }
            std::set<NodeId> signals;
            std::map<std::tuple<NodeId, SegmentId, LaneDirection>, const Lane*> approaches;
            for (const auto& link: lanes.connections())
            {
                if (const auto* lane = lanes.getLane(link.id.from))
                    approaches.try_emplace({link.nodeId, lane->id.segmentId, lane->id.direction}, lane);
                if (vehicles.signalEnabled(link.nodeId))
                    signals.insert(link.nodeId);
            }
            out << "SIGNALS " << signals.size() << '\n';
            for (auto node: signals)
            {
                const auto p = vehicles.signalPlan(node);
                out << node << ' ' << p.greenA << ' ' << p.greenB << ' ' << p.yellow << ' ' << p.allRed << '\n';
            }
            out << "APPROACHES " << approaches.size() << '\n';
            for (const auto& [key, lane]: approaches)
            {
                const auto node = std::get<0>(key);
                out << node << ' ';
                writeLane(lane->id);
                out << static_cast<int>(vehicles.approachSign(node, lane->id)) << ' ' << static_cast<int>(vehicles.approachPriority(node, lane->id)) << ' ' << vehicles.signalGroup(node, *lane) << '\n';
            }
            std::vector<NodeId> programs;
            for (auto node: signals)
                if (vehicles.movementSignalProgram(node))
                    programs.push_back(node);
            out << "MOVEMENT_SIGNALS " << programs.size() << '\n';
            for (auto node: programs)
            {
                const auto& program = *vehicles.movementSignalProgram(node);
                out << node << ' ' << program.phases.size() << '\n';
                for (const auto& phase: program.phases)
                {
                    out << phase.green << ' ' << phase.yellow << ' ' << phase.allRed << ' ' << phase.movements.size() << '\n';
                    for (const auto& id: phase.movements)
                    {
                        writeLane(id.from);
                        writeLane(id.to);
                        out << '\n';
                    }
                }
            }
            const auto& calibration = vehicles.calibration();
            out << "CITY_SETTINGS " << calibration.acceleration << ' ' << calibration.headway << ' ' << calibration.minimumGap << ' ' << calibration.braking << ' ' << calibration.priorityHorizon << ' ' << calibration.yieldGap << ' ' << calibration.mandatoryLanes << ' ' << calibration.zipperMerges << ' ' << calibration.adaptiveSignals << ' ' << demand.congestionRouting() << ' ' << demand.liveRerouting() << '\n';
            out << "CROSSINGS " << vehicles.pedestrianCrossings().size() << '\n';
            for (const auto& [node, crossing]: vehicles.pedestrianCrossings())
                out << node << ' ' << crossing.arrivalInterval << ' ' << crossing.walkingSeconds << '\n';
            const auto facilities = std::count_if(demand.receivers().begin(), demand.receivers().end(), [](const auto& r) { return r.facility.configured(); });
            out << "FACILITIES " << facilities << '\n';
            for (const auto& r: demand.receivers())
                if (r.facility.configured())
                    out << r.endpoint.id << ' ' << static_cast<int>(r.facility.kind) << ' ' << r.facility.capacity << ' ' << r.facility.dwellSeconds << ' ' << r.facility.emitDepartures << '\n';
            const auto freight = std::count_if(demand.spawners().begin(), demand.spawners().end(), [](const auto& s) { return s.freightOnly; });
            out << "FREIGHT_SPAWNERS " << freight << '\n';
            for (std::size_t i = 0; i < demand.spawners().size(); ++i)
                if (demand.spawners()[i].freightOnly)
                    out << i << '\n';
            out << "DEMAND_SEED " << demand.seed() << '\n';
            out << "SPAWNER_OFFSETS " << demand.spawners().size() << '\n';
            for (const auto& sp: demand.spawners())
                out << std::min(double(sp.interval), std::max(0.0, sp.initialElapsed)) << '\n';
            const auto& policy = vehicles.drivingPolicy();
            out << "DRIVING_POLICY " << static_cast<int>(policy.roundabout) << ' ' << policy.compliance << ' ' << policy.prepareExits << ' ' << policy.trucksOutside << ' ' << policy.keepRight << '\n';
            out << "ROUNDABOUTS " << vehicles.roundabouts().size() << '\n';
            for (const auto& [anchor, ring]: vehicles.roundabouts())
            {
                (void) ring;
                out << anchor << '\n';
            }
            out << "CITY_RESOURCES " << demand.city().resources().size() << '\n';
            for(const auto& name:demand.city().resources())out << std::quoted(name) << '\n';
            out << "CITY_BUILDINGS " << demand.city().buildings().size() << '\n';
            for(const auto& [id,b]:demand.city().buildings())
            {
                writeLane(b.access.lane);
                out << b.access.fraction << ' ' << static_cast<int>(b.kind) << ' ' << std::quoted(b.name) << ' ' << b.operational << ' '
                    << b.requireStaff << ' ' << b.width << ' ' << b.depth << ' ' << b.setback << ' ' << b.population << ' ' << b.jobs << ' '
                    << b.workSeconds << ' ' << b.commuteInterval << ' ' << b.truckCapacity << ' ' << b.resources.size() << '\n';
                out << b.carOwnership << ' ' << b.parkingCapacity << ' ' << b.visitorCapacity << ' ' << b.walkingDistance << ' ' << b.shoppingInterval << ' ' << b.shoppingSeconds << ' ' << b.daySeconds << ' ' << b.departureHour << ' ' << b.parkingWalkLimit << ' ' << b.preferPublicParking << '\n';
                for(const auto& stock:b.resources)
                    out << stock.resource << ' ' << stock.capacity << ' ' << stock.initial << ' ' << stock.target << ' ' << stock.offerFloor << ' '
                        << stock.producePerHour << ' ' << stock.consumePerHour << ' ' << stock.offer << ' ' << stock.demand << '\n';
            }
            out << "END\n";
            out.close();
            if (!out)
            {
                std::filesystem::remove(temp, ec);
                error = "Scenario write failed";
                return false;
            }
            std::filesystem::rename(temp, file, ec);
            if (ec)
            {
                std::error_code ignored;
                std::filesystem::remove(temp, ignored);
                error = "Scenario rename failed: " + ec.message();
                return false;
            }
            return true;
        }

        static bool load(const std::filesystem::path& file, ScenarioWorld& w, std::string& error)
        {
            std::ifstream in(file);
            const auto fail = [&](const char* reason)
            {
                error = reason;
                return false;
            };
            const auto finite = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
            std::string tag;
            int version        = 0;
            std::size_t n      = 0;
            const auto section = [&](const char* name, std::size_t maximum) { return bool(in >> tag >> n) && tag == name && n <= maximum; };
            if (!(in >> tag >> version) || tag != "AIKO_TRAFFIC_SCENARIO" || (version != 1 && version != 2 && version != 3 && version != 4 && version != 5 && version != 6 && version != 7))
                return fail("Unsupported or unreadable scenario");
            float radius = 0;
            bool mobil = false, predict = false, row = false, gap = false;
            auto& c = w.connectionSettings;
            if (!(in >> tag >> radius >> c.allowStraight >> c.allowLeftTurns >> c.allowRightTurns >> c.allowUTurns >> c.validateJunctionContainment >> c.straightAngleThreshold >> c.uTurnAngleThreshold >> c.handleScale >> c.sampleSpacing >> c.minimumSamples >> c.maximumSamples >> mobil >> predict >> row >> gap) || tag != "SETTINGS" || !finite(radius, 0, 50) || !finite(c.straightAngleThreshold, 0, 90) || !finite(c.uTurnAngleThreshold, 90, 180) || !finite(c.handleScale, 0.1f, 4) || !finite(c.sampleSpacing, 0.05f, 2) || c.minimumSamples < 2 || c.maximumSamples < c.minimumSamples || c.maximumSamples > 512)
                return fail("Invalid scenario settings");
            if (radius != w.roads.junctionCornerRadius() && !w.roads.setJunctionCornerRadius(radius))
                return fail("Corner radius rejected");
            std::map<NodeId, NodeId> nodes;
            std::map<SegmentId, SegmentId> segments;
            if (!section("NODES", 2000))
                return fail("Invalid node section");
            for (std::size_t i = 0; i < n; ++i)
            {
                NodeId old;
                float x, y;
                if (!(in >> old >> x >> y) || !old || nodes.contains(old) || !finite(x, -100000, 100000) || !finite(y, -100000, 100000))
                    return fail("Invalid node");
                const auto id = w.roads.addNode({x, y});
                if (id == InvalidNodeId)
                    return fail("Node rejected");
                nodes.emplace(old, id);
            }
            if (!section("ROADS", 4000))
                return fail("Invalid road section");
            for (std::size_t i = 0; i < n; ++i)
            {
                SegmentId old;
                NodeId a, b;
                RoadProfile p{};
                RoadCurve curve{};
                int type;
                if (!(in >> old >> a >> b >> p.forwardLaneCount >> p.backwardLaneCount >> p.laneWidth >> p.shoulderWidth >> p.speedLimitKmh >> type >> curve.startControlOffset.x >> curve.startControlOffset.y >> curve.endControlOffset.x >> curve.endControlOffset.y) || !old || segments.contains(old) || !nodes.contains(a) || !nodes.contains(b) || a == b || p.forwardLaneCount > 8 || p.backwardLaneCount > 8 || !p.isValid() || !finite(p.laneWidth, 0.5f, 20) || !finite(p.shoulderWidth, 0, 10) || type < 0 || type > 1 || !finite(curve.startControlOffset.x, -100000, 100000) || !finite(curve.startControlOffset.y, -100000, 100000) || !finite(curve.endControlOffset.x, -100000, 100000) || !finite(curve.endControlOffset.y, -100000, 100000))
                    return fail("Invalid road record");
                curve.type    = static_cast<RoadCurveType>(type);
                const auto id = w.roads.addSegment(nodes.at(a), nodes.at(b), p, curve);
                if (id == InvalidSegmentId)
                    return fail("Road geometry rejected");
                segments.emplace(old, id);
            }
            const auto readLane = [&](LaneId& lane)
            {
                SegmentId old;
                int dir;
                std::uint32_t index;
                if (!(in >> old >> dir >> index) || !segments.contains(old) || dir < 0 || dir > 1)
                    return false;
                lane          = {segments.at(old), static_cast<LaneDirection>(dir), index};
                const auto* s = w.roads.getSegment(lane.segmentId);
                return s && index < (dir == 0 ? s->profile.forwardLaneCount : s->profile.backwardLaneCount);
            };
            const auto atNode = [&](const LaneId& l, NodeId node, bool incoming)
            {
                const auto* s = w.roads.getSegment(l.segmentId);
                if (!s)
                    return false;
                const bool backward = l.direction == LaneDirection::Backward;
                return node == (incoming ? (backward ? s->startId : s->endId) : (backward ? s->endId : s->startId));
            };
            std::vector<JunctionConnections> policies;
            std::set<NodeId> seen;
            if (!section("POLICIES", 2000))
                return fail("Invalid policy section");
            for (std::size_t i = 0; i < n; ++i)
            {
                NodeId node;
                JunctionConnections j{};
                std::size_t a, b;
                if (!(in >> node >> j.automatic >> a >> b) || !nodes.contains(node) || !seen.insert(node).second || a > 4096 || b > 4096)
                    return fail("Invalid junction policy");
                j.nodeId = nodes.at(node);
                for (std::size_t k = 0; k < a + b; ++k)
                {
                    LaneConnectionId id{};
                    if (!readLane(id.from) || !readLane(id.to) || !atNode(id.from, j.nodeId, true) || !atNode(id.to, j.nodeId, false) || id.from == id.to)
                        return fail("Invalid connection override");
                    auto& defs = k < a ? j.enabledOverrides : j.disabledOverrides;
                    if (std::any_of(defs.begin(), defs.end(), [&](const auto& d) { return d.id == id; }))
                        return fail("Duplicate connection override");
                    if (k >= a && std::any_of(j.enabledOverrides.begin(), j.enabledOverrides.end(), [&](const auto& d) { return d.id == id; }))
                        return fail("Contradictory connection override");
                    defs.push_back({id});
                }
                policies.push_back(std::move(j));
            }
            w.traffic.restoreScenarioPolicies(std::move(policies));
            w.rebuild();
            std::map<TrafficEndpointId, TrafficEndpointId> receivers;
            if (!section("RECEIVERS", 10000))
                return fail("Invalid receiver section");
            for (std::size_t i = 0; i < n; ++i)
            {
                TrafficEndpointId old;
                LaneId lane;
                float fraction;
                bool enabled;
                if (!(in >> old) || !old || receivers.contains(old) || !readLane(lane) || !w.lanes.getLane(lane) || !(in >> fraction >> enabled) || !finite(fraction, 0, 1))
                    return fail("Invalid receiver");
                w.demand.addReceiver(lane, fraction);
                auto& r            = w.demand.receivers().back();
                r.endpoint.enabled = enabled;
                receivers.emplace(old, r.endpoint.id);
            }
            if (!section("SPAWNERS", 10000))
                return fail("Invalid spawner section");
            for (std::size_t i = 0; i < n; ++i)
            {
                LaneId lane;
                float fraction, interval, speed;
                bool enabled;
                TrafficEndpointId dest;
                int type, style;
                if (!readLane(lane) || !w.lanes.getLane(lane) || !(in >> fraction >> enabled >> interval >> speed >> dest >> type >> style) || !finite(fraction, 0, 1) || !finite(interval, 0.1f, 3600) || !finite(speed, 5, 130) || (dest != 0 && !receivers.contains(dest)) || type < 0 || type > 2 || style < 0 || style > 2)
                    return fail("Invalid spawner");
                w.demand.addSpawner(lane, fraction);
                auto& s            = w.demand.spawners().back();
                s.endpoint.enabled = enabled;
                s.interval         = interval;
                s.speedKmh         = speed;
                s.destination      = dest ? receivers.at(dest) : 0;
                s.vehicleType      = static_cast<VehicleType>(type);
                s.driverStyle      = static_cast<DriverStyle>(style);
            }
            seen.clear();
            if (!section("SIGNALS", 2000))
                return fail("Invalid signal section");
            for (std::size_t i = 0; i < n; ++i)
            {
                NodeId old;
                JunctionSignalPlan p{};
                if (!(in >> old >> p.greenA >> p.greenB >> p.yellow >> p.allRed) || !nodes.contains(old) || !seen.insert(old).second || !JunctionTrafficRules::valid(p))
                    return fail("Invalid signal");
                const auto node = nodes.at(old);
                if (std::none_of(w.lanes.connections().begin(), w.lanes.connections().end(), [&](const auto& link) { return link.nodeId == node; }))
                    return fail("Signal has no junction");
                w.vehicles.setSignalEnabled(node, true);
                w.vehicles.setSignalPlan(node, p);
            }
            if (!section("APPROACHES", 32000))
                return fail("Invalid approach section");
            std::set<std::tuple<NodeId, SegmentId, LaneDirection>> seenApproaches;
            for (std::size_t i = 0; i < n; ++i)
            {
                NodeId old;
                LaneId lane;
                int sign, priority, group;
                if (!(in >> old) || !nodes.contains(old) || !readLane(lane) || !w.lanes.getLane(lane) || !(in >> sign >> priority >> group) || sign < 0 || sign > 2 || priority < 0 || priority > 2 || group < 0 || group > 1)
                    return fail("Invalid approach control");
                const auto node = nodes.at(old);
                if (!atNode(lane, node, true) || !seenApproaches.insert({node, lane.segmentId, lane.direction}).second)
                    return fail("Duplicate or invalid approach");
                w.vehicles.setApproachSign(node, lane, static_cast<JunctionSign>(sign));
                w.vehicles.setApproachPriority(node, lane, static_cast<ApproachPriority>(priority));
                w.vehicles.setSignalGroup(node, lane, group);
            }
            if (version >= 2)
            {
                if (!section("MOVEMENT_SIGNALS", 2000))
                    return fail("Invalid movement signals section");
                std::set<NodeId> seenPrograms;
                for (std::size_t i = 0; i < n; ++i)
                {
                    NodeId old;
                    std::size_t phases;
                    if (!(in >> old >> phases) || !nodes.contains(old) || !seenPrograms.insert(old).second || phases == 0 || phases > MovementSignalModel::MaxPhases)
                        return fail("Invalid movement program");
                    const auto node = nodes.at(old);
                    if (!w.vehicles.signalEnabled(node))
                        return fail("Movement program has no signal controller");
                    MovementSignalProgram program;
                    for (std::size_t k = 0; k < phases; ++k)
                    {
                        MovementSignalPhase phase;
                        std::size_t count;
                        if (!(in >> phase.green >> phase.yellow >> phase.allRed >> count) || !MovementSignalModel::validTiming(phase) || count == 0 || count > MovementSignalModel::MaxMovements)
                            return fail("Invalid movement phase");
                        for (std::size_t j = 0; j < count; ++j)
                        {
                            LaneConnectionId id{};
                            if (!readLane(id.from) || !readLane(id.to))
                                return fail("Invalid phase lane ID");
                            phase.movements.push_back(id);
                        }
                        program.phases.push_back(std::move(phase));
                    }
                    if (!w.vehicles.setMovementSignalProgram(node, program, w.lanes))
                        return fail("Movement program conflicts or has missing movements");
                }
            }
            if (version >= 3)
            {
                TrafficCalibration p{};
                bool cost = false, live = false;
                if (!(in >> tag >> p.acceleration >> p.headway >> p.minimumGap >> p.braking >> p.priorityHorizon >> p.yieldGap >> p.mandatoryLanes >> p.zipperMerges >> p.adaptiveSignals >> cost >> live) || tag != "CITY_SETTINGS" || !w.vehicles.setCalibration(p))
                    return fail("Invalid city settings");
                w.demand.setCongestionRouting(cost);
                w.demand.setLiveRerouting(live);
                std::set<NodeId> crossingNodes;
                if (!section("CROSSINGS", 2000))
                    return fail("Invalid crossing section");
                for (std::size_t i = 0; i < n; ++i)
                {
                    NodeId old;
                    float interval, duration;
                    if (!(in >> old >> interval >> duration) || !nodes.contains(old) || !crossingNodes.insert(old).second || !w.vehicles.setPedestrianCrossing(nodes.at(old), true, w.lanes, interval, duration))
                        return fail("Invalid pedestrian crossing");
                }
                std::set<TrafficEndpointId> facilityIds;
                if (!section("FACILITIES", 10000))
                    return fail("Invalid facility section");
                for (std::size_t i = 0; i < n; ++i)
                {
                    TrafficEndpointId old;
                    int kind;
                    unsigned capacity;
                    float dwell;
                    bool departures;
                    if (!(in >> old >> kind >> capacity >> dwell >> departures) || !receivers.contains(old) || !facilityIds.insert(old).second || kind < 1 || kind > 4 || !CityFacility::valid(static_cast<FacilityKind>(kind), capacity, dwell))
                        return fail("Invalid city facility");
                    auto it = std::find_if(w.demand.receivers().begin(), w.demand.receivers().end(), [&](const auto& r) { return r.endpoint.id == receivers.at(old); });
                    if (it == w.demand.receivers().end())
                        return fail("Missing facility receiver");
                    it->facility.kind           = static_cast<FacilityKind>(kind);
                    it->facility.capacity       = capacity;
                    it->facility.dwellSeconds   = dwell;
                    it->facility.emitDepartures = departures;
                }
                std::set<std::size_t> freightIndices;
                if (!section("FREIGHT_SPAWNERS", 10000))
                    return fail("Invalid freight section");
                for (std::size_t i = 0; i < n; ++i)
                {
                    std::size_t index;
                    if (!(in >> index) || index >= w.demand.spawners().size() || !freightIndices.insert(index).second || w.demand.spawners()[index].vehicleType == VehicleType::Car)
                        return fail("Invalid freight spawner");
                    w.demand.spawners()[index].freightOnly = true;
                }
            }
            if (version >= 4)
            {
                std::uint64_t seed;
                if (!(in >> tag >> seed) || tag != "DEMAND_SEED")
                    return fail("Invalid demand seed");
                w.demand.setSeed(seed);
                if (!section("SPAWNER_OFFSETS", 10000) || n != w.demand.spawners().size())
                    return fail("Invalid spawner offset section");
                for (auto& sp: w.demand.spawners())
                {
                    double offset;
                    if (!(in >> offset) || !std::isfinite(offset) || offset < 0 || offset > sp.interval)
                        return fail("Invalid spawner offset");
                    sp.initialElapsed = sp.elapsed = offset;
                }
            }
            if (version >= 5)
            {
                DrivingPolicy policy{};
                int mode = 0;
                if (!(in >> tag >> mode >> policy.compliance >> policy.prepareExits >> policy.trucksOutside >> policy.keepRight) || tag != "DRIVING_POLICY" || mode < 0 || mode > 2)
                    return fail("Invalid driving policy");
                policy.roundabout = static_cast<RoundaboutLanePolicy>(mode);
                if (!w.vehicles.setDrivingPolicy(policy))
                    return fail("Invalid driving policy values");
                if (!section("ROUNDABOUTS", 2000))
                    return fail("Invalid roundabouts section");
                std::set<NodeId> registered;
                for (std::size_t i = 0; i < n; ++i)
                {
                    NodeId anchor;
                    if (!(in >> anchor) || !nodes.contains(anchor) || !registered.insert(anchor).second || !w.vehicles.registerRoundabout(nodes.at(anchor), w.lanes))
                        return fail("Invalid registered roundabout");
                }
            }
            if(version>=6)
            {
                if(!section("CITY_RESOURCES",CitySystem::MaxResources)||n==0)return fail("Invalid city resource section");
                std::vector<std::string> names;
                for(std::size_t i=0;i<n;++i){std::string name;if(!(in>>std::quoted(name)))return fail("Invalid resource name");names.push_back(std::move(name));}
                if(!w.demand.city().setResourceDefinitions(std::move(names)))return fail("Duplicate or invalid resource definitions");
                if(!section("CITY_BUILDINGS",CitySystem::MaxBuildings))return fail("Invalid city building section");
                for(std::size_t i=0;i<n;++i)
                {
                    Building b;int kind;std::size_t slots;
                    if(!readLane(b.access.lane)||!(in>>b.access.fraction>>kind>>std::quoted(b.name)>>b.operational>>b.requireStaff>>b.width>>b.depth>>b.setback>>b.population>>b.jobs>>b.workSeconds>>b.commuteInterval>>b.truckCapacity>>slots)||kind<0||kind>6||slots>w.demand.city().resources().size())return fail("Invalid building definition");
                    b.kind=static_cast<BuildingKind>(kind);
                    if(version>=7&&!(in>>b.carOwnership>>b.parkingCapacity>>b.visitorCapacity>>b.walkingDistance>>b.shoppingInterval>>b.shoppingSeconds>>b.daySeconds>>b.departureHour>>b.parkingWalkLimit>>b.preferPublicParking))return fail("Invalid multimodal building settings");
                    for(std::size_t j=0;j<slots;++j)
                    {
                        ResourceStock stock;
                        if(!(in>>stock.resource>>stock.capacity>>stock.initial>>stock.target>>stock.offerFloor>>stock.producePerHour>>stock.consumePerHour>>stock.offer>>stock.demand))return fail("Invalid stock definition");
                        b.resources.push_back(stock);
                    }
                    if(!w.demand.addBuilding(std::move(b),w.lanes))return fail("Invalid or overlapping building");
                }
            }
            if (!(in >> tag) || tag != "END" || (in >> tag))
                return fail("Invalid scenario terminator");
            w.vehicles.setMobilEnabled(mobil);
            w.vehicles.setPredictiveApproachEnabled(predict);
            w.vehicles.setRightOfWayEnabled(row);
            w.vehicles.setGapAcceptanceEnabled(gap);
            w.restartTraffic();
            return true;
        }
    };
}
