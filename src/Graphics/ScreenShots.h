/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <span>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>

namespace moa::graphics
{

/// Make a TGA image (32 bits, not compressed) of BGRA pixels. `pitch` is the number of bytes of one row. With `yFlip`,
/// the first row of the pixels is the bottom row of the image.
[[nodiscard]] std::vector<uint8_t> MakeTga(uint32_t width, uint32_t height, uint32_t pitch, std::span<const uint8_t> pixels,
                                           bool yFlip);

/// The callbacks of bgfx. A screen shot that bgfx makes goes to a TGA file at the path of the request. The other
/// callbacks do what bgfx does with no callback.
class ScreenShotCallback final: public bgfx::CallbackI
{
public:
	void fatal(const char* filePath, uint16_t line, bgfx::Fatal::Enum code, const char* text) override;
	void traceVargs(const char* filePath, uint16_t line, const char* format, va_list argList) override;
	void profilerBegin(const char* name, uint32_t abgr, const char* filePath, uint16_t line) override;
	void profilerBeginLiteral(const char* name, uint32_t abgr, const char* filePath, uint16_t line) override;
	void profilerEnd() override;
	uint32_t cacheReadSize(uint64_t id) override;
	bool cacheRead(uint64_t id, void* data, uint32_t size) override;
	void cacheWrite(uint64_t id, const void* data, uint32_t size) override;
	void screenShot(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch, const void* data, uint32_t size,
	                bool yflip) override;
	void captureBegin(uint32_t width, uint32_t height, uint32_t pitch, bgfx::TextureFormat::Enum format, bool yflip) override;
	void captureEnd() override;
	void captureFrame(const void* data, uint32_t size) override;
};

} // namespace moa::graphics
