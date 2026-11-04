/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unityfs/BundleWriter.h>

#include "Resources/ResourcesInterface.h"

using namespace moa;
using namespace entt::literals;

namespace
{
/// Add values to bytes in little-endian or big-endian order.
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
	Bytes& Text(const std::string& text)
	{
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return *this;
	}
	Bytes& CString(const std::string& text) { return Text(text).Add(uint8_t {0}); }
	Bytes& AlignedString(const std::string& text) { return Add(static_cast<uint32_t>(text.size())).Text(text).Align(); }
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

	std::vector<std::byte> data;
};

/// Make the data of a TextAsset object: the name, then the text. Unity does not pad the end of an object.
std::vector<std::byte> TextAssetObject(const std::string& name, const std::string& text)
{
	Bytes object;
	object.AlignedString(name).Add(static_cast<uint32_t>(text.size())).Text(text);
	return object.data;
}

/// Make a serialized file (format 23) that holds only TextAsset objects (class 49).
std::vector<std::byte> SerializedFileWith(const std::vector<std::vector<std::byte>>& objects)
{
	Bytes metadata;
	metadata.CString("6000.5.7f1").Add(int32_t {19}).Add(uint8_t {0});
	metadata.Add(int32_t {1}).Add(int32_t {49}).Add(uint8_t {0}).Add(int16_t {-1}).Zeros(16);
	metadata.Add(static_cast<int32_t>(objects.size()));
	uint64_t start = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		metadata.Zeros((48 + metadata.data.size() + 3) / 4 * 4 - (48 + metadata.data.size()));
		metadata.Add(static_cast<int64_t>(i + 1)).Add(start).Add(static_cast<uint32_t>(objects[i].size())).Add(int32_t {0});
		start = (start + objects[i].size() + 7) / 8 * 8;
	}
	metadata.Add(int32_t {0}).Add(int32_t {0});

	const uint64_t dataOffset = (48 + metadata.data.size() + 15) / 16 * 16;
	Bytes file;
	file.Add(uint32_t {0}, true).Add(uint32_t {0}, true).Add(uint32_t {23}, true).Add(uint32_t {0}, true);
	file.Add(uint8_t {0}).Zeros(3);
	file.Add(static_cast<uint32_t>(metadata.data.size()), true).Add(dataOffset + start, true).Add(dataOffset, true);
	file.Add(uint64_t {0}, true);
	file.data.insert(file.data.end(), metadata.data.begin(), metadata.data.end());
	file.data.resize(dataOffset);
	for (const auto& object : objects)
	{
		file.data.insert(file.data.end(), object.begin(), object.end());
		file.data.resize((file.data.size() - dataOffset + 7) / 8 * 8 + dataOffset);
	}
	file.data.resize(dataOffset + start);
	return file.data;
}

/// Make game data in memory with a `resources.assets` that holds a start map and a text that is not JSON.
std::unique_ptr<unityfs::ByteSource> MakeGameData()
{
	const auto file = SerializedFileWith({
	    TextAssetObject("seedmoa",
	                    R"({"m_version": 7, "m_buildings": [{"m_id": 1, "m_name": "Mill", "m_x": 2.0, "m_z": 3.0}]})"),
	    TextAssetObject("broken", "this is not JSON"),
	});
	const std::vector<unityfs::NodeInput> nodes {{.path = "resources.assets", .data = file}};
	auto bundle = unityfs::WriteBundle(nodes);
	EXPECT_TRUE(bundle) << bundle.GetError().message;
	return std::make_unique<unityfs::MemorySource>(std::move(*bundle));
}
} // namespace

TEST(Resources, LoadTheStartMapThroughTheCaches)
{
	resources::GameDataCache gameDataCache;
	resources::TextAssetCache textCache;
	resources::GameStateCache stateCache;

	auto gameData = resources::LoadResource(gameDataCache, "game_data"_hs, MakeGameData(), std::filesystem::path("memory"));
	ASSERT_TRUE(gameData);
	EXPECT_TRUE(gameDataCache.contains("game_data"_hs.value()));

	auto text = resources::LoadResource(textCache, "seedmoa"_hs, *gameData, resources::k_ResourcesFile, "seedmoa");
	ASSERT_TRUE(text);
	EXPECT_EQ(text->name, "seedmoa");

	auto state = resources::LoadResource(stateCache, "seedmoa"_hs, *text);
	ASSERT_TRUE(state);
	EXPECT_EQ(state->version, 7);
	ASSERT_EQ(state->buildings.size(), 1u);
	EXPECT_EQ(state->buildings[0].name, "Mill");

	// A second load gives the same resource: the cache loads each asset one time.
	auto again = resources::LoadResource(stateCache, "seedmoa"_hs, *text);
	EXPECT_EQ(again.handle().get(), state.handle().get());
}

TEST(Resources, AFailedLoadGivesAnEmptyHandleAndNoEntry)
{
	resources::GameDataCache gameDataCache;
	resources::TextAssetCache textCache;
	resources::GameStateCache stateCache;
	auto gameData = resources::LoadResource(gameDataCache, "game_data"_hs, MakeGameData(), std::filesystem::path("memory"));
	ASSERT_TRUE(gameData);

	auto missing = resources::LoadResource(textCache, "MOADistricts"_hs, *gameData, resources::k_ResourcesFile, "MOADistricts");
	EXPECT_FALSE(missing);
	EXPECT_FALSE(textCache.contains("MOADistricts"_hs.value()));

	auto brokenText = resources::LoadResource(textCache, "broken"_hs, *gameData, resources::k_ResourcesFile, "broken");
	ASSERT_TRUE(brokenText);
	auto brokenState = resources::LoadResource(stateCache, "broken"_hs, *brokenText);
	EXPECT_FALSE(brokenState);
	EXPECT_FALSE(stateCache.contains("broken"_hs.value()));

	std::vector<std::byte> notABundle(64, std::byte {'x'});
	auto noData = resources::LoadResource(gameDataCache, "bad"_hs, std::make_unique<unityfs::MemorySource>(notABundle),
	                                      std::filesystem::path("bad"));
	EXPECT_FALSE(noData);
}
