/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PathSpline.h"

#include <cmath>

#include <algorithm>
#include <bit>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace moa::editor::paths
{

namespace
{
constexpr float k_Epsilon = 1.0e-5f;
/// Two points of a path closer than this on the ground make no curve.
constexpr float k_MinTwoPointDistance = 0.1f;
/// A path of two points is this long at least, in 3D; the game makes a shorter one longer.
constexpr float k_MinTwoPointLength = 3.0f;
/// The game removes the last point if it is this near the point before it on the ground (the square of the distance).
constexpr float k_DegenerateEndSquared = 0.0001f;
/// A path closes into a loop when its ends are nearer than this on the ground (the square of the distance).
constexpr float k_CycleDistanceSquared = 4.0f;
constexpr size_t k_CycleMinPoints = 5;
/// The most sections on one path, so that a bad length cannot make the editor stop.
constexpr int k_MaxSections = 100000;

[[nodiscard]] float GroundDistance(glm::vec3 a, glm::vec3 b)
{
	return glm::length(glm::vec2(b.x - a.x, b.z - a.z));
}

[[nodiscard]] float GroundDistanceSquared(glm::vec3 a, glm::vec3 b)
{
	const glm::vec2 d(b.x - a.x, b.z - a.z);
	return glm::dot(d, d);
}

[[nodiscard]] glm::vec3 SafeNormalize(glm::vec3 v)
{
	const float length = glm::length(v);
	return length > k_Epsilon ? v / length : glm::vec3(0.0f);
}

[[nodiscard]] uint32_t NextPowerOfTwo(size_t value)
{
	return std::bit_ceil(static_cast<uint32_t>(std::max<size_t>(value, 1)));
}
} // namespace

glm::vec3 CatmullRom(std::span<const glm::vec3> list, int index, float t)
{
	if (list.empty())
	{
		return glm::vec3(0.0f);
	}
	const int last = static_cast<int>(list.size()) - 1;
	if (index < 0)
	{
		t = 0.0f;
	}
	index = std::clamp(index, 0, last);
	const auto at = [&](int i) { return list[static_cast<size_t>(std::clamp(i, 0, last))]; };
	const float t2 = t * t;
	const float t3 = t2 * t;
	return at(index - 1) * (0.5f * (-t3 + 2.0f * t2 - t)) + at(index) * (1.0f - 2.5f * t2 + 1.5f * t3) +
	       at(index + 1) * (0.5f * (-3.0f * t3 + 4.0f * t2 + t)) + at(index + 2) * (0.5f * (t3 - t2));
}

glm::vec3 CatmullRomAt(std::span<const glm::vec3> list, float t)
{
	if (list.size() < 4)
	{
		return list.empty() ? glm::vec3(0.0f) : list[list.size() / 2];
	}
	const int spans = static_cast<int>(list.size()) - 4;
	const float f = static_cast<float>(spans) * t;
	const int index = std::clamp(static_cast<int>(f), 0, spans);
	return CatmullRom(list, index + 1, f - static_cast<float>(index));
}

float CatmullRomLength(std::span<const glm::vec3> list)
{
	if (list.size() < 4)
	{
		return 0.0f;
	}
	const float dt = 0.0625f / static_cast<float>(NextPowerOfTwo(list.size()));
	float length = 0.0f;
	glm::vec3 previous = CatmullRomAt(list, 0.0f);
	for (int step = 1;; ++step)
	{
		const float t = dt * static_cast<float>(step);
		if (t >= 1.0f)
		{
			break;
		}
		const auto point = CatmullRomAt(list, t);
		length += GroundDistance(previous, point);
		previous = point;
	}
	return length;
}

bool IsCycle(std::span<const glm::vec3> points)
{
	return points.size() >= k_CycleMinPoints && GroundDistanceSquared(points.front(), points.back()) < k_CycleDistanceSquared;
}

std::vector<glm::vec3> SmoothPath(std::span<const glm::vec3> input, float stepSize)
{
	std::vector<glm::vec3> points(input.begin(), input.end());
	if (points.size() >= 2 && GroundDistanceSquared(points[points.size() - 2], points.back()) < k_DegenerateEndSquared)
	{
		points.pop_back();
	}
	if (points.size() < 2)
	{
		return {};
	}
	stepSize = std::max(stepSize, 0.5f);
	std::vector<glm::vec3> curve;
	const size_t n = points.size();
	if (n == 2)
	{
		if (GroundDistance(points[0], points[1]) < k_MinTwoPointDistance)
		{
			return {};
		}
		glm::vec3 along = points[1] - points[0];
		if (glm::length(along) < k_MinTwoPointLength)
		{
			along = SafeNormalize(along) * k_MinTwoPointLength;
		}
		curve = {points[0], points[0] + along};
	}
	else
	{
		const bool cycle = IsCycle(points);
		std::vector<glm::vec3> control;
		control.reserve(n + 3);
		if (cycle)
		{
			control.push_back(points[n - 2]);
			control.insert(control.end(), points.begin(), points.end() - 1);
			control.insert(control.end(), {points[0], points[1], points[2]});
		}
		else
		{
			const auto end = SafeNormalize(points[n - 1] - points[n - 2]) * stepSize;
			control.push_back(points[0] + SafeNormalize(points[0] - points[1]) * stepSize);
			control.insert(control.end(), points.begin(), points.end());
			control.push_back(points[n - 1] + end);
			control.push_back(points[n - 1] + 2.0f * end);
		}
		// Put new points about one step apart along the curve.
		const float length = CatmullRomLength(control);
		const float sections = std::max(1.0f, std::ceil(length / stepSize));
		const float section = length / sections;
		const float dt = 0.5f * 0.125f / static_cast<float>(NextPowerOfTwo(n));
		curve.push_back(CatmullRomAt(control, 0.0f));
		glm::vec3 previous = curve.back();
		float counter = section;
		for (int step = 1;; ++step)
		{
			const float t = dt * static_cast<float>(step);
			if (t >= 1.0f - 4.0f * dt)
			{
				break;
			}
			const auto point = CatmullRomAt(control, t);
			counter -= GroundDistance(previous, point);
			if (counter <= 0.0f)
			{
				curve.push_back(previous);
				counter += section;
			}
			previous = point;
		}
		curve.push_back(CatmullRomAt(control, 1.0f));
		if (cycle && curve.size() >= 3)
		{
			const size_t m = curve.size();
			std::vector<glm::vec3> padded;
			padded.reserve(m + 3);
			padded.push_back(curve[m - 2]);
			padded.insert(padded.end(), curve.begin(), curve.end() - 1);
			padded.insert(padded.end(), {curve[0], curve[1], curve[2]});
			return padded;
		}
	}
	// Pad the curve: one point before the start and two after the end, on the lines of the end segments.
	const size_t m = curve.size();
	const auto before = curve[0] - curve[1];
	const auto after = curve[m - 1] - curve[m - 2];
	std::vector<glm::vec3> padded;
	padded.reserve(m + 3);
	padded.push_back(curve[0] + before);
	padded.insert(padded.end(), curve.begin(), curve.end());
	padded.push_back(curve[m - 1] + after);
	padded.push_back(curve[m - 1] + 2.0f * after);
	return padded;
}

std::vector<CurveSample> SampleCurve(std::span<const glm::vec3> points, float stepSize, float sampleStep)
{
	const auto smooth = SmoothPath(points, stepSize);
	std::vector<CurveSample> curve;
	if (smooth.size() < 4)
	{
		return curve;
	}
	// Each span of the smooth points gets samples about `sampleStep` apart.
	const size_t spans = std::max<size_t>(1, smooth.size() - 4);
	sampleStep = std::max(sampleStep, 0.05f);
	curve.push_back({.position = CatmullRomAt(smooth, 0.0f), .distance = 0.0f});
	for (size_t span = 0; span < spans; ++span)
	{
		const float chord = GroundDistance(smooth[span + 1], smooth[span + 2]);
		const int count = std::max(1, static_cast<int>(std::ceil(chord / sampleStep)));
		for (int k = 1; k <= count; ++k)
		{
			const float t =
			    (static_cast<float>(span) + static_cast<float>(k) / static_cast<float>(count)) / static_cast<float>(spans);
			const auto position = CatmullRomAt(smooth, t);
			const float distance = curve.back().distance + GroundDistance(curve.back().position, position);
			curve.push_back({.position = position, .distance = distance});
		}
	}
	return curve;
}

float CurveLength(std::span<const CurveSample> curve)
{
	return curve.empty() ? 0.0f : curve.back().distance;
}

glm::vec3 PointAtDistance(std::span<const CurveSample> curve, float distance)
{
	if (curve.empty())
	{
		return glm::vec3(0.0f);
	}
	if (curve.size() == 1)
	{
		return curve.front().position;
	}
	const auto along = [](const CurveSample& from, const CurveSample& to, float at) {
		const float span = to.distance - from.distance;
		const float fraction = span > k_Epsilon ? (at - from.distance) / span : 0.0f;
		return glm::mix(from.position, to.position, fraction);
	};
	if (distance <= curve.front().distance)
	{
		return along(curve[0], curve[1], distance);
	}
	if (distance >= curve.back().distance)
	{
		return along(curve[curve.size() - 2], curve.back(), distance);
	}
	const auto next = std::ranges::upper_bound(curve, distance, {}, &CurveSample::distance);
	return along(*(next - 1), *next, distance);
}

void DropOnLand(std::vector<CurveSample>& curve, const HeightAt& land, float offset)
{
	for (auto& sample : curve)
	{
		const auto height = land ? land({sample.position.x, sample.position.z}) : std::nullopt;
		sample.position.y = height ? *height + offset : sample.position.y + offset;
	}
}

std::vector<glm::vec3> CurveSides(std::span<const CurveSample> curve)
{
	std::vector<glm::vec3> sides(curve.size(), glm::vec3(1.0f, 0.0f, 0.0f));
	for (size_t i = 0; i < curve.size(); ++i)
	{
		const auto& before = curve[i == 0 ? 0 : i - 1].position;
		const auto& after = curve[std::min(i + 1, curve.size() - 1)].position;
		const glm::vec2 tangent(after.x - before.x, after.z - before.z);
		const float length = glm::length(tangent);
		if (length > k_Epsilon)
		{
			sides[i] = glm::vec3(-tangent.y / length, 0.0f, tangent.x / length);
		}
		else if (i > 0)
		{
			sides[i] = sides[i - 1];
		}
	}
	return sides;
}

SectionPicker::SectionPicker(int32_t pathIndex)
    : _state(static_cast<uint32_t>(pathIndex) + 12345678u)
{
}

uint32_t SectionPicker::Next(uint32_t count)
{
	_state ^= _state << 13;
	_state ^= _state >> 17;
	_state ^= _state << 5;
	return count == 0 ? 0 : (_state & 0x7fffffffu) % count;
}

std::vector<PiecePlace> PlacePieces(std::span<const CurveSample> curve, const SectionSet& sections, int32_t pathIndex,
                                    bool cycle)
{
	std::vector<PiecePlace> places;
	const float total = CurveLength(curve);
	if (sections.straights.empty() || total <= k_Epsilon)
	{
		return places;
	}
	const auto add = [&](PieceKind kind, uint32_t variant, float from, float to) {
		places.push_back(
		    {.kind = kind, .variant = variant, .from = PointAtDistance(curve, from), .to = PointAtDistance(curve, to)});
	};
	float end = total;
	if (sections.straights.size() == 1)
	{
		const float length = std::max(sections.straights[0].length, 0.1f);
		if (sections.onlyWholeSections)
		{
			// The game rounds a half to the even number, as std::rint does in the default rounding mode.
			end = std::max(0.1f, std::rint(total / length) * length);
		}
		const float period = std::max(length - sections.inset, 0.1f);
		float x = 0.0f;
		for (int i = 0; x < end && i < k_MaxSections; ++i, x += period)
		{
			add(PieceKind::Straight, 0, x, x + std::min(length, end - x));
		}
	}
	else
	{
		float longest = 0.0f;
		for (const auto& straight : sections.straights)
		{
			longest = std::max(longest, straight.length);
		}
		const float advance = std::max(longest - sections.inset, 0.1f);
		SectionPicker picker(pathIndex);
		float x = 0.0f;
		for (int i = 0; x < end && i < k_MaxSections; ++i, x += advance)
		{
			const auto variant = picker.Next(static_cast<uint32_t>(sections.straights.size()));
			const float length = std::max(sections.straights[variant].length, 0.1f);
			add(PieceKind::Straight, variant, x, x + std::min(length, end - x));
		}
	}
	if (!cycle)
	{
		// The start cap turns back from the start of the path. The end cap turns back from the end; a cap at the end
		// with no end cap goes on from the end.
		if (sections.cap)
		{
			add(PieceKind::Cap, 0, -sections.cap->start, -(sections.cap->start + sections.cap->length));
		}
		if (sections.capEnd)
		{
			add(PieceKind::CapEnd, 0, end - sections.capEnd->start, end - (sections.capEnd->start + sections.capEnd->length));
		}
		else if (sections.cap)
		{
			add(PieceKind::Cap, 0, end + sections.cap->start, end + sections.cap->start + sections.cap->length);
		}
	}
	return places;
}

glm::mat4 PieceMatrix(const PiecePlace& place, const PieceFrame& frame)
{
	const glm::vec3 along = place.to - place.from;
	const float length = glm::length(along);
	const glm::vec3 forward = length > k_Epsilon ? along / length : glm::vec3(1.0f, 0.0f, 0.0f);
	glm::vec3 right(-forward.z, 0.0f, forward.x);
	const float rightLength = glm::length(right);
	right = rightLength > k_Epsilon ? right / rightLength : glm::vec3(0.0f, 0.0f, 1.0f);
	const glm::vec3 up = glm::normalize(glm::cross(right, forward));
	const float stretch = frame.length > k_Epsilon ? length / frame.length : 1.0f;

	glm::mat4 world(1.0f);
	world[0] = glm::vec4(forward * stretch, 0.0f);
	world[1] = glm::vec4(up, 0.0f);
	world[2] = glm::vec4(right, 0.0f);
	world[3] = glm::vec4(place.from - forward * (stretch * frame.start), 1.0f);
	return world;
}

} // namespace moa::editor::paths
