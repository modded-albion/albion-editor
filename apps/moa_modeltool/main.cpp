/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cctype>
#include <cstdlib>

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <vector>

#include <cxxopts.hpp>
#include <moa/common/BinaryReader.h>
#include <moa/common/ExportPath.h>
#include <moa/gltf/Gltf.h>
#include <moa/managed/MonoBehaviourReader.h>
#include <moa/managed/TypeDatabase.h>
#include <moa/unityfs/AssetSet.h>
#include <moa/unityfs/Bundle.h>
#include <moa/unityfs/BundleStreamWriter.h>
#include <moa/unityfs/ByteSource.h>
#include <moa/unityfs/Objects.h>
#include <moa/unityfs/SerializedFileWriter.h>
#include <moa/unitymesh/PrefabTree.h>
#include <moa/unitymesh/UnityMaterial.h>
#include <moa/unitymesh/UnityMesh.h>
#include <moa/unitymesh/UnityMeshWriter.h>
#include <moa/unitymesh/UnityModel.h>
#include <moa/unitymesh/UnityTexture.h>
#include <spdlog/spdlog.h>

#include "NewObject.h"

namespace
{
using moa::unityfs::AssetSet;
using moa::unityfs::ClassId;

constexpr auto k_DefaultOutput = "exports/models";

/// Refuse a path in a game folder. The tools never write there.
[[nodiscard]] bool IsInGameFolder(const std::filesystem::path& path)
{
	return moa::PathIsInGameFolder(path);
}

struct MeshEntry
{
	int64_t pathId;
	moa::unitymesh::MeshAsset asset;
};

/// Read every Mesh object of a node. Objects that do not read are counted, not fatal.
std::vector<MeshEntry> ReadMeshes(AssetSet& assets, const std::string& nodePath, size_t& failures)
{
	std::vector<MeshEntry> meshes;
	auto file = assets.File(nodePath);
	if (!file)
	{
		spdlog::error("{}", file.GetError().message);
		++failures;
		return meshes;
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(ClassId::Mesh))
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		auto asset = data ? moa::unitymesh::ReadMeshAsset(*data) : moa::Result<moa::unitymesh::MeshAsset>(data.GetError());
		if (!asset)
		{
			if (++failures <= 5)
			{
				spdlog::warn("mesh {}: {}", object.pathId, asset.GetError().message);
			}
			continue;
		}
		meshes.push_back({object.pathId, std::move(*asset)});
	}
	return meshes;
}

int List(AssetSet& assets, const std::string& nodePath)
{
	size_t failures = 0;
	const auto meshes = ReadMeshes(assets, nodePath, failures);
	for (const auto& [pathId, asset] : meshes)
	{
		const auto indices = asset.indexBuffer.size() / (asset.use32BitIndices ? 4 : 2);
		spdlog::info("{:>8} {:>8} vertices {:>9} indices {:>2} sub-meshes {:<4} {}{}", pathId, asset.vertexCount, indices,
		             asset.subMeshes.size(), asset.streamData.size != 0 ? "resS" : "", asset.name,
		             asset.compression != 0 ? " (compressed)" : "");
	}
	spdlog::info("{} meshes read, {} not read", meshes.size(), failures);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int ExportOne(AssetSet& assets, const std::string& nodePath, int64_t pathId, const std::filesystem::path& output)
{
	auto mesh = moa::unitymesh::LoadMesh(assets, nodePath, pathId);
	if (!mesh)
	{
		spdlog::error("{}", mesh.GetError().message);
		return EXIT_FAILURE;
	}
	std::error_code error;
	std::filesystem::create_directories(output.parent_path(), error);
	if (auto written = moa::gltf::WriteFile(*mesh, output); !written)
	{
		spdlog::error("{}", written.GetError().message);
		return EXIT_FAILURE;
	}
	size_t triangles = 0;
	for (const auto& subMesh : mesh->subMeshes)
	{
		triangles += subMesh.indices.size() / 3;
	}
	spdlog::info("wrote '{}' ({} vertices, {} triangles, {} sub-meshes) to {}", mesh->name, mesh->VertexCount(), triangles,
	             mesh->subMeshes.size(), output.string());
	return EXIT_SUCCESS;
}

/// Decode every mesh of a node without writing a file, and count the results.
int Check(AssetSet& assets, const std::string& nodePath)
{
	size_t failures = 0;
	const auto meshes = ReadMeshes(assets, nodePath, failures);
	size_t decoded = 0;
	size_t compressed = 0;
	size_t notDecoded = 0;
	size_t vertices = 0;
	for (const auto& [pathId, asset] : meshes)
	{
		if (asset.compression != 0)
		{
			++compressed;
			continue;
		}
		auto mesh = moa::unitymesh::LoadMesh(assets, nodePath, pathId);
		if (!mesh)
		{
			if (++notDecoded <= 5)
			{
				spdlog::warn("mesh {}: {}", pathId, mesh.GetError().message);
			}
			continue;
		}
		++decoded;
		vertices += mesh->VertexCount();
	}
	spdlog::info("{}: {} meshes read, {} not read; {} decoded ({} vertices), {} compressed (not supported), {} not decoded",
	             nodePath, meshes.size(), failures, decoded, vertices, compressed, notDecoded);
	return failures == 0 && notDecoded == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

[[nodiscard]] std::string Hex(std::span<const std::byte> bytes, size_t limit)
{
	std::string text;
	for (size_t i = 0; i < std::min(bytes.size(), limit); ++i)
	{
		text += std::format("{:02x}", static_cast<unsigned>(bytes[i]));
	}
	return bytes.size() > limit ? text + "..." : text;
}

/// Check the Mesh writer on every mesh of a node: write what the reader read and compare the bytes, and encode the
/// decoded vertices again and compare them with the vertex bytes of the game.
int CheckWrite(AssetSet& assets, const std::string& nodePath)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		spdlog::error("{}", file.GetError().message);
		return EXIT_FAILURE;
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	size_t meshes = 0;
	size_t objectsExact = 0;
	size_t verticesChecked = 0;
	size_t verticesExact = 0;
	size_t verticesWithBaseExact = 0;
	std::map<std::string, size_t> levels;
	std::map<size_t, size_t> skinSizes;
	std::map<std::string, size_t> differences;
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(ClassId::Mesh))
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		if (!data)
		{
			continue;
		}
		auto asset = moa::unitymesh::ReadMeshAsset(*data);
		if (!asset)
		{
			continue;
		}
		++meshes;
		const auto written = moa::unitymesh::WriteMeshAsset(*asset);
		if (written == *data)
		{
			++objectsExact;
		}
		else if (differences.size() < 5)
		{
			const auto at = std::ranges::mismatch(written, *data).in1 - written.begin();
			differences[std::format("{} '{}': size {} vs {}, first difference at {}", object.pathId, asset->name,
			                        written.size(), data->size(), at)] = 1;
		}
		++levels[Hex(asset->raw.levelsOfDetail, 48)];
		++skinSizes[asset->raw.shapesAndSkin.size()];

		if (asset->compression != 0 || asset->vertexCount == 0)
		{
			continue;
		}
		std::vector<std::byte> vertexBytes = asset->vertexData;
		if (asset->streamData.size != 0)
		{
			auto stream = moa::unitymesh::ReadStreamRange(assets, asset->streamData, 0, asset->streamData.size);
			if (!stream)
			{
				continue;
			}
			vertexBytes = std::move(*stream);
		}
		auto mesh = moa::unitymesh::DecodeMesh(*asset, vertexBytes);
		if (!mesh)
		{
			continue;
		}
		++verticesChecked;
		size_t end = 0;
		static_cast<void>(moa::unitymesh::LayOutStreams(*asset, &end));
		const auto used = std::span(vertexBytes).first(std::min(end, vertexBytes.size()));
		if (auto encoded = moa::unitymesh::EncodeVertices(*mesh, *asset); encoded && std::ranges::equal(*encoded, used))
		{
			++verticesExact;
		}
		if (auto encoded = moa::unitymesh::EncodeVertices(*mesh, *asset, vertexBytes);
		    encoded && std::ranges::equal(*encoded, vertexBytes))
		{
			++verticesWithBaseExact;
		}
	}
	spdlog::info("{}: {} meshes; the writer gives the same bytes for {}", nodePath, meshes, objectsExact);
	spdlog::info("vertices: {} meshes decoded; encoded again without a base: {} byte-exact; with the base: {} byte-exact",
	             verticesChecked, verticesExact, verticesWithBaseExact);
	for (const auto& [text, count] : differences)
	{
		spdlog::info("  difference: {}", text);
	}
	for (const auto& [size, count] : skinSizes)
	{
		spdlog::info("  blend shape and skin part of {} bytes: {} meshes", size, count);
	}
	std::vector<std::pair<std::string, size_t>> sorted(levels.begin(), levels.end());
	std::ranges::sort(sorted, std::greater {}, &std::pair<std::string, size_t>::second);
	for (size_t i = 0; i < std::min<size_t>(sorted.size(), 6); ++i)
	{
		spdlog::info("  level of detail part {}: {} meshes", sorted[i].first, sorted[i].second);
	}
	return objectsExact == meshes ? EXIT_SUCCESS : EXIT_FAILURE;
}

[[nodiscard]] std::string SafeFileName(const std::string& name)
{
	std::string result = name;
	std::ranges::replace_if(
	    result, [](char c) { return std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos || c < 32; }, '_');
	return result.empty() ? "mesh" : result;
}
int CheckMaterials(AssetSet& assets, const std::string& nodePath, size_t decodeLimit)
{
	auto file = assets.File(nodePath);
	if (!file)
	{
		spdlog::error("{}", file.GetError().message);
		return EXIT_FAILURE;
	}
	const auto* node = assets.GetBundle().FindNode(nodePath);
	struct Counts
	{
		size_t read = 0;
		size_t failed = 0;
	};
	std::map<int32_t, Counts> byClass;
	std::map<int32_t, size_t> formats;
	size_t decoded = 0;
	size_t decodeFailed = 0;
	size_t shown = 0;
	for (const auto& object : (*file)->GetObjects())
	{
		const auto classId = object.classId;
		if (classId != 21 && classId != 23 && classId != 28 && classId != 33 && classId != 137)
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		if (!data)
		{
			++byClass[classId].failed;
			continue;
		}
		std::string error;
		if (classId == 28)
		{
			if (auto texture = moa::unitymesh::ReadTextureAsset(*data); texture)
			{
				++formats[texture->format];
				if (decoded + decodeFailed < decodeLimit)
				{
					auto image = moa::unitymesh::LoadTexture(assets, nodePath, {.fileId = 0, .pathId = object.pathId}, 1024);
					if (image)
					{
						++decoded;
					}
					else
					{
						++decodeFailed;
						if (++shown <= 5)
						{
							spdlog::warn("decode of texture {}: {}", object.pathId, image.GetError().message);
						}
					}
				}
			}
			else
			{
				error = texture.GetError().message;
			}
		}
		else if (classId == 21)
		{
			if (auto material = moa::unitymesh::ReadMaterialAsset(*data); !material)
			{
				error = material.GetError().message;
			}
		}
		else if (classId == 33)
		{
			if (auto filter = moa::unitymesh::ReadMeshFilter(*data); !filter)
			{
				error = filter.GetError().message;
			}
		}
		else if (auto renderer = moa::unitymesh::ReadRenderer(classId, *data); !renderer)
		{
			error = renderer.GetError().message;
		}

		auto& counts = byClass[classId];
		if (error.empty())
		{
			++counts.read;
		}
		else
		{
			++counts.failed;
			if (++shown <= 5)
			{
				spdlog::warn("class {} object {}: {}", classId, object.pathId, error);
			}
		}
	}
	size_t failures = decodeFailed;
	for (const auto& [classId, counts] : byClass)
	{
		spdlog::info("{}: class {:>3}: {} read, {} not read", nodePath, classId, counts.read, counts.failed);
		failures += counts.failed;
	}
	std::string formatList;
	for (const auto& [format, count] : formats)
	{
		formatList += std::format(" {}:{}", format, count);
	}
	spdlog::info("{}: texture formats (format:count){}", nodePath, formatList);
	spdlog::info("{}: {} textures decoded (largest side 1024 or less), {} not decoded", nodePath, decoded, decodeFailed);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int ExportObject(AssetSet& assets, const std::string& nodePath, const std::string& gameObject, bool withChildren,
                 uint32_t maxTextureSize, const std::filesystem::path& output)
{
	int64_t pathId = 0;
	if (!gameObject.empty() && std::ranges::all_of(gameObject, [](char c) { return c >= '0' && c <= '9'; }))
	{
		pathId = std::stoll(gameObject);
	}
	else
	{
		auto found = moa::unitymesh::FindGameObject(assets, nodePath, gameObject);
		if (!found)
		{
			spdlog::error("{}", found.GetError().message);
			return EXIT_FAILURE;
		}
		pathId = *found;
	}

	std::vector<std::string> warnings;
	auto model = moa::unitymesh::BuildModel(assets, nodePath, pathId,
	                                        {.maxTextureSize = maxTextureSize, .withChildren = withChildren}, &warnings);
	for (const auto& warning : warnings)
	{
		spdlog::warn("{}", warning);
	}
	if (!model)
	{
		spdlog::error("{}", model.GetError().message);
		return EXIT_FAILURE;
	}
	std::filesystem::create_directories(output.parent_path());
	if (auto written = moa::gltf::WriteModelFile(*model, output); !written)
	{
		spdlog::error("{}", written.GetError().message);
		return EXIT_FAILURE;
	}
	size_t triangles = 0;
	for (const auto& mesh : model->meshes)
	{
		for (const auto& subMesh : mesh.subMeshes)
		{
			triangles += subMesh.indices.size() / 3;
		}
	}
	spdlog::info("wrote GameObject {} to {}: {} nodes, {} meshes ({} triangles), {} materials, {} images, {} warnings", pathId,
	             output.string(), model->nodes.size(), model->meshes.size(), triangles, model->materials.size(),
	             model->images.size(), warnings.size());
	return EXIT_SUCCESS;
}

/// The only folder where import writes a changed copy of the game data, relative to the working folder.
constexpr auto k_ImportFolder = moa::k_GameDataExportFolder;

/// Return true if the path is in the folder (both made absolute, with no case difference).
[[nodiscard]] bool IsInFolder(const std::filesystem::path& path, const std::filesystem::path& folder)
{
	const auto absolute = std::filesystem::weakly_canonical(std::filesystem::absolute(path)).string();
	const auto root = std::filesystem::weakly_canonical(std::filesystem::absolute(folder)).string();
	return absolute.size() > root.size() &&
	       std::equal(root.begin(), root.end(), absolute.begin(),
	                  [](char a, char b) {
		                  return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
	                  }) &&
	       (absolute[root.size()] == '\\' || absolute[root.size()] == '/');
}

struct ImportSettings
{
	std::filesystem::path bundlePath;
	std::string nodePath;
	std::string mesh; ///< A name or a path id.
	std::filesystem::path model;
	std::filesystem::path output;
	bool dryRun = false;
	bool force = false;
	bool dropSkin = false;
	bool keepBlockGrid = false;
};

/// Replace one Mesh of the game data with the first mesh of a glTF or GLB file, and write a changed copy of the
/// bundle. The original file does not change.
int Import(AssetSet& assets, const ImportSettings& settings)
{
	if (!settings.dryRun)
	{
		if (!IsInFolder(settings.output, k_ImportFolder))
		{
			spdlog::error("import writes only in {}; {} is not in it", k_ImportFolder, settings.output.string());
			return EXIT_FAILURE;
		}
		if (IsInGameFolder(settings.output) ||
		    std::filesystem::weakly_canonical(settings.output) == std::filesystem::weakly_canonical(settings.bundlePath))
		{
			spdlog::error("the output {} is a game file; the tool never writes there", settings.output.string());
			return EXIT_FAILURE;
		}
	}

	auto file = assets.File(settings.nodePath);
	if (!file)
	{
		spdlog::error("{}", file.GetError().message);
		return EXIT_FAILURE;
	}
	const auto* node = assets.GetBundle().FindNode(settings.nodePath);

	// Find the Mesh by path id, or by a name that only one Mesh has.
	const moa::unityfs::ObjectInfo* target = nullptr;
	moa::unitymesh::MeshAsset original;
	const bool byId = !settings.mesh.empty() && std::ranges::all_of(settings.mesh, [](char c) { return std::isdigit(c) != 0; });
	std::vector<int64_t> matches;
	for (const auto& object : (*file)->GetObjects())
	{
		if (object.classId != static_cast<int32_t>(ClassId::Mesh))
		{
			continue;
		}
		if (byId && object.pathId != std::stoll(settings.mesh))
		{
			continue;
		}
		auto data = (*file)->ReadObject(assets.GetBundle(), *node, object);
		auto asset = data ? moa::unitymesh::ReadMeshAsset(*data) : moa::Result<moa::unitymesh::MeshAsset>(data.GetError());
		if (!asset || (!byId && asset->name != settings.mesh))
		{
			continue;
		}
		matches.push_back(object.pathId);
		target = &object;
		original = std::move(*asset);
	}
	if (matches.size() != 1)
	{
		spdlog::error("{} meshes in {} match '{}'{}", matches.size(), settings.nodePath, settings.mesh,
		              matches.empty() ? "" : "; give a path id");
		for (size_t i = 0; i < std::min<size_t>(matches.size(), 10); ++i)
		{
			spdlog::error("  path id {}", matches[i]);
		}
		return EXIT_FAILURE;
	}

	auto model = moa::gltf::ReadFile(settings.model);
	if (!model)
	{
		spdlog::error("{}: {}", settings.model.string(), model.GetError().message);
		return EXIT_FAILURE;
	}
	// The renderers that use the mesh have one material for each sub-mesh. Another sub-mesh count leaves a material
	// without geometry or geometry without a material.
	if (model->subMeshes.size() != original.subMeshes.size() && !settings.force)
	{
		spdlog::error("the model has {} sub-meshes, but '{}' has {} (one for each material slot); give --force to "
		              "import it anyway",
		              model->subMeshes.size(), original.name, original.subMeshes.size());
		return EXIT_FAILURE;
	}

	std::vector<std::string> warnings;
	auto replaced = moa::unitymesh::ReplaceGeometry(original, *model, {.dropSkinAndShapes = settings.dropSkin}, &warnings);
	if (!replaced)
	{
		spdlog::error("{}{}", replaced.GetError().message,
		              original.bindPoseCount != 0 || original.blendShapeCount != 0 ? "; give --drop-skin to remove them" : "");
		return EXIT_FAILURE;
	}
	auto bytes = moa::unitymesh::WriteMeshAsset(*replaced);
	spdlog::info("mesh '{}' (path id {}): {} vertices and {} sub-meshes become {} vertices and {} sub-meshes", original.name,
	             target->pathId, original.vertexCount, original.subMeshes.size(), replaced->vertexCount,
	             replaced->subMeshes.size());
	spdlog::info("the object grows from {} to {} bytes; data in the object: {}", target->byteSize, bytes.size(),
	             original.streamData.size == 0 ? "before and after" : "after (it was in the stream file)");
	spdlog::info("new bounds: centre ({:.3f}, {:.3f}, {:.3f}), extent ({:.3f}, {:.3f}, {:.3f})", replaced->center[0],
	             replaced->center[1], replaced->center[2], replaced->extent[0], replaced->extent[1], replaced->extent[2]);
	for (const auto& warning : warnings)
	{
		spdlog::warn("{}", warning);
	}
	if (settings.dryRun)
	{
		spdlog::info("dry run: nothing written");
		return EXIT_SUCCESS;
	}

	const std::vector<moa::unityfs::ObjectReplacement> replacements {{.pathId = target->pathId, .data = std::move(bytes)}};
	auto content = moa::unityfs::RewriteSerializedFile(assets.GetBundle(), *node, **file, replacements);
	if (!content)
	{
		spdlog::error("{}", content.GetError().message);
		return EXIT_FAILURE;
	}
	const std::vector<moa::unityfs::NodeChange> changes {{.path = settings.nodePath, .content = std::move(*content)}};
	auto report = moa::unityfs::WriteChangedBundle(assets.GetBundle(), changes, settings.output,
	                                               {.keepBlockGrid = settings.keepBlockGrid});
	if (!report)
	{
		spdlog::error("{}", report.GetError().message);
		return EXIT_FAILURE;
	}
	spdlog::info("wrote {} ({} bytes) in {:.1f} s: {} blocks copied, {} blocks encoded", settings.output.string(),
	             report->bytesWritten, report->seconds, report->blocksCopied, report->blocksEncoded);

	// Read the new mesh back from the copy.
	auto source = moa::unityfs::OpenFileSource(settings.output);
	auto copy = source ? moa::unityfs::Bundle::Open(std::move(*source)) : moa::Result<moa::unityfs::Bundle>(source.GetError());
	if (!copy)
	{
		spdlog::error("the copy does not open: {}", copy.GetError().message);
		return EXIT_FAILURE;
	}
	AssetSet copyAssets(*copy);
	auto mesh = moa::unitymesh::LoadMesh(copyAssets, settings.nodePath, target->pathId);
	if (!mesh)
	{
		spdlog::error("the new mesh does not read from the copy: {}", mesh.GetError().message);
		return EXIT_FAILURE;
	}
	spdlog::info("check: the copy gives '{}' with {} vertices and {} sub-meshes", mesh->name, mesh->VertexCount(),
	             mesh->subMeshes.size());
	return EXIT_SUCCESS;
}

/// Decode one Texture2D and write it as a PNG file, the top row first.
int ExportTexture(AssetSet& assets, const std::string& nodePath, int64_t pathId, uint32_t maxSize,
                  const std::filesystem::path& output)
{
	auto image = moa::unitymesh::LoadTexture(assets, nodePath, {.fileId = 0, .pathId = pathId}, maxSize);
	if (!image)
	{
		spdlog::error("{}", image.GetError().message);
		return EXIT_FAILURE;
	}
	auto png = moa::gltf::EncodePng(*image);
	if (!png)
	{
		spdlog::error("{}", png.GetError().message);
		return EXIT_FAILURE;
	}
	std::ofstream file(output, std::ios::binary);
	file.write(reinterpret_cast<const char*>(png->data()), static_cast<std::streamsize>(png->size()));
	if (!file)
	{
		spdlog::error("{} does not write", output.string());
		return EXIT_FAILURE;
	}
	spdlog::info("'{}' ({}x{}) is written to {}", image->name, image->width, image->height, output.string());
	return EXIT_SUCCESS;
}

/// Return the name at the start of an object: most asset classes (Mesh, Material, Texture2D) start with it.
std::string ObjectName(AssetSet& assets, const moa::unityfs::ObjectLocation& location)
{
	std::array<std::byte, 256> head {};
	const auto size = static_cast<size_t>(std::min<uint64_t>(head.size(), location.object->byteSize));
	if (!assets.ReadPart(location, 0, std::span(head).first(size)))
	{
		return "?";
	}
	moa::BinaryReader reader(std::span<const std::byte>(head).first(size));
	auto name = moa::unityfs::ReadAlignedString(reader);
	return reader.Failed() ? std::string("?") : name;
}

/// The readers and the options of the prefab print.
struct PrefabPrinter
{
	AssetSet& assets;
	std::string nodePath;
	const moa::managed::TypeDatabase* types = nullptr;

	/// Give the details of one component: the mesh of a MeshFilter, the materials of a renderer, the fields of a
	/// script.
	[[nodiscard]] std::string Detail(const moa::unitymesh::PrefabComponent& component)
	{
		auto location = assets.Resolve(nodePath, component.pointer);
		if (!location)
		{
			return location.GetError().message;
		}
		auto data = assets.Read(*location);
		if (!data)
		{
			return data.GetError().message;
		}
		if (component.classId == static_cast<int32_t>(ClassId::MeshFilter))
		{
			auto filter = moa::unitymesh::ReadMeshFilter(*data);
			if (!filter || filter->mesh.IsNull())
			{
				return "no mesh";
			}
			auto mesh = assets.Resolve(location->node->path, filter->mesh);
			return mesh ? std::format("mesh '{}' ({}:{})", ObjectName(assets, *mesh), mesh->node->path, mesh->object->pathId)
			            : mesh.GetError().message;
		}
		if (component.classId == static_cast<int32_t>(ClassId::MeshRenderer) ||
		    component.classId == static_cast<int32_t>(ClassId::SkinnedMeshRenderer))
		{
			auto renderer = moa::unitymesh::ReadRenderer(component.classId, *data);
			if (!renderer)
			{
				return renderer.GetError().message;
			}
			std::string text = "materials";
			for (const auto& pointer : renderer->materials)
			{
				auto material = assets.Resolve(location->node->path, pointer);
				if (!material)
				{
					text += " (none)";
					continue;
				}
				auto materialData = assets.Read(*material);
				auto asset = materialData ? moa::unitymesh::ReadMaterialAsset(*materialData)
				                          : moa::Result<moa::unitymesh::MaterialAsset>(materialData.GetError());
				text += asset ? std::format(" '{}' (shader {}:{})", asset->name, asset->shader.fileId, asset->shader.pathId)
				              : std::format(" ({})", asset.GetError().message);
			}
			return text;
		}
		if (component.classId == static_cast<int32_t>(ClassId::MonoBehaviour) && types != nullptr && !component.script.empty())
		{
			auto header = moa::unityfs::ReadMonoBehaviourHeader(*data);
			if (!header)
			{
				return header.GetError().message;
			}
			auto fields = moa::managed::ReadScriptFields(*data, header->scriptDataOffset, *types, component.script);
			return fields ? fields->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)
			              : std::format("(the fields do not read: {})", fields.GetError().message);
		}
		return {};
	}

	void Print(const moa::unitymesh::PrefabNode& node, int depth)
	{
		spdlog::info("{:{}}{}{} layer {} position ({:.2f}, {:.2f}, {:.2f}) scale ({:.2f}, {:.2f}, {:.2f})", "", depth * 2,
		             node.name, node.active ? "" : " (inactive)", node.layer, node.position[0], node.position[1],
		             node.position[2], node.scale[0], node.scale[1], node.scale[2]);
		for (const auto& component : node.components)
		{
			if (component.classId == static_cast<int32_t>(ClassId::Transform))
			{
				continue;
			}
			const auto className = moa::unitymesh::UnityClassName(component.classId);
			const auto name = !component.script.empty() ? component.script
			                  : className.empty()       ? std::format("class {}", component.classId)
			                                            : std::string(className);
			spdlog::info("{:{}}- {} {}", "", depth * 2 + 2, name, Detail(component));
		}
		for (const auto& child : node.children)
		{
			Print(child, depth + 1);
		}
	}
};

/// Print the tree of a prefab: each GameObject, its components and their main data.
int PrintPrefab(AssetSet& assets, const std::string& nodePath, int64_t gameObject, const moa::managed::TypeDatabase* types)
{
	const moa::unitymesh::PrefabObjectReader read =
	    [&](const moa::unityfs::PPtr& pointer) -> moa::Result<moa::unitymesh::PrefabObject> {
		auto location = assets.Resolve(nodePath, pointer);
		if (!location)
		{
			return location.GetError();
		}
		auto data = assets.Read(*location);
		if (!data)
		{
			return data.GetError();
		}
		return moa::unitymesh::PrefabObject {.classId = location->object->classId, .data = std::move(*data)};
	};
	const moa::unitymesh::ScriptNameReader scriptName = [&](const moa::unityfs::PPtr& pointer) {
		auto script = assets.Script(nodePath, pointer);
		return script ? (*script)->FullName() : std::string();
	};
	auto tree = moa::unitymesh::ReadPrefabTree(gameObject, read, scriptName);
	if (!tree)
	{
		spdlog::error("{}", tree.GetError().message);
		return EXIT_FAILURE;
	}
	PrefabPrinter printer {.assets = assets, .nodePath = nodePath, .types = types};
	printer.Print(*tree, 0);
	spdlog::info("{} GameObjects", tree->Count());
	return EXIT_SUCCESS;
}

/// Read the paths of the ResourceManager: each path that `Resources.Load` takes.
moa::Result<std::vector<moa::unityfs::ResourceEntry>> ReadResourcePaths(AssetSet& assets)
{
	constexpr std::string_view k_Managers = "globalgamemanagers";
	auto managers = assets.File(k_Managers);
	if (!managers)
	{
		return managers.GetError();
	}
	const auto& objects = (*managers)->GetObjects();
	const auto found =
	    std::ranges::find(objects, static_cast<int32_t>(ClassId::ResourceManager), &moa::unityfs::ObjectInfo::classId);
	if (found == objects.end())
	{
		return moa::MakeError("the bundle has no ResourceManager");
	}
	auto data = (*managers)->ReadObject(assets.GetBundle(), *assets.GetBundle().FindNode(k_Managers), *found);
	if (!data)
	{
		return data.GetError();
	}
	return moa::unityfs::ReadResourceContainer(*data);
}

/// List the paths of the ResourceManager that match a regular expression, and print the tree of each GameObject.
/// With `pathsOnly`, print only the paths. Without a resource expression, print the tree of a GameObject of the node by
/// its name.
int InspectPrefab(AssetSet& assets, const std::string& nodePath, const std::string& resource, const std::string& gameObject,
                  size_t limit, bool pathsOnly, const std::filesystem::path& typesPath)
{
	std::optional<moa::managed::TypeDatabase> types;
	if (!typesPath.empty())
	{
		auto loaded = moa::managed::TypeDatabase::LoadFile(typesPath);
		if (!loaded)
		{
			spdlog::error("{}", loaded.GetError().message);
			return EXIT_FAILURE;
		}
		types = std::move(*loaded);
	}
	const auto* typeDatabase = types ? &*types : nullptr;

	if (resource.empty())
	{
		auto pathId = moa::unitymesh::FindGameObject(assets, nodePath, gameObject);
		if (!pathId)
		{
			spdlog::error("{}", pathId.GetError().message);
			return EXIT_FAILURE;
		}
		return PrintPrefab(assets, nodePath, *pathId, typeDatabase);
	}

	auto entries = ReadResourcePaths(assets);
	if (!entries)
	{
		spdlog::error("{}", entries.GetError().message);
		return EXIT_FAILURE;
	}
	const std::regex filter(resource, std::regex::icase);
	size_t matches = 0;
	int result = EXIT_SUCCESS;
	for (const auto& entry : *entries)
	{
		if (!std::regex_search(entry.path, filter) || ++matches > limit)
		{
			continue;
		}
		auto location = assets.Resolve("globalgamemanagers", entry.object);
		if (!location)
		{
			spdlog::warn("{}: {}", entry.path, location.GetError().message);
			continue;
		}
		const auto classId = location->object->classId;
		const auto className = moa::unitymesh::UnityClassName(classId);
		spdlog::info("{} -> {}:{} {}", entry.path, location->node->path, location->object->pathId,
		             className.empty() ? std::format("class {}", classId) : std::string(className));
		if (!pathsOnly && classId == static_cast<int32_t>(ClassId::GameObject) &&
		    PrintPrefab(assets, location->node->path, location->object->pathId, typeDatabase) != EXIT_SUCCESS)
		{
			result = EXIT_FAILURE;
		}
	}
	spdlog::info("{} of {} resource paths match{}", matches, entries->size(),
	             matches > limit ? std::format(" (the first {} are shown)", limit) : std::string());
	return result;
}

/// Read the arguments of the command new-object and run it.
int NewObjectCommand(AssetSet& assets, const cxxopts::ParseResult& args)
{
	if (args.count("input") == 0 || args.count("name") == 0 || args.count("pack-id") == 0)
	{
		spdlog::error("new-object needs --input, --name and --pack-id");
		return EXIT_FAILURE;
	}
	const auto text = [&args](const char* key) {
		return args.count(key) != 0 || args[key].has_default() ? args[key].as<std::string>() : std::string();
	};
	moa::modeltool::NewObjectSettings settings;
	settings.model = text("input");
	settings.output = text("output");
	settings.packId = text("pack-id");
	settings.packName = text("pack-name");
	settings.packDescription = text("pack-description");
	settings.name = text("name");
	settings.templateName = text("template");
	settings.title = text("title");
	settings.description = text("description");
	settings.fitTo = text("fit-to");
	settings.dryRun = args.count("dry-run") != 0;
	settings.credits = {.title = text("credit-title"),
	                    .author = text("credit-author"),
	                    .source = text("credit-source"),
	                    .licence = text("licence")};
	if (args.count("scale") != 0)
	{
		settings.scale = args["scale"].as<float>();
	}
	if (args.count("size-metres") != 0)
	{
		settings.sizeMetres = args["size-metres"].as<float>();
	}
	if (static_cast<int>(settings.scale.has_value()) + static_cast<int>(settings.sizeMetres.has_value()) +
	        static_cast<int>(!settings.fitTo.empty()) >
	    1)
	{
		spdlog::error("give only one of --scale, --size-metres and --fit-to");
		return EXIT_FAILURE;
	}
	const std::map<std::string, moa::unitymesh::SizeAxis> axes {{"longest", moa::unitymesh::SizeAxis::Longest},
	                                                            {"x", moa::unitymesh::SizeAxis::X},
	                                                            {"y", moa::unitymesh::SizeAxis::Y},
	                                                            {"z", moa::unitymesh::SizeAxis::Z}};
	const std::map<std::string, moa::unitymesh::RuntimeUpAxis> ups {{"y", moa::unitymesh::RuntimeUpAxis::Y},
	                                                                {"z", moa::unitymesh::RuntimeUpAxis::Z}};
	const std::map<std::string, moa::unitymesh::RuntimePivot> pivots {
	    {"bottom-centre", moa::unitymesh::RuntimePivot::BottomCentre},
	    {"centre", moa::unitymesh::RuntimePivot::Centre},
	    {"origin", moa::unitymesh::RuntimePivot::Origin}};
	const std::map<std::string, moa_mod::objects::ColliderMode> colliders {
	    {"template", moa_mod::objects::ColliderMode::Template},
	    {"box", moa_mod::objects::ColliderMode::Box},
	    {"mesh", moa_mod::objects::ColliderMode::Mesh}};
	const auto choose = [&text](const char* key, const auto& choices, auto& target) {
		const auto found = choices.find(text(key));
		if (found == choices.end())
		{
			spdlog::error("--{} {} is not known", key, text(key));
			return false;
		}
		target = found->second;
		return true;
	};
	if (!choose("size-axis", axes, settings.sizeAxis) || !choose("up", ups, settings.up) ||
	    !choose("pivot", pivots, settings.pivot) || !choose("collider", colliders, settings.collider))
	{
		return EXIT_FAILURE;
	}
	if (!settings.output.empty() && IsInGameFolder(settings.output))
	{
		spdlog::error("the output {} is in a game folder; the tool never writes there", settings.output.string());
		return EXIT_FAILURE;
	}
	return moa::modeltool::NewObject(assets, settings);
}

} // namespace

int main(int argc, char* argv[])
{
	cxxopts::Options options("moa_modeltool", "Export the meshes of Masters of Albion to glTF and GLB");
	options.add_options() //
	    ("command",
	     "list, check, check-write, check-materials, export, export-all, export-object, export-texture, import, "
	     "inspect-prefab or new-object",
	     cxxopts::value<std::string>())                                                                                   //
	    ("bundle", "The bundle file (data.unity3d)", cxxopts::value<std::string>())                                       //
	    ("n,node", "The serialized file in the bundle", cxxopts::value<std::string>()->default_value("resources.assets")) //
	    ("p,path-id", "The Mesh (or for export-texture, the Texture2D) object to export", cxxopts::value<int64_t>())      //
	    ("name", "The name of the Mesh to export", cxxopts::value<std::string>())                                         //
	    ("f,filter", "A regular expression on the mesh names for export-all",
	     cxxopts::value<std::string>()->default_value(".*"))                                                         //
	    ("l,limit", "The most meshes that export-all writes", cxxopts::value<size_t>()->default_value("50"))         //
	    ("o,output", "The output file (.glb or .gltf), or the folder for export-all", cxxopts::value<std::string>()) //
	    ("format", "glb or gltf, for export-all", cxxopts::value<std::string>()->default_value("glb"))               //
	    ("g,game-object", "The GameObject for export-object: a name or a path id", cxxopts::value<std::string>())    //
	    ("with-children", "export-object: also export the children of the GameObject")                               //
	    ("max-texture", "export-object: the largest side of an image (0: no limit)",
	     cxxopts::value<uint32_t>()->default_value("2048"))                                        //
	    ("mesh", "import: the Mesh to replace, by name or path id", cxxopts::value<std::string>()) //
	    ("i,input", "import: the glTF or GLB model", cxxopts::value<std::string>())                //
	    ("dry-run", "import: show what changes, and write nothing")                                //
	    ("force", "import: allow another sub-mesh count")                                          //
	    ("drop-skin", "import: remove the blend shapes and the skin of the mesh")                  //
	    ("keep-block-grid", "import: keep the block grid of the original (faster; see the notes)") //
	    ("resource", "inspect-prefab: a regular expression on the paths that Resources.Load takes",
	     cxxopts::value<std::string>())                                           //
	    ("paths-only", "inspect-prefab: print the resource paths, not the trees") //
	    ("types", "inspect-prefab: a types.jsonl file of the managed types, to print the fields of scripts",
	     cxxopts::value<std::string>())                                                                //
	    ("pack-id", "new-object: the id of the pack, [a-z0-9_-]{1,32}", cxxopts::value<std::string>()) //
	    ("pack-name", "new-object: the name of the pack", cxxopts::value<std::string>())               //
	    ("pack-description", "new-object: the description of the pack", cxxopts::value<std::string>()) //
	    ("template", "new-object: the carried resource that the mod copies",
	     cxxopts::value<std::string>()->default_value("Wood"))                                                            //
	    ("title", "new-object: the title of the resource in the game", cxxopts::value<std::string>())                     //
	    ("description", "new-object: the description of the resource in the game", cxxopts::value<std::string>())         //
	    ("scale", "new-object: a fixed scale of the model", cxxopts::value<float>())                                      //
	    ("size-metres", "new-object: the length in the game of the side --size-axis, in metres", cxxopts::value<float>()) //
	    ("size-axis", "new-object: longest, x, y (height) or z", cxxopts::value<std::string>()->default_value("longest")) //
	    ("fit-to", "new-object: a GameObject of the game; the model gets the length of its longest side",
	     cxxopts::value<std::string>())                                                                           //
	    ("up", "new-object: the up axis of the model, y or z", cxxopts::value<std::string>()->default_value("y")) //
	    ("pivot", "new-object: bottom-centre, centre or origin",
	     cxxopts::value<std::string>()->default_value("bottom-centre"))                                        //
	    ("collider", "new-object: template, box or mesh", cxxopts::value<std::string>()->default_value("box")) //
	    ("credit-title", "new-object: the title of the model for the credits", cxxopts::value<std::string>())  //
	    ("credit-author", "new-object: the author of the model", cxxopts::value<std::string>())                //
	    ("credit-source", "new-object: the web page of the model", cxxopts::value<std::string>())              //
	    ("licence", "new-object: the licence of the model", cxxopts::value<std::string>())                     //
	    ("h,help", "Show this help");
	options.parse_positional({"command", "bundle"});
	options.positional_help("<list|check|check-write|check-materials|export|export-all|export-object|export-texture|import|"
	                        "inspect-prefab|new-object> <bundle>");

	cxxopts::ParseResult args;
	try
	{
		args = options.parse(argc, argv);
	}
	catch (const cxxopts::exceptions::exception& error)
	{
		spdlog::error("{}", error.what());
		return EXIT_FAILURE;
	}
	if (args.count("help") != 0 || args.count("command") == 0 || args.count("bundle") == 0)
	{
		spdlog::info("{}", options.help());
		return args.count("help") != 0 ? EXIT_SUCCESS : EXIT_FAILURE;
	}

	auto source = moa::unityfs::FileSource::Open(args["bundle"].as<std::string>());
	if (!source)
	{
		spdlog::error("{}", source.GetError().message);
		return EXIT_FAILURE;
	}
	auto bundle = moa::unityfs::Bundle::Open(std::move(*source));
	if (!bundle)
	{
		spdlog::error("{}", bundle.GetError().message);
		return EXIT_FAILURE;
	}
	AssetSet assets(*bundle);
	const auto command = args["command"].as<std::string>();
	const auto nodePath = args["node"].as<std::string>();

	if (command == "list")
	{
		return List(assets, nodePath);
	}
	if (command == "check-materials")
	{
		return CheckMaterials(assets, args["node"].as<std::string>(), args["limit"].as<size_t>());
	}
	if (command == "check")
	{
		return Check(assets, nodePath);
	}
	if (command == "check-write")
	{
		return CheckWrite(assets, nodePath);
	}
	if (command == "inspect-prefab")
	{
		if (args.count("resource") == 0 && args.count("game-object") == 0)
		{
			spdlog::error("inspect-prefab needs --resource or --game-object");
			return EXIT_FAILURE;
		}
		return InspectPrefab(assets, nodePath, args.count("resource") != 0 ? args["resource"].as<std::string>() : std::string(),
		                     args.count("game-object") != 0 ? args["game-object"].as<std::string>() : std::string(),
		                     args["limit"].as<size_t>(), args.count("paths-only") != 0,
		                     args.count("types") != 0 ? args["types"].as<std::string>() : std::string());
	}

	if (command == "import")
	{
		if (args.count("mesh") == 0 || args.count("input") == 0 || (args.count("output") == 0 && args.count("dry-run") == 0))
		{
			spdlog::error("import needs --mesh, --input and --output (or --dry-run)");
			return EXIT_FAILURE;
		}
		return Import(assets, {.bundlePath = args["bundle"].as<std::string>(),
		                       .nodePath = nodePath,
		                       .mesh = args["mesh"].as<std::string>(),
		                       .model = args["input"].as<std::string>(),
		                       .output = args.count("output") != 0 ? args["output"].as<std::string>() : std::string(),
		                       .dryRun = args.count("dry-run") != 0,
		                       .force = args.count("force") != 0,
		                       .dropSkin = args.count("drop-skin") != 0,
		                       .keepBlockGrid = args.count("keep-block-grid") != 0});
	}

	const std::filesystem::path outputArgument = args.count("output") != 0 ? args["output"].as<std::string>() : k_DefaultOutput;
	if (IsInGameFolder(outputArgument))
	{
		spdlog::error("the output {} is in a game folder; the tool never writes there", outputArgument.string());
		return EXIT_FAILURE;
	}

	if (command == "new-object")
	{
		return NewObjectCommand(assets, args);
	}
	if (command == "export-texture")
	{
		if (args.count("path-id") == 0 || args.count("output") == 0)
		{
			spdlog::error("export-texture needs --path-id and --output");
			return EXIT_FAILURE;
		}
		return ExportTexture(assets, nodePath, args["path-id"].as<int64_t>(), args["max-texture"].as<uint32_t>(),
		                     outputArgument);
	}
	if (command == "export-object")
	{
		if (args.count("game-object") == 0 || args.count("output") == 0)
		{
			spdlog::error("export-object needs --game-object and --output");
			return EXIT_FAILURE;
		}
		return ExportObject(assets, args["node"].as<std::string>(), args["game-object"].as<std::string>(),
		                    args.count("with-children") != 0, args["max-texture"].as<uint32_t>(), outputArgument);
	}
	if (command == "export")
	{
		size_t failures = 0;
		int64_t pathId = 0;
		std::string name;
		if (args.count("path-id") != 0)
		{
			pathId = args["path-id"].as<int64_t>();
		}
		else if (args.count("name") != 0)
		{
			name = args["name"].as<std::string>();
			for (const auto& entry : ReadMeshes(assets, nodePath, failures))
			{
				if (entry.asset.name == name)
				{
					pathId = entry.pathId;
					break;
				}
			}
			if (pathId == 0)
			{
				spdlog::error("no mesh in {} has the name '{}'", nodePath, name);
				return EXIT_FAILURE;
			}
		}
		else
		{
			spdlog::error("export needs --path-id or --name");
			return EXIT_FAILURE;
		}
		auto output = outputArgument;
		if (output.extension() != ".glb" && output.extension() != ".gltf")
		{
			output /= std::to_string(pathId) + ".glb";
		}
		return ExportOne(assets, nodePath, pathId, output);
	}

	if (command == "export-all")
	{
		const std::regex filter(args["filter"].as<std::string>(), std::regex::icase);
		const auto limit = args["limit"].as<size_t>();
		const auto extension = args["format"].as<std::string>() == "gltf" ? ".gltf" : ".glb";
		size_t failures = 0;
		size_t written = 0;
		size_t exportFailures = 0;
		for (const auto& entry : ReadMeshes(assets, nodePath, failures))
		{
			if (written >= limit)
			{
				break;
			}
			if (!std::regex_search(entry.asset.name, filter))
			{
				continue;
			}
			const auto output =
			    outputArgument / (std::to_string(entry.pathId) + "_" + SafeFileName(entry.asset.name) + extension);
			if (ExportOne(assets, nodePath, entry.pathId, output) == EXIT_SUCCESS)
			{
				++written;
			}
			else
			{
				++exportFailures;
			}
		}
		spdlog::info("{} meshes written, {} did not export, {} did not read", written, exportFailures, failures);
		return exportFailures == 0 && failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
	}

	spdlog::error("the command '{}' is not known", command);
	return EXIT_FAILURE;
}
