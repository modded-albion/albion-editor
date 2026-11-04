/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Png.h"

#include <climits>
#include <cstring>

// stb is a library of one header. This file holds its implementation, without the warnings of the project.
#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable : 4996)
#elif defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include <stb_image.h>
#include <stb_image_write.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace moa::gltf
{

Result<std::vector<std::byte>> EncodePngBytes(const mesh::Image& image)
{
	if (image.width == 0 || image.height == 0 || image.pixels.size() != static_cast<size_t>(image.width) * image.height * 4)
	{
		return MakeError("the image is {}x{} with {} bytes; it is not RGBA8", image.width, image.height, image.pixels.size());
	}
	if (image.width > INT_MAX / 4 || image.height > INT_MAX)
	{
		return MakeError("the image is too large for PNG");
	}
	std::vector<std::byte> output;
	const auto write = [](void* context, void* data, int size) {
		auto& bytes = *static_cast<std::vector<std::byte>*>(context);
		const auto* begin = static_cast<const std::byte*>(data);
		bytes.insert(bytes.end(), begin, begin + size);
	};
	const auto width = static_cast<int>(image.width);
	const auto height = static_cast<int>(image.height);
	if (stbi_write_png_to_func(write, &output, width, height, 4, image.pixels.data(), width * 4) == 0)
	{
		return MakeError("the PNG encoder did not complete");
	}
	return output;
}

Result<mesh::Image> DecodePng(std::span<const std::byte> bytes)
{
	if (bytes.size() > static_cast<size_t>(INT_MAX))
	{
		return MakeError("the image data is too large");
	}
	int width = 0;
	int height = 0;
	int channels = 0;
	auto* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()), &width,
	                                     &height, &channels, 4);
	if (pixels == nullptr)
	{
		return MakeError("the image does not decode: {}", stbi_failure_reason());
	}
	mesh::Image image;
	image.width = static_cast<uint32_t>(width);
	image.height = static_cast<uint32_t>(height);
	image.pixels.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
	stbi_image_free(pixels);
	return image;
}

} // namespace moa::gltf
