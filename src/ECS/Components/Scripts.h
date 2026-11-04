/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <string>

#include <moa/maparser/Functions.h>
#include <moa/maparser/Script.h>

namespace moa::ecs::components
{

/// A flow script of the game: a TextAsset that `MAParserManager` runs. The flow scripts are data of the game for all
/// maps, not data of the start map: an export writes each changed script to its TextAsset. Each script is one
/// entity, so that the commands and the undo history work on them as on the map objects.
struct FlowScript
{
	std::string path; ///< The path that the game loads, in lower case, for example `flows/quests/questlostboy`.
	std::string name; ///< The name of the TextAsset.
	int64_t pathId = 0;
};

/// The text of a flow script that the editor read, and its parts. A script gets this component when the user opens
/// it. An edit changes the text and reads the parts again.
struct ScriptText
{
	std::string text;
	maparser::Script script;
};

/// A flow script that the user selected in the script panel.
struct SelectedScript
{
};

/// A request to show a section of a flow script in the script panel. The registry context keeps one until the script
/// panel shows the section.
struct ScriptSectionRequest
{
	std::string path;    ///< The path of the flow script, in lower case.
	std::string section; ///< The name of the section.
};

/// The table of the functions that the flow scripts can call, to check the scripts. The registry context keeps one.
struct ScriptFunctions
{
	std::shared_ptr<const maparser::FunctionTable> table;
};

/// Read the parts of a script text and check its calls with the table of the registry context, if it has one.
[[nodiscard]] inline ScriptText MakeScriptText(std::string text, const ScriptFunctions* functions)
{
	ScriptText result {.text = std::move(text), .script = {}};
	result.script = maparser::ParseScript(result.text);
	if (functions != nullptr && functions->table)
	{
		maparser::Validate(result.script, *functions->table);
	}
	return result;
}

} // namespace moa::ecs::components
