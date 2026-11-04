/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cstddef>
#include <cstdint>

#include <array>
#include <bit>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <moa/unitymesh/UnityMaterial.h>
#include <moa/unitymesh/UnityModel.h>
#include <moa/unitymesh/UnityTexture.h>

using namespace moa::unitymesh;

namespace
{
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
	Bytes& String(const std::string& text)
	{
		Add(static_cast<uint32_t>(text.size()));
		for (const auto c : text)
		{
			data.push_back(static_cast<std::byte>(c));
		}
		return Align();
	}
	Bytes& PPtr(int32_t file, int64_t path) { return Add(file).Add(path); }

	std::vector<std::byte> data;
};

/// A Texture2D object in the layout of Unity 6000.5, with the image data in the object.
std::vector<std::byte> MakeTexture(int32_t width, int32_t height, int32_t format, int32_t mips, int32_t usage,
                                   const std::vector<std::byte>& image)
{
	Bytes b;
	b.String("Test").Zeros(4).Add(width).Add(height).Add(static_cast<uint32_t>(image.size())).Add(int32_t {0});
	b.Add(format).Add(mips).Add(uint8_t {1}).Zeros(3).String("").Zeros(4).Add(int32_t {0});
	b.Add(int32_t {1}).Add(int32_t {2});                                                              // Image count, dimension.
	b.Add(int32_t {1}).Add(int32_t {1}).Add(0.0f).Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0}); // Sampler.
	b.Add(usage).Add(int32_t {1});                                                                    // Usage, colour space.
	b.Add(uint32_t {0});                                                                              // Platform data.
	b.Add(static_cast<uint32_t>(image.size()));
	b.data.insert(b.data.end(), image.begin(), image.end());
	b.Align();
	b.Add(uint64_t {0}).Add(uint32_t {0}).String(""); // No stream data.
	return b.data;
}

std::vector<std::byte> Rgba(std::initializer_list<uint8_t> values)
{
	std::vector<std::byte> bytes;
	for (const auto value : values)
	{
		bytes.push_back(static_cast<std::byte>(value));
	}
	return bytes;
}
} // namespace

TEST(UnityTexture, ReadsATexture2D)
{
	const auto image = Rgba({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16});
	auto asset = ReadTextureAsset(MakeTexture(2, 2, 4, 1, 0, image));
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_EQ(asset->name, "Test");
	EXPECT_EQ(asset->width, 2);
	EXPECT_EQ(asset->format, static_cast<int32_t>(TextureFormat::RGBA32));
	EXPECT_EQ(asset->imageData, image);
	EXPECT_EQ(asset->streamData.size, 0u);
}

TEST(UnityTexture, RefusesATextureWithBytesLeft)
{
	auto bytes = MakeTexture(2, 2, 4, 1, 0, Rgba({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}));
	bytes.resize(bytes.size() + 8);
	EXPECT_FALSE(ReadTextureAsset(bytes));
}

TEST(UnityTexture, DecodeTurnsTheRowsOver)
{
	// Unity keeps the bottom row first: the bottom row is red and the top row is blue.
	const auto bytes = Rgba({255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255});
	auto image = DecodeMip(static_cast<int32_t>(TextureFormat::RGBA32), 2, 2, bytes);
	ASSERT_TRUE(image) << image.GetError().message;
	EXPECT_EQ(image->pixels[0], 0); // The first row of the result is the top row: blue.
	EXPECT_EQ(image->pixels[2], 255);
	EXPECT_EQ(image->pixels[8], 255); // The last row is red.
}

TEST(UnityTexture, DecodesABc1Block)
{
	// One BC1 block: colour 0 is red (RGB565 0xF800), colour 1 is blue (0x001F), and every pixel uses colour 0.
	const auto block = Rgba({0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0});
	auto image = DecodeMip(static_cast<int32_t>(TextureFormat::DXT1), 4, 4, block);
	ASSERT_TRUE(image) << image.GetError().message;
	ASSERT_EQ(image->pixels.size(), 4u * 4u * 4u);
	for (size_t i = 0; i < image->pixels.size(); i += 4)
	{
		EXPECT_EQ(image->pixels[i + 0], 255) << i;
		EXPECT_EQ(image->pixels[i + 1], 0) << i;
		EXPECT_EQ(image->pixels[i + 2], 0) << i;
		EXPECT_EQ(image->pixels[i + 3], 255) << i;
	}
}

TEST(UnityTexture, ChoosesTheLargestMipThatFits)
{
	TextureAsset asset;
	asset.width = 64;
	asset.height = 32;
	asset.format = static_cast<int32_t>(TextureFormat::RGBA32);
	asset.mipCount = 4;
	asset.imageCount = 1;
	asset.completeImageSize = (64 * 32 + 32 * 16 + 16 * 8 + 8 * 4) * 4;
	auto mip = ChooseMip(asset, 16);
	ASSERT_TRUE(mip) << mip.GetError().message;
	EXPECT_EQ(mip->level, 2u);
	EXPECT_EQ(mip->width, 16u);
	EXPECT_EQ(mip->height, 8u);
	EXPECT_EQ(mip->offset, static_cast<size_t>((64 * 32 + 32 * 16) * 4));
	EXPECT_EQ(mip->size, static_cast<size_t>(16 * 8 * 4));

	asset.width = 0; // A dynamic font texture has no image.
	EXPECT_FALSE(ChooseMip(asset, 0));
}

TEST(UnityTexture, ReconstructsNormalMaps)
{
	moa::mesh::Image dxt5nm {.name = "n", .width = 1, .height = 1, .pixels = {255, 128, 0, 128}}; // X in A.
	ReconstructNormalMap(dxt5nm, true);
	EXPECT_NEAR(dxt5nm.pixels[0], 128, 1);
	EXPECT_NEAR(dxt5nm.pixels[1], 128, 1);
	EXPECT_EQ(dxt5nm.pixels[2], 255);
	EXPECT_EQ(dxt5nm.pixels[3], 255);

	// A plain map keeps X in R; its alpha holds other data and must not change X.
	moa::mesh::Image plain {.name = "n", .width = 1, .height = 1, .pixels = {128, 128, 255, 0}};
	ReconstructNormalMap(plain, false);
	EXPECT_NEAR(plain.pixels[0], 128, 1);
	EXPECT_EQ(plain.pixels[2], 255);
}

TEST(UnityTexture, MakesOcclusionRoughnessMetallicFromAMaskMap)
{
	moa::mesh::Image mask {.name = "m", .width = 1, .height = 1, .pixels = {200, 50, 7, 255}}; // Metal, AO, -, smooth.
	const auto orm = MaskToOcclusionRoughnessMetallic(mask);
	EXPECT_EQ(orm.pixels[0], 50);  // Occlusion.
	EXPECT_EQ(orm.pixels[1], 0);   // Roughness = 1 - smoothness.
	EXPECT_EQ(orm.pixels[2], 200); // Metallic.
}

TEST(UnityMaterial, ReadsAndMapsAMaterial)
{
	Bytes b;
	b.String("Stone").PPtr(3, 14);
	b.Add(int32_t {1}).String("_ALPHATEST_ON").Add(int32_t {0}); // Valid and other keywords.
	b.Add(uint32_t {4}).Zeros(4).Add(int32_t {-1});              // Lightmap flags, flags, render queue.
	b.Add(int32_t {0}).Add(int32_t {0});                         // Tags, disabled passes.
	b.Add(int32_t {2});
	b.String("_BaseMap").PPtr(0, 77).Add(2.0f).Add(2.0f).Add(0.5f).Add(0.0f);
	b.String("_MaskMap").PPtr(0, 78).Add(1.0f).Add(1.0f).Add(0.0f).Add(0.0f);
	b.Add(int32_t {0});                                                              // Ints.
	b.Add(int32_t {2}).String("_Cutoff").Add(0.25f).String("_CullMode").Add(0.0f);   // Floats.
	b.Add(int32_t {1}).String("_BaseColor").Add(0.5f).Add(1.0f).Add(0.0f).Add(0.8f); // Colours.
	b.Add(int32_t {0});                                                              // Texture stacks.

	auto asset = ReadMaterialAsset(b.data);
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_EQ(asset->name, "Stone");
	EXPECT_EQ(asset->shader.pathId, 14);
	ASSERT_NE(asset->Texture("_BaseMap"), nullptr);
	EXPECT_EQ(asset->Texture("_BaseMap")->texture.pathId, 77);

	std::vector<TextureRole> roles;
	const auto material = MapMaterial(*asset, [&](const TextureProperty&, TextureRole role) {
		roles.push_back(role);
		return std::optional<size_t>(roles.size() - 1);
	});
	ASSERT_TRUE(material.baseColourTexture);
	EXPECT_EQ(material.baseColourTexture->transform.scale[0], 2.0f);
	EXPECT_EQ(material.baseColourTexture->transform.offset[0], 0.5f);
	ASSERT_TRUE(material.occlusionRoughnessMetallicTexture);
	EXPECT_EQ(material.metallic, 1.0f);
	EXPECT_NEAR(material.baseColour[0], 0.214f, 0.001f); // sRGB 0.5 is linear 0.214.
	EXPECT_EQ(material.baseColour[3], 0.8f);
	EXPECT_EQ(material.alphaMode, moa::mesh::AlphaMode::Mask);
	EXPECT_EQ(material.alphaCutoff, 0.25f);
	EXPECT_TRUE(material.doubleSided);
	EXPECT_EQ(roles, (std::vector {TextureRole::BaseColour, TextureRole::Mask}));
}

TEST(UnityMaterial, ReadsRenderersAndFilters)
{
	Bytes renderer;
	renderer.PPtr(0, 5).Add(uint8_t {1}).Zeros(67);
	renderer.Add(int32_t {2}).PPtr(0, 30).PPtr(1, 31);
	renderer.Add(uint16_t {3}).Add(uint16_t {2}).Zeros(48 + 24);
	ASSERT_EQ(renderer.data.size(), 184u); // The size of a real MeshRenderer with two materials.
	auto read = ReadRenderer(23, renderer.data);
	ASSERT_TRUE(read) << read.GetError().message;
	EXPECT_EQ(read->gameObject.pathId, 5);
	ASSERT_EQ(read->materials.size(), 2u);
	EXPECT_EQ(read->materials[1].fileId, 1);
	EXPECT_EQ(read->staticBatchFirst, 3);
	EXPECT_EQ(read->staticBatchCount, 2);
	EXPECT_FALSE(read->skinned);

	Bytes skinned;
	skinned.PPtr(0, 6).Add(uint8_t {1}).Zeros(67).Add(int32_t {1}).PPtr(0, 40).Zeros(4 + 48);
	skinned.Zeros(8).PPtr(0, 41).Add(int32_t {2}).PPtr(0, 1).PPtr(0, 2).Add(int32_t {1}).Add(0.0f).Zeros(12 + 24 + 4);
	auto readSkinned = ReadRenderer(137, skinned.data);
	ASSERT_TRUE(readSkinned) << readSkinned.GetError().message;
	EXPECT_TRUE(readSkinned->skinned);
	EXPECT_EQ(readSkinned->skinnedMesh.pathId, 41);
	EXPECT_EQ(readSkinned->boneCount, 2u);

	Bytes filter;
	filter.PPtr(0, 5).PPtr(0, 9);
	auto readFilter = ReadMeshFilter(filter.data);
	ASSERT_TRUE(readFilter);
	EXPECT_EQ(readFilter->mesh.pathId, 9);
	filter.Zeros(4);
	EXPECT_FALSE(ReadMeshFilter(filter.data));
}

namespace
{
/// A Material object with texture, float and colour properties.
std::vector<std::byte> MakeMaterial(const std::vector<std::string>& textures,
                                    const std::vector<std::pair<std::string, float>>& floats,
                                    const std::vector<std::pair<std::string, std::array<float, 4>>>& colours)
{
	Bytes b;
	b.String("Test").PPtr(0, 1);
	b.Add(int32_t {0}).Add(int32_t {0});            // Keywords.
	b.Add(uint32_t {4}).Zeros(4).Add(int32_t {-1}); // Lightmap flags, flags, render queue.
	b.Add(int32_t {0}).Add(int32_t {0});            // Tags, disabled passes.
	b.Add(static_cast<int32_t>(textures.size()));
	int64_t pathId = 100;
	for (const auto& name : textures)
	{
		b.String(name).PPtr(0, pathId++).Add(1.0f).Add(1.0f).Add(0.0f).Add(0.0f);
	}
	b.Add(int32_t {0});
	b.Add(static_cast<int32_t>(floats.size()));
	for (const auto& [name, value] : floats)
	{
		b.String(name).Add(value);
	}
	b.Add(static_cast<int32_t>(colours.size()));
	for (const auto& [name, value] : colours)
	{
		b.String(name).Add(value[0]).Add(value[1]).Add(value[2]).Add(value[3]);
	}
	b.Add(int32_t {0}); // Texture stacks.
	return b.data;
}

moa::mesh::Material MapWithRoles(const std::vector<std::byte>& data, std::vector<TextureRole>& roles)
{
	auto asset = ReadMaterialAsset(data);
	EXPECT_TRUE(asset) << asset.GetError().message;
	return MapMaterial(*asset, [&](const TextureProperty&, TextureRole role) {
		roles.push_back(role);
		return std::optional<size_t>(roles.size() - 1);
	});
}
} // namespace

TEST(UnityMaterial, TheCommonShaderDoesNotUseItsBaseColour)
{
	std::vector<TextureRole> roles;
	const auto material = MapWithRoles(MakeMaterial({"_BaseMap", "_EmisiveMap"}, {},
	                                                {{"_BaseColor", {0.8f, 0.0f, 0.0f, 0.5f}},
	                                                 {"_AlbedoToIntensity", {0.75f, 0.75f, 0.75f, 0.0f}},
	                                                 {"_EmissionColor", {1.0f, 1.0f, 1.0f, 1.0f}},
	                                                 {"_EmisivColor", {0.0f, 0.0f, 0.0f, 0.0f}}}),
	                                   roles);
	EXPECT_EQ(material.baseColour, (std::array {1.0f, 1.0f, 1.0f, 1.0f}));
	EXPECT_FALSE(material.emissiveTexture); // Its own emission colour is black.
	EXPECT_EQ(material.colourAdjust, (std::array {1.0f, 1.0f, 1.0f}));

	const auto cliff = MapWithRoles(MakeMaterial({"_BaseMap"}, {{"_Brightness", 0.5f}, {"_Saturation", 0.75f}},
	                                             {{"_AlbedoToIntensity", {0.75f, 0.75f, 0.75f, 0.0f}}}),
	                                roles);
	EXPECT_EQ(cliff.colourAdjust, (std::array {0.5f, 1.0f, 0.75f}));
}

TEST(UnityMaterial, HidesHelperSurfaces)
{
	std::vector<TextureRole> roles;
	const auto blocker = MapWithRoles(
	    MakeMaterial({"_BaseMap"}, {{"_SurfaceType", 1.0f}, {"_AlphaClip", 1.0f}},
	                 {{"_BaseColor", {1.0f, 0.0f, 0.0f, 0.078f}}, {"_AlbedoToIntensity", {0.75f, 0.75f, 0.75f, 0.0f}}}),
	    roles);
	EXPECT_TRUE(blocker.hidden);
	const auto algae = MapWithRoles(
	    MakeMaterial({"_BaseMap"}, {{"_SurfaceType", 1.0f}, {"_AlphaClip", 1.0f}},
	                 {{"_BaseColor", {0.2f, 0.2f, 0.2f, 1.0f}}, {"_AlbedoToIntensity", {0.75f, 0.75f, 0.75f, 0.0f}}}),
	    roles);
	EXPECT_FALSE(algae.hidden);
	EXPECT_EQ(algae.alphaMode, moa::mesh::AlphaMode::Blend);
	EXPECT_EQ(algae.baseColour, (std::array {1.0f, 1.0f, 1.0f, 1.0f}));
}

TEST(UnityMaterial, HidesFogVolumes)
{
	Bytes b;
	b.String("VolumetricFog2/VolumetricFog2DURP").PPtr(3, 18215);
	b.Add(int32_t {1}).String("VF2_HEIGHT_GRADIENT").Add(int32_t {0});
	b.Add(uint32_t {4}).Zeros(4).Add(int32_t {-1});
	b.Add(int32_t {0}).Add(int32_t {0});
	b.Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0}).Add(int32_t {0});
	auto asset = ReadMaterialAsset(b.data);
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_TRUE(MapMaterial(*asset, [](const TextureProperty&, TextureRole) { return std::optional<size_t>(); }).hidden);
}

TEST(UnityMaterial, HidesTheInputsOfTheWaterSimulation)
{
	std::vector<TextureRole> roles;
	const auto foam = MapWithRoles(MakeMaterial({"_Crest_Texture"}, {{"_Crest_Strength", 3.0f}}, {}), roles);
	EXPECT_TRUE(foam.hidden);
	const auto plain = MapWithRoles(MakeMaterial({"_BaseMap"}, {{"_Strength", 3.0f}}, {}), roles);
	EXPECT_FALSE(plain.hidden);
}

TEST(UnityMaterial, EmissionNeedsATexture)
{
	std::vector<TextureRole> roles;
	const auto plain = MapWithRoles(MakeMaterial({}, {}, {{"_EmissionColor", {1.0f, 1.0f, 1.0f, 1.0f}}}), roles);
	EXPECT_EQ(plain.emissive, (std::array {0.0f, 0.0f, 0.0f}));
	const auto glowing =
	    MapWithRoles(MakeMaterial({"_EmissionMap"}, {}, {{"_EmissionColor", {1.0f, 0.5f, 0.0f, 1.0f}}}), roles);
	ASSERT_TRUE(glowing.emissiveTexture);
	EXPECT_EQ(glowing.emissive, (std::array {1.0f, 0.5f, 0.0f}));
}

TEST(UnityMaterial, MapsSpeedTreeIvyAndWater)
{
	std::vector<TextureRole> roles;
	const auto tree = MapWithRoles(
	    MakeMaterial({"_MainTex", "_ExtraTex"}, {{"_AlphaCutoffEnable", 1.0f}, {"_AlphaClipThreshold", 0.1f}}, {}), roles);
	EXPECT_EQ(roles, (std::vector {TextureRole::BaseColour, TextureRole::SpeedTreeExtra}));
	EXPECT_EQ(tree.alphaMode, moa::mesh::AlphaMode::Mask);
	EXPECT_FLOAT_EQ(tree.alphaCutoff, 0.1f);

	roles.clear();
	const auto ivy = MapWithRoles(MakeMaterial({"_PlantControl"}, {}, {{"_PlantColourLeaf", {0.5f, 1.0f, 0.0f, 1.0f}}}), roles);
	EXPECT_EQ(roles, (std::vector {TextureRole::AlphaMask}));
	EXPECT_NEAR(ivy.baseColour[0], 0.214f, 0.001f); // The middle of the leaf colours.
	EXPECT_EQ(ivy.alphaMode, moa::mesh::AlphaMode::Mask);
	EXPECT_TRUE(ivy.doubleSided);
	EXPECT_TRUE(ivy.plant);

	roles.clear();
	const auto water =
	    MapWithRoles(MakeMaterial({"_BumpMap", "_FoamMap"}, {}, {{"_DeepWater", {0.1f, 0.1f, 0.2f, 0.0f}}}), roles);
	EXPECT_EQ(water.alphaMode, moa::mesh::AlphaMode::Blend);
	EXPECT_LT(water.baseColour[3], 1.0f);
	EXPECT_FALSE(water.baseColourTexture);
	EXPECT_TRUE(water.water);

	roles.clear();
	const auto falls = MapWithRoles(MakeMaterial({"_FlowMapTime_abc_Texture2D"}, {}, {}), roles);
	EXPECT_TRUE(falls.water);
	EXPECT_EQ(falls.alphaMode, moa::mesh::AlphaMode::Blend);
}

TEST(UnityTexture, ConvertsSpeedTreeExtraAndCutOuts)
{
	moa::mesh::Image extra {.name = "e", .width = 1, .height = 1, .pixels = {200, 30, 90, 0}}; // Smooth, metal, AO.
	const auto orm = SpeedTreeExtraToOcclusionRoughnessMetallic(extra);
	EXPECT_EQ(orm.pixels, (std::vector<uint8_t> {90, 55, 30, 255}));

	moa::mesh::Image control {.name = "c", .width = 2, .height = 1, .pixels = {10, 20, 30, 10, 40, 50, 60, 90}};
	const auto cut = AlphaToCutOut(control, 24);
	EXPECT_EQ(cut.pixels, (std::vector<uint8_t> {125, 125, 125, 0, 142, 142, 142, 255}));
}

TEST(UnityTexture, ReadsATextureArray)
{
	// Two slices of 8 x 8 BC3 with 4 mip levels (8, 4, 2 and 1): 64 + 16 + 16 + 16 bytes each.
	constexpr uint32_t k_Slice = 112;
	Bytes b;
	b.String("Layers").Zeros(4).Add(int32_t {1}).Add(int32_t {100}); // Fallback, sRGB, DXT5 sRGB.
	b.Add(int32_t {8}).Add(int32_t {8}).Add(int32_t {2}).Add(int32_t {4}).Zeros(4);
	b.Add(uint32_t {2 * k_Slice});
	b.Zeros(6 * 4 + 4 + 4).String(""); // Sampler, usage, flags, mip limit group.
	b.Add(uint32_t {0}).Add(uint64_t {4096}).Add(uint32_t {2 * k_Slice}).String("file.resS");
	auto asset = ReadTextureArrayAsset(b.data);
	ASSERT_TRUE(asset) << asset.GetError().message;
	EXPECT_EQ(asset->name, "Layers");
	EXPECT_EQ(asset->depth, 2);
	EXPECT_EQ(asset->mipCount, 4);
	EXPECT_EQ(asset->streamData.offset, 4096u);
	auto format = FromGraphicsFormat(asset->graphicsFormat);
	ASSERT_TRUE(format);
	EXPECT_EQ(format->format, static_cast<int32_t>(TextureFormat::DXT5));
	EXPECT_TRUE(format->srgb);
	EXPECT_EQ(*MipChainByteSize(format->format, 8, 8, 0, 4), k_Slice);
	EXPECT_EQ(*MipChainByteSize(format->format, 8, 8, 1, 4), k_Slice - 64);
	EXPECT_FALSE(FromGraphicsFormat(12345));

	b.data.push_back(std::byte {0});
	EXPECT_FALSE(ReadTextureArrayAsset(b.data)); // A layout that leaves bytes is an error.
}

TEST(UnityTexture, ChoosesTheFirstMipThatFits)
{
	EXPECT_EQ(FirstMipNotLarger(2048, 2048, 12, 1024), 1u);
	EXPECT_EQ(FirstMipNotLarger(2048, 512, 12, 1024), 1u);
	EXPECT_EQ(FirstMipNotLarger(2048, 2048, 12, 0), 0u);
	EXPECT_EQ(FirstMipNotLarger(2048, 2048, 2, 16), 1u); // The last level when no level fits.
}

TEST(UnityModel, ExtractsSubMeshesAndOnlyTheirVertices)
{
	moa::mesh::Mesh combined;
	combined.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {5, 5, 5}, {6, 5, 5}, {5, 6, 5}};
	combined.texCoords[0] = {{0, 0}, {1, 0}, {0, 1}, {0.5f, 0.5f}, {1, 0.5f}, {0.5f, 1}};
	combined.subMeshes = {{{0, 1, 2}}, {{3, 4, 5}}, {{0, 2, 1}}};
	const auto part = ExtractSubMeshes(combined, 1, 1);
	ASSERT_EQ(part.subMeshes.size(), 1u);
	ASSERT_EQ(part.positions.size(), 3u);
	EXPECT_EQ(part.positions[0][0], 5.0f);
	EXPECT_EQ(part.subMeshes[0].indices, (std::vector<uint32_t> {0, 1, 2}));
	EXPECT_EQ(part.texCoords[0][2][1], 1.0f);
}
