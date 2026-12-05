#pragma once
#include <limits>

namespace ts
{
    enum class JunctionDecision
    {
        None,
        BeyondRequestHorizon,
        FollowingApproach,
        LaneChanging,
        StopRequired,
        SignalHeld,
        ExitBlocked,
        Precedence,
        Conflict,
        Granted,
        Crossing,
        Continuation,
        PedestrianHeld
    };
    struct VehicleDiagnostics
    {
        JunctionDecision junction = JunctionDecision::None;
        float targetSpeed         = 0.0f;
        float leaderGap           = std::numeric_limits<float>::infinity();
        float travelLimit         = std::numeric_limits<float>::infinity();
        float stoppedSeconds      = 0.0f;
        bool paced                = false;
        bool hardLimited          = false;
    };
    inline const char* decisionLabel(JunctionDecision state)
    {
        switch (state)
        {
            case JunctionDecision::BeyondRequestHorizon:
                return "Outside request horizon";
            case JunctionDecision::FollowingApproach:
                return "Vehicle ahead on approach";
            case JunctionDecision::LaneChanging:
                return "Lane change in progress";
            case JunctionDecision::StopRequired:
                return "Mandatory STOP";
            case JunctionDecision::SignalHeld:
                return "Signal admission denied";
            case JunctionDecision::ExitBlocked:
                return "Downstream exit blocked";
            case JunctionDecision::Precedence:
                return "Waiting for precedence queue";
            case JunctionDecision::Conflict:
                return "Conflicting reserved movement";
            case JunctionDecision::Granted:
                return "Movement granted";
            case JunctionDecision::Crossing:
                return "Crossing junction";
            case JunctionDecision::PedestrianHeld:
                return "Pedestrian crossing waiting / walking";
            case JunctionDecision::Continuation:
                return "Free road continuation (no junction permission required)";
            default:
                return "No junction restriction recorded";
        }
    }
}
