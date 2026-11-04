/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <moa/common/Result.h>

#include "Commands.h"
#include "ECS/Components/MapPaths.h"

namespace moa::ecs::commands
{

/// The state of one path before or after an edit. A path that does not exist has the Removed component, so that an
/// undo can bring back the same entity.
struct PathState
{
	entt::entity entity = entt::null;
	bool exists = true;
	components::MapPath path;
};

/// Read the state of a path.
[[nodiscard]] PathState CapturePath(const Registry& registry, entt::entity entity);

/// Set a path to a state.
void RestorePath(Registry& registry, const PathState& state);

/// Change paths: a move, an insert or a delete of a point, a new road type, or the delete of a path.
class ChangePaths final: public Command
{
public:
	/// Commands with the same merge key (not zero) for the same paths join into one entry of the history.
	ChangePaths(std::string description, std::vector<PathState> before, std::vector<PathState> after, uint64_t mergeKey = 0);

	[[nodiscard]] std::string Description() const override { return _description; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;
	[[nodiscard]] bool Merge(const Command& next) override;

	[[nodiscard]] std::span<const PathState> After() const { return _after; }

private:
	std::string _description;
	std::vector<PathState> _before;
	std::vector<PathState> _after;
	uint64_t _mergeKey;
};

/// The height of the land at a ground position (x, z), or no value where the editor has no land.
using LandHeight = std::function<std::optional<float>(glm::vec2)>;

/// Make a command that moves one point of a path to a ground position. The point keeps its height above the land: its
/// height changes as much as the land height changes. Where there is no land, the point keeps its height.
[[nodiscard]] Result<std::unique_ptr<ChangePaths>> MakeMovePathPoint(const Registry& registry, entt::entity path, size_t index,
                                                                     glm::vec2 ground, const LandHeight& land,
                                                                     uint64_t mergeKey);

/// Make a command that puts a new point on the segment of the path nearest to a ground position. The new point is on
/// the line between the ends of the segment, also in height.
[[nodiscard]] Result<std::unique_ptr<ChangePaths>> MakeInsertPathPoint(const Registry& registry, entt::entity path,
                                                                       glm::vec2 ground);

/// Make a command that deletes one point. A path keeps at least 2 points.
[[nodiscard]] Result<std::unique_ptr<ChangePaths>> MakeDeletePathPoint(const Registry& registry, entt::entity path,
                                                                       size_t index);

/// Make a command that gives a path another road set. `typeCount` is the number of road sets.
[[nodiscard]] Result<std::unique_ptr<ChangePaths>> MakeSetRoadType(const Registry& registry, entt::entity path,
                                                                   int32_t roadType, size_t typeCount);

/// The rules that a new path must keep, so that the game accepts the record.
struct NewPathRules
{
	size_t minPoints = 2;
	/// The shortest distance on the ground between two points that follow each other, in metres. The game makes no
	/// curve for two points that are nearer, and removes a last point that is nearer to the point before it.
	float minSpacing = 0.1f;
	/// The shortest length of the path on the ground, in metres. The game makes a path of two points that is shorter
	/// longer, and counts it as a path with no length when the player edits it.
	float minLength = 3.0f;
};

/// Return an error if the game would not accept a new path with these points and this road type. `typeCount` is the
/// number of road sets.
[[nodiscard]] Result<void> CheckNewPath(std::span<const glm::vec3> points, int32_t roadType, size_t typeCount,
                                        const NewPathRules& rules = {});

/// Add a new path. The first Do makes the entity; an undo gives it the Removed component and a redo removes it again,
/// so the entity stays the same.
class AddPath final: public Command
{
public:
	explicit AddPath(components::MapPath path);

	[[nodiscard]] std::string Description() const override { return "Add a path"; }
	void Do(Registry& registry) override;
	void Undo(Registry& registry) override;

	[[nodiscard]] entt::entity Added() const { return _entity; }

private:
	components::MapPath _path;
	entt::entity _entity = entt::null;
};

/// Make a command that adds a path with these points and this road set. The saved record copies the keys of a path of
/// the start map, of the same road set if one exists. Return an error if the game would not accept the path.
[[nodiscard]] Result<std::unique_ptr<AddPath>> MakeAddPath(const Registry& registry, std::vector<glm::vec3> points,
                                                           int32_t roadType, size_t typeCount, const NewPathRules& rules = {});

/// Make a command that deletes a path. The entity stays with the Removed component.
[[nodiscard]] Result<std::unique_ptr<ChangePaths>> MakeDeletePath(const Registry& registry, entt::entity path);

} // namespace moa::ecs::commands
