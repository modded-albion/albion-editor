/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <imgui.h>

#include "PathLayer.h"

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::editor
{

/// The colour of the region of a district (0xAABBGGRR, as ImGui packs it), with this alpha. Each row of the region
/// table has its own colour. A district with no region row is grey.
[[nodiscard]] ImU32 RegionColour(const ecs::Registry& registry, entt::entity district, uint8_t alpha);

/// The fills of the districts on the Map panel: each district in the colour of its region, with the name of the region
/// in the district. The fills come from the districts, the vertices, the edges and the region rows. The layer keeps
/// the fills and their triangles from frame to frame, and makes them again only when that data or the view changes.
class RegionFills
{
public:
	/// Draw the fills and the names. Call before the borders are drawn.
	void Draw(const ecs::Registry& registry, ImDrawList& drawList, const MapView& view);

private:
	struct Fill
	{
		std::vector<glm::vec2> corners; ///< The corners of the district in world coordinates (x, z), in order.
		ImU32 colour = 0;
		std::string label;
		glm::vec2 middle {0.0f};
		size_t firstVertex = 0; ///< The triangles of the fill in the lists below.
		size_t vertexCount = 0;
		size_t firstIndex = 0;
		size_t indexCount = 0;
	};

	/// Make the fills from the registry.
	void MakeFills(const ecs::Registry& registry);
	/// Make the triangles of the fills for the view, with the anti-aliasing of the draw list.
	void MakeTriangles(const ImDrawList& drawList, const MapView& view);

	std::vector<Fill> _fills;
	uint64_t _dataKey = 0; ///< A hash of the data that the fills come from; 0 before the first fills.
	/// The triangles of all the fills for one view; the indices start at 0 for each fill.
	std::vector<ImDrawVert> _vertices;
	std::vector<ImDrawIdx> _indices;
	uint64_t _triangleKey = 0;
};

/// The draw mode for a new district on the Map panel, while the registry context has a `DistrictDrawing`. A click adds
/// a corner; a corner near a district vertex takes the position of the vertex. A click on the first corner or Enter
/// adds the district with a command. Backspace removes the last corner, and Escape stops the draw mode.
///
/// Draw the corners and take the input of the canvas. Return true while the draw mode is on: the Map panel then does
/// not select or move objects.
bool EditDistrictDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, ImDrawList& drawList,
                         const MapView& view, ImVec2 pointer, bool hovered, bool clicked, bool keys);

} // namespace moa::editor
