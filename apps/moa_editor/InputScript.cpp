/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "InputScript.h"

#include <cctype>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>

#include <bgfx/bgfx.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

#include "ECS/Components/Camera.h"
#include "ECS/Components/Editing.h"
#include "ECS/Components/FrameTimings.h"
#include "ECS/Components/Lighting.h"
#include "ECS/Components/MapObject.h"
#include "ECS/Components/MapPaths.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "ECS/Systems/ObjectModelSystemInterface.h"
#include "Editor/FrameStats.h"
#include "Locator.h"
#include "MapPanel.h"

namespace moa::editor
{

namespace
{
constexpr double k_FrameLimitMilliseconds = 10.0; // 100 frames each second

[[nodiscard]] ImGuiKey KeyFromName(std::string name)
{
	for (auto& c : name)
	{
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
	{
		return static_cast<ImGuiKey>(ImGuiKey_A + (name[0] - 'a'));
	}
	if (name == "delete")
	{
		return ImGuiKey_Delete;
	}
	if (name == "escape")
	{
		return ImGuiKey_Escape;
	}
	if (name == "enter")
	{
		return ImGuiKey_Enter;
	}
	return ImGuiKey_None;
}
} // namespace

Result<InputScript> InputScript::Load(const std::filesystem::path& path)
{
	std::ifstream file(path);
	if (!file)
	{
		return MakeError("cannot open the input script {}", path.string());
	}
	// A tool outside waits for the lines of the script in the log, so each line goes out at once.
	spdlog::flush_on(spdlog::level::info);
	InputScript script;
	for (std::string line; std::getline(file, line);)
	{
		if (const auto comment = line.find('#'); comment != std::string::npos)
		{
			line.erase(comment);
		}
		if (line.find_first_not_of(" \t\r") != std::string::npos)
		{
			script._lines.push_back(line);
		}
	}
	return script;
}

bool InputScript::Target(const std::string& name, float& x, float& y) const
{
	const auto* targets = Locator::entitiesRegistry::value().Context().find<ecs::components::ScriptTargets>();
	if (targets == nullptr)
	{
		return false;
	}
	const auto it = targets->points.find(name);
	if (it == targets->points.end())
	{
		spdlog::warn("input script: the target '{}' is not on the screen", name);
		return false;
	}
	x = it->second.x;
	y = it->second.y;
	return true;
}

void InputScript::Sample()
{
	const auto frameTime = static_cast<double>(ImGui::GetIO().DeltaTime) * 1000.0;
	_measured.push_back(frameTime);
	const auto* stats = bgfx::getStats();
	const auto gpuTime = stats->gpuTimerFreq > 0 ? static_cast<double>(stats->gpuTimeEnd - stats->gpuTimeBegin) * 1000.0 /
	                                                   static_cast<double>(stats->gpuTimerFreq)
	                                             : 0.0;
	const auto renderTime =
	    static_cast<double>(stats->cpuTimeEnd - stats->cpuTimeBegin) * 1000.0 / static_cast<double>(stats->cpuTimerFreq);
	const auto waitTime =
	    static_cast<double>(stats->waitRender + stats->waitSubmit) * 1000.0 / static_cast<double>(stats->cpuTimerFreq);
	_renderTotal += renderTime;
	_gpuTotal += gpuTime;
	_gpuLongest = std::max(_gpuLongest, gpuTime);

	// The stages of the frame before this one: the main loop clears the times after the script reads them.
	std::string stageText;
	if (const auto* timings = Locator::entitiesRegistry::value().Context().find<ecs::components::FrameTimings>();
	    timings != nullptr)
	{
		for (const auto& stage : timings->stages)
		{
			auto it = std::ranges::find(_stageTotals, stage.name, &std::pair<std::string, double>::first);
			if (it == _stageTotals.end())
			{
				_stageTotals.emplace_back(std::string(stage.name), 0.0);
				it = std::prev(_stageTotals.end());
			}
			it->second += stage.milliseconds;
			stageText += std::format("{}{}={:.3f}", stageText.empty() ? "" : "|", stage.name, stage.milliseconds);
		}
	}
	if (!_results.empty())
	{
		// The rows wait in memory until the measure ends, so that the frames of the measure do not wait for the disk.
		_resultRows +=
		    std::format("\"{}\",{},{:.3f},{:.3f},{:.3f},{:.3f},{},{},{},{:.1f},{}\n", _measureText, _measured.size(), frameTime,
		                renderTime, gpuTime, waitTime, stats->numDraw, stats->numTextures, stats->numVertexBuffers,
		                static_cast<double>(stats->textureMemoryUsed) / 1048576.0, stageText);
	}

	if (--_measureFrames == 0)
	{
		if (!_results.empty())
		{
			std::ofstream(_results, std::ios::app) << _resultRows;
			_resultRows.clear();
		}
		const auto summary = SummariseFrameTimes(_measured, k_FrameLimitMilliseconds);
		const auto frames = static_cast<double>(_measured.size());
		spdlog::info("input script:{} ({} frames: mean {:.2f} ms, median {:.2f} ms, p95 {:.2f} ms, p99 {:.2f} ms, longest "
		             "{:.2f} ms, {} over 10 ms, {} draws, render thread {:.2f} ms, waits {:.2f} ms, GPU {:.2f} ms mean "
		             "{:.2f} ms longest, {} textures ({:.0f} MB), {} vertex buffers, {} index buffers, GPU memory {:.0f} MB)",
		             _measureText, summary.count, summary.mean, summary.median, summary.p95, summary.p99, summary.longest,
		             summary.overLimit, stats->numDraw, _renderTotal / frames, waitTime, _gpuTotal / frames, _gpuLongest,
		             stats->numTextures, static_cast<double>(stats->textureMemoryUsed) / 1048576.0, stats->numVertexBuffers,
		             stats->numIndexBuffers, static_cast<double>(std::max<int64_t>(stats->gpuMemoryUsed, 0)) / 1048576.0);
		std::string stages;
		for (const auto& [name, total] : _stageTotals)
		{
			stages += std::format(" {} {:.2f}", name, total / frames);
		}
		spdlog::info("input script:{} (CPU stages, mean ms:{})", _measureText, stages);
	}
}

void InputScript::StartMeasure(int frames, std::istream& line)
{
	std::getline(line, _measureText);
	_measureFrames = frames;
	_measured.clear();
	_stageTotals.clear();
	_renderTotal = 0.0;
	_gpuTotal = 0.0;
	_gpuLongest = 0.0;
}

bool InputScript::Feed()
{
	auto& io = ImGui::GetIO();
	// The panels publish the positions of their parts while a script runs.
	auto& registry = Locator::entitiesRegistry::value();
	if (!registry.Context().contains<ecs::components::ScriptTargets>())
	{
		registry.Context().emplace<ecs::components::ScriptTargets>();
	}
	// Keep the pointer where the script put it, also when the backend reads the real mouse.
	io.AddMousePosEvent(_x, _y);
	if (_releaseKey != 0)
	{
		io.AddKeyEvent(static_cast<ImGuiKey>(_releaseKey), false);
		if (_releaseCtrl)
		{
			io.AddKeyEvent(ImGuiMod_Ctrl, false);
		}
		if (_releaseShift)
		{
			io.AddKeyEvent(ImGuiMod_Shift, false);
		}
		_releaseKey = 0;
		_releaseCtrl = false;
		_releaseShift = false;
		return true;
	}
	if (_dragFrames > 0)
	{
		_x += (_targetX - _x) / static_cast<float>(_dragFrames);
		_y += (_targetY - _y) / static_cast<float>(_dragFrames);
		io.AddMousePosEvent(_x, _y);
		--_dragFrames;
		if (_measureFrames > 0)
		{
			Sample();
		}
		return true;
	}
	if (_measureFrames > 0)
	{
		Sample();
		return true;
	}
	if (_wait > 0)
	{
		--_wait;
		return true;
	}
	if (_waitModels > 0)
	{
		--_waitModels;
		if (!Locator::objectModels::has_value() || Locator::objectModels::value().Idle())
		{
			_waitModels = 0;
		}
		return true;
	}
	while (!Done())
	{
		std::istringstream line(_lines[_line++]);
		std::string command;
		line >> command;
		if (command == "wait")
		{
			line >> _wait;
			return true;
		}
		if (command == "wait-models")
		{
			line >> _waitModels;
			return true;
		}
		if (command == "measure")
		{
			int frames = 0;
			line >> frames;
			StartMeasure(frames, line);
			if (_measureFrames > 0)
			{
				return true;
			}
			continue;
		}
		if (command == "measure-drag")
		{
			line >> _targetX >> _targetY >> _dragFrames;
			StartMeasure(_dragFrames, line);
			return true;
		}
		if (command == "results")
		{
			std::string path;
			std::getline(line >> std::ws, path);
			_results = path;
			if (!std::filesystem::exists(_results))
			{
				std::ofstream(_results)
				    << "label,frame,frame_ms,render_ms,gpu_ms,wait_ms,draws,textures,vertex_buffers,texture_mb,stages\n";
			}
			continue;
		}
		if (command == "show")
		{
			PanelRequest request;
			std::string state;
			line >> request.name >> state;
			request.open = state != "off";
			_panelRequests.push_back(std::move(request));
			return true;
		}
		if (command == "move")
		{
			line >> _x >> _y;
			io.AddMousePosEvent(_x, _y);
			return true;
		}
		if (command == "drag")
		{
			line >> _targetX >> _targetY >> _dragFrames;
			return true;
		}
		if (command == "move-ground")
		{
			// The Map panel gives the screen positions of two ground positions while the user draws a district.
			float groundX = 0.0f;
			float groundZ = 0.0f;
			line >> groundX >> groundZ;
			float x0 = 0.0f;
			float y0 = 0.0f;
			float x1 = 0.0f;
			float y1 = 0.0f;
			if (!Target("map.ground:0,0", x0, y0) || !Target("map.ground:100,100", x1, y1))
			{
				continue;
			}
			_x = x0 + (x1 - x0) * groundX / 100.0f;
			_y = y0 + (y1 - y0) * groundZ / 100.0f;
			io.AddMousePosEvent(_x, _y);
			return true;
		}
		if (command == "move-to" || command == "drag-to" || command == "measure-drag-to")
		{
			std::string name;
			line >> name;
			int frames = 0;
			if (command != "move-to")
			{
				line >> frames;
			}
			float x = 0.0f;
			float y = 0.0f;
			if (!Target(name, x, y))
			{
				continue;
			}
			float dx = 0.0f;
			float dy = 0.0f;
			if (line >> dx >> dy)
			{
				x += dx;
				y += dy;
			}
			if (command == "measure-drag-to")
			{
				StartMeasure(frames, line);
			}
			if (command == "move-to")
			{
				_x = x;
				_y = y;
				io.AddMousePosEvent(_x, _y);
			}
			else
			{
				_targetX = x;
				_targetY = y;
				_dragFrames = std::max(frames, 1);
			}
			return true;
		}
		if (command == "select")
		{
			std::string name;
			line >> name;
			ClearSelection(registry);
			bool found = false;
			for (const auto& [entity, object] :
			     registry.View<const ecs::components::MapObject>(entt::exclude<ecs::components::Removed>).each())
			{
				if (object.name == name)
				{
					registry.Assign<ecs::components::Selected>(entity);
					found = true;
					break;
				}
			}
			if (!found)
			{
				spdlog::warn("input script: no map object has the name '{}'", name);
			}
			continue;
		}
		if (command == "select-path")
		{
			int32_t index = -1;
			line >> index;
			ClearSelection(registry);
			registry.Raw().clear<ecs::components::SelectedPath>();
			for (const auto& [entity, path] :
			     registry.View<const ecs::components::MapPath>(entt::exclude<ecs::components::Removed>).each())
			{
				if (path.sourceIndex == index)
				{
					registry.Assign<ecs::components::SelectedPath>(entity);
					break;
				}
			}
			continue;
		}
		if (command == "log-history")
		{
			const auto& commands = Locator::commandSystem::value();
			const auto descriptions = commands.Descriptions();
			spdlog::info("input script: the history has {} commands, {} done", descriptions.size(), commands.Position());
			for (const auto& description : descriptions)
			{
				spdlog::info("input script: history: {}", description);
			}
			continue;
		}
		if (command == "shift")
		{
			std::string state;
			line >> state;
			io.AddKeyEvent(ImGuiMod_Shift, state == "down");
			io.AddKeyEvent(ImGuiKey_LeftShift, state == "down");
			return true;
		}
		if (command == "down" || command == "up")
		{
			// The button is left, right or middle; the left button when the line does not name one.
			std::string name;
			line >> name;
			const int button = name == "right"    ? ImGuiMouseButton_Right
			                   : name == "middle" ? ImGuiMouseButton_Middle
			                                      : ImGuiMouseButton_Left;
			io.AddMouseButtonEvent(button, command == "down");
			return true;
		}
		if (command == "wheel")
		{
			float steps = 0.0f;
			line >> steps;
			io.AddMouseWheelEvent(0.0f, steps);
			return true;
		}
		if (command == "key")
		{
			std::string name;
			line >> name;
			std::string_view keyName = name;
			const bool ctrl = keyName.starts_with("ctrl+");
			keyName.remove_prefix(ctrl ? 5 : 0);
			const bool shift = keyName.starts_with("shift+");
			keyName.remove_prefix(shift ? 6 : 0);
			const auto key = KeyFromName(std::string(keyName));
			if (key == ImGuiKey_None)
			{
				spdlog::warn("input script: the key '{}' is not known", name);
				continue;
			}
			if (ctrl)
			{
				io.AddKeyEvent(ImGuiMod_Ctrl, true);
			}
			if (shift)
			{
				io.AddKeyEvent(ImGuiMod_Shift, true);
			}
			io.AddKeyEvent(key, true);
			_releaseKey = key;
			_releaseCtrl = ctrl;
			_releaseShift = shift;
			return true;
		}
		if (command == "camera")
		{
			auto& context = registry.Context();
			if (!context.contains<ecs::components::Camera>())
			{
				context.emplace<ecs::components::Camera>();
			}
			auto& camera = context.get<ecs::components::Camera>();
			line >> camera.focus.x >> camera.focus.y >> camera.focus.z >> camera.yaw >> camera.pitch >> camera.distance;
			camera.framed = true;
			continue;
		}
		if (command == "window")
		{
			ImVec2 position;
			ImVec2 size;
			line >> position.x >> position.y >> size.x >> size.y >> std::ws;
			std::string name;
			std::getline(line, name);
			ImGui::SetWindowPos(name.c_str(), position);
			ImGui::SetWindowSize(name.c_str(), size);
			ImGui::SetWindowFocus(name.c_str());
			continue;
		}
		if (command == "type")
		{
			std::string text;
			std::getline(line >> std::ws, text);
			io.AddInputCharactersUTF8(text.c_str());
			return true;
		}
		if (command == "screenshot")
		{
			// bgfx writes the image of the window at the end of the next frames, to a TGA file in the folder of the
			// editor.
			std::string name;
			line >> name;
			bgfx::requestScreenShot(BGFX_INVALID_HANDLE, (name + ".tga").c_str());
			spdlog::info("input script: screenshot {}", name);
			continue;
		}
		if (command == "log")
		{
			std::string text;
			std::getline(line, text);
			spdlog::info("input script:{} ({:.1f} frames each second, {:.2f} ms)", text, static_cast<double>(io.Framerate),
			             static_cast<double>(1000.0f / io.Framerate));
			continue;
		}
		if (command == "lighting")
		{
			// Change one setting of the Lighting panel: hour, sky, fog, post, bloom, vignette or tonemapper (-1 for
			// the tone mapper of the game).
			auto& context = registry.Context();
			if (!context.contains<ecs::components::LightingSettings>())
			{
				context.emplace<ecs::components::LightingSettings>();
			}
			auto& settings = context.get<ecs::components::LightingSettings>();
			std::string name;
			float value = 0.0f;
			line >> name >> value;
			const bool on = value != 0.0f;
			if (name == "hour")
			{
				settings.hour = value;
			}
			else if (name == "sky")
			{
				settings.sky = on;
			}
			else if (name == "fog")
			{
				settings.fog = on;
			}
			else if (name == "post")
			{
				settings.postProcess = on;
			}
			else if (name == "bloom")
			{
				settings.bloom = on;
			}
			else if (name == "vignette")
			{
				settings.vignette = on;
			}
			else if (name == "tonemapper")
			{
				settings.tonemapperFromGame = value < 0.0f;
				settings.tonemapper = static_cast<lighting::Tonemapper>(std::clamp(static_cast<int>(value), 0, 2));
			}
			else
			{
				spdlog::warn("input script: the lighting setting '{}' is not known", name);
			}
			continue;
		}
		if (command == "quit")
		{
			return false;
		}
		spdlog::warn("input script: the command '{}' is not known", command);
	}
	return true;
}

} // namespace moa::editor
