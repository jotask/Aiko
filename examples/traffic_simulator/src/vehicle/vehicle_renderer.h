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
            constexpr aiko::Color body{0.20f, 0.65f, 0.95f, 1.0f};
            constexpr aiko::Color glass{0.08f, 0.18f, 0.28f, 1.0f};
            for (const auto& v : system.vehicles())
            {
                const auto pose = VehicleSystem::pose(v, network);
                if (!pose) continue;
                const auto p = pose->position;
                const auto t = pose->tangent;
                const aiko::vec2 n{-t.y, t.x};
                const auto rect = [&](float front, float back, float halfWidth, float z, const aiko::Color& color)
                {
                    const auto a = p + t * back + n * halfWidth;
                    const auto b = p + t * front + n * halfWidth;
                    const auto c = p + t * front - n * halfWidth;
                    const auto d = p + t * back - n * halfWidth;
                    ctx.drawTriangle({a.x,a.y,z},{b.x,b.y,z},{d.x,d.y,z},color);
                    ctx.drawTriangle({b.x,b.y,z},{c.x,c.y,z},{d.x,d.y,z},color);
                };
                rect(2.0f, -2.0f, 0.85f, 0.50f, body);
                rect(0.95f, 0.15f, 0.65f, 0.51f, glass);
            }
        }
    };
}
