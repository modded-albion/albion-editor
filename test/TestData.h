/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdlib>

#include <filesystem>
#include <memory>

// The repository holds no game data. Some tests read files from the game or files that a tool extracted from the
// game. Each of these tests reads the folder from an environment variable, and skips when the file is not there.
//
// - MOA_TEST_GAME_FOLDER: the folder that holds moa.exe.
// - MOA_TEST_EXTRACTED: the folder of the extracted TextAssets (for example seedmoa.bytes).
// - MOA_TEST_CUSTOM_OBJECTS: the folder of the extracted tables of the custom objects.

namespace moa::test
{

/// Return the folder that the environment variable names. If the variable is not set, return a path that is not
/// there, so that the tests that need the folder skip.
[[nodiscard]] inline std::filesystem::path FolderFromEnvironment(const char* name)
{
#ifdef _WIN32
	char* value = nullptr;
	size_t length = 0;
	if (_dupenv_s(&value, &length, name) != 0 || value == nullptr)
	{
		return std::filesystem::path("moa-test-folder-not-set") / name;
	}
	const std::unique_ptr<char, decltype(&std::free)> owner(value, &std::free);
	return std::filesystem::path(owner.get());
#else
	const char* value = std::getenv(name);
	if (value == nullptr)
	{
		return std::filesystem::path("moa-test-folder-not-set") / name;
	}
	return std::filesystem::path(value);
#endif
}

/// The folder that holds moa.exe.
[[nodiscard]] inline std::filesystem::path GameFolder()
{
	return FolderFromEnvironment("MOA_TEST_GAME_FOLDER");
}

/// The folder of the extracted TextAssets.
[[nodiscard]] inline std::filesystem::path ExtractedFolder()
{
	return FolderFromEnvironment("MOA_TEST_EXTRACTED");
}

/// The folder of the extracted tables of the custom objects.
[[nodiscard]] inline std::filesystem::path CustomObjectsFolder()
{
	return FolderFromEnvironment("MOA_TEST_CUSTOM_OBJECTS");
}

} // namespace moa::test
