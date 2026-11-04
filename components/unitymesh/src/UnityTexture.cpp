/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/UnityTexture.h"

#include <cmath>
#include <cstring>

#include <algorithm>

#include <bimg/bimg.h>
#include <bx/allocator.h>
#include <moa/common/BinaryReader.h>
#include <moa/unityfs/AssetSet.h>

#include "Bc6h.h"

namespace moa::unitymesh
{

namespace
{
constexpr int32_t k_TextureClassId = 28;
constexpr int32_t k_TextureArrayClassId = 187;
constexpr int32_t k_CubemapClassId = 89;
constexpr uint32_t k_CubeFaces = 6;
/// An object up to this size is read whole. The fields of a Texture2D before its image data fit in this size.
constexpr uint32_t k_SmallObjectSize = 4096;
constexpr uint32_t k_MaxDimension = 16384;

/// Move to the next multiple of 4 bytes. Unity does not pad the end of an object, so the padding can stop at the
/// end of the data.
void AlignInObject(BinaryReader& reader)
{
	const auto aligned = (reader.Position() + 3) / 4 * 4;
	reader.Seek(std::min(aligned, reader.Size()));
}

[[nodiscard]] std::string ReadString(BinaryReader& reader)
{
	auto text = reader.ReadSizedString();
	AlignInObject(reader);
	return text;
}

[[nodiscard]] std::vector<std::byte> ReadBytes(BinaryReader& reader)
{
	const auto count = reader.Read<uint32_t>();
	const auto bytes = reader.ReadBytes(count);
	AlignInObject(reader);
	return {bytes.begin(), bytes.end()};
}

/// The bimg format of a Unity format, or Count for a format that the decoder does not know.
[[nodiscard]] bimg::TextureFormat::Enum ToBimg(int32_t format)
{
	switch (static_cast<TextureFormat>(format))
	{
	case TextureFormat::Alpha8:
		return bimg::TextureFormat::A8;
	case TextureFormat::RGB24:
		return bimg::TextureFormat::RGB8;
	case TextureFormat::RGBA32:
		return bimg::TextureFormat::RGBA8;
	case TextureFormat::R16:
		return bimg::TextureFormat::R16;
	case TextureFormat::DXT1:
		return bimg::TextureFormat::BC1;
	case TextureFormat::DXT5:
		return bimg::TextureFormat::BC3;
	case TextureFormat::BGRA32:
		return bimg::TextureFormat::BGRA8;
	case TextureFormat::RGBAHalf:
		return bimg::TextureFormat::RGBA16F;
	case TextureFormat::RGBAFloat:
		return bimg::TextureFormat::RGBA32F;
	case TextureFormat::BC6H:
		return bimg::TextureFormat::BC6H;
	case TextureFormat::BC7:
		return bimg::TextureFormat::BC7;
	case TextureFormat::BC4:
		return bimg::TextureFormat::BC4;
	case TextureFormat::BC5:
		return bimg::TextureFormat::BC5;
	case TextureFormat::R8:
		return bimg::TextureFormat::R8;
	}
	return bimg::TextureFormat::Count;
}

/// Read the fields of a Texture2D before its image data.
void ReadTextureFields(BinaryReader& reader, TextureAsset& asset)
{
	asset.name = ReadString(reader);
	reader.Skip(4); // The fallback format settings.
	asset.width = reader.Read<int32_t>();
	asset.height = reader.Read<int32_t>();
	asset.completeImageSize = reader.Read<uint32_t>();
	reader.Skip(4); // The count of mip levels that the build removed.
	asset.format = reader.Read<int32_t>();
	asset.mipCount = reader.Read<int32_t>();
	reader.Skip(4);                        // Readable, preprocessed and mip limit flags, and padding.
	static_cast<void>(ReadString(reader)); // The name of the mip limit group.
	reader.Skip(4);                        // Mip streaming flag and padding.
	reader.Skip(4);                        // Mip streaming priority.
	asset.imageCount = reader.Read<int32_t>();
	asset.dimension = reader.Read<int32_t>();
	reader.Skip(6 * 4); // Filter, anisotropy, mip bias and the three wrap modes.
	asset.usage = reader.Read<int32_t>();
	asset.colourSpace = reader.Read<int32_t>();
	static_cast<void>(ReadBytes(reader)); // The platform data.
}

/// A dynamic font texture has the size 0x0 in the data. The object is valid, but it has no image to decode.
[[nodiscard]] Result<TextureAsset> CheckTextureSize(TextureAsset asset)
{
	if (asset.width < 0 || asset.height < 0 || static_cast<uint32_t>(asset.width) > k_MaxDimension ||
	    static_cast<uint32_t>(asset.height) > k_MaxDimension || asset.mipCount < 0 || asset.imageCount < 0)
	{
		return MakeError("the Texture2D '{}' has the size {}x{} and {} mip levels, which are not valid", asset.name,
		                 asset.width, asset.height, asset.mipCount);
	}
	return asset;
}

[[nodiscard]] uint8_t ToByte(float value)
{
	return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}
} // namespace

Result<TextureAsset> ReadTextureAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TextureAsset asset;
	ReadTextureFields(reader, asset);
	asset.imageData = ReadBytes(reader);
	asset.streamData.offset = reader.Read<uint64_t>();
	asset.streamData.size = reader.Read<uint32_t>();
	asset.streamData.path = ReadString(reader);

	if (reader.Failed())
	{
		return MakeError("the Texture2D data is shorter than the layout");
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the Texture2D layout leaves {} of {} bytes", reader.Remaining(), reader.Size());
	}
	return CheckTextureSize(std::move(asset));
}

Result<TextureAsset> ReadCubemapAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TextureAsset asset;
	ReadTextureFields(reader, asset);
	asset.imageData = ReadBytes(reader);
	asset.streamData.offset = reader.Read<uint64_t>();
	asset.streamData.size = reader.Read<uint32_t>();
	asset.streamData.path = ReadString(reader);
	const auto sources = reader.Read<int32_t>();
	if (sources < 0 || static_cast<size_t>(sources) * 12 > reader.Remaining())
	{
		return MakeError("the Cubemap '{}' has {} source textures, which do not fit the object", asset.name, sources);
	}
	reader.Skip(static_cast<size_t>(sources) * 12);

	if (reader.Failed())
	{
		return MakeError("the Cubemap data is shorter than the layout");
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the Cubemap layout leaves {} of {} bytes", reader.Remaining(), reader.Size());
	}
	if (asset.imageCount != static_cast<int32_t>(k_CubeFaces))
	{
		return MakeError("the Cubemap '{}' has {} images, not {}", asset.name, asset.imageCount, k_CubeFaces);
	}
	return CheckTextureSize(std::move(asset));
}

Result<TextureArrayAsset> ReadTextureArrayAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TextureArrayAsset asset;
	asset.name = ReadString(reader);
	reader.Skip(4); // The fallback format settings.
	asset.colourSpace = reader.Read<int32_t>();
	asset.graphicsFormat = reader.Read<int32_t>();
	asset.width = reader.Read<int32_t>();
	asset.height = reader.Read<int32_t>();
	asset.depth = reader.Read<int32_t>();
	asset.mipCount = reader.Read<int32_t>();
	reader.Skip(4); // The count of mip levels that the build removed.
	asset.dataSize = reader.Read<uint32_t>();
	reader.Skip(6 * 4);                    // Filter, anisotropy, mip bias and the three wrap modes.
	reader.Skip(4);                        // The usage.
	reader.Skip(4);                        // Readable and mip limit flags, and padding.
	static_cast<void>(ReadString(reader)); // The name of the mip limit group.
	asset.imageData = ReadBytes(reader);
	asset.streamData.offset = reader.Read<uint64_t>();
	asset.streamData.size = reader.Read<uint32_t>();
	asset.streamData.path = ReadString(reader);

	if (reader.Failed())
	{
		return MakeError("the Texture2DArray data is shorter than the layout");
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the Texture2DArray layout leaves {} of {} bytes", reader.Remaining(), reader.Size());
	}
	if (asset.width <= 0 || asset.height <= 0 || static_cast<uint32_t>(asset.width) > k_MaxDimension ||
	    static_cast<uint32_t>(asset.height) > k_MaxDimension || asset.depth <= 0 || asset.mipCount <= 0)
	{
		return MakeError("the Texture2DArray '{}' has the size {}x{}x{} and {} mip levels, which are not valid", asset.name,
		                 asset.width, asset.height, asset.depth, asset.mipCount);
	}
	return asset;
}

Result<FormatOfGraphicsFormat> FromGraphicsFormat(int32_t graphicsFormat)
{
	// The values of Unity's GraphicsFormat for the formats that the game uses in texture arrays.
	switch (graphicsFormat)
	{
	case 4:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::RGBA32), .srgb = false};
	case 8:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::RGBA32), .srgb = true};
	case 96:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::DXT1), .srgb = true};
	case 97:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::DXT1), .srgb = false};
	case 100:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::DXT5), .srgb = true};
	case 101:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::DXT5), .srgb = false};
	case 102:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::BC4), .srgb = false};
	case 104:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::BC5), .srgb = false};
	case 108:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::BC7), .srgb = true};
	case 109:
		return FormatOfGraphicsFormat {.format = static_cast<int32_t>(TextureFormat::BC7), .srgb = false};
	default:
		return MakeError("the graphics format {} is not supported", graphicsFormat);
	}
}

Result<size_t> MipChainByteSize(int32_t format, uint32_t width, uint32_t height, uint32_t first, uint32_t count)
{
	size_t total = 0;
	for (uint32_t level = first; level < count; ++level)
	{
		auto size = MipByteSize(format, std::max(1u, width >> level), std::max(1u, height >> level));
		if (!size)
		{
			return size.GetError();
		}
		total += *size;
	}
	return total;
}

uint32_t FirstMipNotLarger(uint32_t width, uint32_t height, uint32_t mipCount, uint32_t maxSize)
{
	uint32_t level = 0;
	while (maxSize != 0 && level + 1 < mipCount && ((width >> level) > maxSize || (height >> level) > maxSize))
	{
		++level;
	}
	return level;
}

Result<size_t> MipByteSize(int32_t format, uint32_t width, uint32_t height)
{
	const size_t pixels = static_cast<size_t>(width) * height;
	const size_t blocks = static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4);
	switch (static_cast<TextureFormat>(format))
	{
	case TextureFormat::Alpha8:
	case TextureFormat::R8:
		return pixels;
	case TextureFormat::R16:
		return pixels * 2;
	case TextureFormat::RGB24:
		return pixels * 3;
	case TextureFormat::RGBA32:
	case TextureFormat::BGRA32:
		return pixels * 4;
	case TextureFormat::RGBAHalf:
		return pixels * 8;
	case TextureFormat::RGBAFloat:
		return pixels * 16;
	case TextureFormat::DXT1:
	case TextureFormat::BC4:
		return blocks * 8;
	case TextureFormat::DXT5:
	case TextureFormat::BC5:
	case TextureFormat::BC6H:
	case TextureFormat::BC7:
		return blocks * 16;
	}
	return MakeError("the texture format {} is not supported", format);
}

Result<MipChoice> ChooseMip(const TextureAsset& asset, uint32_t maxSize)
{
	if (asset.width == 0 || asset.height == 0 || asset.mipCount == 0 || asset.imageCount == 0)
	{
		return MakeError("the texture '{}' has no image ({}x{})", asset.name, asset.width, asset.height);
	}
	MipChoice choice;
	size_t offset = 0;
	for (uint32_t level = 0; level < static_cast<uint32_t>(asset.mipCount); ++level)
	{
		const auto width = std::max(1u, static_cast<uint32_t>(asset.width) >> level);
		const auto height = std::max(1u, static_cast<uint32_t>(asset.height) >> level);
		auto size = MipByteSize(asset.format, width, height);
		if (!size)
		{
			return size.GetError();
		}
		const bool fits = maxSize == 0 || (width <= maxSize && height <= maxSize);
		const bool last = level + 1 == static_cast<uint32_t>(asset.mipCount);
		if (fits || last)
		{
			choice = {.level = level, .width = width, .height = height, .offset = offset, .size = *size};
			break;
		}
		offset += *size;
	}
	if (choice.offset + choice.size > asset.completeImageSize)
	{
		return MakeError("mip level {} of '{}' ends at {}, after the {} bytes of the image", choice.level, asset.name,
		                 choice.offset + choice.size, asset.completeImageSize);
	}
	return choice;
}

Result<mesh::Image> DecodeMipInFileOrder(int32_t format, uint32_t width, uint32_t height, std::span<const std::byte> bytes)
{
	const auto bimgFormat = ToBimg(format);
	if (bimgFormat == bimg::TextureFormat::Count)
	{
		return MakeError("the texture format {} is not supported", format);
	}
	auto expected = MipByteSize(format, width, height);
	if (!expected)
	{
		return expected.GetError();
	}
	if (bytes.size() < *expected)
	{
		return MakeError("the mip level has {} bytes, but {}x{} in format {} needs {}", bytes.size(), width, height, format,
		                 *expected);
	}

	mesh::Image image;
	image.width = width;
	image.height = height;
	image.pixels.resize(static_cast<size_t>(width) * height * 4);
	bx::DefaultAllocator allocator;
	bimg::imageDecodeToRgba8(&allocator, image.pixels.data(), bytes.data(), width, height, width * 4, bimgFormat);
	return image;
}

Result<std::vector<float>> DecodeMipToFloat(int32_t format, uint32_t width, uint32_t height, std::span<const std::byte> bytes)
{
	const auto bimgFormat = ToBimg(format);
	if (bimgFormat == bimg::TextureFormat::Count)
	{
		return MakeError("the texture format {} is not supported", format);
	}
	auto expected = MipByteSize(format, width, height);
	if (!expected)
	{
		return expected.GetError();
	}
	if (bytes.size() < *expected)
	{
		return MakeError("the mip level has {} bytes, but {}x{} in format {} needs {}", bytes.size(), width, height, format,
		                 *expected);
	}
	if (format == static_cast<int32_t>(TextureFormat::BC6H))
	{
		return DecodeBc6hUnsigned(width, height, bytes.first(*expected));
	}
	std::vector<float> pixels(static_cast<size_t>(width) * height * 4);
	bx::DefaultAllocator allocator;
	bimg::imageDecodeToRgba32f(&allocator, pixels.data(), bytes.data(), width, height, 1, width * 4 * sizeof(float),
	                           bimgFormat);
	return pixels;
}

Result<mesh::Image> DecodeMip(int32_t format, uint32_t width, uint32_t height, std::span<const std::byte> bytes)
{
	auto decoded = DecodeMipInFileOrder(format, width, height, bytes);
	if (!decoded)
	{
		return decoded.GetError();
	}
	auto& image = *decoded;

	// Unity keeps the bottom row first. Turn the rows over so that the first row is the top row.
	const size_t pitch = static_cast<size_t>(width) * 4;
	std::vector<uint8_t> row(pitch);
	for (uint32_t top = 0, bottom = height - 1; top < bottom; ++top, --bottom)
	{
		auto* upper = image.pixels.data() + top * pitch;
		auto* lower = image.pixels.data() + bottom * pitch;
		std::memcpy(row.data(), upper, pitch);
		std::memcpy(upper, lower, pitch);
		std::memcpy(lower, row.data(), pitch);
	}
	return decoded;
}

Result<mesh::Image> LoadTexture(unityfs::AssetSet& assets, std::string_view fromNodePath, const unityfs::PPtr& texture,
                                uint32_t maxSize, TextureAsset* assetOut)
{
	auto location = assets.Resolve(fromNodePath, texture);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_TextureClassId)
	{
		return MakeError("the object {} is class {}, not a Texture2D", texture.pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto asset = ReadTextureAsset(*data);
	if (!asset)
	{
		return MakeError("texture {}: {}", texture.pathId, asset.GetError().message);
	}
	auto mip = ChooseMip(*asset, maxSize);
	if (!mip)
	{
		return MakeError("texture '{}': {}", asset->name, mip.GetError().message);
	}

	std::vector<std::byte> bytes;
	if (asset->streamData.size == 0)
	{
		if (mip->offset + mip->size > asset->imageData.size())
		{
			return MakeError("texture '{}' keeps {} bytes, but mip level {} needs {}", asset->name, asset->imageData.size(),
			                 mip->level, mip->offset + mip->size);
		}
		const auto begin = asset->imageData.begin() + static_cast<std::ptrdiff_t>(mip->offset);
		bytes.assign(begin, begin + static_cast<std::ptrdiff_t>(mip->size));
	}
	else
	{
		auto stream = ReadStreamRange(assets, asset->streamData, mip->offset, mip->size);
		if (!stream)
		{
			return MakeError("texture '{}': {}", asset->name, stream.GetError().message);
		}
		bytes = std::move(*stream);
	}
	auto image = DecodeMip(asset->format, mip->width, mip->height, bytes);
	if (!image)
	{
		return MakeError("texture '{}': {}", asset->name, image.GetError().message);
	}
	image->name = asset->name;
	if (assetOut != nullptr)
	{
		*assetOut = std::move(*asset);
	}
	return image;
}

Result<TextureMips> LoadTextureMips(unityfs::AssetSet& assets, std::string_view fromNodePath, const unityfs::PPtr& texture,
                                    uint32_t maxSize)
{
	auto location = assets.Resolve(fromNodePath, texture);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_TextureClassId)
	{
		return MakeError("the object {} is class {}, not a Texture2D", texture.pathId, location->object->classId);
	}

	// A small object is read whole. For a large object (a texture that keeps its data in the object), read the fields
	// first, and then only the mip levels that the caller needs.
	TextureAsset asset;
	size_t imageOffset = 0;
	uint32_t imageSize = 0;
	const bool large = location->object->byteSize > k_SmallObjectSize;
	if (large)
	{
		std::vector<std::byte> start(k_SmallObjectSize);
		if (auto read = assets.ReadPart(*location, 0, start); !read)
		{
			return read.GetError();
		}
		BinaryReader reader(start);
		ReadTextureFields(reader, asset);
		imageSize = reader.Read<uint32_t>();
		imageOffset = reader.Position();
		if (reader.Failed() || imageOffset + imageSize > location->object->byteSize)
		{
			return MakeError("texture {}: the fields of the Texture2D do not fit the object", texture.pathId);
		}
		auto checked = CheckTextureSize(std::move(asset));
		if (!checked)
		{
			return checked.GetError();
		}
		asset = std::move(*checked);
	}
	else
	{
		auto data = assets.Read(*location);
		if (!data)
		{
			return data.GetError();
		}
		auto read = ReadTextureAsset(*data);
		if (!read)
		{
			return MakeError("texture {}: {}", texture.pathId, read.GetError().message);
		}
		asset = std::move(*read);
	}
	if (asset.width == 0 || asset.height == 0 || asset.mipCount == 0)
	{
		return MakeError("the texture '{}' has no image", asset.name);
	}

	const auto width = static_cast<uint32_t>(asset.width);
	const auto height = static_cast<uint32_t>(asset.height);
	const auto mipCount = static_cast<uint32_t>(asset.mipCount);
	const auto first = FirstMipNotLarger(width, height, mipCount, maxSize);
	auto offset = MipChainByteSize(asset.format, width, height, 0, first);
	auto size = MipChainByteSize(asset.format, width, height, first, mipCount);
	if (!offset || !size)
	{
		return MakeError("texture '{}': {}", asset.name, (offset ? size : offset).GetError().message);
	}
	if (*offset + *size > asset.completeImageSize)
	{
		return MakeError("texture '{}' keeps {} bytes for an image, but its mip levels need {}", asset.name,
		                 asset.completeImageSize, *offset + *size);
	}

	TextureMips mips {.name = asset.name,
	                  .format = asset.format,
	                  .srgb = asset.colourSpace == 1,
	                  .width = std::max(1u, width >> first),
	                  .height = std::max(1u, height >> first),
	                  .mipCount = mipCount - first,
	                  .layers = 1,
	                  .bytes = {}};
	if (large)
	{
		mips.bytes.resize(*size);
		if (auto read = assets.ReadPart(*location, imageOffset + *offset, mips.bytes); !read)
		{
			return read.GetError();
		}
	}
	else if (asset.streamData.size == 0)
	{
		if (*offset + *size > asset.imageData.size())
		{
			return MakeError("texture '{}' keeps {} bytes, but its mip levels need {}", asset.name, asset.imageData.size(),
			                 *offset + *size);
		}
		const auto begin = asset.imageData.begin() + static_cast<std::ptrdiff_t>(*offset);
		mips.bytes.assign(begin, begin + static_cast<std::ptrdiff_t>(*size));
	}
	else
	{
		auto stream = ReadStreamRange(assets, asset.streamData, *offset, *size);
		if (!stream)
		{
			return MakeError("texture '{}': {}", asset.name, stream.GetError().message);
		}
		mips.bytes = std::move(*stream);
	}
	return mips;
}

Result<TextureMips> LoadTextureArrayMips(unityfs::AssetSet& assets, std::string_view fromNodePath,
                                         const unityfs::PPtr& textureArray, uint32_t maxSize)
{
	auto location = assets.Resolve(fromNodePath, textureArray);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_TextureArrayClassId)
	{
		return MakeError("the object {} is class {}, not a Texture2DArray", textureArray.pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto asset = ReadTextureArrayAsset(*data);
	if (!asset)
	{
		return MakeError("texture array {}: {}", textureArray.pathId, asset.GetError().message);
	}
	auto format = FromGraphicsFormat(asset->graphicsFormat);
	if (!format)
	{
		return MakeError("texture array '{}': {}", asset->name, format.GetError().message);
	}

	const auto width = static_cast<uint32_t>(asset->width);
	const auto height = static_cast<uint32_t>(asset->height);
	const auto mipCount = static_cast<uint32_t>(asset->mipCount);
	const auto layers = static_cast<uint32_t>(asset->depth);
	const auto first = FirstMipNotLarger(width, height, mipCount, maxSize);
	auto sliceSize = MipChainByteSize(format->format, width, height, 0, mipCount);
	auto skipped = MipChainByteSize(format->format, width, height, 0, first);
	if (!sliceSize || !skipped)
	{
		return MakeError("texture array '{}': {}", asset->name, (sliceSize ? skipped : sliceSize).GetError().message);
	}
	if (*sliceSize * layers != asset->dataSize)
	{
		return MakeError("texture array '{}' keeps {} bytes, but {} slices of {} bytes need {}", asset->name, asset->dataSize,
		                 layers, *sliceSize, *sliceSize * layers);
	}

	TextureMips mips {.name = asset->name,
	                  .format = format->format,
	                  .srgb = format->srgb,
	                  .width = std::max(1u, width >> first),
	                  .height = std::max(1u, height >> first),
	                  .mipCount = mipCount - first,
	                  .layers = layers,
	                  .bytes = {}};
	const size_t kept = *sliceSize - *skipped;
	mips.bytes.resize(kept * layers);
	for (uint32_t layer = 0; layer < layers; ++layer)
	{
		const size_t from = layer * *sliceSize + *skipped;
		const std::span<std::byte> to(mips.bytes.data() + layer * kept, kept);
		if (asset->streamData.size == 0)
		{
			if (from + kept > asset->imageData.size())
			{
				return MakeError("texture array '{}' keeps {} bytes in the object, but slice {} needs {}", asset->name,
				                 asset->imageData.size(), layer, from + kept);
			}
			std::memcpy(to.data(), asset->imageData.data() + from, kept);
			continue;
		}
		auto stream = ReadStreamRange(assets, asset->streamData, from, kept);
		if (!stream)
		{
			return MakeError("texture array '{}': {}", asset->name, stream.GetError().message);
		}
		std::memcpy(to.data(), stream->data(), kept);
	}
	return mips;
}

Result<TextureMips> LoadCubemapMips(unityfs::AssetSet& assets, std::string_view fromNodePath, const unityfs::PPtr& cubemap,
                                    uint32_t maxSize)
{
	auto location = assets.Resolve(fromNodePath, cubemap);
	if (!location)
	{
		return location.GetError();
	}
	if (location->object->classId != k_CubemapClassId)
	{
		return MakeError("the object {} is class {}, not a Cubemap", cubemap.pathId, location->object->classId);
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto asset = ReadCubemapAsset(*data);
	if (!asset)
	{
		return MakeError("cubemap {}: {}", cubemap.pathId, asset.GetError().message);
	}
	if (asset->width == 0 || asset->height == 0 || asset->mipCount == 0)
	{
		return MakeError("the cubemap '{}' has no image", asset->name);
	}

	const auto width = static_cast<uint32_t>(asset->width);
	const auto height = static_cast<uint32_t>(asset->height);
	const auto mipCount = static_cast<uint32_t>(asset->mipCount);
	const auto first = FirstMipNotLarger(width, height, mipCount, maxSize);
	auto skipped = MipChainByteSize(asset->format, width, height, 0, first);
	auto kept = MipChainByteSize(asset->format, width, height, first, mipCount);
	if (!skipped || !kept)
	{
		return MakeError("cubemap '{}': {}", asset->name, (skipped ? kept : skipped).GetError().message);
	}
	if (*skipped + *kept > asset->completeImageSize)
	{
		return MakeError("cubemap '{}' keeps {} bytes for a face, but its mip levels need {}", asset->name,
		                 asset->completeImageSize, *skipped + *kept);
	}

	TextureMips mips {.name = asset->name,
	                  .format = asset->format,
	                  .srgb = asset->colourSpace == 1,
	                  .width = std::max(1u, width >> first),
	                  .height = std::max(1u, height >> first),
	                  .mipCount = mipCount - first,
	                  .layers = k_CubeFaces,
	                  .bytes = {}};
	mips.bytes.resize(*kept * k_CubeFaces);
	for (uint32_t face = 0; face < k_CubeFaces; ++face)
	{
		const size_t from = face * static_cast<size_t>(asset->completeImageSize) + *skipped;
		const std::span<std::byte> to(mips.bytes.data() + face * *kept, *kept);
		if (asset->streamData.size == 0)
		{
			if (from + *kept > asset->imageData.size())
			{
				return MakeError("cubemap '{}' keeps {} bytes in the object, but face {} needs {}", asset->name,
				                 asset->imageData.size(), face, from + *kept);
			}
			std::memcpy(to.data(), asset->imageData.data() + from, *kept);
			continue;
		}
		auto stream = ReadStreamRange(assets, asset->streamData, from, *kept);
		if (!stream)
		{
			return MakeError("cubemap '{}': {}", asset->name, stream.GetError().message);
		}
		std::memcpy(to.data(), stream->data(), *kept);
	}
	return mips;
}

void ReconstructNormalMap(mesh::Image& image, bool xInAlpha)
{
	for (size_t i = 0; i + 3 < image.pixels.size(); i += 4)
	{
		const float r = image.pixels[i + 0] / 255.0f;
		const float g = image.pixels[i + 1] / 255.0f;
		const float a = image.pixels[i + 3] / 255.0f;
		const float x = (xInAlpha ? a : r) * 2.0f - 1.0f;
		const float y = g * 2.0f - 1.0f;
		const float z = std::sqrt(std::max(0.0f, 1.0f - x * x - y * y));
		image.pixels[i + 0] = ToByte(x * 0.5f + 0.5f);
		image.pixels[i + 1] = ToByte(y * 0.5f + 0.5f);
		image.pixels[i + 2] = ToByte(z * 0.5f + 0.5f);
		image.pixels[i + 3] = 255;
	}
}

mesh::Image MaskToOcclusionRoughnessMetallic(const mesh::Image& mask)
{
	mesh::Image result = mask;
	for (size_t i = 0; i + 3 < result.pixels.size(); i += 4)
	{
		const auto metallic = mask.pixels[i + 0];
		const auto occlusion = mask.pixels[i + 1];
		const auto smoothness = mask.pixels[i + 3];
		result.pixels[i + 0] = occlusion;
		result.pixels[i + 1] = static_cast<uint8_t>(255 - smoothness);
		result.pixels[i + 2] = metallic;
		result.pixels[i + 3] = 255;
	}
	return result;
}

mesh::Image SpeedTreeExtraToOcclusionRoughnessMetallic(const mesh::Image& extra)
{
	mesh::Image result = extra;
	for (size_t i = 0; i + 3 < result.pixels.size(); i += 4)
	{
		const auto smoothness = extra.pixels[i + 0];
		const auto metallic = extra.pixels[i + 1];
		const auto occlusion = extra.pixels[i + 2];
		result.pixels[i + 0] = occlusion;
		result.pixels[i + 1] = static_cast<uint8_t>(255 - smoothness);
		result.pixels[i + 2] = metallic;
		result.pixels[i + 3] = 255;
	}
	return result;
}

mesh::Image AlphaToCutOut(const mesh::Image& image, uint8_t threshold)
{
	mesh::Image result = image;
	for (size_t i = 0; i + 3 < result.pixels.size(); i += 4)
	{
		// Keep some of the brightness of the image, so that a surface of leaves is not flat.
		const int grey = (image.pixels[i + 0] + image.pixels[i + 1] + image.pixels[i + 2]) / 3;
		const auto shade = static_cast<uint8_t>(115 + grey * 140 / 255);
		result.pixels[i + 0] = shade;
		result.pixels[i + 1] = shade;
		result.pixels[i + 2] = shade;
		result.pixels[i + 3] = image.pixels[i + 3] > threshold ? 255 : 0;
	}
	return result;
}

} // namespace moa::unitymesh
