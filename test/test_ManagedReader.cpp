/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <array>
#include <bit>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/managed/MonoBehaviourReader.h>
#include <moa/managed/TypeDatabase.h>

using namespace moa::managed;

namespace
{
/// Build little-endian object data for the tests.
class Bytes
{
public:
	template <typename T>
	Bytes& Add(T value)
	{
		const auto bits = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
		data.insert(data.end(), bits.begin(), bits.end());
		return *this;
	}
	Bytes& String(const std::string& text)
	{
		Add(static_cast<int32_t>(text.size()));
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return Align();
	}
	Bytes& Align()
	{
		data.resize((data.size() + 3) / 4 * 4);
		return *this;
	}
	Bytes& PPtr(int32_t file, int64_t path) { return Add(file).Add(path); }

	std::vector<std::byte> data;
};

FieldInfo Field(std::string name, std::string type, bool serialized = true)
{
	return {.name = std::move(name),
	        .type = std::move(type),
	        .isStatic = false,
	        .serialized = serialized,
	        .serializeReference = false};
}

constexpr int32_t k_SerializableClass = type_flags::k_Serializable;

/// A type list with the base classes that the reader stops at, and the test types.
TypeDatabase MakeTypes()
{
	TypeDatabase types;
	types.Add({.fullName = "UnityEngine.Object", .parent = "System.Object"});
	types.Add({.fullName = "UnityEngine.Component", .parent = "UnityEngine.Object"});
	types.Add({.fullName = "UnityEngine.Behaviour", .parent = "UnityEngine.Component"});
	types.Add({.fullName = "UnityEngine.MonoBehaviour", .parent = "UnityEngine.Behaviour"});
	types.Add({.fullName = "UnityEngine.Material", .parent = "UnityEngine.Object"});
	types.Add({.fullName = "Kind",
	           .parent = "System.Enum",
	           .valueType = true,
	           .isEnum = true,
	           .fields = {Field("value__", "System.Byte")}});
	types.Add({.fullName = "Pair",
	           .parent = "System.ValueType",
	           .flags = k_SerializableClass,
	           .valueType = true,
	           .fields = {Field("a", "System.Int32"), Field("b", "System.Single")}});
	types.Add({.fullName = "Hidden", .parent = "System.Object", .fields = {Field("x", "System.Int32")}});
	types.Add({.fullName = "Holder`1",
	           .parent = "System.Object",
	           .flags = k_SerializableClass,
	           .fields = {Field("value", "T"), Field("values", "System.Collections.Generic.List<T>")}});
	return types;
}

moa::Result<nlohmann::json> Read(const TypeDatabase& types, const TypeInfo& script, const std::vector<std::byte>& data)
{
	auto all = types;
	all.Add(script);
	return ReadScriptFields(data, 0, all, script.fullName);
}
} // namespace

TEST(ManagedReader, AlignsSmallFieldsButNotArrayElements)
{
	const TypeInfo script {.fullName = "Script",
	                       .parent = "UnityEngine.MonoBehaviour",
	                       .fields = {Field("flag", "System.Boolean"), Field("count", "System.Int32"),
	                                  Field("bytes", "System.Byte[]"), Field("kind", "Kind"), Field("name", "System.String")}};
	Bytes data;
	data.Add(uint8_t {1}).Align().Add(int32_t {7});
	data.Add(int32_t {3}).Add(uint8_t {1}).Add(uint8_t {2}).Add(uint8_t {3}).Align();
	data.Add(uint8_t {2}).Align();
	data.String("abc");
	auto fields = Read(MakeTypes(), script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["flag"], true);
	EXPECT_EQ((*fields)["count"], 7);
	EXPECT_EQ((*fields)["bytes"].size(), 3u);
	EXPECT_EQ((*fields)["kind"], 2);
	EXPECT_EQ((*fields)["name"], "abc");
}

TEST(ManagedReader, ReadsStructsListsAndObjectReferences)
{
	const TypeInfo script {.fullName = "Script",
	                       .parent = "UnityEngine.MonoBehaviour",
	                       .fields = {Field("pairs", "System.Collections.Generic.List<Pair>"),
	                                  Field("material", "UnityEngine.Material"), Field("hidden", "Hidden"),
	                                  Field("notSerialized", "System.Int32", false)}};
	Bytes data;
	data.Add(int32_t {2}).Add(int32_t {1}).Add(1.5f).Add(int32_t {2}).Add(2.5f);
	data.PPtr(2, 99);
	auto fields = Read(MakeTypes(), script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["pairs"][1]["a"], 2);
	EXPECT_EQ((*fields)["material"]["fileId"], 2);
	EXPECT_EQ((*fields)["material"]["pathId"], 99);
	// A class with no [Serializable] attribute and a field that is not serialized take no bytes.
	EXPECT_FALSE(fields->contains("hidden"));
	EXPECT_FALSE(fields->contains("notSerialized"));
}

TEST(ManagedReader, ReadsBaseClassFieldsFirst)
{
	auto types = MakeTypes();
	types.Add({.fullName = "Base", .parent = "UnityEngine.MonoBehaviour", .fields = {Field("first", "System.Int32")}});
	const TypeInfo script {.fullName = "Script", .parent = "Base", .fields = {Field("second", "System.Single")}};
	Bytes data;
	data.Add(int32_t {5}).Add(0.25f);
	auto fields = Read(types, script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["first"], 5);
	EXPECT_FLOAT_EQ((*fields)["second"].get<float>(), 0.25f);
}

TEST(ManagedReader, PairsGenericParametersWithArguments)
{
	const TypeInfo script {
	    .fullName = "Script", .parent = "UnityEngine.MonoBehaviour", .fields = {Field("holder", "Holder<System.Int32>")}};
	Bytes data;
	data.Add(int32_t {4}).Add(int32_t {2}).Add(int32_t {8}).Add(int32_t {9});
	auto fields = Read(MakeTypes(), script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["holder"]["value"], 4);
	EXPECT_EQ((*fields)["holder"]["values"][1], 9);
}

TEST(ManagedReader, ReadsAGradientOf164Bytes)
{
	const TypeInfo script {.fullName = "Script",
	                       .parent = "UnityEngine.MonoBehaviour",
	                       .fields = {Field("colours", "UnityEngine.Gradient"), Field("after", "System.Int32")}};
	Bytes data;
	for (int i = 0; i < 32; ++i)
	{
		data.Add(1.0f);
	}
	for (int i = 0; i < 16; ++i)
	{
		data.Add(uint16_t {0});
	}
	data.Add(uint8_t {0}).Add(uint8_t {0xff}).Add(uint8_t {5}).Add(uint8_t {2});
	data.Add(int32_t {42});
	ASSERT_EQ(data.data.size(), 168u);
	auto fields = Read(MakeTypes(), script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["colours"]["colourKeys"], 5);
	EXPECT_EQ((*fields)["after"], 42);
}

TEST(ManagedReader, ReadsTheReferenceRegistryWhenATypeCanHoldAReference)
{
	auto types = MakeTypes();
	auto withReference = TypeInfo {.fullName = "Node", .parent = "System.Object", .flags = k_SerializableClass};
	auto reference = Field("next", "System.Object");
	reference.serializeReference = true;
	withReference.fields.push_back(reference);
	types.Add(withReference);
	// The list is empty, so no reference id is read, but Unity still writes the registry: version 2, no objects.
	const TypeInfo script {.fullName = "Script",
	                       .parent = "UnityEngine.MonoBehaviour",
	                       .fields = {Field("nodes", "System.Collections.Generic.List<Node>")}};
	Bytes data;
	data.Add(int32_t {0}).Add(int32_t {2}).Add(int32_t {0});
	auto fields = Read(types, script, data.data);
	ASSERT_TRUE(fields) << fields.GetError().message;
	EXPECT_EQ((*fields)["references"]["version"], 2);
}

TEST(ManagedReader, RefusesDataWithBytesLeftOrMissing)
{
	const TypeInfo script {
	    .fullName = "Script", .parent = "UnityEngine.MonoBehaviour", .fields = {Field("count", "System.Int32")}};
	Bytes extra;
	extra.Add(int32_t {1}).Add(int32_t {2});
	EXPECT_FALSE(Read(MakeTypes(), script, extra.data));
	Bytes missing;
	missing.Add(uint16_t {1});
	EXPECT_FALSE(Read(MakeTypes(), script, missing.data));
}

TEST(ManagedReader, LoadsTheTypeListOfTheDump)
{
	std::istringstream lines(
	    R"({"fullName":"A/B","parent":"System.Object","flags":8192,"valueType":false,"enum":false,"fields":[{"name":"x","type":"System.Int32","static":false,"serialized":true}]})"
	    "\n");
	auto types = TypeDatabase::Load(lines);
	ASSERT_TRUE(types) << types.GetError().message;
	ASSERT_NE(types->Find("A.B"), nullptr);
	EXPECT_EQ(types->Find("A/B")->fields.size(), 1u);
	EXPECT_EQ(types->Find("A.C"), nullptr);
}
