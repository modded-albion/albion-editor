/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "NewObject.h"

#include <cstdlib>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

#include <moa/gltf/Gltf.h>
#include <moa/unityfs/Objects.h>
#include <moa/unitymesh/RuntimeMesh.h>
#include <moa/unitymesh/UnityModel.h>
#include <moa_mod/objects/CarriableMerge.h>
#include <moa_mod/objects/PackWriter.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace moa::modeltool
{
namespace
{

using moa_mod::objects::Pack;
using moa_mod::objects::PackMaterial;
using moa_mod::objects::PackResource;

constexpr std::string_view k_ResourcesNode = "resources.assets";
constexpr std::string_view k_CarriableTable = "NGCarriableResources";
constexpr std::string_view k_ModelsFolder = "models";
/// The size of the images when the tool reads a game object only for its bounds.
constexpr uint32_t k_BoundsTextureSize = 16;
/// A model whose longest side is outside these limits (in metres, after the scale) gets a warning.
constexpr float k_SmallestSide = 0.05f;
constexpr float k_LongestSide = 30.0f;

/// Return the folder of the environment variable LOCALAPPDATA, or nothing if it is not set.
[[nodiscard]] std::optional<std::filesystem::path> LocalAppData()
{
#ifdef _WIN32
	wchar_t* value = nullptr;
	size_t length = 0;
	if (_wdupenv_s(&value, &length, L"LOCALAPPDATA") != 0 || value == nullptr)
	{
		return std::nullopt;
	}
	const std::unique_ptr<wchar_t, decltype(&std::free)> owner(value, &std::free);
	return std::filesystem::path(owner.get());
#else
	const char* value = std::getenv("LOCALAPPDATA");
	return value == nullptr ? std::nullopt : std::optional<std::filesystem::path>(value);
#endif
}

[[nodiscard]] Result<std::vector<std::byte>> ReadFileBytes(const std::filesystem::path& path)
{
	std::ifstream stream(path, std::ios::binary);
	if (!stream)
	{
		return MakeError("the file {} cannot be read", path.string());
	}
	std::vector<char> chars((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	std::vector<std::byte> bytes(chars.size());
	std::ranges::transform(chars, bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
	return bytes;
}

[[nodiscard]] Result<void> WriteFileBytes(const std::filesystem::path& path, std::span<const std::byte> bytes)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream stream(path, std::ios::binary | std::ios::trunc);
	stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (!stream)
	{
		return MakeError("the file {} cannot be written", path.string());
	}
	return {};
}

[[nodiscard]] std::string FormatSize(const std::array<float, 3>& size)
{
	return std::format("{:.3f} x {:.3f} x {:.3f} m (X x Y x Z)", size[0], size[1], size[2]);
}

/// Return the bounds size of the shown parts of a game object, in metres.
[[nodiscard]] Result<std::array<float, 3>> GameObjectSize(unityfs::AssetSet& assets, std::string_view name)
{
	auto pathId = unitymesh::FindGameObject(assets, k_ResourcesNode, name);
	if (!pathId)
	{
		return pathId.GetError();
	}
	auto model = unitymesh::BuildModel(assets, k_ResourcesNode, *pathId,
	                                   {.maxTextureSize = k_BoundsTextureSize, .withChildren = true, .shownPartsOnly = true});
	if (!model)
	{
		return model.GetError();
	}
	auto mesh = unitymesh::MakeRuntimeMesh(*model, {.scale = 1.0f,
	                                                .pivot = unitymesh::RuntimePivot::Origin,
	                                                .pivotPoint = {},
	                                                .skipLowerDetail = true,
	                                                .up = unitymesh::RuntimeUpAxis::Y});
	if (!mesh)
	{
		return mesh.GetError();
	}
	return unitymesh::BoundsSize(*mesh);
}

/// Return the text of the table of the carried resources in the game data.
[[nodiscard]] Result<std::string> CarriableTableText(unityfs::AssetSet& assets)
{
	auto location = assets.FindNamed(k_ResourcesNode, unityfs::ClassId::TextAsset, k_CarriableTable);
	if (!location)
	{
		return location.GetError();
	}
	auto data = assets.Read(*location);
	if (!data)
	{
		return data.GetError();
	}
	auto asset = unityfs::ReadTextAsset(*data);
	if (!asset)
	{
		return asset.GetError();
	}
	return std::string(reinterpret_cast<const char*>(asset->bytes.data()), asset->bytes.size());
}

/// Return the m_prefab of the row `name` of the table, or an empty text.
[[nodiscard]] std::string TemplatePrefab(std::string_view tableText, std::string_view name)
{
	if (tableText.starts_with("\xEF\xBB\xBF"))
	{
		tableText.remove_prefix(3);
	}
	const auto rows = nlohmann::json::parse(tableText, nullptr, false);
	if (!rows.is_array())
	{
		return {};
	}
	for (const auto& row : rows)
	{
		if (row.is_object() && row.value("m_name", std::string()) == name)
		{
			return row.value("m_prefab", std::string());
		}
	}
	return {};
}

[[nodiscard]] moa_mod::objects::PivotMode PackPivot(unitymesh::RuntimePivot pivot)
{
	switch (pivot)
	{
	case unitymesh::RuntimePivot::Centre:
		return moa_mod::objects::PivotMode::Centre;
	case unitymesh::RuntimePivot::Origin:
		return moa_mod::objects::PivotMode::Origin;
	case unitymesh::RuntimePivot::BottomCentre:
	case unitymesh::RuntimePivot::Explicit:
		break;
	}
	return moa_mod::objects::PivotMode::BottomCentre;
}

/// Fill the empty fields of the credits from the "asset" object of a GLB file.
void FillCredits(moa_mod::objects::PackCredits& credits, const std::map<std::string, std::string>& info)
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

} // namespace

int NewObject(unityfs::AssetSet& assets, const NewObjectSettings& settings)
{
	// The pack folder.
	auto folder = settings.output;
	if (folder.empty())
	{
		const auto localAppData = LocalAppData();
		if (!localAppData)
		{
			spdlog::error("LOCALAPPDATA is not set; give the pack folder with --output");
			return EXIT_FAILURE;
		}
		folder = *localAppData / "MastersOfAlbionReforged" / "packs" / settings.packId;
	}

	// The model and its size.
	auto modelBytes = ReadFileBytes(settings.model);
	if (!modelBytes)
	{
		spdlog::error("{}", modelBytes.GetError().message);
		return EXIT_FAILURE;
	}
	auto model = gltf::ReadModelFile(settings.model);
	if (!model)
	{
		spdlog::error("{}: {}", settings.model.string(), model.GetError().message);
		return EXIT_FAILURE;
	}
	auto credits = settings.credits;
	if (auto info = gltf::ReadGlbAssetInfo(*modelBytes))
	{
		FillCredits(credits, *info);
	}
	const unitymesh::RuntimeMeshOptions sourceOptions {
	    .scale = 1.0f, .pivot = settings.pivot, .pivotPoint = {}, .skipLowerDetail = true, .up = settings.up};
	auto source = unitymesh::MakeRuntimeMesh(*model, sourceOptions);
	if (!source)
	{
		spdlog::error("{}", source.GetError().message);
		return EXIT_FAILURE;
	}
	const auto sourceSize = unitymesh::BoundsSize(*source);
	spdlog::info("the model {} is {} in its own units", settings.model.filename().string(), FormatSize(sourceSize));

	float scale = 1.0f;
	if (settings.scale)
	{
		scale = *settings.scale;
	}
	else if (settings.sizeMetres)
	{
		auto fitted = unitymesh::ScaleForSize(sourceSize, settings.sizeAxis, *settings.sizeMetres);
		if (!fitted)
		{
			spdlog::error("{}", fitted.GetError().message);
			return EXIT_FAILURE;
		}
		scale = *fitted;
	}
	else if (!settings.fitTo.empty())
	{
		auto target = GameObjectSize(assets, settings.fitTo);
		if (!target)
		{
			spdlog::error("--fit-to {}: {}", settings.fitTo, target.GetError().message);
			return EXIT_FAILURE;
		}
		spdlog::info("the game object {} is {}", settings.fitTo, FormatSize(*target));
		auto fitted = unitymesh::ScaleForSize(sourceSize, unitymesh::SizeAxis::Longest, std::ranges::max(*target));
		if (!fitted)
		{
			spdlog::error("{}", fitted.GetError().message);
			return EXIT_FAILURE;
		}
		scale = *fitted;
	}

	auto options = sourceOptions;
	options.scale = scale;
	auto mesh = unitymesh::MakeRuntimeMesh(*model, options);
	if (!mesh)
	{
		spdlog::error("{}", mesh.GetError().message);
		return EXIT_FAILURE;
	}
	const auto size = unitymesh::BoundsSize(*mesh);
	const auto low = std::array {mesh->boundsCentre[0] - mesh->boundsExtents[0], mesh->boundsCentre[1] - mesh->boundsExtents[1],
	                             mesh->boundsCentre[2] - mesh->boundsExtents[2]};
	const auto high =
	    std::array {mesh->boundsCentre[0] + mesh->boundsExtents[0], mesh->boundsCentre[1] + mesh->boundsExtents[1],
	                mesh->boundsCentre[2] + mesh->boundsExtents[2]};
	spdlog::info("scale {:.6f}: the object is {}; bounds min ({:.3f}, {:.3f}, {:.3f}) max ({:.3f}, {:.3f}, {:.3f})", scale,
	             FormatSize(size), low[0], low[1], low[2], high[0], high[1], high[2]);
	spdlog::info("{} vertices, {} sub-meshes, {}-bit indices", mesh->vertices.size(), mesh->subMeshTriangles.size(),
	             mesh->index32 ? 32 : 16);
	if (const auto longest = std::ranges::max(size); longest < k_SmallestSide || longest > k_LongestSide)
	{
		spdlog::warn("the longest side is {:.3f} m; use --size-metres, --fit-to or --scale for the size in the game", longest);
	}
	auto materials = unitymesh::MakeRuntimeMaterials(*model);
	if (!materials)
	{
		spdlog::error("{}", materials.GetError().message);
		return EXIT_FAILURE;
	}

	// The template and the table of the game.
	auto table = CarriableTableText(assets);
	if (!table)
	{
		spdlog::error("the table {}: {}", k_CarriableTable, table.GetError().message);
		return EXIT_FAILURE;
	}
	const auto templatePrefab = TemplatePrefab(*table, settings.templateName);
	if (templatePrefab.empty())
	{
		spdlog::error("the table {} has no row {} with a prefab", k_CarriableTable, settings.templateName);
		return EXIT_FAILURE;
	}
	if (auto templateSize = GameObjectSize(assets, templatePrefab))
	{
		spdlog::info("the template {} (prefab {}) is {}", settings.templateName, templatePrefab, FormatSize(*templateSize));
	}
	else
	{
		spdlog::warn("the size of the template prefab {} is not known: {}", templatePrefab, templateSize.GetError().message);
	}

	// The pack: the existing file, or a new pack.
	const auto packFile = folder / "pack.json";
	Pack pack {
	    .folder = {}, .id = settings.packId, .name = settings.packId, .version = "1.0.0", .description = {}, .resources = {}};
	if (std::filesystem::exists(packFile))
	{
		auto text = ReadFileBytes(packFile);
		auto parsed =
		    text ? moa_mod::objects::ParsePack(std::string_view(reinterpret_cast<const char*>(text->data()), text->size()))
		         : Result<Pack>(text.GetError());
		if (!parsed)
		{
			spdlog::error("{}: {}", packFile.string(), parsed.GetError().message);
			return EXIT_FAILURE;
		}
		if (parsed->id != settings.packId)
		{
			spdlog::error("{} has the pack id {}, not {}", packFile.string(), parsed->id, settings.packId);
			return EXIT_FAILURE;
		}
		pack = std::move(*parsed);
	}
	if (!settings.packName.empty())
	{
		pack.name = settings.packName;
	}
	if (!settings.packDescription.empty())
	{
		pack.description = settings.packDescription;
	}

	// The files of the resource.
	const auto meshPath = std::format("{}/{}.moamesh", k_ModelsFolder, settings.name);
	const auto modelPath = std::format("{}/{}{}", k_ModelsFolder, settings.name, settings.model.extension().string());
	std::vector<std::pair<std::string, std::vector<std::byte>>> files;
	auto meshBytes = unitymesh::WriteRuntimeMesh(*mesh);
	if (!meshBytes)
	{
		spdlog::error("{}", meshBytes.GetError().message);
		return EXIT_FAILURE;
	}
	files.emplace_back(meshPath, std::move(*meshBytes));
	files.emplace_back(modelPath, std::move(*modelBytes));

	PackResource resource;
	resource.name = settings.name;
	resource.templateName = settings.templateName;
	resource.prefab = settings.name;
	resource.model = modelPath;
	resource.mesh = meshPath;
	resource.scale = 1.0f;
	resource.pivot = PackPivot(settings.pivot);
	resource.collider = settings.collider;
	resource.credits = credits;
	resource.row.emplace_back("m_title", settings.title.empty() ? settings.name : settings.title);
	if (!settings.description.empty())
	{
		resource.row.emplace_back("m_description", settings.description);
	}
	for (size_t i = 0; i < mesh->subMeshMaterials.size(); ++i)
	{
		PackMaterial material;
		const auto index = mesh->subMeshMaterials[i];
		if (index < 0 || static_cast<size_t>(index) >= materials->size())
		{
			resource.materials.push_back(std::move(material));
			continue;
		}
		auto& runtime = (*materials)[static_cast<size_t>(index)];
		material.name = runtime.name;
		for (auto [kind, bytes, field] : {std::tuple {"base", &runtime.baseColourPng, &PackMaterial::base},
		                                  std::tuple {"normal", &runtime.normalPng, &PackMaterial::normal},
		                                  std::tuple {"mask", &runtime.maskPng, &PackMaterial::mask}})
		{
			if (bytes->empty())
			{
				continue;
			}
			const auto path = std::format("{}/{}_{}_{}.png", k_ModelsFolder, settings.name, i, kind);
			material.*field = path;
			files.emplace_back(path, std::move(*bytes));
		}
		resource.materials.push_back(std::move(material));
	}
	const auto replaced = moa_mod::objects::PutResource(pack, std::move(resource));
	const auto packText = moa_mod::objects::WritePack(pack);

	// Check the pack as the mod reads it, and the merge with the table of the game.
	auto check = moa_mod::objects::ParsePack(packText);
	if (!check)
	{
		spdlog::error("the new pack.json is not correct: {}", check.GetError().message);
		return EXIT_FAILURE;
	}
	const std::array packs {*check};
	auto merge = moa_mod::objects::MergeCarriableRows(*table, packs);
	if (!merge)
	{
		spdlog::error("the merge with the table of the game failed: {}", merge.GetError().message);
		return EXIT_FAILURE;
	}
	for (const auto& error : merge->errors)
	{
		spdlog::error("the mod will not add the pack {}: {}", error.pack, error.message);
	}
	if (!merge->errors.empty())
	{
		return EXIT_FAILURE;
	}
	for (const auto& merged : merge->merged)
	{
		spdlog::info("the game will get the resource {} (id {}, prefab {}, copy of {})", merged.name, merged.id,
		             merged.prefabPath, merged.templatePrefabPath);
	}
	if (!credits.Empty())
	{
		spdlog::info("credits: \"{}\" by {}, {}, licence {}", credits.title, credits.author, credits.source, credits.licence);
	}

	if (settings.dryRun)
	{
		spdlog::info("dry run: the tool writes nothing to {}", folder.string());
		return EXIT_SUCCESS;
	}
	for (const auto& [path, bytes] : files)
	{
		if (auto written = WriteFileBytes(folder / path, bytes); !written)
		{
			spdlog::error("{}", written.GetError().message);
			return EXIT_FAILURE;
		}
	}
	const auto packBytes = std::as_bytes(std::span(packText));
	if (auto written = WriteFileBytes(packFile, packBytes); !written)
	{
		spdlog::error("{}", written.GetError().message);
		return EXIT_FAILURE;
	}
	spdlog::info("{} the resource {} in {} ({} files)", replaced ? "replaced" : "added", settings.name, packFile.string(),
	             files.size() + 1);
	return EXIT_SUCCESS;
}

} // namespace moa::modeltool
