/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "CustomPack.h"

#if defined(MOA_CUSTOM_CONTENT)

#include <algorithm>
#include <format>
#include <fstream>
#include <system_error>

#include <moa/gltf/Gltf.h>
#include <moa/unitymesh/RuntimeMesh.h>
#include <moa/unitymesh/RuntimeMeshFromModel.h>
#include <moa_mod/objects/PackWriter.h>
#include <spdlog/spdlog.h>

namespace moa::resources
{
namespace
{

namespace objects = moa_mod::objects;

/// The folder of the model files in a pack.
constexpr std::string_view k_ModelsFolder = "models";
constexpr std::string_view k_PackFile = "pack.json";

[[nodiscard]] Result<std::vector<std::byte>> ReadBytes(const std::filesystem::path& path, uintmax_t limit)
{
	std::error_code error;
	const auto size = std::filesystem::file_size(path, error);
	if (error)
	{
		return MakeError("{} cannot be read: {}", path.string(), error.message());
	}
	if (size > limit)
	{
		return MakeError("{} has {} bytes; the editor reads not more than {}", path.string(), size, limit);
	}
	std::vector<std::byte> bytes(static_cast<size_t>(size));
	std::ifstream stream(path, std::ios::binary);
	if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
	{
		return MakeError("{} cannot be read", path.string());
	}
	return bytes;
}

[[nodiscard]] unitymesh::RuntimePivot RuntimePivotOf(objects::PivotMode pivot)
{
	switch (pivot)
	{
	case objects::PivotMode::Centre:
		return unitymesh::RuntimePivot::Centre;
	case objects::PivotMode::Origin:
		return unitymesh::RuntimePivot::Origin;
	case objects::PivotMode::Explicit:
		return unitymesh::RuntimePivot::Explicit;
	case objects::PivotMode::BottomCentre:
		break;
	}
	return unitymesh::RuntimePivot::BottomCentre;
}

/// Fill the empty fields of the credits from the "asset" object of a GLB file.
void FillCredits(objects::PackCredits& credits, const std::map<std::string, std::string>& info)
{
	const auto take = [&info](std::string& field, std::initializer_list<const char*> keys) {
		for (const auto* key : keys)
		{
			if (const auto found = info.find(key); field.empty() && found != info.end())
			{
				field = found->second;
			}
		}
	};
	take(credits.title, {"extras.title"});
	take(credits.author, {"extras.author", "copyright"});
	take(credits.source, {"extras.source"});
	take(credits.licence, {"extras.license", "extras.licence"});
}

/// Bake the model of one item into files, and set the file names of the item.
[[nodiscard]] Result<void> BakeItem(objects::PackResource& item, const CustomItemModel& source,
                                    std::vector<CustomPackFile>& files)
{
	const auto& model = *source.model;
	// The mesh keeps the units of the model; the mod multiplies it with the scale of the item.
	const unitymesh::RuntimeMeshOptions options {
	    .scale = 1.0f,
	    .pivot = RuntimePivotOf(item.pivot),
	    .pivotPoint = item.pivotPoint,
	    .skipLowerDetail = true,
	    .up = item.upZ ? unitymesh::RuntimeUpAxis::Z : unitymesh::RuntimeUpAxis::Y,
	};
	auto mesh = unitymesh::MakeRuntimeMesh(model.model, options);
	if (!mesh)
	{
		return MakeError("{}: {}", item.name, mesh.GetError().message);
	}
	auto meshBytes = unitymesh::WriteRuntimeMesh(*mesh);
	if (!meshBytes)
	{
		return MakeError("{}: {}", item.name, meshBytes.GetError().message);
	}
	auto materials = unitymesh::MakeRuntimeMaterials(model.model);
	if (!materials)
	{
		return MakeError("{}: {}", item.name, materials.GetError().message);
	}
	const auto meshPath = std::format("{}/{}.moamesh", k_ModelsFolder, item.name);
	const auto modelPath = std::format("{}/{}.glb", k_ModelsFolder, item.name);
	files.push_back({.path = meshPath, .bytes = std::move(*meshBytes)});
	files.push_back({.path = modelPath, .bytes = model.bytes});
	item.mesh = meshPath;
	item.model = modelPath;
	item.materials.clear();
	for (size_t i = 0; i < mesh->subMeshMaterials.size(); ++i)
	{
		objects::PackMaterial material;
		const auto index = mesh->subMeshMaterials[i];
		if (index >= 0 && static_cast<size_t>(index) < materials->size())
		{
			auto& runtime = (*materials)[static_cast<size_t>(index)];
			material.name = runtime.name;
			for (auto [kind, bytes, field] : {std::tuple {"base", &runtime.baseColourPng, &objects::PackMaterial::base},
			                                  std::tuple {"normal", &runtime.normalPng, &objects::PackMaterial::normal},
			                                  std::tuple {"mask", &runtime.maskPng, &objects::PackMaterial::mask}})
			{
				if (bytes->empty())
				{
					continue;
				}
				const auto path = std::format("{}/{}_{}_{}.png", k_ModelsFolder, item.name, i, kind);
				material.*field = path;
				files.push_back({.path = path, .bytes = std::move(*bytes)});
			}
		}
		item.materials.push_back(std::move(material));
	}
	FillCredits(item.credits, model.info);
	return {};
}

} // namespace

Result<CustomModel> ReadCustomModel(const std::filesystem::path& path)
{
	auto bytes = ReadBytes(path, k_MaxCustomModelBytes);
	if (!bytes)
	{
		return bytes.GetError();
	}
	auto model = gltf::ReadModelGlb(*bytes);
	if (!model)
	{
		return MakeError("{}: {}", path.string(), model.GetError().message);
	}
	auto bounds = unitymesh::MakeRuntimeMesh(*model, {.scale = 1.0f, .pivot = unitymesh::RuntimePivot::Origin});
	if (!bounds)
	{
		return MakeError("{}: {}", path.string(), bounds.GetError().message);
	}
	CustomModel result;
	result.path = path;
	if (auto info = gltf::ReadGlbAssetInfo(*bytes))
	{
		result.info = std::move(*info);
	}
	result.bytes = std::move(*bytes);
	result.model = std::move(*model);
	for (size_t i = 0; i < 3; ++i)
	{
		result.boundsMin[i] = bounds->boundsCentre[i] - bounds->boundsExtents[i];
		result.boundsMax[i] = bounds->boundsCentre[i] + bounds->boundsExtents[i];
	}
	result.vertices = bounds->vertices.size();
	for (const auto& triangles : bounds->subMeshTriangles)
	{
		result.triangles += triangles.size() / 3;
	}
	return result;
}

CustomModelLoader::result_type CustomModelLoader::operator()(const std::filesystem::path& path) const
{
	auto model = ReadCustomModel(path);
	if (!model)
	{
		spdlog::error("the custom model does not load: {}", model.GetError().message);
		return nullptr;
	}
	return std::make_shared<CustomModel>(std::move(*model));
}

CustomPackLoader::result_type CustomPackLoader::operator()(const std::filesystem::path& folder) const
{
	auto bytes = ReadBytes(folder / k_PackFile, 16ull * 1024 * 1024);
	if (!bytes)
	{
		spdlog::error("the pack does not load: {}", bytes.GetError().message);
		return nullptr;
	}
	auto pack = objects::ParsePack(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
	if (!pack)
	{
		spdlog::error("the pack {} is not correct: {}", (folder / k_PackFile).string(), pack.GetError().message);
		return nullptr;
	}
	return std::make_shared<CustomPackFolder>(CustomPackFolder {.folder = folder, .pack = std::move(*pack)});
}

Result<std::vector<CustomPackFile>> BakeCustomPack(const CustomPackSource& source)
{
	if (source.models.size() != source.pack.resources.size())
	{
		return MakeError("the pack has {} items and {} models", source.pack.resources.size(), source.models.size());
	}
	auto pack = source.pack;
	std::vector<CustomPackFile> files;
	for (size_t i = 0; i < pack.resources.size(); ++i)
	{
		auto& item = pack.resources[i];
		if (item.kind == objects::PackKind::Resource)
		{
			return MakeError("{}: the editor does not make carried resources; use moa_modeltool new-object", item.name);
		}
		if (!objects::HasModel(item.kind))
		{
			continue;
		}
		if (source.models[i].model == nullptr)
		{
			return MakeError("{}: give a model", item.name);
		}
		if (auto baked = BakeItem(item, source.models[i], files); !baked)
		{
			return baked.GetError();
		}
	}
	const auto text = objects::WritePack(pack);
	if (auto check = objects::ParsePack(text); !check)
	{
		return MakeError("the pack is not correct: {}", check.GetError().message);
	}
	std::vector<std::byte> bytes(text.size());
	std::ranges::transform(text, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
	files.insert(files.begin(), CustomPackFile {.path = std::string(k_PackFile), .bytes = std::move(bytes)});
	return files;
}

Result<void> WriteCustomPackFolder(const std::filesystem::path& folder, std::span<const CustomPackFile> files)
{
	std::error_code error;
	auto temporary = folder;
	temporary += ".part";
	std::filesystem::remove_all(temporary, error);
	for (const auto& file : files)
	{
		const auto path = temporary / std::filesystem::path(std::u8string(file.path.begin(), file.path.end()));
		std::filesystem::create_directories(path.parent_path(), error);
		std::ofstream stream(path, std::ios::binary | std::ios::trunc);
		if (!stream.write(reinterpret_cast<const char*>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size())))
		{
			std::filesystem::remove_all(temporary, error);
			return MakeError("{} cannot be written", path.string());
		}
	}
	auto old = folder;
	old += ".old";
	std::filesystem::remove_all(old, error);
	if (std::filesystem::exists(folder))
	{
		std::filesystem::rename(folder, old, error);
		if (error)
		{
			std::filesystem::remove_all(temporary, error);
			return MakeError("{} cannot be replaced: {}", folder.string(), error.message());
		}
	}
	std::filesystem::rename(temporary, folder, error);
	if (error)
	{
		const auto message = error.message();
		std::filesystem::rename(old, folder, error);
		return MakeError("{} cannot be written: {}", folder.string(), message);
	}
	std::filesystem::remove_all(old, error);
	return {};
}

} // namespace moa::resources

#endif
