#pragma once

#include "road/road_profile.h"
#include "road/road_render_settings.h"
#include "road_editor_types.h"

namespace ts
{
    struct RoadEditorSettings
    {
        RoadEditorMode mode = RoadEditorMode::Select;
        RoadProfile roadProfile = {};
        bool snapToGrid = true;
        bool nodeSnapEnabled = true;
        float nodeSnapDistance = 1.0f;
        float nodePickRadiusPixels = 10.0f;
        float dragThresholdPixels = 3.0f;

        float gridSize = 1.0f;
        float gridExtent = 50.0f;
        uint32_t majorGridInterval = 5;
        bool showGridAxes = true;
        bool showGrid = true;

        RoadRenderSettings renderSettings;

        bool continuousConstruction = true;
        float minimumRoadLength = 2.0f;
        bool showRoadPreview = true;
        bool showPreviewDimensions = true;
    };

}
