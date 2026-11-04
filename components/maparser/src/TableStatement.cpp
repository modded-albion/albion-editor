/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/maparser/TableStatement.h"

#include <charconv>

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace moa::maparser
{

namespace
{
constexpr std::array<std::string_view, 3> k_GiftPowerTypes {"Unlock", "UnlockNewDispatchVehicle", "ParserCall"};
constexpr std::array<std::string_view, 4> k_GiftCardPowerTypes {"Command", "Worker", "Hero", "CharacterPickup"};
constexpr std::array<std::string_view, 1> k_DecisionPowerTypes {"WaitForParser"};

constexpr std::array k_Fields {
    StatementField {.table = "NGBusinessGift",
                    .key = "m_power",
                    .form = StatementForm::PowerList,
                    .typeKey = "m_type",
                    .types = k_GiftPowerTypes,
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the player gets the gift."},
    StatementField {.table = "NGBusinessGift",
                    .key = "m_cardPower",
                    .form = StatementForm::Statement,
                    .typeKey = "m_type",
                    .types = k_GiftCardPowerTypes,
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the player gets the gift."},
    StatementField {.table = "NGBusinessGift",
                    .key = "m_rewardFunction",
                    .form = StatementForm::RewardFunction,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "First, when the player gets the gift."},
    StatementField {.table = "NGBusinessDecision",
                    .key = "m_execute",
                    .form = StatementForm::Statement,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the decision starts, in place of the action of its type."},
    StatementField {.table = "NGBusinessDecision",
                    .key = "m_power",
                    .form = StatementForm::Statement,
                    .typeKey = "m_type",
                    .types = k_DecisionPowerTypes,
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "At each check of the decision, until all the calls are true."},
    StatementField {.table = "MACalenderInfo",
                    .key = "m_waveControl",
                    .form = StatementForm::StatementLines,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_dayNumber",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the waves of the day start, and after a load."},
    StatementField {.table = "MACalenderInfo",
                    .key = "m_nightReward",
                    .form = StatementForm::StatementLines,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_dayNumber",
                    .secondKey = {},
                    .runs = false,
                    .when = "The game does not run this field."},
    StatementField {.table = "MASpawnByDayInfo",
                    .key = "m_waypoints",
                    .form = StatementForm::WaypointList,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_dayNumString",
                    .secondKey = "m_creature",
                    .runs = true,
                    .when = "When a creature of the row spawns, and after a load."},
    StatementField {.table = "MASpawnByDayInfoNew",
                    .key = "m_waypoints",
                    .form = StatementForm::WaypointList,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_dayNumString",
                    .secondKey = "m_creature",
                    .runs = false,
                    .when = "The game does not load this table."},
    StatementField {.table = "MACreatureSpawnInfo",
                    .key = "m_destination",
                    .form = StatementForm::Statement,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the game needs the destination of the spawn."},
    StatementField {.table = "MANightCardInfo",
                    .key = "m_unlockWhenPurchased",
                    .form = StatementForm::NightCardCommands,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_name",
                    .secondKey = {},
                    .runs = true,
                    .when = "When the player buys the card."},
    StatementField {.table = "MATournamentWaveInfo",
                    .key = "m_creatures",
                    .form = StatementForm::TournamentWave,
                    .typeKey = {},
                    .types = {},
                    .nameKey = "m_level",
                    .secondKey = "m_waveIndex",
                    .runs = true,
                    .when = "One time, when the game loads the table."},
};

/// The flags of `NGUnlocks` that `Unlock(Name)` sets. The game finds them with no attention to case.
constexpr std::array<std::string_view, 24> k_UnlockFlags {"TownSatisfaction",
                                                          "MultiDrop",
                                                          "MultiPickup",
                                                          "Awards",
                                                          "DesignCompetition",
                                                          "Roads",
                                                          "WorkerHealth",
                                                          "Entertainment",
                                                          "Culture",
                                                          "Vault",
                                                          "PayBills",
                                                          "TrainStation",
                                                          "Story",
                                                          "Filters",
                                                          "CharacterName",
                                                          "Paints",
                                                          "Stickers",
                                                          "Patterns",
                                                          "PickupOptions",
                                                          "WorkerCleanup",
                                                          "WorkerAutoFindJob",
                                                          "DemolishBolders",
                                                          "HandPowerLightning",
                                                          "HandPowerLightningLevel"};

[[nodiscard]] bool IsWordChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
	       (static_cast<unsigned char>(c) & 0x80u) != 0u;
}

[[nodiscard]] char Lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] std::string ToLower(std::string_view text)
{
	std::string result(text);
	std::ranges::transform(result, result.begin(), Lower);
	return result;
}

[[nodiscard]] bool EqualNoCase(std::string_view a, std::string_view b)
{
	return std::ranges::equal(a, b, [](char x, char y) { return Lower(x) == Lower(y); });
}

[[nodiscard]] bool StartsWithNoCase(std::string_view text, std::string_view prefix)
{
	return text.size() >= prefix.size() && EqualNoCase(text.substr(0, prefix.size()), prefix);
}

/// The span with no white space and no line ends at the two ends.
[[nodiscard]] Span TrimAll(std::string_view text, Span span)
{
	auto result = TrimSpan(text, span);
	while (!result.Empty() && (text[result.begin] == '\r' || text[result.begin] == '\n'))
	{
		result = TrimSpan(text, {.begin = result.begin + 1, .end = result.end});
	}
	while (!result.Empty() && (text[result.end - 1] == '\r' || text[result.end - 1] == '\n'))
	{
		result = TrimSpan(text, {.begin = result.begin, .end = result.end - 1});
	}
	return result;
}

void AddDiagnostic(Script& script, Span span, size_t line, Severity severity, std::string message)
{
	script.diagnostics.push_back({.span = span, .line = line, .severity = severity, .message = std::move(message)});
}

[[nodiscard]] bool IsInteger(std::string_view value)
{
	int64_t result = 0;
	const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
	return error == std::errc() && end == value.data() + value.size() && !value.empty();
}

[[nodiscard]] bool IsNumber(std::string_view value)
{
	if (!value.empty() && value.front() == '+')
	{
		value.remove_prefix(1);
	}
	double result = 0.0;
	const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
	return error == std::errc() && end == value.data() + value.size() && !value.empty();
}

/// Divide a text into parts at the separator characters. A line end can be CR LF: the CR goes with the separator.
[[nodiscard]] std::vector<Line> SplitParts(std::string_view text, std::string_view separators)
{
	std::vector<Line> lines;
	size_t position = 0;
	while (true)
	{
		const auto separator = separators.empty() ? std::string_view::npos : text.find_first_of(separators, position);
		Line line;
		line.span = {.begin = position, .end = separator == std::string_view::npos ? text.size() : separator};
		if (separator == std::string_view::npos)
		{
			line.end = {.begin = text.size(), .end = text.size()};
		}
		else
		{
			line.end = {.begin = separator, .end = separator + 1};
			if (text[separator] == '\n' && line.span.end > line.span.begin && text[line.span.end - 1] == '\r')
			{
				--line.span.end;
				line.end.begin = line.span.end;
			}
		}
		line.trimmed = TrimAll(text, line.span);
		line.kind = line.trimmed.Empty() ? LineKind::Blank : LineKind::Statement;
		lines.push_back(std::move(line));
		if (separator == std::string_view::npos)
		{
			break;
		}
		position = separator + 1;
	}
	return lines;
}

[[nodiscard]] std::string_view Separators(StatementForm form)
{
	switch (form)
	{
	case StatementForm::Statement:
	case StatementForm::RewardFunction:
		return {};
	case StatementForm::PowerList:
		return "|;\n";
	case StatementForm::StatementLines:
	case StatementForm::NightCardCommands:
		return "\n";
	case StatementForm::WaypointList:
	case StatementForm::TournamentWave:
		return "|\n";
	}
	return {};
}

/// Make the arguments of a call from a span: the game divides the span at each comma.
[[nodiscard]] std::vector<Argument> CommaArguments(std::string_view text, Span span, bool trimmedText, bool dropEmpty)
{
	std::vector<Argument> arguments;
	auto position = span.begin;
	while (true)
	{
		const auto comma = text.substr(0, span.end).find(',', position);
		const auto end = comma == std::string_view::npos ? span.end : comma;
		Argument argument;
		argument.span = {.begin = position, .end = end};
		argument.value = TrimAll(text, argument.span);
		argument.text = std::string(trimmedText ? argument.value.In(text) : argument.span.In(text));
		argument.counted = !(dropEmpty && argument.value.Empty());
		arguments.push_back(std::move(argument));
		if (comma == std::string_view::npos)
		{
			break;
		}
		position = comma + 1;
	}
	return arguments;
}

/// Read a night card command as the game does: the name is the text before the first bracket, and the arguments are
/// the text between the first and the second bracket of any kind.
void ParseNightCardLine(std::string_view text, Script& script, size_t index)
{
	auto& line = script.lines[index];
	const auto trimmed = line.trimmed;
	const auto content = trimmed.In(text);
	const auto first = content.find_first_of("()");
	Call call;
	if (first == std::string_view::npos)
	{
		call.name = trimmed;
		call.span = trimmed;
		call.nameText = std::string(content);
		line.calls.push_back(std::move(call));
		return;
	}
	const auto open = trimmed.begin + first;
	call.name = TrimAll(text, {.begin = trimmed.begin, .end = open});
	call.nameText = std::string(call.name.In(text));
	call.open = {.begin = open, .end = open + 1};
	const auto secondOffset = content.find_first_of("()", first + 1);
	const auto second = secondOffset == std::string_view::npos ? trimmed.end : trimmed.begin + secondOffset;
	call.arguments = CommaArguments(text, {.begin = open + 1, .end = second}, false, false);
	if (second < trimmed.end && text[second] == ')')
	{
		call.close = {.begin = second, .end = second + 1};
	}
	call.span = {.begin = call.name.begin, .end = call.close.Empty() ? second : call.close.end};
	if (text[open] == ')')
	{
		AddDiagnostic(script, call.open, index, Severity::Error,
		              "the first bracket is ')': the game reads the text after it as the argument");
	}
	if (second < trimmed.end && text[second] == '(')
	{
		const bool empty = std::ranges::all_of(call.arguments, [](const Argument& a) { return a.value.Empty(); });
		AddDiagnostic(script, {.begin = second, .end = second + 1}, index, Severity::Error,
		              empty ? "a second '(' ends the argument: the argument is empty, so the command does nothing"
		                    : "a second '(' ends the argument: the game reads only the text before it");
	}
	if (second < trimmed.end)
	{
		const auto rest = TrimAll(text, {.begin = second + 1, .end = trimmed.end});
		if (!rest.Empty())
		{
			AddDiagnostic(script, rest, index, Severity::Warning,
			              "the game ignores the text after the end of the argument: put each command on its own line");
		}
	}
	line.calls.push_back(std::move(call));
}

/// Read a tournament wave call as the game does: `Name(arguments)` with only spaces before and after.
void ParseTournamentLine(std::string_view text, Script& script, size_t index)
{
	auto& line = script.lines[index];
	const auto trimmed = line.trimmed;
	auto position = trimmed.begin;
	while (position < trimmed.end && IsWordChar(text[position]))
	{
		++position;
	}
	const Span name {.begin = trimmed.begin, .end = position};
	const auto open = TrimAll(text, {.begin = position, .end = trimmed.end}).begin;
	const bool matches =
	    !name.Empty() && open < trimmed.end && text[open] == '(' && trimmed.end - 1 > open && text[trimmed.end - 1] == ')';
	if (!matches)
	{
		AddDiagnostic(script, trimmed, index, Severity::Error,
		              "the game cannot read this part as 'Name(arguments)': it logs 'Invalid tournament wave function "
		              "call' and skips it");
		return;
	}
	Call call;
	call.name = name;
	call.nameText = std::string(name.In(text));
	call.open = {.begin = open, .end = open + 1};
	call.close = {.begin = trimmed.end - 1, .end = trimmed.end};
	call.span = {.begin = name.begin, .end = trimmed.end};
	call.arguments = CommaArguments(text, {.begin = open + 1, .end = trimmed.end - 1}, true, true);
	line.calls.push_back(std::move(call));
}

void ParseMaParserLine(std::string_view text, Script& script, size_t index, StatementForm form)
{
	auto& line = script.lines[index];
	const auto content = line.trimmed.In(text);
	if (form == StatementForm::RewardFunction && content.find('(') == std::string_view::npos)
	{
		// The game puts the text in `Dialog(...)`: the check of the functions gives the result.
		return;
	}
	line.calls = ParseStatement(text, line.trimmed, index, script.diagnostics);
	if (line.calls.empty())
	{
		AddDiagnostic(script, line.trimmed, index, Severity::Warning, "a part with no call: the game does nothing with it");
	}
	if ((form == StatementForm::Statement || form == StatementForm::RewardFunction) &&
	    content.find('\n') != std::string_view::npos)
	{
		AddDiagnostic(script, line.trimmed, index, Severity::Warning,
		              "a line end in one statement: the game keeps it as a character of the text");
	}
}

/// The power list of a gift: the game divides it at `;` also inside brackets, for example in `Pos[x;y;z]`.
void CheckPowerSeparators(std::string_view text, Script& script)
{
	int depth = 0;
	bool quoted = false;
	size_t part = 0;
	for (size_t i = 0; i < text.size(); ++i)
	{
		const char c = text[i];
		if (c == '"')
		{
			quoted = !quoted;
		}
		else if (!quoted && (c == '(' || c == '[' || c == '{'))
		{
			++depth;
		}
		else if (!quoted && (c == ')' || c == ']' || c == '}'))
		{
			--depth;
		}
		else if (c == '|' || c == ';' || c == '\n')
		{
			if (c == ';' && (depth > 0 || quoted))
			{
				AddDiagnostic(script, {.begin = i, .end = i + 1}, part, Severity::Error,
				              "the game divides a gift power at each ';', also inside brackets and quotes");
			}
			depth = 0;
			quoted = false;
			++part;
		}
	}
}

[[nodiscard]] Function MakeFunction(std::string name, std::vector<Parameter> parameters, std::string returns = "System.Void")
{
	return Function {.name = std::move(name),
	                 .overloads = {Overload {.returns = std::move(returns), .parameters = std::move(parameters)}}};
}

[[nodiscard]] Parameter Text(std::string name)
{
	return Parameter {.name = std::move(name), .type = "System.String", .kind = ValueKind::Text};
}

[[nodiscard]] Parameter Number(std::string name)
{
	return Parameter {.name = std::move(name), .type = "System.Single", .kind = ValueKind::Number};
}

[[nodiscard]] Parameter Integer(std::string name)
{
	return Parameter {.name = std::move(name), .type = "System.Int32", .kind = ValueKind::Integer};
}

[[nodiscard]] FunctionTable SortedTable(std::string build, std::vector<Function> functions)
{
	std::ranges::sort(functions, {}, &Function::name);
	return FunctionTable {.build = std::move(build), .functions = std::move(functions)};
}

void ValidateNightCardLine(Script& script, std::string_view text, size_t index, const StatementNames* names)
{
	const auto& line = script.lines[index];
	if (line.calls.size() != 1)
	{
		return;
	}
	const auto& call = line.calls.front();
	const auto* command = FormCommands(StatementForm::NightCardCommands)->Find(call.nameText);
	if (command == nullptr)
	{
		AddDiagnostic(script, call.name.Empty() ? line.trimmed : call.name, index, Severity::Warning,
		              std::format("the game ignores the command '{}': the commands are Gift, GiftNow, Flow, Give, Unlock, "
		                          "Upgrade, GiveBuffCard, None and Silent (with case)",
		                          call.nameText));
		return;
	}
	const auto needed = command->overloads.front().parameters.size();
	if (needed == 0)
	{
		return;
	}
	if (call.open.Empty())
	{
		AddDiagnostic(script, call.name, index, Severity::Error,
		              std::format("'{}' needs its arguments in brackets: the game fails on this line", call.nameText));
		return;
	}
	if (call.arguments.size() < needed)
	{
		AddDiagnostic(script, call.span, index, Severity::Error,
		              std::format("'{}' needs {} arguments: the game fails on this line", call.nameText, needed));
		return;
	}
	const auto& first = call.arguments.front();
	const auto value = first.value.In(text);
	// A second open bracket already has an error that tells that the argument is empty.
	const bool secondOpen = call.close.Empty() && call.span.end < line.trimmed.end;
	if (value.empty() && secondOpen)
	{
		return;
	}
	if (value.empty())
	{
		AddDiagnostic(script, call.span, index, Severity::Warning,
		              std::format("the argument of '{}' is empty: the command does nothing", call.nameText));
		return;
	}
	if (needed == 2 && !IsNumber(call.arguments[1].value.In(text)))
	{
		AddDiagnostic(script, call.arguments[1].span, index, Severity::Warning,
		              "the value is not a number: the game logs 'bad float value' and uses 0");
	}
	if (call.nameText == "Unlock" && value.find_first_of("=+-") == std::string_view::npos)
	{
		AddDiagnostic(script, first.value, index, Severity::Warning,
		              std::format("'Unlock' changes a value only with Name=Value, Name+Value or Name-Value: the game does "
		                          "nothing with '{}'",
		                          value));
	}
	if ((call.nameText == "Gift" || call.nameText == "GiftNow") && first.span.Size() != first.value.Size())
	{
		AddDiagnostic(script, first.span, index, Severity::Warning,
		              "the game does not remove the spaces around the name of the gift");
	}
	if (names == nullptr)
	{
		return;
	}
	if ((call.nameText == "Gift" || call.nameText == "GiftNow") && !names->gifts.empty() && !names->gifts.contains(value))
	{
		AddDiagnostic(script, first.value, index, Severity::Warning, std::format("no gift has the name '{}'", value));
	}
	if (call.nameText == "GiveBuffCard" && !names->nightCards.empty() && !names->nightCards.contains(value))
	{
		AddDiagnostic(script, first.value, index, Severity::Warning, std::format("no night card has the name '{}'", value));
	}
}

void ValidateTournamentLine(Script& script, std::string_view text, size_t index, const StatementNames* names)
{
	const auto& line = script.lines[index];
	if (line.calls.size() != 1)
	{
		return;
	}
	const auto& call = line.calls.front();
	const auto* command = FormCommands(StatementForm::TournamentWave)->Find(call.nameText);
	if (command == nullptr)
	{
		AddDiagnostic(script, call.name, index, Severity::Error,
		              std::format("the game logs 'Unknown function: {}': the calls are Gate and Arena", call.nameText));
		return;
	}
	const auto& parameters = command->overloads.front().parameters;
	std::vector<const Argument*> counted;
	for (const auto& argument : call.arguments)
	{
		if (argument.counted)
		{
			counted.push_back(&argument);
		}
	}
	if (counted.size() != parameters.size())
	{
		AddDiagnostic(script, call.span, index, Severity::Error,
		              std::format("'{}' needs {} arguments, not {}: the game logs an error and skips it",
		                          Signature(*command, command->overloads.front()), parameters.size(), counted.size()));
		return;
	}
	for (size_t i = 0; i < parameters.size(); ++i)
	{
		const auto value = counted[i]->value.In(text);
		const auto kind = parameters[i].kind;
		if ((kind == ValueKind::Integer && !IsInteger(value)) || (kind == ValueKind::Number && !IsNumber(value)))
		{
			AddDiagnostic(script, counted[i]->value, index, Severity::Error,
			              std::format("the argument '{}' is not a {}", parameters[i].name,
			                          kind == ValueKind::Integer ? "whole number" : "number"));
		}
	}
	const auto creature = counted.front()->value.In(text);
	if (names != nullptr && !names->creatures.empty() && !names->creatures.contains(creature))
	{
		AddDiagnostic(
		    script, counted.front()->value, index, Severity::Error,
		    std::format("no creature has the name '{}': the game logs 'Invalid Tournament Creature found'", creature));
	}
}

void ValidateMaParserLine(Script& script, std::string_view text, size_t index, StatementForm form,
                          const FunctionTable* functions, const StatementNames* names)
{
	const auto& line = script.lines[index];
	const auto content = line.trimmed.In(text);
	if (form == StatementForm::RewardFunction && content.find('(') == std::string_view::npos)
	{
		if (functions != nullptr && functions->Find("Dialog") == nullptr)
		{
			AddDiagnostic(script, line.trimmed, index, Severity::Error,
			              std::format("the game runs a text with no bracket as 'Dialog({})', and 'Dialog' is not a "
			                          "function of the game: the gift gives no reward",
			                          content));
		}
		return;
	}
	for (const auto& call : line.calls)
	{
		if (call.CountedArguments() != 1)
		{
			continue;
		}
		const auto& argument = *std::ranges::find_if(call.arguments, &Argument::counted);
		const auto value = TrimAll(argument.text, {.begin = 0, .end = argument.text.size()}).In(argument.text);
		if (call.nameText == "Unlock" && value.find_first_of("=+-:([") == std::string_view::npos &&
		    std::ranges::none_of(k_UnlockFlags, [&](std::string_view flag) { return EqualNoCase(flag, value); }))
		{
			AddDiagnostic(script, argument.value, index, Severity::Warning,
			              std::format("'Unlock' sets a flag (Name or Name=Value), and no flag has the name '{}': the game "
			                          "does nothing. To unlock a region, use 'UnlockRegion'",
			                          value));
		}
		if (call.nameText == "UnlockRegion" && names != nullptr && !names->regions.empty() && value != "*" &&
		    !names->regions.contains(NormaliseRegionId(value)))
		{
			AddDiagnostic(script, argument.value, index, Severity::Warning,
			              std::format("no region has the id or the name '{}': the game logs an error", value));
		}
	}
	if (form == StatementForm::WaypointList && functions != nullptr && !line.calls.empty())
	{
		const auto& last = line.calls.back();
		const auto* function = functions->Find(last.nameText);
		if (function != nullptr && std::ranges::none_of(function->overloads, [](const Overload& overload) {
			    return overload.returns.find("WaypointItem") != std::string::npos;
		    }))
		{
			AddDiagnostic(script, last.name, index, Severity::Warning,
			              std::format("'{}' does not give a waypoint: the game keeps a part only if it gives one, for "
			                          "example 'Waypoint(Pos[x;z])'",
			                          last.nameText));
		}
	}
}

} // namespace

bool UsesMaParser(StatementForm form)
{
	return form != StatementForm::NightCardCommands && form != StatementForm::TournamentWave;
}

std::string_view Describe(StatementForm form)
{
	switch (form)
	{
	case StatementForm::Statement:
		return "One MAParser statement: all of the text.";
	case StatementForm::RewardFunction:
		return "One MAParser statement. The game runs a text with no bracket as Dialog(text).";
	case StatementForm::PowerList:
		return "MAParser statements: the game divides the text at '|', ';' and line ends, and runs each part.";
	case StatementForm::StatementLines:
		return "One MAParser statement on each line.";
	case StatementForm::WaypointList:
		return "MAParser statements divided at '|' and line ends. Each part must give a waypoint: Waypoint(...).";
	case StatementForm::NightCardCommands:
		return "One night card command on each line (not MAParser): Gift, GiftNow, Flow, Give, Unlock, Upgrade, "
		       "GiveBuffCard, None, Silent.";
	case StatementForm::TournamentWave:
		return "Tournament wave calls divided at '|' and line ends (not MAParser): Gate(creature, count) and "
		       "Arena(creature, x, y, count, delay).";
	}
	return {};
}

bool StatementField::HoldsStatements(std::string_view rowType) const
{
	return typeKey.empty() || std::ranges::find(types, rowType) != types.end();
}

std::span<const StatementField> StatementFields()
{
	return k_Fields;
}

Script ParseTableStatement(std::string_view text, StatementForm form)
{
	Script script;
	script.lines = SplitParts(text, Separators(form));
	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		if (script.lines[index].kind != LineKind::Statement)
		{
			continue;
		}
		switch (form)
		{
		case StatementForm::NightCardCommands:
			ParseNightCardLine(text, script, index);
			break;
		case StatementForm::TournamentWave:
			ParseTournamentLine(text, script, index);
			break;
		default:
			ParseMaParserLine(text, script, index, form);
			break;
		}
	}
	if (form == StatementForm::PowerList)
	{
		CheckPowerSeparators(text, script);
	}
	for (auto& line : script.lines)
	{
		PaintLine(text, line);
	}
	std::ranges::stable_sort(script.diagnostics, {}, &Diagnostic::line);
	return script;
}

void ValidateTableStatement(Script& script, std::string_view text, StatementForm form, const FunctionTable* functions,
                            const StatementNames* names)
{
	if (UsesMaParser(form) && functions != nullptr)
	{
		Validate(script, *functions);
	}
	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		if (script.lines[index].kind != LineKind::Statement)
		{
			continue;
		}
		switch (form)
		{
		case StatementForm::NightCardCommands:
			ValidateNightCardLine(script, text, index, names);
			break;
		case StatementForm::TournamentWave:
			ValidateTournamentLine(script, text, index, names);
			break;
		default:
			ValidateMaParserLine(script, text, index, form, functions, names);
			break;
		}
	}
	std::ranges::stable_sort(script.diagnostics, {}, &Diagnostic::line);
}

const FunctionTable* FormCommands(StatementForm form)
{
	static const auto nightCards =
	    SortedTable("night card commands", {
	                                           MakeFunction("Gift", {Text("gift")}),
	                                           MakeFunction("GiftNow", {Text("gift")}),
	                                           MakeFunction("Flow", {Text("section")}),
	                                           MakeFunction("Give", {Text("currency"), Number("amount")}),
	                                           MakeFunction("Unlock", {Text("Name=Value")}),
	                                           MakeFunction("Upgrade", {Text("name"), Number("value")}),
	                                           MakeFunction("GiveBuffCard", {Text("card")}),
	                                           MakeFunction("None", {}),
	                                           MakeFunction("Silent", {}),
	                                       });
	static const auto tournament =
	    SortedTable("tournament wave calls",
	                {
	                    MakeFunction("Gate", {Text("creature"), Integer("count")}),
	                    MakeFunction("Arena", {Text("creature"), Number("x"), Number("y"), Integer("count"), Number("delay")}),
	                });
	switch (form)
	{
	case StatementForm::NightCardCommands:
		return &nightCards;
	case StatementForm::TournamentWave:
		return &tournament;
	default:
		return nullptr;
	}
}

std::string NormaliseRegionId(std::string_view id)
{
	auto lower = ToLower(TrimAll(id, {.begin = 0, .end = id.size()}).In(id));
	auto digits = std::string_view(lower);
	if (digits.starts_with('d') && !digits.starts_with("district"))
	{
		digits.remove_prefix(1);
	}
	if (!digits.empty() && std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; }))
	{
		return std::format("district{}", digits);
	}
	return lower;
}

std::vector<RegionArgument> FindRegionArguments(const Script& script, std::string_view text)
{
	std::vector<RegionArgument> found;
	for (size_t index = 0; index < script.lines.size(); ++index)
	{
		const auto& line = script.lines[index];
		for (size_t c = 0; c < line.calls.size(); ++c)
		{
			const auto& call = line.calls[c];
			for (size_t a = 0; a < call.arguments.size(); ++a)
			{
				const auto& argument = call.arguments[a];
				if (!argument.counted || argument.value.Empty())
				{
					continue;
				}
				auto value = argument.value;
				if (argument.quoted && value.Size() >= 2 && text[value.begin] == '"' && text[value.end - 1] == '"')
				{
					value = {.begin = value.begin + 1, .end = value.end - 1};
				}
				const auto content = value.In(text);
				const bool reference =
				    (StartsWithNoCase(content, "Region[") || StartsWithNoCase(content, "District[")) && content.ends_with(']');
				if (reference)
				{
					const auto open = content.find('[');
					found.push_back({.line = index,
					                 .call = c,
					                 .argument = a,
					                 .id = {.begin = value.begin + open + 1, .end = value.end - 1},
					                 .function = call.nameText,
					                 .unlocks = call.nameText == "UnlockRegion"});
				}
				else if (a == 0 && (call.nameText == "UnlockRegion" || call.nameText == "Unlock"))
				{
					found.push_back({.line = index,
					                 .call = c,
					                 .argument = a,
					                 .id = value,
					                 .function = call.nameText,
					                 .unlocks = call.nameText == "UnlockRegion"});
				}
			}
		}
	}
	return found;
}

} // namespace moa::maparser
