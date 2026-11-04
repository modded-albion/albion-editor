/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "RegionLayer.h"

#include <cstddef>

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/geometric.hpp>

#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::DistrictDrawing;
using ecs::components::DistrictPolygon;
using ecs::components::DistrictVertex;
using ecs::components::RegionRow;
using ecs::components::Removed;

/// The colours of the regions, without alpha. Neighbours in the table get different hues.
constexpr std::array<ImU32, 12> k_RegionColours {
    IM_COL32(230, 25, 75, 0),  IM_COL32(60, 180, 75, 0),   IM_COL32(255, 225, 25, 0), IM_COL32(0, 130, 200, 0),
    IM_COL32(245, 130, 48, 0), IM_COL32(145, 30, 180, 0),  IM_COL32(70, 240, 240, 0), IM_COL32(240, 50, 230, 0),
    IM_COL32(210, 245, 60, 0), IM_COL32(250, 190, 212, 0), IM_COL32(0, 128, 128, 0),  IM_COL32(170, 110, 40, 0),
};
constexpr ImU32 k_NoRegionColour = IM_COL32(128, 128, 128, 0);
constexpr uint8_t k_FillAlpha = 70;
constexpr ImU32 k_LabelColour = IM_COL32(255, 255, 255, 220);
constexpr ImU32 k_CornerColour = IM_COL32(255, 200, 60, 255);
constexpr ImU32 k_NewBorderColour = IM_COL32(255, 200, 60, 200);
/// A click nearer than this to a vertex or to the first corner takes its position, in pixels.
constexpr float k_SnapPixels = 7.0f;
constexpr float k_CornerSize = 3.5f;

[[nodiscard]] float ScreenDistance(ImVec2 a, ImVec2 b)
{
	return glm::length(glm::vec2 {a.x - b.x, a.y - b.y});
}

/// The ground position of the pointer, or the position of the district vertex under it.
[[nodiscard]] glm::vec2 SnappedPosition(const ecs::Registry& registry, const MapView& view, ImVec2 pointer)
{
	auto best = k_SnapPixels;
	auto position = view.ToWorld(pointer);
	for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
	{
		if (const auto distance = ScreenDistance(view.ToScreen(vertex.position.x, vertex.position.y), pointer); distance < best)
		{
			best = distance;
			position = vertex.position;
		}
	}
	return position;
}

void Finish(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, DistrictDrawing& drawing,
            const MapView& view)
{
	auto command = ecs::commands::MakeAddDistrict(registry, drawing.corners, k_SnapPixels / view.pixelsPerMetre, drawing.name,
	                                              drawing.addRegionRow);
	if (!command)
	{
		drawing.message = "Not added: " + command.GetError().message;
		return;
	}
	// The district is the last entity of the command.
	const auto district = (*command)->After().back().entity;
	commands.Execute(std::move(*command));
	commands.EndMerge();
	registry.Raw().clear<ecs::components::SelectedDistrict>();
	registry.Raw().clear<ecs::components::SelectedVertex>();
	registry.Raw().clear<ecs::components::SelectedRegion>();
	registry.Assign<ecs::components::SelectedDistrict>(district);
	if (const auto row = ecs::commands::RegionOfDistrict(registry, drawing.name); row != entt::null)
	{
		registry.Assign<ecs::components::SelectedRegion>(row);
	}
	drawing.message = std::format("Added the district {}.", drawing.name);
	drawing.corners.clear();
	drawing.active = false;
}
} // namespace

ImU32 RegionColour(const ecs::Registry& registry, entt::entity district, uint8_t alpha)
{
	const auto* polygon = registry.TryGet<DistrictPolygon>(district);
	auto colour = k_NoRegionColour;
	if (polygon != nullptr)
	{
		if (const auto row = ecs::commands::RegionOfDistrict(registry, polygon->name); row != entt::null)
		{
			const auto& region = registry.Get<RegionRow>(row);
			// An added row has no index in the table, so its entity chooses the colour.
			const auto index =
			    region.sourceIndex >= 0 ? static_cast<size_t>(region.sourceIndex) : static_cast<size_t>(entt::to_entity(row));
			colour = k_RegionColours.at(index % k_RegionColours.size());
		}
	}
	return colour | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
}

namespace
{
/// Add a value to a hash (FNV-1a over the bytes of the value).
template <typename Value>
void HashInto(uint64_t& hash, const Value& value)
{
	const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
	for (size_t i = 0; i < sizeof(Value); ++i)
	{
		hash = (hash ^ bytes[i]) * 0x100000001b3ull;
	}
}

void HashText(uint64_t& hash, std::string_view text)
{
	HashInto(hash, text.size());
	for (const char c : text)
	{
		HashInto(hash, c);
	}
}
} // namespace

void RegionFills::MakeFills(const ecs::Registry& registry)
{
	_fills.clear();
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		const auto loop = ecs::commands::DistrictLoop(registry, entity);
		if (loop.empty())
		{
			continue;
		}
		Fill fill;
		glm::vec2 sum {0.0f};
		for (const auto vertex : loop)
		{
			const auto& position = registry.Get<DistrictVertex>(vertex).position;
			fill.corners.push_back(position);
			sum += position;
		}
		fill.middle = sum / static_cast<float>(loop.size());
		fill.colour = RegionColour(registry, entity, k_FillAlpha);
		// The name of the region, or the id of the district if it has no region row.
		fill.label = polygon.name;
		if (const auto row = ecs::commands::RegionOfDistrict(registry, polygon.name); row != entt::null)
		{
			fill.label = registry.Get<RegionRow>(row).value.name + " (" + polygon.name + ")";
		}
		_fills.push_back(std::move(fill));
	}
}

void RegionFills::MakeTriangles(const ImDrawList& drawList, const MapView& view)
{
	_vertices.clear();
	_indices.clear();
	// ImGui makes the triangles (and the anti-aliased edges) in a draw list of its own; the layer keeps a copy.
	ImDrawList scratch(drawList._Data);
	scratch._ResetForNewFrame();
	scratch.Flags = drawList.Flags;
	scratch._FringeScale = drawList._FringeScale;
	scratch.PushClipRectFullScreen();
	scratch.PushTexture(drawList._CmdHeader.TexRef);
	std::vector<ImVec2> points;
	for (auto& fill : _fills)
	{
		points.clear();
		for (const auto& corner : fill.corners)
		{
			points.push_back(view.ToScreen(corner.x, corner.y));
		}
		const auto firstVertex = scratch.VtxBuffer.Size;
		const auto firstIndex = scratch.IdxBuffer.Size;
		const auto base = scratch._VtxCurrentIdx;
		scratch.AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), fill.colour);
		fill.firstVertex = _vertices.size();
		fill.firstIndex = _indices.size();
		fill.vertexCount = static_cast<size_t>(scratch.VtxBuffer.Size - firstVertex);
		fill.indexCount = static_cast<size_t>(scratch.IdxBuffer.Size - firstIndex);
		_vertices.insert(_vertices.end(), scratch.VtxBuffer.begin() + firstVertex, scratch.VtxBuffer.end());
		for (int i = firstIndex; i < scratch.IdxBuffer.Size; ++i)
		{
			_indices.push_back(static_cast<ImDrawIdx>(scratch.IdxBuffer[i] - base));
		}
	}
}

void RegionFills::Draw(const ecs::Registry& registry, ImDrawList& drawList, const MapView& view)
{
	// The key of the data: the districts, their edges and vertices, and the region rows.
	uint64_t dataKey = 0xcbf29ce484222325ull;
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		HashInto(dataKey, entity);
		HashText(dataKey, polygon.name);
		for (const auto edge : polygon.edges)
		{
			HashInto(dataKey, edge);
		}
	}
	for (const auto& [entity, edge] : registry.View<const ecs::components::DistrictEdge>(entt::exclude<Removed>).each())
	{
		HashInto(dataKey, entity);
		HashInto(dataKey, edge.vertex1);
		HashInto(dataKey, edge.vertex2);
	}
	for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
	{
		HashInto(dataKey, entity);
		HashInto(dataKey, vertex.position);
	}
	for (const auto& [entity, row] : registry.View<const RegionRow>(entt::exclude<Removed>).each())
	{
		HashInto(dataKey, entity);
		HashInto(dataKey, row.sourceIndex);
		HashText(dataKey, row.value.districtId);
		HashText(dataKey, row.value.name);
	}
	dataKey = dataKey == 0 ? 1 : dataKey;
	if (dataKey != _dataKey)
	{
		_dataKey = dataKey;
		_triangleKey = 0;
		MakeFills(registry);
	}

	// The key of the triangles: the data, the view, and the white pixel and the anti-aliasing of the draw list.
	uint64_t triangleKey = dataKey;
	HashInto(triangleKey, view.middle);
	HashInto(triangleKey, view.center);
	HashInto(triangleKey, view.pixelsPerMetre);
	HashInto(triangleKey, ImGui::GetFontTexUvWhitePixel());
	HashInto(triangleKey, drawList.Flags);
	triangleKey = triangleKey == 0 ? 1 : triangleKey;
	if (triangleKey != _triangleKey)
	{
		_triangleKey = triangleKey;
		MakeTriangles(drawList, view);
	}

	for (const auto& fill : _fills)
	{
		if (fill.vertexCount > 0)
		{
			drawList.PrimReserve(static_cast<int>(fill.indexCount), static_cast<int>(fill.vertexCount));
			const auto base = drawList._VtxCurrentIdx;
			std::copy_n(_vertices.begin() + static_cast<std::ptrdiff_t>(fill.firstVertex), fill.vertexCount,
			            drawList._VtxWritePtr);
			for (size_t i = 0; i < fill.indexCount; ++i)
			{
				drawList._IdxWritePtr[i] = static_cast<ImDrawIdx>(_indices[fill.firstIndex + i] + base);
			}
			drawList._VtxWritePtr += fill.vertexCount;
			drawList._IdxWritePtr += fill.indexCount;
			drawList._VtxCurrentIdx += static_cast<unsigned int>(fill.vertexCount);
		}
		const auto screen = view.ToScreen(fill.middle.x, fill.middle.y);
		const auto size = ImGui::CalcTextSize(fill.label.c_str());
		drawList.AddText({screen.x - size.x * 0.5f, screen.y - size.y * 0.5f}, k_LabelColour, fill.label.c_str());
	}
}

bool EditDistrictDrawing(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, ImDrawList& drawList,
                         const MapView& view, ImVec2 pointer, bool hovered, bool clicked, bool keys)
{
	auto* drawing = registry.Context().find<DistrictDrawing>();
	if (drawing == nullptr || !drawing->active)
	{
		return false;
	}
	if (auto* targets = registry.Context().find<ecs::components::ScriptTargets>(); targets != nullptr)
	{
		// An input script finds the screen position of a ground position from these two points.
		const auto origin = view.ToScreen(0.0f, 0.0f);
		const auto unit = view.ToScreen(100.0f, 100.0f);
		targets->points.insert_or_assign("map.ground:0,0", glm::vec2 {origin.x, origin.y});
		targets->points.insert_or_assign("map.ground:100,100", glm::vec2 {unit.x, unit.y});
	}

	// The corners, the border so far, and the next edge to the pointer.
	std::vector<ImVec2> screen;
	for (const auto& corner : drawing->corners)
	{
		screen.push_back(view.ToScreen(corner.x, corner.y));
	}
	if (screen.size() > 1)
	{
		drawList.AddPolyline(screen.data(), static_cast<int>(screen.size()), k_NewBorderColour, ImDrawFlags_None, 2.0f);
	}
	if (!screen.empty() && hovered)
	{
		const auto next = SnappedPosition(registry, view, pointer);
		drawList.AddLine(screen.back(), view.ToScreen(next.x, next.y), k_NewBorderColour, 1.0f);
	}
	for (size_t i = 0; i < screen.size(); ++i)
	{
		const auto size = i == 0 ? k_CornerSize + 2.0f : k_CornerSize;
		drawList.AddRectFilled({screen[i].x - size, screen[i].y - size}, {screen[i].x + size, screen[i].y + size},
		                       k_CornerColour);
	}

	if (clicked && hovered)
	{
		if (drawing->corners.size() >= 3 && ScreenDistance(screen.front(), pointer) < k_SnapPixels)
		{
			Finish(registry, commands, *drawing, view);
			return true;
		}
		drawing->corners.push_back(SnappedPosition(registry, view, pointer));
		drawing->message =
		    std::format("{} corners. Click the first corner or press Enter to add the district.", drawing->corners.size());
	}
	if (keys)
	{
		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			drawing->corners.clear();
			drawing->active = false;
			drawing->message = "Stopped the new district.";
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Backspace) && !drawing->corners.empty())
		{
			drawing->corners.pop_back();
		}
		else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
		{
			Finish(registry, commands, *drawing, view);
		}
	}
	return true;
}

} // namespace moa::editor
