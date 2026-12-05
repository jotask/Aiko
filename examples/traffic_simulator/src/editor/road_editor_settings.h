#pragma once

#include "lane/lane_connection_settings.h"
#include "road/road_curve.h"
#include "road/road_profile.h"
#include "road/road_render_settings.h"
#include "road_editor_types.h"

namespace ts
{
    struct RoadEditorSettings
    {
        RoadEditorMode mode        = RoadEditorMode::Select;
        RoadProfile roadProfile    = {};
        bool snapToGrid            = true;
        bool nodeSnapEnabled       = true;
        float nodeSnapDistance     = 1.0f;
        float nodePickRadiusPixels = 10.0f;
        float dragThresholdPixels  = 3.0f;

        float gridSize             = 1.0f;
        float gridExtent           = 150.0f;
        uint32_t majorGridInterval = 5;
        bool showGridAxes          = true;
        bool showGrid              = true;

        RoadRenderSettings renderSettings;

        bool continuousConstruction = true;
        float minimumRoadLength     = 2.0f;
        bool showRoadPreview        = true;
        bool showPreviewDimensions  = true;

        float cameraPanSpeed  = 1.0f;
        float cameraZoomSpeed = 0.15f;
        float cameraMinZoom   = 5.0f;
        float cameraMaxZoom   = 250.0f;
        bool zoomToCursor     = true;

        float segmentPickTolerancePixels = 5.0f;

        RoadCurveType constructionCurveType = RoadCurveType::Straight;
        float curveBend                     = 5.0f;
        float junctionCornerRadius          = 3.0f;
        bool showCurveHandles               = true;
        float controlHandlePickRadiusPixels = 12.0f;

        bool showLaneNetwork = false;

        bool showLaneConnections = false;
        LaneConnectionSettings laneConnectionSettings;
    };

}
