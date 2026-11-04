/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ScriptPanel.h"

#include <cctype>
#include <cstdint>

#include <algorithm>
#include <format>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/ScriptEdit.h>

#include "ECS/Commands/ScriptCommands.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "Resources/Loaders.h"
#include "Resources/ResourcesInterface.h"
#include "ScriptWidgets.h"

namespace moa::editor
{

namespace
{
using ecs::components::FlowScript;
using ecs::components::ScriptFunctions;
using ecs::components::ScriptText;
using ecs::components::SelectedScript;
using maparser::Severity;
using maparser::TokenKind;

/// The merge keys of the edits of this panel have the entity in the high bits, so that an edit of one script never
/// joins an edit of another.
[[nodiscard]] uint64_t MergeKey(entt::entity entity, uint32_t part)
{
	return (static_cast<uint64_t>(entt::to_integral(entity)) << 16u) | (0x5c00u + part);
}

/// Open a flow script: read its original text through the cache, and give the entity its text.
bool OpenScript(ecs::Registry& registry, resources::ResourcesInterface& resources, entt::entity entity, std::string& status)
{
	if (registry.Has<ScriptText>(entity))
	{
		return true;
	}
	namespace ids = resources::ids;
	const auto& script = registry.Get<FlowScript>(entity);
	auto gameData = resources.GetGameData()[ids::k_GameData.value()];
	if (!gameData)
	{
		status = "the game data is not open";
		return false;
	}
	const resources::FlowScriptEntry entry {.path = script.path, .name = script.name, .pathId = script.pathId};
	auto original = resources::LoadResourceAt(resources.GetFlowScripts(), ids::FlowScriptId(script.path), *gameData, entry);
	if (!original)
	{
		status = std::format("the script '{}' does not read (see the log)", script.path);
		return false;
	}
	registry.AssignOrReplace<ScriptText>(entity, ecs::components::MakeScriptText(original->text, Functions(registry)));
	return true;
}

[[nodiscard]] bool IsEdited(resources::ResourcesInterface& resources, const FlowScript& script, const ScriptText* text)
{
	if (text == nullptr)
	{
		return false;
	}
	const auto original = resources.GetFlowScripts()[resources::ids::FlowScriptId(script.path)];
	return original && original->text != text->text;
}

} // namespace

void ScriptPanel::ShowRequestedSection(ecs::Registry& registry, resources::ResourcesInterface& resources, std::string& status)
{
	auto* request = registry.Context().find<ecs::components::ScriptSectionRequest>();
	if (request == nullptr)
	{
		return;
	}
	const auto wanted = *request;
	registry.Context().erase<ecs::components::ScriptSectionRequest>();
	for (const auto& [entity, script] : registry.View<const FlowScript>().each())
	{
		if (script.path != wanted.path)
		{
			continue;
		}
		if (!OpenScript(registry, resources, entity, status))
		{
			return;
		}
		registry.Raw().clear<SelectedScript>();
		registry.Assign<SelectedScript>(entity);
		// The game takes the first section whose header ends with the name.
		for (const auto& section : registry.Get<ScriptText>(entity).script.sections)
		{
			if (section.name == wanted.section || section.name.ends_with(wanted.section))
			{
				_requestedLine = section.header;
				return;
			}
		}
		status = std::format("the script '{}' has no section '{}'", wanted.path, wanted.section);
		return;
	}
	status = std::format("no flow script has the path '{}'", wanted.path);
}

void ScriptPanel::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources,
                       ecs::systems::CommandSystemInterface& commands, std::string& status, bool& open)
{
	if (!open)
	{
		return;
	}
	bool showFlows = false;
	if (registry.Context().contains<ecs::components::ScriptSectionRequest>())
	{
		ShowRequestedSection(registry, resources, status);
		ImGui::SetNextWindowFocus();
		showFlows = true;
	}
	bool showTables = false;
	if (const auto* request = registry.Context().find<ecs::components::TableStatementRequest>(); request != nullptr)
	{
		_tables.Show(registry, request->entity);
		registry.Context().erase<ecs::components::TableStatementRequest>();
		ImGui::SetNextWindowFocus();
		showTables = true;
	}
	ImGui::SetNextWindowPos({300.0f, 120.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({1100.0f, 700.0f}, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Scripts", &open))
	{
		ImGui::End();
		return;
	}
	if (!ImGui::BeginTabBar("kinds"))
	{
		ImGui::End();
		return;
	}
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const bool flows = ImGui::BeginTabItem("Flow scripts", nullptr, showFlows ? ImGuiTabItemFlags_SetSelected : 0);
	KeepTarget(targets, "script.tab.flows");
	if (flows)
	{
		DrawFlowScripts(registry, resources, commands, status);
		ImGui::EndTabItem();
	}
	const bool tables = ImGui::BeginTabItem("Table statements", nullptr, showTables ? ImGuiTabItemFlags_SetSelected : 0);
	KeepTarget(targets, "script.tab.tables");
	if (tables)
	{
		_tables.Draw(registry, resources, commands, status);
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();
	ImGui::End();
}

void ScriptPanel::DrawFlowScripts(ecs::Registry& registry, resources::ResourcesInterface& resources,
                                  ecs::systems::CommandSystemInterface& commands, std::string& status)
{
	if (registry.View<const FlowScript>().empty())
	{
		ImGui::TextDisabled("No flow scripts: the game data is not loaded, or its scripts do not read.");
		return;
	}
	if (ImGui::BeginChild("scripts", {300.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
	{
		DrawList(registry, resources, status);
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("script"))
	{
		auto selected = entt::entity {entt::null};
		for (const auto entity : registry.View<SelectedScript>())
		{
			selected = entity;
		}
		if (selected != entt::null && registry.Valid(selected) && registry.Has<ScriptText>(selected))
		{
			if (selected != _shown)
			{
				_shown = selected;
				_line.reset();
				_scrollTo.reset();
				_lineTextFresh = false;
				_wholeTextBuffer = registry.Get<ScriptText>(selected).text;
			}
			if (_requestedLine)
			{
				_line = _requestedLine;
				_scrollTo = _requestedLine;
				_lineTextFresh = false;
				_requestedLine.reset();
			}
			DrawScript(registry, commands, status, selected);
		}
		else
		{
			ImGui::TextDisabled("Click a script to open it.");
		}
	}
	ImGui::EndChild();
}

void ScriptPanel::DrawList(ecs::Registry& registry, resources::ResourcesInterface& resources, std::string& status)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##filter", "Filter the paths", _filter.data(), _filter.size());
	KeepTarget(targets, "script.filter");
	const std::string_view filter(_filter.data());
	ImGui::TextDisabled("The game runs the scripts in flows/.");

	const auto count = registry.Raw().storage<FlowScript>().size();
	if (count != _listedCount || filter != _listedFilter)
	{
		_listedCount = count;
		_listedFilter = filter;
		_listed.clear();
		for (const auto& [entity, script] : registry.View<const FlowScript>().each())
		{
			if (filter.empty() || Contains(script.path, filter))
			{
				_listed.push_back(entity);
			}
		}
		// The scripts that the game runs come first.
		std::ranges::sort(_listed, [&](entt::entity a, entt::entity b) {
			const auto& pathA = registry.Get<FlowScript>(a).path;
			const auto& pathB = registry.Get<FlowScript>(b).path;
			const bool otherA = !pathA.starts_with("flows/");
			const bool otherB = !pathB.starts_with("flows/");
			return otherA != otherB ? otherB : pathA < pathB;
		});
	}
	const auto& scripts = _listed;

	if (ImGui::BeginChild("list"))
	{
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(scripts.size()));
		while (clipper.Step())
		{
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
			{
				const auto entity = scripts[static_cast<size_t>(row)];
				if (!registry.Raw().valid(entity) || !registry.Has<FlowScript>(entity))
				{
					// The list is older than a change of the scripts; the next frame makes it again.
					_listedCount = SIZE_MAX;
					continue;
				}
				const auto& script = registry.Get<FlowScript>(entity);
				const auto* text = registry.TryGet<ScriptText>(entity);
				const bool edited = IsEdited(resources, script, text);
				const auto label = std::format("{}{}##{}", script.path, edited ? " *" : "", script.pathId);
				if (ImGui::Selectable(label.c_str(), registry.Has<SelectedScript>(entity)))
				{
					if (OpenScript(registry, resources, entity, status))
					{
						registry.Raw().clear<SelectedScript>();
						registry.Assign<SelectedScript>(entity);
					}
				}
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("TextAsset '%s', path id %lld", script.name.c_str(),
					                  static_cast<long long>(script.pathId));
				}
				KeepTarget(targets, "script:" + script.path);
			}
		}
	}
	ImGui::EndChild();
}

void ScriptPanel::DrawScript(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                             entt::entity entity)
{
	const auto& script = registry.Get<FlowScript>(entity);
	const auto& text = registry.Get<ScriptText>(entity);
	const auto errors = std::ranges::count(text.script.diagnostics, Severity::Error, &maparser::Diagnostic::severity);
	const auto warnings = text.script.diagnostics.size() - static_cast<size_t>(errors);
	ImGui::TextUnformatted(script.path.c_str());
	ImGui::SameLine();
	ImGui::TextDisabled("(TextAsset '%s', path id %lld, %zu bytes)", script.name.c_str(), static_cast<long long>(script.pathId),
	                    text.text.size());
	ImGui::TextColored(ImColor(errors > 0 ? SeverityColour(Severity::Error) : IM_COL32(120, 200, 120, 255)), "%td errors",
	                   errors);
	ImGui::SameLine();
	ImGui::TextColored(ImColor(warnings > 0 ? SeverityColour(Severity::Warning) : IM_COL32(120, 200, 120, 255)), "%zu warnings",
	                   warnings);
	ImGui::SameLine();
	ImGui::TextDisabled("| %zu sections, %zu lines", text.script.sections.size(), text.script.lines.size());

	if (!text.script.sections.empty())
	{
		ImGui::SetNextItemWidth(260.0f);
		const auto current = _line ? text.script.lines[std::min(*_line, text.script.lines.size() - 1)].section : -1;
		const auto preview = current >= 0 ? text.script.sections[static_cast<size_t>(current)].name : std::string("Section");
		if (ImGui::BeginCombo("##section", preview.c_str()))
		{
			for (size_t i = 0; i < text.script.sections.size(); ++i)
			{
				const auto& section = text.script.sections[i];
				const auto label = std::format("{}##{}", section.name, i);
				if (ImGui::Selectable(label.c_str(), static_cast<int32_t>(i) == current))
				{
					_line = section.header;
					_scrollTo = section.header;
					_lineTextFresh = false;
				}
			}
			ImGui::EndCombo();
		}
		KeepTarget(registry.Context().find<ecs::components::ScriptTargets>(), "script.sections");
		ImGui::SameLine();
	}
	if (ImGui::Checkbox("Edit all of the text", &_wholeText) && _wholeText)
	{
		_wholeTextBuffer = text.text;
	}
	ImGui::Separator();

	if (_wholeText)
	{
		DrawWholeText(registry, commands, status, entity);
		return;
	}
	const auto editorHeight = ImGui::GetFrameHeightWithSpacing() * 9.0f;
	if (ImGui::BeginChild("lines", {0.0f, -editorHeight}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar))
	{
		DrawLines(registry, entity);
	}
	ImGui::EndChild();
	DrawLineEditor(registry, commands, status, entity);
}

void ScriptPanel::DrawLines(ecs::Registry& registry, entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto* functions = Functions(registry);
	const auto& text = registry.Get<ScriptText>(entity);
	const auto& lines = text.script.lines;
	const auto& diagnostics = text.script.diagnostics;
	const auto lineHeight = ImGui::GetTextLineHeightWithSpacing();
	const auto gutter = ImGui::CalcTextSize("0").x * k_GutterCharacters;
	if (_scrollTo)
	{
		ImGui::SetScrollY(static_cast<float>(*_scrollTo) * lineHeight);
		_scrollTo.reset();
	}
	if (_layoutText != text.text || _layoutFontSize != ImGui::GetFontSize())
	{
		_layoutText = text.text;
		_layoutFontSize = ImGui::GetFontSize();
		_layout.assign(lines.size(), {});
	}
	auto* drawList = ImGui::GetWindowDrawList();
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(lines.size()), lineHeight);
	while (clipper.Step())
	{
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
		{
			const auto index = static_cast<size_t>(row);
			const auto& line = lines[index];
			ImGui::PushID(row);
			auto& positions = _layout[index];
			if (positions.empty())
			{
				positions = BytePositions(text.text, line.span);
			}
			const auto width = gutter + positions.back() + 8.0f;
			if (ImGui::Selectable("##line", _line == index, ImGuiSelectableFlags_AllowOverlap,
			                      {std::max(width, ImGui::GetContentRegionAvail().x), 0.0f}))
			{
				_line = index;
				_lineTextFresh = false;
			}
			KeepTarget(targets, std::format("script.line:{}", index + 1));
			const auto origin = ImGui::GetItemRectMin();
			const bool hovered = ImGui::IsItemHovered();

			const auto number = std::format("{:>5}", index + 1);
			drawList->AddText(origin, IM_COL32(110, 110, 110, 255), number.c_str());
			const auto textX = origin.x + gutter;
			const auto xAt = [&](size_t position) {
				const auto clamped = std::clamp(position, line.span.begin, line.span.end);
				return textX + positions[clamped - line.span.begin];
			};
			size_t column = 0;
			for (const auto& token : line.tokens)
			{
				const auto drawn = Expand(token.span.In(text.text), column);
				drawList->AddText({xAt(token.span.begin), origin.y}, TokenColour(token.kind), drawn.c_str());
			}

			const auto [first, last] = std::ranges::equal_range(diagnostics, index, {}, &maparser::Diagnostic::line);
			for (auto it = first; it != last; ++it)
			{
				const auto colour = SeverityColour(it->severity);
				const auto y = origin.y + ImGui::GetTextLineHeight();
				const auto x0 = xAt(it->span.begin);
				const auto x1 = std::max(xAt(it->span.end), x0 + 6.0f);
				drawList->AddLine({x0, y}, {x1, y}, colour, 1.5f);
				drawList->AddRectFilled({origin.x + gutter - 6.0f, origin.y + 2.0f},
				                        {origin.x + gutter - 2.0f, origin.y + lineHeight - 4.0f}, colour);
			}

			if (hovered)
			{
				const auto mouse = ImGui::GetIO().MousePos.x;
				std::optional<size_t> under;
				for (auto position = line.span.begin; position < line.span.end; ++position)
				{
					if (mouse >= xAt(position) && mouse < xAt(position + 1))
					{
						under = position;
						break;
					}
				}
				const auto token =
				    under ? std::ranges::find_if(line.tokens, [&](const maparser::Token& t) { return t.span.Contains(*under); })
				          : line.tokens.end();
				const bool function = token != line.tokens.end() && token->kind == TokenKind::Function;
				if (first != last || function)
				{
					ImGui::BeginTooltip();
					for (auto it = first; it != last; ++it)
					{
						ImGui::TextColored(ImColor(SeverityColour(it->severity)), "%s: %s",
						                   it->severity == Severity::Error ? "Error" : "Warning", it->message.c_str());
					}
					if (function && functions != nullptr)
					{
						if (first != last)
						{
							ImGui::Separator();
						}
						FunctionHelp(*functions->table, token->span.In(text.text));
					}
					ImGui::EndTooltip();
				}
			}
			ImGui::PopID();
		}
	}
}

void ScriptPanel::DrawLineEditor(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                                 entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto* functions = Functions(registry);
	const auto& text = registry.Get<ScriptText>(entity);
	if (!_line || *_line >= text.script.lines.size())
	{
		ImGui::TextDisabled("Click a line to change it. Hover a function for its help; hover a mark for its problem.");
		return;
	}
	const auto index = *_line;
	const auto& line = text.script.lines[index];
	const auto lineText = std::string(line.span.In(text.text));
	if (!_lineTextFresh)
	{
		_lineText = lineText;
		_lineTextFresh = true;
	}

	ImGui::Text("Line %zu", index + 1);
	ImGui::SameLine();
	Completion completion {.table = functions != nullptr ? functions->table.get() : nullptr, .cursor = 0};
	ImGui::SetNextItemWidth(-1.0f);
	const auto flags =
	    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackAlways;
	const bool entered = ImGui::InputText("##lineedit", &_lineText, flags, CompletionCallback, &completion);
	KeepTarget(targets, "script.lineedit");
	const bool active = ImGui::IsItemActive();
	if ((entered || ImGui::IsItemDeactivatedAfterEdit()) && _lineText != lineText)
	{
		auto edit = maparser::SetLine(line, _lineText);
		auto command = edit ? ecs::commands::MakeEditScript(
		                          registry, entity, std::span(&*edit, 1),
		                          std::format("Change line {} of {}", index + 1, registry.Get<FlowScript>(entity).name), 0)
		                    : Result<std::unique_ptr<ecs::commands::ChangeScriptText>>(edit.GetError());
		if (command)
		{
			commands.Execute(std::move(*command));
		}
		else
		{
			status = command.GetError().message;
		}
		_lineTextFresh = false;
		return;
	}
	if (!active && _lineText != lineText)
	{
		// An undo or a redo changed the line: show its new text.
		_lineText = lineText;
	}

	// The functions that start with the word before the cursor.
	if (active && completion.table != nullptr)
	{
		const auto word = maparser::WordBefore(_lineText, static_cast<size_t>(completion.cursor));
		if (!word.Empty())
		{
			const auto matches = completion.table->StartingWith(word.In(_lineText), k_MaxCompletions);
			if (!matches.empty() && !(matches.size() == 1 && matches.front()->name == word.In(_lineText)))
			{
				std::string names;
				for (const auto* match : matches)
				{
					names += (names.empty() ? "" : "  ") + match->name;
				}
				ImGui::TextDisabled("Tab: %s", names.c_str());
			}
		}
	}

	// The arguments of each call of the line, one field for each.
	if (line.kind != maparser::LineKind::Statement || line.calls.empty())
	{
		return;
	}
	if (ImGui::BeginChild("arguments", {0.0f, 0.0f}, ImGuiChildFlags_None))
	{
		constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
		bool anyActive = false;
		for (size_t c = 0; c < line.calls.size(); ++c)
		{
			const auto& call = line.calls[c];
			const auto* function = functions != nullptr ? functions->table->Find(call.nameText) : nullptr;
			const auto* overload = function != nullptr ? maparser::BestOverload(*function, call) : nullptr;
			if (overload != nullptr)
			{
				ImGui::TextUnformatted(maparser::Signature(*function, *overload).c_str());
			}
			else
			{
				ImGui::Text("%s (no overload takes %zu arguments)", call.nameText.c_str(), call.CountedArguments());
			}
			if (call.arguments.empty() || !ImGui::BeginTable(std::format("call{}", c).c_str(), 2, k_Flags))
			{
				continue;
			}
			ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthFixed, 260.0f);
			ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
			size_t counted = 0;
			for (size_t a = 0; a < call.arguments.size(); ++a)
			{
				const auto& argument = call.arguments[a];
				ImGui::PushID(static_cast<int>(c * 1000 + a));
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (!argument.counted)
				{
					ImGui::TextDisabled("(empty: the game drops it)");
				}
				else if (overload != nullptr && counted < overload->parameters.size())
				{
					const auto& parameter = overload->parameters[counted];
					ImGui::Text("%s", parameter.name.c_str());
					if (ImGui::IsItemHovered())
					{
						ImGui::SetTooltip("%s: %s", parameter.type.c_str(),
						                  std::string(maparser::ValueForm(parameter)).c_str());
					}
				}
				else
				{
					ImGui::Text("argument %zu", a + 1);
				}
				counted += argument.counted ? 1 : 0;
				ImGui::TableNextColumn();
				auto value = FieldValue(text.text, argument);
				auto& buffer = _argumentBuffers[{c, a}];
				if (!_argumentsActive)
				{
					buffer = value;
				}
				ImGui::SetNextItemWidth(-1.0f);
				ImGui::InputText("##value", &buffer);
				KeepTarget(targets, std::format("script.arg:{}.{}", c + 1, a + 1));
				anyActive = anyActive || ImGui::IsItemActive();
				if (ImGui::IsItemDeactivatedAfterEdit() && buffer != value)
				{
					auto edit = maparser::SetArgument(argument, buffer);
					auto command = edit ? ecs::commands::MakeEditScript(
					                          registry, entity, std::span(&*edit, 1),
					                          std::format("Set an argument of {} on line {}", call.nameText, index + 1),
					                          MergeKey(entity, static_cast<uint32_t>(index)))
					                    : Result<std::unique_ptr<ecs::commands::ChangeScriptText>>(edit.GetError());
					if (command)
					{
						commands.Execute(std::move(*command));
						commands.EndMerge();
					}
					else
					{
						status = command.GetError().message;
					}
					_lineTextFresh = false;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		_argumentsActive = anyActive;
	}
	ImGui::EndChild();
}

void ScriptPanel::DrawWholeText(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                                entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& text = registry.Get<ScriptText>(entity);
	if (ImGui::Button("Apply"))
	{
		if (auto command = ecs::commands::MakeSetScriptText(
		        registry, entity, _wholeTextBuffer, std::format("Change the text of {}", registry.Get<FlowScript>(entity).name),
		        0);
		    command)
		{
			commands.Execute(std::move(*command));
		}
		else
		{
			status = command.GetError().message;
		}
	}
	KeepTarget(targets, "script.apply");
	ImGui::SameLine();
	if (ImGui::Button("Discard the changes"))
	{
		_wholeTextBuffer = text.text;
	}
	ImGui::SameLine();
	ImGui::TextDisabled(_wholeTextBuffer == text.text ? "No change." : "Not applied.");
	ImGui::InputTextMultiline("##whole", &_wholeTextBuffer, {-1.0f, -1.0f}, ImGuiInputTextFlags_AllowTabInput);
	KeepTarget(targets, "script.text");
}

} // namespace moa::editor
