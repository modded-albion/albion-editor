/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <algorithm>
#include <string_view>
#include <vector>

namespace moa::ecs::components
{

/// The CPU time of each stage of the last frame of the editor, in milliseconds. The registry context keeps one. A
/// `CpuScope` adds the time of a stage; the main loop clears the list at the start of each frame. The Performance
/// panel and the input script read the list.
struct FrameTimings
{
	struct Stage
	{
		std::string_view name; ///< A text that lives for all the run of the editor.
		double milliseconds = 0.0;
	};

	std::vector<Stage> stages;

	/// Add the time to the stage with this name. A stage that runs two times in a frame gets the sum.
	void Add(std::string_view name, double milliseconds)
	{
		const auto it = std::ranges::find(stages, name, &Stage::name);
		if (it != stages.end())
		{
			it->milliseconds += milliseconds;
		}
		else
		{
			stages.push_back({.name = name, .milliseconds = milliseconds});
		}
	}

	/// Set each time to 0 and keep the names, so that the order of the stages stays the same from frame to frame.
	void Clear()
	{
		for (auto& stage : stages)
		{
			stage.milliseconds = 0.0;
		}
	}
};

} // namespace moa::ecs::components
