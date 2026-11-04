/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "RegionReferences.h"

#include <format>

#include <moa/gamestate/RegionTable.h>

#include "DistrictGeometry.h"
#include "ECS/Commands/DistrictCommands.h"
#include "ECS/Components/DistrictEntities.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/Transform.h"
#include "ECS/Registry.h"

namespace moa::editor
{

std::vector<DistrictReference> FindDistrictReferences(const ecs::Registry& registry, entt::entity district,
                                                      std::span<const NamedText> texts)
{
	using namespace ecs::components;
	std::vector<DistrictReference> references;
	const auto* polygon = registry.TryGet<DistrictPolygon>(district);
	if (polygon == nullptr)
	{
		return references;
	}
	const auto border = ecs::commands::DistrictBorder(registry, district);
	for (const auto& [entity, object, transform] :
	     registry.View<const MapObject, const Transform>(entt::exclude<Removed>).each())
	{
		if (geometry::PointInside(border, {transform.position.x, transform.position.z}))
		{
			references.push_back({.where = "map object",
			                      .detail = std::format("{} {} at ({:.1f}, {:.1f})", ToString(object.kind),
			                                            object.name.empty() ? "(no name)" : object.name, transform.position.x,
			                                            transform.position.z)});
		}
	}
	if (const auto row = ecs::commands::RegionOfDistrict(registry, polygon->name); row != entt::null)
	{
		const auto& region = registry.Get<RegionRow>(row).value;
		references.push_back(
		    {.where = "region row",
		     .detail = std::format("{} '{}', unlock script '{}'", region.districtId, region.name, region.unlockScript)});
	}
	for (const auto& text : texts)
	{
		for (const auto& found : gamestate::FindIdReferences(text.text, polygon->name))
		{
			references.push_back({.where = text.where, .detail = std::format("line {}: {}", found.line, found.excerpt)});
		}
	}
	return references;
}

} // namespace moa::editor
