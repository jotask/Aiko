#include "simulation_cli.h"

#include "scenario/scenario_persistence.h"
#include "simulation/simulation_world.h"
#include "simulation/policy_experiment.h"
#include "vehicle/vehicle_dynamics.h"
#include "demand/journey_ledger.h"
#include <charconv>
#include <cmath>
#include <iostream>
#include <limits>
#include <iterator>
#include <string>
#include <vector>
#include <string_view>
#include <type_traits>

namespace
{
    template<class T> bool parse(std::string_view s,T& value)
    {
        auto [p,ec]=std::from_chars(s.data(),s.data()+s.size(),value);
        return ec==std::errc{} && p==s.data()+s.size();
    }
    using namespace ts;
    bool invariant(const SimulationWorld& w)
    {
        const auto& c=w.demand.journeys().counts();
        if(!c.balanced()||!w.demand.city().balanced()||c.active!=w.vehicles.vehicles().size()||c.arrived!=w.demand.totalArrived())return false;
        for(const auto& v:w.vehicles.vehicles())
        {
            if(!std::isfinite(v.speed)||v.speed<0||!std::isfinite(v.distance)||!VehicleSystem::pose(v,w.lanes))return false;
            if(v.laneIndex>=v.trip.route.lanes.size())return false;
            if(v.part==VehiclePathPart::Connection)
            {
                const auto* link=w.lanes.getConnection(v.trip.route.connections[v.laneIndex]);
                if(!link||w.vehicles.citizenCrossingActive(link->nodeId))return false;
            }
        }
        // Same-path longitudinal footprint overlap check. This is not a full
        // swept-body collision detector (lateral and crossing conflicts need
        // their own geometry-aware regression suite).
        const auto& vs=w.vehicles.vehicles();
        for(std::size_t i=0;i<vs.size();++i)for(std::size_t j=i+1;j<vs.size();++j)
        {
            const auto& a=vs[i];const auto& b=vs[j];
            if(a.laneChange||b.laneChange||a.part!=b.part)continue;
            bool same=a.part==VehiclePathPart::Lane?a.trip.route.lanes[a.laneIndex]==b.trip.route.lanes[b.laneIndex]:a.trip.route.connections[a.laneIndex]==b.trip.route.connections[b.laneIndex];
            if(same && std::abs(a.distance-b.distance)+.02f<(a.length+b.length)*.5f)return false;
        }
        return true;
    }
    bool run(SimulationWorld& w,std::uint64_t ticks,bool check)
    {
        for(std::uint64_t i=0;i<ticks;++i)
        {
            w.step();
            if(check && !invariant(w)){std::cerr<<"Invariant failed at tick "<<w.ticks<<'\n';return false;}
        }
        return true;
    }
    bool sameRequests(const JourneyLedger& a,const JourneyLedger& b,bool outcomes)
    {
        std::vector<const JourneyRecord*> x,y;
        for(const auto& [id,r]:a.records())if(r.request.origin==JourneyOrigin::Spawner)x.push_back(&r);
        for(const auto& [id,r]:b.records())if(r.request.origin==JourneyOrigin::Spawner)y.push_back(&r);
        if(x.size()!=y.size())return false;
        for(std::size_t i=0;i<x.size();++i)
        {
            const auto& p=*x[i];const auto& q=*y[i];
            if(p.request.source!=q.request.source||p.request.destination!=q.request.destination||p.request.type!=q.request.type||p.request.style!=q.request.style||p.request.desiredSpeed!=q.request.desiredSpeed||p.request.streamSequence!=q.request.streamSequence||p.request.requestedAt!=q.request.requestedAt)return false;
            if(outcomes && (p.state!=q.state||p.reason!=q.reason||p.vehicle!=q.vehicle||p.admittedAt!=q.admittedAt||p.finishedAt!=q.finishedAt))return false;
        }
        return true;
    }
    bool selfTest()
    {
        const auto expect=[](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';return ok;};
        bool pass=true;
        JourneyLedger ledger;
        const auto a=ledger.create({1,2});const auto b=ledger.create({1,2});
        ledger.block(a,JourneyBlock::EntryFull);
        pass &= expect(ledger.counts().pending==2 && ledger.admit(a,10,2,100),"queued request admission");
        pass &= expect(ledger.arrive(10,8) && ledger.counts().meanQueue()==2 && ledger.counts().meanTravel()==6,"arrival and journey timing");
        ledger.cancel(b,9,JourneyBlock::Removed);ledger.compact();
        pass &= expect(ledger.counts().balanced() && ledger.queues().empty(),"journey conservation and cancellation");
        const auto c=ledger.create({1,2});ledger.admit(c,20,10,50);
        ledger.reconcile(std::vector<Vehicle>{},11);
        pass &= expect(ledger.get(c)->state==JourneyState::Cancelled && ledger.counts().balanced(),"removed vehicle reconciliation");
        const auto motion=integrateVehicle(.05f,10,20,100,10,DriverParameters{},.1f);
        pass &= expect(motion.hardLimited && motion.distance<=.1f && motion.speed<=2.001f,"hard movement constraint");
        pass &= expect(journeyDraw(42,1,7)==journeyDraw(42,1,7)&&journeyDraw(42,1,7)!=journeyDraw(43,1,7),"deterministic keyed demand draw");
        const JunctionSignalPlan signals{};
        pass &= expect(JunctionTrafficRules::signal(signals,0,0).aspect==JunctionSignal::Green &&
            JunctionTrafficRules::signal(signals,0,1).aspect==JunctionSignal::Red &&
            !JunctionTrafficRules::mayStartGreen(JunctionTrafficRules::signal(signals,0,1),0),"red signal denies new entry");
        JunctionStopProgress stop{};
        stop=JunctionTrafficRules::updateStop(stop,0,0,1,.5f);
        pass &= expect(!stop.satisfied && JunctionTrafficRules::updateStop(stop,0,0,1,.5f).satisfied,"mandatory stop dwell");
        PedestrianCrossing crossing;crossing.request();crossing.tick(.05f,true);
        pass &= expect(!crossing.walking && crossing.waiting==1,"pedestrians wait for occupied junction");
        crossing.tick(.05f,false);pass &= expect(crossing.walking==1,"pedestrian phase after clearance");
        std::string error;SimulationWorld first,second,congested;
        if(!buildScenario(ScenarioPreset::IDM,first,error)||!buildScenario(ScenarioPreset::IDM,second,error)||!buildScenario(ScenarioPreset::IDM,congested,error))
        {std::cerr<<error<<'\n';return false;}
        for(auto* w:{&first,&second,&congested})
        {
            // Two valid destinations on the same road, independent of admission.
            const auto dest=w->demand.receivers().front().endpoint;
            w->demand.addReceiver(dest.lane,dest.fraction*.8f);
            for(auto& sp:w->demand.spawners())sp.destination=0;
            w->restartTraffic();
        }
        pass &= expect(run(first,2400,true)&&run(second,2400,true),"IDM network invariants");
        pass &= expect(first.demand.totalArrived()>0 && sameRequests(first.demand.journeys(),second.demand.journeys(),true),"deterministic complete runs");
        // Change only a driving policy, not the demand definition.
        auto calibration=congested.vehicles.calibration();calibration.headway=1.75f;congested.vehicles.setCalibration(calibration);
        pass &= expect(run(congested,2400,true)&&sameRequests(first.demand.journeys(),congested.demand.journeys(),false),"same requested demand under different driving policy");
        first.restartTraffic();
        pass &= expect(run(first,2400,true)&&sameRequests(first.demand.journeys(),second.demand.journeys(),true),"restart reproduces departure offsets and results");
        SimulationWorld queue;if(!buildScenario(ScenarioPreset::IDM,queue,error)){std::cerr<<error<<'\n';return false;}
        for(auto& s:queue.demand.spawners()){s.interval=.1f;s.elapsed=0;s.initialElapsed=0;s.speedKmh=5;}
        pass &= expect(run(queue,400,true)&&queue.demand.journeys().counts().pending>0&&queue.demand.journeys().counts().rejected==0,"oversaturated demand retained in external queues");
        for(auto preset:{ScenarioPreset::Merge,ScenarioPreset::Stop,ScenarioPreset::Signals,ScenarioPreset::Roundabout})
        {
            SimulationWorld w;if(!buildScenario(preset,w,error)){std::cerr<<error<<'\n';pass=false;continue;}
            pass &= expect(run(w,2400,true)&&w.demand.totalArrived()>0,ScenarioNames[static_cast<int>(preset)]);
        }
        // Curved lanes use different arc lengths at identical road stations.
        Lane from{},to{};from.id={1,LaneDirection::Forward,0};to.id={1,LaneDirection::Forward,1};
        from.startNodeId=to.startNodeId=1;from.endNodeId=to.endNodeId=2;from.width=to.width=3.5f;
        for(unsigned i=0;i<=16;++i)
        {
            const float a=static_cast<float>(i)*.04f;const aiko::vec2 t{-std::sin(a),std::cos(a)};
            from.samples.push_back({{50*std::cos(a),50*std::sin(a)},t,50*a});
            to.samples.push_back({{53.5f*std::cos(a),53.5f*std::sin(a)},t,53.5f*a});
        }
        from.length=from.samples.back().distance;to.length=to.samples.back().distance;
        auto station=LaneStationMap::build(from,to);
        pass &= expect(station&&std::abs(station->target(10)-10.7f)<.001f&&std::abs(station->target(from.length)-to.length)<.001f,"curved lane station mapping");
        if(station)
        {
            LaneChange change{};change.startDistance=5;change.length=15;change.stationMap=*station;
            auto endPose=sampleLaneChange(from,to,change,20),targetPose=LaneSampler::sample(to.samples,station->target(20));
            pass &= expect(endPose&&targetPose&&std::hypot(endPose->position.x-targetPose->position.x,endPose->position.y-targetPose->position.y)<.001f,"curved lane change endpoint continuity");
        }
        DrivingPolicy policy{};policy.roundabout=RoundaboutLanePolicy::ExitAware;policy.compliance=50;policy.trucksOutside=true;
        pass &= expect(policy.effective(12,VehicleType::Car)==RoundaboutLanePolicy::ExitAware&&policy.effective(75,VehicleType::Car)==RoundaboutLanePolicy::Legacy&&policy.effective(12,VehicleType::LightTruck)==RoundaboutLanePolicy::OutsideOnly,"stable compliance and truck restriction");
        SimulationWorld ringA,ringB;
        if(!buildScenario(ScenarioPreset::MultilaneRoundabout,ringA,error)||!buildScenario(ScenarioPreset::MultilaneRoundabout,ringB,error))
        {std::cerr<<error<<'\n';return false;}
        ringA.restartTraffic();ringB.restartTraffic();setExperimentMode(ringA,RoundaboutLanePolicy::OutsideOnly);setExperimentMode(ringB,RoundaboutLanePolicy::ExitAware);
        pass &= expect(!ringA.vehicles.roundabouts().empty()&&!ringB.vehicles.roundabouts().empty(),"multilane roundabout registration");
        pass &= expect(run(ringA,4800,true)&&run(ringB,4800,true)&&sameExternalDemand(ringA.demand.journeys(),ringB.demand.journeys()),"paired policies receive identical external demand");
        pass &= expect(ringA.demand.totalArrived()>0&&ringB.demand.totalArrived()>0&&ringA.statistics.latest().ringInnerVehicleSeconds<.001,"outside-only policy serves traffic without inner lane use");
        pass &= expect(ringB.statistics.latest().ringInnerVehicleSeconds>0,"exit-aware policy uses inner lane");
        SimulationWorld city;
        if(!buildScenario(ScenarioPreset::CityEconomy,city,error)){std::cerr<<error<<'\n';return false;}
        pass &= expect(city.demand.city().buildings().size()==6&&city.demand.spawners().empty(),"independent city buildings generate demand");
        pass &= expect(run(city,12000,true),"city economy journey and inventory invariants");
        const auto cityMetrics=city.demand.city().metrics();
        pass &= expect(cityMetrics.deliveries>0&&cityMetrics.deliveredUnits>0&&cityMetrics.lostUnits==0,"freight unloads on actual arrival");
        pass &= expect(cityMetrics.commutes>0&&cityMetrics.returns>0,"workers commute and return home");
        const auto cityCounts=city.demand.journeys().counts();
        city.restartTraffic();
        pass &= expect(run(city,12000,true)&&city.demand.journeys().counts().requested==cityCounts.requested&&city.demand.city().metrics().deliveredUnits==cityMetrics.deliveredUnits&&city.demand.city().metrics().returns==cityMetrics.returns,"city restart reproduces inventory and demand");
        // A booked but not admitted shipment must not change physical stock.
        SimulationWorld cargo;if(!buildScenario(ScenarioPreset::CityEconomy,cargo,error))return false;
        for(const auto& [id,b]:cargo.demand.city().buildings())
        {
            auto draft=b;draft.population=0;draft.jobs=0;
            for(auto& stock:draft.resources){stock.producePerHour=0;stock.consumePerHour=0;}
            cargo.demand.city().configure(draft,cargo.lanes);
        }
        const auto totalStock=[&](){double sum=0;for(const auto& [id,b]:cargo.demand.city().buildings())for(const auto& stock:b.resources)sum+=stock.stock;return sum;};
        const double initial=totalStock();bool conserved=true;
        for(unsigned i=0;i<2400;++i)
        {
            cargo.step();const auto& economy=cargo.demand.city();
            if(std::abs(totalStock()+economy.inTransitUnits()+economy.metrics().lostUnits-initial)>1e-6||!invariant(cargo)){conserved=false;break;}
            if(i==400)cargo.vehicles.clear(); // cancel loaded freight and reconcile
        }
        pass &= expect(conserved&&cargo.demand.city().metrics().failedDeliveries>0,"cargo conservation including cancelled truck journeys");
        SimulationWorld staff;if(!buildScenario(ScenarioPreset::CityEconomy,staff,error))return false;
        auto& economy=staff.demand.city();
        const auto producer=economy.buildings().begin()->first;
        for(const auto& [id,b]:economy.buildings())
        {
            auto draft=b;draft.population=0;draft.requireStaff=true;
            for(auto& stock:draft.resources){stock.offer=false;stock.demand=false;}
            economy.configure(draft,staff.lanes);
        }
        const double startStock=economy.find(producer)->resources.front().stock;
        run(staff,100,true);
        const bool held=economy.find(producer)->resources.front().stock==startStock;
        auto draft=*economy.find(producer);draft.requireStaff=false;
        const bool configured=economy.configure(draft,staff.lanes);
        run(staff,100,true);
        pass &= expect(held&&configured&&economy.find(producer)->resources.front().stock>startStock,"optional staff-dependent production");
        pass &= expect(economy.addResource("Furniture")&&!economy.addResource("Furniture")&&staff.demand.addBuilding(BuildingKind::Office,draft.access.lane,draft.access.fraction,staff.lanes)==0,"custom resource catalogue and overlapping footprint rejection");
        SimulationWorld multimodal;
        if(!buildScenario(ScenarioPreset::MultimodalCity,multimodal,error)){std::cerr<<error<<'\n';return false;}
        pass &= expect(multimodal.demand.city().pedestrianNetwork().edgeCount()>0,"automatic pedestrian network");
        PedestrianGate gate;gate.waiting=1;gate.tick(.05f,true,false);
        pass &= expect(!gate.open&&gate.held(),"pedestrian waits for committed vehicle clearance");
        gate.tick(.05f,false,false);pass &= expect(gate.open&&gate.held(),"cleared junction permits pedestrian entry");
        gate.active=1;gate.tick(.05f,false,false);pass &= expect(!gate.open&&gate.held(),"active pedestrian keeps vehicles held");
        pass &= expect(run(multimodal,18000,true),"multimodal city invariants");
        const auto& people=multimodal.demand.city();const auto cm=people.citizenMetrics();
        bool parkingWalk=false;
        for(const auto& walk:people.walkRecords())
        {
            const auto* source=people.find(walk.source);
            if(source&&source->kind==BuildingKind::Parking&&walk.finishedAt>=0&&!walk.cancelled)parkingWalk=true;
        }
        pass &= expect(parkingWalk&&cm.carLegs>0,"park and walk transfer completed");
        pass &= expect(cm.shoppingVisits>0&&cm.shoppingReturns>0,"shopping visits and return home");
        bool ownership=true;
        for(const auto& [id,r]:multimodal.demand.journeys().records())if(r.request.citizenId)
        {
            auto c=people.citizens().find(r.request.citizenId);
            if(c==people.citizens().end()||!c->second.ownsCar)ownership=false;
        }
        pass &= expect(ownership,"car journeys belong to a resident with a car");
        pass &= expect(!people.citizens().empty()&&cm.walkArrived>0&&cm.stranded==0,"citizens complete individual walking journeys");
        const auto initialPeople=people.citizens().size();multimodal.restartTraffic();
        pass &= expect(run(multimodal,18000,true)&&multimodal.demand.city().citizens().size()==initialPeople&&multimodal.demand.city().citizenMetrics().walkArrived==cm.walkArrived,"deterministic citizen restart");
        return pass; }
}
int ts::runSimulationCli(int argc, char** argv)
{
    using namespace ts;
    std::string scenario,audit="traffic_audit.csv",journeys="traffic_journeys.csv",comparePrefix,policyName,walking;
    unsigned preset=static_cast<unsigned>(ScenarioPreset::IDM);std::uint64_t seconds=120,seed=42;
    bool explicitSeed=false,check=false,explicitPreset=false;
    const auto usage=[](){std::cout<<"TrafficSimulator --headless [--preset N | --scenario FILE] [--seconds N] [--seed N] [--audit FILE] [--journeys FILE] [--walking FILE] [--check]\n  (no arguments) Open the graphical editor\n  --test         Run regression scenarios (--self-test is an alias)\n  --list         List presets\n  --policy legacy|outside|exit-aware\n  --compare-roundabout PREFIX  Run both policies on identical demand and export five CSV files\n";};
    // argv[0] remains the executable name. --headless is an optional mode marker.
    const int first = argc > 1 && std::string_view(argv[1]) == "--headless" ? 2 : 1;
    for (int i = first; i < argc; ++i)
    {
        const std::string_view arg=argv[i];
        if(arg=="--help"){usage();return 0;}
        if (arg == "--test" || arg == "--self-test")return selfTest()?0:1;
        if(arg=="--list"){for(std::size_t j=0;j<std::size(ScenarioNames);++j)std::cout<<j<<"  "<<ScenarioNames[j]<<'\n';return 0;}
        if(arg=="--check"){check=true;continue;}
        if(i+1>=argc){usage();return 2;}const std::string_view value=argv[++i];
        if(arg=="--scenario")scenario=value;
        else if(arg=="--compare-roundabout")comparePrefix=value;
        else if(arg=="--policy")policyName=value;
        else if(arg=="--audit")audit=value;
        else if(arg=="--walking")walking=value;
        else if(arg=="--journeys")journeys=value;
        else if(arg=="--preset" && parse(value,preset))explicitPreset=true;
        else if(arg=="--seconds" && parse(value,seconds)){}
        else if(arg=="--seed" && parse(value,seed))explicitSeed=true;
        else {usage();return 2;}
    }
    if(preset>=std::size(ScenarioNames)||seconds==0||seconds>604800||(!scenario.empty()&&explicitPreset)||audit==journeys){usage();return 2;}
    if(!comparePrefix.empty()&&!policyName.empty()){usage();return 2;}
    if(!comparePrefix.empty()&&scenario.empty()&&!explicitPreset)preset=static_cast<unsigned>(ScenarioPreset::MultilaneRoundabout);
    SimulationWorld world;std::string error;
    const bool loaded=scenario.empty()?buildScenario(static_cast<ScenarioPreset>(preset),world,error):ScenarioPersistence::load(scenario,world,error);
    if(!loaded){std::cerr<<error<<'\n';return 1;}
    if(explicitSeed)world.demand.setSeed(seed);
    world.restartTraffic();
    if(!comparePrefix.empty())
    {
        if(world.vehicles.roundabouts().empty()){std::cerr<<"Register a roundabout in the scenario first\n";return 2;}
        SimulationWorld other=world;
        setExperimentMode(world,RoundaboutLanePolicy::OutsideOnly);setExperimentMode(other,RoundaboutLanePolicy::ExitAware);
        if(!run(world,seconds*20,check)||!run(other,seconds*20,check))return 1;
        if(!writePolicyComparison(world,other,comparePrefix)){std::cerr<<"Comparison failed: demand mismatch or export error\n";return 1;}
        std::cout<<"Equal external demand; comparison exported to "<<comparePrefix<<"_comparison.csv\n";return 0;
    }
    if(!policyName.empty())
    {
        auto policy=world.vehicles.drivingPolicy();
        if(policyName=="legacy")policy.roundabout=RoundaboutLanePolicy::Legacy;
        else if(policyName=="outside")policy.roundabout=RoundaboutLanePolicy::OutsideOnly;
        else if(policyName=="exit-aware")policy.roundabout=RoundaboutLanePolicy::ExitAware;
        else {usage();return 2;}
        world.vehicles.setDrivingPolicy(policy);
    }
    if(!run(world,seconds*20,check))return 1;
    const auto& c=world.demand.journeys().counts();
    const auto& city=world.demand.city().metrics();
    if(!world.demand.city().buildings().empty())std::cout<<"city_deliveries="<<city.deliveries<<" delivered_units="<<city.deliveredUnits<<" lost_units="<<city.lostUnits<<" commutes="<<city.commutes<<" returns="<<city.returns<<'\n';
    std::cout<<"ticks="<<world.ticks<<" seed="<<world.demand.seed()<<" requested="<<c.requested<<" pending="<<c.pending<<" active="<<c.active<<" arrived="<<c.arrived<<" cancelled="<<c.cancelled<<" rejected="<<c.rejected<<" mean_queue_s="<<c.meanQueue()<<" mean_travel_s="<<c.meanTravel()<<'\n';
    if(!walking.empty()&&(walking==audit||walking==journeys||!world.demand.city().exportWalkCsv(walking.c_str()))){std::cerr<<"Walking CSV export failed or path collision\n";return 1;}
    if(!world.statistics.exportCsv(audit.c_str())||!world.demand.journeys().exportCsv(journeys.c_str())){std::cerr<<"CSV export failed\n";return 1;}
    return c.balanced()?0:1;
}
