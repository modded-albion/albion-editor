/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unitymesh/UnityMaterial.h"

#include <algorithm>

#include <moa/common/BinaryReader.h>
#include <moa/unityfs/Objects.h>

namespace moa::unitymesh
{

namespace
{
constexpr int32_t k_MeshRendererClassId = 23;
constexpr int32_t k_SkinnedMeshRendererClassId = 137;
// The Renderer fields between the GameObject and the material list have a fixed size in Unity 6000.5: flags, the
// rendering layer mask, the priority, the lightmap indexes and the two lightmap scale and offset vectors.
constexpr size_t k_RendererFieldsBeforeMaterials = 68;
// The Renderer fields after the static batch information have a fixed size: three PPtrs, the sorting layer, the
// sorting order and one more value.
constexpr size_t k_RendererFieldsAfterBatch = 48;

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

/// Read a count, and make the reader fail if the count cannot fit in the bytes that are left.
[[nodiscard]] size_t ReadCount(BinaryReader& reader, size_t minimumItemSize)
{
	const auto count = reader.Read<int32_t>();
	if (count < 0 || static_cast<size_t>(count) > reader.Remaining() / std::max<size_t>(minimumItemSize, 1))
	{
		reader.Seek(reader.Size() + 1);
		return 0;
	}
	return static_cast<size_t>(count);
}

[[nodiscard]] Result<void> CheckEnd(const BinaryReader& reader, const char* className)
{
	if (reader.Failed())
	{
		return MakeError("the {} data is shorter than the layout", className);
	}
	if (reader.Remaining() != 0)
	{
		return MakeError("the {} layout leaves {} of {} bytes", className, reader.Remaining(), reader.Size());
	}
	return {};
}

template <typename Pairs>
[[nodiscard]] auto FindValue(const Pairs& pairs, std::string_view name)
    -> std::optional<typename Pairs::value_type::second_type>
{
	const auto it = std::ranges::find(pairs, name, &Pairs::value_type::first);
	if (it == pairs.end())
	{
		return std::nullopt;
	}
	return it->second;
}
} // namespace

const TextureProperty* MaterialAsset::Texture(std::string_view property) const
{
	const auto it = std::ranges::find(textures, property, &TextureProperty::name);
	return it == textures.end() || it->texture.IsNull() ? nullptr : &*it;
}

std::optional<float> MaterialAsset::Float(std::string_view property) const
{
	return FindValue(floats, property);
}

std::optional<std::array<float, 4>> MaterialAsset::Colour(std::string_view property) const
{
	return FindValue(colours, property);
}

bool MaterialAsset::HasKeyword(std::string_view keyword) const
{
	return std::ranges::find(keywords, keyword) != keywords.end();
}

Result<MaterialAsset> ReadMaterialAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	MaterialAsset asset;
	asset.name = ReadString(reader);
	asset.shader = unityfs::ReadPPtr(reader);
	for (auto list = 0; list < 2; ++list) // The valid keywords, then the keywords that the shader does not know.
	{
		const auto count = ReadCount(reader, 4);
		for (size_t i = 0; i < count; ++i)
		{
			asset.keywords.push_back(ReadString(reader));
		}
	}
	reader.Skip(4); // The lightmap flags.
	reader.Skip(4); // Instancing and global illumination flags, and padding.
	asset.renderQueue = reader.Read<int32_t>();
	const auto tagCount = ReadCount(reader, 8);
	for (size_t i = 0; i < tagCount; ++i)
	{
		auto key = ReadString(reader);
		asset.tags.emplace_back(std::move(key), ReadString(reader));
	}
	const auto disabledPassCount = ReadCount(reader, 4);
	for (size_t i = 0; i < disabledPassCount; ++i)
	{
		static_cast<void>(ReadString(reader));
	}

	const auto textureCount = ReadCount(reader, 32);
	for (size_t i = 0; i < textureCount; ++i)
	{
		TextureProperty property;
		property.name = ReadString(reader);
		property.texture = unityfs::ReadPPtr(reader);
		property.scale = {reader.Read<float>(), reader.Read<float>()};
		property.offset = {reader.Read<float>(), reader.Read<float>()};
		asset.textures.push_back(std::move(property));
	}
	const auto intCount = ReadCount(reader, 8);
	for (size_t i = 0; i < intCount; ++i)
	{
		auto key = ReadString(reader);
		asset.ints.emplace_back(std::move(key), reader.Read<int32_t>());
	}
	const auto floatCount = ReadCount(reader, 8);
	for (size_t i = 0; i < floatCount; ++i)
	{
		auto key = ReadString(reader);
		asset.floats.emplace_back(std::move(key), reader.Read<float>());
	}
	const auto colourCount = ReadCount(reader, 20);
	for (size_t i = 0; i < colourCount; ++i)
	{
		auto key = ReadString(reader);
		std::array<float, 4> colour {};
		for (auto& value : colour)
		{
			value = reader.Read<float>();
		}
		asset.colours.emplace_back(std::move(key), colour);
	}
	const auto stackCount = ReadCount(reader, 8); // Texture stacks: two names each.
	for (size_t i = 0; i < stackCount; ++i)
	{
		static_cast<void>(ReadString(reader));
		static_cast<void>(ReadString(reader));
	}

	if (auto end = CheckEnd(reader, "Material"); !end)
	{
		return end.GetError();
	}
	return asset;
}

Result<MeshFilterAsset> ReadMeshFilter(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	MeshFilterAsset filter;
	filter.gameObject = unityfs::ReadPPtr(reader);
	filter.mesh = unityfs::ReadPPtr(reader);
	if (auto end = CheckEnd(reader, "MeshFilter"); !end)
	{
		return end.GetError();
	}
	return filter;
}

Result<RendererAsset> ReadRenderer(int32_t classId, std::span<const std::byte> data)
{
	if (classId != k_MeshRendererClassId && classId != k_SkinnedMeshRendererClassId)
	{
		return MakeError("the class {} is not a MeshRenderer or a SkinnedMeshRenderer", classId);
	}
	BinaryReader reader(data);
	RendererAsset renderer;
	renderer.gameObject = unityfs::ReadPPtr(reader);
	renderer.enabled = reader.Read<uint8_t>() != 0;
	reader.Skip(k_RendererFieldsBeforeMaterials - 1);
	const auto materialCount = ReadCount(reader, 12);
	for (size_t i = 0; i < materialCount; ++i)
	{
		renderer.materials.push_back(unityfs::ReadPPtr(reader));
	}
	renderer.staticBatchFirst = reader.Read<uint16_t>();
	renderer.staticBatchCount = reader.Read<uint16_t>();
	reader.Skip(k_RendererFieldsAfterBatch);

	if (classId == k_MeshRendererClassId)
	{
		reader.Skip(2 * 12); // The extra vertex streams and the Enlighten vertex stream.
	}
	else
	{
		renderer.skinned = true;
		reader.Skip(4 + 4); // The quality, two flags and padding.
		renderer.skinnedMesh = unityfs::ReadPPtr(reader);
		renderer.boneCount = ReadCount(reader, 12);
		reader.Skip(renderer.boneCount * 12);
		const auto weightCount = ReadCount(reader, 4);
		reader.Skip(weightCount * 4);
		reader.Skip(12 + 24 + 4); // The root bone, the bounds, the dirty flag and padding.
	}

	if (auto end = CheckEnd(reader, classId == k_MeshRendererClassId ? "MeshRenderer" : "SkinnedMeshRenderer"); !end)
	{
		return end.GetError();
	}
	return renderer;
}

} // namespace moa::unitymesh
