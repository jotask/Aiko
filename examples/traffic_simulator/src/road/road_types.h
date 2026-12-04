#pragma once

#include <cstdint>

namespace ts
{

    using NodeId    = uint32_t;
    using SegmentId = uint32_t;

    constexpr NodeId InvalidNodeId       = 0;
    constexpr SegmentId InvalidSegmentId = 0;

    static constexpr float MinSegmentLength = 0.01f;

}
