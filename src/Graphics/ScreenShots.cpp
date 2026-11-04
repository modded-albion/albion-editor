/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ScreenShots.h"

#include <cstdlib>

#include <algorithm>
#include <fstream>

#include <spdlog/spdlog.h>

namespace moa::graphics
{

std::vector<uint8_t> MakeTga(uint32_t width, uint32_t height, uint32_t pitch, std::span<const uint8_t> pixels, bool yFlip)
{
	constexpr size_t k_HeaderSize = 18;
	constexpr uint8_t k_TrueColour = 2;
	constexpr uint8_t k_BitsPerPixel = 32;
	constexpr uint8_t k_AlphaBits = 8;
	constexpr uint8_t k_TopFirst = 0x20;
	const size_t row = static_cast<size_t>(width) * 4;
	if (width == 0 || height == 0 || pitch < row || pixels.size() < static_cast<size_t>(pitch) * (height - 1) + row)
	{
		return {};
	}
	std::vector<uint8_t> tga(k_HeaderSize + row * height, 0);
	tga[2] = k_TrueColour;
	tga[12] = static_cast<uint8_t>(width & 0xff);
	tga[13] = static_cast<uint8_t>(width >> 8);
	tga[14] = static_cast<uint8_t>(height & 0xff);
	tga[15] = static_cast<uint8_t>(height >> 8);
	tga[16] = k_BitsPerPixel;
	// A TGA keeps the bottom row first, unless the descriptor says that the top row is first.
	tga[17] = static_cast<uint8_t>(k_AlphaBits | (yFlip ? 0 : k_TopFirst));
	for (uint32_t y = 0; y < height; ++y)
	{
		const auto source = pixels.subspan(static_cast<size_t>(y) * pitch, row);
		std::ranges::copy(source, tga.begin() + static_cast<std::ptrdiff_t>(k_HeaderSize + y * row));
	}
	return tga;
}

void ScreenShotCallback::fatal(const char* filePath, uint16_t line, bgfx::Fatal::Enum code, const char* text)
{
	spdlog::critical("bgfx: {} ({}:{})", text, filePath, line);
	if (code != bgfx::Fatal::DebugCheck)
	{
		std::abort();
	}
}

void ScreenShotCallback::traceVargs(const char* filePath, uint16_t line, const char* format, va_list argList)
{
	static_cast<void>(filePath);
	static_cast<void>(line);
	static_cast<void>(format);
	static_cast<void>(argList);
}

void ScreenShotCallback::profilerBegin(const char* name, uint32_t abgr, const char* filePath, uint16_t line)
{
	static_cast<void>(name);
	static_cast<void>(abgr);
	static_cast<void>(filePath);
	static_cast<void>(line);
}

void ScreenShotCallback::profilerBeginLiteral(const char* name, uint32_t abgr, const char* filePath, uint16_t line)
{
	profilerBegin(name, abgr, filePath, line);
}

void ScreenShotCallback::profilerEnd() {}

uint32_t ScreenShotCallback::cacheReadSize(uint64_t id)
{
	static_cast<void>(id);
	return 0;
}

bool ScreenShotCallback::cacheRead(uint64_t id, void* data, uint32_t size)
{
	static_cast<void>(id);
	static_cast<void>(data);
	static_cast<void>(size);
	return false;
}

void ScreenShotCallback::cacheWrite(uint64_t id, const void* data, uint32_t size)
{
	static_cast<void>(id);
	static_cast<void>(data);
	static_cast<void>(size);
}

void ScreenShotCallback::screenShot(const char* filePath, uint32_t width, uint32_t height, uint32_t pitch, const void* data,
                                    uint32_t size, bool yflip)
{
	// bgfx gives the pixels as BGRA, 8 bits for each channel.
	const auto tga =
	    MakeTga(width, height, pitch, std::span(static_cast<const uint8_t*>(data), static_cast<size_t>(size)), yflip);
	std::ofstream file(filePath, std::ios::binary);
	file.write(reinterpret_cast<const char*>(tga.data()), static_cast<std::streamsize>(tga.size()));
	if (tga.empty() || !file)
	{
		spdlog::warn("the screen shot {} is not written", filePath);
		return;
	}
	spdlog::info("the screen shot {} is written ({} x {})", filePath, width, height);
}

void ScreenShotCallback::captureBegin(uint32_t width, uint32_t height, uint32_t pitch, bgfx::TextureFormat::Enum format,
                                      bool yflip)
{
	static_cast<void>(width);
	static_cast<void>(height);
	static_cast<void>(pitch);
	static_cast<void>(format);
	static_cast<void>(yflip);
}

void ScreenShotCallback::captureEnd() {}

void ScreenShotCallback::captureFrame(const void* data, uint32_t size)
{
	static_cast<void>(data);
	static_cast<void>(size);
}

} // namespace moa::graphics
