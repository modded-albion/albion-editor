/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ExportCheckDialog.h"

#include <algorithm>
#include <format>

#include <imgui.h>

#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "Editor/ExportCheck.h"

namespace moa::editor
{

namespace
{
constexpr auto k_Title = "Check of the start map";
constexpr ImVec4 k_ErrorColour {1.0f, 0.4f, 0.35f, 1.0f};
constexpr ImVec4 k_WarningColour {1.0f, 0.8f, 0.35f, 1.0f};

void KeepTarget(ecs::Registry& registry, const std::string& name)
{
	if (auto* targets = registry.Context().find<ecs::components::ScriptTargets>(); targets != nullptr)
	{
		const auto low = ImGui::GetItemRectMin();
		const auto high = ImGui::GetItemRectMax();
		targets->points.insert_or_assign(name, glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
	}
}
} // namespace

bool ExportCheckDialog::Ask(Action action, resources::ResourcesInterface& resources, const ecs::Registry& registry,
                            std::string& status)
{
	auto check = CheckStartMap(resources, registry);
	if (!check)
	{
		// The write itself tells the user what is wrong.
		return action != Action::None;
	}
	_issues = std::move(check->issues);
	_inOriginal = check->inOriginal;
	_action = action;
	if (_issues.empty() && action != Action::None)
	{
		return true;
	}
	_open = true;
	status = _issues.empty() ? "The check found no problems in the edits"
	                         : std::format("The check found {} problems in the edits", _issues.size());
	return false;
}

ExportCheckDialog::Action ExportCheckDialog::Draw(ecs::Registry& registry)
{
	if (_open)
	{
		ImGui::OpenPopup(k_Title);
		_open = false;
	}
	ImGui::SetNextWindowSize({620.0f, 360.0f}, ImGuiCond_Appearing);
	if (!ImGui::BeginPopupModal(k_Title, nullptr))
	{
		return Action::None;
	}
	Action confirmed = Action::None;
	const bool errors = std::ranges::any_of(
	    _issues, [](const gamestate::CheckIssue& issue) { return issue.level == gamestate::CheckLevel::Error; });
	if (_issues.empty())
	{
		ImGui::TextWrapped("The edits have no problems that the check knows.");
	}
	else
	{
		ImGui::TextWrapped("The game can refuse, lose or change these objects of the edits:");
	}
	ImGui::TextDisabled("%zu more issues are in the original start map too. The check does not show them.", _inOriginal);
	const float footer = ImGui::GetFrameHeightWithSpacing() * 1.5f;
	if (ImGui::BeginChild("issues", {0.0f, -footer}, ImGuiChildFlags_Borders))
	{
		for (const auto& issue : _issues)
		{
			const bool error = issue.level == gamestate::CheckLevel::Error;
			ImGui::TextColored(error ? k_ErrorColour : k_WarningColour, "%s", error ? "Error" : "Warning");
			ImGui::SameLine();
			ImGui::TextWrapped("%s %s%s: %s", std::string(gamestate::ToString(issue.kind)).c_str(), issue.name.c_str(),
			                   issue.added ? " (new)" : "", issue.message.c_str());
		}
	}
	ImGui::EndChild();
	if (_action != Action::None)
	{
		ImGui::BeginDisabled(errors);
		if (ImGui::Button(errors ? "Correct the errors first" : "Write anyway"))
		{
			confirmed = _action;
			ImGui::CloseCurrentPopup();
		}
		KeepTarget(registry, "check.write");
		ImGui::EndDisabled();
		ImGui::SameLine();
	}
	if (ImGui::Button(_action != Action::None ? "Stop" : "Close"))
	{
		ImGui::CloseCurrentPopup();
	}
	KeepTarget(registry, "check.close");
	ImGui::EndPopup();
	return confirmed;
}

} // namespace moa::editor
