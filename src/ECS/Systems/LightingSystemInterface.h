/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::systems
{

/// Calculate the light of the map for each frame: the light of the game (from the resource cache) at the time of day of
/// the editor settings. The result is the `SceneLighting` in the registry context, which the renderers read.
class LightingSystemInterface
{
public:
	virtual ~LightingSystemInterface() = default;

	/// Call one time in each frame, before the 3D view draws. `cameraHeight` is the world height of the eye.
	virtual void Update(Registry& registry, resources::ResourcesInterface& resources, float cameraHeight) = 0;
};

} // namespace moa::ecs::systems
