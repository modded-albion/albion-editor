/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Scenery.h"

#include <chrono>
#include <format>
#include <unordered_map>

#include <glm/gtc/type_ptr.hpp>
#include <spdlog/spdlog.h>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
[[nodiscard]] std::string ModelKey(std::string_view sceneNode, const unitymesh::SceneRenderer& renderer)
{
	auto key = std::format("scenery:{}:{}/{}", sceneNode, renderer.mesh.fileId, renderer.mesh.pathId);
	for (const auto& material : renderer.materials)
	{
		key += std::format(":{}/{}", material.fileId, material.pathId);
	}
	return key;
}
} // namespace

unitymesh::SceneScanOptions SceneryScanOptions()
{
	return {
	    .worldRoots = {"Town"},
	    .excludedNames = {"Lights and cameras", "ShaderVariantHolders", "TreePrototypeHolder", "NewCreatureSpawnPoint"},
	};
}

Scenery GroupScenery(const unitymesh::SceneScan& scan, std::string_view sceneNode)
{
	Scenery scenery;
	scenery.lodGroups = scan.lodGroups;
	scenery.skipped = scan.skipped;
	scenery.instances.reserve(scan.renderers.size());
	std::unordered_map<std::string, uint32_t> models;
	for (const auto& renderer : scan.renderers)
	{
		auto key = ModelKey(sceneNode, renderer);
		auto [found, added] = models.try_emplace(key, static_cast<uint32_t>(scenery.models.size()));
		if (added)
		{
			scenery.models.push_back({.key = std::move(key),
			                          .gameObject = {.node = std::string(sceneNode), .pathId = renderer.gameObject},
			                          .instances = 0});
		}
		++scenery.models[found->second].instances;
		scenery.instances.push_back(
		    {.model = found->second,
		     .world = glm::make_mat4(renderer.world.data()),
		     .lodGroup = renderer.lodGroup ? std::optional<uint32_t>(static_cast<uint32_t>(*renderer.lodGroup)) : std::nullopt,
		     .lodLevel = renderer.lodLevel});
	}
	return scenery;
}

SceneryLoader::result_type SceneryLoader::operator()(GameData& gameData, std::string_view sceneNode) const
{
	const auto start = std::chrono::steady_clock::now();
	auto scan = unitymesh::ScanScene(*gameData.assets, sceneNode, SceneryScanOptions());
	if (!scan)
	{
		spdlog::error("the scenery of '{}' does not read: {}", sceneNode, scan.GetError().message);
		return nullptr;
	}
	auto scenery = std::make_shared<Scenery>(GroupScenery(*scan, sceneNode));
	const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
	const auto& skipped = scenery->skipped;
	spdlog::info("the scenery of '{}': {} renderers, {} models, {} LOD groups in {:.0f} ms; not shown: {} outside the "
	             "world, {} interface, {} inactive, {} disabled, {} with no mesh, {} unreadable",
	             sceneNode, scenery->instances.size(), scenery->models.size(), scenery->lodGroups.size(), time.count(),
	             skipped.outsideWorld, skipped.interface, skipped.inactive, skipped.disabled, skipped.noMesh,
	             skipped.unreadable);
	return scenery;
}

} // namespace moa::resources
