/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "TableStatementView.h"

#include <cstdint>

#include <algorithm>
#include <format>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/ScriptEdit.h>
#include <moa/maparser/TableStatement.h>

#include "ECS/Commands/TableStatementCommands.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "Editor/TableStatements.h"
#include "Resources/ResourcesInterface.h"
#include "ScriptWidgets.h"

namespace moa::editor
{

namespace
{
using ecs::components::SelectedTableStatement;
using ecs::components::TableStatement;
using ecs::components::TableStatementText;
using maparser::Severity;
using CommandResult = Result<std::unique_ptr<ecs::commands::ChangeTableStatement>>;

/// The merge keys of the edits of this view have the entity in the high bits, so that an edit of one field never joins
/// an edit of another.
[[nodiscard]] uint64_t MergeKey(entt::entity entity, uint32_t part)
{
	return (static_cast<uint64_t>(entt::to_integral(entity)) << 16u) | (0x7a00u + part);
}

/// The table that gives the help, the completion and the parameter names of a form: the `MAParser` functions, or the
/// commands of a form with its own grammar.
[[nodiscard]] const maparser::FunctionTable* HelpTable(const ecs::Registry& registry, maparser::StatementForm form)
{
	if (const auto* commands = maparser::FormCommands(form); commands != nullptr)
	{
		return commands;
	}
	const auto* functions = Functions(registry);
	return functions != nullptr ? functions->table.get() : nullptr;
}

[[nodiscard]] std::string TargetName(const TableStatement& field)
{
	return std::format("table.row:{}/{}/{}", field.table, field.row, field.key);
}

[[nodiscard]] std::pair<size_t, size_t> Problems(const maparser::Script& script)
{
	const auto errors =
	    static_cast<size_t>(std::ranges::count(script.diagnostics, Severity::Error, &maparser::Diagnostic::severity));
	return {errors, script.diagnostics.size() - errors};
}

void Execute(ecs::systems::CommandSystemInterface& commands, std::string& status, CommandResult command, bool endMerge)
{
	if (!command)
	{
		status = command.GetError().message;
		return;
	}
	commands.Execute(std::move(*command));
	if (endMerge)
	{
		commands.EndMerge();
	}
}

} // namespace

void TableStatementView::Show(ecs::Registry& registry, entt::entity entity)
{
	if (!registry.Valid(entity) || !registry.Has<TableStatement>(entity))
	{
		return;
	}
	registry.Raw().clear<SelectedTableStatement>();
	registry.Assign<SelectedTableStatement>(entity);
	_scrollToSelected = true;
	_filter.fill('\0');
	_problemsOnly = false;
}

void TableStatementView::Draw(ecs::Registry& registry, resources::ResourcesInterface& resources,
                              ecs::systems::CommandSystemInterface& commands, std::string& status)
{
	if (registry.View<const TableStatement>().empty())
	{
		ImGui::TextDisabled("No table statements: the game data is not loaded, or its tables do not read.");
		return;
	}
	if (ImGui::BeginChild("fields", {340.0f, 0.0f}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX))
	{
		DrawList(registry, resources);
	}
	ImGui::EndChild();
	ImGui::SameLine();
	if (ImGui::BeginChild("field"))
	{
		auto selected = entt::entity {entt::null};
		for (const auto entity : registry.View<SelectedTableStatement>())
		{
			selected = entity;
		}
		if (selected != entt::null && registry.Valid(selected) && registry.Has<TableStatementText>(selected))
		{
			if (selected != _shown)
			{
				_shown = selected;
				_part.reset();
				_partTextFresh = false;
				_wholeTextBuffer = registry.Get<TableStatementText>(selected).text;
			}
			DrawField(registry, resources, commands, status, selected);
		}
		else
		{
			ImGui::TextDisabled("Click a field to show it.");
		}
	}
	ImGui::EndChild();
}

void TableStatementView::DrawList(ecs::Registry& registry, resources::ResourcesInterface& resources)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##filter", "Filter: table, row, field or text", _filter.data(), _filter.size());
	KeepTarget(targets, "table.filter");
	ImGui::Checkbox("Only fields with problems", &_problemsOnly);
	KeepTarget(targets, "table.problems");
	const std::string_view filter(_filter.data());

	std::map<std::string_view, std::vector<entt::entity>> byTable;
	for (const auto& [entity, field, text] : registry.View<const TableStatement, const TableStatementText>().each())
	{
		if (_problemsOnly && text.script.diagnostics.empty())
		{
			continue;
		}
		if (!filter.empty() && !Contains(field.table, filter) && !Contains(field.rowName, filter) &&
		    !Contains(field.key, filter) && !Contains(text.text, filter))
		{
			continue;
		}
		byTable[field.table].push_back(entity);
	}

	if (!ImGui::BeginChild("list"))
	{
		ImGui::EndChild();
		return;
	}
	for (const auto table : StatementTables())
	{
		auto it = byTable.find(table);
		if (it == byTable.end())
		{
			continue;
		}
		auto& entities = it->second;
		std::ranges::sort(entities, {}, [&](entt::entity entity) {
			const auto& field = registry.Get<TableStatement>(entity);
			return std::pair(field.row, field.key);
		});
		const auto header = std::format("{} ({})###{}", table, entities.size(), table);
		const bool open = ImGui::TreeNodeEx(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
		KeepTarget(targets, std::format("table:{}", table));
		if (!open)
		{
			continue;
		}
		for (const auto entity : entities)
		{
			const auto& field = registry.Get<TableStatement>(entity);
			const auto& text = registry.Get<TableStatementText>(entity);
			const auto [errors, warnings] = Problems(text.script);
			const bool edited = IsTableStatementEdited(resources, field, text);
			const auto label = std::format("{} . {}{}{}##{}", field.rowName, field.key, edited ? " *" : "",
			                               field.runs ? "" : " (not run)", entt::to_integral(entity));
			const bool selected = registry.Has<SelectedTableStatement>(entity);
			if (errors + warnings > 0)
			{
				ImGui::PushStyleColor(ImGuiCol_Text,
				                      ImColor(SeverityColour(errors > 0 ? Severity::Error : Severity::Warning)).Value);
			}
			if (ImGui::Selectable(label.c_str(), selected))
			{
				registry.Raw().clear<SelectedTableStatement>();
				registry.Assign<SelectedTableStatement>(entity);
			}
			if (errors + warnings > 0)
			{
				ImGui::PopStyleColor();
			}
			if (selected && _scrollToSelected)
			{
				ImGui::SetScrollHereY();
				_scrollToSelected = false;
			}
			if (ImGui::IsItemHovered())
			{
				ImGui::SetTooltip("%s\n%zu errors, %zu warnings", text.text.c_str(), errors, warnings);
			}
			KeepTarget(targets, TargetName(field));
		}
		ImGui::TreePop();
	}
	ImGui::EndChild();
}

void TableStatementView::DrawField(ecs::Registry& registry, resources::ResourcesInterface& resources,
                                   ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity entity)
{
	const auto& field = registry.Get<TableStatement>(entity);
	const auto& text = registry.Get<TableStatementText>(entity);
	const auto [errors, warnings] = Problems(text.script);
	ImGui::Text("%s . %s . %s", field.table.c_str(), field.rowName.c_str(), field.key.c_str());
	ImGui::SameLine();
	ImGui::TextDisabled("(row %d%s%s%s)", field.row, field.rowType.empty() ? "" : ", type ", field.rowType.c_str(),
	                    IsTableStatementEdited(resources, field, text) ? ", edited" : "");
	ImGui::TextWrapped("%s", std::string(maparser::Describe(field.form)).c_str());
	for (const auto& spec : maparser::StatementFields())
	{
		if (spec.table == field.table && spec.key == field.key)
		{
			const auto colour =
			    spec.runs ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled) : ImColor(SeverityColour(Severity::Warning)).Value;
			ImGui::TextColored(colour, "Runs: %s", std::string(spec.when).c_str());
			break;
		}
	}
	ImGui::TextColored(ImColor(errors > 0 ? SeverityColour(Severity::Error) : IM_COL32(120, 200, 120, 255)), "%zu errors",
	                   errors);
	ImGui::SameLine();
	ImGui::TextColored(ImColor(warnings > 0 ? SeverityColour(Severity::Warning) : IM_COL32(120, 200, 120, 255)), "%zu warnings",
	                   warnings);
	ImGui::SameLine();
	ImGui::TextDisabled("| %zu parts", text.script.lines.size());
	ImGui::SameLine();
	if (ImGui::Checkbox("Edit all of the text", &_wholeText) && _wholeText)
	{
		_wholeTextBuffer = text.text;
	}
	KeepTarget(registry.Context().find<ecs::components::ScriptTargets>(), "table.whole");
	ImGui::Separator();
	if (_wholeText)
	{
		DrawWholeText(registry, commands, status, entity);
		return;
	}
	const auto lineHeight = ImGui::GetTextLineHeightWithSpacing();
	const auto partsHeight =
	    std::min(static_cast<float>(text.script.lines.size()) * lineHeight + 12.0f, ImGui::GetContentRegionAvail().y * 0.5f);
	if (ImGui::BeginChild("parts", {0.0f, std::max(partsHeight, lineHeight * 2.0f)}, ImGuiChildFlags_Borders,
	                      ImGuiWindowFlags_HorizontalScrollbar))
	{
		DrawParts(registry, entity);
	}
	ImGui::EndChild();
	DrawPartEditor(registry, commands, status, entity);
}

void TableStatementView::DrawParts(ecs::Registry& registry, entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& field = registry.Get<TableStatement>(entity);
	const auto& text = registry.Get<TableStatementText>(entity);
	const auto* help = HelpTable(registry, field.form);
	const auto& lines = text.script.lines;
	const auto& diagnostics = text.script.diagnostics;
	const auto lineHeight = ImGui::GetTextLineHeightWithSpacing();
	const auto gutter = ImGui::CalcTextSize("0").x * k_GutterCharacters;
	auto* drawList = ImGui::GetWindowDrawList();
	for (size_t index = 0; index < lines.size(); ++index)
	{
		const auto& line = lines[index];
		ImGui::PushID(static_cast<int>(index));
		const auto positions = BytePositions(text.text, line.span);
		const auto separator = line.end.In(text.text);
		const bool shownSeparator = separator == "|" || separator == ";";
		const auto width = gutter + positions.back() + 24.0f;
		if (ImGui::Selectable("##part", _part == index, ImGuiSelectableFlags_AllowOverlap,
		                      {std::max(width, ImGui::GetContentRegionAvail().x), 0.0f}))
		{
			_part = index;
			_partTextFresh = false;
		}
		KeepTarget(targets, std::format("table.part:{}", index + 1));
		const auto origin = ImGui::GetItemRectMin();
		const bool hovered = ImGui::IsItemHovered();
		drawList->AddText(origin, IM_COL32(110, 110, 110, 255), std::format("{:>5}", index + 1).c_str());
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
		if (shownSeparator)
		{
			drawList->AddText({xAt(line.span.end) + 6.0f, origin.y}, IM_COL32(128, 128, 128, 255),
			                  std::string(separator).c_str());
		}
		const auto [first, last] = std::ranges::equal_range(diagnostics, index, {}, &maparser::Diagnostic::line);
		for (auto it = first; it != last; ++it)
		{
			const auto colour = SeverityColour(it->severity);
			const auto y = origin.y + ImGui::GetTextLineHeight();
			const auto x0 = it->span.begin >= line.span.end ? xAt(line.span.end) + 4.0f : xAt(it->span.begin);
			const auto x1 = std::max(it->span.begin >= line.span.end ? x0 + 8.0f : xAt(it->span.end), x0 + 6.0f);
			drawList->AddLine({x0, y}, {x1, y}, colour, 1.5f);
			drawList->AddRectFilled({origin.x + gutter - 6.0f, origin.y + 2.0f},
			                        {origin.x + gutter - 2.0f, origin.y + lineHeight - 4.0f}, colour);
		}
		if (hovered)
		{
			const auto mouse = ImGui::GetIO().MousePos.x;
			const auto* function = static_cast<const maparser::Call*>(nullptr);
			for (const auto& call : line.calls)
			{
				if (!call.name.Empty() && mouse >= xAt(call.name.begin) && mouse < xAt(call.name.end))
				{
					function = &call;
				}
			}
			if (first != last || function != nullptr)
			{
				ImGui::BeginTooltip();
				for (auto it = first; it != last; ++it)
				{
					ImGui::TextColored(ImColor(SeverityColour(it->severity)), "%s: %s",
					                   it->severity == Severity::Error ? "Error" : "Warning", it->message.c_str());
				}
				if (function != nullptr && help != nullptr)
				{
					if (first != last)
					{
						ImGui::Separator();
					}
					FunctionHelp(*help, function->nameText);
				}
				ImGui::EndTooltip();
			}
		}
		ImGui::PopID();
	}
}

void TableStatementView::DrawPartEditor(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands,
                                        std::string& status, entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& field = registry.Get<TableStatement>(entity);
	const auto& text = registry.Get<TableStatementText>(entity);
	const auto* help = HelpTable(registry, field.form);
	if (!_part || *_part >= text.script.lines.size())
	{
		ImGui::TextDisabled("Click a part to change it. Hover a function for its help; hover a mark for its problem.");
		return;
	}
	const auto index = *_part;
	const auto& line = text.script.lines[index];
	const auto partText = std::string(line.span.In(text.text));
	if (!_partTextFresh)
	{
		_partText = partText;
		_partTextFresh = true;
	}
	ImGui::Text("Part %zu", index + 1);
	ImGui::SameLine();
	Completion completion {.table = help, .cursor = 0};
	ImGui::SetNextItemWidth(-1.0f);
	const auto flags =
	    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackAlways;
	const bool entered = ImGui::InputText("##partedit", &_partText, flags, CompletionCallback, &completion);
	KeepTarget(targets, "table.partedit");
	const bool active = ImGui::IsItemActive();
	if ((entered || ImGui::IsItemDeactivatedAfterEdit()) && _partText != partText)
	{
		auto edit = maparser::SetLine(line, _partText);
		Execute(commands, status,
		        edit ? ecs::commands::MakeEditTableStatement(
		                   registry, entity, std::span(&*edit, 1),
		                   std::format("Change part {} of {} {}.{}", index + 1, field.table, field.rowName, field.key), 0)
		             : CommandResult(edit.GetError()),
		        false);
		_partTextFresh = false;
		return;
	}
	if (!active && _partText != partText)
	{
		// An undo or a redo changed the part: show its new text.
		_partText = partText;
	}
	if (active && help != nullptr)
	{
		CompletionHint(*help, _partText, completion.cursor);
	}

	if (line.calls.empty())
	{
		return;
	}
	if (!ImGui::BeginChild("arguments", {0.0f, 0.0f}, ImGuiChildFlags_None))
	{
		ImGui::EndChild();
		return;
	}
	constexpr auto k_Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
	bool anyActive = false;
	for (size_t c = 0; c < line.calls.size(); ++c)
	{
		const auto& call = line.calls[c];
		const auto* function = help != nullptr ? help->Find(call.nameText) : nullptr;
		const auto* overload = function != nullptr ? maparser::BestOverload(*function, call) : nullptr;
		if (overload != nullptr)
		{
			ImGui::TextUnformatted(maparser::Signature(*function, *overload).c_str());
		}
		else
		{
			ImGui::Text("%s (%zu arguments)", call.nameText.c_str(), call.CountedArguments());
		}
		if (call.arguments.empty() || !ImGui::BeginTable(std::format("call{}", c).c_str(), 2, k_Flags))
		{
			continue;
		}
		ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthFixed, 220.0f);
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
				ImGui::TextUnformatted(parameter.name.c_str());
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("%s: %s", parameter.type.c_str(), std::string(maparser::ValueForm(parameter)).c_str());
				}
			}
			else
			{
				ImGui::Text("argument %zu", a + 1);
			}
			counted += argument.counted ? 1 : 0;
			ImGui::TableNextColumn();
			const auto value = FieldValue(text.text, argument);
			auto& buffer = _argumentBuffers[{c, a}];
			if (!_argumentsActive)
			{
				buffer = value;
			}
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputText("##value", &buffer);
			KeepTarget(targets, std::format("table.arg:{}.{}", c + 1, a + 1));
			anyActive = anyActive || ImGui::IsItemActive();
			if (ImGui::IsItemDeactivatedAfterEdit() && buffer != value)
			{
				auto edit = maparser::SetArgument(argument, buffer);
				Execute(
				    commands, status,
				    edit ? ecs::commands::MakeEditTableStatement(registry, entity, std::span(&*edit, 1),
				                                                 std::format("Set an argument of {} in {} {}.{}", call.nameText,
				                                                             field.table, field.rowName, field.key),
				                                                 MergeKey(entity, static_cast<uint32_t>(index)))
				         : CommandResult(edit.GetError()),
				    true);
				_partTextFresh = false;
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}
	_argumentsActive = anyActive;
	ImGui::EndChild();
}

void TableStatementView::DrawWholeText(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands,
                                       std::string& status, entt::entity entity)
{
	auto* targets = registry.Context().find<ecs::components::ScriptTargets>();
	const auto& field = registry.Get<TableStatement>(entity);
	const auto& text = registry.Get<TableStatementText>(entity);
	if (ImGui::Button("Apply"))
	{
		Execute(commands, status,
		        ecs::commands::MakeSetTableStatement(registry, entity, _wholeTextBuffer,
		                                             std::format("Change {} {}.{}", field.table, field.rowName, field.key), 0),
		        false);
	}
	KeepTarget(targets, "table.apply");
	ImGui::SameLine();
	if (ImGui::Button("Discard the changes"))
	{
		_wholeTextBuffer = text.text;
	}
	ImGui::SameLine();
	ImGui::TextDisabled(_wholeTextBuffer == text.text ? "No change." : "Not applied.");
	ImGui::InputTextMultiline("##whole", &_wholeTextBuffer, {-1.0f, -1.0f}, ImGuiInputTextFlags_AllowTabInput);
	KeepTarget(targets, "table.text");
}

} // namespace moa::editor
