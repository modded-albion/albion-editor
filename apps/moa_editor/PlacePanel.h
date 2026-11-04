/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <string>
#include <vector>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::resources
{
class ResourcesInterface;
} // namespace moa::resources

namespace moa::editor
{

/// The Place panel: the objects that the game accepts in a start map (the catalogue of the resource cache), with a
/// filter by kind and a search. A click on an item picks it; then each click on the land in the 3D view places a new
/// object of that kind, and the 3D view shows the object under the pointer. A second click on the item, or Escape in
/// the 3D view, stops the placement.
class PlacePanel
{
public:
	void Draw(ecs::Registry& registry, resources::ResourcesInterface& resources, bool& open);

private:
	std::array<char, 64> _filter {};
	int _kind = -1; ///< The index of the kind that the list shows, or -1 for all kinds.

	/// The entries of the catalogue that pass the kind filter and the search, and the values that made the list. The
	/// panel makes the list again only when one of the values changes.
	std::vector<size_t> _shown;
	const void* _shownCatalogue = nullptr;
	int _shownKind = -2;
	std::string _shownFilter;
};

} // namespace moa::editor
