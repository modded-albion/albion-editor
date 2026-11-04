/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "RegionPanel.h"

#include <cctype>
#include <charconv>
#include <cstdint>

#include <algorithm>
#include <format>
#include <memory>
#include <string_view>
#include <tuple>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>
#include <moa/maparser/Script.h>
#include <spdlog/spdlog.h>

#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "Editor/TableStatements.h"
#include "RegionLayer.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::DistrictDrawing;
using ecs::components::DistrictPolygon;
using ecs::components::FlowScript;
using ecs::components::RegionRow;
using ecs::components::Removed;
using ecs::components::ScriptText;
using ecs::components::SelectedDistrict;
using ecs::components::SelectedRegion;
using ecs::components::SelectedVertex;

constexpr size_t k_MaxListedReferences = 40;

void KeepTarget(ecs::components::ScriptTargets* targets, std::string name)
{
	if (targets != nullptr && ImGui::IsItemVisible())
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(std::move(name), glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

/// The order of the district ids: the text before the number, then the number (`District2` before `District10`).
[[nodiscard]] std::tuple<std::string, int, std::string> NaturalKey(const std::string& id)
{
	const auto digits = id.find_last_not_of("0123456789") + 1;
	int number = -1;
	if (digits < id.size())
	{
		std::from_chars(id.data() + digits, id.data() + id.size(), number);
	}
	return {id.substr(0, digits), number, id};
}

[[nodiscard]] entt::entity Selected(ecs::Registry& registry)
{
	for (const auto entity : registry.View<SelectedRegion>())
	{
		if (registry.Valid(entity) && !registry.Has<Removed>(entity))
		{
			return entity;
		}
	}
	return entt::null;
}

[[nodiscard]] entt::entity SelectedDistrictEntity(ecs::Registry& registry)
{
	for (const auto entity : registry.View<SelectedDistrict>())
	{
		if (registry.Valid(entity) && !registry.Has<Removed>(entity))
		{
			return entity;
		}
	}
	return entt::null;
}

/// Select a region row and its district.
void Select(ecs::Registry& registry, entt::entity row, entt::entity district)
{
	registry.Raw().clear<SelectedRegion>();
	registry.Raw().clear<SelectedDistrict>();
	registry.Raw().clear<SelectedVertex>();
	if (row != entt::null)
	{
		registry.Assign<SelectedRegion>(row);
	}
	if (district != entt::null)
	{
		registry.Assign<SelectedDistrict>(district);
	}
}

/// The district ids that are free: the first `District<n>` that no district has.
[[nodiscard]] std::string FreeDistrictName(const ecs::Registry& registry)
{
	for (int number = 1;; ++number)
	{
		auto name = std::format("District{}", number);
		if (ecs::commands::DistrictNamed(registry, name) == entt::null)
		{
			return name;
		}
	}
}

/// The names of the sections of the region unlock script: from the text in the registry if the user opened it, or
/// else from the original text in the cache.
[[nodiscard]] std::vector<std::string> UnlockSections(ecs::Registry& registry, resources::ResourcesInterface& resources)
{
	std::vector<std::string> names;
	for (const auto& [entity, script] : registry.View<const FlowScript>().each())
	{
		if (script.path != resources::ids::k_RegionUnlockScript)
		{
			continue;
		}
		if (const auto* text = registry.TryGet<ScriptText>(entity); text != nullptr)
		{
			for (const auto& section : text->script.sections)
			{
				names.push_back(section.name);
			}
			return names;
		}
		const auto original = resources.GetFlowScripts()[resources::ids::FlowScriptId(script.path)];
		if (original)
		{
			for (const auto& section : maparser::ParseScript(original->text).sections)
			{
				names.push_back(section.name);
			}
		}
		return names;
	}
	return names;
}

/// Return true if a section name of the list matches the unlock script name as the game finds it.
[[nodiscard]] bool HasSection(const std::vector<std::string>& sections, std::string_view name)
{
	return std::ranges::any_of(sections,
	                           [&](const std::string& section) { return section == name || section.ends_with(name); });
}
} // namespace

void RegionPanel::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources,
                       ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open, bool& showScripts)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({540.0f, 120.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({1050.0f, 600.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Regions", &open))
	{
		ImGui::End();
		return;
	}
	if (registry.View<const RegionRow>().empty())
	{
		ImGui::TextDisabled("No region table: the game data is not loaded, or its ReactDistrictTable does not read.");
		ImGui::End();
		return;
	}
	ImGui::TextDisabled("The regions are game data for all maps (ReactDistrictTable). A region row names the district "
	                    "with the same id.");

	// A district that the user selects on the map selects its region row.
	if (const auto district = SelectedDistrictEntity(registry); district != entt::null)
	{
		const auto row = ecs::commands::RegionOfDistrict(registry, registry.Get<DistrictPolygon>(district).name);
		if (row != Selected(registry))
		{
			registry.Raw().clear<SelectedRegion>();
			if (row != entt::null)
			{
				registry.Assign<SelectedRegion>(row);
			}
		}
	}

	if (ImGui::BeginChild("list", {560.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
	{
		DrawList(registry);
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("details"))
	{
		const auto row = Selected(registry);
		if (row != entt::null)
		{
			DrawRegion(registry, resources, commands, status, showScripts, row);
		}
		const auto selectedDistrict = SelectedDistrictEntity(registry);
		if (selectedDistrict != entt::null)
		{
			DrawDistrict(registry, resources, commands, status, selectedDistrict);
		}
		if (row == entt::null && selectedDistrict == entt::null)
		{
			ImGui::TextDisabled("Click a region to change it.");
		}
		ImGui::SeparatorText("New district");
		DrawNewDistrict(registry);
	}
	ImGui::EndChild();
	ImGui::End();
}

void RegionPanel::DrawList(ecs::Registry& registry)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	std::vector<entt::entity> rows;
	for (const auto& [entity, row] : registry.View<const RegionRow>(entt::exclude<Removed>).each())
	{
		rows.push_back(entity);
	}
	std::ranges::sort(rows, {},
	                  [&](entt::entity entity) { return NaturalKey(registry.Get<RegionRow>(entity).value.districtId); });
	// The districts with no region row follow the rows.
	std::vector<entt::entity> orphans;
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		if (ecs::commands::RegionOfDistrict(registry, polygon.name) == entt::null)
		{
			orphans.push_back(entity);
		}
	}
	const auto selectedRow = Selected(registry);
	const auto selectedDistrict = SelectedDistrictEntity(registry);

	constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY;
	if (!ImGui::BeginTable("regions", 6, k_Flags))
	{
		return;
	}
	ImGui::TableSetupScrollFreeze(0, 1);
	ImGui::TableSetupColumn("District", ImGuiTableColumnFlags_WidthFixed, 120.0f);
	ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("Map");
	ImGui::TableSetupColumn("Locked");
	ImGui::TableSetupColumn("Cost");
	ImGui::TableSetupColumn("Unlock script");
	ImGui::TableHeadersRow();
	for (const auto entity : rows)
	{
		const auto& region = registry.Get<RegionRow>(entity).value;
		const auto polygon = ecs::commands::DistrictNamed(registry, region.districtId);
		ImGui::PushID(static_cast<int>(entt::to_integral(entity)));
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		const auto colour = polygon != entt::null ? RegionColour(registry, polygon, 255) : IM_COL32(60, 60, 60, 255);
		const auto corner = ImGui::GetCursorScreenPos();
		const auto height = ImGui::GetTextLineHeight();
		ImGui::GetWindowDrawList()->AddRectFilled({corner.x, corner.y + 2.0f},
		                                          {corner.x + height - 4.0f, corner.y + height - 2.0f}, colour);
		ImGui::Dummy({height - 2.0f, height});
		ImGui::SameLine();
		if (ImGui::Selectable(region.districtId.c_str(), entity == selectedRow, ImGuiSelectableFlags_SpanAllColumns))
		{
			Select(registry, entity, polygon);
		}
		KeepTarget(targets, "region:" + region.districtId);
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(region.name.c_str());
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(polygon != entt::null ? "yes" : "no");
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(region.locked ? "yes" : "no");
		ImGui::TableNextColumn();
		ImGui::Text("%d", region.moneyCost);
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(region.unlockScript.c_str());
		ImGui::PopID();
	}
	for (const auto entity : orphans)
	{
		const auto& polygon = registry.Get<DistrictPolygon>(entity);
		ImGui::PushID(static_cast<int>(entt::to_integral(entity)));
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		if (ImGui::Selectable(polygon.name.c_str(), entity == selectedDistrict && selectedRow == entt::null,
		                      ImGuiSelectableFlags_SpanAllColumns))
		{
			Select(registry, entt::null, entity);
		}
		KeepTarget(targets, "region:" + polygon.name);
		ImGui::TableNextColumn();
		ImGui::TextDisabled("(no region row)");
		ImGui::TableNextColumn();
		ImGui::TextUnformatted("yes");
		ImGui::PopID();
	}
	ImGui::EndTable();
}

void RegionPanel::DrawRegion(ecs::Registry& registry, resources::ResourcesInterface& resources,
                             ecs::systems::CommandSystemInterface& commands, std::string& status, bool& showScripts,
                             entt::entity row)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& region = registry.Get<RegionRow>(row);
	ImGui::SeparatorText(std::format("Region {}", region.value.districtId).c_str());
	ImGui::TextDisabled("Record %s%s", region.value.id.c_str(), region.sourceIndex < 0 ? " (new row)" : "");

	auto edited = region.value;
	bool changed = false;
	bool endMerge = false;
	uint8_t fieldId = 0;
	const auto track = [&](bool widgetChanged, uint8_t id, std::string_view target) {
		if (widgetChanged)
		{
			changed = true;
			fieldId = id;
		}
		endMerge = endMerge || ImGui::IsItemDeactivatedAfterEdit();
		KeepTarget(targets, "region.field:" + std::string(target));
	};
	constexpr float k_LabelWidth = -150.0f;
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputText("District id", &edited.districtId), 1, "m_districtID");
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputText("Name", &edited.name), 2, "m_districtName");
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputText("Manufactures", &edited.manufactures), 3, "m_districtManufactures");
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputInt("Money cost", &edited.moneyCost), 4, "m_moneyCost");
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputInt("Legacy gem cost", &edited.legacyGemCost), 5, "m_legacyGemCost");
	track(ImGui::Checkbox("Locked at the start", &edited.locked), 6, "m_isDistrictLocked");
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputText("Image name", &edited.imageName), 7, "m_imageName");

	// The unlock script is a section of the region unlock flow script.
	const auto sections = UnlockSections(registry, resources);
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputText("Unlock script", &edited.unlockScript), 8, "m_regionUnlockScript");
	ImGui::SameLine();
	if (ImGui::BeginCombo("##sections", nullptr, ImGuiComboFlags_NoPreview))
	{
		for (const auto& section : sections)
		{
			if (ImGui::Selectable(section.c_str(), section == edited.unlockScript))
			{
				edited.unlockScript = section;
				changed = true;
				fieldId = 8;
				endMerge = true;
			}
		}
		ImGui::EndCombo();
	}
	KeepTarget(targets, "region.sections");
	const auto script = region.value.unlockScript;
	const auto trimmed = std::string_view(script).substr(0, script.find_last_not_of(" \t") + 1);
	if (!trimmed.empty())
	{
		if (ImGui::SmallButton("Open the unlock script"))
		{
			registry.Context().insert_or_assign(ecs::components::ScriptSectionRequest {
			    .path = std::string(resources::ids::k_RegionUnlockScript), .section = std::string(trimmed)});
			showScripts = true;
		}
		KeepTarget(targets, "region.script");
		if (!sections.empty() && !HasSection(sections, trimmed))
		{
			ImGui::SameLine();
			ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f}, "The unlock script has no section '%s'.",
			                   std::string(trimmed).c_str());
		}
	}
	else
	{
		ImGui::TextDisabled("No unlock script: the unlock dialog shows no rewards.");
	}
	ImGui::SetNextItemWidth(k_LabelWidth);
	track(ImGui::InputTextMultiline("Flavour text", &edited.flavourText, {0.0f, ImGui::GetTextLineHeight() * 3.0f}), 9,
	      "m_districtFlavourText");
	if (ecs::commands::DistrictNamed(registry, region.value.districtId) == entt::null)
	{
		ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f}, "No district on the map has the id '%s'.",
		                   region.value.districtId.c_str());
	}

	DrawTableLinks(registry, commands, status, showScripts, row);

	if (changed)
	{
		const auto mergeKey = (static_cast<uint64_t>(entt::to_integral(row)) << 8u) | fieldId;
		if (auto command = ecs::commands::MakeSetRegion(registry, row, std::move(edited), mergeKey); command)
		{
			commands.Execute(std::move(*command));
			// The district of the new id becomes the selected district.
			Select(registry, row, ecs::commands::DistrictNamed(registry, registry.Get<RegionRow>(row).value.districtId));
		}
		else
		{
			status = command.GetError().message;
		}
	}
	if (endMerge)
	{
		commands.EndMerge();
	}
}

void RegionPanel::DrawTableLinks(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                                 bool& showScripts, entt::entity row)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	ImGui::SeparatorText("Gifts and decisions that name this region");
	const auto links = FindRegionLinks(registry, registry.Get<RegionRow>(row).value);
	if (links.empty())
	{
		ImGui::TextDisabled("No field of the game tables names this region. A gift unlocks a region with "
		                    "UnlockRegion(id) in its power.");
		return;
	}
	std::vector<std::string> regionIds;
	for (const auto& [entity, other] : registry.View<const RegionRow>(entt::exclude<ecs::components::Removed>).each())
	{
		regionIds.push_back(other.value.districtId);
	}
	std::ranges::sort(regionIds, {}, [](const std::string& id) { return std::pair(id.size(), id); });
	// One block for each link: the field, then the call, the region and the button that shows the field.
	for (size_t i = 0; i < links.size(); ++i)
	{
		const auto& link = links[i];
		const auto& field = registry.Get<ecs::components::TableStatement>(link.entity);
		const auto& text = registry.Get<ecs::components::TableStatementText>(link.entity);
		const auto current = std::string(link.argument.id.In(text.text));
		ImGui::PushID(static_cast<int>(i));
		ImGui::TextWrapped("%s . %s . %s", field.table.c_str(), field.rowName.c_str(), field.key.c_str());
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", text.text.c_str());
		}
		ImGui::Indent();
		if (link.argument.unlocks)
		{
			ImGui::TextUnformatted("UnlockRegion: unlocks");
		}
		else if (link.argument.function == "Unlock")
		{
			ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f}, "Unlock: does nothing");
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("Unlock sets a flag. To unlock the region, the call must be UnlockRegion.");
			}
		}
		else
		{
			ImGui::Text("%s: names it", link.argument.function.c_str());
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(130.0f);
		if (ImGui::BeginCombo("##region", current.c_str(), ImGuiComboFlags_HeightLargest))
		{
			for (const auto& id : regionIds)
			{
				if (ImGui::Selectable(id.c_str(), id == current) && id != current)
				{
					if (auto command = MakeSetLinkRegion(registry, link, id); command)
					{
						commands.Execute(std::move(*command));
					}
					else
					{
						status = command.GetError().message;
					}
				}
				KeepTarget(targets, std::format("region.link.choice:{}", id));
			}
			ImGui::EndCombo();
		}
		KeepTarget(targets, std::format("region.link:{}", i + 1));
		ImGui::SameLine();
		if (ImGui::SmallButton("Show"))
		{
			registry.Context().insert_or_assign(ecs::components::TableStatementRequest {.entity = link.entity});
			showScripts = true;
		}
		KeepTarget(targets, std::format("region.link.show:{}", i + 1));
		ImGui::Unindent();
		ImGui::PopID();
	}
}

void RegionPanel::DrawDistrict(ecs::Registry& registry, resources::ResourcesInterface& resources,
                               ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity district)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& polygon = registry.Get<DistrictPolygon>(district);
	ImGui::SeparatorText(std::format("District {}", polygon.name).c_str());
	ImGui::TextDisabled("%zu edges%s. Change the corners and the name with Edit districts on the Map panel.",
	                    polygon.edges.size(), polygon.sourceIndex < 0 ? ", new" : "");
	if (_referencesOf != district)
	{
		_references.clear();
		_confirmDelete = false;
		_referencesOf = entt::null;
	}
	if (ImGui::Button("Find what names or uses it"))
	{
		FindReferences(registry, resources, district);
		_confirmDelete = false;
	}
	KeepTarget(targets, "region.references");
	ImGui::SameLine();
	const auto remove = [&] {
		if (auto command = ecs::commands::MakeDeleteDistrict(registry, district); command)
		{
			commands.Execute(std::move(*command));
			commands.EndMerge();
			status = std::format("Deleted the district {}.", polygon.name);
			_references.clear();
			_referencesOf = entt::null;
			_confirmDelete = false;
		}
		else
		{
			status = "Not deleted: " + command.GetError().message;
		}
	};
	if (ImGui::Button("Delete the district"))
	{
		FindReferences(registry, resources, district);
		if (_references.empty())
		{
			remove();
			return;
		}
		_confirmDelete = true;
	}
	KeepTarget(targets, "region.delete");
	if (_referencesOf != district)
	{
		return;
	}
	if (_references.empty())
	{
		ImGui::TextDisabled("Nothing names or uses this district.");
		return;
	}
	if (_confirmDelete)
	{
		ImGui::TextColored({1.0f, 0.6f, 0.2f, 1.0f},
		                   "%zu things name or use this district. After the delete, the game finds no district there.",
		                   _references.size());
		if (ImGui::Button("Delete anyway"))
		{
			remove();
			return;
		}
		KeepTarget(targets, "region.delete.confirm");
		ImGui::SameLine();
		if (ImGui::Button("Cancel"))
		{
			_confirmDelete = false;
		}
		KeepTarget(targets, "region.delete.cancel");
	}
	else
	{
		ImGui::TextDisabled("%zu things name or use this district:", _references.size());
	}
	if (ImGui::BeginChild("references", {0.0f, ImGui::GetTextLineHeightWithSpacing() * 8.0f}, ImGuiChildFlags_Borders))
	{
		for (size_t i = 0; i < std::min(_references.size(), k_MaxListedReferences); ++i)
		{
			ImGui::TextUnformatted(std::format("{}: {}", _references[i].where, _references[i].detail).c_str());
		}
		if (_references.size() > k_MaxListedReferences)
		{
			ImGui::TextDisabled("and %zu more (see the log)", _references.size() - k_MaxListedReferences);
		}
	}
	ImGui::EndChild();
}

void RegionPanel::DrawNewDistrict(ecs::Registry& registry)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	if (!registry.Context().contains<DistrictDrawing>())
	{
		registry.Context().emplace<DistrictDrawing>();
	}
	auto& drawing = registry.Context().get<DistrictDrawing>();
	if (!_newNameSet)
	{
		_newName = FreeDistrictName(registry);
		_newNameSet = true;
	}
	ImGui::SetNextItemWidth(160.0f);
	ImGui::InputText("District id##new", &_newName);
	KeepTarget(targets, "region.new.name");
	ImGui::SameLine();
	ImGui::Checkbox("Add a region row", &drawing.addRegionRow);
	if (const auto row = ecs::commands::RegionOfDistrict(registry, _newName); row != entt::null)
	{
		ImGui::TextDisabled("The new district takes the region row '%s'.", registry.Get<RegionRow>(row).value.name.c_str());
	}
	if (!drawing.active)
	{
		if (ImGui::Button("Draw it on the map"))
		{
			drawing.active = true;
			drawing.name = _newName;
			drawing.corners.clear();
			drawing.message = "Click on the Map panel to add the corners.";
		}
		KeepTarget(targets, "region.new.draw");
	}
	else
	{
		if (ImGui::Button("Stop"))
		{
			drawing.active = false;
			drawing.corners.clear();
			drawing.message.clear();
		}
		ImGui::SameLine();
		ImGui::TextDisabled("%zu corners", drawing.corners.size());
	}
	// After an add, the next free id goes in the field.
	if (!drawing.active && drawing.name == _newName && ecs::commands::DistrictNamed(registry, _newName) != entt::null)
	{
		_newNameSet = false;
	}
	ImGui::TextUnformatted(drawing.message.empty() ? " " : drawing.message.c_str());
}

void RegionPanel::FindReferences(ecs::Registry& registry, resources::ResourcesInterface& resources, entt::entity district)
{
	namespace ids = resources::ids;
	const auto start = std::chrono::steady_clock::now();
	std::vector<NamedText> texts;
	std::vector<entt::resource<unityfs::TextAsset>> assets;
	std::vector<entt::resource<resources::FlowScript>> scripts;
	const auto asText = [](const unityfs::TextAsset& asset) {
		return std::string_view(reinterpret_cast<const char*>(asset.bytes.data()), asset.bytes.size());
	};
	if (auto gameData = resources.GetGameData()[ids::k_GameData.value()]; gameData)
	{
		for (const auto id : {ids::k_StartMap, ids::k_BusinessGifts, ids::k_BusinessDecisions})
		{
			if (auto asset =
			        resources::LoadResource(resources.GetTextAssets(), id, *gameData, resources::k_ResourcesFile, id.data());
			    asset)
			{
				texts.push_back({.where = std::string(id.data()), .text = asText(*asset)});
				assets.push_back(std::move(asset));
			}
		}
		for (const auto& [entity, script] : registry.View<const FlowScript>().each())
		{
			if (!script.path.starts_with("flows/"))
			{
				continue;
			}
			// An edited script counts with its new text.
			if (const auto* text = registry.TryGet<ScriptText>(entity); text != nullptr)
			{
				texts.push_back({.where = script.path, .text = text->text});
				continue;
			}
			const resources::FlowScriptEntry entry {.path = script.path, .name = script.name, .pathId = script.pathId};
			if (auto original =
			        resources::LoadResourceAt(resources.GetFlowScripts(), ids::FlowScriptId(script.path), *gameData, entry);
			    original)
			{
				texts.push_back({.where = script.path, .text = original->text});
				scripts.push_back(std::move(original));
			}
		}
	}
	_references = FindDistrictReferences(registry, district, texts);
	_referencesOf = district;
	const auto& name = registry.Get<DistrictPolygon>(district).name;
	const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
	spdlog::info("district {}: {} references in the map and {} texts ({:.1f} ms)", name, _references.size(), texts.size(),
	             time.count());
	for (const auto& reference : _references)
	{
		spdlog::info("district {} reference: {}: {}", name, reference.where, reference.detail);
	}
}

} // namespace moa::editor
