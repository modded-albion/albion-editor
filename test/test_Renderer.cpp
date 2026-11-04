/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstdint>

#include <vector>

#include <gtest/gtest.h>

#include "Graphics/Renderer.h"
#include "Graphics/ScreenShots.h"

using moa::graphics::ParseRendererKind;
using moa::graphics::RendererKind;
using moa::graphics::RendererKindName;

TEST(Renderer, ParsesEachRendererName)
{
	EXPECT_EQ(ParseRendererKind("vulkan"), RendererKind::Vulkan);
	EXPECT_EQ(ParseRendererKind("d3d11"), RendererKind::Direct3D11);
	EXPECT_EQ(ParseRendererKind("d3d12"), RendererKind::Direct3D12);
	EXPECT_EQ(ParseRendererKind("gles"), RendererKind::OpenGLES);
	EXPECT_EQ(ParseRendererKind("auto"), RendererKind::Auto);
	EXPECT_FALSE(ParseRendererKind("metal").has_value());
	EXPECT_FALSE(ParseRendererKind("").has_value());
}

TEST(Renderer, NamesReadBack)
{
	for (const auto kind :
	     {RendererKind::Auto, RendererKind::Vulkan, RendererKind::Direct3D11, RendererKind::Direct3D12, RendererKind::OpenGLES})
	{
		EXPECT_EQ(ParseRendererKind(RendererKindName(kind)), kind);
	}
}

TEST(ScreenShots, MakesATgaOfTheRowsInTheirOrder)
{
	// Two rows of one pixel, with two bytes of padding after each row.
	const std::vector<uint8_t> pixels {1, 2, 3, 4, 0, 0, 5, 6, 7, 8, 0, 0};
	const auto top = moa::graphics::MakeTga(1, 2, 6, pixels, false);
	ASSERT_EQ(top.size(), 18u + 8u);
	EXPECT_EQ(top[2], 2);     // True colour, not compressed.
	EXPECT_EQ(top[12], 1);    // Width.
	EXPECT_EQ(top[14], 2);    // Height.
	EXPECT_EQ(top[16], 32);   // Bits for each pixel.
	EXPECT_EQ(top[17], 0x28); // Eight bits of alpha, the top row first.
	EXPECT_EQ(std::vector<uint8_t>(top.begin() + 18, top.end()), (std::vector<uint8_t> {1, 2, 3, 4, 5, 6, 7, 8}));
	EXPECT_EQ(moa::graphics::MakeTga(1, 2, 6, pixels, true)[17], 0x08);
	EXPECT_TRUE(moa::graphics::MakeTga(4, 2, 6, pixels, false).empty()); // The pitch is less than a row.
}
