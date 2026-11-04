/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <optional>
#include <string>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <moa/terrain/LandBrush.h>

#include "Editor/CameraControl.h"

struct ImDrawList;

namespace moa::ecs
{
class Registry;
namespace components
{
struct ScriptTargets;
} // namespace components
} // namespace moa::ecs

namespace moa::editor
{

/// The brushes that change the land in the 3D view: raise, lower, flatten and smooth. While the tool is on, the left
/// button paints with the brush, and shift with the left button paints the opposite of raise or lower. One stroke is
/// one command of the history, with only the changed rectangle of the land. The tool can move the map objects that
/// stand on the changed land, so that they stay on it.
class LandSculpt
{
public:
	/// Draw the settings of the tool: a check box that turns the tool on, then the brush settings while it is on.
	void DrawSettings(ecs::components::ScriptTargets* targets);

	[[nodiscard]] bool Active() const { return _active; }
	[[nodiscard]] bool Painting() const { return _painting; }

	/// Paint with the left button where the ray meets the land. Call it in each frame after the view image.
	void Update(ecs::Registry& registry, const Ray& ray, bool hovered, float seconds, bool opposite);

	/// Draw the ring of the brush on the land under the pointer.
	void DrawRing(ImDrawList& drawList, const ecs::Registry& registry, const glm::mat4& viewProjection, glm::vec2 origin,
	              glm::vec2 size) const;

	/// The result of the last stroke, for the line under the tool bar. It is empty when there is nothing new.
	[[nodiscard]] std::string TakeMessage();

	/// The mean time in milliseconds that the brush used in each frame of the last stroke.
	[[nodiscard]] float BrushMilliseconds() const { return _brushMilliseconds; }

private:
	void EndStroke(ecs::Registry& registry);

	bool _active = false;
	bool _keepObjects = true;
	terrain::Brush _brush {.mode = terrain::BrushMode::Raise, .radius = 12.0f, .strength = 0.4f, .falloff = 0.6f};
	terrain::StrokeRecorder _stroke;
	bool _painting = false;
	terrain::BrushMode _strokeMode = terrain::BrushMode::Raise;
	std::optional<glm::vec3> _hit; ///< The point of the land under the pointer.
	std::string _message;
	float _brushMilliseconds = 0.0f;
	double _strokeMilliseconds = 0.0;
	int _strokeFrames = 0;
};

} // namespace moa::editor
