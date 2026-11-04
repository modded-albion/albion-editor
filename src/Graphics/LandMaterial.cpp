/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LandMaterial.h"

#include <cstring>

#include <algorithm>
#include <bit>

#include <bgfx/bgfx.h>
#include <spdlog/spdlog.h>

namespace moa::graphics
{

namespace
{
using unitymesh::TextureFormat;

/// The bgfx format of a Unity format, or Count for a format that the land does not use.
[[nodiscard]] bgfx::TextureFormat::Enum ToBgfx(int32_t format)
{
	switch (static_cast<TextureFormat>(format))
	{
	case TextureFormat::RGBA32:
		return bgfx::TextureFormat::RGBA8;
	case TextureFormat::DXT1:
		return bgfx::TextureFormat::BC1;
	case TextureFormat::DXT5:
		return bgfx::TextureFormat::BC3;
	case TextureFormat::BC4:
		return bgfx::TextureFormat::BC4;
	case TextureFormat::BC5:
		return bgfx::TextureFormat::BC5;
	case TextureFormat::BC7:
		return bgfx::TextureFormat::BC7;
	default:
		return bgfx::TextureFormat::Count;
	}
}

/// Return true if the GPU can sample this format with these flags (2D or 2D array, and sRGB if asked).
[[nodiscard]] bool CanSample(bgfx::TextureFormat::Enum format, bool srgb)
{
	if (format == bgfx::TextureFormat::Count)
	{
		return false;
	}
	const auto flags = bgfx::getCaps()->formats[format];
	return (flags & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0 && (!srgb || (flags & BGFX_CAPS_FORMAT_TEXTURE_2D_SRGB) != 0);
}

/// Decode each mip level of each layer to RGBA8, in the same order.
[[nodiscard]] std::optional<std::vector<std::byte>> DecodeToRgba8(const unitymesh::TextureMips& mips)
{
	std::vector<std::byte> decoded;
	size_t offset = 0;
	for (uint32_t layer = 0; layer < mips.layers; ++layer)
	{
		for (uint32_t level = 0; level < mips.mipCount; ++level)
		{
			const auto width = std::max(1u, mips.width >> level);
			const auto height = std::max(1u, mips.height >> level);
			auto size = unitymesh::MipByteSize(mips.format, width, height);
			if (!size || offset + *size > mips.bytes.size())
			{
				return std::nullopt;
			}
			auto image =
			    unitymesh::DecodeMipInFileOrder(mips.format, width, height, std::span(mips.bytes).subspan(offset, *size));
			if (!image)
			{
				return std::nullopt;
			}
			const auto* pixels = reinterpret_cast<const std::byte*>(image->pixels.data());
			decoded.insert(decoded.end(), pixels, pixels + image->pixels.size());
			offset += *size;
		}
	}
	return decoded;
}
} // namespace

std::vector<glm::vec4> PackLayerValues(std::span<const terrain::SplatLayer> layers)
{
	std::vector<glm::vec4> values(k_MaxLandLayers * k_LandLayerValues);
	for (size_t i = 0; i < k_MaxLandLayers; ++i)
	{
		const terrain::SplatLayer layer = i < layers.size() ? layers[i] : terrain::SplatLayer {};
		values[i * k_LandLayerValues + 0] = {layer.uvScale[0], layer.uvScale[1], layer.uvOffset[0], layer.uvOffset[1]};
		values[i * k_LandLayerValues + 1] = {layer.tint[0], layer.tint[1], layer.tint[2], layer.brightness};
		values[i * k_LandLayerValues + 2] = {layer.normalStrength, layer.smoothness, layer.occlusion, layer.contrast};
	}
	return values;
}

std::shared_ptr<GpuTexture> MakeGpuTexture(const unitymesh::TextureMips& mips, size_t* gpuBytes)
{
	const auto* caps = bgfx::getCaps();
	if (mips.width == 0 || mips.height == 0 || mips.mipCount == 0 || mips.layers == 0 ||
	    std::max(mips.width, mips.height) > caps->limits.maxTextureSize)
	{
		return nullptr;
	}
	if (mips.layers > 1 && ((caps->supported & BGFX_CAPS_TEXTURE_2D_ARRAY) == 0 || mips.layers > caps->limits.maxTextureLayers))
	{
		spdlog::error("the GPU cannot hold a texture array of {} layers for '{}'", mips.layers, mips.name);
		return nullptr;
	}
	// bgfx needs all the mip levels down to 1 x 1, or only one level.
	const auto fullChain = static_cast<uint32_t>(std::bit_width(std::max(mips.width, mips.height)));
	const bool hasMips = mips.mipCount == fullChain;
	if (!hasMips && mips.mipCount != 1)
	{
		spdlog::warn("the texture '{}' has {} of {} mip levels; the GPU gets the first level only", mips.name, mips.mipCount,
		             fullChain);
	}

	auto format = ToBgfx(mips.format);
	const std::byte* data = mips.bytes.data();
	size_t size = mips.bytes.size();
	std::optional<std::vector<std::byte>> decoded;
	if (!CanSample(format, mips.srgb))
	{
		decoded = DecodeToRgba8(mips);
		if (!decoded)
		{
			spdlog::error("the texture '{}' does not decode", mips.name);
			return nullptr;
		}
		format = bgfx::TextureFormat::RGBA8;
		data = decoded->data();
		size = decoded->size();
	}
	if (!hasMips)
	{
		// Each layer starts with its first level. Keep only those levels.
		bgfx::TextureInfo info;
		bgfx::calcTextureSize(info, static_cast<uint16_t>(mips.width), static_cast<uint16_t>(mips.height), 1, false, false, 1,
		                      format);
		std::vector<std::byte> first;
		const size_t layerSize = size / mips.layers;
		for (uint32_t layer = 0; layer < mips.layers; ++layer)
		{
			first.insert(first.end(), data + layer * layerSize, data + layer * layerSize + info.storageSize);
		}
		decoded = std::move(first);
		data = decoded->data();
		size = decoded->size();
	}

	bgfx::TextureInfo info;
	bgfx::calcTextureSize(info, static_cast<uint16_t>(mips.width), static_cast<uint16_t>(mips.height), 1, false, hasMips,
	                      static_cast<uint16_t>(mips.layers), format);
	if (info.storageSize != size)
	{
		spdlog::error("the texture '{}' has {} bytes, but bgfx needs {}", mips.name, size, info.storageSize);
		return nullptr;
	}
	const uint64_t flags = BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC | (mips.srgb ? BGFX_TEXTURE_SRGB : 0);
	const auto handle =
	    bgfx::createTexture2D(static_cast<uint16_t>(mips.width), static_cast<uint16_t>(mips.height), hasMips,
	                          static_cast<uint16_t>(mips.layers), format, flags, bgfx::copy(data, static_cast<uint32_t>(size)));
	if (!bgfx::isValid(handle))
	{
		return nullptr;
	}
	if (gpuBytes != nullptr)
	{
		*gpuBytes = size;
	}
	return std::make_shared<GpuTexture>(handle, mips.width, mips.height);
}

std::optional<LandMaterial> MakeLandMaterial(const LandMaterialSource& source)
{
	LandMaterial material;
	size_t bytes = 0;
	material.colours = MakeGpuTexture(source.colours, &bytes);
	material.gpuBytes += bytes;
	material.normals = MakeGpuTexture(source.normals, &bytes);
	material.gpuBytes += bytes;
	if (material.colours == nullptr || material.normals == nullptr)
	{
		return std::nullopt;
	}
	for (const auto& splatMap : source.splatMaps)
	{
		auto texture = MakeGpuTexture(splatMap, &bytes);
		if (texture == nullptr)
		{
			return std::nullopt;
		}
		material.gpuBytes += bytes;
		material.splatMaps.push_back(std::move(texture));
	}
	material.layerValues = PackLayerValues(source.layers);
	material.blendContrast = source.blendContrast;
	return material;
}

} // namespace moa::graphics
