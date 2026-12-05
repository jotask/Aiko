#pragma once
#include "vehicle/vehicle_properties.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <vector>

namespace ts
{
    using JourneyId = std::uint64_t;
    enum class JourneyOrigin
    {
        Spawner, Facility, Cargo, Commute, WorkReturn
    };
    inline bool buildingJourney(JourneyOrigin origin)
    {return origin==JourneyOrigin::Cargo||origin==JourneyOrigin::Commute||origin==JourneyOrigin::WorkReturn;}
    inline const char* journeyOriginName(JourneyOrigin origin)
    {
        switch(origin){case JourneyOrigin::Spawner:return "spawner";case JourneyOrigin::Facility:return "facility";case JourneyOrigin::Cargo:return "cargo";case JourneyOrigin::Commute:return "commute";case JourneyOrigin::WorkReturn:return "work_return";}
        return "unknown";
    }
    enum class JourneyState
    {
        Pending,
        Active,
        Arrived,
        Cancelled,
        Rejected
    };
    enum class JourneyBlock
    {
        None,
        SourceDisabled,
        DestinationDisabled,
        NoDestination,
        NoRoute,
        EntryFull,
        VehicleLimit,
        FacilityFull,
        Removed,
        QueueLimit,
        InvalidConfig,
        VehicleRemoved
    };
    inline const char* journeyStateName(JourneyState state)
    {
        switch (state)
        {
            case JourneyState::Pending:
                return "pending";
            case JourneyState::Active:
                return "active";
            case JourneyState::Arrived:
                return "arrived";
            case JourneyState::Cancelled:
                return "cancelled";
            case JourneyState::Rejected:
                return "rejected";
        }
        return "unknown";
    }
    inline const char* journeyBlockName(JourneyBlock reason)
    {
        switch (reason)
        {
            case JourneyBlock::None:
                return "none";
            case JourneyBlock::SourceDisabled:
                return "source_disabled";
            case JourneyBlock::DestinationDisabled:
                return "destination_disabled";
            case JourneyBlock::NoDestination:
                return "no_destination";
            case JourneyBlock::NoRoute:
                return "no_route";
            case JourneyBlock::EntryFull:
                return "entry_full";
            case JourneyBlock::VehicleLimit:
                return "vehicle_limit";
            case JourneyBlock::FacilityFull:
                return "facility_full";
            case JourneyBlock::Removed:
                return "endpoint_or_visit_removed";
            case JourneyBlock::QueueLimit:
                return "queue_limit";
            case JourneyBlock::InvalidConfig:
                return "invalid_config";
            case JourneyBlock::VehicleRemoved:
                return "vehicle_removed";
        }
        return "unknown";
    }
    struct JourneyRequest
    {
        std::uint64_t source = 0, destination = 0;
        JourneyOrigin origin         = JourneyOrigin::Spawner;
        VehicleType type             = VehicleType::Car;
        DriverStyle style            = DriverStyle::Normal;
        float desiredSpeed           = 30.0f / 3.6f;
        double requestedAt           = 0;
        bool reverseOrigin           = false;
        std::uint64_t streamSequence = 0;
        std::uint32_t resourceId = 0;
        double cargoUnits = 0;
        std::uint64_t citizenId=0;
        bool shopping=false;
    };
    struct JourneyRecord
    {
        JourneyId id = 0;
        JourneyRequest request;
        JourneyState state    = JourneyState::Pending;
        JourneyBlock reason   = JourneyBlock::None;
        std::uint64_t vehicle = 0;
        double admittedAt = -1, finishedAt = -1, initialRouteMetres = 0;
        double queueSeconds() const
        {
            return admittedAt < 0 ? 0 : admittedAt - request.requestedAt;
        }
        double travelSeconds() const
        {
            return state == JourneyState::Arrived ? finishedAt - admittedAt : 0;
        }
    };
    struct JourneyCounts
    {
        std::uint64_t requested = 0, pending = 0, active = 0, arrived = 0, cancelled = 0, rejected = 0;
        double completedQueueSeconds = 0, completedTravelSeconds = 0;
        bool balanced() const
        {
            return requested == pending + active + arrived + cancelled + rejected;
        }
        double meanQueue() const
        {
            return arrived ? completedQueueSeconds / double(arrived) : 0;
        }
        double meanTravel() const
        {
            return arrived ? completedTravelSeconds / double(arrived) : 0;
        }
    };
    // Integer-only draw, independent of successful admission and other streams.
    inline std::uint64_t journeyDraw(std::uint64_t seed, std::uint64_t stream, std::uint64_t sequence)
    {
        auto x = seed + 0x9e3779b97f4a7c15ULL * (sequence + 1) + 0xd1b54a32d192ed03ULL * (stream + 1);
        x      = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
        x      = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
        return x ^ (x >> 31);
    }
    class JourneyLedger
    {
    public:
        static constexpr std::size_t MaxPendingPerSource = 10000;
        const auto& records() const
        {
            return m_records;
        }
        const auto& queues() const
        {
            return m_queues;
        }
        const JourneyCounts& counts() const
        {
            return m_counts;
        }
        const JourneyRecord* activeVehicle(std::uint64_t vehicle) const
        {
            const auto i=m_active.find(vehicle);return i==m_active.end()?nullptr:get(i->second);
        }
        const JourneyRecord* get(JourneyId id) const
        {
            auto i = m_records.find(id);
            return i == m_records.end() ? nullptr : &i->second;
        }
        JourneyRecord* get(JourneyId id)
        {
            auto i = m_records.find(id);
            return i == m_records.end() ? nullptr : &i->second;
        }
        JourneyId create(JourneyRequest request, JourneyBlock rejection = JourneyBlock::None)
        {
            const auto id = m_next++;
            ++m_counts.requested;
            auto& q = m_queues[request.source];
            if (rejection == JourneyBlock::None && q.size() >= MaxPendingPerSource)
                rejection = JourneyBlock::QueueLimit;
            JourneyRecord r{id, request};
            if (rejection != JourneyBlock::None)
            {
                r.state      = JourneyState::Rejected;
                r.reason     = rejection;
                r.finishedAt = request.requestedAt;
                ++m_counts.rejected;
            }
            else
            {
                q.push_back(id);
                ++m_counts.pending;
            }
            m_records.emplace(id, r);
            return id;
        }
        void block(JourneyId id, JourneyBlock why)
        {
            if (auto* r = get(id); r && r->state == JourneyState::Pending)
                r->reason = why;
        }
        bool admit(JourneyId id, std::uint64_t vehicle, double now, double metres)
        {
            auto* r = get(id);
            if (!r || r->state != JourneyState::Pending || !vehicle || m_active.contains(vehicle))
                return false;
            r->state              = JourneyState::Active;
            r->reason             = JourneyBlock::None;
            r->vehicle            = vehicle;
            r->admittedAt         = now;
            r->initialRouteMetres = metres;
            m_active.emplace(vehicle, id);
            --m_counts.pending;
            ++m_counts.active;
            return true;
        }
        bool arrive(std::uint64_t vehicle, double now)
        {
            auto i = m_active.find(vehicle);
            if (i == m_active.end())
                return false;
            auto& r      = m_records.at(i->second);
            r.state      = JourneyState::Arrived;
            r.finishedAt = now;
            --m_counts.active;
            ++m_counts.arrived;
            m_counts.completedQueueSeconds += r.queueSeconds();
            m_counts.completedTravelSeconds += r.travelSeconds();
            m_active.erase(i);
            return true;
        }
        void cancel(JourneyId id, double now, JourneyBlock why)
        {
            auto* r = get(id);
            if (!r)
                return;
            if (r->state == JourneyState::Pending)
                --m_counts.pending;
            else if (r->state == JourneyState::Active)
            {
                --m_counts.active;
                m_active.erase(r->vehicle);
            }
            else
                return;
            r->state      = JourneyState::Cancelled;
            r->reason     = why;
            r->finishedAt = now;
            ++m_counts.cancelled;
        }
        template<class Vehicles>
        void reconcile(const Vehicles& vehicles, double now)
        {
            std::set<std::uint64_t> live;
            for (const auto& v: vehicles)
                live.insert(v.id);
            for (auto i = m_active.begin(); i != m_active.end();)
            {
                if (live.contains(i->first))
                {
                    ++i;
                    continue;
                }
                const auto id = i++->second;
                cancel(id, now, JourneyBlock::VehicleRemoved);
            }
        }
        // Remove terminal IDs; pending requests are never silently dropped.
        void compact()
        {
            for (auto i = m_queues.begin(); i != m_queues.end();)
            {
                auto& q = i->second;
                std::erase_if(q, [&](auto id) { return m_records.at(id).state != JourneyState::Pending; });
                if (q.empty())
                    i = m_queues.erase(i);
                else
                    ++i;
            }
        }
        bool exportCsv(const char* path) const
        {
            std::ofstream out(path);
            out << std::setprecision(17);
            out << "journey_id,source,destination,origin,stream_sequence,vehicle_type,driver_style,desired_mps,state,reason,vehicle_id,requested_s,admitted_s,finished_s,initial_route_m,queue_s,travel_s,resource_id,cargo_units,citizen_id,shopping\n";
            for (const auto& [id, r]: m_records)
                out << id << ',' << r.request.source << ',' << r.request.destination << ',' << journeyOriginName(r.request.origin) << ',' << r.request.streamSequence << ',' << int(r.request.type) << ',' << int(r.request.style) << ',' << r.request.desiredSpeed << ',' << journeyStateName(r.state) << ',' << journeyBlockName(r.reason) << ',' << r.vehicle << ',' << r.request.requestedAt << ',' << r.admittedAt << ',' << r.finishedAt << ',' << r.initialRouteMetres << ',' << r.queueSeconds() << ',' << r.travelSeconds() << ',' << r.request.resourceId << ',' << r.request.cargoUnits << ',' << r.request.citizenId << ',' << r.request.shopping << '\n';
            out.close();
            return bool(out);
        }

    private:
        JourneyId m_next = 1;
        JourneyCounts m_counts;
        std::map<JourneyId, JourneyRecord> m_records;
        std::map<std::uint64_t, std::deque<JourneyId>> m_queues;
        std::map<std::uint64_t, JourneyId> m_active;
    };
}
