/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "CustomContentPanel.h"

#if defined(MOA_CUSTOM_CONTENT)

#include <charconv>
#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <moa/unitymesh/BuildingDesign.h>
#include <moa_mod/objects/Pack.h>
#include <spdlog/spdlog.h>

#include "ECS/Commands/CustomContentCommands.h"
#include "ECS/Components/CustomContent.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "Editor/CustomContent.h"
#include "Editor/GameDataCopy.h"
#include "Locator.h"
#include "Resources/ResourcesInterface.h"
#include "ScriptWidgets.h"

namespace moa::editor
{
namespace
{

namespace objects = moa_mod::objects;
using ecs::components::CustomItem;
using ecs::components::SelectedCustomItem;

/// The height of a villager in the game, in metres.
constexpr float k_PersonHeight = 3.6f;
/// The design of the sword in the preview: a pommel, a grip, a crossguard and the blade of the item.
constexpr std::string_view k_SwordDesign =
    "4|Weapon_Pummel_A@|Weapon_Handle_A@|Weapon_Hilt_A@|Blade@|3|1.1.0.0.0|2.1.1.0.0|3.1.2.0.0|";
/// The index of the hinge at the point of a blade, in the children of its "Hinges" object.
constexpr size_t k_TipHinge = 0;

constexpr uint32_t k_ColliderColour = LineColour(80, 230, 120);
constexpr uint32_t k_PointColour = LineColour(255, 210, 60);
constexpr uint32_t k_PersonColour = LineColour(230, 230, 230, 160);
constexpr ImVec4 k_ErrorColour {1.0f, 0.4f, 0.4f, 1.0f};

[[nodiscard]] const char* KindLabel(objects::PackKind kind)
{
	switch (kind)
	{
	case objects::PackKind::Throwable:
		return "Throwable";
	case objects::PackKind::Weapon:
		return "Sword blade";
	case objects::PackKind::Spell:
		return "Spell";
	case objects::PackKind::Resource:
		break;
	}
	return "Resource";
}

[[nodiscard]] double ParseNumber(std::string_view text)
{
	double value = 0.0;
	std::from_chars(text.data(), text.data() + text.size(), value);
	return value;
}

[[nodiscard]] entt::entity Selected(ecs::Registry& registry)
{
	for (const auto entity : ecs::commands::CustomItems(registry))
	{
		if (registry.Has<SelectedCustomItem>(entity))
		{
			return entity;
		}
	}
	return entt::null;
}

void Select(ecs::Registry& registry, entt::entity entity)
{
	for (const auto other : registry.View<SelectedCustomItem>())
	{
		registry.Remove<SelectedCustomItem>(other);
	}
	if (entity != entt::null)
	{
		registry.AssignOrReplace<SelectedCustomItem>(entity);
	}
}

/// The place of a model in the space of the prefab, as the bake makes it: the turn of a Z-up model, the pivot, then
/// the scale. `low` and `high` get the bounds in the space of the prefab.
[[nodiscard]] glm::mat4 ItemLocal(const objects::PackResource& item, const resources::CustomModel& model, glm::vec3& low,
                                  glm::vec3& high)
{
	const auto turn =
	    item.upZ ? glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f)) : glm::mat4(1.0f);
	glm::vec3 turnedLow(std::numeric_limits<float>::max());
	glm::vec3 turnedHigh(std::numeric_limits<float>::lowest());
	for (size_t i = 0; i < 8; ++i)
	{
		const glm::vec3 corner((i & 1u) != 0 ? model.boundsMax[0] : model.boundsMin[0],
		                       (i & 2u) != 0 ? model.boundsMax[1] : model.boundsMin[1],
		                       (i & 4u) != 0 ? model.boundsMax[2] : model.boundsMin[2]);
		const auto turned = glm::vec3(turn * glm::vec4(corner, 1.0f));
		turnedLow = glm::min(turnedLow, turned);
		turnedHigh = glm::max(turnedHigh, turned);
	}
	const auto centre = (turnedLow + turnedHigh) * 0.5f;
	glm::vec3 pivot(0.0f);
	switch (item.pivot)
	{
	case objects::PivotMode::BottomCentre:
		pivot = {centre.x, turnedLow.y, centre.z};
		break;
	case objects::PivotMode::Centre:
		pivot = centre;
		break;
	case objects::PivotMode::Explicit:
		pivot = {item.pivotPoint[0], item.pivotPoint[1], item.pivotPoint[2]};
		break;
	case objects::PivotMode::Origin:
		break;
	}
	low = (turnedLow - pivot) * item.scale;
	high = (turnedHigh - pivot) * item.scale;
	return glm::scale(glm::mat4(1.0f), glm::vec3(item.scale)) * glm::translate(glm::mat4(1.0f), -pivot) * turn;
}

/// The grip or the tip of an item in the space of the prefab: the point of the item, else the centre of the top.
[[nodiscard]] glm::vec3 ItemPointOf(const objects::PackResource& item, glm::vec3 low, glm::vec3 high)
{
	if (item.grip)
	{
		return {(*item.grip)[0], (*item.grip)[1], (*item.grip)[2]};
	}
	return {(low.x + high.x) * 0.5f, high.y, (low.z + high.z) * 0.5f};
}

[[nodiscard]] glm::mat4 PlacementMatrix(const unitymesh::Placement& placement)
{
	return glm::translate(glm::mat4(1.0f), placement.position) * glm::mat4_cast(placement.rotation);
}

/// Keep a change of one widget for the command of this frame.
struct Edit
{
	bool changed = false;
	bool endMerge = false;
	uint8_t field = 0;

	void Track(bool widgetChanged, uint8_t id)
	{
		if (widgetChanged)
		{
			changed = true;
			field = id;
		}
		endMerge = endMerge || ImGui::IsItemDeactivatedAfterEdit();
	}
};

/// Draw the typed values of an item. A value that the item does not set keeps the value of the template, which shows
/// in grey.
void DrawValues(objects::PackResource& item, const gamestate::KnackRow* templateRow, Edit& edit,
                ecs::components::ScriptTargets* targets)
{
	constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
	if (!ImGui::BeginTable("values", 3, k_Flags))
	{
		return;
	}
	ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthFixed, 170.0f);
	ImGui::TableSetupColumn("Set", ImGuiTableColumnFlags_WidthStretch);
	ImGui::TableSetupColumn("Template", ImGuiTableColumnFlags_WidthFixed, 110.0f);
	const auto fields = objects::PackFields(item.kind);
	for (size_t index = 0; index < fields.size(); ++index)
	{
		const auto& spec = fields[index];
		if (spec.key == "level" || spec.key == "templateLevel")
		{
			continue;
		}
		const auto id = static_cast<uint8_t>(20 + index);
		ImGui::PushID(static_cast<int>(index));
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextUnformatted(std::string(spec.key).c_str());
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s\n%s", std::string(spec.help).c_str(), std::string(spec.field).c_str());
		}
		ImGui::TableNextColumn();
		auto found = std::ranges::find(item.values, spec.key, &std::pair<std::string, objects::KnackValue>::first);
		// The research values of a spell come from the research table, not from the row of the hand power.
		const bool researchValue =
		    item.kind == objects::PackKind::Spell &&
		    (spec.key.starts_with("research") || spec.key == "dollarCost" || spec.key == "factionCost" || spec.key == "icon");
		const std::string templateText = templateRow != nullptr && !spec.field.empty() && !researchValue
		                                     ? std::string(templateRow->Get(spec.field))
		                                     : std::string();
		bool present = found != item.values.end();
		if (ImGui::Checkbox("##set", &present))
		{
			if (present)
			{
				objects::KnackValue value = std::string(templateText);
				if (spec.type == objects::PackFieldType::Truth)
				{
					value = templateText == "True" || templateText == "true";
				}
				else if (spec.type != objects::PackFieldType::Text)
				{
					value = std::clamp(ParseNumber(templateText), spec.min, spec.max);
				}
				item.values.emplace_back(std::string(spec.key), std::move(value));
				// Keep the order of the fields of the kind.
				std::ranges::stable_sort(item.values, {}, [&](const auto& pair) {
					return std::ranges::find(fields, pair.first, &objects::PackField::key) - fields.begin();
				});
			}
			else
			{
				item.values.erase(found);
			}
			edit.Track(true, id);
			found = std::ranges::find(item.values, spec.key, &std::pair<std::string, objects::KnackValue>::first);
		}
		ImGui::SameLine();
		ImGui::SetNextItemWidth(-1.0f);
		if (found != item.values.end())
		{
			auto& value = found->second;
			switch (spec.type)
			{
			case objects::PackFieldType::Text:
				if (spec.key == "description" || spec.key == "researchDescription")
				{
					edit.Track(ImGui::InputTextMultiline("##value", &std::get<std::string>(value),
					                                     {-1.0f, ImGui::GetTextLineHeight() * 3.0f}),
					           id);
				}
				else
				{
					edit.Track(ImGui::InputText("##value", &std::get<std::string>(value)), id);
				}
				break;
			case objects::PackFieldType::Truth:
				edit.Track(ImGui::Checkbox("##value", &std::get<bool>(value)), id);
				break;
			case objects::PackFieldType::Number:
			case objects::PackFieldType::Integer:
			{
				auto& number = std::get<double>(value);
				const bool whole = spec.type == objects::PackFieldType::Integer;
				if (ImGui::InputDouble("##value", &number, 0.0, 0.0, whole ? "%.0f" : "%.4g"))
				{
					number = std::clamp(whole ? std::round(number) : number, spec.min, spec.max);
					edit.Track(true, id);
				}
				else
				{
					edit.Track(false, id);
				}
				break;
			}
			}
			KeepTarget(targets, "custom.field:" + std::string(spec.key));
		}
		else
		{
			ImGui::TextDisabled("(the value of the template)");
		}
		ImGui::TableNextColumn();
		ImGui::TextDisabled("%s", templateText.c_str());
		ImGui::PopID();
	}
	ImGui::EndTable();
}

} // namespace

const std::vector<std::string>& CustomContentPanel::Templates(resources::ResourcesInterface& resources, uint8_t kind)
{
	auto& names = _templates[kind];
	if (names.empty())
	{
		names = TemplateNames(resources, static_cast<objects::PackKind>(kind));
	}
	return names;
}

void CustomContentPanel::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources,
                              ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowSize({900.0f, 640.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowBgAlpha(1.0f);
	if (!ImGui::Begin("Custom content", &open))
	{
		ImGui::End();
		return;
	}
	DrawToolbar(registry, resources, commands, status);
	ImGui::Separator();
	if (ImGui::BeginTable("layout", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV))
	{
		ImGui::TableSetupColumn("Items", ImGuiTableColumnFlags_WidthFixed, 210.0f);
		ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		DrawList(registry);
		ImGui::TableNextColumn();
		if (const auto entity = Selected(registry); entity != entt::null)
		{
			ImGui::BeginChild("item");
			DrawItem(registry, resources, commands, status, entity);
			ImGui::EndChild();
		}
		else
		{
			ImGui::TextDisabled("Add an item, or select one in the list.");
		}
		ImGui::EndTable();
	}
	ImGui::End();
}

void CustomContentPanel::DrawToolbar(ecs::Registry& registry, resources::ResourcesInterface& resources,
                                     ecs::systems::CommandSystemInterface& commands, std::string& status)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto add = [&](objects::PackKind kind, const char* label, const char* target) {
		const bool pressed = ImGui::Button(label);
		KeepTarget(targets, target);
		if (!pressed)
		{
			return;
		}
		auto item = NewCustomItem(registry, resources, kind);
		auto command =
		    ecs::commands::MakeAddCustomItems(registry, {item}, std::format("Add the custom item {}", item.item.name));
		if (!command)
		{
			status = command.GetError().message;
			return;
		}
		auto* raw = command->get();
		commands.Execute(std::move(*command));
		if (!raw->Added().empty())
		{
			Select(registry, raw->Added().front());
		}
		_checked = false;
	};
	add(objects::PackKind::Throwable, "New throwable", "custom.new.throwable");
	ImGui::SameLine();
	add(objects::PackKind::Weapon, "New sword blade", "custom.new.weapon");
	ImGui::SameLine();
	add(objects::PackKind::Spell, "New spell level", "custom.new.spell");

	ImGui::SetNextItemWidth(180.0f);
	ImGui::InputText("Pack id", &_packId);
	KeepTarget(targets, "custom.pack.id");
	ImGui::SameLine();
	const auto packsFolder = DefaultPacksFolder();
	ImGui::BeginDisabled(!packsFolder || !objects::NormalisePackPath(_packId));
	if (ImGui::Button("Save to the packs folder"))
	{
		const auto folder = *packsFolder / std::filesystem::path(std::u8string(_packId.begin(), _packId.end()));
		auto saved = SaveCustomPack(registry, resources, folder, _packId);
		status = saved ? std::format("Saved {} files to {}", *saved, folder.generic_string())
		               : "The pack is not saved: " + saved.GetError().message;
		spdlog::info("custom content: {}", status);
	}
	KeepTarget(targets, "custom.save");
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && packsFolder)
	{
		ImGui::SetTooltip("%s", (*packsFolder / _packId).generic_string().c_str());
	}
	ImGui::SameLine();
	if (ImGui::Button("Check with the game tables"))
	{
		auto source = MakeCustomPackSource(registry, resources, _packId, _packId, "1.0.0");
		_problems = source ? CheckWithGameTables(resources, source->pack) : std::vector {source.GetError().message};
		_checked = true;
		status = _problems.empty() ? "The mod will add every custom item" : std::format("{} problems", _problems.size());
	}
	KeepTarget(targets, "custom.check");

	ImGui::SetNextItemWidth(380.0f);
	ImGui::InputTextWithHint("##open", "A pack folder with a pack.json", &_openFolder);
	KeepTarget(targets, "custom.open.folder");
	ImGui::SameLine();
	if (ImGui::Button("Open pack"))
	{
		auto command = MakeOpenCustomPack(registry, resources,
		                                  std::filesystem::path(std::u8string(_openFolder.begin(), _openFolder.end())));
		if (command)
		{
			commands.Execute(std::move(*command));
			status = std::format("Opened {}", _openFolder);
		}
		else
		{
			status = "The pack does not open: " + command.GetError().message;
		}
	}
	KeepTarget(targets, "custom.open");
	if (_checked)
	{
		if (_problems.empty())
		{
			ImGui::TextColored({0.4f, 1.0f, 0.4f, 1.0f}, "The mod will add every custom item to the game tables.");
		}
		for (const auto& problem : _problems)
		{
			ImGui::TextColored(k_ErrorColour, "%s", problem.c_str());
		}
	}
}

void CustomContentPanel::DrawList(ecs::Registry& registry)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	ImGui::BeginChild("list");
	for (const auto kind : {objects::PackKind::Spell, objects::PackKind::Weapon, objects::PackKind::Throwable})
	{
		ImGui::SeparatorText(kind == objects::PackKind::Spell    ? "Spells"
		                     : kind == objects::PackKind::Weapon ? "Sword blades"
		                                                         : "Throwables");
		for (const auto entity : ecs::commands::CustomItems(registry))
		{
			const auto& item = registry.Get<CustomItem>(entity).item;
			if (item.kind != kind)
			{
				continue;
			}
			if (ImGui::Selectable(item.name.c_str(), registry.Has<SelectedCustomItem>(entity)))
			{
				Select(registry, entity);
			}
			KeepTarget(targets, "custom.item:" + item.name);
		}
	}
	ImGui::EndChild();
}

void CustomContentPanel::DrawItem(ecs::Registry& registry, resources::ResourcesInterface& resources,
                                  ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& current = registry.Get<CustomItem>(entity);
	auto edited = current;
	auto& item = edited.item;
	Edit edit;
	const auto kindIndex = static_cast<uint8_t>(item.kind);

	const bool withPreview = objects::HasModel(item.kind) && ImGui::BeginTable("item", 2, ImGuiTableFlags_Resizable);
	if (withPreview)
	{
		ImGui::TableSetupColumn("Fields", ImGuiTableColumnFlags_WidthStretch, 1.0f);
		ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthStretch, 0.9f);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
	}
	ImGui::Text("%s %s", KindLabel(item.kind), item.name.c_str());
	ImGui::SameLine();
	if (ImGui::SmallButton("Remove"))
	{
		if (auto command = ecs::commands::MakeRemoveCustomItem(registry, entity))
		{
			commands.Execute(std::move(*command));
			if (withPreview)
			{
				ImGui::EndTable();
			}
			return;
		}
	}
	KeepTarget(targets, "custom.remove");

	if (item.kind == objects::PackKind::Spell)
	{
		// A spell: the power and the new level. Its name follows them.
		if (ImGui::BeginCombo("Power", item.templateName.c_str()))
		{
			for (const auto& name : Templates(resources, kindIndex))
			{
				if (ImGui::Selectable(name.c_str(), name == item.templateName))
				{
					item.templateName = name;
					edit.Track(true, 2);
				}
			}
			ImGui::EndCombo();
		}
		KeepTarget(targets, "custom.power");
		auto level = objects::PackValue(item, "level");
		int levelNumber = level ? static_cast<int>(std::get<double>(*level)) : 2;
		if (ImGui::InputInt("Level", &levelNumber))
		{
			std::erase_if(item.values, [](const auto& pair) { return pair.first == "level"; });
			item.values.insert(item.values.begin(), {"level", static_cast<double>(std::clamp(levelNumber, 2, 99))});
			edit.Track(true, 3);
		}
		else
		{
			edit.Track(false, 3);
		}
		KeepTarget(targets, "custom.level");
		ImGui::TextDisabled("The game has %d levels of %s. A new level must be the next level.",
		                    GameLevel(resources, item.templateName), item.templateName.c_str());
	}
	else
	{
		// The name commits when the field loses the focus, so that a name in part does not go into the history.
		if (_nameEntity != entity || !_nameActive)
		{
			_nameBuffer = item.name;
			_nameEntity = entity;
		}
		ImGui::InputText("Name", &_nameBuffer);
		_nameActive = ImGui::IsItemActive();
		KeepTarget(targets, "custom.name");
		if (ImGui::IsItemDeactivatedAfterEdit() && _nameBuffer != item.name)
		{
			item.name = _nameBuffer;
			edit.Track(true, 1);
		}
		if (ImGui::BeginCombo("Template", item.templateName.c_str()))
		{
			for (const auto& name : Templates(resources, kindIndex))
			{
				if (ImGui::Selectable(name.c_str(), name == item.templateName))
				{
					item.templateName = name;
					edit.Track(true, 2);
				}
			}
			ImGui::EndCombo();
		}
		KeepTarget(targets, "custom.template");

		// The model.
		ImGui::SeparatorText("Model");
		if (_modelEntity != entity)
		{
			_modelBuffer = edited.modelFile;
			_modelEntity = entity;
		}
		ImGui::SetNextItemWidth(-90.0f);
		ImGui::InputTextWithHint("##model", "A GLB file", &_modelBuffer);
		KeepTarget(targets, "custom.model.path");
		ImGui::SameLine();
		if (ImGui::Button("Load"))
		{
			edited.modelFile = _modelBuffer;
			edit.Track(true, 4);
		}
		KeepTarget(targets, "custom.model.load");
		const auto model = LoadCustomModel(resources, current.modelFile);
		if (!current.modelFile.empty() && !model)
		{
			ImGui::TextColored(k_ErrorColour, "The model does not load (see the log).");
		}
		if (model)
		{
			ImGui::TextDisabled("%zu vertices, %zu triangles, %.3g x %.3g x %.3g in the units of the model", model->vertices,
			                    model->triangles, static_cast<double>(model->boundsMax[0] - model->boundsMin[0]),
			                    static_cast<double>(model->boundsMax[1] - model->boundsMin[1]),
			                    static_cast<double>(model->boundsMax[2] - model->boundsMin[2]));
		}
		edit.Track(ImGui::Checkbox("Z up", &item.upZ), 5);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(140.0f);
		if (ImGui::DragFloat("Scale", &item.scale, 0.001f, 0.0001f, 1000.0f, "%.4f", ImGuiSliderFlags_Logarithmic))
		{
			item.scale = std::clamp(item.scale, 0.0001f, 1000.0f);
			edit.Track(true, 6);
		}
		else
		{
			edit.Track(false, 6);
		}
		KeepTarget(targets, "custom.scale");
		if (model)
		{
			glm::vec3 low;
			glm::vec3 high;
			static_cast<void>(ItemLocal(item, *model, low, high));
			const auto size = high - low;
			ImGui::Text("In the game: %.2f x %.2f x %.2f m (a villager is %.1f m high)", static_cast<double>(size.x),
			            static_cast<double>(size.y), static_cast<double>(size.z), static_cast<double>(k_PersonHeight));
			const auto* templateModel = Locator::objectModels::value().PrefabModel(resources, item.templateName);
			ImGui::BeginDisabled(templateModel == nullptr || size.y <= 0.0f);
			if (ImGui::SmallButton("Fit the height of the template") && templateModel != nullptr)
			{
				const float target = templateModel->boundsMax.y - templateModel->boundsMin.y;
				item.scale = std::clamp(item.scale * target / size.y, 0.0001f, 1000.0f);
				edit.Track(true, 6);
			}
			ImGui::EndDisabled();
			KeepTarget(targets, "custom.fit");
		}
		constexpr std::array k_Pivots {"bottom-centre", "centre", "origin"};
		int pivot = item.pivot == objects::PivotMode::Centre ? 1 : (item.pivot == objects::PivotMode::Origin ? 2 : 0);
		ImGui::SetNextItemWidth(160.0f);
		if (ImGui::Combo("Pivot", &pivot, k_Pivots.data(), static_cast<int>(k_Pivots.size())))
		{
			item.pivot = pivot == 1 ? objects::PivotMode::Centre
			                        : (pivot == 2 ? objects::PivotMode::Origin : objects::PivotMode::BottomCentre);
			edit.Track(true, 7);
		}
		ImGui::SameLine();
		constexpr std::array k_Colliders {"template", "box", "mesh"};
		int collider = static_cast<int>(item.collider);
		ImGui::SetNextItemWidth(120.0f);
		if (ImGui::Combo("Collider", &collider, k_Colliders.data(), static_cast<int>(k_Colliders.size())))
		{
			item.collider = static_cast<objects::ColliderMode>(collider);
			edit.Track(true, 8);
		}
		KeepTarget(targets, "custom.collider");
		bool automatic = !item.grip.has_value();
		const char* pointLabel = item.kind == objects::PackKind::Weapon ? "Automatic tip (the top of the blade)"
		                                                                : "Automatic grip (the top of the model)";
		if (ImGui::Checkbox(pointLabel, &automatic))
		{
			if (automatic)
			{
				item.grip.reset();
			}
			else
			{
				item.grip = std::array {0.0f, 0.0f, 0.0f};
				if (model)
				{
					glm::vec3 low;
					glm::vec3 high;
					static_cast<void>(ItemLocal(item, *model, low, high));
					const auto point = ItemPointOf(objects::PackResource {}, low, high);
					item.grip = std::array {point.x, point.y, point.z};
				}
			}
			edit.Track(true, 9);
		}
		if (item.grip)
		{
			ImGui::SetNextItemWidth(260.0f);
			edit.Track(ImGui::DragFloat3(item.kind == objects::PackKind::Weapon ? "Tip (m)" : "Grip (m)", item.grip->data(),
			                             0.01f, -1000.0f, 1000.0f, "%.2f"),
			           10);
			KeepTarget(targets, "custom.point");
		}
		if (ImGui::TreeNode("Credits of the model"))
		{
			edit.Track(ImGui::InputText("Title", &item.credits.title), 11);
			edit.Track(ImGui::InputText("Author", &item.credits.author), 12);
			edit.Track(ImGui::InputText("Source", &item.credits.source), 13);
			edit.Track(ImGui::InputText("Licence", &item.credits.licence), 14);
			ImGui::TreePop();
		}
	}

	ImGui::SeparatorText("Values");
	int templateLevel = 0;
	if (const auto value = objects::PackValue(item, "templateLevel"))
	{
		templateLevel = static_cast<int>(std::get<double>(*value));
	}
	DrawValues(item, TemplateRow(resources, item.kind, item.templateName, templateLevel), edit, targets);

	if (edit.changed)
	{
		const auto mergeKey = (static_cast<uint64_t>(entt::to_integral(entity)) << 8u) | edit.field;
		if (auto command = ecs::commands::MakeChangeCustomItem(registry, entity, std::move(edited), mergeKey))
		{
			commands.Execute(std::move(*command));
			_checked = false;
		}
		else
		{
			status = command.GetError().message;
		}
	}
	if (edit.endMerge)
	{
		commands.EndMerge();
	}

	if (withPreview)
	{
		ImGui::TableNextColumn();
		DrawPreview(registry, resources, entity);
		ImGui::EndTable();
	}
}

void CustomContentPanel::DrawPreview(ecs::Registry& registry, resources::ResourcesInterface& resources, entt::entity entity)
{
	if (!_previewTried)
	{
		_previewTried = true;
		if (auto preview = ContentPreview::Create(_previewView))
		{
			_preview.emplace(std::move(*preview));
		}
		if (!_preview)
		{
			spdlog::warn("custom content: the preview is not available on this GPU");
		}
	}
	if (!_preview)
	{
		ImGui::TextDisabled("The preview is not available on this GPU.");
		return;
	}
	const auto& custom = registry.Get<CustomItem>(entity);
	const auto& item = custom.item;
	const auto model = LoadCustomModel(resources, custom.modelFile);
	const auto* renderModel = model ? CustomRenderModel(resources, custom.modelFile) : nullptr;
	auto& models = Locator::objectModels::value();

	PreviewScene scene;
	glm::vec3 low(-0.5f, 0.0f, -0.5f);
	glm::vec3 high(0.5f, 1.0f, 0.5f);
	glm::mat4 local(1.0f);
	if (model)
	{
		local = ItemLocal(item, *model, low, high);
	}
	glm::mat4 world(1.0f);
	if (item.kind == objects::PackKind::Weapon)
	{
		// The blade on a pommel, a grip and a crossguard of the game, joined by their hinges as the game joins them.
		const auto* blade = models.PrefabModel(resources, item.templateName);
		std::array<const resources::RenderModel*, 3> parts {};
		bool ready = blade != nullptr;
		for (size_t i = 0; i < parts.size(); ++i)
		{
			parts[i] = models.PrefabModel(resources, std::string(k_SwordParts[i]));
			ready = ready && parts[i] != nullptr;
		}
		auto design = unitymesh::ParseDesign(k_SwordDesign);
		if (ready && design && blade->hinges.size() > k_TipHinge)
		{
			std::vector<std::vector<unitymesh::Hinge>> hinges;
			for (const auto* part : parts)
			{
				hinges.push_back(part->hinges);
			}
			auto bladeHinges = blade->hinges;
			bladeHinges[k_TipHinge].position = ItemPointOf(item, low, high);
			hinges.push_back(bladeHinges);
			const auto placements = unitymesh::PlaceBlocks(*design, hinges);
			for (size_t i = 0; i < parts.size(); ++i)
			{
				scene.models.push_back({.model = parts[i], .world = PlacementMatrix(placements[i])});
			}
			world = PlacementMatrix(placements[3]);
		}
		else
		{
			std::string missing;
			for (size_t i = 0; i < parts.size(); ++i)
			{
				if (parts[i] == nullptr)
				{
					missing += std::format(" {}", k_SwordParts[i]);
				}
			}
			if (blade == nullptr || blade->hinges.size() <= k_TipHinge)
			{
				missing += std::format(" {} (hinges)", item.templateName);
			}
			ImGui::TextDisabled("The parts of the sword load from the game data:%s", missing.c_str());
		}
	}
	else if (const auto* templateModel = models.PrefabModel(resources, item.templateName))
	{
		// The template stands to the side, for a comparison of the sizes.
		const float gap = (templateModel->boundsMax.x - templateModel->boundsMin.x) * 0.5f + (high.x - low.x) * 0.5f + 0.5f;
		scene.models.push_back({.model = templateModel, .world = glm::translate(glm::mat4(1.0f), glm::vec3(-gap, 0.0f, 0.0f))});
	}
	else
	{
		ImGui::TextDisabled("The template %s loads from the game data.", item.templateName.c_str());
	}
	if (renderModel != nullptr)
	{
		scene.models.push_back({.model = renderModel, .world = world * local});
	}

	// The collider, the grip or the tip, and the height of a villager.
	if (item.collider != objects::ColliderMode::Template)
	{
		AddBoxLines(scene.lines, world, low, high, k_ColliderColour);
	}
	const auto point = glm::vec3(world * glm::vec4(ItemPointOf(item, low, high), 1.0f));
	const float size = std::max({high.x - low.x, high.y - low.y, high.z - low.z, 0.2f});
	AddCross(scene.lines, point, size * 0.15f, k_PointColour);
	const float personX = high.x + size * 0.4f + 0.3f;
	scene.lines.push_back(
	    {.from = {personX, 0.0f, 0.0f}, .to = {personX, k_PersonHeight, 0.0f}, .colour = k_PersonColour, .width = 3.0f});

	glm::vec3 sceneLow = glm::vec3(world * glm::vec4(low, 1.0f));
	glm::vec3 sceneHigh = glm::vec3(world * glm::vec4(high, 1.0f));
	for (const auto& entry : scene.models)
	{
		sceneLow = glm::min(sceneLow, glm::vec3(entry.world * glm::vec4(entry.model->boundsMin, 1.0f)));
		sceneHigh = glm::max(sceneHigh, glm::vec3(entry.world * glm::vec4(entry.model->boundsMax, 1.0f)));
	}
	sceneLow = glm::min(sceneLow, glm::vec3(personX, 0.0f, 0.0f));
	sceneHigh = glm::max(sceneHigh, glm::vec3(personX, item.kind == objects::PackKind::Weapon ? 0.0f : k_PersonHeight, 0.0f));
	scene.centre = (sceneLow + sceneHigh) * 0.5f;
	scene.radius = std::max(glm::length(sceneHigh - sceneLow) * 0.5f, 0.5f);
	ImGui::TextDisabled("Green: the collider. Yellow: the %s. White: a villager (%.1f m). Drag to turn, wheel to zoom.",
	                    item.kind == objects::PackKind::Weapon ? "tip" : "grip", static_cast<double>(k_PersonHeight));
	const float width = ImGui::GetContentRegionAvail().x;
	_preview->Draw(scene, {width, std::clamp(width * 1.1f, 260.0f, 620.0f)});
}

} // namespace moa::editor

#else

namespace moa::editor
{
void CustomContentPanel::Draw(ecs::Registry&, resources::ResourcesInterface&, ecs::systems::CommandSystemInterface&,
                              std::string&, bool& open)
{
	open = false;
}
} // namespace moa::editor

#endif
