/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstring>

#include <array>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unitymesh/PrefabTree.h>

using namespace moa;

namespace
{

/// Writes the bytes of a serialized object, as Unity writes them on a little-endian platform.
class Bytes
{
public:
	template <typename T>
	Bytes& Put(T value)
	{
		const auto at = _data.size();
		_data.resize(at + sizeof(T));
		std::memcpy(_data.data() + at, &value, sizeof(T));
		return *this;
	}

	Bytes& PPtr(int32_t fileId, int64_t pathId) { return Put(fileId).Put(pathId); }

	Bytes& Align()
	{
		_data.resize((_data.size() + 3) / 4 * 4);
		return *this;
	}

	Bytes& Text(const std::string& text)
	{
		Put(static_cast<int32_t>(text.size()));
		for (const char c : text)
		{
			Put(c);
		}
		return Align();
	}

	[[nodiscard]] std::vector<std::byte> Data() const { return _data; }

private:
	std::vector<std::byte> _data;
};

Bytes GameObject(const std::vector<int64_t>& components, const std::string& name, bool active = true)
{
	Bytes bytes;
	bytes.Put(static_cast<int32_t>(components.size()));
	for (const auto component : components)
	{
		bytes.PPtr(0, component);
	}
	bytes.Put(uint32_t {9}).Text(name).Put(uint16_t {0}).Put(static_cast<uint8_t>(active ? 1 : 0)).Align();
	return bytes;
}

Bytes Transform(int64_t gameObject, std::array<float, 3> position, const std::vector<int64_t>& children, int64_t parent)
{
	Bytes bytes;
	bytes.PPtr(0, gameObject).Put(0.0f).Put(0.0f).Put(0.0f).Put(1.0f);
	bytes.Put(position[0]).Put(position[1]).Put(position[2]).Put(1.0f).Put(1.0f).Put(1.0f);
	bytes.Put(static_cast<int32_t>(children.size()));
	for (const auto child : children)
	{
		bytes.PPtr(0, child);
	}
	return bytes.PPtr(0, parent);
}

Bytes MonoBehaviour(int64_t gameObject, int32_t scriptFile, int64_t script)
{
	Bytes bytes;
	bytes.PPtr(0, gameObject).Put(uint8_t {1}).Align().PPtr(scriptFile, script).Text("");
	return bytes;
}

/// A fake serialized file: objects by path identifier.
struct FakeFile
{
	std::map<int64_t, unitymesh::PrefabObject> objects;

	void Add(int64_t pathId, int32_t classId, const Bytes& bytes) { objects[pathId] = {classId, bytes.Data()}; }

	[[nodiscard]] unitymesh::PrefabObjectReader Reader() const
	{
		return [this](const unityfs::PPtr& pointer) -> Result<unitymesh::PrefabObject> {
			const auto found = objects.find(pointer.pathId);
			if (pointer.fileId != 0 || found == objects.end())
			{
				return MakeError("no object {}", pointer.pathId);
			}
			return found->second;
		};
	}
};

const unitymesh::ScriptNameReader k_Scripts = [](const unityfs::PPtr& script) -> std::string {
	return script.fileId == 1 && script.pathId == 500 ? "NGDecoration" : "";
};

/// A decoration prefab: a root with a script and a box collider, and a child with a mesh and a mesh collider.
FakeFile Decoration()
{
	FakeFile file;
	file.Add(1, 1, GameObject({2, 3, 4}, "MA_Barrel"));
	file.Add(2, 4, Transform(1, {0, 0, 0}, {12}, 0));
	file.Add(3, 114, MonoBehaviour(1, 1, 500));
	file.Add(4, 65, Bytes().PPtr(0, 1));
	file.Add(11, 1, GameObject({12, 13, 14, 15}, "Visual", false));
	file.Add(12, 4, Transform(11, {0, 0.5f, 0}, {}, 2));
	file.Add(13, 33, Bytes().PPtr(0, 11));
	file.Add(14, 23, Bytes().PPtr(0, 11));
	file.Add(15, 64, Bytes().PPtr(0, 11));
	return file;
}

} // namespace

TEST(PrefabTree, ReadsTheGameObjectsAndTheClassOfEachComponent)
{
	const auto file = Decoration();
	auto tree = unitymesh::ReadPrefabTree(1, file.Reader(), k_Scripts);
	ASSERT_TRUE(tree) << tree.GetError().message;
	EXPECT_EQ(tree->name, "MA_Barrel");
	EXPECT_TRUE(tree->active);
	EXPECT_EQ(tree->layer, 9u);
	ASSERT_EQ(tree->components.size(), 3u);
	EXPECT_EQ(tree->components[0].classId, 4);
	EXPECT_EQ(tree->components[1].classId, 114);
	EXPECT_EQ(tree->components[1].script, "NGDecoration");
	EXPECT_EQ(tree->components[2].classId, 65);

	ASSERT_EQ(tree->children.size(), 1u);
	const auto& visual = tree->children[0];
	EXPECT_EQ(visual.name, "Visual");
	EXPECT_FALSE(visual.active);
	EXPECT_FLOAT_EQ(visual.position[1], 0.5f);
	ASSERT_EQ(visual.components.size(), 4u);
	EXPECT_EQ(unitymesh::UnityClassName(visual.components[1].classId), "MeshFilter");
	EXPECT_EQ(unitymesh::UnityClassName(visual.components[2].classId), "MeshRenderer");
	EXPECT_EQ(unitymesh::UnityClassName(visual.components[3].classId), "MeshCollider");
	EXPECT_EQ(tree->Count(), 2u);
}

TEST(PrefabTree, GivesAnErrorForAMissingChild)
{
	auto file = Decoration();
	file.objects.erase(12);
	auto tree = unitymesh::ReadPrefabTree(1, file.Reader(), k_Scripts);
	ASSERT_FALSE(tree);
	EXPECT_NE(tree.GetError().message.find("child 12"), std::string::npos) << tree.GetError().message;
}

TEST(PrefabTree, StopsAtTheLimitOfGameObjects)
{
	// The child Transform points back to the root GameObject: a loop.
	FakeFile file;
	file.Add(1, 1, GameObject({2}, "Loop"));
	file.Add(2, 4, Transform(1, {0, 0, 0}, {2}, 0));
	auto tree = unitymesh::ReadPrefabTree(1, file.Reader(), k_Scripts, 16);
	ASSERT_FALSE(tree);
	EXPECT_NE(tree.GetError().message.find("more than 16"), std::string::npos) << tree.GetError().message;
}

TEST(PrefabTree, RefusesAnObjectThatIsNotAGameObject)
{
	const auto file = Decoration();
	auto tree = unitymesh::ReadPrefabTree(2, file.Reader(), k_Scripts);
	ASSERT_FALSE(tree);
	EXPECT_TRUE(unitymesh::UnityClassName(9999).empty());
}
