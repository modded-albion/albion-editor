/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <chrono>
#include <span>
#include <string_view>

namespace moa::ecs
{
class Registry;
} // namespace moa::ecs

namespace moa::editor
{

/// The summary of a list of frame times, in milliseconds.
struct FrameTimeSummary
{
	size_t count = 0;
	double mean = 0.0;
	double median = 0.0;
	double p95 = 0.0; ///< 95 percent of the frames take this time or less.
	double p99 = 0.0;
	double longest = 0.0;
	size_t overLimit = 0; ///< The frames that take more time than the limit.
};

/// Return the summary of the times. A percentile is the value at the nearest rank. An empty list gives zeros.
[[nodiscard]] FrameTimeSummary SummariseFrameTimes(std::span<const double> milliseconds, double limit);

/// Measure the CPU time from the construction to the destruction, and add it to the stage with this name in the
/// `FrameTimings` of the registry context. Give a name that lives for all the run of the editor, for example a text
/// literal.
class CpuScope
{
public:
	CpuScope(ecs::Registry& registry, std::string_view name);
	~CpuScope();
	CpuScope(const CpuScope&) = delete;
	CpuScope& operator=(const CpuScope&) = delete;

private:
	ecs::Registry& _registry;
	std::string_view _name;
	std::chrono::steady_clock::time_point _start;
};

} // namespace moa::editor
