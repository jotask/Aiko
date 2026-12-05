#pragma once

#include "demand/journey_ledger.h"
#include "city/citizen_model.h"
#include <fstream>
#include <iomanip>
#include <set>
#include "navigation/traffic_route.h"
#include "navigation/lane_sampler.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace ts
{
    using BuildingId = TrafficEndpointId;
    using ResourceId = std::uint32_t;
    enum class BuildingKind { Residential, Office, Extractor, Factory, Warehouse, Commercial, Parking };
    inline constexpr const char* BuildingNames[] = {"Residential", "Office", "Extractor", "Factory", "Warehouse", "Commercial", "Parking"};
    struct ResourceStock
    {
        ResourceId resource = 0;
        double capacity = 100, initial = 0, target = 0, offerFloor = 0;
        double producePerHour = 0, consumePerHour = 0;
        bool offer = false, demand = false;
        double stock = 0; // runtime, not serialized
    };
    struct Building
    {
        TrafficEndpoint access; // shared, unique ID, separate from legacy endpoints
        BuildingKind kind = BuildingKind::Residential;
        std::string name = "Residential";
        bool operational = true; // new activities only; existing journeys drain
        bool requireStaff = false; // optional recipe throughput depends on workers at work
        float width = 8, depth = 6, setback = 3;
        unsigned population = 0, jobs = 0;
        double workSeconds = 120, commuteInterval = 10, truckCapacity = 12;
        std::vector<ResourceStock> resources;
        double commuteElapsed = 0;
        unsigned carOwnership=100,parkingCapacity=1000,visitorCapacity=20;
        double walkingDistance=0,shoppingInterval=0,shoppingSeconds=30,daySeconds=0,departureHour=7.5,parkingWalkLimit=250;
        bool preferPublicParking=false;
        ResourceStock* slot(ResourceId id)
        {
            for(auto& s: resources) if(s.resource == id) return &s;
            return nullptr;
        }
        const ResourceStock* slot(ResourceId id) const
        {
            for(const auto& s: resources) if(s.resource == id) return &s;
            return nullptr;
        }
    };
    struct BuildingFootprint
    {
        aiko::vec2 access, center, tangent, outward;
    };
    inline std::optional<BuildingFootprint> buildingFootprint(const Building& b, const LaneNetwork& network)
    {
        const auto* lane = network.getLane(b.access.lane);
        if(!lane) return std::nullopt;
        const auto pose = LaneSampler::sample(lane->samples, b.access.fraction * lane->length);
        if(!pose) return std::nullopt;
        const auto t = pose->tangent;
        const aiko::vec2 n{t.y,-t.x};
        return BuildingFootprint{pose->position, pose->position + n * (lane->width*.5f + b.setback + b.depth*.5f), t, n};
    }
    struct CargoJob
    {
        BuildingId source = 0, destination = 0;
        ResourceId resource = 0;
        double units = 0;
        bool loaded = false;
    };
    enum class WorkPhase { Outbound, Working, Returning };
    struct WorkerVisit
    {
        BuildingId home = 0, work = 0;
        JourneyId journey = 0;
        WorkPhase phase = WorkPhase::Outbound;
        double remaining = 0;
        CitizenId citizen=0;
        BuildingId parking=0;
        bool shopping=false;
        CitizenLeg leg=CitizenLeg::Drive;
        std::optional<WalkingAgent> walk;
        std::size_t walkRecord=0;
    };
    struct CityMetrics
    {
        std::uint64_t deliveries = 0, failedDeliveries = 0, commutes = 0, returns = 0, failedCommutes = 0;
        double deliveredUnits = 0, lostUnits = 0;
    };
    class CitySystem
    {
    public:
        static constexpr std::size_t MaxBuildings = 500, MaxResources = 32, MaxCargoJobs = 1024, MaxWorkers = 2000;
        const auto& buildings() const { return m_buildings; }
        const auto& resources() const { return m_resources; }
        const auto& cargoJobs() const { return m_cargo; }
        const auto& workers() const { return m_workers; }
        const CityMetrics& metrics() const { return m_metrics; }
        const auto& citizens() const{return m_citizens;}
        const auto& pedestrianNetwork() const{return m_pedestrians;}
        const auto& walkRecords() const{return m_walkRecords;}
        const CitizenMetrics& citizenMetrics() const{return m_citizenMetrics;}
        std::size_t walkingCount() const{return std::count_if(m_workers.begin(),m_workers.end(),[](const auto& w){return w.walk.has_value();});}
        std::size_t parkingReserved(BuildingId id) const{return std::count_if(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.parking==id;});}
        std::size_t shoppingReserved(BuildingId id) const{return std::count_if(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.shopping&&w.work==id;});}
        void rebuildPedestrians(const LaneNetwork& network,double now)
        {
            // Topology edits invalidate paths. Do not silently relocate someone
            // across a road: an interrupted walker is explicitly stranded.
            for(auto& w:m_workers)if(w.walk)strand(w,now);
            m_pedestrians.rebuild(network);
        }
        bool exportWalkCsv(const char* path) const
        {
            std::ofstream out(path);out<<std::setprecision(17)<<"citizen,source,destination,requested_s,finished_s,metres,state\n";
            for(const auto& r:m_walkRecords)out<<r.citizen<<','<<r.source<<','<<r.destination<<','<<r.requestedAt<<','<<r.finishedAt<<','<<r.metres<<','<<(r.cancelled?"cancelled":r.finishedAt>=0?"arrived":"active")<<'\n';
            out.close();return bool(out);
        }

        const Building* find(BuildingId id) const
        {
            const auto i = m_buildings.find(id); return i == m_buildings.end() ? nullptr : &i->second;
        }
        const char* resourceName(ResourceId id) const { return id && id <= m_resources.size() ? m_resources[id-1].c_str() : "Unknown"; }
        static bool validName(const std::string& s)
        {
            return !s.empty() && s.size() <= 64 && std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32 || c==127;});
        }
        bool addResource(std::string name)
        {
            if(!validName(name) || m_resources.size() >= MaxResources || std::find(m_resources.begin(),m_resources.end(),name)!=m_resources.end()) return false;
            m_resources.push_back(std::move(name)); return true;
        }
        bool setResourceDefinitions(std::vector<std::string> names)
        {
            if(!m_buildings.empty() || names.empty() || names.size()>MaxResources) return false;
            std::vector<std::string> unique;
            for(const auto& name:names)
            {
                if(!validName(name)||std::find(unique.begin(),unique.end(),name)!=unique.end())return false;
                unique.push_back(name);
            }
            m_resources=std::move(names);return true;
        }
        static Building defaults(BuildingKind kind, TrafficEndpoint access)
        {
            Building b; b.access=access; b.kind=kind;
            if(static_cast<unsigned>(kind)>6)return b;
            b.name=BuildingNames[static_cast<unsigned>(kind)];
            // Defaults assume the built-in resource definitions (1 and 2).
            const auto slot=[&](ResourceId id,double cap,double initial,double target,double floor,double produce,double consume,bool offer,bool demand)
            { b.resources.push_back({id,cap,initial,target,floor,produce,consume,offer,demand,initial}); };
            switch(kind)
            {
                case BuildingKind::Residential: b.population=12;slot(2,40,8,20,0,0,12,false,true);break;
                case BuildingKind::Office: b.jobs=12;break;
                case BuildingKind::Extractor: b.jobs=4;slot(1,100,60,0,0,120,0,true,false);break;
                case BuildingKind::Factory: b.jobs=8;slot(1,100,4,36,0,0,60,false,true);slot(2,100,0,0,0,60,0,true,false);break;
                case BuildingKind::Warehouse: b.jobs=3;slot(2,120,0,60,8,0,0,true,true);break;
                case BuildingKind::Commercial: b.jobs=5;slot(2,60,0,30,0,0,60,false,true);break;
                case BuildingKind::Parking: b.parkingCapacity=20;break;
            }
            return b;
        }
        bool validDefinition(const Building& b) const
        {
            const auto bounded=[](double x,double lo,double hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
            if(!b.access.id || !b.access.enabled || !b.access.lane.isValid() || !bounded(b.access.fraction,0,1) || static_cast<unsigned>(b.kind)>6 || !validName(b.name) ||
               !bounded(b.width,3,40)||!bounded(b.depth,3,40)||!bounded(b.setback,1,20)||b.population>1000||b.jobs>1000||
               !bounded(b.workSeconds,5,86400)||!bounded(b.commuteInterval,1,3600)||!bounded(b.truckCapacity,1,1000)||b.resources.size()>m_resources.size())return false;
            if(b.carOwnership>100||b.parkingCapacity>1000||b.visitorCapacity>1000||!bounded(b.walkingDistance,0,5000)||!bounded(b.shoppingInterval,0,86400)||!bounded(b.shoppingSeconds,5,86400)||!bounded(b.daySeconds,0,86400)||(b.daySeconds>0&&b.daySeconds<60)||!bounded(b.departureHour,0,23.99)||!bounded(b.parkingWalkLimit,0,5000))return false;
            std::vector<ResourceId> seen;
            for(const auto& s:b.resources)
            {
                if(!s.resource||s.resource>m_resources.size()||std::find(seen.begin(),seen.end(),s.resource)!=seen.end()||
                   !bounded(s.capacity,1,1e6)||!bounded(s.initial,0,s.capacity)||!bounded(s.target,0,s.capacity)||!bounded(s.offerFloor,0,s.capacity)||
                   !bounded(s.producePerHour,0,1e6)||!bounded(s.consumePerHour,0,1e6))return false;
                seen.push_back(s.resource);
            }
            return true;
        }
        double reservedOut(BuildingId id,ResourceId resource) const
        {
            double sum=0;for(const auto& [journey,j]:m_cargo)if(!j.loaded&&j.source==id&&j.resource==resource)sum+=j.units;return sum;
        }
        double reservedIn(BuildingId id,ResourceId resource) const
        {
            double sum=0;for(const auto& [journey,j]:m_cargo)if(j.destination==id&&j.resource==resource)sum+=j.units;return sum;
        }
        unsigned away(BuildingId id) const
        { return static_cast<unsigned>(std::count_if(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.home==id;})); }
        unsigned assigned(BuildingId id) const
        { return static_cast<unsigned>(std::count_if(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.work==id&&!w.shopping;})); }
        unsigned workingAt(BuildingId id) const
        {return static_cast<unsigned>(std::count_if(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.work==id&&!w.shopping&&w.phase==WorkPhase::Working&&w.leg!=CitizenLeg::Stranded;}));}
        bool busy(BuildingId id) const
        {
            return away(id)||assigned(id)||shoppingReserved(id)||parkingReserved(id)||std::any_of(m_cargo.begin(),m_cargo.end(),[&](const auto& p){return p.second.source==id||p.second.destination==id;});
        }
        bool remove(BuildingId id)
        {
            return !busy(id)&&m_buildings.erase(id)>0;
        }
        // Reject overlapping rectangular footprints (with half-metre separation).
        bool fits(const Building& b,const LaneNetwork& network) const
        {
            const auto pose=buildingFootprint(b,network);if(!pose)return false;
            const auto* lane=network.getLane(b.access.lane);
            const double distance=b.access.fraction*lane->length;
            if(distance < std::max(7.0f,b.width*.5f+1) || lane->length-distance < std::max(7.0f,b.width*.5f+1))return false;
            const auto dot=[](aiko::vec2 a,aiko::vec2 c){return a.x*c.x+a.y*c.y;};
            for(const auto& [id,other]:m_buildings)
            {
                if(id==b.access.id)continue;
                const auto p=buildingFootprint(other,network);if(!p)continue;
                const auto delta=p->center-pose->center;
                bool separated=false;
                for(const auto& axis:{pose->tangent,pose->outward,p->tangent,p->outward})
                {
                    const float r=b.width*.5f*std::abs(dot(axis,pose->tangent))+b.depth*.5f*std::abs(dot(axis,pose->outward));
                    const float q=other.width*.5f*std::abs(dot(axis,p->tangent))+other.depth*.5f*std::abs(dot(axis,p->outward));
                    if(std::abs(dot(delta,axis))>r+q+.5f){separated=true;break;}
                }
                if(!separated)return false;
            }
            return true;
        }
        bool add(Building b,const LaneNetwork& network)
        {
            if(m_buildings.size()>=MaxBuildings||m_buildings.contains(b.access.id)||!validDefinition(b)||!fits(b,network))return false;
            for(auto& s:b.resources)s.stock=s.initial;
            b.commuteElapsed=0;
            return m_buildings.emplace(b.access.id,std::move(b)).second;
        }
        // Live editing is transactional. Initial inventory only applies on restart.
        bool configure(Building b,const LaneNetwork& network)
        {
            auto i=m_buildings.find(b.access.id);
            if(i==m_buildings.end()||!validDefinition(b))return false;
            const auto& old=i->second;
            const bool moved=b.access.lane!=old.access.lane||b.access.fraction!=old.access.fraction;
            if(((moved||b.width!=old.width||b.depth!=old.depth||b.setback!=old.setback)&&busy(b.access.id)&&network.getLane(old.access.lane))||b.population<away(b.access.id)||b.jobs<assigned(b.access.id)||b.parkingCapacity<parkingReserved(b.access.id)||b.visitorCapacity<shoppingReserved(b.access.id))return false;
            if((moved||b.width!=old.width||b.depth!=old.depth||b.setback!=old.setback)&&!fits(b,network))return false;
            for(const auto& s:old.resources)
            {
                const auto* next=b.slot(s.resource);
                if(!next && (s.stock>1e-8||reservedOut(b.access.id,s.resource)>0||reservedIn(b.access.id,s.resource)>0))return false;
                if(next && next->capacity+1e-8<s.stock+reservedIn(b.access.id,s.resource))return false;
            }
            for(auto& s:b.resources){const auto* previous=old.slot(s.resource);s.stock=previous?previous->stock:0;}
            b.commuteElapsed=old.commuteElapsed;
            i->second=std::move(b);return true;
        }
        template<class Remap> void remapAccess(Remap&& remap)
        {
            for(auto& [id,b]:m_buildings)remap(b.access);
        }
        void restart()
        {
            m_cargo.clear();m_workers.clear();m_metrics={};m_elapsed=0;
            m_citizens.clear();m_nextCitizen=1;m_walkRecords.clear();m_citizenMetrics={};
            for(auto& [id,b]:m_buildings){b.commuteElapsed=0;for(auto& s:b.resources)s.stock=s.initial;}
        }
        bool ownsJourney(JourneyId id) const
        {
            if(m_cargo.contains(id))return true;
            return id&&std::any_of(m_workers.begin(),m_workers.end(),[&](const auto& w){return w.journey==id;});
        }
        // Physical load happens only after a successful vehicle admission.
        void admitted(JourneyId id)
        {
            const auto i=m_cargo.find(id);
            if(i==m_cargo.end()||i->second.loaded)return;
            auto& j=i->second;
            auto* s=m_buildings.at(j.source).slot(j.resource);
            s->stock=std::max(0.0,s->stock-j.units);j.loaded=true;
        }
        std::size_t workingCount() const
        {return std::count_if(m_workers.begin(),m_workers.end(),[](const auto& w){return w.phase==WorkPhase::Working;});}
        double inTransitUnits() const
        {double sum=0;for(const auto& [id,j]:m_cargo)if(j.loaded)sum+=j.units;return sum;}
        bool balanced() const
        {
            if(m_citizenMetrics.walkRequested!=m_citizenMetrics.walkArrived+m_citizenMetrics.walkCancelled+walkingCount())return false;
            std::set<CitizenId> active;
            for(const auto& w:m_workers)if(!m_citizens.contains(w.citizen)||!active.insert(w.citizen).second)return false;
            for(const auto& [id,c]:m_citizens)if((c.activity!=CitizenActivity::Home)!=active.contains(id))return false;
            for(const auto& [id,b]:m_buildings)
            {
                if(away(id)>b.population||assigned(id)>b.jobs||parkingReserved(id)>b.parkingCapacity||shoppingReserved(id)>b.visitorCapacity)return false;
                for(const auto& s:b.resources)
                    if(!std::isfinite(s.stock)||s.stock < -1e-6||s.stock+reservedIn(id,s.resource)>s.capacity+1e-6||reservedOut(id,s.resource)>s.stock+1e-6)return false;
            }
            return true;
        }
        // Both directions are abstract access opportunities; no driveway geometry
        // or crossing movement is fabricated inside the lane graph.
        static std::optional<bool> routeAccess(const Building& a,const Building& b,const LaneNetwork& network,const LaneGraph& graph)
        {
            if(a.access.id==b.access.id||!network.getLane(a.access.lane)||!network.getLane(b.access.lane))return std::nullopt;
            if(findTrafficRoute(graph,network,a.access,b.access))return false;
            auto origin=reverseAccess(a.access,network);
            if(findTrafficRoute(graph,network,origin,b.access))return true;
            return std::nullopt;
        }
        static TrafficEndpoint reverseAccess(TrafficEndpoint origin,const LaneNetwork& network)
        {
            origin.lane.direction=origin.lane.direction==LaneDirection::Forward?LaneDirection::Backward:LaneDirection::Forward;
            origin.lane.index=0;
            for(const auto& l:network.lanes())if(l.id.segmentId==origin.lane.segmentId&&l.id.direction==origin.lane.direction)origin.lane.index=std::max(origin.lane.index,l.id.index);
            origin.fraction=1-origin.fraction;return origin;
        }
        template<class Vehicles> void update(float dt,double now,JourneyLedger& ledger,const LaneNetwork& network,const LaneGraph& graph,Vehicles& vehicles,std::uint64_t seed)
        
        {
            settle(ledger,dt);
            advanceCitizens(dt,now,ledger,network,graph,vehicles);
            m_elapsed+=dt;
            if(m_elapsed<1.0)return;
            const double seconds=m_elapsed;m_elapsed=0;
            syncCitizens(now,seed);
            for(auto& [id,b]:m_buildings)
            {
                if(!b.operational||!network.getLane(b.access.lane))continue;
                b.commuteElapsed=std::min(b.commuteInterval,b.commuteElapsed+seconds);
                // One coupled recipe per building. All inputs and outputs advance
                // by the same feasible factor; reserved freight is unavailable.
                double factor=b.requireStaff?(b.jobs?std::min(1.0,double(workingAt(id))/b.jobs):0.0):1.0;
                for(const auto& s:b.resources)
                {
                    const double input=s.consumePerHour*seconds/3600.0,output=s.producePerHour*seconds/3600.0;
                    if(input>0)factor=std::min(factor,std::max(0.0,s.stock-reservedOut(id,s.resource))/input);
                    if(output>0)factor=std::min(factor,std::max(0.0,s.capacity-s.stock-reservedIn(id,s.resource))/output);
                }
                for(auto& s:b.resources)s.stock=std::clamp(s.stock+(s.producePerHour-s.consumePerHour)*seconds/3600.0*factor,0.0,s.capacity);
            }
            // Stable building/resource order; matching is independent of traffic
            // admission, although future demand depends on actual deliveries.
            for(auto& [id,b]:m_buildings)
            {
                if(!b.operational)continue;
                for(auto& s:b.resources)
                {
                    if(!s.demand||m_cargo.size()>=MaxCargoJobs)continue;
                    const double need=std::min(s.target,s.capacity)-s.stock-reservedIn(id,s.resource);
                    if(need<1)continue;
                    for(const auto& [supplier,a]:m_buildings)
                    {
                        if(supplier==id||!a.operational)continue;
                        const auto* stock=a.slot(s.resource);
                        if(!stock||!stock->offer)continue;
                        const double units=std::min({need,a.truckCapacity,stock->stock-stock->offerFloor-reservedOut(supplier,s.resource)});
                        if(units<1)continue;
                        // Avoid reciprocal shipments for the same resource in flight.
                        if(std::any_of(m_cargo.begin(),m_cargo.end(),[&](const auto& p){const auto& j=p.second;return j.source==id&&j.destination==supplier&&j.resource==s.resource;}))continue;
                        const auto reverse=routeAccess(a,b,network,graph);
                        if(!reverse)continue;
                        JourneyRequest q{supplier,id,JourneyOrigin::Cargo,VehicleType::LightTruck,DriverStyle::Normal,40.0f/3.6f,now,*reverse};
                        q.resourceId=s.resource;q.cargoUnits=units;
                        const auto j=ledger.create(q);
                        if(ledger.get(j)->state==JourneyState::Pending)m_cargo.emplace(j,CargoJob{supplier,id,s.resource,units,false});
                        break;
                    }
                }
                if(b.population>away(id)&&b.commuteElapsed>=b.commuteInterval&&m_workers.size()<MaxWorkers)
                {
                    bool dispatched=false;
                    for(auto& [citizenId,c]:m_citizens)
                    {
                        if(c.home!=id||c.activity!=CitizenActivity::Home)continue;
                        const bool workDue=now>=c.nextWork;
                        const bool shopDue=b.shoppingInterval>0&&now>=c.nextShop;
                        if(shopDue)
                            for(const auto& [shop,d]:m_buildings)
                            {
                                if(shop==id||!d.operational||d.kind!=BuildingKind::Commercial||shoppingReserved(shop)>=d.visitorCapacity)continue;
                                if(dispatch(c,b,d,true,now,ledger,network,graph)){dispatched=true;break;}
                            }
                        if(!dispatched&&workDue)
                            for(const auto& [work,d]:m_buildings)
                            {
                                if(work==id||!d.operational||d.jobs<=assigned(work))continue;
                                if(dispatch(c,b,d,false,now,ledger,network,graph)){dispatched=true;break;}
                            }
                        if(dispatched){b.commuteElapsed=0;break;}
                    }
                }
            }
            
        }
    private:
        void settle(const JourneyLedger& ledger,float dt)
        {
            for(auto i=m_cargo.begin();i!=m_cargo.end();)
            {
                auto& j=i->second;const auto* r=ledger.get(i->first);
                if(r&&(r->state==JourneyState::Pending||r->state==JourneyState::Active)){++i;continue;}
                if(r&&r->state==JourneyState::Arrived&&j.loaded)
                {
                    auto* s=m_buildings.at(j.destination).slot(j.resource);
                    const double credited=std::min(j.units,std::max(0.0,s->capacity-s->stock));
                    s->stock+=credited;m_metrics.deliveredUnits+=credited;m_metrics.lostUnits+=j.units-credited;++m_metrics.deliveries;
                }
                else
                {
                    ++m_metrics.failedDeliveries;
                    if(j.loaded)
                    {
                        auto* s=m_buildings.at(j.source).slot(j.resource);
                        const double refund=std::min(j.units,std::max(0.0,s->capacity-s->stock-reservedIn(j.source,j.resource)));
                        s->stock+=refund;m_metrics.lostUnits+=j.units-refund;
                    }
                }
                i=m_cargo.erase(i);
            }
            (void)dt;
        }
                std::optional<WalkRoute> walkRoute(const Building& a,const Building& b,const LaneNetwork& network) const
        {
            auto x=buildingFootprint(a,network),y=buildingFootprint(b,network);if(!x||!y)return std::nullopt;
            return m_pedestrians.route(network,a.access,x->center-x->outward*(a.depth*.5f),b.access,y->center-y->outward*(b.depth*.5f));
        }
        void syncCitizens(double now,std::uint64_t seed)
        {
            // Remove only idle citizens when population is reduced. Active
            // visits are protected by the existing building edit validation.
            std::map<BuildingId,unsigned> count;
            for(const auto& [id,c]:m_citizens)++count[c.home];
            for(auto i=m_citizens.begin();i!=m_citizens.end();)
            {
                const auto* home=find(i->second.home);
                if(i->second.activity==CitizenActivity::Home&&(!home||count[i->second.home]>home->population))
                {--count[i->second.home];i=m_citizens.erase(i);}else ++i;
            }
            for(const auto& [id,b]:m_buildings)
                while(count[id]<b.population&&m_citizens.size()<MaxWorkers)
                {
                    Citizen c;c.id=m_nextCitizen++;c.home=c.location=id;
                    const auto roll=journeyDraw(seed,id,count[id]);c.ownsCar=roll%100<b.carOwnership;
                    c.carLocation=c.ownsCar?id:0;c.walkingSpeed=1.1f+float((roll>>8)%51)*.01f;
                    c.nextWork=now+(b.daySeconds>0?b.daySeconds*b.departureHour/24.0:0)+count[id]*b.commuteInterval;
                    c.nextShop=now+b.shoppingInterval+count[id]*b.commuteInterval;
                    m_citizens.emplace(c.id,c);++count[id];
                }
        }
        bool beginWalk(WorkerVisit& w,BuildingId from,BuildingId to,WalkRoute route,CitizenLeg leg,double now)
        {
            if(route.steps.size()<2)return false;
            w.journey=0;w.leg=leg;w.walk=WalkingAgent::start(std::move(route));
            w.walkRecord=m_walkRecords.size();m_walkRecords.push_back({w.citizen,from,to,now,-1,w.walk->route.metres,false});
            ++m_citizenMetrics.walkRequested;
            auto& c=m_citizens.at(w.citizen);c.activity=CitizenActivity::Travelling;c.location=0;
            return true;
        }
        bool beginDrive(WorkerVisit& w,BuildingId from,BuildingId to,CitizenLeg leg,double now,JourneyLedger& ledger,const LaneNetwork& network,const LaneGraph& graph)
        {
            const auto* a=find(from);const auto* b=find(to);if(!a||!b)return false;
            const auto reverse=routeAccess(*a,*b,network,graph);if(!reverse)return false;
            JourneyRequest q{from,to,w.phase==WorkPhase::Returning?JourneyOrigin::WorkReturn:JourneyOrigin::Commute,VehicleType::Car,DriverStyle::Normal,45.0f/3.6f,now,*reverse};
            q.citizenId=w.citizen;q.shopping=w.shopping;
            const auto j=ledger.create(q);if(ledger.get(j)->state!=JourneyState::Pending)return false;
            w.journey=j;w.leg=leg;m_citizens.at(w.citizen).activity=CitizenActivity::Travelling;
            return true;
        }
        void strand(WorkerVisit& w,double now)
        {
            if(w.leg==CitizenLeg::Stranded)return;
            if(w.walk){auto& record=m_walkRecords.at(w.walkRecord);record.finishedAt=now;record.cancelled=true;++m_citizenMetrics.walkCancelled;w.walk.reset();}
            w.journey=0;w.leg=CitizenLeg::Stranded;
            auto& c=m_citizens.at(w.citizen);c.activity=CitizenActivity::Stranded;c.location=0;
            ++m_citizenMetrics.stranded;++m_metrics.failedCommutes;
        }
        void arriveActivity(WorkerVisit& w)
        {
            auto& c=m_citizens.at(w.citizen);c.location=w.work;c.activity=w.shopping?CitizenActivity::Shopping:CitizenActivity::Working;
            w.phase=WorkPhase::Working;w.journey=0;w.remaining=w.shopping?m_buildings.at(w.home).shoppingSeconds:m_buildings.at(w.work).workSeconds;
            if(w.shopping)++m_citizenMetrics.shoppingVisits;else ++m_metrics.commutes;
        }
        void arriveHome(WorkerVisit& w,double now)
        {
            auto& c=m_citizens.at(w.citizen);c.location=w.home;c.activity=CitizenActivity::Home;
            const auto& b=m_buildings.at(w.home);
            if(w.shopping){++m_citizenMetrics.shoppingReturns;c.nextShop=now+b.shoppingInterval;}
            else {++m_metrics.returns;c.nextWork=b.daySeconds>0?std::max(now,c.workDeparture+b.daySeconds):now;}
        }
        // Destination parking is reserved for the whole visit, including the
        // queued drive. A car has one owner and cannot be used by another agent.
        bool dispatch(Citizen& c,const Building& home,const Building& dest,bool shopping,double now,JourneyLedger& ledger,const LaneNetwork& network,const LaneGraph& graph)
        {
            WorkerVisit w;w.home=home.access.id;w.work=dest.access.id;w.citizen=c.id;w.shopping=shopping;
            auto walk=walkRoute(home,dest,network);
            if(walk&&home.walkingDistance>0&&walk->metres<=home.walkingDistance)
            {
                if(!beginWalk(w,w.home,w.work,std::move(*walk),CitizenLeg::DirectWalk,now))return false;
            }
            else
            {
                if(!c.ownsCar||c.carLocation!=w.home)return false;
                const auto accessible=[&](const Building& p){return p.operational&&parkingReserved(p.access.id)<p.parkingCapacity&&routeAccess(home,p,network,graph)&&routeAccess(p,home,network,graph);};
                // Prefer a public car park if requested; otherwise reserve an
                // on-site space, with public parking as a fallback.
                BuildingId parking=0;float best=std::numeric_limits<float>::infinity();
                if(!dest.preferPublicParking&&accessible(dest))parking=w.work;
                if(!parking)
                {
                    for(const auto& [id,p]:m_buildings)
                    {
                        if(id==w.home||id==w.work||p.kind!=BuildingKind::Parking||!accessible(p))continue;
                        const auto route=walkRoute(p,dest,network);if(!route||route->metres>dest.parkingWalkLimit||route->metres>=best)continue;
                        parking=id;best=route->metres;
                    }
                }
                if(!parking&&accessible(dest))parking=w.work;
                if(!parking)return false;
                w.parking=parking;
                if(!beginDrive(w,w.home,parking,CitizenLeg::Drive,now,ledger,network,graph))return false;
            }
            if(!shopping)c.workDeparture=now;
            m_workers.push_back(std::move(w));return true;
        }
        template<class Vehicles> void advanceCitizens(float dt,double now,JourneyLedger& ledger,const LaneNetwork& network,const LaneGraph& graph,Vehicles& vehicles)
        {
            for(auto i=m_workers.begin();i!=m_workers.end();)
            {
                auto& w=*i;auto& c=m_citizens.at(w.citizen);
                const auto* home=find(w.home);const auto* work=find(w.work);const auto* park=find(w.parking);
                if(w.leg==CitizenLeg::Stranded){++i;continue;}
                if(!home||!work||(w.parking&&!park)){strand(w,now);++i;continue;}
                bool done=false;
                if(w.walk)
                {
                    w.walk->tick(dt,c.walkingSpeed,[&](NodeId node){return vehicles.citizenMayCross(node);});
                    if(w.walk->done())
                    {
                        auto& record=m_walkRecords.at(w.walkRecord);record.finishedAt=now;
                        ++m_citizenMetrics.walkArrived;m_citizenMetrics.walkedMetres+=record.metres;m_citizenMetrics.walkingSeconds+=now-record.requestedAt;
                        w.walk.reset();c.location=record.destination;
                        if(w.leg==CitizenLeg::ReturnWalk){arriveHome(w,now);done=true;}
                        else if(w.leg==CitizenLeg::ReturnToCar){w.leg=CitizenLeg::WaitingForRoute;w.remaining=0;}
                        else arriveActivity(w);
                    }
                }
                else if(w.journey)
                {
                    const auto* r=ledger.get(w.journey);
                    if(r&&r->state==JourneyState::Active){c.location=0;c.carLocation=0;}
                    else if(r&&r->state==JourneyState::Arrived)
                    {
                        ++m_citizenMetrics.carLegs;c.carLocation=c.location=r->request.destination;w.journey=0;
                        if(w.leg==CitizenLeg::ReturnDrive){arriveHome(w,now);done=true;}
                        else if(w.parking==w.work)arriveActivity(w);
                        else if(auto route=walkRoute(*park,*work,network))beginWalk(w,w.parking,w.work,std::move(*route),CitizenLeg::ParkingWalk,now);
                        else strand(w,now);
                    }
                    else if(!r||(r->state!=JourneyState::Pending&&r->state!=JourneyState::Active))strand(w,now);
                }
                else if(w.phase==WorkPhase::Working)
                {
                    w.remaining=std::max(0.0,w.remaining-dt);
                    if(w.remaining<=0)
                    {
                        if(!w.parking)
                        {
                            if(auto route=walkRoute(*work,*home,network)){w.phase=WorkPhase::Returning;beginWalk(w,w.work,w.home,std::move(*route),CitizenLeg::ReturnWalk,now);}
                        }
                        else if(w.parking!=w.work)
                        {
                            if(auto route=walkRoute(*work,*park,network)){w.phase=WorkPhase::Returning;beginWalk(w,w.work,w.parking,std::move(*route),CitizenLeg::ReturnToCar,now);}
                        }
                        else {w.phase=WorkPhase::Returning;w.leg=CitizenLeg::WaitingForRoute;w.remaining=0;}
                    }
                }
                else if(w.leg==CitizenLeg::WaitingForRoute)
                {
                    w.remaining=std::max(0.0,w.remaining-dt);
                    if(w.remaining<=0){if(!beginDrive(w,w.parking,w.home,CitizenLeg::ReturnDrive,now,ledger,network,graph))w.remaining=1;}
                }
                if(done)i=m_workers.erase(i);else ++i;
            }
            std::map<NodeId,std::pair<unsigned,unsigned>> demand;
            for(const auto& w:m_workers)if(w.walk&&w.walk->gate()!=InvalidNodeId)
            {auto& counts=demand[w.walk->gate()];if(w.walk->crossing)++counts.second;else ++counts.first;}
            vehicles.setCitizenCrossingDemand(demand);
        }
        PedestrianNetwork m_pedestrians;
        std::map<CitizenId,Citizen> m_citizens;
        CitizenId m_nextCitizen=1;
        std::vector<WalkRecord> m_walkRecords;
        CitizenMetrics m_citizenMetrics;
        std::vector<std::string> m_resources{"Raw materials","Goods"};
        std::map<BuildingId,Building> m_buildings;
        std::map<JourneyId,CargoJob> m_cargo;
        std::vector<WorkerVisit> m_workers;
        CityMetrics m_metrics;
        double m_elapsed=0;
    };
}
