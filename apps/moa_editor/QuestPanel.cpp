/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "QuestPanel.h"

#include <cctype>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <glm/vec2.hpp>
#include <imgui.h>

#include "ECS/Commands/QuestCommands.h"
#include "ECS/Components/Quests.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"

namespace moa::editor
{

namespace
{
using ecs::components::Quest;
using ecs::components::QuestSaveData;
using ecs::components::SelectedQuest;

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

[[nodiscard]] std::string StatusText(const Quest& quest, const gamestate::Quest* saved)
{
	if (quest.status)
	{
		return std::string(gamestate::QuestStatusName(*quest.status));
	}
	return saved != nullptr ? saved->statusText : std::string("?");
}

/// One read-only row of the field table.
void FieldRow(std::string_view key, std::string_view value)
{
	ImGui::TableNextRow();
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(key.data(), key.data() + key.size());
	ImGui::TableNextColumn();
	if (value.empty())
	{
		ImGui::TextDisabled("(empty)");
	}
	else
	{
		ImGui::TextWrapped("%.*s", static_cast<int>(value.size()), value.data());
	}
}

[[nodiscard]] std::string Joined(const std::vector<std::string>& texts)
{
	std::string out;
	for (const auto& text : texts)
	{
		out += out.empty() ? "" : ", ";
		out += text;
	}
	return out;
}

void DrawDetails(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                 entt::entity entity, const gamestate::Quest* saved, ecs::components::ScriptTargets* targets)
{
	const auto& quest = registry.Get<Quest>(entity);
	ImGui::TextUnformatted(quest.id.c_str());
	if (saved != nullptr && !saved->recordType.empty())
	{
		ImGui::TextDisabled("%s", saved->recordType.c_str());
	}
	ImGui::Separator();

	// The status is the only field that the editor changes.
	if (quest.status)
	{
		ImGui::SetNextItemWidth(-1.0f);
		const auto current = std::string(gamestate::QuestStatusName(*quest.status));
		if (ImGui::BeginCombo("##status", current.c_str()))
		{
			for (const auto option : gamestate::k_QuestStatuses)
			{
				const auto name = std::string(gamestate::QuestStatusName(option));
				if (ImGui::Selectable(name.c_str(), option == *quest.status) && option != *quest.status)
				{
					if (auto command = ecs::commands::MakeSetQuestStatus(registry, entity, option); command)
					{
						commands.Execute(std::move(*command));
						status.clear();
					}
					else
					{
						status = command.GetError().message;
					}
				}
				KeepTarget(targets, "quest.status:" + name);
			}
			ImGui::EndCombo();
		}
		KeepTarget(targets, "quest.status");
		ImGui::SameLine();
		ImGui::TextDisabled("(?)");
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("The status of the quest when a new game starts (m_status).\n"
			                  "The game sets the status of the quest in the scene to this value.");
		}
	}
	else
	{
		ImGui::Text("Status: %s (not a known status; read only)", StatusText(quest, saved).c_str());
	}

	if (saved == nullptr)
	{
		return;
	}
	ImGui::Spacing();
	ImGui::TextDisabled("Read only: the effect of these fields in the game is not known.");
	constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
	if (ImGui::BeginTable("fields", 2, k_Flags))
	{
		ImGui::TableSetupColumn("Field", ImGuiTableColumnFlags_WidthFixed, 170.0f);
		ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
		FieldRow("m_questGiver", saved->questGiver);
		FieldRow("m_hasSpawnedQuestGiver", std::to_string(saved->hasSpawnedQuestGiver));
		FieldRow("m_sectionFlowFileName", saved->sectionFlowFileName);
		FieldRow("m_sectionFlowFileNames", Joined(saved->sectionFlowFileNames));
		FieldRow("m_challengeText", saved->challengeText);
		FieldRow("m_challengeSpriteName", saved->challengeSpriteName);
		FieldRow("m_resourceReward",
		         saved->resourceRewards == 0 ? std::string {} : std::to_string(saved->resourceRewards) + " rewards");
		FieldRow("m_giftReward", Joined(saved->giftRewards));
		FieldRow("m_nightCardReward", Joined(saved->nightCardRewards));
		for (const auto& field : saved->recordFields)
		{
			FieldRow(field.key, field.text);
		}
		ImGui::EndTable();
	}
}
} // namespace

void QuestPanel::Draw(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open)
{
	if (!open)
	{
		return;
	}
	ImGui::SetNextWindowPos({950.0f, 520.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({640.0f, 370.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Quests", &open))
	{
		ImGui::End();
		return;
	}

	auto& context = registry.Context();
	const auto* saveData = context.find<QuestSaveData>();
	const gamestate::QuestSave* save = saveData != nullptr && saveData->save ? &*saveData->save : nullptr;
	auto* targets = context.find<ecs::components::ScriptTargets>();

	// The quests in the order of the save.
	std::vector<entt::entity> quests;
	for (const auto& [entity, quest] : registry.View<const Quest>().each())
	{
		quests.push_back(entity);
	}
	if (quests.empty())
	{
		ImGui::TextDisabled("No quests: the start map is not loaded, or its quests do not read.");
		ImGui::End();
		return;
	}
	std::ranges::sort(quests, {}, [&](entt::entity entity) { return registry.Get<Quest>(entity).sourceIndex; });
	const auto savedQuest = [&](const Quest& quest) -> const gamestate::Quest* {
		return save != nullptr && quest.sourceIndex < save->quests.size() ? &save->quests[quest.sourceIndex] : nullptr;
	};

	ImGui::SetNextItemWidth(220.0f);
	ImGui::InputTextWithHint("##filter", "Filter", _filter.data(), _filter.size());
	const std::string_view filter(_filter.data());

	auto selected = entt::entity {entt::null};
	for (const auto entity : registry.View<SelectedQuest>())
	{
		selected = entity;
	}

	if (ImGui::BeginChild("list", {300.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
	{
		constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
		if (ImGui::BeginTable("quests", 2, k_Flags))
		{
			ImGui::TableSetupColumn("Quest", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed);
			for (const auto entity : quests)
			{
				const auto& quest = registry.Get<Quest>(entity);
				if (!filter.empty() && !Contains(quest.id, filter))
				{
					continue;
				}
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const auto label = quest.id + "##" + std::to_string(quest.sourceIndex);
				if (ImGui::Selectable(label.c_str(), entity == selected, ImGuiSelectableFlags_SpanAllColumns))
				{
					registry.Raw().clear<SelectedQuest>();
					registry.Assign<SelectedQuest>(entity);
					selected = entity;
				}
				KeepTarget(targets, "quest:" + quest.id);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%s", StatusText(quest, savedQuest(quest)).c_str());
			}
			ImGui::EndTable();
		}
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("details"))
	{
		if (selected != entt::null && registry.Valid(selected) && registry.Has<Quest>(selected))
		{
			DrawDetails(registry, commands, status, selected, savedQuest(registry.Get<Quest>(selected)), targets);
		}
		else
		{
			ImGui::TextDisabled("Click a quest to show its fields.");
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

} // namespace moa::editor
