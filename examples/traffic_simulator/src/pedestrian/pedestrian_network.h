#pragma once

#include "navigation/lane_sampler.h"
#include "demand/traffic_endpoint.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <queue>
#include <utility>
#include <vector>

namespace ts
{
    inline float walkDistance(aiko::vec2 a,aiko::vec2 b){return std::hypot(a.x-b.x,a.y-b.y);}
    struct WalkStep {aiko::vec2 point{};NodeId gate=InvalidNodeId;};
    struct WalkRoute {std::vector<WalkStep> steps;float metres=0;};
    struct WalkingAgent
    {
        WalkRoute route;
        std::size_t next=1;
        aiko::vec2 position{};
        bool crossing=false;
        bool done() const{return next>=route.steps.size();}
        NodeId gate() const{return done()?InvalidNodeId:route.steps[next].gate;}
        static WalkingAgent start(WalkRoute route){WalkingAgent a;a.position=route.steps.front().point;a.route=std::move(route);return a;}
        template<class Permission> void tick(float dt,float speed,Permission&& allowed)
        {
            // Stop at each protected edge until vehicle clearance has been granted.
            // A walker already on an edge keeps its reservation to the end.
            float remaining=dt*speed;
            while(!done()&&remaining>0)
            {
                const auto& step=route.steps[next];
                if(step.gate!=InvalidNodeId&&!crossing){if(!allowed(step.gate))return;crossing=true;}
                const float length=walkDistance(position,step.point);
                if(length>remaining&&length>1e-5f){position=position+(step.point-position)*(remaining/length);return;}
                position=step.point;remaining=std::max(0.0f,remaining-length);++next;
                if(crossing){crossing=false;return;} // publish release before entering another gate
            }
        }
    };
    struct PedestrianGate
    {
        unsigned waiting=0,active=0;
        bool open=false;
        float vehicleWindow=0;
        bool held() const{return active||open||(waiting&&vehicleWindow<=0);}
        void tick(float dt,bool occupied,bool legacyWalking)
        {
            vehicleWindow=std::max(0.0f,vehicleWindow-dt);
            if(active){open=false;return;}
            if(open&&!waiting){open=false;vehicleWindow=3;}
            if(occupied||legacyWalking){open=false;return;}
            if(waiting&&vehicleWindow<=0)open=true;
        }
    };
    // Two road-edge sidewalks. At a connected road mouth, adjacent corners
    // and crossing edges are protected by the same junction reservation gate.
    // No arbitrary straight-line walking across road segments or between sites.
    class PedestrianNetwork
    {
    public:
        struct Edge {std::size_t to;float length;NodeId gate;};
        struct Vertex {aiko::vec2 point;std::vector<Edge> edges;};
        const auto& vertices() const{return m_vertices;}
        std::size_t edgeCount() const {std::size_t n=0;for(const auto& v:m_vertices)n+=v.edges.size();return n/2;}
        void rebuild(const LaneNetwork& network)
        {
            m_vertices.clear();m_sides.clear();
            std::map<NodeId,std::vector<std::size_t>> mouths;
            const auto connect=[&](std::size_t a,std::size_t b,NodeId gate){
                if(a==b)return;
                const float length=walkDistance(m_vertices[a].point,m_vertices[b].point);
                if(!std::isfinite(length))return;
                m_vertices[a].edges.push_back({b,length,gate});m_vertices[b].edges.push_back({a,length,gate});
            };
            for(const auto& lane:network.lanes())
            {
                if(lane.samples.size()<2||lane.length<=0)continue;
                bool outer=true,opposite=false;
                for(const auto& other:network.lanes())if(other.id.segmentId==lane.id.segmentId)
                {
                    if(other.id.direction!=lane.id.direction)opposite=true;
                    else if(other.id.index>lane.id.index)outer=false;
                }
                const auto add=[&](float side,bool access){
                    const std::size_t first=m_vertices.size();
                    for(const auto& sample:lane.samples)
                    {
                        const aiko::vec2 right{sample.tangent.y,-sample.tangent.x};
                        const auto index=m_vertices.size();
                        m_vertices.push_back({sample.position+right*(side*(lane.width*.5f+.8f)),{}});
                        if(index>first)connect(index-1,index,InvalidNodeId);
                    }
                    if(access)m_sides.push_back({lane.id,first,lane.samples.size()});
                    mouths[lane.startNodeId].push_back(first);
                    mouths[lane.endNodeId].push_back(m_vertices.size()-1);
                };
                if(outer)add(1,true);
                if(!opposite&&lane.id.index==0)add(-1,false);
            }
            for(auto& [node,ends]:mouths)
            {
                if(ends.size()<2||std::none_of(network.connections().begin(),network.connections().end(),[&](const auto& link){return link.nodeId==node;}))continue;
                aiko::vec2 center{};for(auto id:ends)center=center+m_vertices[id].point;center=center/static_cast<float>(ends.size());
                std::sort(ends.begin(),ends.end(),[&](auto a,auto b){const auto p=m_vertices[a].point-center,q=m_vertices[b].point-center;const float x=std::atan2(p.y,p.x),y=std::atan2(q.y,q.x);return x==y?a<b:x<y;});
                for(std::size_t i=0;i<ends.size();++i){if(ends.size()==2&&i==1)break;connect(ends[i],ends[(i+1)%ends.size()],node);}
            }
        }
        std::optional<WalkRoute> route(const LaneNetwork& network,const TrafficEndpoint& from,aiko::vec2 fromDoor,const TrafficEndpoint& to,aiko::vec2 toDoor) const
        {
            struct Access{aiko::vec2 point;std::size_t a,b;};
            const auto anchor=[&](const TrafficEndpoint& e)->std::optional<Access>{
                const auto* lane=network.getLane(e.lane);if(!lane||!e.enabled)return std::nullopt;
                const auto side=std::find_if(m_sides.begin(),m_sides.end(),[&](const auto& s){return s.lane==e.lane;});
                if(side==m_sides.end())return std::nullopt;
                const float distance=std::clamp(e.fraction,0.0f,1.0f)*lane->length;
                auto high=std::lower_bound(lane->samples.begin(),lane->samples.end(),distance,[](const auto& p,float d){return p.distance<d;});
                std::size_t b=static_cast<std::size_t>(high-lane->samples.begin());b=std::clamp<std::size_t>(b,1,side->count-1);
                const auto& p=lane->samples[b-1];const auto& q=lane->samples[b];
                const float t=std::clamp((distance-p.distance)/std::max(1e-6f,q.distance-p.distance),0.0f,1.0f);
                const auto a=side->first+b-1,c=side->first+b;
                return Access{m_vertices[a].point+(m_vertices[c].point-m_vertices[a].point)*t,a,c};
            };
            const auto source=anchor(from),dest=anchor(to);if(!source||!dest)return std::nullopt;
            const auto n=m_vertices.size(),virtualSource=n,virtualDest=n+1;
            using Entry=std::pair<double,std::size_t>;
            std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
            std::vector<double> cost(n+2,std::numeric_limits<double>::infinity());
            struct Previous{std::size_t node;NodeId gate;};std::vector<Previous> previous(n+2,{n+2,InvalidNodeId});
            cost[virtualSource]=0;queue.emplace(0,virtualSource);
            const auto position=[&](std::size_t i){return i==virtualSource?source->point:i==virtualDest?dest->point:m_vertices[i].point;};
            while(!queue.empty())
            {
                auto [d,i]=queue.top();queue.pop();if(d!=cost[i])continue;if(i==virtualDest)break;
                const auto relax=[&](std::size_t j,float length,NodeId gate){const double next=d+length+(gate==InvalidNodeId?0.0:3.0);if(next<cost[j]){cost[j]=next;previous[j]={i,gate};queue.emplace(next,j);}};
                if(i==virtualSource)
                {
                    for(auto j:{source->a,source->b})relax(j,walkDistance(source->point,position(j)),InvalidNodeId);
                    if(source->a==dest->a&&source->b==dest->b)relax(virtualDest,walkDistance(source->point,dest->point),InvalidNodeId);
                }
                else
                {
                    for(const auto& e:m_vertices[i].edges)relax(e.to,e.length,e.gate);
                    if(i==dest->a||i==dest->b)relax(virtualDest,walkDistance(position(i),dest->point),InvalidNodeId);
                }
            }
            if(!std::isfinite(cost[virtualDest]))return std::nullopt;
            WalkRoute route;std::vector<WalkStep> reversed;
            for(auto i=virtualDest;i!=virtualSource;i=previous[i].node)
            {if(previous[i].node>=n+2)return std::nullopt;reversed.push_back({position(i),previous[i].gate});}
            route.steps.push_back({fromDoor});route.steps.push_back({source->point});
            for(auto i=reversed.rbegin();i!=reversed.rend();++i)route.steps.push_back(*i);
            route.steps.push_back({toDoor});
            for(std::size_t i=1;i<route.steps.size();++i)route.metres+=walkDistance(route.steps[i-1].point,route.steps[i].point);
            return route;
        }
    private:
        struct Side{LaneId lane;std::size_t first,count;};
        std::vector<Vertex> m_vertices;
        std::vector<Side> m_sides;
    };
}
