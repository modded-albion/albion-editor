/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/maparser/Functions.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include <nlohmann/json.hpp>

namespace moa::maparser
{

namespace
{
[[nodiscard]] char Lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] bool EqualNoCase(std::string_view a, std::string_view b)
{
	return std::ranges::equal(a, b, [](char x, char y) { return Lower(x) == Lower(y); });
}

[[nodiscard]] ValueKind KindOf(std::string_view type)
{
	if (type == "System.String")
	{
		return ValueKind::Text;
	}
	if (type == "System.Int32")
	{
		return ValueKind::Integer;
	}
	if (type == "System.Single")
	{
		return ValueKind::Number;
	}
	if (type == "System.Boolean")
	{
		return ValueKind::Flag;
	}
	if (type == "UnityEngine.Vector3")
	{
		return ValueKind::Position;
	}
	if (type == "UnityEngine.Quaternion")
	{
		return ValueKind::Rotation;
	}
	return ValueKind::Reference;
}

[[nodiscard]] bool IsInteger(std::string_view value)
{
	if (value.starts_with('-') || value.starts_with('+'))
	{
		value.remove_prefix(1);
	}
	return !value.empty() && std::ranges::all_of(value, [](char c) { return c >= '0' && c <= '9'; });
}

[[nodiscard]] bool IsNumber(std::string_view value)
{
	if (value.starts_with('-') || value.starts_with('+'))
	{
		value.remove_prefix(1);
	}
	const auto point = value.find('.');
	if (point == std::string_view::npos)
	{
		return IsInteger(value);
	}
	const auto whole = value.substr(0, point);
	const auto fraction = value.substr(point + 1);
	const auto digits = [](std::string_view part) {
		return std::ranges::all_of(part, [](char c) { return c >= '0' && c <= '9'; });
	};
	return digits(whole) && digits(fraction) && !(whole.empty() && fraction.empty());
}

/// The usual reference forms of the managed types, from the converters that the game registers for its scripts.
struct ReferenceForm
{
	std::string_view type;
	std::string_view form;
};

constexpr std::array k_ReferenceForms {
    ReferenceForm {.type = "MABuilding", .form = "Building[22] or Building[MetalMine]"},
    ReferenceForm {.type = "MAFlowCharacter", .form = "FlowCharacter[Name]"},
    ReferenceForm {.type = "MACharacterBase", .form = "Character[Name] or FlowCharacter[Name]"},
    ReferenceForm {.type = "NGMovingObject", .form = "Character[Name] or FlowCharacter[Name]"},
    ReferenceForm {.type = "MACreatureInfo", .form = "CreatureInfo[Zombie]"},
    ReferenceForm {.type = "NGDecoration", .form = "Decoration[MA_Tardis_Crypt]"},
    ReferenceForm {.type = "UnityEngine.GameObject", .form = "GameObject[Path/To/Object]"},
    ReferenceForm {.type = "MANightCardInfo", .form = "Card[Name]"},
    ReferenceForm {.type = "MAWorker", .form = "Worker[22]"},
    ReferenceForm {.type = "NGCarriableResource", .form = "Resource[Money]"},
    ReferenceForm {.type = "MAOrderInfo", .form = "OrderInfo[22]"},
    ReferenceForm {.type = "MAWorkerInfo", .form = "WorkerInfo[Name]"},
    ReferenceForm {.type = "MAGUIBase", .form = "GUI[MessageDialog]"},
    ReferenceForm {.type = "MAResearchInfo", .form = "ResearchInfo[Name]"},
    ReferenceForm {.type = "Block", .form = "Block[22].FactoryDoor"},
    ReferenceForm {.type = "NamedPoint", .form = "NamedPoint[Entrance]"},
    ReferenceForm {.type = "BCBase", .form = "BuildingComponent[ActionFactory]"},
    ReferenceForm {.type = "ReactPickup", .form = "Pickup[Wood]"},
    ReferenceForm {.type = "MAAnimal", .form = "Animal[22]"},
    ReferenceForm {.type = "NGBusinessGift", .form = "Gift[Name]"},
    ReferenceForm {.type = "PathManager.Path", .form = "Path[1;3]"},
    ReferenceForm {.type = "MAComponentInfo", .form = "ComponentInfo[ActionClayMine]"},
    ReferenceForm {.type = "MAOrderPack", .form = "OrderPack[Name]"},
    ReferenceForm {.type = "BuildingCardHolder", .form = "CardHolder[22] or CardHolder[MetalMine]"},
    ReferenceForm {.type = "MAMessageType", .form = "Message[22]"},
    ReferenceForm {.type = "System.Collections.Generic.List<System.String>", .form = "ListStr{Str1;;Str2}"},
};

[[nodiscard]] std::string_view ShortType(std::string_view type)
{
	if (type == "System.String")
	{
		return "string";
	}
	if (type == "System.Int32")
	{
		return "int";
	}
	if (type == "System.Single")
	{
		return "float";
	}
	if (type == "System.Boolean")
	{
		return "bool";
	}
	if (type == "System.Void")
	{
		return "void";
	}
	if (type.starts_with("UnityEngine."))
	{
		type.remove_prefix(12);
	}
	return type;
}

[[nodiscard]] std::pair<size_t, size_t> ParameterRange(const Function& function)
{
	size_t low = SIZE_MAX;
	size_t high = 0;
	for (const auto& overload : function.overloads)
	{
		low = std::min(low, overload.parameters.size());
		high = std::max(high, overload.parameters.size());
	}
	return {low, high};
}

/// The number of counted arguments that fit their parameters, or -1 if the counts differ.
[[nodiscard]] int Score(const Overload& overload, const Call& call)
{
	if (overload.parameters.size() != call.CountedArguments())
	{
		return -1;
	}
	int fits = 0;
	size_t index = 0;
	for (const auto& argument : call.arguments)
	{
		if (!argument.counted)
		{
			continue;
		}
		if (Fits(overload.parameters[index].kind, argument.text))
		{
			++fits;
		}
		++index;
	}
	return fits;
}

void ValidateCalls(std::vector<Call>& calls, const FunctionTable& table, size_t line, bool nested,
                   std::vector<Diagnostic>& diagnostics)
{
	for (auto& call : calls)
	{
		for (auto& argument : call.arguments)
		{
			ValidateCalls(argument.nested, table, line, true, diagnostics);
		}
		if (call.nameText.empty())
		{
			continue;
		}
		const auto* function = table.Find(call.nameText);
		if (function == nullptr)
		{
			// A nested call is text that a function can run later; a text can also only look like a call.
			diagnostics.push_back({.span = call.name,
			                       .line = line,
			                       .severity = nested ? Severity::Warning : Severity::Error,
			                       .message = std::format("the function '{}' is not a function of the game", call.nameText)});
			continue;
		}
		const auto counted = call.CountedArguments();
		const auto* best = BestOverload(*function, call);
		if (best == nullptr)
		{
			const auto [low, high] = ParameterRange(*function);
			const auto range = low == high ? std::format("{}", low) : std::format("{} to {}", low, high);
			// The game can call an overload with fewer arguments only if the missing parameters have default values,
			// and the dump does not tell which parameters have them.
			const auto severity = counted > high ? Severity::Error : Severity::Warning;
			diagnostics.push_back(
			    {.span = call.span,
			     .line = line,
			     .severity = severity,
			     .message = std::format("'{}' has {} arguments; its overloads take {}", call.nameText, counted, range)});
			continue;
		}
		size_t index = 0;
		for (const auto& argument : call.arguments)
		{
			if (!argument.counted)
			{
				continue;
			}
			const auto& parameter = best->parameters[index++];
			if (!Fits(parameter.kind, argument.text))
			{
				diagnostics.push_back({.span = argument.value,
				                       .line = line,
				                       .severity = Severity::Warning,
				                       .message = std::format("the argument '{}' of '{}' is not a {} ({})", parameter.name,
				                                              call.nameText, ShortType(parameter.type), ValueForm(parameter))});
			}
		}
	}
}

} // namespace

const Function* FunctionTable::Find(std::string_view name) const
{
	const auto it = std::ranges::lower_bound(functions, name, {}, &Function::name);
	return it != functions.end() && it->name == name ? &*it : nullptr;
}

std::vector<const Function*> FunctionTable::StartingWith(std::string_view prefix, size_t limit) const
{
	std::vector<const Function*> found;
	for (const auto& function : functions)
	{
		if (found.size() >= limit)
		{
			break;
		}
		if (function.name.size() >= prefix.size() &&
		    EqualNoCase(std::string_view(function.name).substr(0, prefix.size()), prefix))
		{
			found.push_back(&function);
		}
	}
	return found;
}

Result<FunctionTable> ParseFunctionTable(std::string_view json)
{
	const auto document = nlohmann::json::parse(json, nullptr, false);
	if (document.is_discarded() || !document.is_object())
	{
		return MakeError("the function table is not a JSON object");
	}
	FunctionTable table;
	if (const auto build = document.find("build"); build != document.end() && build->is_string())
	{
		table.build = build->get<std::string>();
	}
	const auto functions = document.find("functions");
	if (functions == document.end() || !functions->is_array())
	{
		return MakeError("the function table has no list of functions");
	}
	for (const auto& entry : *functions)
	{
		if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() || !entry.contains("overloads") ||
		    !entry["overloads"].is_array())
		{
			return MakeError("a function of the table has no name or no overloads");
		}
		Function function {.name = entry["name"].get<std::string>(), .overloads = {}};
		for (const auto& item : entry["overloads"])
		{
			if (!item.is_object() || !item.contains("parameters") || !item["parameters"].is_array())
			{
				return MakeError("an overload of '{}' has no parameters", function.name);
			}
			Overload overload {.returns = item.value("returns", std::string()), .parameters = {}};
			for (const auto& parameter : item["parameters"])
			{
				if (!parameter.is_array() || parameter.size() != 2 || !parameter[0].is_string() || !parameter[1].is_string())
				{
					return MakeError("a parameter of '{}' is not a name and a type", function.name);
				}
				const auto type = parameter[1].get<std::string>();
				overload.parameters.push_back({.name = parameter[0].get<std::string>(), .type = type, .kind = KindOf(type)});
			}
			function.overloads.push_back(std::move(overload));
		}
		table.functions.push_back(std::move(function));
	}
	std::ranges::sort(table.functions, {}, &Function::name);
	return table;
}

std::string_view ValueForm(const Parameter& parameter)
{
	switch (parameter.kind)
	{
	case ValueKind::Text:
		return "text, in quotes if it has a comma or a bracket";
	case ValueKind::Integer:
		return "a whole number";
	case ValueKind::Number:
		return "a number";
	case ValueKind::Flag:
		return "true or false";
	case ValueKind::Position:
		return "Pos[x;y;z] or Pos[x;z]";
	case ValueKind::Rotation:
		return "Rot[x;y;z] or Rot[y]";
	case ValueKind::Reference:
		break;
	}
	const auto it = std::ranges::find(k_ReferenceForms, parameter.type, &ReferenceForm::type);
	return it == k_ReferenceForms.end() ? "a name or an id of the object" : it->form;
}

std::string Signature(const Function& function, const Overload& overload)
{
	std::string text = function.name + "(";
	for (size_t i = 0; i < overload.parameters.size(); ++i)
	{
		const auto& parameter = overload.parameters[i];
		text += std::format("{}{} {}", i == 0 ? "" : ", ", ShortType(parameter.type), parameter.name);
	}
	text += std::format(") -> {}", ShortType(overload.returns));
	return text;
}

const Overload* BestOverload(const Function& function, const Call& call)
{
	const Overload* best = nullptr;
	int bestScore = -1;
	for (const auto& overload : function.overloads)
	{
		const auto score = Score(overload, call);
		if (score > bestScore)
		{
			best = &overload;
			bestScore = score;
		}
	}
	return best;
}

bool Fits(ValueKind kind, std::string_view value)
{
	while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
	{
		value.remove_prefix(1);
	}
	while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
	{
		value.remove_suffix(1);
	}
	switch (kind)
	{
	case ValueKind::Text:
	case ValueKind::Reference:
		return true;
	case ValueKind::Integer:
		return IsInteger(value);
	case ValueKind::Number:
		return IsNumber(value);
	case ValueKind::Flag:
		return EqualNoCase(value, "true") || EqualNoCase(value, "false");
	case ValueKind::Position:
		return value.size() > 4 && EqualNoCase(value.substr(0, 4), "Pos[");
	case ValueKind::Rotation:
		return value.size() > 4 && EqualNoCase(value.substr(0, 4), "Rot[");
	}
	return true;
}

void Validate(Script& script, const FunctionTable& table)
{
	std::vector<Diagnostic> found;
	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		auto& line = script.lines[index];
		if (line.kind == LineKind::Statement)
		{
			ValidateCalls(line.calls, table, index, false, found);
		}
	}
	script.diagnostics.insert(script.diagnostics.end(), std::make_move_iterator(found.begin()),
	                          std::make_move_iterator(found.end()));
	std::ranges::stable_sort(script.diagnostics, {}, &Diagnostic::line);
}

} // namespace moa::maparser
