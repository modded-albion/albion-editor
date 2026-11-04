/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstdint>
#include <cstring>

#include <moa/gltf/Gltf.h>
#include <nlohmann/json.hpp>

namespace moa::gltf
{
namespace
{

constexpr uint32_t k_GlbMagic = 0x46546C67;  // "glTF"
constexpr uint32_t k_JsonChunk = 0x4E4F534A; // "JSON"
constexpr size_t k_HeaderBytes = 12;
constexpr size_t k_ChunkHeaderBytes = 8;

[[nodiscard]] uint32_t ReadU32(std::span<const std::byte> data, size_t offset)
{
	uint32_t value = 0;
	std::memcpy(&value, data.data() + offset, sizeof(value));
	return value;
}

} // namespace

Result<std::map<std::string, std::string>> ReadGlbAssetInfo(std::span<const std::byte> data)
{
	if (data.size() < k_HeaderBytes + k_ChunkHeaderBytes || ReadU32(data, 0) != k_GlbMagic)
	{
		return MakeError("the data is not a GLB file");
	}
	const auto length = ReadU32(data, k_HeaderBytes);
	if (ReadU32(data, k_HeaderBytes + 4) != k_JsonChunk || length > data.size() - k_HeaderBytes - k_ChunkHeaderBytes)
	{
		return MakeError("the GLB file has no correct JSON chunk");
	}
	const auto* text = reinterpret_cast<const char*>(data.data() + k_HeaderBytes + k_ChunkHeaderBytes);
	const auto json = nlohmann::json::parse(text, text + length, nullptr, false);
	if (json.is_discarded() || !json.is_object())
	{
		return MakeError("the JSON chunk of the GLB file is not correct");
	}
	std::map<std::string, std::string> info;
	const auto asset = json.find("asset");
	if (asset == json.end() || !asset->is_object())
	{
		return info;
	}
	for (const auto* key : {"copyright", "generator", "version"})
	{
		if (const auto found = asset->find(key); found != asset->end() && found->is_string())
		{
			info.emplace(key, found->get<std::string>());
		}
	}
	if (const auto extras = asset->find("extras"); extras != asset->end() && extras->is_object())
	{
		for (const auto& [key, value] : extras->items())
		{
			if (value.is_string())
			{
				info.emplace("extras." + key, value.get<std::string>());
			}
		}
	}
	return info;
}

} // namespace moa::gltf
