#pragma once

#include "intelligent_driver_model.h"

namespace ts
{
    enum class VehicleType
    {
        Car,
        Van,
        LightTruck
    };
    enum class DriverStyle
    {
        Cautious,
        Normal,
        Assertive
    };

    struct VehicleProperties
    {
        float length;
        float width;
        float maximumSpeed;        // m/s
        float lateralAcceleration; // m/s^2
        DriverParameters driver;
    };

    inline VehicleProperties vehicleProperties(VehicleType type, DriverStyle style)
    {
        VehicleProperties p{4.0f, 1.7f, 130.0f / 3.6f, 2.5f, {}};
        switch (type)
        {
            case VehicleType::Car:
                break;
            case VehicleType::Van:
                p = {5.2f, 1.9f, 110.0f / 3.6f, 2.0f, {1.3f, 2.2f, 8.0f, 1.6f, 2.2f}};
                break;
            case VehicleType::LightTruck:
                p = {6.5f, 1.95f, 90.0f / 3.6f, 1.6f, {0.9f, 1.8f, 7.0f, 1.9f, 2.5f}};
                break;
        }
        switch (style)
        {
            case DriverStyle::Cautious:
                p.driver.acceleration *= 0.8f;
                p.driver.timeHeadway *= 1.25f;
                p.driver.minimumGap *= 1.2f;
                p.lateralAcceleration *= 0.8f;
                break;
            case DriverStyle::Normal:
                break;
            case DriverStyle::Assertive:
                p.driver.acceleration *= 1.2f;
                p.driver.timeHeadway *= 0.85f;
                p.lateralAcceleration *= 1.1f;
                break;
        }
        return p;
    }
}
