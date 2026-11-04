/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <bit>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/SerializedFile.h>

using namespace moa::unityfs;

namespace
{
/// Build bytes in little-endian or big-endian order for the test data.
class Bytes
{
public:
	template <typename T>
	Bytes& Add(T value, bool big = false)
	{
		auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		if (big)
		{
			std::ranges::reverse(bits);
		}
		data.insert(data.end(), bits.begin(), bits.end());
		return *this;
	}
	Bytes& CString(const std::string& text)
	{
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		data.push_back(std::byte {0});
		return *this;
	}
	Bytes& AlignedString(const std::string& text)
	{
		Add(static_cast<uint32_t>(text.size()));
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return Align();
	}
	Bytes& Zeros(size_t count)
	{
		data.resize(data.size() + count);
		return *this;
	}
	Bytes& Align()
	{
		data.resize((data.size() + 3) / 4 * 4);
		return *this;
	}
	Bytes& PPtr(int32_t file, int64_t path) { return Add(file).Add(path); }

	std::vector<std::byte> data;
};

/// Make a format 23 file with two types (GameObject, Transform), two objects, one external file and no scripts.
std::vector<std::byte> MakeSerializedFile(uint64_t transformStart = 40)
{
	Bytes metadata;
	metadata.CString("6000.5.7f1").Add(int32_t {19}).Add(uint8_t {0});
	metadata.Add(int32_t {2});
	metadata.Add(int32_t {1}).Add(uint8_t {0}).Add(int16_t {-1}).Zeros(16);
	metadata.Add(int32_t {4}).Add(uint8_t {0}).Add(int16_t {-1}).Zeros(16);
	metadata.Add(int32_t {2});
	const size_t objectsStart = 48 + metadata.data.size();
	metadata.Zeros((objectsStart + 3) / 4 * 4 - objectsStart);
	metadata.Add(int64_t {1}).Add(uint64_t {0}).Add(uint32_t {35}).Add(int32_t {0});
	metadata.Add(int64_t {2}).Add(transformStart).Add(uint32_t {72}).Add(int32_t {1});
	metadata.Add(int32_t {0});
	metadata.Add(int32_t {1}).CString("").Zeros(16).Add(int32_t {0}).CString("globalgamemanagers.assets");

	const uint64_t dataOffset = 4096;
	const uint64_t fileSize = dataOffset + 112;
	Bytes file;
	file.Add(uint32_t {0}, true).Add(uint32_t {0}, true).Add(uint32_t {23}, true).Add(uint32_t {0}, true);
	file.Add(uint8_t {0}).Zeros(3);
	file.Add(static_cast<uint32_t>(metadata.data.size()), true)
	    .Add(fileSize, true)
	    .Add(dataOffset, true)
	    .Add(uint64_t {0}, true);
	file.data.insert(file.data.end(), metadata.data.begin(), metadata.data.end());
	file.data.resize(dataOffset + 112);
	return file.data;
}
} // namespace

TEST(SerializedFile, ParsesTheMetadataOfFormat23)
{
	const auto data = MakeSerializedFile();
	auto end = SerializedFile::MetadataEnd(data);
	ASSERT_TRUE(end) << end.GetError().message;

	auto file = SerializedFile::Parse(data);
	ASSERT_TRUE(file) << file.GetError().message;
	EXPECT_EQ(file->GetFormat(), 23u);
	EXPECT_EQ(file->GetUnityVersion(), "6000.5.7f1");
	EXPECT_EQ(file->GetPlatform(), 19);
	EXPECT_FALSE(file->HasTypeTrees());
	EXPECT_EQ(file->GetDataOffset(), 4096u);
	ASSERT_EQ(file->GetObjects().size(), 2u);
	EXPECT_EQ(file->GetObjects()[1].classId, static_cast<int32_t>(ClassId::Transform));
	EXPECT_EQ(file->GetObjects()[1].byteStart, 40u);
	ASSERT_NE(file->FindObject(2), nullptr);
	EXPECT_EQ(file->FindObject(2)->byteSize, 72u);
	EXPECT_EQ(file->FindObject(3), nullptr);
	ASSERT_EQ(file->GetExternals().size(), 1u);
	EXPECT_EQ(file->GetExternals()[0].path, "globalgamemanagers.assets");
}

TEST(SerializedFile, RefusesBadData)
{
	auto data = MakeSerializedFile();
	auto shortFile = std::vector<std::byte>(data.begin(), data.begin() + 60);
	EXPECT_FALSE(SerializedFile::Parse(shortFile));

	// An object outside the data section.
	EXPECT_FALSE(SerializedFile::Parse(MakeSerializedFile(1'000'000)));

	// A format that the reader does not know.
	auto oldFormat = data;
	oldFormat[11] = std::byte {17};
	EXPECT_FALSE(SerializedFile::Parse(oldFormat));
}

TEST(Objects, ReadsAGameObjectWithNoPaddingAtTheEnd)
{
	// The layout of a real GameObject from level1: one component, layer 5, the name "Loading", 35 bytes.
	Bytes object;
	object.Add(int32_t {1}).PPtr(0, 150678).Add(uint32_t {5}).AlignedString("Loading").Add(uint16_t {0}).Add(uint8_t {1});
	ASSERT_EQ(object.data.size(), 35u);
	auto gameObject = ReadGameObject(object.data);
	ASSERT_TRUE(gameObject) << gameObject.GetError().message;
	EXPECT_EQ(gameObject->name, "Loading");
	EXPECT_EQ(gameObject->layer, 5u);
	ASSERT_EQ(gameObject->components.size(), 1u);
	EXPECT_EQ(gameObject->components[0].pathId, 150678);
	EXPECT_TRUE(gameObject->active);
}

TEST(Objects, RefusesAGameObjectWithBytesLeft)
{
	Bytes object;
	object.Add(int32_t {0}).Add(uint32_t {0}).AlignedString("A").Add(uint16_t {0}).Add(uint8_t {1}).Zeros(8);
	EXPECT_FALSE(ReadGameObject(object.data));
}

TEST(Objects, ReadsATransform)
{
	Bytes object;
	object.PPtr(0, 7);
	object.Add(0.0f).Add(0.0f).Add(0.0f).Add(1.0f);
	object.Add(1.5f).Add(2.5f).Add(-3.5f);
	object.Add(1.0f).Add(1.0f).Add(1.0f);
	object.Add(int32_t {2}).PPtr(0, 8).PPtr(0, 9);
	object.PPtr(0, 0);
	auto transform = ReadTransform(object.data);
	ASSERT_TRUE(transform) << transform.GetError().message;
	EXPECT_EQ(transform->gameObject.pathId, 7);
	EXPECT_FLOAT_EQ(transform->position[2], -3.5f);
	ASSERT_EQ(transform->children.size(), 2u);
	EXPECT_EQ(transform->children[1].pathId, 9);
	EXPECT_TRUE(transform->parent.IsNull());
}

TEST(Objects, ReadsAMonoBehaviourHeader)
{
	Bytes object;
	object.PPtr(0, 3).Add(uint8_t {1}).Align().PPtr(2, 44).AlignedString("Manager").Add(int32_t {99});
	auto header = ReadMonoBehaviourHeader(object.data);
	ASSERT_TRUE(header) << header.GetError().message;
	EXPECT_TRUE(header->enabled);
	EXPECT_EQ(header->script.fileId, 2);
	EXPECT_EQ(header->script.pathId, 44);
	EXPECT_EQ(header->name, "Manager");
	EXPECT_EQ(header->scriptDataOffset, object.data.size() - 4);
}
