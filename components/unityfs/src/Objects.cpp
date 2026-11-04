/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/unityfs/Objects.h"

#include <algorithm>

namespace moa::unityfs
{

namespace
{
constexpr int32_t k_MaxElements = 10'000'000;

/// Return an error if the reader failed, or if bytes are left when the class must use all of them.
[[nodiscard]] Result<void> CheckEnd(const BinaryReader& reader, const char* className, bool complete)
{
	if (reader.Failed())
	{
		return MakeError("the {} data is shorter than the layout", className);
	}
	if (complete && reader.Remaining() != 0)
	{
		return MakeError("the {} layout leaves {} of {} bytes", className, reader.Remaining(), reader.Size());
	}
	return {};
}

[[nodiscard]] std::vector<PPtr> ReadPPtrArray(BinaryReader& reader)
{
	const auto count = reader.Read<int32_t>();
	std::vector<PPtr> items;
	if (count < 0 || count > k_MaxElements || static_cast<size_t>(count) > reader.Remaining() / 12)
	{
		reader.Seek(reader.Size() + 1); // Mark the reader as failed.
		return items;
	}
	items.reserve(static_cast<size_t>(count));
	for (int32_t i = 0; i < count; ++i)
	{
		items.push_back(ReadPPtr(reader));
	}
	return items;
}

/// Move to the next multiple of 4 bytes. Unity does not pad the end of an object, so the padding can stop at the
/// end of the data.
void AlignInObject(BinaryReader& reader)
{
	const auto aligned = (reader.Position() + 3) / 4 * 4;
	reader.Seek(std::min(aligned, reader.Size()));
}

template <size_t N>
void ReadFloats(BinaryReader& reader, std::array<float, N>& out)
{
	for (auto& value : out)
	{
		value = reader.Read<float>();
	}
}
} // namespace

PPtr ReadPPtr(BinaryReader& reader)
{
	PPtr pointer;
	pointer.fileId = reader.Read<int32_t>();
	pointer.pathId = reader.Read<int64_t>();
	return pointer;
}

std::string ReadAlignedString(BinaryReader& reader)
{
	auto text = reader.ReadSizedString();
	AlignInObject(reader);
	return text;
}

Result<GameObject> ReadGameObject(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	GameObject object;
	object.components = ReadPPtrArray(reader);
	object.layer = reader.Read<uint32_t>();
	object.name = ReadAlignedString(reader);
	object.tag = reader.Read<uint16_t>();
	object.active = reader.Read<uint8_t>() != 0;
	AlignInObject(reader);
	if (auto end = CheckEnd(reader, "GameObject", true); !end)
	{
		return end.GetError();
	}
	return object;
}

Result<Transform> ReadTransform(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	Transform transform;
	transform.gameObject = ReadPPtr(reader);
	ReadFloats(reader, transform.rotation);
	ReadFloats(reader, transform.position);
	ReadFloats(reader, transform.scale);
	transform.children = ReadPPtrArray(reader);
	transform.parent = ReadPPtr(reader);
	if (auto end = CheckEnd(reader, "Transform", true); !end)
	{
		return end.GetError();
	}
	return transform;
}

Result<MonoScript> ReadMonoScript(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	MonoScript script;
	script.name = ReadAlignedString(reader);
	script.executionOrder = reader.Read<int32_t>();
	reader.Skip(16); // The hash of the properties.
	script.className = ReadAlignedString(reader);
	script.space = ReadAlignedString(reader);
	script.assembly = ReadAlignedString(reader);
	if (auto end = CheckEnd(reader, "MonoScript", true); !end)
	{
		return end.GetError();
	}
	return script;
}

Result<MonoBehaviourHeader> ReadMonoBehaviourHeader(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	MonoBehaviourHeader header;
	header.gameObject = ReadPPtr(reader);
	header.enabled = reader.Read<uint8_t>() != 0;
	AlignInObject(reader);
	header.script = ReadPPtr(reader);
	header.name = ReadAlignedString(reader);
	header.scriptDataOffset = reader.Position();
	if (auto end = CheckEnd(reader, "MonoBehaviour", false); !end)
	{
		return end.GetError();
	}
	return header;
}

Result<TextAsset> ReadTextAsset(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	TextAsset asset;
	asset.name = ReadAlignedString(reader);
	const auto length = reader.Read<uint32_t>();
	const auto bytes = reader.ReadBytes(length);
	asset.bytes.assign(bytes.begin(), bytes.end());
	AlignInObject(reader);
	if (auto end = CheckEnd(reader, "TextAsset", true); !end)
	{
		return end.GetError();
	}
	return asset;
}

Result<std::vector<ResourceEntry>> ReadResourceContainer(std::span<const std::byte> data)
{
	BinaryReader reader(data);
	const auto count = reader.Read<int32_t>();
	// Each entry has at least a length, no text and a PPtr.
	if (count < 0 || count > k_MaxElements || static_cast<size_t>(count) > reader.Remaining() / 16)
	{
		return MakeError("the ResourceManager has {} entries", count);
	}
	std::vector<ResourceEntry> entries;
	entries.reserve(static_cast<size_t>(count));
	for (int32_t i = 0; i < count && !reader.Failed(); ++i)
	{
		auto path = ReadAlignedString(reader);
		entries.push_back({.path = std::move(path), .object = ReadPPtr(reader)});
	}
	if (auto end = CheckEnd(reader, "ResourceManager", false); !end)
	{
		return end.GetError();
	}
	return entries;
}

} // namespace moa::unityfs
