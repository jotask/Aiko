#pragma once
#include "demand/traffic_demand_system.h"

#include <imgui.h>

namespace ts
{
    class CitySettingsEditor
    {
    public:
        static void render(VehicleSystem& vehicles, TrafficDemandSystem& demand)
        {
            ImGui::SeparatorText("Driving policies");
            auto policy = vehicles.drivingPolicy();
            int mode = static_cast<int>(policy.roundabout), compliance = static_cast<int>(policy.compliance), prepare = static_cast<int>(policy.prepareExits);
            bool policyChanged = ImGui::Combo("Roundabout lanes", &mode, "Legacy\0Outside only\0Exit-aware\0");
            policyChanged |= ImGui::SliderInt("Compliance (%)", &compliance, 0, 100);
            policyChanged |= ImGui::SliderInt("Prepare outside (exits)", &prepare, 1, 4);
            policyChanged |= ImGui::Checkbox("Trucks use outside lane", &policy.trucksOutside);
            policyChanged |= ImGui::Checkbox("Prefer right lane on straight roads", &policy.keepRight);
            if (policyChanged)
            {
                policy.roundabout   = static_cast<RoundaboutLanePolicy>(mode);
                policy.compliance   = static_cast<unsigned>(compliance);
                policy.prepareExits = static_cast<unsigned>(prepare);
                vehicles.setDrivingPolicy(policy);
            }
            ImGui::Text("Registered roundabouts: %zu", vehicles.roundabouts().size());
            ImGui::TextWrapped("Policies affect new admissions and safe future lane changes. Restart traffic for a controlled comparison. Legal connections and collision protection always take precedence.");
            ImGui::SeparatorText("Traffic calibration");
            auto c       = vehicles.calibration();
            bool changed = false;
            changed |= ImGui::Checkbox("Strategic lane selection", &c.mandatoryLanes);
            changed |= ImGui::Checkbox("Zipper merge preference", &c.zipperMerges);
            changed |= ImGui::Checkbox("Adaptive protected signals", &c.adaptiveSignals);
            changed |= ImGui::SliderFloat("Acceleration scale", &c.acceleration, .5f, 1.5f, "%.2fx");
            changed |= ImGui::SliderFloat("Headway scale", &c.headway, .75f, 1.75f, "%.2fx");
            changed |= ImGui::SliderFloat("Minimum gap scale", &c.minimumGap, .75f, 1.75f, "%.2fx");
            changed |= ImGui::SliderFloat("Comfort braking scale", &c.braking, .6f, 1.4f, "%.2fx");
            changed |= ImGui::SliderFloat("Priority arrival horizon", &c.priorityHorizon, 2, 10, "%.1f s");
            changed |= ImGui::SliderFloat("Yield gap margin", &c.yieldGap, .5f, 3, "%.1f s");
            if (ImGui::Button("Restore calibration defaults"))
            {
                c       = TrafficCalibration{};
                changed = true;
            }
            if (changed)
                vehicles.setCalibration(c);
            ImGui::TextWrapped("Calibration applies to existing and new drivers. Adaptive greens update at cycle boundaries, without changing protected movement membership.");
            ImGui::Text("Strategic changes started: %llu", static_cast<unsigned long long>(vehicles.strategicLaneChanges()));
            ImGui::SeparatorText("Demand reproducibility");
            unsigned long long seed = demand.seed();
            if (ImGui::InputScalar("Random seed (next restart)", ImGuiDataType_U64, &seed))
                demand.setSeed(seed);
            ImGui::TextWrapped("Restart traffic to apply the seed. Existing queued and active journeys are unchanged by seed edits.");
            ImGui::SeparatorText("Routing");
            bool routing = demand.congestionRouting(), live = demand.liveRerouting();
            if (ImGui::Checkbox("Travel-time route costs", &routing))
                demand.setCongestionRouting(routing);
            ImGui::BeginDisabled(!routing);
            if (ImGui::Checkbox("Live route reconsideration", &live))
                demand.setLiveRerouting(live);
            ImGui::EndDisabled();
            ImGui::Text("Live reroutes: %llu", static_cast<unsigned long long>(vehicles.congestionReroutes()));
            ImGui::TextWrapped("Routes reconsidered only on a safe approach, with an estimated saving of at least five seconds and 15 percent.");
        }
        static void junction(NodeId node, const LaneNetwork& network, VehicleSystem& vehicles, std::string& status)
        {
            ImGui::SeparatorText("Roundabout and pedestrian control");
            if (ImGui::Button("Configure one-way roundabout"))
                status = vehicles.configureRoundabout(node, network) ? "Circulating priority and entry yields assigned" : "No unique valid one-way ring, or existing STOP/signals prevent automatic configuration";
            ImGui::TextWrapped("Use only for an actual roundabout. Existing STOP signs and signals are never overwritten by ring detection.");
            bool registered = false;
            for (const auto& [anchor, ring]: vehicles.roundabouts())
                if (ring.containsNode(node))
                {
                    (void) anchor;
                    registered = true;
                    ImGui::Text("Registered ring: %zu sectors", ring.sectors.size());
                    break;
                }
            if (registered && ImGui::Button("Remove ring policy registration"))
                vehicles.unregisterRoundabout(node);
            ImGui::TextWrapped("Removing registration preserves manually assigned junction signs and priorities.");
            const auto* crossing = vehicles.pedestrianCrossing(node);
            bool enabled         = crossing != nullptr;
            ImGui::BeginDisabled(crossing && crossing->walking > 0);
            if (ImGui::Checkbox("Pedestrian crossing", &enabled))
                vehicles.setPedestrianCrossing(node, enabled, network);
            ImGui::EndDisabled();
            crossing = vehicles.pedestrianCrossing(node);
            if (!crossing)
                return;
            float interval = crossing->arrivalInterval, duration = crossing->walkingSeconds;
            bool changed = ImGui::SliderFloat("Pedestrian arrival interval", &interval, 2, 120, "%.1f s");
            changed |= ImGui::SliderFloat("Walking time", &duration, 4, 30, "%.1f s");
            if (changed)
                vehicles.setPedestrianCrossing(node, true, network, interval, duration);
            if (ImGui::Button("Request crossing"))
                vehicles.requestPedestrianCrossing(node);
            ImGui::Text("Waiting: %u | Walking: %u", crossing->waiting, crossing->walking);
            ImGui::Text("Completed: %llu", static_cast<unsigned long long>(crossing->completed));
            if (crossing->walking)
                ImGui::TextColored(ImVec4(.3f, .9f, .5f, 1), "WALK | %.1f s", crossing->remaining);
            else if (crossing->waiting)
                ImGui::TextColored(ImVec4(1, .75f, .2f, 1), "Waiting for committed vehicles to clear");
            else
                ImGui::TextDisabled("Vehicle traffic permitted");
        }
        static void facility(VehicleReceiver& receiver, const VehicleSystem& vehicles)
        {
            auto& f  = receiver.facility;
            int kind = static_cast<int>(f.kind);
            if (ImGui::Combo("Destination type", &kind, "Road exit\0Residential\0Commercial\0Industrial\0Parking\0"))
                f.kind = static_cast<FacilityKind>(kind);
            if (!f.configured())
                return;
            int cap = static_cast<int>(f.capacity);
            if (ImGui::SliderInt("Parking capacity", &cap, 1, 500))
                f.capacity = static_cast<unsigned>(cap);
            ImGui::SliderFloat("Service / parking dwell", &f.dwellSeconds, 2, 3600, "%.0f s");
            ImGui::Checkbox("Generate outbound trips", &f.emitDepartures);
            std::size_t inbound = 0;
            for (const auto& v: vehicles.vehicles())
                if (v.receiver == receiver.endpoint.id)
                    ++inbound;
            ImGui::Text("Parked: %zu / %u | En route: %zu", f.parked.size(), f.capacity, inbound);
            ImGui::ProgressBar(std::min(1.0f, float(f.parked.size() + inbound) / f.capacity));
            ImGui::Text("Visits: %llu | Freight visits: %llu", static_cast<unsigned long long>(f.visits), static_cast<unsigned long long>(f.deliveries));
            ImGui::Text("Services completed: %llu | Overflow: %llu", static_cast<unsigned long long>(f.departures), static_cast<unsigned long long>(f.overflow));
            ImGui::TextWrapped("Capacity includes inbound trips. Outbound mode holds completed visits until a safe departure to a reachable road-exit receiver is possible.");
        }
    };
}
