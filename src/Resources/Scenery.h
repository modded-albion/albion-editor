/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <string_view>

#include <moa/unitymesh/SceneScan.h>

#include "ResourceTypes.h"

namespace moa::resources
{

/// The parts of the main scene that are the world: the root GameObject of the town, without the cameras and the sky,
/// the holders of shader variants and of tree templates, and the marker of the creature spawn point.
[[nodiscard]] unitymesh::SceneScanOptions SceneryScanOptions();

/// Put the renderers of a scan into models: one model for each mesh with its list of materials, and one instance for
/// each renderer. `sceneNode` is the scene file that the scan read.
[[nodiscard]] Scenery GroupScenery(const unitymesh::SceneScan& scan, std::string_view sceneNode);

} // namespace moa::resources
