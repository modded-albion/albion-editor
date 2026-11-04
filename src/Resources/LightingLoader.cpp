/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <format>
#include <optional>
#include <string>
#include <utility>

#include <glm/gtc/quaternion.hpp>
#include <moa/unitymesh/UnityMaterial.h>

#include "Loaders.h"

namespace moa::resources
{

namespace
{
constexpr std::string_view k_SkyScript = "Marcos_Procedural_Sky";
constexpr std::string_view k_DefaultProfileName = "DefaultVolumeProfile";
constexpr std::string_view k_DefaultProfileFile = "globalgamemanagers.assets";
/// The size of the reflection cubemaps that the game blends. The editor reads the same size.
constexpr uint32_t k_ReflectionSize = 32;
/// The largest face of the sky cubemaps that the editor puts on the GPU.
constexpr uint32_t k_SkyboxSize = 512;
constexpr int k_MaxDepth = 64;

/// The bytes of an object at a pointer, and the file that holds it.
struct ReadObject
{
	std::vector<std::byte> data;
	std::string node;
	int32_t classId = 0;
};

[[nodiscard]] std::optional<ReadObject> ReadAt(unityfs::AssetSet& assets, std::string_view node, const unityfs::PPtr& pointer)
{
	if (pointer.IsNull())
	{
		return std::nullopt;
	}
	auto location = assets.Resolve(node, pointer);
	if (!location)
	{
		return std::nullopt;
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return std::nullopt;
	}
	return ReadObject {.data = std::move(*data), .node = location->node->path, .classId = location->object->classId};
}

/// The script class and the script fields of a MonoBehaviour.
struct Script
{
	std::string className;
	std::string name;
	std::vector<std::byte> fields;
};

[[nodiscard]] std::optional<Script> ReadScript(unityfs::AssetSet& assets, const ReadObject& object)
{
	if (object.classId != static_cast<int32_t>(unityfs::ClassId::MonoBehaviour))
	{
		return std::nullopt;
	}
	auto header = unityfs::ReadMonoBehaviourHeader(object.data);
	if (!header)
	{
		return std::nullopt;
	}
	auto script = assets.Script(object.node, header->script);
	if (!script)
	{
		return std::nullopt;
	}
	const auto fields = std::span(object.data).subspan(header->scriptDataOffset);
	return Script {.className = (*script)->className, .name = header->name, .fields = {fields.begin(), fields.end()}};
}

/// Return the world rotation of a GameObject: the product of the rotations of its Transform and of its parents.
[[nodiscard]] std::optional<lighting::Quaternion> WorldRotation(unityfs::AssetSet& assets, std::string_view node,
                                                                const unityfs::PPtr& gameObjectPointer)
{
	auto owner = ReadAt(assets, node, gameObjectPointer);
	auto gameObject = owner ? unityfs::ReadGameObject(owner->data) : Result<unityfs::GameObject>(MakeError("not found"));
	if (!gameObject)
	{
		return std::nullopt;
	}
	for (const auto& component : gameObject->components)
	{
		auto current = ReadAt(assets, owner->node, component);
		if (!current || current->classId != static_cast<int32_t>(unityfs::ClassId::Transform))
		{
			continue;
		}
		glm::quat world(1.0f, 0.0f, 0.0f, 0.0f);
		for (int depth = 0; depth < k_MaxDepth; ++depth)
		{
			auto transform = unityfs::ReadTransform(current->data);
			if (!transform)
			{
				return std::nullopt;
			}
			const auto& r = transform->rotation;
			world = glm::quat(r[3], r[0], r[1], r[2]) * world;
			if (transform->parent.IsNull())
			{
				return lighting::Quaternion {world.x, world.y, world.z, world.w};
			}
			const auto parentNode = current->node;
			current = ReadAt(assets, parentNode, transform->parent);
			if (!current)
			{
				return std::nullopt;
			}
		}
		return std::nullopt;
	}
	return std::nullopt;
}

template <typename T>
void Merge(lighting::VolumeParameter<T>& target, const lighting::VolumeParameter<T>& source, bool all)
{
	if (all || source.overrides)
	{
		target.value = source.value;
		target.overrides = true;
	}
}

/// Put the values of the volume components of a profile over the values that the lighting has. With `all`, take
/// every value (the default profile of URP gives the base values); otherwise take only the overrides.
void ApplyProfile(unityfs::AssetSet& assets, const ReadObject& profileObject, bool all, GameLighting& lighting)
{
	auto profile = ReadScript(assets, profileObject);
	auto components = profile ? lighting::ReadVolumeProfile(profile->fields)
	                          : Result<std::vector<unityfs::PPtr>>(MakeError("not a VolumeProfile"));
	if (!components)
	{
		lighting.notes.push_back(std::format("a volume profile does not read: {}", components.GetError().message));
		return;
	}
	for (const auto& pointer : *components)
	{
		auto object = ReadAt(assets, profileObject.node, pointer);
		auto script = object ? ReadScript(assets, *object) : std::nullopt;
		if (!script)
		{
			continue;
		}
		if (script->className == "ColorAdjustments")
		{
			if (auto read = lighting::ReadColourAdjustments(script->fields); read)
			{
				auto& target = lighting.colourAdjustments;
				Merge(target.postExposure, read->postExposure, all);
				Merge(target.contrast, read->contrast, all);
				Merge(target.colourFilter, read->colourFilter, all);
				Merge(target.hueShift, read->hueShift, all);
				Merge(target.saturation, read->saturation, all);
				lighting.post = true;
			}
		}
		else if (script->className == "Bloom")
		{
			if (auto read = lighting::ReadBloom(script->fields); read)
			{
				auto& target = lighting.bloom;
				Merge(target.threshold, read->threshold, all);
				Merge(target.intensity, read->intensity, all);
				Merge(target.scatter, read->scatter, all);
				Merge(target.clamp, read->clamp, all);
				Merge(target.tint, read->tint, all);
				Merge(target.highQualityFiltering, read->highQualityFiltering, all);
				Merge(target.maxIterations, read->maxIterations, all);
				lighting.post = true;
			}
		}
		else if (script->className == "Tonemapping")
		{
			if (auto read = lighting::ReadTonemapping(script->fields); read)
			{
				Merge(lighting.tonemapping.mode, read->mode, all);
				lighting.post = true;
			}
		}
		else if (script->className == "Vignette")
		{
			if (auto read = lighting::ReadVignette(script->fields); read)
			{
				auto& target = lighting.vignette;
				Merge(target.colour, read->colour, all);
				Merge(target.centre, read->centre, all);
				Merge(target.intensity, read->intensity, all);
				Merge(target.smoothness, read->smoothness, all);
				Merge(target.rounded, read->rounded, all);
				lighting.post = true;
			}
		}
	}
}

/// Find the default volume profile of URP, which gives the base values of the post-processing of all cameras.
[[nodiscard]] std::optional<ReadObject> FindDefaultProfile(unityfs::AssetSet& assets)
{
	auto file = assets.File(k_DefaultProfileFile);
	if (!file)
	{
		return std::nullopt;
	}
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(unityfs::ClassId::MonoBehaviour))
		{
			continue;
		}
		auto read = ReadAt(assets, k_DefaultProfileFile, unityfs::PPtr {.fileId = 0, .pathId = object.pathId});
		auto script = read ? ReadScript(assets, *read) : std::nullopt;
		if (script && script->className == "VolumeProfile" && script->name == k_DefaultProfileName)
		{
			return read;
		}
	}
	return std::nullopt;
}

/// Read the largest mip level of the six faces of a cubemap as linear floats.
[[nodiscard]] std::optional<GameLighting::CubeImage>
ReadCubeImage(unityfs::AssetSet& assets, std::string_view node, const unityfs::PPtr& pointer, std::vector<std::string>& notes)
{
	auto mips = unitymesh::LoadCubemapMips(assets, node, pointer, k_ReflectionSize);
	if (!mips)
	{
		notes.push_back(std::format("a reflection cubemap does not read: {}", mips.GetError().message));
		return std::nullopt;
	}
	const size_t faceBytes = mips->bytes.size() / mips->layers;
	GameLighting::CubeImage image {.name = mips->name, .size = mips->width, .pixels = {}};
	for (uint32_t face = 0; face < mips->layers; ++face)
	{
		auto pixels = unitymesh::DecodeMipToFloat(mips->format, mips->width, mips->height,
		                                          std::span(mips->bytes).subspan(face * faceBytes, faceBytes));
		if (!pixels)
		{
			notes.push_back(std::format("the cubemap '{}' does not decode: {}", mips->name, pixels.GetError().message));
			return std::nullopt;
		}
		image.pixels.insert(image.pixels.end(), pixels->begin(), pixels->end());
	}
	return image;
}

void ReadSkyboxes(unityfs::AssetSet& assets, std::string_view sceneNode, const unityfs::PPtr& materialPointer,
                  GameLighting& lighting)
{
	auto object = ReadAt(assets, sceneNode, materialPointer);
	auto material = object ? unitymesh::ReadMaterialAsset(object->data)
	                       : Result<unitymesh::MaterialAsset>(MakeError("the skybox material is not found"));
	if (!material)
	{
		lighting.notes.push_back(std::format("the skybox does not read: {}", material.GetError().message));
		return;
	}
	constexpr std::array<std::string_view, 3> k_Properties {"_Tex", "_OverlayTex", "_OverlayTex2"};
	for (size_t i = 0; i < k_Properties.size(); ++i)
	{
		const auto* property = material->Texture(k_Properties[i]);
		if (property == nullptr)
		{
			lighting.notes.push_back(std::format("the skybox '{}' has no {}", material->name, k_Properties[i]));
			continue;
		}
		auto mips = unitymesh::LoadCubemapMips(assets, object->node, property->texture, k_SkyboxSize);
		if (!mips)
		{
			lighting.notes.push_back(
			    std::format("the sky cubemap {} does not read: {}", k_Properties[i], mips.GetError().message));
			continue;
		}
		lighting.skyboxes[i] = std::move(*mips);
	}
}
} // namespace

GameLightingLoader::result_type GameLightingLoader::operator()(GameData& gameData, std::string_view sceneNode) const
{
	auto& assets = *gameData.assets;
	auto scene = assets.File(sceneNode);
	if (!scene)
	{
		spdlog::error("the scene '{}' does not open: {}", sceneNode, scene.GetError().message);
		return nullptr;
	}
	auto lighting = std::make_shared<GameLighting>();
	for (const auto& object : (*scene)->GetObjects())
	{
		constexpr int32_t k_RenderSettingsClass = 104;
		const bool settings = object.classId == k_RenderSettingsClass;
		if (!settings && (object.classId != static_cast<int32_t>(unityfs::ClassId::MonoBehaviour) || lighting->sky))
		{
			continue;
		}
		auto read = ReadAt(assets, sceneNode, unityfs::PPtr {.fileId = 0, .pathId = object.pathId});
		if (!read)
		{
			continue;
		}
		if (settings)
		{
			auto renderSettings = lighting::ReadRenderSettings(read->data);
			if (renderSettings)
			{
				lighting->renderSettings = *renderSettings;
			}
			else
			{
				lighting->notes.push_back(std::format("RenderSettings do not read: {}", renderSettings.GetError().message));
			}
			continue;
		}
		auto script = ReadScript(assets, *read);
		if (!script || script->className != k_SkyScript)
		{
			continue;
		}
		auto sky = lighting::ReadSkyProfile(script->fields);
		if (sky)
		{
			lighting->sky = *sky;
		}
		else
		{
			lighting->notes.push_back(std::format("the procedural sky does not read: {}", sky.GetError().message));
		}
	}

	if (lighting->sky)
	{
		const auto& sky = *lighting->sky;
		const auto readLight = [&](const unityfs::PPtr& pointer) -> std::optional<lighting::LightData> {
			auto object = ReadAt(assets, sceneNode, pointer);
			auto light = object ? lighting::ReadLight(object->data) : Result<lighting::LightData>(MakeError("not found"));
			if (!light)
			{
				lighting->notes.push_back(std::format("a light of the sky does not read: {}", light.GetError().message));
				return std::nullopt;
			}
			return *light;
		};
		lighting->sun = readLight(sky.sunLight);
		lighting->moon = readLight(sky.moonLight);
		lighting->earthRotation = WorldRotation(assets, sceneNode, sky.earthAngle);
		if (!lighting->earthRotation)
		{
			lighting->notes.push_back("the rotation of the sun path does not read");
		}
		const std::array pointers {sky.reflectionDay, sky.reflectionSunset, sky.reflectionNight};
		for (size_t i = 0; i < pointers.size(); ++i)
		{
			if (auto image = ReadCubeImage(assets, sceneNode, pointers[i], lighting->notes); image)
			{
				lighting->reflections[i] = std::move(*image);
			}
		}
		ReadSkyboxes(assets, sceneNode, sky.skyboxMaterial, *lighting);
	}
	else
	{
		lighting->notes.push_back(std::format("the scene '{}' has no procedural sky", sceneNode));
	}

	// The post-processing: the default profile of URP, then the overrides of the volume that the sky drives.
	if (auto profile = FindDefaultProfile(assets); profile)
	{
		ApplyProfile(assets, *profile, true, *lighting);
	}
	else
	{
		lighting->notes.push_back("the default volume profile of URP is not found");
	}
	if (lighting->sky)
	{
		auto volumeObject = ReadAt(assets, sceneNode, lighting->sky->globalVolume);
		auto volumeScript = volumeObject ? ReadScript(assets, *volumeObject) : std::nullopt;
		auto volume = volumeScript ? lighting::ReadVolume(volumeScript->fields)
		                           : Result<lighting::VolumeData>(MakeError("the volume of the sky is not found"));
		auto profile = volume ? ReadAt(assets, volumeObject->node, volume->profile) : std::nullopt;
		if (profile)
		{
			ApplyProfile(assets, *profile, false, *lighting);
		}
		else
		{
			lighting->notes.push_back("the volume profile of the sky does not read");
		}
	}

	spdlog::info("the light of '{}': render settings {}, procedural sky {}, sun {}, post-processing {}, {} sky cubemaps",
	             sceneNode, lighting->renderSettings.has_value(), lighting->sky.has_value(), lighting->sun.has_value(),
	             lighting->post, std::ranges::count_if(lighting->skyboxes, [](const auto& mips) { return mips.has_value(); }));
	for (const auto& note : lighting->notes)
	{
		spdlog::warn("the light of '{}': {}", sceneNode, note);
	}
	return lighting;
}

} // namespace moa::resources
