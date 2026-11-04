/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "FrameStats.h"

#include <cmath>

#include <algorithm>
#include <numeric>
#include <vector>

#include "ECS/Components/FrameTimings.h"
#include "ECS/Registry.h"

namespace moa::editor
{

FrameTimeSummary SummariseFrameTimes(std::span<const double> milliseconds, double limit)
{
	FrameTimeSummary summary;
	if (milliseconds.empty())
	{
		return summary;
	}
	std::vector<double> sorted(milliseconds.begin(), milliseconds.end());
	std::ranges::sort(sorted);
	const auto rank = [&sorted](double percent) {
		const auto index = static_cast<size_t>(std::ceil(percent / 100.0 * static_cast<double>(sorted.size())));
		return sorted[std::clamp<size_t>(index, 1, sorted.size()) - 1];
	};
	summary.count = sorted.size();
	summary.mean = std::accumulate(sorted.begin(), sorted.end(), 0.0) / static_cast<double>(sorted.size());
	summary.median = rank(50.0);
	summary.p95 = rank(95.0);
	summary.p99 = rank(99.0);
	summary.longest = sorted.back();
	summary.overLimit = static_cast<size_t>(std::ranges::count_if(sorted, [limit](double time) { return time > limit; }));
	return summary;
}

CpuScope::CpuScope(ecs::Registry& registry, std::string_view name)
    : _registry(registry)
    , _name(name)
    , _start(std::chrono::steady_clock::now())
{
}

CpuScope::~CpuScope()
{
	const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - _start;
	auto& context = _registry.Context();
	if (!context.contains<ecs::components::FrameTimings>())
	{
		context.emplace<ecs::components::FrameTimings>();
	}
	context.get<ecs::components::FrameTimings>().Add(_name, elapsed.count());
}

} // namespace moa::editor
