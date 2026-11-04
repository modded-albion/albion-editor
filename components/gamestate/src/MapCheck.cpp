/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/MapCheck.h"

#include <cmath>

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <numbers>
#include <set>
#include <utility>

namespace moa::gamestate
{

namespace
{
/// A plot of a building as four corners on the ground (x, z).
using Plot = std::array<Vec2, 4>;

class Checker
{
public:
	Checker(const ObjectCatalogue& catalogue, std::optional<MapArea> area)
	    : _catalogue(catalogue)
	    , _area(area)
	{
	}

	template <typename T>
	void Add(CheckLevel level, ObjectKind kind, size_t index, const EditedRecord<T>& record, std::string name,
	         std::string message)
	{
		_issues.push_back({.level = level,
		                   .kind = kind,
		                   .index = static_cast<int32_t>(index),
		                   .added = record.sourceIndex < 0,
		                   .name = std::move(name),
		                   .message = std::move(message)});
	}

	template <typename T>
	void CheckArea(ObjectKind kind, size_t index, const EditedRecord<T>& record, const std::string& name, float x, float z)
	{
		if (_area && (x < _area->minX || x > _area->maxX || z < _area->minZ || z > _area->maxZ))
		{
			Add(CheckLevel::Warning, kind, index, record, name,
			    std::format("it is outside the land of the map ({:.1f}, {:.1f})", x, z));
		}
	}

	/// Check that each block of a design is in the block table.
	template <typename T>
	void CheckDesign(ObjectKind kind, size_t index, const EditedRecord<T>& record, const std::string& name,
	                 std::string_view design)
	{
		if (_catalogue.blockIds.empty())
		{
			return;
		}
		for (const auto& id : DesignBlockIds(design))
		{
			if (!_catalogue.blockIds.contains(id))
			{
				Add(CheckLevel::Warning, kind, index, record, name,
				    std::format("the block '{}' is not in the block table: the game does not make it", id));
			}
		}
	}

	std::vector<CheckIssue> Take()
	{
		std::ranges::stable_sort(_issues, [](const CheckIssue& a, const CheckIssue& b) { return a.added && !b.added; });
		return std::move(_issues);
	}

private:
	const ObjectCatalogue& _catalogue;
	std::optional<MapArea> _area;
	std::vector<CheckIssue> _issues;
};

/// Find the values that two or more records share, and report each record after the first.
template <typename T, typename Key>
void CheckUnique(Checker& checker, ObjectKind kind, const std::vector<EditedRecord<T>>& records, auto&& keyOf, auto&& nameOf,
                 std::string_view what)
{
	std::set<Key> seen;
	for (size_t i = 0; i < records.size(); ++i)
	{
		const auto key = keyOf(records[i].value);
		if (!seen.insert(key).second)
		{
			checker.Add(
			    CheckLevel::Error, kind, i, records[i], nameOf(records[i].value),
			    std::format("it has the same {} as another {}: the game can load the two as one", what, ToString(kind)));
		}
	}
}

[[nodiscard]] Plot PlotOf(const Building& building)
{
	const float halfWidth = static_cast<float>(building.cachedWidth) * k_PlotCellMetres * 0.5f;
	const float halfHeight = static_cast<float>(building.cachedHeight) * k_PlotCellMetres * 0.5f;
	const float angle = building.direction * std::numbers::pi_v<float> / 180.0f;
	const float c = std::cos(angle);
	const float s = std::sin(angle);
	Plot plot;
	const std::array<Vec2, 4> local {
	    {{-halfWidth, -halfHeight}, {halfWidth, -halfHeight}, {halfWidth, halfHeight}, {-halfWidth, halfHeight}}};
	for (size_t i = 0; i < 4; ++i)
	{
		// The turn of a Unity yaw: (0, 0, 1) goes to (sin a, 0, cos a).
		plot[i] = {building.x + local[i].x * c + local[i].y * s, building.z - local[i].x * s + local[i].y * c};
	}
	return plot;
}

/// Return true if the two plots overlap by more than a small distance (the separating axis test).
[[nodiscard]] bool Overlap(const Plot& a, const Plot& b)
{
	constexpr float k_Touch = 0.05f;
	for (const auto* plot : {&a, &b})
	{
		for (size_t i = 0; i < 4; ++i)
		{
			const auto& p = (*plot)[i];
			const auto& q = (*plot)[(i + 1) % 4];
			const Vec2 axis {q.y - p.y, p.x - q.x};
			const float length = std::hypot(axis.x, axis.y);
			if (length <= 0.0f)
			{
				continue;
			}
			const auto project = [&](const Plot& points) {
				float low = std::numeric_limits<float>::max();
				float high = std::numeric_limits<float>::lowest();
				for (const auto& point : points)
				{
					const float value = (point.x * axis.x + point.y * axis.y) / length;
					low = std::min(low, value);
					high = std::max(high, value);
				}
				return std::pair {low, high};
			};
			const auto [lowA, highA] = project(a);
			const auto [lowB, highB] = project(b);
			if (highA <= lowB + k_Touch || highB <= lowA + k_Touch)
			{
				return false;
			}
		}
	}
	return true;
}

[[nodiscard]] std::string BuildingName(const Building& building)
{
	return building.name.empty() ? std::format("building {}", building.id) : building.name;
}
} // namespace

std::vector<CheckIssue> CheckMap(const EditedGameState& edited, const ObjectCatalogue& catalogue, std::optional<MapArea> area)
{
	Checker checker(catalogue, area);

	// Buildings.
	const auto& buildings = edited.buildings;
	for (size_t i = 0; i < buildings.size(); ++i)
	{
		const auto& building = buildings[i].value;
		const auto name = BuildingName(building);
		checker.CheckArea(ObjectKind::Building, i, buildings[i], name, building.x, building.z);
		if (!building.setPiecePrefab.empty())
		{
			if (!catalogue.setPieces.empty() && !catalogue.setPieces.contains(building.setPiecePrefab))
			{
				checker.Add(CheckLevel::Warning, ObjectKind::Building, i, buildings[i], name,
				            std::format("the set piece '{}' is not one that the start map uses", building.setPiecePrefab));
			}
		}
		else if (building.design.empty())
		{
			checker.Add(CheckLevel::Warning, ObjectKind::Building, i, buildings[i], name,
			            "it has no design and no set piece: the game makes no building");
		}
		else
		{
			checker.CheckDesign(ObjectKind::Building, i, buildings[i], name, building.design);
		}
	}
	CheckUnique<Building, int32_t>(
	    checker, ObjectKind::Building, buildings, [](const Building& b) { return b.id; }, BuildingName, "id");
	std::vector<std::pair<size_t, Plot>> plots;
	for (size_t i = 0; i < buildings.size(); ++i)
	{
		if (buildings[i].value.cachedWidth > 0 && buildings[i].value.cachedHeight > 0)
		{
			plots.emplace_back(i, PlotOf(buildings[i].value));
		}
	}
	for (size_t a = 0; a < plots.size(); ++a)
	{
		for (size_t b = a + 1; b < plots.size(); ++b)
		{
			if (Overlap(plots[a].second, plots[b].second))
			{
				// Report the newer object of the two: a new object, else the later one.
				auto [first, second] = std::pair {plots[a].first, plots[b].first};
				if (buildings[first].sourceIndex < 0 && buildings[second].sourceIndex >= 0)
				{
					std::swap(first, second);
				}
				checker.Add(CheckLevel::Warning, ObjectKind::Building, second, buildings[second],
				            BuildingName(buildings[second].value),
				            std::format("its plot overlaps the plot of {}", BuildingName(buildings[first].value)));
			}
		}
	}

	// Decorations.
	for (size_t i = 0; i < edited.decorations.size(); ++i)
	{
		const auto& decoration = edited.decorations[i].value;
		checker.CheckArea(ObjectKind::Decoration, i, edited.decorations[i], decoration.name, decoration.position.x,
		                  decoration.position.z);
		if (!catalogue.decorationNames.empty() && !catalogue.decorationNames.contains(decoration.name))
		{
			checker.Add(CheckLevel::Warning, ObjectKind::Decoration, i, edited.decorations[i], decoration.name,
			            "the name is not in the decoration table: the game does not make it");
		}
	}

	// Named points.
	for (size_t i = 0; i < edited.namedPoints.size(); ++i)
	{
		const auto& point = edited.namedPoints[i].value;
		checker.CheckArea(ObjectKind::NamedPoint, i, edited.namedPoints[i], point.name, point.position.x, point.position.y);
		if (point.name.empty())
		{
			checker.Add(CheckLevel::Error, ObjectKind::NamedPoint, i, edited.namedPoints[i], "(no name)",
			            "a named point needs a name");
		}
	}
	CheckUnique<NamedPoint, std::string>(
	    checker, ObjectKind::NamedPoint, edited.namedPoints, [](const NamedPoint& p) { return p.name; },
	    [](const NamedPoint& p) { return p.name; }, "name");

	// Grotesques.
	for (size_t i = 0; i < edited.grotesques.size(); ++i)
	{
		const auto& grotesque = edited.grotesques[i].value;
		checker.CheckArea(ObjectKind::Grotesque, i, edited.grotesques[i], grotesque.saveId, grotesque.position.x,
		                  grotesque.position.z);
		if (!catalogue.grotesquePrefabs.empty() && !catalogue.grotesquePrefabs.contains(grotesque.prefab))
		{
			checker.Add(CheckLevel::Error, ObjectKind::Grotesque, i, edited.grotesques[i], grotesque.saveId,
			            std::format("the prefab '{}' is not one that the start map uses: the game can fail", grotesque.prefab));
		}
		if (grotesque.saveId.empty())
		{
			checker.Add(CheckLevel::Error, ObjectKind::Grotesque, i, edited.grotesques[i], "(no save id)",
			            "a grotesque needs a save id");
		}
	}
	CheckUnique<Grotesque, std::string>(
	    checker, ObjectKind::Grotesque, edited.grotesques, [](const Grotesque& g) { return g.saveId; },
	    [](const Grotesque& g) { return g.saveId; }, "save id");

	// Wild blocks.
	for (size_t i = 0; i < edited.wildBlocks.size(); ++i)
	{
		const auto& block = edited.wildBlocks[i].value;
		const auto name = std::format("wild block {}", block.id);
		checker.CheckArea(ObjectKind::WildBlock, i, edited.wildBlocks[i], name, block.position.x, block.position.z);
		checker.CheckDesign(ObjectKind::WildBlock, i, edited.wildBlocks[i], name, block.design);
	}
	CheckUnique<WildBlock, int32_t>(
	    checker, ObjectKind::WildBlock, edited.wildBlocks, [](const WildBlock& b) { return b.id; },
	    [](const WildBlock& b) { return std::format("wild block {}", b.id); }, "id");

	// The other kinds: only the area.
	for (size_t i = 0; i < edited.treasurePits.size(); ++i)
	{
		const auto& pit = edited.treasurePits[i].value;
		checker.CheckArea(ObjectKind::TreasurePit, i, edited.treasurePits[i], pit.prefab, pit.position.x, pit.position.z);
	}
	for (size_t i = 0; i < edited.treasureChests.size(); ++i)
	{
		const auto& chest = edited.treasureChests[i].value;
		checker.CheckArea(ObjectKind::TreasureChest, i, edited.treasureChests[i], chest.prefab, chest.position.x,
		                  chest.position.z);
	}
	for (size_t i = 0; i < edited.farms.size(); ++i)
	{
		const auto& farm = edited.farms[i].value;
		checker.CheckArea(ObjectKind::Farm, i, edited.farms[i], "Farm", farm.position.x, farm.position.z);
	}
	return checker.Take();
}

} // namespace moa::gamestate
