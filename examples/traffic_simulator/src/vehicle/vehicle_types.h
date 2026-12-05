#pragma once
#include <cstdint>
namespace ts
{
    using VehicleId = std::uint64_t;
    enum class VehiclePathPart
    {
        Lane,
        Connection
    };
}
