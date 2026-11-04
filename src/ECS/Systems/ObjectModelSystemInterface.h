/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <string>

namespace moa::resources
{
class ResourcesInterface;
struct RenderModel;
} // namespace moa::resources

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::ecs::systems
{

/// The kinds of pieces of a road set that the 3D view puts along a path.
enum class RoadPiece : uint8_t
{
	Straight, ///< A straight section. A road set can have more than one; the game picks one for each section.
	Cap,      ///< The piece at the start of the path, and at the end if there is no end cap.
	CapEnd,   ///< The piece at the end of the path.
};

/// Find the prefab models of the map objects, the trees of the land and the scenery of the scene, ask the model thread to read
/// them, and give each object its `ObjectModel` component when its models are ready. Each frame puts some of the read models on
/// the GPU, in a time limit, so that no frame waits long.
class ObjectModelSystemInterface
{
public:
	virtual ~ObjectModelSystemInterface() = default;

	/// Call one time in each frame.
	virtual void Update(Registry& registry, resources::ResourcesInterface& resources) = 0;

	/// Return the model of a tree prototype of the land, or null when it is not ready or did not load.
	[[nodiscard]] virtual const resources::RenderModel* TreeModel(int32_t prototype) const = 0;

	/// Return a model of the scenery (an index in `Scenery::models`), or null when it is not ready or did not load.
	[[nodiscard]] virtual const resources::RenderModel* SceneryModel(uint32_t model) const = 0;

	/// Return a piece of a road set (an index in `RoadSets::sets`), or null when the road set has no such piece, or
	/// the piece is not ready or did not load. `variant` picks one of the straight pieces.
	[[nodiscard]] virtual const resources::RenderModel* RoadPieceModel(int32_t roadType, RoadPiece piece,
	                                                                   size_t variant = 0) const = 0;

	/// Ask the model thread for a prefab of the game by its name, if the system did not ask for it before. Return the
	/// model when it is on the GPU, else null. The custom content panel shows the templates with it.
	[[nodiscard]] virtual const resources::RenderModel* PrefabModel(resources::ResourcesInterface& resources,
	                                                                const std::string& name) = 0;

	/// Return the number of straight pieces of a road set: 0 for a road set that makes no mesh of pieces.
	[[nodiscard]] virtual size_t RoadStraightCount(int32_t roadType) const = 0;

	struct Stats
	{
		size_t requested = 0;        ///< Prefabs that the system asked for.
		size_t ready = 0;            ///< Prefabs on the GPU.
		size_t failed = 0;           ///< Prefabs that did not load.
		size_t objects = 0;          ///< Map objects with a model.
		size_t boxes = 0;            ///< Map objects that show as boxes because no model loaded.
		size_t sceneryModels = 0;    ///< Models of the scenery that the system asked for.
		size_t sceneryReady = 0;     ///< Models of the scenery on the GPU.
		size_t sceneryInstances = 0; ///< Places of the scenery models in the world.
	};
	[[nodiscard]] virtual Stats GetStats() const = 0;

	/// Return true when the system asked for prefabs and each one is on the GPU or did not load.
	[[nodiscard]] virtual bool Idle() const = 0;
};

} // namespace moa::ecs::systems
