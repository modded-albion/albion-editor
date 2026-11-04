/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "HandPowerPanel.h"

#include <cctype>
#include <cstdint>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <imgui.h>
#include <imgui_stdlib.h>

#include "ECS/Commands/HandPowerCommands.h"
#include "ECS/Components/HandPowers.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::HandMana;
using ecs::components::HandPower;
using ecs::components::SelectedHandPower;
using gamestate::HandPowerField;

/// The merge key of the mana widget. The keys of the hand power widgets have the entity in the high bits.
constexpr uint64_t k_ManaMergeKey = 1;

/// The labels of the number fields, in the order of `HandPowerField`.
constexpr std::array<const char*, gamestate::k_HandPowerFieldKeys.size()> k_FieldLabels {
    "Base damage",   "Min damage",          "Hits",       "Knockback", "Chain damage modifier", "Area radius", "Attack width",
    "Attack length", "Bonus attack chance", "Tick speed", "Mana cost", "Mana per second",       "Cooldown",
};

[[nodiscard]] bool Contains(std::string_view text, std::string_view part)
{
	return std::ranges::search(text, part, [](char a, char b) {
		       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	       }).begin() != text.end();
}

/// Keep the centre of the last ImGui item as a target for input scripts.
void KeepTarget(ecs::components::ScriptTargets* targets, std::string name)
{
	if (targets != nullptr && ImGui::IsItemVisible())
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(std::move(name), glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}

void NumberCell(const std::optional<float>& value)
{
	ImGui::TableNextColumn();
	if (value)
	{
		ImGui::Text("%g", *value);
	}
	else
	{
		ImGui::TextDisabled("-");
	}
}

void DrawMana(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
              ecs::components::ScriptTargets* targets)
{
	const auto* hand = registry.Context().find<HandMana>();
	if (hand == nullptr || !hand->mana)
	{
		ImGui::TextDisabled("The start map has no mana of the hand.");
		return;
	}
	auto mana = *hand->mana;
	ImGui::SetNextItemWidth(160.0f);
	const bool changed = ImGui::InputFloat("##mana", &mana, 0.0f, 0.0f, "%.1f");
	KeepTarget(targets, "hand.mana");
	const bool deactivated = ImGui::IsItemDeactivatedAfterEdit();
	ImGui::SameLine();
	ImGui::TextUnformatted("Mana of the hand (start map, m_powerMana)");
	if (changed)
	{
		if (auto command = ecs::commands::MakeSetHandMana(registry, mana, k_ManaMergeKey); command)
		{
			commands.Execute(std::move(*command));
		}
		else
		{
			status = command.GetError().message;
		}
	}
	if (deactivated)
	{
		commands.EndMerge();
	}
}

void DrawDetails(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                 entt::entity entity, ecs::components::ScriptTargets* targets)
{
	const auto& power = registry.Get<HandPower>(entity).value;
	ImGui::Text("%s: %s, level %d", power.indexer.c_str(), power.name.c_str(), power.level);
	ImGui::TextDisabled("Record %s", power.id.c_str());
	if (!power.targetAnimOverride.empty())
	{
		ImGui::TextDisabled("Target animation: %s", power.targetAnimOverride.c_str());
	}
	ImGui::Separator();

	auto edited = power;
	bool changed = false;
	bool endMerge = false;
	uint8_t fieldId = 0;
	const auto track = [&](bool widgetChanged, uint8_t id) {
		if (widgetChanged)
		{
			changed = true;
			fieldId = id;
		}
		endMerge = endMerge || ImGui::IsItemDeactivatedAfterEdit();
	};

	ImGui::SetNextItemWidth(-90.0f);
	track(ImGui::InputText("Title", &edited.title), 1);
	ImGui::SetNextItemWidth(-90.0f);
	track(ImGui::InputTextMultiline("Description", &edited.description, {0.0f, ImGui::GetTextLineHeight() * 3.0f}), 2);

	constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
	if (ImGui::BeginTable("fields", 2, k_Flags))
	{
		ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthFixed, 150.0f);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
		for (size_t i = 0; i < k_FieldLabels.size(); ++i)
		{
			const auto id = static_cast<uint8_t>(i + 3);
			auto& value = edited.values.at(i);
			ImGui::PushID(static_cast<int>(i));
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextUnformatted(k_FieldLabels.at(i));
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s", std::string(gamestate::k_HandPowerFieldKeys.at(i)).c_str());
			}
			ImGui::TableNextColumn();
			// A field with no value is an empty text in the data. The check box gives it a value or removes the value.
			bool present = value.has_value();
			if (ImGui::Checkbox("##set", &present))
			{
				value = present ? std::optional(0.0f) : std::nullopt;
				track(true, id);
			}
			ImGui::SameLine();
			if (value)
			{
				ImGui::SetNextItemWidth(-1.0f);
				track(ImGui::InputFloat("##value", &*value, 0.0f, 0.0f, "%.3g"), id);
				KeepTarget(targets, "power.field:" + std::string(gamestate::k_HandPowerFieldKeys.at(i)));
			}
			else
			{
				ImGui::TextDisabled("(no value)");
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	if (changed)
	{
		const auto mergeKey = (static_cast<uint64_t>(entt::to_integral(entity)) << 8u) | fieldId;
		if (auto command = ecs::commands::MakeSetHandPower(registry, entity, std::move(edited), mergeKey); command)
		{
			commands.Execute(std::move(*command));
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
} // namespace

void HandPowerPanel::Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                          bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({540.0f, 400.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({720.0f, 490.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Hand powers", &open))
	{
		ImGui::End();
		return;
	}
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	DrawMana(registry, commands, status, targets);
	ImGui::TextDisabled("The hand powers below are game data for all maps (MAHandPowerInfo).");

	std::vector<entt::entity> powers;
	for (const auto& [entity, power] : registry.View<const HandPower>().each())
	{
		powers.push_back(entity);
	}
	if (powers.empty())
	{
		ImGui::TextDisabled("No hand powers: the game data is not loaded, or its hand powers do not read.");
		ImGui::End();
		return;
	}
	std::ranges::sort(powers, {}, [&](entt::entity entity) { return registry.Get<HandPower>(entity).sourceIndex; });

	ImGui::SetNextItemWidth(220.0f);
	ImGui::InputTextWithHint("##filter", "Filter", _filter.data(), _filter.size());
	const std::string_view filter(_filter.data());

	auto selected = entt::entity {entt::null};
	for (const auto entity : registry.View<SelectedHandPower>())
	{
		selected = entity;
	}

	if (ImGui::BeginChild("list", {330.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
	{
		constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
		if (ImGui::BeginTable("powers", 4, k_Flags))
		{
			ImGui::TableSetupColumn("Power", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Mana");
			ImGui::TableSetupColumn("Damage");
			ImGui::TableSetupColumn("Cooldown");
			ImGui::TableHeadersRow();
			for (const auto entity : powers)
			{
				const auto& power = registry.Get<HandPower>(entity).value;
				if (!filter.empty() && !Contains(power.indexer, filter) && !Contains(power.title, filter))
				{
					continue;
				}
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const auto label = power.indexer + "##" + power.id;
				if (ImGui::Selectable(label.c_str(), entity == selected, ImGuiSelectableFlags_SpanAllColumns))
				{
					registry.Raw().clear<SelectedHandPower>();
					registry.Assign<SelectedHandPower>(entity);
					selected = entity;
				}
				KeepTarget(targets, "power:" + power.indexer);
				NumberCell(power.Value(HandPowerField::ManaCost));
				NumberCell(power.Value(HandPowerField::BaseDamage));
				NumberCell(power.Value(HandPowerField::BaseCooldownTime));
			}
			ImGui::EndTable();
		}
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("details"))
	{
		if (selected != entt::null && registry.Valid(selected) && registry.Has<HandPower>(selected))
		{
			DrawDetails(registry, commands, status, selected, targets);
		}
		else
		{
			ImGui::TextDisabled("Click a hand power to change it.");
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

} // namespace moa::editor
