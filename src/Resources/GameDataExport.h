/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own services"
#endif

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "GameDataExportInterface.h"

namespace moa::resources
{

class GameDataExport final: public GameDataExportInterface
{
public:
	GameDataExport() = default;
	GameDataExport(const GameDataExport&) = delete;
	GameDataExport& operator=(const GameDataExport&) = delete;

	/// Wait for a copy that is being written. The writer cannot stop in the middle, and a half copy is of no use.
	~GameDataExport() override;

	[[nodiscard]] Result<void> Start(GameDataExportRequest request) override;
	[[nodiscard]] Result<void> StartMapOverride(MapOverrideRequest request) override;
	[[nodiscard]] GameDataExportStatus GetStatus() const override;

private:
	/// Mark the service busy for a new job, after the thread of the last job returned. Call it with the lock held.
	void Begin(std::filesystem::path output, std::string message);
	void Run(GameDataExportRequest request);
	void RunMapOverride(MapOverrideRequest request);
	void Finish(GameDataExportState state, std::string message);

	mutable std::mutex _mutex;
	GameDataExportStatus _status;
	std::atomic<double> _progress {0.0};
	std::chrono::steady_clock::time_point _started;
	std::thread _thread;
};

} // namespace moa::resources
