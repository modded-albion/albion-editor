/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LandView.h"

#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <string>
#include <utility>

#include <glm/common.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>
#include <moa/gamestate/GameState.h>
#include <moa/terrain/Heightfield.h>
#include <spdlog/spdlog.h>

#include "ECS/Commands/PathCommands.h"
#include "ECS/Components/Camera.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Land.h"
#include "ECS/Components/Lighting.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Placement.h"
#include "ECS/Components/Population.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "ECS/Systems/LightingSystemInterface.h"
#include "ECS/Systems/ObjectModelRules.h"
#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "ECS/Systems/PathShapeSystemInterface.h"
#include "Editor/CameraControl.h"
#include "Editor/FrameStats.h"
#include "Editor/Gizmo.h"
#include "Editor/PathSpline.h"
#include "Editor/Placing.h"
#include "Graphics/Frustum.h"
#include "Graphics/ImGuiRenderer.h"
#include "Locator.h"
#include "MapPanel.h"
#include "PathLayer.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::Camera;
using ecs::components::MapObject;
using ecs::components::MapObjectKind;
using ecs::components::MapPath;
using ecs::components::PathShape;
using ecs::components::Placement;
using ecs::components::PlacementGhost;
using ecs::components::Removed;
using ecs::components::ScriptTargets;
using ecs::components::Selected;
using ecs::components::SelectedPath;
using ecs::components::Transform;

constexpr uint32_t k_SkyColour = 0x9fb3c8ff;
/// The shadow map: its size, the depth from the eye up to which surfaces get shadows (the shadow distance of the
/// render pipeline of the game), and how far before that part of the view the casters can be.
constexpr uint16_t k_ShadowMapSize = 2048;
constexpr float k_ShadowDistance = 312.0f;
constexpr float k_ShadowCasterReach = 400.0f;
constexpr float k_OrbitDegreesPerPixel = 0.3f;
constexpr float k_FlySpeedPerDistance = 0.6f; ///< Metres each second, for each metre from the eye to the focus.
constexpr float k_FastFly = 4.0f;
/// Scenery that fills less of the view height than this (about two pixels in a view of 1000 pixels) is not drawn.
constexpr float k_SceneryMinimumScreenHeight = 0.002f;

/// The boxes get larger with distance, so that the user sees them: this part of the eye distance at least.
constexpr float k_MarkerScreenSize = 0.006f;

/// The arrows of the move tool are this part of the distance from the eye to the selection.
constexpr float k_GizmoScreenSize = 0.12f;
/// The ring of the turn tool, for each metre of the arrows.
constexpr float k_RingRadius = 1.35f;
constexpr int k_RingSegments = 48;
/// The pointer is on a handle, a path or a point when it is this many pixels from it, or nearer.
constexpr float k_HandlePixels = 8.0f;
constexpr float k_PathPixels = 6.0f;
constexpr ImU32 k_AxisXColour = IM_COL32(230, 70, 70, 255);
constexpr ImU32 k_AxisZColour = IM_COL32(70, 120, 240, 255);
constexpr ImU32 k_RingColour = IM_COL32(240, 200, 60, 255);
constexpr ImU32 k_CentreColour = IM_COL32(240, 240, 240, 255);
constexpr ImU32 k_HotColour = IM_COL32(255, 255, 160, 255);
constexpr ImU32 k_PointColour = IM_COL32(255, 220, 120, 255);
constexpr uint32_t k_SelectedPathColour = 0xffffffff;
/// The paths stand a little over the land, so that the land does not hide them.
constexpr float k_PathLift = 0.35f;
/// The lines of the paths on the land are this long at most, so that they follow the land.
constexpr float k_PathStep = 4.0f;
constexpr float k_PathWidth = 3.0f;
constexpr float k_SelectedPathWidth = 5.0f;
/// The ribbon of a path on the land: its height over the land, its smallest width, and its alpha (0xAA000000).
constexpr float k_RibbonLift = 0.15f;
constexpr float k_MinRibbonWidth = 1.0f;
constexpr uint32_t k_RibbonAlpha = 0x70000000u;
constexpr uint32_t k_SelectedRibbonAlpha = 0xb0000000u;
/// The merge keys of the 3D view have this high part, so they are not the keys of other panels.
constexpr uint64_t k_MergeKeyBase = 0x3d00000000000000ull;
constexpr float k_RayLength = 20000.0f;

/// Return true for the kinds of objects that keep a height in the start map. The others stand on the land.
[[nodiscard]] bool KeepsHeight(MapObjectKind kind)
{
	switch (kind)
	{
	case MapObjectKind::Decoration:
	case MapObjectKind::TreasurePit:
	case MapObjectKind::TreasureChest:
	case MapObjectKind::Grotesque:
		return true;
	default:
		return false;
	}
}

[[nodiscard]] HeightAt LandHeightAt(const terrain::Heightfield* heights)
{
	return [heights](float x, float z) -> std::optional<float> {
		if (heights == nullptr || !heights->Contains(x, z))
		{
			return std::nullopt;
		}
		return heights->HeightAt(x, z);
	};
}

[[nodiscard]] ImU32 Brighter(ImU32 colour)
{
	const auto channel = [colour](int shift) {
		const auto value = static_cast<int>((colour >> shift) & 0xff);
		return static_cast<ImU32>(std::min(255, value + (255 - value) / 2)) << shift;
	};
	return channel(0) | channel(8) | channel(16) | (colour & 0xff000000u);
}

void SetTarget(ScriptTargets* targets, const std::string& name, glm::vec2 point)
{
	if (targets != nullptr)
	{
		targets->points.insert_or_assign(name, point);
	}
}

void SetItemTarget(ScriptTargets* targets, const std::string& name)
{
	if (targets != nullptr)
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(name, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

[[nodiscard]] entt::entity SelectedPathEntity(const ecs::Registry& registry)
{
	const auto view = registry.View<const MapPath, const SelectedPath>(entt::exclude<Removed>);
	return view.begin() == view.end() ? entt::null : *view.begin();
}

[[nodiscard]] float BaseMarkerSize(MapObjectKind kind)
{
	switch (kind)
	{
	case MapObjectKind::Building:
		return 6.0f;
	case MapObjectKind::Farm:
		return 4.0f;
	case MapObjectKind::NamedPoint:
	case MapObjectKind::Grotesque:
		return 2.0f;
	default:
		return 1.2f;
	}
}

/// Return the point that the box of an object stands on. The game keeps only the ground position of buildings,
/// named points and farms (their height is 0), and keeps treasure pits 3 m under the land until a dig. So the box
/// stands at the higher of the height of the object and the height of the land, and the user always sees it.
[[nodiscard]] glm::vec3 GroundPoint(glm::vec3 position, const terrain::Heightfield* heights)
{
	if (heights != nullptr)
	{
		position.y = std::max(position.y, heights->HeightAt(position.x, position.z));
	}
	return position;
}

[[nodiscard]] glm::vec4 ToColour(uint32_t packed)
{
	return {static_cast<float>(packed & 0xff) / 255.0f, static_cast<float>((packed >> 8) & 0xff) / 255.0f,
	        static_cast<float>((packed >> 16) & 0xff) / 255.0f, 1.0f};
}

[[nodiscard]] Camera& CameraOf(ecs::Registry& registry)
{
	auto& context = registry.Context();
	if (!context.contains<Camera>())
	{
		context.emplace<Camera>();
	}
	return context.get<Camera>();
}

/// Return the heights of the land with the edits of the user, or null when the map has no land.
[[nodiscard]] const terrain::Heightfield* LandHeights(const ecs::Registry& registry)
{
	const auto* land = registry.Context().find<ecs::components::LandHeights>();
	return land != nullptr && !land->heights.Empty() ? &land->heights : nullptr;
}

/// Return the land resource of the map, or null.
[[nodiscard]] const void* LandResource(resources::ResourcesInterface& resources)
{
	auto& terrains = resources.GetTerrains();
	const auto id = resources::ids::k_Terrain.value();
	return terrains.contains(id) ? terrains[id].handle().get() : nullptr;
}

/// Return the material of the land, and load it the first time. Return null when there is no land or no material.
[[nodiscard]] std::shared_ptr<const graphics::LandMaterial> LandMaterialOf(resources::ResourcesInterface& resources)
{
	namespace ids = resources::ids;
	auto& terrains = resources.GetTerrains();
	auto& gameData = resources.GetGameData();
	if (!terrains.contains(ids::k_Terrain.value()) || !gameData.contains(ids::k_GameData.value()))
	{
		return nullptr;
	}
	const auto land = terrains[ids::k_Terrain.value()];
	const auto data = gameData[ids::k_GameData.value()];
	if (!land || !data)
	{
		return nullptr;
	}
	const auto material = resources::LoadResource(resources.GetLandMaterials(), ids::k_Terrain, *data, *land);
	return material ? material.handle() : nullptr;
}

/// Put the whole land in the view, seen from the south and above.
void FrameLand(Camera& camera, const terrain::Heightfield& heights)
{
	const auto origin = heights.Origin();
	const auto size = heights.Size();
	camera.yaw = 0.0f;
	camera.pitch = 50.0f;
	Frame(camera, {origin[0], heights.MinHeight(), origin[1]}, {origin[0] + size[0], heights.MaxHeight(), origin[1] + size[1]});
}
} // namespace

namespace
{
/// The post-processing values of the light of a frame.
[[nodiscard]] graphics::PostSettings PostSettingsOf(const ecs::components::SceneLighting& lighting)
{
	const bool post = lighting.postProcess;
	return {
	    .grade = post,
	    .exposure = lighting.grading.exposure,
	    .contrast = lighting.grading.contrast,
	    .saturation = lighting.grading.saturation,
	    .colourFilter = {lighting.grading.colourFilter[0], lighting.grading.colourFilter[1], lighting.grading.colourFilter[2]},
	    .tonemapper = static_cast<int>(lighting.tonemapper),
	    .bloom = post && lighting.bloom.enabled,
	    .bloomThreshold = lighting.bloom.threshold,
	    .bloomIntensity = lighting.bloom.intensity,
	    .bloomScatter = lighting.bloom.scatter,
	    .bloomClamp = lighting.bloom.clamp,
	    .bloomTint = lighting.bloom.tint,
	    .bloomIterations = lighting.bloom.maxIterations,
	    .vignette = post && lighting.vignette.enabled,
	    .vignetteColour = lighting.vignette.colour,
	    .vignetteCentre = lighting.vignette.centre,
	    .vignetteIntensity = lighting.vignette.intensity,
	    .vignetteSmoothness = lighting.vignette.smoothness,
	    .vignetteRounded = lighting.vignette.rounded};
}
} // namespace

void LandView::UpdateSky(resources::ResourcesInterface& resources, const ecs::components::SceneLighting& lighting)
{
	if (!_sky)
	{
		return;
	}
	auto& cache = resources.GetLighting();
	const resources::GameLighting* game = nullptr;
	if (cache.contains(resources::ids::k_Lighting.value()))
	{
		const auto handle = cache[resources::ids::k_Lighting.value()];
		game = handle ? &*handle : nullptr;
	}
	if (game != _lightingSource)
	{
		_lightingSource = game;
		std::array<const unitymesh::TextureMips*, 3> skyboxes {};
		std::array<graphics::CubeFaces, 3> reflections {};
		if (game != nullptr)
		{
			for (size_t i = 0; i < skyboxes.size(); ++i)
			{
				skyboxes[i] = game->skyboxes[i] ? &*game->skyboxes[i] : nullptr;
				reflections[i] = {.size = game->reflections[i].size, .pixels = game->reflections[i].pixels};
			}
		}
		_sky->SetSky(skyboxes, reflections);
	}
	_sky->UpdateReflection(lighting.reflectionWeights);
}

std::optional<LandView> LandView::Create(bgfx::ViewId view)
{
	auto markers = graphics::MarkerRenderer::Create();
	if (!markers)
	{
		return std::nullopt;
	}
	LandView result(view, graphics::LandRenderer::Create(), std::move(*markers), graphics::ModelRenderer::Create(),
	                graphics::LineRenderer::Create());
	if (auto post = graphics::PostProcess::Create(); post)
	{
		result._post.emplace(std::move(*post));
	}
	if (auto sky = graphics::SkyRenderer::Create(); sky)
	{
		result._sky.emplace(std::move(*sky));
	}
	if (auto shadowMap = graphics::ShadowMap::Create(k_ShadowMapSize); shadowMap)
	{
		result._shadowMap.emplace(std::move(*shadowMap));
	}
	return result;
}

LandView::LandView(bgfx::ViewId view, std::optional<graphics::LandRenderer> land, graphics::MarkerRenderer markers,
                   std::optional<graphics::ModelRenderer> models, std::optional<graphics::LineRenderer> lines)
    : _view(view)
    , _land(std::move(land))
    , _markers(std::move(markers))
    , _models(std::move(models))
    , _lines(std::move(lines))
{
}

void LandView::CollectObjects(ecs::Registry& registry, float eyeDistance, const glm::mat4& viewProjection, glm::vec3 eye)
{
	_markerList.clear();
	_picks.clear();
	_candidates.clear();
	const auto* heights = LandHeights(registry);
	const float minimum = eyeDistance * k_MarkerScreenSize;
	const auto frustum = graphics::Frustum::FromMatrix(viewProjection, bgfx::getCaps()->homogeneousDepth);

	const auto addBox = [&](entt::entity entity, MapObjectKind kind, glm::vec3 ground, bool withPick) {
		auto colour = ToColour(MapObjectColour(kind));
		if (registry.Has<Selected>(entity))
		{
			colour = glm::mix(colour, glm::vec4(1.0f), 0.65f);
		}
		const float size = std::max(BaseMarkerSize(kind), minimum);
		_markerList.push_back({.ground = ground, .size = size, .colour = colour});
		if (withPick)
		{
			const glm::vec3 half(size * 0.5f, 0.0f, size * 0.5f);
			_picks.push_back(
			    {.entity = entity, .low = ground - half, .high = ground + half + glm::vec3(0.0f, size * 2.0f, 0.0f)});
		}
	};

	const auto view = registry.View<const MapObject, const Transform>(entt::exclude<Removed>);
	for (const auto entity : view)
	{
		const auto& object = view.get<const MapObject>(entity);
		const auto& transform = view.get<const Transform>(entity);
		const auto ground = GroundPoint(transform.position, heights);
		const auto* model = registry.TryGet<ecs::components::ObjectModel>(entity);
		if (!_models || !_showModels || model == nullptr || model->parts.empty())
		{
			addBox(entity, object.kind, ground, true);
			continue;
		}
		const auto world = ecs::systems::ObjectMatrix(ground, transform.rotation, transform.scale);
		glm::vec3 low;
		glm::vec3 high;
		graphics::TransformBounds(world, model->boundsMin, model->boundsMax, low, high);
		_picks.push_back({.entity = entity, .low = low, .high = high});
		if (!frustum.Intersects(low, high))
		{
			continue;
		}
		const float distance = glm::length((low + high) * 0.5f - eye);
		_candidates.push_back(
		    {.entity = entity, .model = model, .world = world, .low = low, .high = high, .distance = distance});
	}

	for (const auto& candidate : _candidates)
	{
		const auto* appearance = registry.TryGet<ecs::components::Appearance>(candidate.entity);
		const bool showPlants = appearance == nullptr || appearance->showPlants;
		for (const auto& part : candidate.model->parts)
		{
			_models->Add(part.model->parts, candidate.world * part.local, showPlants);
		}
		if (registry.Has<Selected>(candidate.entity))
		{
			// A white box on top of the model shows the selection.
			const glm::vec3 top((candidate.low.x + candidate.high.x) * 0.5f, candidate.high.y,
			                    (candidate.low.z + candidate.high.z) * 0.5f);
			_markerList.push_back({.ground = top, .size = std::max(1.0f, minimum), .colour = glm::vec4(1.0f)});
		}
	}
}

void LandView::CollectTrees(const ecs::Registry& registry, resources::ResourcesInterface& resources,
                            const terrain::Heightfield* heights, const glm::mat4& viewProjection, glm::vec3 eye)
{
	_treeCount = 0;
	if (!_models || !_showTrees)
	{
		return;
	}
	auto& terrains = resources.GetTerrains();
	const auto id = resources::ids::k_Terrain.value();
	if (!terrains.contains(id) || !terrains[id] || heights == nullptr)
	{
		return;
	}
	const auto& land = *terrains[id];
	const auto origin = land.heights.Origin();
	const auto size = land.heights.Size();
	const auto& system = Locator::objectModels::value();
	const auto frustum = graphics::Frustum::FromMatrix(viewProjection, bgfx::getCaps()->homogeneousDepth);
	const float limit = _treeDistance * _treeDistance;
	// The game does not show the trees that the start map removed.
	const auto* population = registry.Context().find<ecs::components::Population>();
	for (size_t i = 0; i < land.trees.size(); ++i)
	{
		const auto& tree = land.trees[i];
		if (population != nullptr && i < population->removed.size() && population->removed[i])
		{
			continue;
		}
		const glm::vec2 place(origin[0] + tree.position[0] * size[0], origin[1] + tree.position[2] * size[1]);
		const glm::vec2 fromEye(place.x - eye.x, place.y - eye.z);
		if (glm::dot(fromEye, fromEye) > limit)
		{
			continue;
		}
		const auto* model = system.TreeModel(tree.prototype);
		if (model == nullptr || model->parts.empty())
		{
			continue;
		}
		const glm::vec3 ground(place.x, heights->HeightAt(place.x, place.y), place.y);
		const auto world = glm::translate(glm::mat4(1.0f), ground) *
		                   glm::rotate(glm::mat4(1.0f), tree.rotation, glm::vec3(0.0f, 1.0f, 0.0f)) *
		                   glm::scale(glm::mat4(1.0f), glm::vec3(tree.widthScale, tree.heightScale, tree.widthScale));
		glm::vec3 low;
		glm::vec3 high;
		graphics::TransformBounds(world, model->boundsMin, model->boundsMax, low, high);
		if (!frustum.Intersects(low, high))
		{
			continue;
		}
		_models->Add(model->parts, world);
		++_treeCount;
	}
}

void LandView::CollectScenery(resources::ResourcesInterface& resources, const glm::mat4& viewProjection,
                              const glm::mat4& projection, glm::vec3 eye)
{
	_sceneryCount = 0;
	auto& cache = resources.GetScenery();
	const auto id = resources::ids::k_Scenery.value();
	if (!_models || !_showScenery || !cache.contains(id) || !cache[id])
	{
		return;
	}
	const auto& scenery = *cache[id];
	const auto& system = Locator::objectModels::value();
	const graphics::SceneryCamera camera {.viewProjection = viewProjection,
	                                      .eye = eye,
	                                      .projectionScale = projection[1][1],
	                                      .homogeneousDepth = bgfx::getCaps()->homogeneousDepth,
	                                      .lodBias = 1.0f,
	                                      .minimumScreenHeight = k_SceneryMinimumScreenHeight};
	_sceneryCuller.Collect(scenery, [&system](uint32_t model) { return system.SceneryModel(model); }, camera, _sceneryVisible);
	for (const auto index : _sceneryVisible)
	{
		const auto& instance = scenery.instances[index];
		_models->Add(system.SceneryModel(instance.model)->parts, instance.world);
	}
	_sceneryCount = _sceneryVisible.size();
}

void LandView::CollectPathPieces(const ecs::Registry& registry, const glm::mat4& viewProjection)
{
	_pieceCount = 0;
	if (!_models || !_showPathPieces)
	{
		return;
	}
	const auto frustum = graphics::Frustum::FromMatrix(viewProjection, bgfx::getCaps()->homogeneousDepth);
	const auto& models = Locator::objectModels::value();
	for (const auto& [entity, path, shape] : registry.View<const MapPath, const PathShape>(entt::exclude<Removed>).each())
	{
		if (shape.pieces.empty() || !frustum.Intersects(shape.low, shape.high))
		{
			continue;
		}
		for (const auto& piece : shape.pieces)
		{
			const auto* model =
			    models.RoadPieceModel(shape.roadType, static_cast<ecs::systems::RoadPiece>(piece.kind), piece.variant);
			if (model != nullptr)
			{
				_models->Add(model->parts, piece.world);
				++_pieceCount;
			}
		}
	}
}

void LandView::MakeRibbons(const ecs::Registry& registry, entt::entity selected)
{
	if (!_lines)
	{
		return;
	}
	const auto view = registry.View<const MapPath, const PathShape>(entt::exclude<Removed>);
	const RibbonKey key {.shapesMade = Locator::pathShapes::value().ShapesMade(),
	                     .selected = selected,
	                     .paths = static_cast<size_t>(std::ranges::distance(view.begin(), view.end())),
	                     .shown = _showPaths};
	if (_ribbonKey == key)
	{
		return;
	}
	_ribbonKey = key;
	_ribbon.clear();
	const auto* types = registry.Context().find<ecs::components::RoadTypes>();
	for (const auto& [entity, path, shape] : view.each())
	{
		if (!_showPaths || shape.curve.empty())
		{
			continue;
		}
		// The ribbon: the width of the road set on the land, in the colour of its group.
		const auto colour = static_cast<uint32_t>(RoadColour(registry, path.roadType));
		const bool knownType =
		    types != nullptr && path.roadType >= 0 && static_cast<size_t>(path.roadType) < types->shapes.size();
		const float halfWidth =
		    0.5f * (knownType ? std::max(types->shapes[static_cast<size_t>(path.roadType)].width, k_MinRibbonWidth)
		                      : k_MinRibbonWidth);
		const uint32_t ribbonColour = (colour & 0x00ffffffu) | (entity == selected ? k_SelectedRibbonAlpha : k_RibbonAlpha);
		for (size_t i = 0; i + 1 < shape.curve.size(); ++i)
		{
			const auto a = shape.curve[i] + glm::vec3(0.0f, k_RibbonLift, 0.0f);
			const auto b = shape.curve[i + 1] + glm::vec3(0.0f, k_RibbonLift, 0.0f);
			const auto sideA = shape.sides[i] * halfWidth;
			const auto sideB = shape.sides[i + 1] * halfWidth;
			const std::array<glm::vec3, 4> corners {a - sideA, a + sideA, b + sideB, b - sideB};
			for (const int corner : {0, 1, 2, 0, 2, 3})
			{
				_ribbon.push_back({.position = corners[static_cast<size_t>(corner)], .colour = ribbonColour});
			}
		}
	}
	_lines->SetSurface(_ribbon);
}

void LandView::CollectPaths(ecs::Registry& registry, const glm::mat4& viewProjection, glm::vec2 imageMin, glm::vec2 size,
                            std::optional<glm::vec2> pointer, const terrain::Heightfield* heights)
{
	_lineList.clear();
	_pointScreen.clear();
	_draftScreen.clear();
	_hoveredPath = entt::null;
	_hoveredPoint.reset();
	const auto selected = SelectedPathEntity(registry);
	if (!_showPaths)
	{
		MakeRibbons(registry, selected);
		return;
	}
	auto* targets = registry.Context().find<ScriptTargets>();
	const auto lift = [heights](glm::vec3 point) {
		if (heights != nullptr && heights->Contains(point.x, point.z))
		{
			point.y = std::max(point.y, heights->HeightAt(point.x, point.z));
		}
		point.y += k_PathLift;
		return point;
	};
	const auto frustum = graphics::Frustum::FromMatrix(viewProjection, bgfx::getCaps()->homogeneousDepth);
	const auto* types = registry.Context().find<ecs::components::RoadTypes>();
	float nearest = k_PathPixels;
	MakeRibbons(registry, selected);
	for (const auto& [entity, path, shape] : registry.View<const MapPath, const PathShape>(entt::exclude<Removed>).each())
	{
		if (shape.curve.empty() || !frustum.Intersects(shape.low, shape.high))
		{
			continue;
		}
		const bool isSelected = entity == selected;
		// A path whose box on the screen is far from the pointer is not under the pointer. Only the selected path and
		// an input script need the other values.
		auto testPointer = pointer;
		if (testPointer)
		{
			const auto rect = ProjectBoxToView(viewProjection, shape.low, shape.high, size);
			if (rect && (testPointer->x < rect->low.x - nearest || testPointer->y < rect->low.y - nearest ||
			             testPointer->x > rect->high.x + nearest || testPointer->y > rect->high.y + nearest))
			{
				testPointer.reset();
			}
		}
		if (!testPointer && !isSelected && targets == nullptr)
		{
			continue;
		}

		// The centre line of the selected path, and the hover test on the curve.
		std::optional<glm::vec2> previousScreen;
		glm::vec3 previous(0.0f);
		for (size_t i = 0; i < shape.curve.size(); ++i)
		{
			const auto world = shape.curve[i] + glm::vec3(0.0f, k_PathLift, 0.0f);
			const auto screen = testPointer ? ProjectToView(viewProjection, world, size) : std::nullopt;
			if (i > 0)
			{
				if (isSelected)
				{
					_lineList.push_back(
					    {.from = previous, .to = world, .colour = k_SelectedPathColour, .width = k_SelectedPathWidth});
				}
				if (screen && previousScreen)
				{
					const float distance = DistanceToSegment(*testPointer, *previousScreen, *screen);
					if (distance < nearest)
					{
						nearest = distance;
						_hoveredPath = entity;
					}
				}
			}
			previous = world;
			previousScreen = screen;
		}
		if (targets != nullptr)
		{
			if (const auto screen = ProjectToView(viewProjection, shape.curve[shape.curve.size() / 2], size); screen)
			{
				SetTarget(targets, std::format("path:{}", path.sourceIndex), imageMin + *screen);
			}
		}
		if (isSelected)
		{
			float nearestPoint = k_HandlePixels;
			for (size_t i = 0; i < path.points.size(); ++i)
			{
				auto screen = ProjectToView(viewProjection, lift(path.points[i]), size);
				if (screen && pointer)
				{
					const float distance = glm::length(*screen - *pointer);
					if (distance <= nearestPoint)
					{
						nearestPoint = distance;
						_hoveredPoint = i;
					}
				}
				if (screen)
				{
					*screen += imageMin;
					SetTarget(targets, std::format("path.point.{}", i), *screen);
				}
				_pointScreen.push_back(screen);
			}
		}
	}
	if (_hoveredPoint)
	{
		_hoveredPath = selected;
	}

	// The new path of the draw mode: its points and the line from the last point to the pointer.
	if (const auto* drawing = registry.Context().find<ecs::components::PathDrawing>(); drawing != nullptr && drawing->active)
	{
		const auto colour = static_cast<uint32_t>(RoadColour(registry, drawing->roadType)) | 0xff000000u;
		const bool knownType =
		    types != nullptr && drawing->roadType >= 0 && static_cast<size_t>(drawing->roadType) < types->shapes.size();
		const float stepSize = knownType ? types->shapes[static_cast<size_t>(drawing->roadType)].stepSize : 8.0f;
		auto curve = paths::SampleCurve(drawing->points, stepSize, k_PathStep);
		for (size_t i = 1; i < curve.size(); ++i)
		{
			_lineList.push_back({.from = lift(curve[i - 1].position),
			                     .to = lift(curve[i].position),
			                     .colour = colour,
			                     .width = k_SelectedPathWidth});
		}
		for (const auto& point : drawing->points)
		{
			if (const auto screen = ProjectToView(viewProjection, lift(point), size); screen)
			{
				_draftScreen.push_back(*screen + imageMin);
			}
		}
	}
}

LandView::Handle LandView::HandleAt(const GizmoShape& shape, glm::vec2 pointer) const
{
	if (glm::length(pointer - shape.centreOnScreen) <= k_HandlePixels * 1.25f)
	{
		return Handle::Free;
	}
	Handle best = Handle::None;
	float nearest = k_HandlePixels;
	if (shape.xEnd)
	{
		if (const float distance = DistanceToSegment(pointer, shape.centreOnScreen, *shape.xEnd); distance <= nearest)
		{
			nearest = distance;
			best = Handle::AxisX;
		}
	}
	if (shape.zEnd)
	{
		if (const float distance = DistanceToSegment(pointer, shape.centreOnScreen, *shape.zEnd); distance <= nearest)
		{
			best = Handle::AxisZ;
		}
	}
	if (best != Handle::None)
	{
		return best;
	}
	for (size_t i = 0; i + 1 < shape.ring.size(); ++i)
	{
		if (DistanceToSegment(pointer, shape.ring[i], shape.ring[i + 1]) <= k_HandlePixels)
		{
			return Handle::Turn;
		}
	}
	return Handle::None;
}

void LandView::DrawGizmo(const GizmoShape& shape) const
{
	auto& drawList = *ImGui::GetWindowDrawList();
	const auto hot = [this](Handle handle, ImU32 colour) {
		return (_activeHandle == handle || (_activeHandle == Handle::None && _hoveredHandle == handle)) ? k_HotColour : colour;
	};
	const auto toImVec = [](glm::vec2 point) { return ImVec2(point.x, point.y); };
	if (shape.ring.size() > 1)
	{
		std::vector<ImVec2> ring;
		ring.reserve(shape.ring.size());
		for (const auto point : shape.ring)
		{
			ring.push_back(toImVec(point));
		}
		drawList.AddPolyline(ring.data(), static_cast<int>(ring.size()), hot(Handle::Turn, k_RingColour), ImDrawFlags_None,
		                     2.5f);
	}
	const auto arrow = [&](const std::optional<glm::vec2>& end, Handle handle, ImU32 colour) {
		if (!end)
		{
			return;
		}
		const auto drawColour = hot(handle, colour);
		drawList.AddLine(toImVec(shape.centreOnScreen), toImVec(*end), drawColour, 3.0f);
		const glm::vec2 along = *end - shape.centreOnScreen;
		const float length = glm::length(along);
		if (length > 1.0f)
		{
			const glm::vec2 direction = along / length;
			const glm::vec2 side(-direction.y, direction.x);
			const glm::vec2 tip = *end + direction * 12.0f;
			drawList.AddTriangleFilled(toImVec(tip), toImVec(*end + side * 6.0f), toImVec(*end - side * 6.0f), drawColour);
		}
	};
	arrow(shape.xEnd, Handle::AxisX, k_AxisXColour);
	arrow(shape.zEnd, Handle::AxisZ, k_AxisZColour);
	drawList.AddCircleFilled(toImVec(shape.centreOnScreen), 6.0f, hot(Handle::Free, k_CentreColour));
	drawList.AddCircle(toImVec(shape.centreOnScreen), 6.0f, IM_COL32(20, 20, 20, 255), 0, 1.5f);
}

void LandView::BeginDrag(ecs::Registry& registry, const std::vector<entt::entity>& selection, const GizmoShape& shape,
                         const Ray& ray, bool vertical)
{
	_dragStart.clear();
	for (const auto entity : selection)
	{
		_dragStart.push_back({.entity = entity,
		                      .state = ecs::commands::Capture(registry, entity),
		                      .keepsHeight = KeepsHeight(registry.Get<MapObject>(entity).kind)});
	}
	_dragCentre = shape.centre;
	_vertical = vertical && _activeHandle == Handle::Free;
	if (_vertical)
	{
		const auto height = RayVerticalLineHeight(ray, _dragCentre);
		if (!height)
		{
			_activeHandle = Handle::None;
			return;
		}
		_dragAnchorHeight = *height;
	}
	else
	{
		const auto hit = RayPlaneY(ray, _dragCentre.y);
		if (!hit)
		{
			_activeHandle = Handle::None;
			return;
		}
		_dragAnchor = *hit;
	}
	_mergeKey = k_MergeKeyBase | ++_mergeCounter;
}

void LandView::UpdateDrag(ecs::Registry& registry, const Ray& ray, const terrain::Heightfield* heights)
{
	if (_dragStart.empty())
	{
		return;
	}
	const auto land = LandHeightAt(heights);
	const bool single = _dragStart.size() == 1;
	// An object that keeps a height keeps its height over the land.
	const auto follow = [&land](const DragStart& start, glm::vec3 position) {
		const auto& from = start.state.transform.position;
		if (start.keepsHeight)
		{
			const auto before = land(from.x, from.z);
			const auto after = land(position.x, position.z);
			if (before && after)
			{
				position.y = from.y + (*after - *before);
			}
		}
		return position;
	};

	std::vector<ecs::commands::ObjectChange> changes;
	changes.reserve(_dragStart.size());
	std::string verb = "Move";
	if (_activeHandle == Handle::Turn)
	{
		const auto hit = RayPlaneY(ray, _dragCentre.y);
		if (!hit)
		{
			return;
		}
		verb = "Turn";
		float delta = WrapSignedDegrees(AngleAroundY(*hit, _dragCentre) - AngleAroundY(_dragAnchor, _dragCentre));
		if (_snap && !single)
		{
			delta = Snap(delta, k_SnapDegrees);
		}
		for (const auto& start : _dragStart)
		{
			auto after = start.state;
			const float yaw = start.state.transform.rotation.y + delta;
			after.transform.rotation.y = _snap && single ? Snap(yaw, k_SnapDegrees) : yaw;
			if (!single)
			{
				after.transform.position = follow(start, RotateAboutY(start.state.transform.position, _dragCentre, delta));
			}
			changes.push_back(
			    {.entity = start.entity, .before = ecs::commands::Capture(registry, start.entity), .after = after});
		}
	}
	else if (_vertical)
	{
		const auto height = RayVerticalLineHeight(ray, _dragCentre);
		if (!height)
		{
			return;
		}
		float delta = *height - _dragAnchorHeight;
		if (_snap)
		{
			delta = Snap(delta, k_SnapMetres);
		}
		for (const auto& start : _dragStart)
		{
			auto after = start.state;
			if (start.keepsHeight)
			{
				after.transform.position.y += delta;
			}
			changes.push_back(
			    {.entity = start.entity, .before = ecs::commands::Capture(registry, start.entity), .after = after});
		}
	}
	else
	{
		const auto hit = RayPlaneY(ray, _dragCentre.y);
		if (!hit)
		{
			return;
		}
		glm::vec3 delta = *hit - _dragAnchor;
		delta.y = 0.0f;
		if (_activeHandle == Handle::AxisX)
		{
			delta.z = 0.0f;
		}
		if (_activeHandle == Handle::AxisZ)
		{
			delta.x = 0.0f;
		}
		if (_snap)
		{
			// One object goes on the grid; several objects move in steps of the grid.
			const glm::vec3 base = single ? _dragStart[0].state.transform.position : glm::vec3(0.0f);
			if (_activeHandle != Handle::AxisZ)
			{
				delta.x = Snap(base.x + delta.x, k_SnapMetres) - base.x;
			}
			if (_activeHandle != Handle::AxisX)
			{
				delta.z = Snap(base.z + delta.z, k_SnapMetres) - base.z;
			}
		}
		for (const auto& start : _dragStart)
		{
			auto after = start.state;
			after.transform.position = follow(start, start.state.transform.position + delta);
			changes.push_back(
			    {.entity = start.entity, .before = ecs::commands::Capture(registry, start.entity), .after = after});
		}
	}
	const auto count = changes.size();
	const auto description = count == 1 ? verb + " 1 object" : std::format("{} {} objects", verb, count);
	Locator::commandSystem::value().Execute(
	    std::make_unique<ecs::commands::ChangeObjects>(description, std::move(changes), _mergeKey));
}

std::optional<glm::vec3> LandView::PlacementPoint(const Ray& ray, const terrain::Heightfield* heights) const
{
	const auto land = LandHeightAt(heights);
	auto hit = heights != nullptr ? RayLand(ray, land, k_RayLength) : RayPlaneY(ray, 0.0f);
	if (hit && _snap)
	{
		hit->x = Snap(hit->x, k_SnapMetres);
		hit->z = Snap(hit->z, k_SnapMetres);
		hit->y = land(hit->x, hit->z).value_or(hit->y);
	}
	return hit;
}

void LandView::PlaceObject(ecs::Registry& registry, const Ray& ray, const terrain::Heightfield* heights)
{
	const auto* placement = registry.Context().find<Placement>();
	if (placement == nullptr || placement->name.empty())
	{
		return;
	}
	const auto hit = PlacementPoint(ray, heights);
	if (!hit)
	{
		_message = "Not placed: the pointer is not on the land.";
		return;
	}
	auto command = ecs::commands::MakeAddObject(MakeNewObject(*placement, *hit));
	if (!command)
	{
		_message = "Not placed: " + command.GetError().message;
		return;
	}
	const auto* added = command->get();
	auto& commands = Locator::commandSystem::value();
	commands.Execute(std::move(*command));
	commands.EndMerge();
	ClearSelection(registry);
	registry.Raw().clear<SelectedPath>();
	std::string name;
	for (const auto entity : added->Added())
	{
		registry.AssignOrReplace<Selected>(entity);
		name = registry.Get<MapObject>(entity).name;
	}
	_message = std::format("Placed {} at {:.1f}, {:.1f}, {:.1f}.", name, hit->x, hit->y, hit->z);
}

void LandView::CollectGhost(ecs::Registry& registry)
{
	for (const auto& [entity, ghost, model] : registry.View<const PlacementGhost, const ecs::components::ObjectModel>().each())
	{
		if (!ghost.visible)
		{
			continue;
		}
		const auto world = ecs::systems::ObjectMatrix(ghost.position, {0.0f, ghost.yaw, 0.0f}, glm::vec3(1.0f));
		if (_models && _showModels && !model.parts.empty())
		{
			for (const auto& part : model.parts)
			{
				_models->Add(part.model->parts, world * part.local, false);
			}
		}
		// A white marker shows where the object goes, also when it has no model.
		_markerList.push_back({.ground = ghost.position, .size = 1.0f, .colour = glm::vec4(1.0f, 1.0f, 1.0f, 0.8f)});
	}
}

void LandView::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, bool& open)
{
	if (!open)
	{
		return;
	}
	// The first layout fits a 1600 x 900 window: the 3D view right of the Map panel, so the two do not overlap.
	ImGui::SetNextWindowPos({540.0f, 140.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({480.0f, 750.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("3D view", &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImGui::End();
		return;
	}

	// The models of the objects load while the view is open.
	{
		const CpuScope scope(registry, "3d: model loads");
		Locator::objectModels::value().Update(registry, resources);
	}

	auto* targets = registry.Context().find<ScriptTargets>();
	auto& camera = CameraOf(registry);
	const auto* heights = LandHeights(registry);
	auto* landHeights = registry.Context().find<ecs::components::LandHeights>();
	// A new land resource is a new map: the texture gets all the heights. Edits of the land update only their samples.
	const void* source = heights != nullptr ? LandResource(resources) : nullptr;
	if (source != _landSource)
	{
		if (_land)
		{
			_land->SetLand(heights != nullptr ? *heights : terrain::Heightfield {});
			_land->SetMaterial(heights != nullptr ? LandMaterialOf(resources) : nullptr);
		}
		if (landHeights != nullptr)
		{
			landHeights->dirty = {};
		}
		_landSource = source;
		if (heights != nullptr && !camera.framed)
		{
			FrameLand(camera, *heights);
			camera.framed = true;
		}
	}

	if (landHeights != nullptr && !landHeights->dirty.Empty())
	{
		if (_land && heights != nullptr)
		{
			_land->UpdateLand(*heights, landHeights->dirty);
		}
		landHeights->dirty = {};
	}

	// The tool bar.
	if (ImGui::Button("Frame all") && heights != nullptr)
	{
		FrameLand(camera, *heights);
	}
	ImGui::SameLine();
	const auto selection = SelectedObjects(registry);
	const auto selectedPath = SelectedPathEntity(registry);
	ImGui::BeginDisabled(selection.empty() && selectedPath == entt::null);
	if (ImGui::Button("Frame selection"))
	{
		glm::vec3 low(std::numeric_limits<float>::max());
		glm::vec3 high(std::numeric_limits<float>::lowest());
		for (const auto entity : selection)
		{
			const auto position = GroundPoint(registry.Get<Transform>(entity).position, heights);
			low = glm::min(low, position);
			high = glm::max(high, position);
		}
		if (selection.empty())
		{
			for (const auto& point : registry.Get<MapPath>(selectedPath).points)
			{
				low = glm::min(low, point);
				high = glm::max(high, point);
			}
		}
		if (low.x <= high.x)
		{
			Frame(camera, low - glm::vec3(10.0f), high + glm::vec3(10.0f));
		}
	}
	SetItemTarget(targets, "3d.frame-selection");
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::Checkbox("Models", &_showModels);
	ImGui::SameLine();
	ImGui::Checkbox("Trees", &_showTrees);
	ImGui::SameLine();
	ImGui::Checkbox("Scenery", &_showScenery);
	ImGui::SameLine();
	ImGui::Checkbox("Paths", &_showPaths);
	ImGui::SameLine();
	ImGui::Checkbox("Path pieces", &_showPathPieces);
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Show the straight pieces of the road sets (fences, walls, roads) along the paths.");
	}
	ImGui::SameLine();
	ImGui::Checkbox("Snap", &_snap);
	SetItemTarget(targets, "3d.snap");
	if (ImGui::IsItemHovered())
	{
		ImGui::SetTooltip("Put positions on a %.1f m grid and turns in steps of %.0f degrees.",
		                  static_cast<double>(k_SnapMetres), static_cast<double>(k_SnapDegrees));
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(120.0f);
	ImGui::SliderFloat("##treeDistance", &_treeDistance, 50.0f, 1500.0f, "trees to %.0f m");
	ImGui::BeginDisabled(heights == nullptr);
	_sculpt.DrawSettings(targets);
	ImGui::EndDisabled();
	DrawNewPathControls(registry, Locator::commandSystem::value(), "3d");
	const auto* newPath = registry.Context().find<ecs::components::PathDrawing>();
	const bool drawingPath = newPath != nullptr && newPath->active;
	if (newPath != nullptr && !newPath->message.empty())
	{
		ImGui::SameLine();
		ImGui::TextUnformatted(newPath->message.c_str());
	}
	if (auto message = _sculpt.TakeMessage(); !message.empty())
	{
		_message = std::move(message);
	}
	const bool sculpting = _sculpt.Active();
	const auto stats = Locator::objectModels::value().GetStats();
	ImGui::TextDisabled("Right: turn. Middle: move. Wheel: zoom. W A S D Q E: fly. Drag the handles to move or turn the "
	                    "selection; shift and the middle handle: height. %zu patches. Models: %zu of %zu (%zu failed), "
	                    "%zu objects, %zu boxes, %zu trees, %zu of %zu scenery, %zu draws, %zu texture sets, %zu left "
	                    "out, %zu path lines, %zu path pieces.",
	                    _land ? _land->PatchCount() : 0, stats.ready, stats.requested, stats.failed, stats.objects, stats.boxes,
	                    _treeCount, _sceneryCount, stats.sceneryInstances, _models ? _models->DrawCount() : 0,
	                    _models ? _models->BindingCount() : 0, _models ? _models->SkippedDraws() : 0, _lineList.size(),
	                    _pieceCount);
	if (!_message.empty())
	{
		ImGui::TextUnformatted(_message.c_str());
	}
	if (!_land)
	{
		ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f},
		                   "This GPU cannot draw the land (see the log). The view shows the boxes only.");
	}
	else if (heights == nullptr)
	{
		ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f}, "No land is loaded (see the log). The boxes stand at height 0.");
	}

	const auto& io = ImGui::GetIO();
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const glm::ivec2 pixels(static_cast<int>(available.x * io.DisplayFramebufferScale.x),
	                        static_cast<int>(available.y * io.DisplayFramebufferScale.y));
	if (pixels.x < 8 || pixels.y < 8)
	{
		ImGui::End();
		return;
	}
	if (_post)
	{
		_post->Resize(pixels);
	}
	else
	{
		_target.Resize(pixels);
	}
	const float aspect = available.x / available.y;

	// Keep the near and far planes around the land, so that the depth has precision where the land is.
	camera.nearPlane = std::max(0.5f, camera.distance * 0.002f);

	const auto viewMatrix = ViewMatrix(camera);
	const auto projection = ProjectionMatrix(camera, aspect, bgfx::getCaps()->homogeneousDepth);
	const auto viewProjection = projection * viewMatrix;
	const glm::vec3 eye = EyePosition(camera);

	// The light of the game at the time of day of the Lighting panel.
	{
		const CpuScope scope(registry, "3d: light and sky");
		Locator::lighting::value().Update(registry, resources, eye.y);
		UpdateSky(resources, registry.Context().get<ecs::components::SceneLighting>());
	}
	const auto& lighting = registry.Context().get<ecs::components::SceneLighting>();

	// The views: the shadow map, the sky, then the scene, then the post-processing passes, then the overlays.
	const bgfx::ViewId shadowView = _view;
	const bgfx::ViewId skyView = _view + 1;
	const bgfx::ViewId sceneView = _view + 2;
	const auto sceneFrameBuffer = _post ? _post->SceneFrameBuffer() : _target.FrameBuffer();
	const auto width = static_cast<uint16_t>(pixels.x);
	const auto height = static_cast<uint16_t>(pixels.y);
	bgfx::setViewName(skyView, "Sky");
	bgfx::setViewFrameBuffer(skyView, sceneFrameBuffer);
	bgfx::setViewRect(skyView, 0, 0, width, height);
	bgfx::setViewClear(skyView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, k_SkyColour, 1.0f, 0);
	bgfx::setViewTransform(skyView, nullptr, nullptr);
	bgfx::touch(skyView);
	if (_sky && lighting.sky)
	{
		_sky->Draw(skyView, viewProjection, eye, lighting.skySunsetBlend, lighting.skyNightBlend, lighting.skyRotation);
	}
	bgfx::setViewName(sceneView, "3D view");
	bgfx::setViewFrameBuffer(sceneView, sceneFrameBuffer);
	bgfx::setViewRect(sceneView, 0, 0, width, height);
	bgfx::setViewClear(sceneView, BGFX_CLEAR_NONE);
	bgfx::setViewTransform(sceneView, glm::value_ptr(viewMatrix), glm::value_ptr(projection));
	bgfx::touch(sceneView);

	graphics::SceneLight light {.sunDirection = lighting.toLight,
	                            .lightColour = lighting.lightColour,
	                            .shadowStrength = lighting.shadowStrength,
	                            .ambient = {},
	                            .fogColour = lighting.fogColour,
	                            .fogDensity = lighting.fogDensity,
	                            .eye = eye,
	                            .viewForward = glm::normalize(camera.focus - eye),
	                            .reflectionIntensity = lighting.reflectionIntensity,
	                            .reflection = _sky ? _sky->Reflection() : bgfx::TextureHandle BGFX_INVALID_HANDLE,
	                            .time = static_cast<float>(ImGui::GetTime())};
	for (size_t i = 0; i < light.ambient.size(); ++i)
	{
		const auto& coefficient = lighting.ambient.coefficients[i];
		light.ambient[i] = {coefficient[0], coefficient[1], coefficient[2]};
	}

	// The sun casts shadows on the part of the view up to the shadow distance of the game.
	std::optional<graphics::ShadowView> shadow;
	if (_shadowMap)
	{
		light.shadowMap = _shadowMap->Texture();
		const float energy = lighting.lightColour.x + lighting.lightColour.y + lighting.lightColour.z;
		if (lighting.shadows && energy > 0.0f && lighting.toLight.y > 0.02f)
		{
			const float tanHalfHeight = std::tan(glm::radians(camera.fieldOfView) * 0.5f);
			const graphics::ShadowCamera shadowCamera {.eye = eye,
			                                           .forward = light.viewForward,
			                                           .tanHalfWidth = tanHalfHeight * aspect,
			                                           .tanHalfHeight = tanHalfHeight,
			                                           .nearPlane = camera.nearPlane,
			                                           .shadowDistance = k_ShadowDistance};
			const auto* caps = bgfx::getCaps();
			shadow = graphics::FitShadowView(shadowCamera, lighting.toLight, _shadowMap->Size(), k_ShadowCasterReach,
			                                 caps->homogeneousDepth, caps->originBottomLeft);
			_shadowMap->SetView(shadowView, *shadow);
			light.worldToShadow = shadow->worldToMap;
			light.shadowTexel = 1.0f / static_cast<float>(_shadowMap->Size());
			light.shadowTexelMetres = shadow->texelMetres;
			light.shadowBias = 1.5f * shadow->texelMetres / (2.0f * shadow->radius + k_ShadowCasterReach);
		}
	}
	if (_land)
	{
		const CpuScope scope(registry, "3d: land");
		_land->Draw(sceneView, viewProjection, light);
		if (shadow)
		{
			_land->DrawShadows(shadowView);
		}
	}
	if (_models)
	{
		_models->Begin();
	}
	{
		// The shapes of the paths follow the edits of the paths and of the land.
		const CpuScope scope(registry, "3d: path shapes");
		Locator::pathShapes::value().Update(registry, Locator::objectModels::value());
	}
	{
		const CpuScope scope(registry, "3d: objects");
		CollectObjects(registry, camera.distance, viewProjection, light.eye);
		CollectPathPieces(registry, viewProjection);
		CollectGhost(registry);
	}
	{
		const CpuScope scope(registry, "3d: trees");
		CollectTrees(registry, resources, heights, viewProjection, light.eye);
	}
	{
		const CpuScope scope(registry, "3d: scenery");
		CollectScenery(resources, viewProjection, projection, light.eye);
	}
	if (_models)
	{
		const CpuScope scope(registry, "3d: model draws");
		_models->Draw(sceneView, light);
		if (shadow)
		{
			_models->DrawShadows(shadowView, shadow->centre, shadow->radius);
		}
		if (_models->SkippedDraws() > 0 && !_skipLogged)
		{
			_skipLogged = true;
			spdlog::warn("the 3D view left out {} model draws: {} draws, {} instances, {} texture pairs in the frame",
			             _models->SkippedDraws(), _models->DrawCount(), _models->InstanceCount(), _models->BindingCount());
		}
	}
	_markers.Draw(sceneView, _markerList, light);

	// The post-processing turns the HDR colour of the scene into the colour of the screen. The overlays draw after it.
	bgfx::ViewId overlayView = sceneView;
	if (_post)
	{
		overlayView = _post->Apply(sceneView + 1, PostSettingsOf(lighting));
		bgfx::setViewName(overlayView, "3D view overlays");
		bgfx::setViewFrameBuffer(overlayView, _post->OutputFrameBuffer());
		bgfx::setViewRect(overlayView, 0, 0, width, height);
		bgfx::setViewClear(overlayView, BGFX_CLEAR_NONE);
		bgfx::setViewTransform(overlayView, glm::value_ptr(viewMatrix), glm::value_ptr(projection));
		bgfx::touch(overlayView);
	}
	// The water keeps the light and the colours of the screen that it had before the editor read the light of the
	// game, so it draws after the post-processing, against the depth of the scene.
	light.waterFogDistance = std::max(camera.distance * 3.0f, 900.0f);
	if (_land)
	{
		_land->DrawSea(overlayView, light);
	}
	if (_models)
	{
		_models->DrawWater(overlayView, light);
	}

	// The texture of a frame buffer starts at the bottom on OpenGL.
	const bool flip = bgfx::getCaps()->originBottomLeft;
	const ImVec2 imageMin = ImGui::GetCursorScreenPos();
	ImGui::Image(graphics::ImGuiRenderer::ToTextureId(_post ? _post->Output() : _target.Colour()), available,
	             {0.0f, flip ? 1.0f : 0.0f}, {1.0f, flip ? 0.0f : 1.0f});
	// A button on the image takes the mouse, so that a drag in the view does not move the window.
	ImGui::SetCursorScreenPos(imageMin);
	ImGui::InvisibleButton("##view", available,
	                       ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
	                           ImGuiButtonFlags_MouseButtonMiddle);
	const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
	const glm::vec2 origin(imageMin.x, imageMin.y);
	const glm::vec2 size(available.x, available.y);
	const glm::vec2 pointer(io.MousePos.x - imageMin.x, io.MousePos.y - imageMin.y);
	SetTarget(targets, "3d.view", origin + size * 0.5f);

	// The paths: lines on the land, and the path and the point under the pointer.
	const CpuScope pathScope(registry, "3d: path lines");
	CollectPaths(registry, viewProjection, origin, size, hovered ? std::optional<glm::vec2>(pointer) : std::nullopt, heights);
	if (_lines)
	{
		const float metresPerPixel = 2.0f * std::tan(glm::radians(camera.fieldOfView) * 0.5f) / size.y;
		_lines->DrawSurface(overlayView, true);
		_lines->Draw(overlayView, _lineList, light.eye, metresPerPixel, true);
	}
	auto& drawList = *ImGui::GetWindowDrawList();
	drawList.PushClipRect(imageMin, {imageMin.x + available.x, imageMin.y + available.y}, true);
	for (const auto& point : _draftScreen)
	{
		drawList.AddRectFilled({point.x - 4.0f, point.y - 4.0f}, {point.x + 4.0f, point.y + 4.0f}, k_HotColour);
	}
	for (size_t i = 0; i < _pointScreen.size(); ++i)
	{
		if (const auto& point = _pointScreen[i]; point)
		{
			const bool hot = (_hoveredPoint && *_hoveredPoint == i) || (_selectedPoint && *_selectedPoint == i);
			const float half = hot ? 5.0f : 3.5f;
			drawList.AddRectFilled({point->x - half, point->y - half}, {point->x + half, point->y + half},
			                       hot ? k_HotColour : k_PointColour);
		}
	}

	// The move and turn tool on the selection.
	if (!registry.Context().contains<Placement>())
	{
		registry.Context().emplace<Placement>();
	}
	auto& placement = registry.Context().get<Placement>();
	const bool placing = !placement.name.empty();
	std::optional<GizmoShape> shape;
	if (!selection.empty() && !placing && !sculpting)
	{
		glm::vec3 centre(0.0f);
		for (const auto entity : selection)
		{
			centre += GroundPoint(registry.Get<Transform>(entity).position, heights);
		}
		centre /= static_cast<float>(selection.size());
		if (const auto onScreen = ProjectToView(viewProjection, centre, size); onScreen)
		{
			GizmoShape gizmo {.centre = centre,
			                  .length = glm::length(light.eye - centre) * k_GizmoScreenSize,
			                  .centreOnScreen = origin + *onScreen,
			                  .xEnd = std::nullopt,
			                  .zEnd = std::nullopt,
			                  .ring = {}};
			const auto project = [&](glm::vec3 world) -> std::optional<glm::vec2> {
				const auto point = ProjectToView(viewProjection, world, size);
				return point ? std::optional<glm::vec2>(origin + *point) : std::nullopt;
			};
			gizmo.xEnd = project(centre + glm::vec3(gizmo.length, 0.0f, 0.0f));
			gizmo.zEnd = project(centre + glm::vec3(0.0f, 0.0f, gizmo.length));
			const float radius = gizmo.length * k_RingRadius;
			for (int i = 0; i <= k_RingSegments; ++i)
			{
				const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(k_RingSegments);
				const auto point = project(centre + glm::vec3(std::sin(angle) * radius, 0.0f, std::cos(angle) * radius));
				if (!point)
				{
					gizmo.ring.clear();
					break;
				}
				gizmo.ring.push_back(*point);
			}
			shape = std::move(gizmo);
		}
	}
	if (shape)
	{
		if (_activeHandle == Handle::None)
		{
			_hoveredHandle = hovered ? HandleAt(*shape, origin + pointer) : Handle::None;
		}
		DrawGizmo(*shape);
		SetTarget(targets, "gizmo.centre", shape->centreOnScreen);
		if (shape->xEnd)
		{
			SetTarget(targets, "gizmo.x", glm::mix(shape->centreOnScreen, *shape->xEnd, 0.75f));
		}
		if (shape->zEnd)
		{
			SetTarget(targets, "gizmo.z", glm::mix(shape->centreOnScreen, *shape->zEnd, 0.75f));
		}
		for (size_t i = 0; i + 1 < shape->ring.size(); i += k_RingSegments / 8)
		{
			SetTarget(targets, std::format("gizmo.ring.{}", i * 360 / k_RingSegments), shape->ring[i]);
		}
	}
	else
	{
		_hoveredHandle = Handle::None;
	}
	_sculpt.DrawRing(drawList, registry, viewProjection, origin, size);
	drawList.PopClipRect();

	// The camera.
	if (hovered && io.MouseWheel != 0.0f)
	{
		Zoom(camera, io.MouseWheel);
	}
	if (hovered || ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
	{
		if (ImGui::IsMouseDown(ImGuiMouseButton_Right) && ImGui::IsWindowFocused())
		{
			Orbit(camera, io.MouseDelta.x * k_OrbitDegreesPerPixel, io.MouseDelta.y * k_OrbitDegreesPerPixel);
		}
		if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) && ImGui::IsWindowFocused())
		{
			Pan(camera, {io.MouseDelta.x / available.y, io.MouseDelta.y / available.y});
		}
	}
	if (ImGui::IsWindowFocused() && !io.WantTextInput)
	{
		glm::vec3 fly(0.0f);
		fly.x += ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f;
		fly.x -= ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f;
		fly.y += ImGui::IsKeyDown(ImGuiKey_D) ? 1.0f : 0.0f;
		fly.y -= ImGui::IsKeyDown(ImGuiKey_A) ? 1.0f : 0.0f;
		fly.z += ImGui::IsKeyDown(ImGuiKey_E) ? 1.0f : 0.0f;
		fly.z -= ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0f : 0.0f;
		if (fly != glm::vec3(0.0f))
		{
			const float speed = camera.distance * k_FlySpeedPerDistance * (io.KeyShift ? k_FastFly : 1.0f);
			Fly(camera, fly * speed * io.DeltaTime);
		}
		if (placing && ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			placement.name.clear();
		}
		PathDrawingKeys(registry, Locator::commandSystem::value());
	}

	// Picks: the nearest box under the pointer.
	const glm::vec2 viewPoint(pointer.x / size.x * 2.0f - 1.0f, 1.0f - pointer.y / size.y * 2.0f);
	const auto ray = ViewRay(camera, viewPoint, aspect);
	UpdatePlacementGhost(registry, placing && !sculpting ? &placement : nullptr,
	                     placing && !sculpting && hovered ? PlacementPoint(ray, heights) : std::nullopt);
	entt::entity hoveredEntity = entt::null;
	const bool onHandle = _hoveredHandle != Handle::None || _activeHandle != Handle::None || _hoveredPoint.has_value();
	if (hovered && !onHandle && !sculpting)
	{
		float nearest = std::numeric_limits<float>::max();
		for (const auto& pick : _picks)
		{
			const float distance = RayBoxDistance(ray, pick.low, pick.high);
			if (distance >= 0.0f && distance < nearest)
			{
				nearest = distance;
				hoveredEntity = pick.entity;
			}
		}
		if (hoveredEntity != entt::null)
		{
			const auto& object = registry.Get<MapObject>(hoveredEntity);
			ImGui::SetTooltip("%s\n%s", object.name.c_str(), std::string(ecs::components::ToString(object.kind)).c_str());
		}
		else if (_hoveredPath != entt::null)
		{
			const auto& path = registry.Get<MapPath>(_hoveredPath);
			ImGui::SetTooltip("Path %d\n%s", path.sourceIndex, RoadTypeName(registry, path.roadType).c_str());
		}
	}

	// The left button: paint the land, place, drag a handle or a path point, or select.
	auto& commands = Locator::commandSystem::value();
	_sculpt.Update(registry, ray, hovered, io.DeltaTime, io.KeyShift);
	if (sculpting || _sculpt.Painting())
	{
		ImGui::End();
		return;
	}
	if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
	{
		_dragged = false;
		_clickUsed = false;
		if (drawingPath)
		{
			if (const auto point = PlacementPoint(ray, heights); point)
			{
				AddDrawingPoint(registry, {point->x, point->z});
			}
			_clickUsed = true;
		}
		else if (placing)
		{
			PlaceObject(registry, ray, heights);
			_clickUsed = true;
		}
		else if (shape && _hoveredHandle != Handle::None)
		{
			_activeHandle = _hoveredHandle;
			BeginDrag(registry, selection, *shape, ray, io.KeyShift);
			_clickUsed = true;
		}
		else if (_hoveredPoint)
		{
			_selectedPoint = _hoveredPoint;
			_movingPoint = true;
			_mergeKey = k_MergeKeyBase | ++_mergeCounter;
			_clickUsed = true;
		}
	}
	if (ImGui::IsMouseDragging(ImGuiMouseButton_Left))
	{
		_dragged = true;
	}
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && _dragged)
	{
		if (_activeHandle != Handle::None)
		{
			UpdateDrag(registry, ray, heights);
		}
		const auto pathEntity = SelectedPathEntity(registry);
		if (_movingPoint && pathEntity != entt::null && _selectedPoint &&
		    *_selectedPoint < registry.Get<MapPath>(pathEntity).points.size())
		{
			const auto land = LandHeightAt(heights);
			auto hit = heights != nullptr ? RayLand(ray, land, k_RayLength) : std::nullopt;
			if (!hit)
			{
				hit = RayPlaneY(ray, registry.Get<MapPath>(pathEntity).points[*_selectedPoint].y);
			}
			if (hit)
			{
				const glm::vec2 ground =
				    _snap ? glm::vec2(Snap(hit->x, k_SnapMetres), Snap(hit->z, k_SnapMetres)) : glm::vec2(hit->x, hit->z);
				const ecs::commands::LandHeight landHeight = [land](glm::vec2 point) { return land(point.x, point.y); };
				if (auto move =
				        ecs::commands::MakeMovePathPoint(registry, pathEntity, *_selectedPoint, ground, landHeight, _mergeKey);
				    move)
				{
					commands.Execute(std::move(*move));
				}
				else
				{
					_message = "Not moved: " + move.GetError().message;
				}
			}
		}
	}
	if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		if (_activeHandle != Handle::None || _movingPoint)
		{
			commands.EndMerge();
			_activeHandle = Handle::None;
			_movingPoint = false;
			_dragStart.clear();
		}
		else if (hovered && !_dragged && !_clickUsed)
		{
			if (hoveredEntity != entt::null)
			{
				registry.Raw().clear<SelectedPath>();
				_selectedPoint.reset();
				if (io.KeyShift)
				{
					if (registry.Has<Selected>(hoveredEntity))
					{
						registry.Remove<Selected>(hoveredEntity);
					}
					else
					{
						registry.Assign<Selected>(hoveredEntity);
					}
				}
				else
				{
					ClearSelection(registry);
					registry.Assign<Selected>(hoveredEntity);
				}
			}
			else if (_hoveredPath != entt::null)
			{
				ClearSelection(registry);
				registry.Raw().clear<SelectedPath>();
				registry.Assign<SelectedPath>(_hoveredPath);
				_selectedPoint.reset();
				_message =
				    std::format("Selected a path: {}.", RoadTypeName(registry, registry.Get<MapPath>(_hoveredPath).roadType));
			}
			else if (!io.KeyShift)
			{
				ClearSelection(registry);
				registry.Raw().clear<SelectedPath>();
				_selectedPoint.reset();
			}
		}
		_clickUsed = false;
	}
	ImGui::End();
}

} // namespace moa::editor
