/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstdlib>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <SDL3/SDL.h>
#include <bgfx/bgfx.h>
#include <cxxopts.hpp>
#include <glm/vec2.hpp>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <moa/common/ExportPath.h>
#include <moa/mapoverride/MapOverride.h>
#include <moa/modzip/ModInfo.h>
#include <spdlog/spdlog.h>

#include "CustomContentPanel.h"
#include "ECS/Commands/CustomContentCommands.h"
#include "ECS/Components/FrameTimings.h"
#include "ECS/Components/ScriptTargets.h"
#include "ECS/Registry.h"
#include "ECS/Systems/CommandSystemInterface.h"
#include "EditPanels.h"
#include "Editor/CustomContent.h"
#include "Editor/FrameStats.h"
#include "Editor/GameDataCopy.h"
#include "Editor/MapSaver.h"
#include "ExportCheckDialog.h"
#include "Graphics/ImGuiRenderer.h"
#include "Graphics/Renderer.h"
#include "HandPowerPanel.h"
#include "InputScript.h"
#include "LandView.h"
#include "LightingPanel.h"
#include "Locator.h"
#include "MapLoader.h"
#include "PlacePanel.h"
#include "QuestPanel.h"
#include "RegionPanel.h"
#include "ScriptPanel.h"
#include "ScriptWidgets.h"

#if defined(__EMSCRIPTEN__)
#include <moa/unityfs/WebFileSource.h>
#endif
#include "MapPanel.h"
#include "Resources/ResourcesInterface.h"
#include "Window/Window.h"

namespace
{
constexpr glm::ivec2 k_DefaultWindowSize {1600, 900};
constexpr bgfx::ViewId k_LandView = 1;
constexpr bgfx::ViewId k_PreviewView = 200;
constexpr bgfx::ViewId k_ImGuiView = 255;
static_assert(k_LandView + moa::editor::LandView::k_ViewCount <= k_PreviewView,
              "the views of the 3D view and the preview overlap");
static_assert(k_PreviewView < k_ImGuiView, "the view of the preview and ImGui overlap");
constexpr float k_TargetFrameMilliseconds = 10.0f; // 100 frames each second

/// Own the ImGui context and its SDL3 platform backend.
class ImGuiContextGuard
{
public:
	explicit ImGuiContextGuard(SDL_Window* window, float scale)
	{
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		auto& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
		io.IniFilename = "moa_editor.ini";
		ImGui::StyleColorsDark();
		auto& style = ImGui::GetStyle();
		style.ScaleAllSizes(scale);
		style.FontScaleDpi = scale;
		ImGui_ImplSDL3_InitForOther(window);
	}
	~ImGuiContextGuard()
	{
		ImGui_ImplSDL3_Shutdown();
		ImGui::DestroyContext();
	}
	ImGuiContextGuard(const ImGuiContextGuard&) = delete;
	ImGuiContextGuard& operator=(const ImGuiContextGuard&) = delete;
};

/// The state of the editor panels.
struct EditorState
{
	std::filesystem::path dataFile;
	bool showGameData = true;
	bool showPerformance = true;
	bool showMap = true;
	bool showLandView = true;
	bool showLighting = false;
	bool showObjects = true;
	bool showInspector = true;
	bool showHistory = true;
	bool showPlace = true;
	bool showQuests = true;
	bool showHandPowers = true;
	bool showScripts = false;
	bool showRegions = false;
	bool showCustomContent = false;
	std::string mapError;
	std::string status;      ///< The result of the last action, in the menu bar.
	bool followCopy = false; ///< Show the progress of the game data copy in the status line.
	bool showImGuiDemo = false;
	bool showBgfxStats = false;
	/// The check of the start map before a write.
	moa::editor::ExportCheckDialog exportCheck;
	/// The dialog that asks for the name of a map override.
	bool askOverrideName = false;
	std::string overrideName = "edited";
	/// The dialog of a mod zip: what goes into `mod.json`, the folder of the zip, and the packs to put in.
	bool askModZip = false;
	std::string modId = "my-map";
	std::string modName = "My map";
	std::string modVersion = "1.0.0";
	std::string modAuthor;
	std::string modDescription;
	std::string modFolder = std::string(moa::k_ModExportFolder);
	bool modIncludeMap = true;
	bool modIncludeCustom = true; ///< Put the custom items of the editor into the zip as a pack.
	std::vector<moa::resources::ModZipPack> modPacks;
	std::vector<bool> modPackChosen;
};

using moa::ecs::systems::CommandSystemInterface;

using CheckAction = moa::editor::ExportCheckDialog::Action;

void SaveMap(EditorState& state, moa::ecs::Registry& registry, CommandSystemInterface& commands, bool checked = false)
{
	if (!checked && !state.exportCheck.Ask(CheckAction::SaveStartMap, moa::Locator::resources::value(), registry, state.status))
	{
		return;
	}
	auto saved = moa::editor::SaveStartMap(moa::Locator::resources::value(), registry, moa::editor::k_DefaultMapFolder);
	if (saved)
	{
		commands.MarkSaved();
		state.status = "Saved " + saved->generic_string();
		spdlog::info("the start map is saved to {}", saved->string());
	}
	else
	{
		state.status = "Not saved: " + saved.GetError().message;
		spdlog::error("the start map is not saved: {}", saved.GetError().message);
	}
}

void ExportGameDataCopy(EditorState& state, moa::ecs::Registry& registry, bool checked = false)
{
	if (!checked &&
	    !state.exportCheck.Ask(CheckAction::ExportGameData, moa::Locator::resources::value(), registry, state.status))
	{
		return;
	}
	auto started = moa::editor::StartGameDataCopy(moa::Locator::resources::value(), registry,
	                                              moa::Locator::gameDataExport::value(), state.dataFile);
	state.followCopy = started.HasValue();
	state.status = started ? "Writing the game data copy" : "No game data copy: " + started.GetError().message;
	if (!started)
	{
		spdlog::error("the game data copy does not start: {}", started.GetError().message);
	}
}

void ExportMapOverride(EditorState& state, moa::ecs::Registry& registry, bool checked = false)
{
	if (!checked &&
	    !state.exportCheck.Ask(CheckAction::ExportMapOverride, moa::Locator::resources::value(), registry, state.status))
	{
		return;
	}
	const auto folder = moa::editor::DefaultMapsFolder();
	if (!folder)
	{
		state.status = "No map override: the folder of the user is not known";
		spdlog::error("the map override does not start: the folder of the user is not known");
		return;
	}
	auto started =
	    moa::editor::StartMapOverrideExport(moa::Locator::resources::value(), registry, moa::Locator::gameDataExport::value(),
	                                        state.dataFile, *folder, state.overrideName);
	state.followCopy = started.HasValue();
	state.status = started ? "Writing the map override" : "No map override: " + started.GetError().message;
	if (!started)
	{
		spdlog::error("the map override does not start: {}", started.GetError().message);
	}
}

/// Ask for the name of the map override. The mod loader loads the override with this name (`maps.active`).
void DrawOverrideNameDialog(EditorState& state, moa::ecs::Registry& registry)
{
	constexpr auto k_Title = "Export as map override";
	if (state.askOverrideName)
	{
		ImGui::OpenPopup(k_Title);
		state.askOverrideName = false;
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	if (!ImGui::BeginPopupModal(k_Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		return;
	}
	const auto folder = moa::editor::DefaultMapsFolder();
	ImGui::TextUnformatted("The mod loader loads the override in place of the map data of the game.");
	ImGui::Text("Folder: %s", folder ? folder->generic_string().c_str() : "(not known)");
	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
	}
	std::array<char, 65> name {};
	state.overrideName.copy(name.data(), name.size() - 1);
	const bool enter = ImGui::InputText("Name", name.data(), name.size(),
	                                    ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
	state.overrideName = name.data();
	const bool valid = moa::mapoverride::IsValidMapName(state.overrideName);
	if (!valid)
	{
		ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "Use letters, digits, '-', '_' and '.'.");
	}
	ImGui::BeginDisabled(!valid);
	const bool exportNow = ImGui::Button("Export") || (enter && valid);
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || exportNow)
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
	if (exportNow)
	{
		ExportMapOverride(state, registry);
	}
}

void ExportModZip(EditorState& state, moa::ecs::Registry& registry, bool checked = false)
{
	if (!checked && !state.exportCheck.Ask(CheckAction::ExportModZip, moa::Locator::resources::value(), registry, state.status))
	{
		return;
	}
	moa::resources::ModZipRequest request {
	    .outputFolder = std::filesystem::path(std::u8string(state.modFolder.begin(), state.modFolder.end())),
	    .info = moa::modzip::ModInfo {.id = state.modId,
	                                  .name = state.modName,
	                                  .version = state.modVersion,
	                                  .author = state.modAuthor,
	                                  .description = state.modDescription},
	    .includeMap = state.modIncludeMap,
	};
	for (size_t index = 0; index < state.modPacks.size(); ++index)
	{
		if (state.modPackChosen.at(index))
		{
			request.packs.push_back(state.modPacks[index]);
		}
	}
#if defined(MOA_CUSTOM_CONTENT)
	if (state.modIncludeCustom && !moa::ecs::commands::CustomItems(registry).empty())
	{
		auto source = moa::editor::MakeCustomPackSource(registry, moa::Locator::resources::value(), state.modId, state.modName,
		                                                state.modVersion);
		if (!source)
		{
			state.status = "No mod zip: " + source.GetError().message;
			spdlog::error("the mod zip does not start: {}", source.GetError().message);
			return;
		}
		request.customPack = std::move(*source);
	}
#endif
	auto started =
	    moa::editor::StartMapOverrideExport(moa::Locator::resources::value(), registry, moa::Locator::gameDataExport::value(),
	                                        state.dataFile, std::filesystem::path(), state.modId, std::move(request));
	state.followCopy = started.HasValue();
	state.status = started ? "Writing the mod zip" : "No mod zip: " + started.GetError().message;
	if (!started)
	{
		spdlog::error("the mod zip does not start: {}", started.GetError().message);
	}
}

/// One line of text in the dialog of the mod zip.
void InputLine(const char* label, std::string& value, size_t limit)
{
	std::vector<char> buffer(limit + 1, '\0');
	value.copy(buffer.data(), limit);
	if (ImGui::InputText(label, buffer.data(), buffer.size()))
	{
		value = buffer.data();
	}
}

/// Ask for the data of `mod.json` and the packs, then write the map override and the packs into a mod zip. The player
/// puts the zip into the folder `mods` of the game.
void DrawModZipDialog(EditorState& state, moa::ecs::Registry& registry)
{
	constexpr auto k_Title = "Export as mod zip";
	if (state.askModZip)
	{
		ImGui::OpenPopup(k_Title);
		state.askModZip = false;
		// The list of the packs is read one time, when the dialog opens.
		const auto packs = moa::editor::DefaultPacksFolder();
		state.modPacks = packs ? moa::editor::ListPackFolders(*packs) : std::vector<moa::resources::ModZipPack> {};
		state.modPackChosen.assign(state.modPacks.size(), false);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	if (!ImGui::BeginPopupModal(k_Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		return;
	}
	ImGui::TextUnformatted("A mod zip holds the map override and the packs. The mod loader loads each zip in the");
	ImGui::TextUnformatted("folder 'mods' of the game. Put the zip in that folder.");
	auto* targets = registry.Context().find<moa::ecs::components::ScriptTargets>();
	InputLine("Id", state.modId, moa::modzip::k_MaxModIdLength);
	moa::editor::KeepTarget(targets, "modzip.id");
	InputLine("Name", state.modName, 64);
	moa::editor::KeepTarget(targets, "modzip.name");
	InputLine("Version", state.modVersion, 32);
	moa::editor::KeepTarget(targets, "modzip.version");
	InputLine("Author", state.modAuthor, 64);
	moa::editor::KeepTarget(targets, "modzip.author");
	InputLine("Description", state.modDescription, 500);
	moa::editor::KeepTarget(targets, "modzip.description");
	InputLine("Folder", state.modFolder, 260);
	moa::editor::KeepTarget(targets, "modzip.folder");
	ImGui::Checkbox("Map override (the edits of this map)", &state.modIncludeMap);
	moa::editor::KeepTarget(targets, "modzip.map");
#if defined(MOA_CUSTOM_CONTENT)
	const auto customCount = moa::ecs::commands::CustomItems(registry).size();
	ImGui::BeginDisabled(customCount == 0);
	ImGui::Checkbox(
	    std::format("Custom content ({} items, the pack '{}')", customCount, moa::resources::k_CustomPackFolder).c_str(),
	    &state.modIncludeCustom);
	ImGui::EndDisabled();
	moa::editor::KeepTarget(targets, "modzip.custom");
	const bool anyCustom = state.modIncludeCustom && customCount > 0;
#else
	const bool anyCustom = false;
#endif
	ImGui::SeparatorText("Packs");
	if (state.modPacks.empty())
	{
		ImGui::TextDisabled("No pack folders in the development folder of the packs.");
	}
	for (size_t index = 0; index < state.modPacks.size(); ++index)
	{
		bool chosen = state.modPackChosen[index];
		if (ImGui::Checkbox(state.modPacks[index].name.c_str(), &chosen))
		{
			state.modPackChosen[index] = chosen;
		}
		moa::editor::KeepTarget(targets, "modzip.pack:" + state.modPacks[index].name);
	}
	const bool anyPack = std::ranges::find(state.modPackChosen, true) != state.modPackChosen.end();
	std::string problem;
	if (!moa::modzip::IsValidModId(state.modId))
	{
		problem = "The id has 1 to 32 of a-z, 0-9, '-' and '_'.";
	}
	else if (state.modName.empty())
	{
		problem = "The mod needs a name.";
	}
	else if (!moa::modzip::IsValidModVersion(state.modVersion))
	{
		problem = "The version has 1 to 4 numbers with '.' between them, for example 1.2.0.";
	}
	else if (!state.modIncludeMap && !anyPack && !anyCustom)
	{
		problem = "Choose the map override, the custom content or a pack.";
	}
	else if (moa::PathIsInGameFolder(state.modFolder))
	{
		problem = "The folder is a game folder. Use install.py to put the zip into the game.";
	}
	if (!problem.empty())
	{
		ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "%s", problem.c_str());
	}
	else
	{
		ImGui::TextDisabled("The zip: %s/%s.zip", state.modFolder.c_str(), state.modId.c_str());
	}
	ImGui::BeginDisabled(!problem.empty());
	const bool exportNow = ImGui::Button("Export");
	moa::editor::KeepTarget(targets, "modzip.export");
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Cancel") || exportNow)
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
	if (exportNow)
	{
		ExportModZip(state, registry);
	}
}

void SaveDistrictsAs(EditorState& state, moa::ecs::Registry& registry)
{
	auto saved = moa::editor::SaveDistricts(moa::Locator::resources::value(), registry, moa::editor::k_DefaultMapFolder);
	if (saved)
	{
		state.status = "Saved " + saved->generic_string();
		spdlog::info("the districts are saved to {}", saved->string());
	}
	else
	{
		state.status = "Not saved: " + saved.GetError().message;
		spdlog::error("the districts are not saved: {}", saved.GetError().message);
	}
}

/// The keys of the edit actions. They do nothing while the user types text.
void HandleShortcuts(EditorState& state, moa::ecs::Registry& registry, CommandSystemInterface& commands)
{
	const auto& io = ImGui::GetIO();
	if (io.WantTextInput)
	{
		return;
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
	{
		commands.Undo();
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) ||
	    ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
	{
		commands.Redo();
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
	{
		state.status = moa::editor::CopySelection(registry, commands);
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S))
	{
		SaveMap(state, registry, commands);
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_E))
	{
		ExportGameDataCopy(state, registry);
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_M))
	{
		state.askOverrideName = true;
	}
	if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P))
	{
		state.askModZip = true;
	}
}

void DrawMenuBar(EditorState& state, bool& quit, moa::ecs::Registry& registry, CommandSystemInterface& commands)
{
	if (!ImGui::BeginMainMenuBar())
	{
		return;
	}
	// Keep the centre of the last menu item as a target for input scripts.
	const auto keepTarget = [&registry](std::string name) {
		auto* targets = registry.Context().find<moa::ecs::components::ScriptTargets>();
		if (targets != nullptr)
		{
			const auto low = ImGui::GetItemRectMin();
			const auto high = ImGui::GetItemRectMax();
			targets->points.insert_or_assign(std::move(name), glm::vec2((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f));
		}
	};
	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Save start map as...", "Ctrl+S"))
		{
			SaveMap(state, registry, commands);
		}
		if (ImGui::MenuItem("Save districts as..."))
		{
			SaveDistrictsAs(state, registry);
		}
		if (ImGui::MenuItem("Export to game data copy...", "Ctrl+Shift+E"))
		{
			ExportGameDataCopy(state, registry);
		}
		if (ImGui::MenuItem("Export as map override...", "Ctrl+Shift+M"))
		{
			state.askOverrideName = true;
		}
		if (ImGui::MenuItem("Export as mod zip...", "Ctrl+Shift+P"))
		{
			state.askModZip = true;
		}
		if (ImGui::MenuItem("Check start map..."))
		{
			static_cast<void>(
			    state.exportCheck.Ask(CheckAction::None, moa::Locator::resources::value(), registry, state.status));
		}
		ImGui::Separator();
		quit = ImGui::MenuItem("Quit", "Alt+F4");
		ImGui::EndMenu();
	}
	if (ImGui::BeginMenu("Edit"))
	{
		if (ImGui::MenuItem("Undo", "Ctrl+Z", false, commands.CanUndo()))
		{
			commands.Undo();
		}
		if (ImGui::MenuItem("Redo", "Ctrl+Y", false, commands.CanRedo()))
		{
			commands.Redo();
		}
		ImGui::Separator();
		const bool hasSelection = !moa::editor::SelectedObjects(registry).empty();
		if (ImGui::MenuItem("Copy", "Ctrl+D", false, hasSelection))
		{
			state.status = moa::editor::CopySelection(registry, commands);
		}
		if (ImGui::MenuItem("Delete", "Delete", false, hasSelection))
		{
			state.status = moa::editor::DeleteSelection(registry, commands);
		}
		if (ImGui::MenuItem("Select none", "Escape", false, hasSelection))
		{
			moa::editor::ClearSelection(registry);
		}
		ImGui::EndMenu();
	}
	const bool viewOpen = ImGui::BeginMenu("View");
	keepTarget("menu.view");
	if (viewOpen)
	{
		ImGui::MenuItem("Game data", nullptr, &state.showGameData);
		ImGui::MenuItem("Map", nullptr, &state.showMap);
		ImGui::MenuItem("3D view", nullptr, &state.showLandView);
		ImGui::MenuItem("Lighting", nullptr, &state.showLighting);
		ImGui::MenuItem("Objects", nullptr, &state.showObjects);
		ImGui::MenuItem("Inspector", nullptr, &state.showInspector);
		ImGui::MenuItem("History", nullptr, &state.showHistory);
		ImGui::MenuItem("Place", nullptr, &state.showPlace);
		ImGui::MenuItem("Quests", nullptr, &state.showQuests);
		ImGui::MenuItem("Hand powers", nullptr, &state.showHandPowers);
		ImGui::MenuItem("Custom content", nullptr, &state.showCustomContent);
		keepTarget("menu.view.custom");
		ImGui::MenuItem("Scripts", nullptr, &state.showScripts);
		keepTarget("menu.view.scripts");
		ImGui::MenuItem("Regions", nullptr, &state.showRegions);
		keepTarget("menu.view.regions");
		ImGui::MenuItem("Performance", nullptr, &state.showPerformance);
		ImGui::Separator();
		if (ImGui::MenuItem("bgfx statistics", nullptr, &state.showBgfxStats))
		{
			bgfx::setDebug(state.showBgfxStats ? BGFX_DEBUG_STATS : BGFX_DEBUG_NONE);
		}
		ImGui::MenuItem("ImGui demo", nullptr, &state.showImGuiDemo);
		ImGui::EndMenu();
	}
	if (state.followCopy)
	{
		const auto copy = moa::Locator::gameDataExport::value().GetStatus();
		state.status = moa::editor::DescribeGameDataCopy(copy);
		state.followCopy = copy.state == moa::resources::GameDataExportState::Running;
	}
	if (!state.status.empty())
	{
		ImGui::Separator();
		ImGui::TextUnformatted(state.status.c_str());
	}
	ImGui::EndMainMenuBar();
}

void DrawGameData(EditorState& state)
{
	if (!state.showGameData)
	{
		return;
	}
	ImGui::SetNextWindowPos({20.0f, 40.0f}, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({520.0f, 360.0f}, ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Game data", &state.showGameData))
	{
		ImGui::TextUnformatted(state.dataFile.string().c_str());
		auto& gameDataCache = moa::Locator::resources::value().GetGameData();
		const auto gameData = gameDataCache[moa::resources::ids::k_GameData.value()];
		if (!gameData)
		{
#if defined(__EMSCRIPTEN__)
			ImGui::TextUnformatted("No game data; open a file.");
			if (ImGui::Button("Open data.unity3d"))
			{
				moa::unityfs::WebFileSource::RequestPick(".unity3d");
			}
#else
			ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "The game data does not open (see the log).");
#endif
		}
		else
		{
			const auto& bundle = *gameData->bundle;
			const auto& header = bundle.GetHeader();
			ImGui::Text("%s format %u, Unity %s, %zu blocks", header.signature.c_str(), header.format,
			            header.engineVersion.c_str(), bundle.GetBlocks().size());
			constexpr auto k_Flags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable;
			if (ImGui::BeginTable("nodes", 3, k_Flags))
			{
				ImGui::TableSetupColumn("File");
				ImGui::TableSetupColumn("Size (MB)");
				ImGui::TableSetupColumn("Kind");
				ImGui::TableHeadersRow();
				for (const auto& node : bundle.GetNodes())
				{
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(node.path.c_str());
					ImGui::TableNextColumn();
					ImGui::Text("%.1f", static_cast<double>(node.size) / 1.0e6);
					ImGui::TableNextColumn();
					ImGui::TextUnformatted(node.IsSerializedFile() ? "serialized file" : "stream data");
				}
				ImGui::EndTable();
			}
		}
	}
	ImGui::End();
}

/// Return the flag that opens the panel with this name in the input script, or null.
[[nodiscard]] bool* PanelFlag(EditorState& state, std::string_view name)
{
	const std::array<std::pair<std::string_view, bool*>, 13> panels {{
	    {"custom-content", &state.showCustomContent},
	    {"scripts", &state.showScripts},
	    {"regions", &state.showRegions},
	    {"place", &state.showPlace},
	    {"map", &state.showMap},
	    {"objects", &state.showObjects},
	    {"inspector", &state.showInspector},
	    {"quests", &state.showQuests},
	    {"hand-powers", &state.showHandPowers},
	    {"history", &state.showHistory},
	    {"lighting", &state.showLighting},
	    {"game-data", &state.showGameData},
	    {"performance", &state.showPerformance},
	}};
	const auto it = std::ranges::find(panels, name, &std::pair<std::string_view, bool*>::first);
	return it != panels.end() ? it->second : nullptr;
}

void DrawPerformance(EditorState& state, const moa::ecs::Registry& registry)
{
	if (!state.showPerformance)
	{
		return;
	}
	ImGui::SetNextWindowPos({560.0f, 40.0f}, ImGuiCond_FirstUseEver);
	if (ImGui::Begin("Performance", &state.showPerformance))
	{
		const auto& io = ImGui::GetIO();
		const auto milliseconds = 1000.0f / io.Framerate;
		const auto colour =
		    milliseconds <= k_TargetFrameMilliseconds ? ImVec4 {0.4f, 1.0f, 0.4f, 1.0f} : ImVec4 {1.0f, 0.6f, 0.2f, 1.0f};
		ImGui::TextColored(colour, "%.1f FPS (%.2f ms); target 100 FPS", static_cast<double>(io.Framerate),
		                   static_cast<double>(milliseconds));
		ImGui::Text("Renderer: %s", bgfx::getRendererName(bgfx::getRendererType()));
		ImGui::Text("Map objects: %zu", moa::editor::CountMapObjects(registry));
		if (const auto* timings = registry.Context().find<moa::ecs::components::FrameTimings>();
		    timings != nullptr && ImGui::TreeNode("CPU time of the last frame"))
		{
			for (const auto& stage : timings->stages)
			{
				ImGui::Text("%-24.*s %6.2f ms", static_cast<int>(stage.name.size()), stage.name.data(), stage.milliseconds);
			}
			ImGui::TreePop();
		}
		if (!state.mapError.empty())
		{
			ImGui::TextColored({1.0f, 0.4f, 0.4f, 1.0f}, "The start map did not load: %s", state.mapError.c_str());
		}
	}
	ImGui::End();
}
#if defined(__EMSCRIPTEN__)
/// The browser cannot read a path on the disk. Until the user picks data.unity3d, show a modal prompt. A modal window
/// stays in front of the panels and gets the clicks first.
void DrawOpenPrompt()
{
	constexpr auto k_Title = "Open the game data";
	const bool loaded = moa::Locator::resources::value().GetGameData().contains(moa::resources::ids::k_GameData.value());
	if (!loaded && !ImGui::IsPopupOpen(k_Title))
	{
		ImGui::OpenPopup(k_Title);
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
	if (ImGui::BeginPopupModal(k_Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
	{
		if (loaded)
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::TextUnformatted("No game data; open a file.");
		ImGui::TextUnformatted("Pick moa_Data/data.unity3d from your Masters of Albion folder.");
		ImGui::TextUnformatted("The file stays on your computer; the editor reads only the parts that it needs.");
		if (ImGui::Button("Open data.unity3d"))
		{
			moa::unityfs::WebFileSource::RequestPick(".unity3d");
		}
		ImGui::EndPopup();
	}
}

/// Load the start map from the file that the user picked, through the game data loader.
void LoadPickedGameData(EditorState& state, moa::ecs::Registry& registry)
{
	const auto name = moa::unityfs::WebFileSource::PickedName();
	state.dataFile = name;
	moa::Locator::commandSystem::value().Clear();
	if (auto loaded = moa::editor::LoadPickedStartMap(moa::Locator::resources::value(), registry); loaded)
	{
		state.mapError.clear();
		spdlog::info("the start map from {} has {} objects, {} districts and {} paths", name, loaded->objects,
		             loaded->districts, loaded->paths);
	}
	else
	{
		state.mapError = loaded.GetError().message;
		spdlog::error("the start map did not load from {}: {}", name, state.mapError);
	}
}
#endif

} // namespace

int main(int argc, char* argv[])
{
	cxxopts::Options options("moa_editor", "A map editor for Masters of Albion");
	options.add_options()                                                                                     //
	    ("g,game-folder", "The folder that holds moa.exe", cxxopts::value<std::string>())                     //
	    ("input-script", "Replay mouse and key input from a file, for checks", cxxopts::value<std::string>()) //
	    ("no-vsync", "Do not wait for the screen, to measure the time of a frame")                            //
	    ("r,renderer", "vulkan, d3d12, d3d11, gles or auto",
	     cxxopts::value<std::string>()->default_value(
	         std::string(moa::graphics::RendererKindName(moa::graphics::k_DefaultRendererKind)))) //
	    ("h,help", "Show this help");

	cxxopts::ParseResult args;
	try
	{
		args = options.parse(argc, argv);
	}
	catch (const cxxopts::exceptions::exception& error)
	{
		spdlog::error("{}", error.what());
		return EXIT_FAILURE;
	}
	if (args.count("help") != 0)
	{
		spdlog::info("{}", options.help());
		return EXIT_SUCCESS;
	}

#if !defined(__EMSCRIPTEN__)
	if (args.count("game-folder") == 0)
	{
		spdlog::error("give the folder of the game with --game-folder <folder>");
		spdlog::info("{}", options.help());
		return EXIT_FAILURE;
	}
#endif

	EditorState state;
	if (args.count("game-folder") != 0)
	{
		state.dataFile = std::filesystem::path(args["game-folder"].as<std::string>()) / "moa_Data" / "data.unity3d";
	}

	auto window = moa::Window::Create("Masters of Albion Reforged: map editor", k_DefaultWindowSize);
	if (!window)
	{
		return EXIT_FAILURE;
	}
	// The declaration order sets the destruction order: the ImGui renderer, then ImGui, then bgfx.
	const auto rendererKind = moa::graphics::ParseRendererKind(args["renderer"].as<std::string>());
	if (!rendererKind)
	{
		spdlog::warn("the renderer '{}' is not known; bgfx picks one", args["renderer"].as<std::string>());
	}
	auto renderer = moa::graphics::Renderer::Create(*window, rendererKind.value_or(moa::graphics::RendererKind::Auto),
	                                                args.count("no-vsync") == 0);
	if (!renderer)
	{
		return EXIT_FAILURE;
	}
	const ImGuiContextGuard imguiContext(window->GetHandle(), SDL_GetWindowDisplayScale(window->GetHandle()));
	auto imguiRenderer = moa::graphics::ImGuiRenderer::Create(k_ImGuiView);
	if (!imguiRenderer)
	{
		return EXIT_FAILURE;
	}

	// The services stop before the renderer, because the declaration order sets the destruction order.
	moa::InitializeLocator();
	const struct LocatorGuard
	{
		~LocatorGuard() { moa::ShutdownLocator(); }
	} locatorGuard;
	auto& registry = moa::Locator::entitiesRegistry::value();
#if defined(__EMSCRIPTEN__)
	// The browser cannot read a path on the disk. The user opens the game data with the prompt.
	state.dataFile.clear();
#else
	auto& commands = moa::Locator::commandSystem::value();
	commands.Clear();
	if (auto loaded = moa::editor::LoadStartMap(moa::Locator::resources::value(), state.dataFile, registry); loaded)
	{
		spdlog::info("the start map has {} objects, {} districts, {} paths and {} quests; {} hand powers; {} flow scripts; "
		             "{} regions; the land {}",
		             loaded->objects, loaded->districts, loaded->paths, loaded->quests, loaded->handPowers, loaded->scripts,
		             loaded->regions, loaded->land ? "loaded" : "did not load");
	}
	else
	{
		state.mapError = loaded.GetError().message;
		spdlog::error("the start map did not load: {}", state.mapError);
	}
#endif
	moa::editor::MapPanel mapPanel;
	moa::editor::PlacePanel placePanel;
	moa::editor::QuestPanel questPanel;
	moa::editor::HandPowerPanel handPowerPanel;
	moa::editor::ScriptPanel scriptPanel;
	moa::editor::RegionPanel regionPanel;
	moa::editor::CustomContentPanel customContentPanel(k_PreviewView);
	// The 3D view is destroyed before the services and bgfx, because it is declared after them.
	auto landView = moa::editor::LandView::Create(k_LandView);
	if (!landView)
	{
		spdlog::warn("the 3D view is not available on this GPU (see the log)");
	}

	std::optional<moa::editor::InputScript> inputScript;
	if (args.count("input-script") != 0)
	{
		auto script = moa::editor::InputScript::Load(args["input-script"].as<std::string>());
		if (!script)
		{
			spdlog::error("{}", script.GetError().message);
			return EXIT_FAILURE;
		}
		inputScript = std::move(*script);
		spdlog::info("input script: the editor replays {}", args["input-script"].as<std::string>());
	}

	bool quit = false;
	const auto listener = [&inputScript](const SDL_Event& event) {
		// While a script gives the input, the real mouse does nothing.
		const bool mouse = event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
		                   event.type == SDL_EVENT_MOUSE_BUTTON_UP || event.type == SDL_EVENT_MOUSE_WHEEL;
		if (!(inputScript && mouse))
		{
			ImGui_ImplSDL3_ProcessEvent(&event);
		}
	};
	// The times from the end of a frame to the start of the panels of the next frame: the events, the start of the
	// frame of bgfx, the frame of the ImGui backend, and the input script.
	using Clock = std::chrono::steady_clock;
	auto frameEnd = Clock::now();
	while (!quit && window->PollEvents(listener))
	{
		const auto eventsEnd = Clock::now();
#if defined(__EMSCRIPTEN__)
		// Load a file that the user picked, between two frames. The reads wait for the browser.
		if (moa::unityfs::WebFileSource::PollPick())
		{
			LoadPickedGameData(state, registry);
		}
#endif
		renderer->Resize(window->GetPixelSize());
		renderer->BeginFrame();
		const auto beginEnd = Clock::now();

		ImGui_ImplSDL3_NewFrame();
		const auto backendEnd = Clock::now();
		if (inputScript && !inputScript->Feed())
		{
			quit = true;
		}
		if (inputScript)
		{
			for (const auto& request : inputScript->TakePanelRequests())
			{
				if (auto* flag = PanelFlag(state, request.name); flag != nullptr)
				{
					*flag = request.open;
				}
				else
				{
					spdlog::warn("input script: the panel '{}' is not known", request.name);
				}
			}
		}
		// The input script read the times of the last frame; the stages of this frame start from zero.
		if (!registry.Context().contains<moa::ecs::components::FrameTimings>())
		{
			registry.Context().emplace<moa::ecs::components::FrameTimings>();
		}
		auto& timings = registry.Context().get<moa::ecs::components::FrameTimings>();
		timings.Clear();
		const auto milliseconds = [](Clock::duration time) { return std::chrono::duration<double, std::milli>(time).count(); };
		timings.Add("events", milliseconds(eventsEnd - frameEnd));
		timings.Add("frame start", milliseconds(beginEnd - eventsEnd));
		timings.Add("imgui backend", milliseconds(backendEnd - beginEnd));
		timings.Add("input script", milliseconds(Clock::now() - backendEnd));
		std::optional<moa::editor::CpuScope> panelsScope(std::in_place, registry, "panels");
		ImGui::NewFrame();
		ImGui::DockSpaceOverViewport(0, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
		HandleShortcuts(state, registry, moa::Locator::commandSystem::value());
		DrawMenuBar(state, quit, registry, moa::Locator::commandSystem::value());
		switch (state.exportCheck.Draw(registry))
		{
		case CheckAction::SaveStartMap:
			SaveMap(state, registry, moa::Locator::commandSystem::value(), true);
			break;
		case CheckAction::ExportGameData:
			ExportGameDataCopy(state, registry, true);
			break;
		case CheckAction::ExportMapOverride:
			ExportMapOverride(state, registry, true);
			break;
		case CheckAction::ExportModZip:
			ExportModZip(state, registry, true);
			break;
		case CheckAction::None:
			break;
		}
		DrawOverrideNameDialog(state, registry);
		DrawModZipDialog(state, registry);
		DrawGameData(state);
#if defined(__EMSCRIPTEN__)
		DrawOpenPrompt();
#endif
		DrawPerformance(state, registry);
		{
			const moa::editor::CpuScope scope(registry, "map panel");
			mapPanel.Draw(registry, moa::Locator::commandSystem::value(), state.showMap);
		}
		if (landView)
		{
			const moa::editor::CpuScope scope(registry, "3d view");
			landView->Draw(registry, moa::Locator::resources::value(), state.showLandView);
		}
		moa::editor::DrawLightingPanel(registry, state.showLighting);
		moa::editor::DrawObjectsPanel(registry, state.showObjects);
		moa::editor::DrawInspectorPanel(registry, moa::Locator::commandSystem::value(), state.status, state.showInspector);
		moa::editor::DrawHistoryPanel(moa::Locator::commandSystem::value(), state.showHistory);
		{
			const moa::editor::CpuScope scope(registry, "place panel");
			placePanel.Draw(registry, moa::Locator::resources::value(), state.showPlace);
		}
		questPanel.Draw(registry, moa::Locator::commandSystem::value(), state.status, state.showQuests);
		handPowerPanel.Draw(registry, moa::Locator::commandSystem::value(), state.status, state.showHandPowers);
		{
			const moa::editor::CpuScope scope(registry, "custom content panel");
			customContentPanel.Draw(registry, moa::Locator::resources::value(), moa::Locator::commandSystem::value(),
			                        state.status, state.showCustomContent);
		}
		{
			const moa::editor::CpuScope scope(registry, "region panel");
			regionPanel.Draw(registry, moa::Locator::resources::value(), moa::Locator::commandSystem::value(), state.status,
			                 state.showRegions, state.showScripts);
		}
		{
			const moa::editor::CpuScope scope(registry, "script panel");
			scriptPanel.Draw(registry, moa::Locator::resources::value(), moa::Locator::commandSystem::value(), state.status,
			                 state.showScripts);
		}
		if (state.showImGuiDemo)
		{
			ImGui::ShowDemoWindow(&state.showImGuiDemo);
		}
		{
			const moa::editor::CpuScope scope(registry, "imgui");
			ImGui::Render();
			imguiRenderer->Render(ImGui::GetDrawData());
		}
		panelsScope.reset();

		// The frame waits for the render thread of bgfx to finish the last frame (on the desktop), or renders it.
		const moa::editor::CpuScope scope(registry, "bgfx frame");
		renderer->EndFrame();
		frameEnd = Clock::now();
	}

	return EXIT_SUCCESS;
}
