/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <functional>
#include <optional>
#include <span>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace moa::editor::paths
{

/// The point of a uniform Catmull-Rom curve between `list[index]` and `list[index + 1]`, at `t` from 0 to 1. The
/// neighbours of an end are the end itself.
[[nodiscard]] glm::vec3 CatmullRom(std::span<const glm::vec3> list, int index, float t);

/// The point of the curve through a padded list at `t` from 0 to 1, as the game finds it. The list has one point
/// before the curve and two points after it, so `t` 0 gives `list[1]` and `t` 1 gives `list[size - 3]`. The list
/// must have 4 points at least.
[[nodiscard]] glm::vec3 CatmullRomAt(std::span<const glm::vec3> list, float t);

/// The length of the curve through a padded list on the ground, as the game measures it.
[[nodiscard]] float CatmullRomLength(std::span<const glm::vec3> list);

/// Return true if the game closes the path into a loop: 5 points or more, and the last point less than 2 m from the
/// first point on the ground.
[[nodiscard]] bool IsCycle(std::span<const glm::vec3> points);

/// Make the smooth points of a path as the game makes them: the curve through the points, with new points about
/// `stepSize` metres apart, padded for `CatmullRomAt`. Return an empty list for a path that the game does not show:
/// fewer than 2 points, or 2 points less than 0.1 m apart on the ground.
[[nodiscard]] std::vector<glm::vec3> SmoothPath(std::span<const glm::vec3> points, float stepSize);

/// One point of a curve that `SampleCurve` made.
struct CurveSample
{
	glm::vec3 position {0.0f};
	float distance = 0.0f; ///< The length of the curve from its start to this point, on the ground.
};

/// Make points on the smooth curve of a path, as the game shows it, with about `sampleStep` metres between them. A
/// path that the game does not show gives no points.
[[nodiscard]] std::vector<CurveSample> SampleCurve(std::span<const glm::vec3> points, float stepSize, float sampleStep);

/// The length of a sampled curve on the ground.
[[nodiscard]] float CurveLength(std::span<const CurveSample> curve);

/// The point of a sampled curve at a distance from its start, on a line between two samples. Before the start and
/// after the end, the point is on the line of the first or the last two samples.
[[nodiscard]] glm::vec3 PointAtDistance(std::span<const CurveSample> curve, float distance);

/// The height of the land at a ground position (x, z), or no value where the editor has no land.
using HeightAt = std::function<std::optional<float>(glm::vec2)>;

/// Put each point of a curve on the land, with an offset. A point where there is no land keeps its height.
void DropOnLand(std::vector<CurveSample>& curve, const HeightAt& land, float offset);

/// The direction to the right side of the path at each point of a curve, on the ground and with a length of 1. The
/// game puts the z axis of a piece on this side.
[[nodiscard]] std::vector<glm::vec3> CurveSides(std::span<const CurveSample> curve);

/// The size of a piece of a road set along the path. The game puts the x axis of a piece along the path.
struct PieceFrame
{
	float start = 0.0f;  ///< The lowest x of the piece.
	float length = 0.0f; ///< The size of the piece on x.
};

/// The pieces of a road set that a path uses, in the space of each piece.
struct SectionSet
{
	std::vector<PieceFrame> straights; ///< The straight sections. The game picks one for each section.
	std::optional<PieceFrame> cap;     ///< The piece at the start, and at the end if there is no end cap.
	std::optional<PieceFrame> capEnd;  ///< The piece at the end.
	float inset = 0.0f;                ///< The sections overlap by this length.
	bool onlyWholeSections = false;
};

/// The kinds of pieces along a path.
enum class PieceKind : uint8_t
{
	Straight,
	Cap,
	CapEnd,
};

/// One piece along a path: the piece and the points of the curve where its lowest x and its highest x go.
struct PiecePlace
{
	PieceKind kind = PieceKind::Straight;
	uint32_t variant = 0; ///< The straight section, an index in `SectionSet::straights`.
	glm::vec3 from {0.0f};
	glm::vec3 to {0.0f};
};

/// The random generator that the game uses to pick a straight section, for the path at a position in the list of
/// the paths. Each call gives the next section, from 0 to `count - 1`.
class SectionPicker
{
public:
	explicit SectionPicker(int32_t pathIndex);
	[[nodiscard]] uint32_t Next(uint32_t count);

private:
	uint32_t _state;
};

/// Put the pieces of a road set along a fully built curve, as the game does. The sections follow each other from the
/// start of the curve; each section starts where the last one ends, less the inset. With one straight section and
/// `onlyWholeSections`, the length is a whole number of sections. The last section ends at the end of the path: the
/// editor makes it shorter where the game cuts it. A path that is not a loop gets its caps.
[[nodiscard]] std::vector<PiecePlace> PlacePieces(std::span<const CurveSample> curve, const SectionSet& sections,
                                                  int32_t pathIndex, bool cycle);

/// The world matrix that puts the piece from the x of `frame.start` at `place.from` to the x of `frame.start +
/// frame.length` at `place.to`. The z axis of the piece goes to the right of that line, on the ground.
[[nodiscard]] glm::mat4 PieceMatrix(const PiecePlace& place, const PieceFrame& frame);

} // namespace moa::editor::paths
