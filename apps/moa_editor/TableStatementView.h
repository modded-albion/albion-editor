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

#include <entt/entity/entity.hpp>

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

/// The table statements view of the Scripts panel: each field of the game tables that holds statements (the powers
/// of the gifts, the actions of the decisions, the waves of the days, the night card commands, the tournament waves).
/// It lists the fields by table with a filter, and shows the selected field with a colour for each part, the problems
/// that the checks find, and the help of each function or command. The user changes a part, the arguments of its
/// calls, or all of the text, with commands. An export writes each changed table to its TextAsset.
class TableStatementView
{
public:
	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, ecs::systems::CommandSystemInterface& commands,
	          std::string& status);

	/// Select a field and show it at the next frame.
	void Show(ecs::Registry& registry, entt::entity entity);

private:
	void DrawList(ecs::Registry& registry, resources::ResourcesInterface& resources);
	void DrawField(ecs::Registry& registry, resources::ResourcesInterface& resources,
	               ecs::systems::CommandSystemInterface& commands, std::string& status, entt::entity entity);
	void DrawParts(ecs::Registry& registry, entt::entity entity);
	void DrawPartEditor(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                    entt::entity entity);
	void DrawWholeText(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
	                   entt::entity entity);

	std::array<char, 96> _filter {};
	bool _problemsOnly = false;
	bool _scrollToSelected = false;
	entt::entity _shown = entt::null; ///< The field that the editors below show.
	std::optional<size_t> _part;      ///< The selected part of the shown field.
	std::string _partText;            ///< The text of the part editor.
	bool _partTextFresh = false;      ///< The part editor shows the text of the selected part.
	bool _wholeText = false;          ///< Show the editor of all the text.
	std::string _wholeTextBuffer;
	/// The texts of the argument fields, by the index of the call and of the argument, while the user changes one.
	std::map<std::pair<size_t, size_t>, std::string> _argumentBuffers;
	bool _argumentsActive = false; ///< An argument field had the keyboard focus in the last frame.
};

} // namespace moa::editor
