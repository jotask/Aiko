#pragma once
#include "demand/traffic_demand_system.h"
#include <imgui.h>
#include <types/color.h>
#include <iterator>
#include <cstring>
#include <string>

namespace ts
{
    class CityEditor
    {
    public:
        BuildingId selected() const {return m_selected;}
        void clearSelection(){m_selected=0;m_relocate=false;m_status.clear();}
        BuildingKind kind() const {return static_cast<BuildingKind>(m_kind);}
        void select(BuildingId id){m_selected=id;m_relocate=false;}
        TrafficEndpoint outsideAccess(TrafficEndpoint e,const LaneNetwork& network) const
        {
            for(const auto& l:network.lanes())if(l.id.segmentId==e.lane.segmentId&&l.id.direction==e.lane.direction)e.lane.index=std::max(e.lane.index,l.id.index);
            return e;
        }
        void place(TrafficEndpoint endpoint,const LaneNetwork& network,TrafficDemandSystem& demand)
        {
            endpoint=outsideAccess(endpoint,network);
            if(m_relocate)
            {
                if(const auto* b=demand.city().find(m_selected))
                {
                    auto copy=*b;copy.access.lane=endpoint.lane;copy.access.fraction=endpoint.fraction;
                    if(demand.city().configure(copy,network)){m_status="Access relocated";m_relocate=false;return;}
                }
                m_status="Cannot relocate: active trips, invalid access or overlapping footprint";return;
            }
            const auto id=demand.addBuilding(kind(),endpoint.lane,endpoint.fraction,network);
            if(id){select(id);m_status="Building placed";}else m_status="Placement rejected: select a road edge away from junctions and other buildings";
        }
        bool relocating() const{return m_relocate;}
        void panel(TrafficDemandSystem& demand,const LaneNetwork& network)
        {
            auto& city=demand.city();
            ImGui::SeparatorText("City buildings");
            ImGui::TextWrapped("Choose Place building, select a type, then click a road lane. Click an existing building to inspect it. Access is attached to the outside lane.");
            ImGui::Combo("New building",&m_kind,BuildingNames,static_cast<int>(std::size(BuildingNames)));
            const auto& metrics=city.metrics();
            ImGui::Text("Buildings: %zu | Workers away: %zu",city.buildings().size(),city.workers().size());
            ImGui::Text("Working: %zu | Freight jobs: %zu",city.workingCount(),city.cargoJobs().size());
            ImGui::Text("Deliveries: %llu | In transit: %.1f units",static_cast<unsigned long long>(metrics.deliveries),city.inTransitUnits());
            ImGui::Text("Delivered: %.1f | Lost: %.1f units",metrics.deliveredUnits,metrics.lostUnits);
            ImGui::Text("Commutes: %llu | Returns: %llu",static_cast<unsigned long long>(metrics.commutes),static_cast<unsigned long long>(metrics.returns));
            if(ImGui::CollapsingHeader("Resource catalogue"))
            {
                for(const auto& name:city.resources())ImGui::BulletText("%s",name.c_str());
                ImGui::InputText("New resource",m_resourceName,sizeof(m_resourceName));
                if(ImGui::Button("Add resource"))
                {
                    if(city.addResource(m_resourceName)){m_resourceName[0]=0;m_status="Resource added";}
                    else m_status="Invalid, duplicate or too many resources";
                }
            }
            if(ImGui::CollapsingHeader("Live freight jobs"))
            {
                unsigned displayed=0;
                for(const auto& [journey,j]:city.cargoJobs())
                {
                    if(displayed++>=30){ImGui::TextDisabled("Additional jobs in journey CSV");break;}
                    const auto* a=city.find(j.source);const auto* b=city.find(j.destination);const auto* r=demand.journeys().get(journey);
                    ImGui::TextWrapped("#%llu %s -> %s | %.1f %s | %s",static_cast<unsigned long long>(journey),a?a->name.c_str():"Missing",b?b->name.c_str():"Missing",j.units,city.resourceName(j.resource),r?journeyStateName(r->state):"Missing journey");
                }
            }
            if(ImGui::CollapsingHeader("Citizens and walking",ImGuiTreeNodeFlags_DefaultOpen))
            {
                const auto& cm=city.citizenMetrics();
                ImGui::Text("Citizens: %zu | Walking: %zu",city.citizens().size(),city.walkingCount());
                ImGui::Text("Walks completed: %llu | Cancelled: %llu",static_cast<unsigned long long>(cm.walkArrived),static_cast<unsigned long long>(cm.walkCancelled));
                ImGui::Text("Shopping visits: %llu | Stranded: %llu",static_cast<unsigned long long>(cm.shoppingVisits),static_cast<unsigned long long>(cm.stranded));
                ImGui::Checkbox("Show sidewalks",&m_showSidewalks);
                ImGui::Checkbox("Show pedestrian agents",&m_showWalkers);
                if(ImGui::Button("Export walking journeys"))m_status=city.exportWalkCsv("traffic_walking.csv")?"Walking CSV exported":"Walking CSV export failed";
                unsigned shown=0;
                for(const auto& [id,c]:city.citizens())
                {
                    if(shown++>=100){ImGui::TextDisabled("First 100 citizens");break;}
                    ImGui::Text("#%llu %s | home %llu | car %llu",static_cast<unsigned long long>(id),citizenActivityName(c.activity),static_cast<unsigned long long>(c.home),static_cast<unsigned long long>(c.carLocation));
                }
            }
            const auto* chosen=city.find(m_selected);
            if(!chosen&&!city.buildings().empty()){m_selected=city.buildings().begin()->first;chosen=city.find(m_selected);}
            if(ImGui::BeginCombo("Building",chosen?chosen->name.c_str():"None"))
            {
                for(const auto& [id,b]:city.buildings())
                {
                    const auto label=b.name+" #"+std::to_string(id);
                    if(ImGui::Selectable(label.c_str(),id==m_selected))select(id);
                }
                ImGui::EndCombo();
            }
            chosen=city.find(m_selected);
            if(chosen)
            {
                const auto id=chosen->access.id;auto draft=*chosen;bool changed=false;
                ImGui::PushID(static_cast<int>(id));
                ImGui::SeparatorText("Building inspector");
                char name[65]{};std::memcpy(name,draft.name.data(),std::min(draft.name.size(),sizeof(name)-1));
                if(ImGui::InputText("Name",name,sizeof(name))){draft.name=name;changed=true;}
                changed|=ImGui::Checkbox("Generate new activity",&draft.operational);
                ImGui::TextDisabled("Type: %s",BuildingNames[static_cast<unsigned>(draft.kind)]);
                ImGui::Text("Road access: %s",network.getLane(draft.access.lane)?"Connected":"Missing (relocate or remove)");
                changed|=ImGui::SliderFloat("Width",&draft.width,3,40,"%.1f m");
                changed|=ImGui::SliderFloat("Depth",&draft.depth,3,40,"%.1f m");
                changed|=ImGui::SliderFloat("Setback",&draft.setback,1,20,"%.1f m");
                if(ImGui::Button(m_relocate?"Cancel relocation":"Relocate access"))m_relocate=!m_relocate;
                if(m_relocate)ImGui::TextWrapped("Use Place building and click the new road position.");
                ImGui::SeparatorText("Citizen mobility");
                int ownership=static_cast<int>(draft.carOwnership),parking=static_cast<int>(draft.parkingCapacity),visitors=static_cast<int>(draft.visitorCapacity);
                if(ImGui::SliderInt("Car ownership % (restart)",&ownership,0,100)){draft.carOwnership=static_cast<unsigned>(ownership);changed=true;}
                if(ImGui::SliderInt("Parking spaces",&parking,0,1000)){draft.parkingCapacity=static_cast<unsigned>(parking);changed=true;}
                if(ImGui::SliderInt("Visitor capacity",&visitors,0,1000)){draft.visitorCapacity=static_cast<unsigned>(visitors);changed=true;}
                changed|=ImGui::InputDouble("Maximum direct walk (m)",&draft.walkingDistance,10,50,"%.0f");
                changed|=ImGui::InputDouble("Shopping interval (0 = off)",&draft.shoppingInterval,10,60,"%.0f s");
                changed|=ImGui::InputDouble("Shopping duration (s)",&draft.shoppingSeconds,5,30,"%.0f");
                changed|=ImGui::InputDouble("Simulated day length (0 = continuous)",&draft.daySeconds,60,600,"%.0f s");
                changed|=ImGui::InputDouble("First departure hour (restart)",&draft.departureHour,.25,1,"%.2f");
                changed|=ImGui::Checkbox("Prefer public parking",&draft.preferPublicParking);
                changed|=ImGui::InputDouble("Parking walk limit (m)",&draft.parkingWalkLimit,10,50,"%.0f");
                ImGui::Text("Parking reserved: %zu / %u | Shoppers: %zu",city.parkingReserved(id),draft.parkingCapacity,city.shoppingReserved(id));
                ImGui::SeparatorText("Population and jobs");
                int pop=static_cast<int>(draft.population),jobs=static_cast<int>(draft.jobs);
                if(ImGui::SliderInt("Residents",&pop,0,1000)){draft.population=static_cast<unsigned>(pop);changed=true;}
                if(ImGui::SliderInt("Job slots",&jobs,0,1000)){draft.jobs=static_cast<unsigned>(jobs);changed=true;}
                changed|=ImGui::InputDouble("Work duration (s)",&draft.workSeconds,10,60,"%.1f");
                changed|=ImGui::InputDouble("Commute interval (s)",&draft.commuteInterval,1,10,"%.1f");
                ImGui::Text("Residents away: %u | Jobs reserved: %u",city.away(id),city.assigned(id));
                ImGui::Text("Workers on site: %u",city.workingAt(id));
                changed|=ImGui::Checkbox("Production requires staff",&draft.requireStaff);
                ImGui::SeparatorText("Inventory and production");
                changed|=ImGui::InputDouble("Truck capacity (units)",&draft.truckCapacity,1,10,"%.1f");
                for(std::size_t i=0;i<draft.resources.size();)
                {
                    auto& s=draft.resources[i];bool remove=false;
                    ImGui::PushID(static_cast<int>(s.resource));
                    if(ImGui::TreeNode(city.resourceName(s.resource)))
                    {
                        ImGui::Text("Stock %.1f / %.1f",s.stock,s.capacity);
                        ImGui::ProgressBar(static_cast<float>(std::clamp(s.stock/s.capacity,0.0,1.0)));
                        ImGui::Text("Reserved out %.1f | Incoming %.1f",city.reservedOut(id,s.resource),city.reservedIn(id,s.resource));
                        changed|=ImGui::InputDouble("Capacity",&s.capacity,1,10,"%.2f");
                        changed|=ImGui::InputDouble("Initial stock (restart)",&s.initial,1,10,"%.2f");
                        changed|=ImGui::Checkbox("Offer stock",&s.offer);
                        changed|=ImGui::InputDouble("Keep at least",&s.offerFloor,1,10,"%.2f");
                        changed|=ImGui::Checkbox("Request stock",&s.demand);
                        changed|=ImGui::InputDouble("Target stock",&s.target,1,10,"%.2f");
                        changed|=ImGui::InputDouble("Produce / hour",&s.producePerHour,1,10,"%.2f");
                        changed|=ImGui::InputDouble("Consume / hour",&s.consumePerHour,1,10,"%.2f");
                        remove=ImGui::Button("Remove empty resource slot");
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                    if(remove){draft.resources.erase(draft.resources.begin()+i);changed=true;}else ++i;
                }
                if(ImGui::BeginCombo("Add stock slot","Select resource"))
                {
                    for(ResourceId resource=1;resource<=city.resources().size();++resource)
                        if(!draft.slot(resource)&&ImGui::Selectable(city.resourceName(resource))){draft.resources.push_back({resource});changed=true;}
                    ImGui::EndCombo();
                }
                ImGui::TextWrapped("All production and consumption rates form one recipe. Inputs must be available and outputs have space. Initial stock applies on restart.");
                if(changed)m_status=city.configure(std::move(draft),network)?"Building configuration applied":"Invalid edit: check capacity, reserved stock, occupied jobs or footprint";
                ImGui::BeginDisabled(city.busy(id));
                if(ImGui::Button("Remove idle building")){if(city.remove(id)){m_selected=0;m_relocate=false;m_status="Building removed";}}
                ImGui::EndDisabled();
                ImGui::TextWrapped("Disable new activity and let existing trips finish before removal.");
                ImGui::PopID();
            }
            if(!m_status.empty())ImGui::TextWrapped("%s",m_status.c_str());
        }
        template<class Context> void render(Context& ctx,const LaneNetwork& network,const TrafficDemandSystem& demand) const
        {
            const auto& city=demand.city();
            const auto& vertices=city.pedestrianNetwork().vertices();
            if(m_showSidewalks&&!city.buildings().empty())
                for(std::size_t i=0;i<vertices.size();++i)
                    for(const auto& edge:vertices[i].edges)if(edge.to>i)
                    {
                        const auto a=vertices[i].point,b=vertices[edge.to].point;
                        const aiko::Color color=edge.gate==InvalidNodeId?aiko::Color{.75f,.8f,.78f,1}:aiko::Color{.9f,.83f,.45f,1};
                        ctx.drawLine({a.x,a.y,.66f},{b.x,b.y,.66f},color);
                    }
            if(m_showWalkers)for(const auto& w:city.workers())if(w.walk)
            {
                const auto p=w.walk->position;
                const aiko::Color color=w.walk->crossing?aiko::Color{.3f,1,.4f,1}:w.walk->gate()!=InvalidNodeId?aiko::Color{1,.75f,.2f,1}:aiko::Color{.25f,.85f,1,1};
                ctx.drawCircle({p.x,p.y,.85f},{.32f},12,color);
            }
            for(const auto& [id,b]:city.buildings())
            {
                const auto p=buildingFootprint(b,network);if(!p)continue;
                const auto a=p->center-p->tangent*(b.width*.5f)-p->outward*(b.depth*.5f),q=p->center+p->tangent*(b.width*.5f)-p->outward*(b.depth*.5f);
                const auto c=p->center+p->tangent*(b.width*.5f)+p->outward*(b.depth*.5f),d=p->center-p->tangent*(b.width*.5f)+p->outward*(b.depth*.5f);
                const aiko::Color colors[]={ { .25f,.65f,.38f,1 },{ .28f,.48f,.80f,1 },{ .55f,.42f,.25f,1 },{ .82f,.47f,.20f,1 },{ .58f,.52f,.70f,1 },{ .78f,.68f,.24f,1 },{ .40f,.48f,.52f,1 } };
                const auto color=b.operational?colors[static_cast<unsigned>(b.kind)]:aiko::Color{.34f,.34f,.34f,1};
                const aiko::Color outline=id==m_selected?aiko::Color{.2f,1,1,1}:aiko::Color{.85f,.85f,.85f,1};
                constexpr float z=.62f;
                ctx.drawTriangle({a.x,a.y,z},{q.x,q.y,z},{c.x,c.y,z},color);
                ctx.drawTriangle({a.x,a.y,z},{c.x,c.y,z},{d.x,d.y,z},color);
                const auto line=[&](aiko::vec2 u,aiko::vec2 v){ctx.drawLine({u.x,u.y,z+.02f},{v.x,v.y,z+.02f},outline);};
                line(a,q);line(q,c);line(c,d);line(d,a);line(p->access,p->center-p->outward*(b.depth*.5f));
                const auto access=p->access;ctx.drawCircle({access.x,access.y,z+.02f},{.35f},12,outline);
                double stock=0,cap=0;for(const auto& s:b.resources){stock+=s.stock;cap+=s.capacity;}
                if(cap>0)
                {
                    const auto end=a+(q-a)*static_cast<float>(std::clamp(stock/cap,0.0,1.0));
                    ctx.drawLine({a.x,a.y,z+.04f},{end.x,end.y,z+.04f},aiko::Color{.25f,1,.4f,1});
                }
            }
        }
    private:
        BuildingId m_selected=0;
        int m_kind=0;
        bool m_relocate=false;
        bool m_showSidewalks=true,m_showWalkers=true;
        char m_resourceName[65]{};
        std::string m_status;
    };
}
