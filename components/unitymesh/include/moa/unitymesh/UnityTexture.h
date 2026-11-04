/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>
#include <moa/mesh/Model.h>
#include <moa/unityfs/SerializedFile.h>

#include "UnityMesh.h"

namespace moa::unityfs
{
class AssetSet;
}

namespace moa::unitymesh
{

/// The texture formats of Unity (TextureFormat) that the reader knows.
enum class TextureFormat : int32_t
{
	Alpha8 = 1,
	RGB24 = 3,
	RGBA32 = 4,
	R16 = 9,
	DXT1 = 10,
	DXT5 = 12,
	BGRA32 = 14,
	RGBAHalf = 17,
	RGBAFloat = 20,
	BC6H = 24,
	BC7 = 25,
	BC4 = 26,
	BC5 = 27,
	R8 = 63,
};

/// How Unity uses a texture (the field that Unity names m_LightmapFormat).
enum class TextureUsage : int32_t
{
	Default = 0,
	LightmapDoubleLdr = 1,
	LightmapRgbm = 2,
	NormalMapDxt5nm = 3,
	NormalMapPlain = 4,
};

/// A Unity 6000.5 Texture2D object, as the game stores it.
struct TextureAsset
{
	std::string name;
	int32_t width = 0;
	int32_t height = 0;
	uint32_t completeImageSize = 0; ///< The bytes of all the mip levels of one image.
	int32_t format = 0;
	int32_t mipCount = 0;
	int32_t imageCount = 0;
	int32_t dimension = 0;
	int32_t usage = 0;
	int32_t colourSpace = 0;
	std::vector<std::byte> imageData; ///< Empty when the data is in the stream file.
	StreamingInfo streamData;
};

/// Read a Texture2D object. The layout must use all the bytes of the object.
[[nodiscard]] Result<TextureAsset> ReadTextureAsset(std::span<const std::byte> data);

/// A Unity 6000.5 Texture2DArray object (class 187), as the game stores it. The data keeps each slice with all its
/// mip levels, one slice after the other.
struct TextureArrayAsset
{
	std::string name;
	int32_t colourSpace = 0;
	int32_t graphicsFormat = 0; ///< A Unity GraphicsFormat, which is not a TextureFormat.
	int32_t width = 0;
	int32_t height = 0;
	int32_t depth = 0; ///< The number of slices.
	int32_t mipCount = 0;
	uint32_t dataSize = 0;            ///< The bytes of all the slices.
	std::vector<std::byte> imageData; ///< Empty when the data is in the stream file.
	StreamingInfo streamData;
};

/// Read a Texture2DArray object. The layout must use all the bytes of the object.
[[nodiscard]] Result<TextureArrayAsset> ReadTextureArrayAsset(std::span<const std::byte> data);

/// The TextureFormat with the same data as a GraphicsFormat, and whether the colour channels are sRGB.
struct FormatOfGraphicsFormat
{
	int32_t format = 0;
	bool srgb = false;
};

/// Return the TextureFormat of a GraphicsFormat, or an error for a format that the reader does not know.
[[nodiscard]] Result<FormatOfGraphicsFormat> FromGraphicsFormat(int32_t graphicsFormat);

/// Return the bytes of the mip levels `first` to `count - 1` of an image of this size.
[[nodiscard]] Result<size_t> MipChainByteSize(int32_t format, uint32_t width, uint32_t height, uint32_t first, uint32_t count);

/// Return the first mip level that is not larger than `maxSize` on each side (0: no limit), or the last level.
[[nodiscard]] uint32_t FirstMipNotLarger(uint32_t width, uint32_t height, uint32_t mipCount, uint32_t maxSize);

/// The mip levels of a texture or of a texture array, from one level to the last, as the file keeps them: the bottom
/// row first, and for each layer all its levels from the largest.
struct TextureMips
{
	std::string name;
	int32_t format = 0; ///< A TextureFormat.
	bool srgb = false;  ///< The colour channels are sRGB.
	uint32_t width = 0; ///< The size of the first level in `bytes`.
	uint32_t height = 0;
	uint32_t mipCount = 0; ///< The levels of each layer in `bytes`.
	uint32_t layers = 1;
	std::vector<std::byte> bytes;
};

/// Read the mip levels of a Texture2D from the first level that is not larger than `maxSize` on each side. The read
/// gets only these levels, also for a large texture that keeps its data in the object.
[[nodiscard]] Result<TextureMips> LoadTextureMips(unityfs::AssetSet& assets, std::string_view fromNodePath,
                                                  const unityfs::PPtr& texture, uint32_t maxSize);

/// Read a Cubemap object (class 89): the fields of a Texture2D, then the list of its source textures. The image data
/// keeps the six faces one after the other, each with all its mip levels.
[[nodiscard]] Result<TextureAsset> ReadCubemapAsset(std::span<const std::byte> data);

/// Read the mip levels of the six faces of a Cubemap, as `LoadTextureMips` does for a Texture2D. The result has six
/// layers in the order +x, -x, +y, -y, +z, -z.
[[nodiscard]] Result<TextureMips> LoadCubemapMips(unityfs::AssetSet& assets, std::string_view fromNodePath,
                                                  const unityfs::PPtr& cubemap, uint32_t maxSize);

/// Read the mip levels of each slice of a Texture2DArray, as `LoadTextureMips` does for a Texture2D.
[[nodiscard]] Result<TextureMips> LoadTextureArrayMips(unityfs::AssetSet& assets, std::string_view fromNodePath,
                                                       const unityfs::PPtr& textureArray, uint32_t maxSize);

/// Return the bytes of one mip level, or an error for a format that the reader does not know.
[[nodiscard]] Result<size_t> MipByteSize(int32_t format, uint32_t width, uint32_t height);

/// The mip level that the decoder uses, and the place of its bytes in the image data.
struct MipChoice
{
	uint32_t level = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	size_t offset = 0;
	size_t size = 0;
};

/// Choose the largest mip level that is not larger than `maxSize` on each side (0: no limit).
[[nodiscard]] Result<MipChoice> ChooseMip(const TextureAsset& asset, uint32_t maxSize);

/// Decode the bytes of one mip level to RGBA8. The first row of the result is the top row: Unity keeps the bottom row
/// first, so the decoder turns the rows over.
[[nodiscard]] Result<mesh::Image> DecodeMip(int32_t format, uint32_t width, uint32_t height, std::span<const std::byte> bytes);

/// Decode the bytes of one mip level to RGBA floats (four for each pixel), and keep the rows in the order of the file.
/// HDR formats (BC6H, half and float) keep their values above 1.
[[nodiscard]] Result<std::vector<float>> DecodeMipToFloat(int32_t format, uint32_t width, uint32_t height,
                                                          std::span<const std::byte> bytes);
/// Decode the bytes of one mip level to RGBA8, and keep the rows in the order of the file (the bottom row first).
[[nodiscard]] Result<mesh::Image> DecodeMipInFileOrder(int32_t format, uint32_t width, uint32_t height,
                                                       std::span<const std::byte> bytes);

/// Read a Texture2D that a PPtr in the file `fromNodePath` points to, read its stream data if it has some, and decode
/// the mip level that `ChooseMip` gives.
[[nodiscard]] Result<mesh::Image> LoadTexture(unityfs::AssetSet& assets, std::string_view fromNodePath,
                                              const unityfs::PPtr& texture, uint32_t maxSize, TextureAsset* assetOut = nullptr);

/// Make a normal map that glTF can read from a Unity normal map, and compute Z. A DXT5nm map (usage
/// NormalMapDxt5nm) keeps X in A and Y in G. Other maps keep X in R and Y in G; their A can hold other data (for
/// example the maps of SpeedTree), so the decoder must not use it. The result keeps X, Y and Z in R, G and B.
void ReconstructNormalMap(mesh::Image& image, bool xInAlpha);

/// Make the occlusion, roughness and metallic image of glTF from a mask map with the HDRP channels: metallic in R,
/// occlusion in G, smoothness in A.
[[nodiscard]] mesh::Image MaskToOcclusionRoughnessMetallic(const mesh::Image& mask);

/// Make the occlusion, roughness and metallic image of glTF from the extra texture of SpeedTree: smoothness in R,
/// metallic in G, occlusion in B.
[[nodiscard]] mesh::Image SpeedTreeExtraToOcclusionRoughnessMetallic(const mesh::Image& extra);

/// Make a cut-out image from the alpha of an image: a grey from the brightness of the image (45 to 100
/// percent), with an alpha of 255 where the alpha is more than `threshold` and 0 elsewhere.
[[nodiscard]] mesh::Image AlphaToCutOut(const mesh::Image& image, uint8_t threshold);

} // namespace moa::unitymesh
