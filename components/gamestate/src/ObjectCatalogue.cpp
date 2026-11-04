/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/ObjectCatalogue.h"

#include <charconv>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <utility>

#include <nlohmann/json.hpp>

namespace moa::gamestate
{

namespace
{
using Json = nlohmann::json;

[[nodiscard]] std::string Text(const Json& item, const char* key)
{
	const auto it = item.find(key);
	if (it == item.end() || it->is_null())
	{
		return {};
	}
	return it->is_string() ? it->get<std::string>() : it->dump();
}

/// The name of a kind of building without the prefix of the game: "NGHouse" gives "House".
[[nodiscard]] std::string PartTypeName(std::string_view partType)
{
	if (partType.starts_with("NG") && partType.size() > 2)
	{
		partType.remove_prefix(2);
	}
	return std::string(partType);
}

/// The kind of building that a design makes: the first block with a kind of building.
[[nodiscard]] const BlockInfo* MainBlock(std::string_view design,
                                         const std::map<std::string, const BlockInfo*, std::less<>>& blocks)
{
	const BlockInfo* first = nullptr;
	for (const auto& id : DesignBlockIds(design))
	{
		const auto it = blocks.find(id);
		if (it == blocks.end())
		{
			continue;
		}
		if (!it->second->partType.empty())
		{
			return it->second;
		}
		first = first != nullptr ? first : it->second;
	}
	return first;
}
} // namespace

std::string_view ToString(ObjectKind kind)
{
	switch (kind)
	{
	case ObjectKind::Building:
		return "Building";
	case ObjectKind::Decoration:
		return "Decoration";
	case ObjectKind::NamedPoint:
		return "Named point";
	case ObjectKind::Grotesque:
		return "Grotesque";
	case ObjectKind::WildBlock:
		return "Wild block";
	case ObjectKind::TreasurePit:
		return "Treasure pit";
	case ObjectKind::TreasureChest:
		return "Treasure chest";
	case ObjectKind::Farm:
		return "Farm";
	}
	return "Unknown";
}

Result<std::vector<BlockInfo>> ParseBlockInfo(std::string_view json)
{
	const auto root = Json::parse(json, nullptr, false);
	if (root.is_discarded() || !root.is_array())
	{
		return MakeError("the block list is not a JSON list");
	}
	std::vector<BlockInfo> blocks;
	blocks.reserve(root.size());
	for (const auto& item : root)
	{
		if (!item.is_object())
		{
			return MakeError("the block {} is not a JSON object", blocks.size());
		}
		auto id = Text(item, "m_prefabName");
		if (id.empty())
		{
			return MakeError("the block {} has no name", blocks.size());
		}
		blocks.push_back({
		    .id = std::move(id),
		    .displayName = Text(item, "m_displayName"),
		    .partType = Text(item, "m_buildingPartType"),
		    .prefabPath = Text(item, "m_prefabPath"),
		});
	}
	return blocks;
}

std::vector<std::string> DesignBlockIds(std::string_view design)
{
	std::vector<std::string> ids;
	const auto next = [&design]() {
		const auto bar = design.find('|');
		const auto part = design.substr(0, bar);
		design.remove_prefix(bar == std::string_view::npos ? design.size() : bar + 1);
		return part;
	};
	const auto countText = next();
	size_t count = 0;
	if (std::from_chars(countText.data(), countText.data() + countText.size(), count).ec != std::errc {})
	{
		return ids;
	}
	for (size_t i = 0; i < count && !design.empty(); ++i)
	{
		const auto block = next();
		ids.emplace_back(block.substr(0, block.find('@')));
	}
	return ids;
}

std::vector<std::string> BaseBlockIds()
{
	constexpr int k_SmallestCells = 1;
	constexpr int k_LargestCells = 5;
	constexpr std::array<std::pair<int, int>, 4> k_LargeBases {{{10, 10}, {14, 14}, {14, 16}, {15, 15}}};
	std::vector<std::string> ids;
	for (int height = k_SmallestCells; height <= k_LargestCells; ++height)
	{
		for (int width = k_SmallestCells; width <= k_LargestCells; ++width)
		{
			ids.push_back(std::format("MABase{}x{}", width, height));
		}
	}
	for (const auto& [width, height] : k_LargeBases)
	{
		ids.push_back(std::format("MABase{}x{}", width, height));
	}
	return ids;
}

std::string SingleBlockDesign(std::string_view blockId)
{
	return std::format("1|{}@|0|", blockId);
}

ObjectCatalogue MakeObjectCatalogue(const GameState& start, std::span<const DecorationInfo> decorations,
                                    std::span<const BlockInfo> blocks)
{
	ObjectCatalogue catalogue;
	std::map<std::string, const BlockInfo*, std::less<>> blockById;
	for (const auto& block : blocks)
	{
		blockById.emplace(block.id, &block);
		catalogue.blockIds.insert(block.id);
	}
	if (!blocks.empty())
	{
		for (auto& id : BaseBlockIds())
		{
			catalogue.blockIds.insert(std::move(id));
		}
	}

	// Decorations: the rows of the table of the game, which makes a decoration from a record by its name.
	for (const auto& decoration : decorations)
	{
		catalogue.decorationNames.insert(decoration.name);
		const auto templateIndex = DecorationTemplateIndex(start.decorations, decoration.name);
		if (templateIndex < 0)
		{
			continue;
		}
		catalogue.entries.push_back({
		    .kind = ObjectKind::Decoration,
		    .name = decoration.name,
		    .displayName = decoration.displayName.empty() ? decoration.name : decoration.displayName,
		    .group = decoration.type,
		    .prefab = decoration.prefabName,
		    .design = {},
		    .templateIndex = templateIndex,
		});
	}

	// Buildings: each different design and set piece of the start map. A new building copies the record.
	std::set<std::string, std::less<>> seen;
	for (size_t i = 0; i < start.buildings.size(); ++i)
	{
		const auto& building = start.buildings[i];
		if (!building.setPiecePrefab.empty())
		{
			catalogue.setPieces.insert(building.setPiecePrefab);
		}
		const auto key = building.setPiecePrefab.empty() ? "design:" + building.design : "set:" + building.setPiecePrefab;
		if ((building.setPiecePrefab.empty() && building.design.empty()) || !seen.insert(key).second)
		{
			continue;
		}
		const auto* main = MainBlock(building.design, blockById);
		std::string label = !building.name.empty() ? building.name : building.title;
		if (label.empty())
		{
			// A design with no block of the table shows the id of its first block.
			const auto ids = DesignBlockIds(building.design);
			label = main != nullptr ? main->displayName : (ids.empty() ? std::string("Building") : ids.front());
		}
		std::string group = "Building";
		if (!building.setPiecePrefab.empty())
		{
			group = "Set piece";
		}
		else if (main != nullptr && !main->partType.empty())
		{
			group = PartTypeName(main->partType);
		}
		catalogue.entries.push_back({
		    .kind = ObjectKind::Building,
		    .name = building.name,
		    .displayName = std::format("{} ({})", label, building.id),
		    .group = std::move(group),
		    .prefab = building.setPiecePrefab,
		    .design = building.setPiecePrefab.empty() ? building.design : std::string {},
		    .templateIndex = static_cast<int32_t>(i),
		});
	}

	// A named point: the game makes a new point for a record with a new name and no sub-scene.
	const auto point = std::ranges::find_if(start.namedPoints, [](const NamedPoint& p) { return p.subScene.empty(); });
	if (point != start.namedPoints.end())
	{
		catalogue.entries.push_back({
		    .kind = ObjectKind::NamedPoint,
		    .name = {},
		    .displayName = "Named point",
		    .group = "Marker",
		    .prefab = {},
		    .design = {},
		    .templateIndex = static_cast<int32_t>(point - start.namedPoints.begin()),
		});
	}

	// Grotesques: the prefabs of the game's own list, and the prefabs that the start map uses. The game does not check
	// the prefab before it makes a grotesque. A new grotesque copies a whole one, the best of the same prefab.
	std::vector<std::string> prefabs(k_GrotesquePrefabs.begin(), k_GrotesquePrefabs.end());
	for (const auto& grotesque : start.grotesques)
	{
		if (!grotesque.prefab.empty() && std::ranges::find(prefabs, grotesque.prefab) == prefabs.end())
		{
			prefabs.push_back(grotesque.prefab);
		}
	}
	const auto whole = [&start](std::string_view prefab) {
		int32_t any = -1;
		for (size_t i = 0; i < start.grotesques.size(); ++i)
		{
			if (start.grotesques[i].destroyed)
			{
				continue;
			}
			if (start.grotesques[i].prefab == prefab)
			{
				return static_cast<int32_t>(i);
			}
			any = any < 0 ? static_cast<int32_t>(i) : any;
		}
		return any;
	};
	for (const auto& prefab : prefabs)
	{
		catalogue.grotesquePrefabs.insert(prefab);
		const auto templateIndex = whole(prefab);
		if (templateIndex < 0)
		{
			continue;
		}
		catalogue.entries.push_back({
		    .kind = ObjectKind::Grotesque,
		    .name = prefab,
		    .displayName = prefab,
		    .group = "Grotesque",
		    .prefab = prefab,
		    .design = {},
		    .templateIndex = templateIndex,
		});
	}

	// Treasure pits and chests: the prefabs that the start map uses, with the content of the first record.
	const auto addTreasures = [&catalogue](ObjectKind kind, const auto& list) {
		std::set<std::string, std::less<>> prefabs;
		for (size_t i = 0; i < list.size(); ++i)
		{
			if (!prefabs.insert(list[i].prefab).second)
			{
				continue;
			}
			catalogue.entries.push_back({
			    .kind = kind,
			    .name = list[i].prefab,
			    .displayName = list[i].prefab.empty() ? std::string(ToString(kind)) : list[i].prefab,
			    .group = std::string(ToString(kind)),
			    .prefab = list[i].prefab,
			    .design = {},
			    .content = list[i].content,
			    .templateIndex = static_cast<int32_t>(i),
			});
		}
	};
	addTreasures(ObjectKind::TreasurePit, start.treasurePits);
	addTreasures(ObjectKind::TreasureChest, start.treasureChests);
	if (!start.farms.empty())
	{
		catalogue.entries.push_back({
		    .kind = ObjectKind::Farm,
		    .name = "Farm",
		    .displayName = "Farm",
		    .group = "Farm",
		    .prefab = {},
		    .design = {},
		    .radius = start.farms.front().radius,
		    .templateIndex = 0,
		});
	}

	// Wild blocks: each block of the block table, as a loose block.
	if (!start.wildBlocks.empty())
	{
		for (const auto& block : blocks)
		{
			catalogue.entries.push_back({
			    .kind = ObjectKind::WildBlock,
			    .name = block.id,
			    .displayName = block.displayName.empty() ? block.id : std::format("{} ({})", block.displayName, block.id),
			    .group = block.partType.empty() ? std::string("Block") : PartTypeName(block.partType),
			    .prefab = {},
			    .design = SingleBlockDesign(block.id),
			    .templateIndex = 0,
			});
		}
	}
	return catalogue;
}

} // namespace moa::gamestate
