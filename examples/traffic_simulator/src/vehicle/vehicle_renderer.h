#pragma once

#include "vehicle_system.h"

#include <types/color.h>

namespace ts
{
    class VehicleRenderer
    {
    public:
        template<class Context>
        static void render(Context& ctx, const VehicleSystem& system, const LaneNetwork& network)
        {
            constexpr aiko::Color glass{0.08f, 0.18f, 0.28f, 1.0f};
            for (const auto& v: system.vehicles())
            {
                const aiko::Color body = v.type == VehicleType::Van ? aiko::Color{0.85f, 0.85f, 0.75f, 1.0f} : v.type == VehicleType::LightTruck ? aiko::Color{0.95f, 0.58f, 0.18f, 1.0f} : aiko::Color{0.20f, 0.65f, 0.95f, 1.0f};
                const auto pose        = VehicleSystem::pose(v, network);
                if (!pose)
                    continue;
                const auto p = pose->position;
                const auto t = pose->tangent;
                const aiko::vec2 n{-t.y, t.x};
                const auto rect = [&](float front, float back, float halfWidth, float z, const aiko::Color& color)
                {
                    const auto a = p + t * back + n * halfWidth;
                    const auto b = p + t * front + n * halfWidth;
                    const auto c = p + t * front - n * halfWidth;
                    const auto d = p + t * back - n * halfWidth;
                    ctx.drawTriangle({a.x, a.y, z}, {b.x, b.y, z}, {d.x, d.y, z}, color);
                    ctx.drawTriangle({b.x, b.y, z}, {c.x, c.y, z}, {d.x, d.y, z}, color);
                };
                rect(v.length * 0.5f, -v.length * 0.5f, v.width * 0.5f, 0.50f, body);
                rect(v.length * 0.2375f, v.length * 0.0375f, v.width * 0.38f, 0.51f, glass);
                if (v.acceleration < -0.5f)
                {
                    constexpr aiko::Color brake{1.0f, 0.12f, 0.08f, 1.0f};
                    rect(-v.length * 0.39f, -v.length * 0.49f, v.width * 0.40f, 0.52f, brake);
                }
            }
        }
    };
}
