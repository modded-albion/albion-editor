/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PlacePanel.h"

#include <cctype>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>

#include <glm/vec2.hpp>
#include <imgui.h>

#include "ECS/Components/Placement.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "Editor/Placing.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::Placement;
using gamestate::ObjectKind;

[[nodiscard]] bool Contains(std::string_view text, std::string_view part)
{
	return std::ranges::search(text, part, [](char a, char b) {
		       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	       }).begin() != text.end();
}

/// The kinds that the panel shows, in the order of its tabs. The first item shows all kinds.
constexpr std::array k_Kinds {
    ObjectKind::Building,  ObjectKind::Decoration,  ObjectKind::NamedPoint,    ObjectKind::Grotesque,
    ObjectKind::WildBlock, ObjectKind::TreasurePit, ObjectKind::TreasureChest, ObjectKind::Farm,
};
} // namespace

void PlacePanel::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({1340.0f, 40.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({250.0f, 360.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Place", &open))
	{
		ImGui::End();
		return;
	}

	namespace ids = resources::ids;
	auto& catalogues = resources.GetObjectCatalogues();
	if (!catalogues.contains(ids::k_ObjectCatalogue.value()) || !catalogues[ids::k_ObjectCatalogue.value()])
	{
		ImGui::TextDisabled("No objects: the game data is not loaded.");
		ImGui::End();
		return;
	}
	const auto& catalogue = *catalogues[ids::k_ObjectCatalogue.value()];

	auto& context = registry.Context();
	auto* placement = context.find<Placement>();
	if (placement == nullptr)
	{
		placement = &context.emplace<Placement>();
	}
	auto* targets = context.find<ecs::components::ScriptTargets>();

	if (placement->name.empty())
	{
		ImGui::TextWrapped("Click an object, then click on the land in the 3D view to place it.");
	}
	else
	{
		ImGui::TextWrapped("Placing %s: click on the land in the 3D view. Escape stops.", placement->label.c_str());
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::SliderFloat("##turn", &placement->yaw, 0.0f, 360.0f, "turn %.0f degrees");
	}

	// The kind filter: all kinds, or one kind.
	const auto kindLabel = [](int index) {
		return index < 0 ? std::string("All kinds") : std::string(gamestate::ToString(k_Kinds[static_cast<size_t>(index)]));
	};
	ImGui::SetNextItemWidth(-1.0f);
	if (ImGui::BeginCombo("##kind", kindLabel(_kind).c_str()))
	{
		for (int index = -1; index < static_cast<int>(k_Kinds.size()); ++index)
		{
			const auto kind = index < 0 ? std::optional<ObjectKind> {} : std::optional(k_Kinds[static_cast<size_t>(index)]);
			const auto count = std::ranges::count_if(
			    catalogue.entries, [&](const gamestate::CatalogueEntry& entry) { return !kind || entry.kind == *kind; });
			if (ImGui::Selectable(std::format("{} ({})", kindLabel(index), count).c_str(), _kind == index))
			{
				_kind = index;
			}
		}
		ImGui::EndCombo();
	}
	const auto keepTarget = [targets](const char* name) {
		if (targets != nullptr)
		{
			const auto low = ImGui::GetItemRectMin();
			const auto high = ImGui::GetItemRectMax();
			targets->points.insert_or_assign(name, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
		}
	};
	const auto& style = ImGui::GetStyle();
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("Clear").x - style.FramePadding.x * 2.0f -
	                        style.ItemSpacing.x);
	ImGui::InputTextWithHint("##filter", "Search", _filter.data(), _filter.size());
	keepTarget("place.search");
	ImGui::SameLine();
	if (ImGui::Button("Clear"))
	{
		_filter.fill(0);
	}
	keepTarget("place.clear");
	const std::string_view filter(_filter.data());

	if (&catalogue != _shownCatalogue || _kind != _shownKind || filter != _shownFilter)
	{
		_shownCatalogue = &catalogue;
		_shownKind = _kind;
		_shownFilter = filter;
		_shown.clear();
		for (size_t i = 0; i < catalogue.entries.size(); ++i)
		{
			const auto& entry = catalogue.entries[i];
			if (_kind >= 0 && entry.kind != k_Kinds[static_cast<size_t>(_kind)])
			{
				continue;
			}
			if (!filter.empty() && !Contains(entry.displayName, filter) && !Contains(entry.name, filter) &&
			    !Contains(entry.group, filter))
			{
				continue;
			}
			_shown.push_back(i);
		}
	}

	if (ImGui::BeginChild("objects"))
	{
		// Only the rows in the view get widgets, so the cost of a frame does not grow with the catalogue.
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(_shown.size()));
		while (clipper.Step())
		{
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			{
				const auto& entry = catalogue.entries[_shown[static_cast<size_t>(row)]];
				const auto key = PlacementKey(entry);
				const bool picked = placement->name == key;
				ImGui::PushID(key.c_str());
				if (ImGui::Selectable(entry.displayName.c_str(), picked))
				{
					if (picked)
					{
						placement->name.clear();
					}
					else
					{
						Pick(*placement, entry);
					}
				}
				ImGui::PopID();
				if (targets != nullptr && ImGui::IsItemVisible())
				{
					const auto low = ImGui::GetItemRectMin();
					const auto high = ImGui::GetItemRectMax();
					// Input scripts click an item by the record name of a decoration, or by the key of the item.
					const auto target = entry.kind == ObjectKind::Decoration ? "place:" + entry.name : "place:" + key;
					targets->points.insert_or_assign(target, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
				}
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%s\n%s, %s", entry.name.empty() ? "(a new name)" : entry.name.c_str(),
					                  std::string(gamestate::ToString(entry.kind)).c_str(), entry.group.c_str());
				}
				ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(entry.group.c_str()).x);
				ImGui::TextDisabled("%s", entry.group.c_str());
			}
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

} // namespace moa::editor
