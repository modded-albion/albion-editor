/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <entt/entity/entity.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "ECS/Commands/Commands.h"
#include "ECS/Components/ObjectModel.h"
#include "Editor/CameraControl.h"
#include "Graphics/LineRenderer.h"
#include "Graphics/ModelRenderer.h"
#include "Graphics/PostProcess.h"
#include "Graphics/RenderTarget.h"
#include "Graphics/SceneRenderers.h"
#include "Graphics/SceneryCulling.h"
#include "Graphics/ShadowMap.h"
#include "Graphics/SkyRenderer.h"
#include "LandSculpt.h"

namespace moa::ecs
{
class Registry;
namespace components
{
struct SceneLighting;
} // namespace components
} // namespace moa::ecs

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::editor
{

/// A 3D view of the land, the map objects and the paths, in an ImGui window. The right button turns the camera, the
/// middle button moves it across the view, and the wheel zooms. W, A, S, D, Q and E fly while the window has the focus.
/// A click selects an object or a path; shift and click adds or removes an object. The selection is the same as in the
/// 2D map and the Inspector.
///
/// The selected objects get handles: drag the middle to move them on the land, an arrow to move them along x or z,
/// and the ring to turn them. Shift and a drag of the middle changes the height of the objects that keep a height.
/// The snap puts positions on a 0.5 m grid and turns in steps of 15 degrees. A drag is one command of the history. The
/// points of the selected path are handles too. When the Place panel has a decoration, a click on the land places a
/// new one. On a GPU that cannot draw the land, the view shows the boxes of the objects only.
class LandView
{
public:
	/// The views that the 3D view uses from its first view: the shadow map, the sky, the scene, the post-processing and
	/// the overlays.
	static constexpr bgfx::ViewId k_ViewCount = 4 + graphics::PostProcess::k_MaxViews;

	/// Return an empty value when the GPU cannot draw the boxes. The log gets the reason. The view uses the views from
	/// `view` to `view + k_ViewCount - 1`.
	[[nodiscard]] static std::optional<LandView> Create(bgfx::ViewId view);

	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, bool& open);

private:
	LandView(bgfx::ViewId view, std::optional<graphics::LandRenderer> land, graphics::MarkerRenderer markers,
	         std::optional<graphics::ModelRenderer> models, std::optional<graphics::LineRenderer> lines);

	/// The parts of the move and turn tool.
	enum class Handle : uint8_t
	{
		None,
		Free,  ///< The middle: move on the land, or change the height with shift.
		AxisX, ///< Move along x.
		AxisZ, ///< Move along z.
		Turn,  ///< The ring: turn about the y axis.
	};

	/// The screen geometry of the move and turn tool in this frame, in window pixels.
	struct GizmoShape
	{
		glm::vec3 centre {0.0f};
		float length = 1.0f; ///< The length of the arrows in metres.
		glm::vec2 centreOnScreen {0.0f};
		std::optional<glm::vec2> xEnd;
		std::optional<glm::vec2> zEnd;
		std::vector<glm::vec2> ring;
	};

	/// The state of an object when a drag started.
	struct DragStart
	{
		entt::entity entity;
		ecs::commands::ObjectState state;
		bool keepsHeight;
	};

	/// Put the skyboxes and the reflection cubemaps of the game on the GPU when the light of the game changes, and
	/// blend the reflection for the time of day.
	void UpdateSky(resources::ResourcesInterface& resources, const ecs::components::SceneLighting& lighting);
	/// Add the straight pieces of the paths that the camera sees to the model renderer.
	void CollectPathPieces(const ecs::Registry& registry, const glm::mat4& viewProjection);
	/// Make the ribbons of the paths on the GPU again when the shapes, the selection or the number of paths changed.
	void MakeRibbons(const ecs::Registry& registry, entt::entity selected);
	/// Make the lines of the paths, and find the path and the point under the pointer.
	void CollectPaths(ecs::Registry& registry, const glm::mat4& viewProjection, glm::vec2 imageMin, glm::vec2 size,
	                  std::optional<glm::vec2> pointer, const terrain::Heightfield* heights);

	/// Return the handle under the pointer.
	[[nodiscard]] Handle HandleAt(const GizmoShape& shape, glm::vec2 pointer) const;

	/// Draw the move and turn tool over the image.
	void DrawGizmo(const GizmoShape& shape) const;

	/// Start a drag of the handle: keep the state of each selected object.
	void BeginDrag(ecs::Registry& registry, const std::vector<entt::entity>& selection, const GizmoShape& shape, const Ray& ray,
	               bool vertical);

	/// Set the objects of the drag to their places for the pointer, with one command that joins the others of the drag.
	void UpdateDrag(ecs::Registry& registry, const Ray& ray, const terrain::Heightfield* heights);

	/// Return the point where the ray meets the land, on the grid when the snap is on.
	[[nodiscard]] std::optional<glm::vec3> PlacementPoint(const Ray& ray, const terrain::Heightfield* heights) const;

	/// Place a new object of the Place panel where the ray meets the land.
	void PlaceObject(ecs::Registry& registry, const Ray& ray, const terrain::Heightfield* heights);

	/// Add the model of the object that the Place panel picked, at its place under the pointer.
	void CollectGhost(ecs::Registry& registry);

	/// Give each map object that is not deleted a model or a box. Remember the bounds of each object for picks.
	void CollectObjects(ecs::Registry& registry, float eyeDistance, const glm::mat4& viewProjection, glm::vec3 eye);

	/// Add the trees of the land near the eye to the model renderer.
	/// Leave out the trees that the start map removed.
	void CollectTrees(const ecs::Registry& registry, resources::ResourcesInterface& resources,
	                  const terrain::Heightfield* heights, const glm::mat4& viewProjection, glm::vec3 eye);
	/// Add the scenery instances that the camera sees, at the level of detail of their LOD groups.
	void CollectScenery(resources::ResourcesInterface& resources, const glm::mat4& viewProjection, const glm::mat4& projection,
	                    glm::vec3 eye);

	/// The bounds of an object in world space, for picks.
	struct Pick
	{
		entt::entity entity;
		glm::vec3 low;
		glm::vec3 high;
	};

	/// An object with a model in the view, before the draw budget.
	struct Candidate
	{
		entt::entity entity;
		const ecs::components::ObjectModel* model;
		glm::mat4 world;
		glm::vec3 low;
		glm::vec3 high;
		float distance;
	};

	bgfx::ViewId _view;
	std::optional<graphics::LandRenderer> _land; ///< Empty when the GPU cannot draw the land.
	graphics::MarkerRenderer _markers;
	std::optional<graphics::ModelRenderer> _models; ///< Empty when the GPU cannot draw models; the view shows boxes.
	std::optional<graphics::LineRenderer> _lines;   ///< Empty when the line shaders do not load; no paths show.
	bool _showModels = true;
	bool _showTrees = true;
	bool _showScenery = true;
	float _treeDistance = 250.0f;
	graphics::RenderTarget _target; ///< The frame buffer when the GPU has no post-processing.
	std::optional<graphics::PostProcess> _post;
	std::optional<graphics::SkyRenderer> _sky;
	std::optional<graphics::ShadowMap> _shadowMap;
	const void* _lightingSource = nullptr; ///< The light resource that the sky renderer shows.
	const void* _landSource = nullptr;     ///< The land resource that the land renderer shows.
	std::vector<graphics::Marker> _markerList;
	std::vector<Pick> _picks;
	std::vector<Candidate> _candidates;
	size_t _treeCount = 0;
	size_t _sceneryCount = 0; ///< The scenery instances that the last frame drew.
	bool _skipLogged = false; ///< The log has a frame that left draws out.
	graphics::SceneryCuller _sceneryCuller;
	std::vector<uint32_t> _sceneryVisible;
	bool _dragged = false; ///< The left button moved after the press, so the release is not a click.

	bool _snap = true;
	bool _showPaths = true;
	bool _showPathPieces = true;
	size_t _pieceCount = 0; ///< The path pieces that the last frame drew.
	LandSculpt _sculpt;
	std::string _message; ///< The result of the last action, under the tool bar.
	uint64_t _mergeCounter = 0;
	uint64_t _mergeKey = 0; ///< The frames of one drag join into one command with this key.

	Handle _hoveredHandle = Handle::None;
	Handle _activeHandle = Handle::None;
	bool _vertical = false; ///< The drag changes the height, not the ground position.
	std::vector<DragStart> _dragStart;
	glm::vec3 _dragCentre {0.0f};
	glm::vec3 _dragAnchor {0.0f}; ///< The point under the pointer when the drag started.
	float _dragAnchorHeight = 0.0f;

	std::vector<graphics::LineSegment> _lineList;
	std::vector<graphics::SurfaceVertex> _ribbon; ///< The ribbons of the paths on the land, three corners for each triangle.
	/// The shapes, the selected path and the number of paths that made the ribbons on the GPU. The view makes the
	/// ribbons again when one of them changes.
	struct RibbonKey
	{
		uint64_t shapesMade = 0;
		entt::entity selected = entt::null;
		size_t paths = 0;
		bool shown = false;
		bool operator==(const RibbonKey&) const = default;
	};
	std::optional<RibbonKey> _ribbonKey;
	std::vector<glm::vec2> _draftScreen; ///< The points of the new path of the draw mode, in window pixels.
	std::vector<glm::vec2> _pathScreen;  ///< The points of the lines of one path on the screen, for the hover test.
	entt::entity _hoveredPath = entt::null;
	std::optional<size_t> _hoveredPoint; ///< A point of the selected path under the pointer.
	std::optional<size_t> _selectedPoint;
	std::vector<std::optional<glm::vec2>> _pointScreen; ///< The points of the selected path in window pixels.
	bool _movingPoint = false;
	bool _clickUsed = false; ///< The press of the left button started a drag or placed an object; it is not a click.
};

} // namespace moa::editor
