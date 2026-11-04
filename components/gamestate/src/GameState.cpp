/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/GameState.h"

#include <unordered_map>

#include <nlohmann/json.hpp>

namespace moa::gamestate
{

namespace
{
using Json = nlohmann::json;

[[nodiscard]] Vec2 ReadVec2(const Json& value)
{
	return {value.at("x").get<float>(), value.at("y").get<float>()};
}

[[nodiscard]] Vec3 ReadVec3(const Json& value)
{
	return {value.at("x").get<float>(), value.at("y").get<float>(), value.at("z").get<float>()};
}

/// Read a flag that the game keeps as a boolean or as a number.
[[nodiscard]] bool Flag(const Json& value, const char* key, bool fallback = false)
{
	const auto it = value.find(key);
	if (it == value.end())
	{
		return fallback;
	}
	return it->is_boolean() ? it->get<bool>() : it->is_number() ? it->get<double>() != 0.0 : fallback;
}

[[nodiscard]] std::string Text(const Json& value, const char* key)
{
	return value.value(key, std::string());
}

/// Return the items of a list, or no items when the key is not there.
[[nodiscard]] const Json& List(const Json& root, const char* key)
{
	static const Json k_Empty = Json::array();
	const auto it = root.find(key);
	return it != root.end() && it->is_array() ? *it : k_Empty;
}

/// Map each `references.RefIds` item to its data, so that a `{"rid": N}` value can find its object.
[[nodiscard]] std::unordered_map<int64_t, const Json*> References(const Json& root)
{
	std::unordered_map<int64_t, const Json*> references;
	const auto it = root.find("references");
	if (it == root.end() || !it->is_object())
	{
		return references;
	}
	for (const auto& item : List(*it, "RefIds"))
	{
		if (item.contains("rid") && item.contains("data"))
		{
			references.emplace(item.at("rid").get<int64_t>(), &item.at("data"));
		}
	}
	return references;
}
} // namespace

int32_t PopulationKey(float x, float z)
{
	// The game truncates the position in steps of 0.1 metres toward zero.
	constexpr float k_StepsPerMetre = 10.0f;
	const auto stepX = static_cast<int32_t>(x * k_StepsPerMetre);
	const auto stepZ = static_cast<int32_t>(z * k_StepsPerMetre);
	return static_cast<int32_t>(static_cast<uint32_t>(stepZ) * 0x10000u + static_cast<uint32_t>(stepX));
}

Result<GameState> ParseGameState(std::string_view json)
{
	const auto root = Json::parse(json, nullptr, false);
	if (root.is_discarded() || !root.is_object())
	{
		return MakeError("the GameState is not a JSON object");
	}
	try
	{
		GameState state;
		state.version = root.value("m_version", 0);
		const auto references = References(root);

		for (const auto& item : List(root, "m_buildings"))
		{
			Building building {
			    .id = item.at("m_id").get<int32_t>(),
			    .name = Text(item, "m_name"),
			    .title = Text(item, "m_title"),
			    .setPiecePrefab = Text(item, "m_setPiecePrefab"),
			    .design = {},
			    .x = item.at("m_x").get<float>(),
			    .z = item.at("m_z").get<float>(),
			    .direction = item.value("m_direction", 0.0f),
			    .plantLevel = item.value("m_plantLevel", 0.0f),
			    .cachedWidth = item.value("m_cachedWidth", 0),
			    .cachedHeight = item.value("m_cachedHeight", 0),
			};
			if (const auto design = item.find("m_buildingDesign"); design != item.end() && design->contains("rid"))
			{
				if (const auto it = references.find(design->at("rid").get<int64_t>()); it != references.end())
				{
					building.design = Text(*it->second, "m_design");
				}
			}
			state.buildings.push_back(std::move(building));
		}
		for (const auto& item : List(root, "m_decorations"))
		{
			state.decorations.push_back({
			    .name = Text(item, "m_name"),
			    .displayName = Text(item, "m_displayName"),
			    .position = ReadVec3(item.at("m_position")),
			    .rotation = ReadVec3(item.at("m_rotation")),
			    .scale = item.contains("m_scale") ? ReadVec3(item.at("m_scale")) : Vec3 {1.0f, 1.0f, 1.0f},
			    .health = item.value("m_health", 1.0f),
			    .impactCount = item.value("m_impactCount", 0),
			    .lockedInPlaceState = item.value("m_lockedInPlaceState", 1),
			    .derivedStateRid = item.contains("m_derrivedState") && item.at("m_derrivedState").is_object()
			                           ? item.at("m_derrivedState").value("rid", int64_t {-2})
			                           : int64_t {-2},
			});
		}
		for (const auto& item : List(root, "m_namedPoints"))
		{
			state.namedPoints.push_back({
			    .name = Text(item, "m_name"),
			    .position = ReadVec2(item.at("m_position")),
			    .yRotation = item.value("m_yRotation", 0.0f),
			    .subScene = Text(item, "m_subScene"),
			});
		}
		for (const auto& item : List(root, "m_treasurePits"))
		{
			state.treasurePits.push_back({
			    .position = ReadVec3(item.at("m_position")),
			    .rotation = item.value("m_rotation", 0.0f),
			    .content = Text(item, "m_content"),
			    .prefab = Text(item, "m_prefab"),
			});
		}
		for (const auto& item : List(root, "m_treasureChests"))
		{
			state.treasureChests.push_back({
			    .position = ReadVec3(item.at("m_position")),
			    .rotation = item.value("m_rotation", 0.0f),
			    .content = Text(item, "m_content"),
			    .prefab = Text(item, "m_prefab"),
			    .open = item.value("m_isOpen", false),
			});
		}
		for (const auto& item : List(root, "m_grotesques"))
		{
			state.grotesques.push_back({
			    .prefab = Text(item, "m_prefab"),
			    .saveId = Text(item, "m_explodeSaveId"),
			    .position = ReadVec3(item.at("m_position")),
			    .rotation = item.value("m_rotation", 0.0f),
			    .destroyed = item.value("m_isDestroyed", 0) != 0,
			});
		}
		for (const auto& item : List(root, "m_wildBlocks"))
		{
			state.wildBlocks.push_back({
			    .id = item.at("m_id").get<int32_t>(),
			    .design = Text(item, "m_blockDesign"),
			    .position = ReadVec3(item.at("m_position")),
			    .rotation = ReadVec3(item.at("m_rotation")),
			    .plantLevel = item.value("m_plantLevel", 0.0f),
			});
		}
		for (const auto& item : List(root, "m_farms"))
		{
			state.farms.push_back({.position = ReadVec3(item.at("m_position")), .radius = item.value("m_radius", 0.0f)});
		}
		for (const auto& item : List(root, "m_paths"))
		{
			Path path;
			path.roadType = item.value("m_roadType", 0);
			for (const auto& point : List(item, "m_path"))
			{
				path.points.push_back(ReadVec3(point));
			}
			path.playerPath = Flag(item, "m_isPlayerPath");
			path.constructionValid = Flag(item, "m_isConstructionValid", true);
			path.cachedIndex = item.value("m_cachedIndex", 0);
			path.finishedDistance = item.value("m_finishedDistance", 0.0f);
			path.cachedLength = item.value("m_cachedLength", 0.0f);
			path.cachedLocStep = item.value("m_cachedLocStep", 0.0f);
			state.paths.push_back(std::move(path));
		}
		state.questSaveData = Text(root, "m_questSaveData");
		if (const auto mana = root.find("m_powerMana"); mana != root.end() && mana->is_number())
		{
			state.powerMana = mana->get<float>();
		}
		state.nextWildBlockId = root.value("m_nextWildBlockId", 0);
		if (const auto population = root.find("m_terrainPopulationState"); population != root.end() && population->is_object())
		{
			for (const auto& key : List(*population, "m_deletes"))
			{
				state.populationDeletes.push_back(key.get<int32_t>());
			}
		}
		state.roadPieces = List(root, "m_roadPieces").size();
		return state;
	}
	catch (const Json::exception& error)
	{
		return MakeError("the GameState has a field of the wrong form: {}", error.what());
	}
}

Result<DistrictMap> ParseDistricts(std::string_view json)
{
	const auto root = Json::parse(json, nullptr, false);
	if (root.is_discarded() || !root.is_object())
	{
		return MakeError("the districts are not a JSON object");
	}
	try
	{
		DistrictMap map;
		for (const auto& item : List(root, "m_districtVertices"))
		{
			map.vertices.push_back(ReadVec2(item));
		}
		const auto vertexCount = static_cast<int32_t>(map.vertices.size());
		for (const auto& item : List(root, "m_districtEdges"))
		{
			DistrictEdge edge {
			    .vertex1 = item.at("m_vertex1").get<int32_t>(),
			    .vertex2 = item.at("m_vertex2").get<int32_t>(),
			    .district1 = item.value("m_district1", -1),
			    .district2 = item.value("m_district2", -1),
			    .perpendicular =
			        item.contains("m_district1EdgePerpendicular") ? ReadVec2(item.at("m_district1EdgePerpendicular")) : Vec2 {},
			};
			if (edge.vertex1 < 0 || edge.vertex1 >= vertexCount || edge.vertex2 < 0 || edge.vertex2 >= vertexCount)
			{
				return MakeError("the district edge {} has a vertex outside the {} vertices", map.edges.size(), vertexCount);
			}
			map.edges.push_back(edge);
		}
		const auto edgeCount = static_cast<int32_t>(map.edges.size());
		for (const auto& item : List(root, "m_districtPolygons"))
		{
			District district {.name = Text(item, "m_name"), .edges = {}};
			for (const auto& edge : List(item, "m_edges"))
			{
				const auto index = edge.get<int32_t>();
				if (index < 0 || index >= edgeCount)
				{
					return MakeError("the district '{}' has the edge {}, outside the {} edges", district.name, index,
					                 edgeCount);
				}
				district.edges.push_back(index);
			}
			map.districts.push_back(std::move(district));
		}
		return map;
	}
	catch (const Json::exception& error)
	{
		return MakeError("the districts have a field of the wrong form: {}", error.what());
	}
}

int32_t DecorationTemplateIndex(const std::vector<Decoration>& decorations, std::string_view name)
{
	const auto plain = [](const Decoration& decoration) {
		return decoration.derivedStateRid == -2 && decoration.health == 1.0f && decoration.impactCount == 0 &&
		       decoration.lockedInPlaceState == 1;
	};
	int32_t fallback = -1;
	for (size_t i = 0; i < decorations.size(); ++i)
	{
		if (!plain(decorations[i]))
		{
			continue;
		}
		if (decorations[i].name == name)
		{
			return static_cast<int32_t>(i);
		}
		if (fallback < 0)
		{
			fallback = static_cast<int32_t>(i);
		}
	}
	if (fallback < 0 && !decorations.empty())
	{
		fallback = 0;
	}
	return fallback;
}

} // namespace moa::gamestate
