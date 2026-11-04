/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <vector>

#include <gtest/gtest.h>

#include "ECS/Components/FrameTimings.h"
#include "Editor/FrameStats.h"

using moa::editor::SummariseFrameTimes;

TEST(FrameStats, EmptyListGivesZeros)
{
	const auto summary = SummariseFrameTimes({}, 10.0);
	EXPECT_EQ(summary.count, 0u);
	EXPECT_EQ(summary.longest, 0.0);
}

TEST(FrameStats, FindsThePercentilesAtTheNearestRank)
{
	std::vector<double> times;
	for (int i = 1; i <= 100; ++i)
	{
		times.push_back(static_cast<double>(i));
	}
	const auto summary = SummariseFrameTimes(times, 10.0);
	EXPECT_EQ(summary.count, 100u);
	EXPECT_DOUBLE_EQ(summary.mean, 50.5);
	EXPECT_DOUBLE_EQ(summary.median, 50.0);
	EXPECT_DOUBLE_EQ(summary.p95, 95.0);
	EXPECT_DOUBLE_EQ(summary.p99, 99.0);
	EXPECT_DOUBLE_EQ(summary.longest, 100.0);
	EXPECT_EQ(summary.overLimit, 90u);
}

TEST(FrameStats, OneFrameIsEachPercentile)
{
	const std::vector<double> times {12.5};
	const auto summary = SummariseFrameTimes(times, 10.0);
	EXPECT_DOUBLE_EQ(summary.p95, 12.5);
	EXPECT_DOUBLE_EQ(summary.median, 12.5);
	EXPECT_EQ(summary.overLimit, 1u);
}

TEST(FrameTimings, AddsTheTimesOfOneStageAndKeepsTheOrder)
{
	moa::ecs::components::FrameTimings timings;
	timings.Add("b", 1.0);
	timings.Add("a", 2.0);
	timings.Add("b", 0.5);
	ASSERT_EQ(timings.stages.size(), 2u);
	EXPECT_EQ(timings.stages[0].name, "b");
	EXPECT_DOUBLE_EQ(timings.stages[0].milliseconds, 1.5);
	timings.Clear();
	ASSERT_EQ(timings.stages.size(), 2u);
	EXPECT_DOUBLE_EQ(timings.stages[1].milliseconds, 0.0);
}
