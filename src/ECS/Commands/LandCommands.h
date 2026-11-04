/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <span>
#include <string>
#include <vector>

#include <moa/terrain/GridRect.h>
#include <moa/terrain/Heightfield.h>
#include <moa/terrain/LandBrush.h>

#include "Commands.h"

namespace moa::ecs::commands
{

/// Put the heights of a region on the land in the registry context, and record the changed samples for the GPU. With
/// no land in the context, the function has no effect.
void WriteLand(Registry& registry, const terrain::HeightRegion& region);

/// Change the heights of a rectangle of the land: one stroke of a brush. The command keeps only the changed
/// rectangle, before and after. It can also move map objects, so that they stay on the land.
class ChangeLand final: public Command
{
public:
	ChangeLand(std::string description, terrain::HeightChange change, std::vector<ObjectChange> objects = {});

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] const terrain::HeightChange& Heights() const { return _change; }
	[[nodiscard]] std::span<const ObjectChange> Objects() const { return _objects; }

private:
	std::string _description;
	terrain::HeightChange _change;
	std::vector<ObjectChange> _objects;
};

/// Make the changes that keep map objects on the land after a change of heights. An object moves up or down by the
/// change of the land under it if:
///
/// - it is not deleted;
/// - the land under it changed;
/// - its height before the change was within `tolerance` metres of the land.
///
/// `land` has the new heights; `before` has the heights of the changed rectangle before the change.
[[nodiscard]] std::vector<ObjectChange> KeepObjectsOnLand(const Registry& registry, const terrain::Heightfield& land,
                                                          const terrain::HeightRegion& before, float tolerance);

} // namespace moa::ecs::commands
