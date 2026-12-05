#pragma once
#include "pedestrian/pedestrian_network.h"
#include <cstdint>
#include <optional>
#include <vector>
namespace ts
{
    using CitizenId=std::uint64_t;
    enum class CitizenActivity {Home,Travelling,Working,Shopping,Stranded};
    inline const char* citizenActivityName(CitizenActivity a)
    {
        switch(a){case CitizenActivity::Home:return "Home";case CitizenActivity::Travelling:return "Travelling";case CitizenActivity::Working:return "Working";case CitizenActivity::Shopping:return "Shopping";case CitizenActivity::Stranded:return "Stranded";}return "Unknown";
    }
    struct Citizen
    {
        CitizenId id=0;
        TrafficEndpointId home=0,location=0,carLocation=0;
        bool ownsCar=false;
        float walkingSpeed=1.4f;
        CitizenActivity activity=CitizenActivity::Home;
        double nextWork=0,nextShop=0,workDeparture=0;
    };
    enum class CitizenLeg {DirectWalk,Drive,ParkingWalk,ReturnToCar,ReturnDrive,ReturnWalk,WaitingForRoute,Stranded};
    struct WalkRecord
    {
        CitizenId citizen=0;
        TrafficEndpointId source=0,destination=0;
        double requestedAt=0,finishedAt=-1;
        float metres=0;
        bool cancelled=false;
    };
    struct CitizenMetrics
    {
        std::uint64_t walkRequested=0,walkArrived=0,walkCancelled=0,carLegs=0,shoppingVisits=0,shoppingReturns=0,stranded=0;
        double walkedMetres=0,walkingSeconds=0;
    };
}
