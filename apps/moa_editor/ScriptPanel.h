/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <entt/entity/entity.hpp>

#include "TableStatementView.h"

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::editor
{

/// The Scripts panel: the flow scripts of the game (the text that `MAParserManager` runs), and in a second tab the
/// statements in the game tables (`TableStatementView`). It lists the scripts and
/// the sections of the selected script, and shows the script with a colour for each part, the problems that the
/// checks find, and the help of each function. The user changes a line, the arguments of the calls of a line, or all
/// of the text, with commands. The scripts are data of the game for all maps: an export writes each changed script to
/// its TextAsset.
class ScriptPanel
{
public:
	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, ecs::systems::CommandSystemInterface& commands,
	          std::string& status, bool& open);

private:
	/// Open the script and the section that another panel asks for (`ScriptSectionRequest`), and remove the request.
	void ShowRequestedSection(ecs::Registry& registry, resources::ResourcesInterface& resources, std::string& status);
	void DrawFlowScripts(ecs::Registry& registry, resources::ResourcesInterface& resources,
	                     ecs::systems::CommandSystemInterface& commands, std::string& status);
	void DrawList(ecs::Registry& registry, resources::ResourcesInterface& resources, std::string& status);
	void DrawScript(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                entt::entity entity);
	void DrawLines(ecs::Registry& registry, entt::entity entity);
	void DrawLineEditor(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                    entt::entity entity);
	void DrawWholeText(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                   entt::entity entity);

	TableStatementView _tables; ///< The tab of the statements in the game tables.
	std::array<char, 96> _filter {};
	/// The scripts that pass the filter, in the order of the list, and the values that made the list. The panel makes
	/// the list again only when the filter or the number of scripts changes.
	std::vector<entt::entity> _listed;
	std::string _listedFilter;
	size_t _listedCount = SIZE_MAX;
	entt::entity _shown = entt::null;     ///< The script that the editors below show.
	std::optional<size_t> _line;          ///< The selected line of the shown script.
	std::optional<size_t> _scrollTo;      ///< A line to show at the next frame.
	std::optional<size_t> _requestedLine; ///< The header of a section that another panel asked for.
	std::string _lineText;                ///< The text of the line editor.
	bool _lineTextFresh = false;          ///< The line editor shows the text of the selected line.
	bool _wholeText = false;              ///< Show the editor of all the text.
	std::string _wholeTextBuffer;
	/// The texts of the argument fields, by the index of the call and of the argument, while the user changes one.
	std::map<std::pair<size_t, size_t>, std::string> _argumentBuffers;
	bool _argumentsActive = false; ///< An argument field had the keyboard focus in the last frame.
	/// The drawn x position of each byte of each line of the shown text, measured when a line first shows. A change of
	/// the text or of the font size measures the lines again.
	std::string _layoutText;
	float _layoutFontSize = 0.0f;
	std::vector<std::vector<float>> _layout;
};

} // namespace moa::editor
