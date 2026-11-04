/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "EditPanels.h"

#include <cstdint>

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "ECS/Commands/Commands.h"
#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "MapPanel.h"
#include "PathLayer.h"

namespace moa::editor
{

namespace
{
using namespace ecs::components;
using ecs::commands::ObjectState;

/// Copies go this far from the original on the ground, so that the user sees both.
constexpr glm::vec3 k_CopyOffset {4.0f, 0.0f, -4.0f};
constexpr size_t k_MaxListedObjects = 20;

/// The edits of one frame of the inspector. Each widget that changes the state gives its field; the panel then does
/// one command. Widgets of the same field join into one command until the user releases the widget.
class InspectorEdit
{
public:
	InspectorEdit(entt::entity entity, ObjectState state)
	    : _entity(entity)
	    , _state(std::move(state))
	{
	}

	ObjectState& State() { return _state; }

	/// Call after each widget, with the result of the widget.
	void Track(bool changed, const char* field, uint8_t fieldId)
	{
		if (changed)
		{
			_field = field;
			_mergeKey = (static_cast<uint64_t>(entt::to_integral(_entity)) << 8u) | fieldId;
		}
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			_endMerge = true;
		}
	}

	void Apply(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
	{
		if (_field != nullptr)
		{
			const auto description = std::format("Set the {} of {}", _field, _state.object.name);
			commands.Execute(ecs::commands::MakeChange(registry, _entity, std::move(_state), description, _mergeKey));
		}
		if (_endMerge)
		{
			commands.EndMerge();
		}
	}

private:
	entt::entity _entity;
	ObjectState _state;
	const char* _field = nullptr;
	uint64_t _mergeKey = 0;
	bool _endMerge = false;
};

/// The game names buildings, decorations and named points. The other kinds show a name that the editor makes.
[[nodiscard]] bool HasGameName(MapObjectKind kind)
{
	return kind == MapObjectKind::Building || kind == MapObjectKind::Decoration || kind == MapObjectKind::NamedPoint;
}

/// The game keeps only the ground position of buildings and named points.
[[nodiscard]] bool HasHeight(MapObjectKind kind)
{
	return kind != MapObjectKind::Building && kind != MapObjectKind::NamedPoint;
}

void DrawObject(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, entt::entity entity)
{
	InspectorEdit edit(entity, ecs::commands::Capture(registry, entity));
	auto& state = edit.State();
	const auto kind = state.object.kind;

	ImGui::Text("%s", std::string(ToString(kind)).c_str());
	if (state.source)
	{
		ImGui::SameLine();
		if (state.source->index >= 0)
		{
			ImGui::TextDisabled("(record %d of the start map)", state.source->index);
		}
		else
		{
			ImGui::TextDisabled("(new: a copy of record %d)", state.source->copyOf);
		}
	}

	if (HasGameName(kind))
	{
		edit.Track(ImGui::InputText("Name", &state.object.name), "name", 1);
	}
	else
	{
		ImGui::LabelText("Name", "%s", state.object.name.c_str());
	}

	auto& transform = state.transform;
	if (HasHeight(kind))
	{
		edit.Track(ImGui::DragFloat3("Position", &transform.position.x, 0.1f), "position", 2);
	}
	else
	{
		std::array<float, 2> ground {transform.position.x, transform.position.z};
		const bool changed = ImGui::DragFloat2("Position (x, z)", ground.data(), 0.1f);
		if (changed)
		{
			transform.position.x = ground[0];
			transform.position.z = ground[1];
		}
		edit.Track(changed, "position", 2);
	}

	switch (kind)
	{
	case MapObjectKind::Building:
		edit.Track(ImGui::DragFloat("Direction", &transform.rotation.y, 1.0f), "direction", 3);
		ImGui::SetItemTooltip("The direction in the unit of the game. It can be more than 360.");
		break;
	case MapObjectKind::Decoration:
	case MapObjectKind::WildBlock:
		edit.Track(ImGui::DragFloat3("Rotation", &transform.rotation.x, 1.0f), "rotation", 3);
		break;
	case MapObjectKind::Farm:
		break;
	default:
		edit.Track(ImGui::DragFloat("Turn (degrees)", &transform.rotation.y, 1.0f), "turn", 3);
		break;
	}
	if (kind == MapObjectKind::Decoration)
	{
		edit.Track(ImGui::DragFloat3("Scale", &transform.scale.x, 0.01f, 0.01f, 100.0f), "scale", 4);
	}

	if (state.building)
	{
		ImGui::LabelText("Id", "%d", state.building->id);
		edit.Track(ImGui::InputText("Title", &state.building->title), "title", 5);
		ImGui::LabelText("Set piece prefab", "%s", state.building->setPiecePrefab.c_str());
	}
	if (state.decoration)
	{
		edit.Track(ImGui::InputText("Display name", &state.decoration->displayName), "display name", 6);
	}
	if (state.treasure)
	{
		edit.Track(ImGui::InputText("Content", &state.treasure->content), "content", 7);
		ImGui::LabelText("Prefab", "%s", state.treasure->prefab.c_str());
	}
	if (state.farm)
	{
		edit.Track(ImGui::DragFloat("Radius", &state.farm->radius, 0.1f, 0.0f, 500.0f), "radius", 8);
	}
	edit.Apply(registry, commands);
}
} // namespace

std::string DeleteSelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
{
	auto selection = SelectedObjects(registry);
	if (selection.empty())
	{
		return "Nothing is selected.";
	}
	commands.Execute(std::make_unique<ecs::commands::RemoveObjects>(std::move(selection)));
	commands.EndMerge();
	return {};
}

std::string CopySelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands)
{
	const auto selection = SelectedObjects(registry);
	if (selection.empty())
	{
		return "Nothing is selected.";
	}
	auto command = ecs::commands::MakeCopies(registry, selection, k_CopyOffset);
	if (!command)
	{
		return command.GetError().message;
	}
	auto* copies = command->get();
	commands.Execute(std::move(*command));
	commands.EndMerge();
	ClearSelection(registry);
	for (const auto copy : copies->Copies())
	{
		registry.Assign<Selected>(copy);
	}
	return {};
}

namespace
{
/// Show the selected district, if there is one, and let the user change its name. Return true if a district is
/// selected.
bool DrawDistrict(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status)
{
	using ecs::components::DistrictPolygon;
	const auto view =
	    registry.View<const DistrictPolygon, const ecs::components::SelectedDistrict>(entt::exclude<ecs::components::Removed>);
	if (view.begin() == view.end())
	{
		return false;
	}
	const auto district = *view.begin();
	const auto& polygon = registry.Get<DistrictPolygon>(district);
	ImGui::TextUnformatted("District");
	ImGui::Separator();
	std::string name = polygon.name;
	if (ImGui::InputText("Name", &name))
	{
		// Each key joins the same command, so one undo gives back the old name.
		if (auto rename = ecs::commands::MakeRenameDistrict(registry, district, name, 0x10000ull + entt::to_integral(district));
		    rename)
		{
			commands.Execute(std::move(*rename));
		}
		else
		{
			status = "Not renamed: " + rename.GetError().message;
		}
	}
	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		commands.EndMerge();
	}
	size_t edges = 0;
	for (const auto edge : polygon.edges)
	{
		if (registry.Valid(edge) && !registry.Has<ecs::components::Removed>(edge))
		{
			++edges;
		}
	}
	ImGui::Text("%zu border edges. Original index %d.", edges, polygon.sourceIndex);
	ImGui::TextDisabled("Edit the border in the Map panel with \"Edit districts\".");
	return true;
}
} // namespace

void DrawInspectorPanel(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                        bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({1040.0f, 330.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({420.0f, 330.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Inspector", &open))
	{
		ImGui::End();
		return;
	}
	if (DrawDistrict(registry, commands, status) || DrawPathInspector(registry, commands, status))
	{
		ImGui::End();
		return;
	}
	const auto selection = SelectedObjects(registry);
	if (selection.empty())
	{
		ImGui::TextDisabled("Click an object in the Map panel to select it, or a path with \"Edit paths\".");
	}
	else if (selection.size() == 1)
	{
		DrawObject(registry, commands, selection.front());
	}
	else
	{
		ImGui::Text("%zu objects are selected.", selection.size());
		for (size_t i = 0; i < std::min(selection.size(), k_MaxListedObjects); ++i)
		{
			const auto& object = registry.Get<MapObject>(selection[i]);
			ImGui::BulletText("%s: %s", std::string(ToString(object.kind)).c_str(), object.name.c_str());
		}
		if (selection.size() > k_MaxListedObjects)
		{
			ImGui::BulletText("...");
		}
	}
	if (!selection.empty())
	{
		ImGui::Separator();
		if (ImGui::Button("Delete"))
		{
			status = DeleteSelection(registry, commands);
		}
		ImGui::SameLine();
		const bool canCopy = std::ranges::all_of(
		    selection, [&](entt::entity entity) { return ecs::commands::CanCopy(registry.Get<MapObject>(entity).kind); });
		ImGui::BeginDisabled(!canCopy);
		if (ImGui::Button("Copy"))
		{
			status = CopySelection(registry, commands);
		}
		ImGui::EndDisabled();
		if (!canCopy)
		{
			ImGui::SameLine();
			ImGui::TextDisabled("(named points, grotesques and wild blocks cannot have copies)");
		}
	}
	ImGui::End();
}

void DrawHistoryPanel(ecs::systems::CommandSystemInterface& commands, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({1040.0f, 670.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({420.0f, 220.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("History", &open))
	{
		ImGui::End();
		return;
	}
	ImGui::BeginDisabled(!commands.CanUndo());
	if (ImGui::Button("Undo"))
	{
		commands.Undo();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled(!commands.CanRedo());
	if (ImGui::Button("Redo"))
	{
		commands.Redo();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::TextDisabled(commands.IsModified() ? "(not saved)" : "(saved)");
	ImGui::Separator();

	// Row 0 is the map as it loaded. Row N is the map after N commands.
	const auto descriptions = commands.Descriptions();
	size_t target = commands.Position();
	if (ImGui::Selectable("(the start map)", commands.Position() == 0))
	{
		target = 0;
	}
	for (size_t i = 0; i < descriptions.size(); ++i)
	{
		const bool done = i < commands.Position();
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(done ? ImGuiCol_Text : ImGuiCol_TextDisabled));
		if (ImGui::Selectable(std::format("{}##history{}", descriptions[i], i).c_str(), commands.Position() == i + 1))
		{
			target = i + 1;
		}
		ImGui::PopStyleColor();
	}
	while (commands.Position() > target && commands.Undo())
	{
	}
	while (commands.Position() < target && commands.Redo())
	{
	}
	ImGui::End();
}

} // namespace moa::editor
