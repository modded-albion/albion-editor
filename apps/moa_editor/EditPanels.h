/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <string>

namespace moa::ecs
{
class Registry;
namespace systems
{
class CommandSystemInterface;
} // namespace systems
} // namespace moa::ecs

namespace moa::editor
{

/// Delete the selected map objects with a command. Return an empty text, or the reason that nothing changed.
std::string DeleteSelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands);

/// Add a copy of each selected map object next to it, with a command, and select the copies. Return an empty text,
/// or the reason that nothing changed.
std::string CopySelection(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands);

/// Show and change the components of the selected map object. With more than one object selected, show the
/// selection and the actions for all of it.
void DrawInspectorPanel(ecs::Registry& registry, ecs::systems::CommandSystemInterface& commands, std::string& status,
                        bool& open);

/// Show the commands of the history. A click on a command undoes or redoes the commands up to it.
void DrawHistoryPanel(ecs::systems::CommandSystemInterface& commands, bool& open);

} // namespace moa::editor
