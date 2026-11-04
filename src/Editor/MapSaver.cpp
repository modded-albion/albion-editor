/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "MapSaver.h"

#include <cctype>
#include <cstdint>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <moa/common/ExportPath.h>

#include "DistrictGeometry.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/HandPowers.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapObjects.h"
#include "ECS/Components/ObjectModel.h"
#include "ECS/Components/Quests.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"
#include "PathGeometry.h"
#include "Resources/ResourcesInterface.h"

namespace moa::editor
{

namespace
{
using namespace ecs::components;

[[nodiscard]] gamestate::Vec3 ToVec3(const glm::vec3& value)
{
	return {value.x, value.y, value.z};
}

/// One object of one kind, with the key that puts it in order: original records in their order, then copies in the
/// order that the user added them.
template <typename T>
struct Pending
{
	std::tuple<int, int32_t, uint32_t> order;
	gamestate::EditedRecord<T> record;
};

template <typename T>
void Add(std::vector<Pending<T>>& list, const std::vector<T>& original, const Source& source, entt::entity entity,
         auto&& overlay)
{
	const auto base = source.index >= 0 ? source.index : source.copyOf;
	if (base < 0 || base >= static_cast<int32_t>(original.size()))
	{
		return;
	}
	Pending<T> item {
	    .order = {source.index >= 0 ? 0 : 1, source.index >= 0 ? source.index : 0, entt::to_integral(entity)},
	    .record = {.value = original[static_cast<size_t>(base)], .sourceIndex = source.index, .copyOf = source.copyOf},
	};
	overlay(item.record.value);
	list.push_back(std::move(item));
}

/// Write the text to `<prefix>-<date>-<time>.json` in the folder, never in a game folder. Return the path.
[[nodiscard]] Result<std::filesystem::path> WriteExport(const std::filesystem::path& folder, std::string_view prefix,
                                                        std::string_view text)
{
	if (PathIsInGameFolder(folder))
	{
		return MakeError("the editor does not write into a game folder: {}", folder.string());
	}
	std::error_code error;
	std::filesystem::create_directories(folder, error);
	if (error)
	{
		return MakeError("cannot make the folder {}: {}", folder.string(), error.message());
	}
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	auto path = folder / std::format("{}-{:%Y%m%d-%H%M%S}.json", prefix, now);
	// Two saves in the same second get different names, so that the second save does not replace the first.
	for (int copy = 2; std::filesystem::exists(path, error); ++copy)
	{
		path = folder / std::format("{}-{:%Y%m%d-%H%M%S}-{}.json", prefix, now, copy);
	}
	std::ofstream file(path, std::ios::binary);
	file.write(text.data(), static_cast<std::streamsize>(text.size()));
	if (!file)
	{
		return MakeError("cannot write {}", path.string());
	}
	return path;
}

/// The built distance that the game reads for a path that is fully built, compared to the length of the new path. The
/// game limits the built distance to the length of the path.
constexpr float k_FullyBuiltFactor = 2.0f;
/// The game counts a path as fully built if the built distance is less than its length by this much or less.
constexpr float k_FullyBuiltTolerance = 0.01f;

[[nodiscard]] bool SamePoints(const std::vector<glm::vec3>& points, const std::vector<gamestate::Vec3>& original)
{
	return std::ranges::equal(
	    points, original, [](const glm::vec3& a, const gamestate::Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; });
}

/// Return the paths to save, or no value if the registry has no paths. The original paths keep their order; the new
/// paths follow in the order that the user added them.
[[nodiscard]] std::optional<std::vector<gamestate::EditedRecord<gamestate::Path>>>
CollectPaths(const ecs::Registry& registry, const gamestate::GameState& original)
{
	using Key = std::tuple<int, int32_t, uint32_t>;
	std::vector<std::pair<Key, const MapPath*>> live;
	bool any = false;
	const auto count = static_cast<int32_t>(original.paths.size());
	for (const auto& [entity, path] : registry.View<const MapPath>().each())
	{
		any = true;
		if (registry.Has<Removed>(entity))
		{
			continue;
		}
		if (path.sourceIndex >= 0 && path.sourceIndex < count)
		{
			live.emplace_back(Key {0, path.sourceIndex, 0}, &path);
		}
		else if (path.sourceIndex < 0 && path.templateIndex >= 0 && path.templateIndex < count)
		{
			live.emplace_back(Key {1, 0, entt::to_integral(entity)}, &path);
		}
	}
	if (!any)
	{
		return std::nullopt;
	}
	std::ranges::sort(live, {}, &std::pair<Key, const MapPath*>::first);
	std::vector<gamestate::EditedRecord<gamestate::Path>> records;
	records.reserve(live.size());
	for (const auto& [key, path] : live)
	{
		const auto position = static_cast<int32_t>(records.size());
		if (path->sourceIndex >= 0)
		{
			records.push_back({
			    .value = SavedPath(*path, original.paths[static_cast<size_t>(path->sourceIndex)], position),
			    .sourceIndex = path->sourceIndex,
			    .copyOf = -1,
			});
		}
		else
		{
			records.push_back({.value = NewPathRecord(*path, position), .sourceIndex = -1, .copyOf = path->templateIndex});
		}
	}
	return records;
}

template <typename T>
std::vector<gamestate::EditedRecord<T>> Sorted(std::vector<Pending<T>>& list)
{
	std::ranges::sort(list, {}, &Pending<T>::order);
	std::vector<gamestate::EditedRecord<T>> records;
	records.reserve(list.size());
	for (auto& item : list)
	{
		records.push_back(std::move(item.record));
	}
	return records;
}
} // namespace

gamestate::Path SavedPath(const MapPath& path, const gamestate::Path& original, int32_t index)
{
	auto saved = original;
	saved.cachedIndex = index;
	if (path.roadType == original.roadType && SamePoints(path.points, original.points))
	{
		return saved;
	}
	saved.roadType = path.roadType;
	saved.points.clear();
	for (const auto& point : path.points)
	{
		saved.points.push_back(ToVec3(point));
	}
	const bool fullyBuilt =
	    original.cachedLength > 0.0f && original.finishedDistance >= original.cachedLength - k_FullyBuiltTolerance;
	if (fullyBuilt)
	{
		saved.finishedDistance = k_FullyBuiltFactor * paths::PolylineLength(path.points);
	}
	saved.cachedLength = 0.0f;
	saved.cachedLocStep = 0.0f;
	return saved;
}

gamestate::Path NewPathRecord(const MapPath& path, int32_t index)
{
	gamestate::Path saved {
	    .roadType = path.roadType,
	    .points = {},
	    .playerPath = path.playerPath,
	    .constructionValid = true,
	    .cachedIndex = index,
	    .finishedDistance = k_FullyBuiltFactor * paths::PolylineLength(path.points),
	    .cachedLength = 0.0f,
	    .cachedLocStep = 0.0f,
	};
	saved.points.reserve(path.points.size());
	for (const auto& point : path.points)
	{
		saved.points.push_back(ToVec3(point));
	}
	return saved;
}

namespace
{
/// The mana of the hand to write, or no value if the registry has no mana or the mana did not change.
[[nodiscard]] std::optional<float> HandManaEdit(const ecs::Registry& registry, const gamestate::GameState& original)
{
	const auto* hand = registry.Context().find<HandMana>();
	if (hand == nullptr || !hand->mana || !original.powerMana || *hand->mana == *original.powerMana)
	{
		return std::nullopt;
	}
	return hand->mana;
}
} // namespace

gamestate::EditedGameState CollectEdits(const ecs::Registry& registry, const gamestate::GameState& original)
{
	std::vector<Pending<gamestate::Building>> buildings;
	std::vector<Pending<gamestate::Decoration>> decorations;
	std::vector<Pending<gamestate::NamedPoint>> namedPoints;
	std::vector<Pending<gamestate::TreasurePit>> treasurePits;
	std::vector<Pending<gamestate::TreasureChest>> treasureChests;
	std::vector<Pending<gamestate::Grotesque>> grotesques;
	std::vector<Pending<gamestate::WildBlock>> wildBlocks;
	std::vector<Pending<gamestate::Farm>> farms;

	for (const auto& [entity, object, transform, source] :
	     registry.View<const MapObject, const Transform, const Source>(entt::exclude<Removed>).each())
	{
		const auto position = ToVec3(transform.position);
		const auto yaw = transform.rotation.y;
		switch (object.kind)
		{
		case MapObjectKind::Building:
			Add(buildings, original.buildings, source, entity, [&](gamestate::Building& value) {
				value.name = object.name;
				value.x = transform.position.x;
				value.z = transform.position.z;
				value.direction = yaw;
				if (const auto* building = registry.TryGet<Building>(entity); building != nullptr)
				{
					value.id = building->id;
					value.title = building->title;
				}
			});
			break;
		case MapObjectKind::Decoration:
			Add(decorations, original.decorations, source, entity, [&](gamestate::Decoration& value) {
				value.name = object.name;
				value.position = position;
				value.rotation = ToVec3(transform.rotation);
				value.scale = ToVec3(transform.scale);
				if (const auto* decoration = registry.TryGet<Decoration>(entity); decoration != nullptr)
				{
					value.displayName = decoration->displayName;
				}
			});
			break;
		case MapObjectKind::NamedPoint:
			Add(namedPoints, original.namedPoints, source, entity, [&](gamestate::NamedPoint& value) {
				value.name = object.name;
				value.position = {transform.position.x, transform.position.z};
				value.yRotation = yaw;
				if (const auto* point = registry.TryGet<NamedPoint>(entity); point != nullptr)
				{
					value.subScene = point->subScene;
				}
			});
			break;
		case MapObjectKind::TreasurePit:
			Add(treasurePits, original.treasurePits, source, entity, [&](gamestate::TreasurePit& value) {
				value.position = position;
				value.rotation = yaw;
				if (const auto* treasure = registry.TryGet<Treasure>(entity); treasure != nullptr)
				{
					value.content = treasure->content;
				}
			});
			break;
		case MapObjectKind::TreasureChest:
			Add(treasureChests, original.treasureChests, source, entity, [&](gamestate::TreasureChest& value) {
				value.position = position;
				value.rotation = yaw;
				if (const auto* treasure = registry.TryGet<Treasure>(entity); treasure != nullptr)
				{
					value.content = treasure->content;
				}
			});
			break;
		case MapObjectKind::Grotesque:
			Add(grotesques, original.grotesques, source, entity, [&](gamestate::Grotesque& value) {
				value.position = position;
				value.rotation = yaw;
				// The name of a grotesque is its save id.
				value.saveId = object.name;
				if (const auto* appearance = registry.TryGet<Appearance>(entity); appearance != nullptr)
				{
					value.prefab = appearance->prefab;
				}
				if (source.index < 0)
				{
					value.destroyed = false;
				}
			});
			break;
		case MapObjectKind::WildBlock:
			Add(wildBlocks, original.wildBlocks, source, entity, [&](gamestate::WildBlock& value) {
				value.position = position;
				value.rotation = ToVec3(transform.rotation);
				if (const auto* block = registry.TryGet<WildBlock>(entity); block != nullptr)
				{
					value.id = block->id;
				}
				if (const auto* appearance = registry.TryGet<Appearance>(entity); appearance != nullptr)
				{
					value.design = appearance->design;
				}
			});
			break;
		case MapObjectKind::Farm:
			Add(farms, original.farms, source, entity, [&](gamestate::Farm& value) {
				value.position = position;
				if (const auto* farm = registry.TryGet<Farm>(entity); farm != nullptr)
				{
					value.radius = farm->radius;
				}
			});
			break;
		case MapObjectKind::Count:
			break;
		}
	}

	return {
	    .buildings = Sorted(buildings),
	    .decorations = Sorted(decorations),
	    .namedPoints = Sorted(namedPoints),
	    .treasurePits = Sorted(treasurePits),
	    .treasureChests = Sorted(treasureChests),
	    .grotesques = Sorted(grotesques),
	    .wildBlocks = Sorted(wildBlocks),
	    .farms = Sorted(farms),
	    .paths = CollectPaths(registry, original),
	    .questSaveData = std::nullopt,
	    .powerMana = HandManaEdit(registry, original),
	};
}

Result<std::string> MakeHandPowersJson(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	namespace ids = resources::ids;
	const auto text = resources.GetTextAssets()[ids::k_HandPowers.value()];
	const auto original = resources.GetHandPowers()[ids::k_HandPowers.value()];
	if (!text || !original)
	{
		return MakeError("no hand powers are loaded");
	}
	// Each original record keeps its place. A record with no entity keeps its original values.
	std::vector<gamestate::HandPower> powers = *original;
	for (const auto& [entity, power] : registry.View<const HandPower>().each())
	{
		if (power.sourceIndex < powers.size())
		{
			powers[power.sourceIndex] = power.value;
		}
	}
	const std::string_view json {reinterpret_cast<const char*>(text->bytes.data()), text->bytes.size()};
	return gamestate::WriteHandPowers(json, powers);
}

std::vector<gamestate::EditedRegion> CollectRegionEdits(const ecs::Registry& registry)
{
	using Key = std::tuple<int, int32_t, uint32_t>;
	std::vector<std::pair<Key, entt::entity>> order;
	for (const auto& [entity, row] : registry.View<const RegionRow>(entt::exclude<Removed>).each())
	{
		order.emplace_back(Key {row.sourceIndex >= 0 ? 0 : 1, row.sourceIndex, entt::to_integral(entity)}, entity);
	}
	std::ranges::sort(order);
	std::vector<gamestate::EditedRegion> rows;
	rows.reserve(order.size());
	for (const auto& [key, entity] : order)
	{
		const auto& row = registry.Get<RegionRow>(entity);
		rows.push_back({.value = row.value, .sourceIndex = row.sourceIndex, .copyOf = row.copyOf});
	}
	return rows;
}

Result<std::string> MakeRegionTableJson(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	namespace ids = resources::ids;
	const auto text = resources.GetTextAssets()[ids::k_RegionTable.value()];
	if (!text || registry.View<const RegionRow>().empty())
	{
		return MakeError("no region table is loaded");
	}
	const std::string_view json {reinterpret_cast<const char*>(text->bytes.data()), text->bytes.size()};
	return gamestate::WriteRegionTable(json, CollectRegionEdits(registry));
}

std::vector<resources::ScriptTextUpdate> CollectScriptEdits(resources::FlowScriptCache& originals,
                                                            const ecs::Registry& registry)
{
	std::vector<resources::ScriptTextUpdate> updates;
	for (const auto& [entity, script, text] : registry.View<const FlowScript, const ScriptText>().each())
	{
		const auto original = originals[resources::ids::FlowScriptId(script.path)];
		// A script without its original in the cache cannot have an edit: the panel reads the original first.
		if (!original || original->text == text.text)
		{
			continue;
		}
		updates.push_back({.name = script.name, .pathId = script.pathId, .text = text.text});
	}
	std::ranges::sort(updates, {}, &resources::ScriptTextUpdate::pathId);
	return updates;
}

std::vector<gamestate::QuestStatusEdit> CollectQuestEdits(const ecs::Registry& registry)
{
	std::vector<gamestate::QuestStatusEdit> edits;
	for (const auto& [entity, quest] : registry.View<const Quest>().each())
	{
		if (quest.status)
		{
			edits.push_back({.index = quest.sourceIndex, .status = *quest.status});
		}
	}
	std::ranges::sort(edits, {}, &gamestate::QuestStatusEdit::index);
	return edits;
}

Result<std::string> MakeStartMapJson(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	namespace ids = resources::ids;
	const auto text = resources.GetTextAssets()[ids::k_StartMap.value()];
	const auto state = resources.GetGameStates()[ids::k_StartMap.value()];
	if (!text || !state)
	{
		return MakeError("no start map is loaded");
	}
	const std::string_view original {reinterpret_cast<const char*>(text->bytes.data()), text->bytes.size()};
	auto edits = CollectEdits(registry, *state);
	if (const auto quests = CollectQuestEdits(registry); !quests.empty())
	{
		auto questText = gamestate::WriteQuestSave(state->questSaveData, quests);
		if (!questText)
		{
			return questText.GetError();
		}
		edits.questSaveData = std::move(*questText);
	}
	return gamestate::WriteGameState(original, edits);
}

Result<std::filesystem::path> SaveStartMap(resources::ResourcesInterface& resources, const ecs::Registry& registry,
                                           const std::filesystem::path& folder)
{
	auto json = MakeStartMapJson(resources, registry);
	if (!json)
	{
		return json.GetError();
	}
	return WriteExport(folder, "seedmoa", *json);
}

gamestate::EditedDistricts CollectDistrictEdits(const ecs::Registry& registry, const gamestate::DistrictMap& original)
{
	// Original records keep their order; new records follow in the order that the user added them.
	using Key = std::tuple<int, int32_t, uint32_t>;
	const auto order = [](int32_t sourceIndex, entt::entity entity) {
		return Key {sourceIndex >= 0 ? 0 : 1, sourceIndex, entt::to_integral(entity)};
	};

	std::vector<std::pair<Key, entt::entity>> vertexOrder;
	for (const auto& [entity, vertex] : registry.View<const DistrictVertex>(entt::exclude<Removed>).each())
	{
		vertexOrder.emplace_back(order(vertex.sourceIndex, entity), entity);
	}
	std::ranges::sort(vertexOrder);
	std::vector<std::pair<Key, entt::entity>> edgeOrder;
	for (const auto& [entity, edge] : registry.View<const DistrictEdge>(entt::exclude<Removed>).each())
	{
		edgeOrder.emplace_back(order(edge.sourceIndex, entity), entity);
	}
	std::ranges::sort(edgeOrder);
	std::vector<std::pair<Key, entt::entity>> districtOrder;
	for (const auto& [entity, polygon] : registry.View<const DistrictPolygon>(entt::exclude<Removed>).each())
	{
		districtOrder.emplace_back(order(polygon.sourceIndex, entity), entity);
	}
	std::ranges::sort(districtOrder);

	std::unordered_map<entt::entity, int32_t> vertexIndex;
	std::unordered_map<entt::entity, int32_t> edgeIndex;
	std::unordered_map<entt::entity, int32_t> districtIndex;
	gamestate::EditedDistricts edited;
	for (const auto& [key, entity] : vertexOrder)
	{
		const auto& vertex = registry.Get<DistrictVertex>(entity);
		vertexIndex[entity] = static_cast<int32_t>(edited.vertices.size());
		edited.vertices.push_back({.position = {vertex.position.x, vertex.position.y}, .sourceIndex = vertex.sourceIndex});
	}
	for (const auto& [key, entity] : districtOrder)
	{
		const auto next = static_cast<int32_t>(districtIndex.size());
		districtIndex[entity] = next;
	}
	const auto district = [&](entt::entity entity) {
		const auto it = districtIndex.find(entity);
		return it == districtIndex.end() ? -1 : it->second;
	};
	const auto unchanged = [&](const DistrictVertex& vertex, int32_t originalIndex) {
		return vertex.sourceIndex == originalIndex && originalIndex >= 0 &&
		       static_cast<size_t>(originalIndex) < original.vertices.size() &&
		       original.vertices[static_cast<size_t>(originalIndex)].x == vertex.position.x &&
		       original.vertices[static_cast<size_t>(originalIndex)].y == vertex.position.y;
	};
	for (const auto& [key, entity] : edgeOrder)
	{
		const auto& edge = registry.Get<DistrictEdge>(entity);
		const auto& vertex1 = registry.Get<DistrictVertex>(edge.vertex1);
		const auto& vertex2 = registry.Get<DistrictVertex>(edge.vertex2);
		// The normal changes only when an end of the edge changes, so an edge that the user did not touch keeps the
		// exact numbers of the original.
		bool same = edge.sourceIndex >= 0 && static_cast<size_t>(edge.sourceIndex) < original.edges.size();
		if (same)
		{
			const auto& source = original.edges[static_cast<size_t>(edge.sourceIndex)];
			same = unchanged(vertex1, source.vertex1) && unchanged(vertex2, source.vertex2) &&
			       geometry::NormalSide(vertex1.position, vertex2.position, {source.perpendicular.x, source.perpendicular.y}) ==
			           edge.normalSide;
		}
		std::optional<gamestate::Vec2> normal;
		if (!same)
		{
			const auto value = geometry::EdgeNormal(vertex1.position, vertex2.position, edge.normalSide);
			normal = gamestate::Vec2 {value.x, value.y};
		}
		edgeIndex[entity] = static_cast<int32_t>(edited.edges.size());
		edited.edges.push_back({
		    .vertex1 = vertexIndex.at(edge.vertex1),
		    .vertex2 = vertexIndex.at(edge.vertex2),
		    .district1 = district(edge.district1),
		    .district2 = district(edge.district2),
		    .perpendicular = normal,
		    .sourceIndex = edge.sourceIndex,
		    .copyOf = edge.copyOf,
		});
	}
	for (const auto& [key, entity] : districtOrder)
	{
		const auto& polygon = registry.Get<DistrictPolygon>(entity);
		gamestate::EditedDistrict item {.name = polygon.name, .edges = {}, .sourceIndex = polygon.sourceIndex, .audioId = {}};
		for (const auto edge : polygon.edges)
		{
			if (const auto it = edgeIndex.find(edge); it != edgeIndex.end())
			{
				item.edges.push_back(it->second);
			}
		}
		edited.districts.push_back(std::move(item));
	}
	return edited;
}

Result<std::string> MakeDistrictsJson(resources::ResourcesInterface& resources, const ecs::Registry& registry)
{
	namespace ids = resources::ids;
	const auto text = resources.GetTextAssets()[ids::k_Districts.value()];
	const auto map = resources.GetDistricts()[ids::k_Districts.value()];
	if (!text || !map)
	{
		return MakeError("no districts are loaded");
	}
	const std::string_view original {reinterpret_cast<const char*>(text->bytes.data()), text->bytes.size()};
	return gamestate::WriteDistricts(original, CollectDistrictEdits(registry, *map));
}

Result<std::filesystem::path> SaveDistricts(resources::ResourcesInterface& resources, const ecs::Registry& registry,
                                            const std::filesystem::path& folder)
{
	auto json = MakeDistrictsJson(resources, registry);
	if (!json)
	{
		return json.GetError();
	}
	return WriteExport(folder, "MOADistricts", *json);
}

} // namespace moa::editor
