/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <filesystem>
#include <istream>
#include <string>
#include <utility>
#include <vector>

#include <moa/common/Result.h>

namespace moa::editor
{

/// Mouse and key input from a text file, for checks of the editor that run with no person. While a script runs, the
/// editor does not use the real mouse.
///
/// One command on each line; `#` starts a comment:
/// - `wait N`: do nothing for N frames.
/// - `move X Y`: put the pointer at X, Y (pixels in the window).
/// - `drag X Y N`: move the pointer to X, Y in N frames. The buttons that are down stay down.
/// - `down [left|right|middle]`, `up [left|right|middle]`: press or release a button (the left button by default).
/// - `wheel N`: turn the mouse wheel N steps (above 0 to zoom in).
/// - `key KEY`, `key ctrl+KEY`, `key shift+KEY` or `key ctrl+shift+KEY`: press and release a key (a letter, `delete`,
///   `escape` or `enter`).
/// - `type TEXT`: type the text into the widget that has the keyboard focus.
/// - `wait-models N`: wait until the object models are ready, for a maximum of N frames.
/// - `measure N TEXT`: write TEXT with the mean, the percentiles and the longest frame time of the next N frames, the
///   frames over 10 ms, the CPU time of each stage and the draws of the last frame, to the log.
/// - `results PATH`: also write each frame of the next measures to the CSV file PATH (the script adds to the file).
/// - `show PANEL on|off`: open or close a panel: `scripts`, `regions`, `place`, `map`, `objects`, `inspector`,
///   `quests`, `hand-powers`, `history`, `lighting`, `game-data` or `performance`.
/// - `measure-drag X Y N TEXT`: move the pointer to X, Y in N frames, as `drag` does, and measure these frames, as
///   `measure` does.
/// - `move-to NAME [DX DY]`: put the pointer on a named target of a panel (see `ScriptTargets`), moved by DX, DY
///   pixels. Examples: `gizmo.centre`, `gizmo.x`, `gizmo.z`, `gizmo.ring.90`, `3d.view`, `path:12`,
///   `path.point.3`, `place:MA_Barrel`.
/// - `drag-to NAME N [DX DY]`: move the pointer to a named target in N frames, as `drag` does.
/// - `measure-drag-to NAME N DX DY TEXT`: as `drag-to`, and measure these frames, as `measure` does.
/// - `move-ground X Z`: put the pointer on the Map panel at the ground position X, Z (metres), while the user draws
///   a district.
/// - `select NAME`: select the first map object with this name, and only that object.
/// - `select-path INDEX`: select the path with this index in the start map.
/// - `log-history`: write the commands of the history to the log.
/// - `shift down`, `shift up`: press or release the shift key.
/// - `camera X Y Z YAW PITCH DISTANCE`: put the camera of the 3D view on the focus X, Y, Z (metres), with the
///   angles in degrees and the distance from the eye in metres.
/// - `window X Y WIDTH HEIGHT NAME`: put the ImGui window with this name at X, Y with this size, in front.
/// - `screenshot NAME`: write the image of the window to `NAME.tga` in the folder of the editor.
/// - `log TEXT`: write TEXT and the frame rate to the log, so that a tool outside can wait for that point.
/// - `quit`: stop the editor.
class InputScript
{
public:
	[[nodiscard]] static Result<InputScript> Load(const std::filesystem::path& path);

	/// Give the input of this frame to ImGui. Call after the platform backend starts the frame and before
	/// ImGui::NewFrame. Return false when the script asks the editor to stop.
	bool Feed();

	[[nodiscard]] bool Done() const { return _line >= _lines.size(); }

	/// A request of the script to open or close a panel.
	struct PanelRequest
	{
		std::string name;
		bool open = true;
	};

	/// Return the panel requests since the last call, and forget them.
	[[nodiscard]] std::vector<PanelRequest> TakePanelRequests() { return std::exchange(_panelRequests, {}); }

private:
	/// Find a named target and add the offset of the rest of the line. Return false if the target is not there.
	bool Target(const std::string& name, float& x, float& y) const;

	/// Keep the time of this frame for the measure that runs, and write the result after its last frame.
	void Sample();

	/// Start a measure of the next frames. The rest of the line is the text of the measure.
	void StartMeasure(int frames, std::istream& line);

	std::vector<std::string> _lines;
	size_t _line = 0;
	int _wait = 0;
	int _waitModels = 0;
	int _measureFrames = 0;
	std::string _measureText;
	std::vector<double> _measured; ///< The frame times in milliseconds of the measure that runs.
	/// The sum of the CPU time of each stage over the frames of the measure that runs, in the order of the stages.
	std::vector<std::pair<std::string, double>> _stageTotals;
	double _renderTotal = 0.0; ///< The sum of the time of the bgfx render thread over the measure.
	double _gpuTotal = 0.0;
	double _gpuLongest = 0.0;
	std::filesystem::path _results; ///< The CSV file for each frame, or empty.
	std::string _resultRows;        ///< The rows of the measure that runs, for the CSV file.
	std::vector<PanelRequest> _panelRequests;
	int _dragFrames = 0;
	float _x = 0.0f;
	float _y = 0.0f;
	float _targetX = 0.0f;
	float _targetY = 0.0f;
	int _releaseKey = 0; ///< An ImGuiKey to release in the next frame, or 0.
	bool _releaseCtrl = false;
	bool _releaseShift = false;
};

} // namespace moa::editor
