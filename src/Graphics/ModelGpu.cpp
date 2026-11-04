/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ModelGpu.h"

#include <cstring>

#include <algorithm>
#include <array>
#include <limits>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

namespace moa::graphics
{

namespace
{
struct ModelVertex
{
	float position[3];
	float normal[3];
	float tangent[4];
	float texCoord[2];
};
static_assert(sizeof(ModelVertex) == 48);

/// Make normals for a mesh that has none: each vertex gets the sum of the normals of its triangles.
[[nodiscard]] std::vector<glm::vec3> NormalsFromTriangles(const mesh::Mesh& source)
{
	std::vector<glm::vec3> normals(source.positions.size(), glm::vec3(0.0f));
	const auto at = [&](uint32_t i) {
		const auto& p = source.positions[i];
		return glm::vec3(p[0], p[1], p[2]);
	};
	for (const auto& subMesh : source.subMeshes)
	{
		for (size_t i = 0; i + 2 < subMesh.indices.size(); i += 3)
		{
			const auto a = subMesh.indices[i];
			const auto b = subMesh.indices[i + 1];
			const auto c = subMesh.indices[i + 2];
			if (a >= normals.size() || b >= normals.size() || c >= normals.size())
			{
				continue;
			}
			// Unity faces turn clockwise, in a left-handed space.
			const auto normal = glm::cross(at(b) - at(a), at(c) - at(a));
			normals[a] += normal;
			normals[b] += normal;
			normals[c] += normal;
		}
	}
	for (auto& normal : normals)
	{
		const auto length = glm::length(normal);
		normal = length > 0.0f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f);
	}
	return normals;
}
} // namespace

GpuTexture::~GpuTexture()
{
	if (bgfx::isValid(_handle))
	{
		bgfx::destroy(_handle);
	}
}

GpuMesh::GpuMesh(bgfx::VertexBufferHandle vertices, bgfx::IndexBufferHandle indices, std::vector<GpuSubMesh> subMeshes,
                 glm::vec3 boundsMin, glm::vec3 boundsMax)
    : _vertices(vertices)
    , _indices(indices)
    , _subMeshes(std::move(subMeshes))
    , _boundsMin(boundsMin)
    , _boundsMax(boundsMax)
{
}

GpuMesh::~GpuMesh()
{
	if (bgfx::isValid(_vertices))
	{
		bgfx::destroy(_vertices);
	}
	if (bgfx::isValid(_indices))
	{
		bgfx::destroy(_indices);
	}
}

const bgfx::VertexLayout& ModelVertexLayout()
{
	static const bgfx::VertexLayout layout = [] {
		bgfx::VertexLayout result;
		result.begin()
		    .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
		    .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
		    .add(bgfx::Attrib::Tangent, 4, bgfx::AttribType::Float)
		    .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
		    .end();
		return result;
	}();
	return layout;
}

std::shared_ptr<GpuMesh> MakeGpuMesh(const mesh::Mesh& source)
{
	const auto count = source.positions.size();
	if (count == 0 || count > std::numeric_limits<uint32_t>::max())
	{
		return nullptr;
	}
	std::vector<glm::vec3> madeNormals;
	if (source.normals.size() != count)
	{
		madeNormals = NormalsFromTriangles(source);
	}
	const auto& uv = source.texCoords[0];
	const auto* vertexMemory = bgfx::alloc(static_cast<uint32_t>(count * sizeof(ModelVertex)));
	auto* vertices = reinterpret_cast<ModelVertex*>(vertexMemory->data);
	glm::vec3 low(std::numeric_limits<float>::max());
	glm::vec3 high(std::numeric_limits<float>::lowest());
	for (size_t i = 0; i < count; ++i)
	{
		auto& vertex = vertices[i];
		const auto& p = source.positions[i];
		std::memcpy(vertex.position, p.data(), sizeof(vertex.position));
		low = glm::min(low, glm::vec3(p[0], p[1], p[2]));
		high = glm::max(high, glm::vec3(p[0], p[1], p[2]));
		if (madeNormals.empty())
		{
			std::memcpy(vertex.normal, source.normals[i].data(), sizeof(vertex.normal));
		}
		else
		{
			vertex.normal[0] = madeNormals[i].x;
			vertex.normal[1] = madeNormals[i].y;
			vertex.normal[2] = madeNormals[i].z;
		}
		if (source.tangents.size() == count)
		{
			std::memcpy(vertex.tangent, source.tangents[i].data(), sizeof(vertex.tangent));
		}
		else
		{
			vertex.tangent[0] = 1.0f;
			vertex.tangent[1] = 0.0f;
			vertex.tangent[2] = 0.0f;
			vertex.tangent[3] = 1.0f;
		}
		vertex.texCoord[0] = uv.size() == count ? uv[i][0] : 0.0f;
		vertex.texCoord[1] = uv.size() == count ? uv[i][1] : 0.0f;
	}

	std::vector<GpuSubMesh> subMeshes;
	size_t indexCount = 0;
	for (const auto& subMesh : source.subMeshes)
	{
		indexCount += subMesh.indices.size();
	}
	if (indexCount == 0 || indexCount > std::numeric_limits<uint32_t>::max())
	{
		return nullptr;
	}
	const auto* indexMemory = bgfx::alloc(static_cast<uint32_t>(indexCount * sizeof(uint32_t)));
	auto* indices = reinterpret_cast<uint32_t*>(indexMemory->data);
	uint32_t written = 0;
	for (const auto& subMesh : source.subMeshes)
	{
		subMeshes.push_back({.firstIndex = written, .indexCount = static_cast<uint32_t>(subMesh.indices.size())});
		for (const auto index : subMesh.indices)
		{
			// An index outside the vertices would read outside the buffer. Use vertex 0 for it.
			indices[written++] = index < count ? index : 0;
		}
	}
	const auto vertexBuffer = bgfx::createVertexBuffer(vertexMemory, ModelVertexLayout());
	const auto indexBuffer = bgfx::createIndexBuffer(indexMemory, BGFX_BUFFER_INDEX32);
	if (!bgfx::isValid(vertexBuffer) || !bgfx::isValid(indexBuffer))
	{
		// bgfx has no more buffers.
		GpuMesh unused(vertexBuffer, indexBuffer, {}, low, high);
		return nullptr;
	}
	return std::make_shared<GpuMesh>(vertexBuffer, indexBuffer, std::move(subMeshes), low, high);
}

std::vector<uint8_t> MakeMipChain(const mesh::Image& image, uint8_t* levelCount)
{
	std::vector<uint8_t> chain(image.pixels);
	uint32_t width = image.width;
	uint32_t height = image.height;
	size_t levelStart = 0;
	uint8_t levels = 1;
	while (width > 1 || height > 1)
	{
		const uint32_t nextWidth = std::max(1u, width / 2);
		const uint32_t nextHeight = std::max(1u, height / 2);
		const size_t nextStart = chain.size();
		chain.resize(nextStart + static_cast<size_t>(nextWidth) * nextHeight * 4);
		for (uint32_t y = 0; y < nextHeight; ++y)
		{
			for (uint32_t x = 0; x < nextWidth; ++x)
			{
				for (uint32_t c = 0; c < 4; ++c)
				{
					uint32_t sum = 0;
					for (uint32_t dy = 0; dy < 2; ++dy)
					{
						for (uint32_t dx = 0; dx < 2; ++dx)
						{
							const uint32_t sx = std::min(width - 1, x * 2 + dx);
							const uint32_t sy = std::min(height - 1, y * 2 + dy);
							sum += chain[levelStart + (static_cast<size_t>(sy) * width + sx) * 4 + c];
						}
					}
					chain[nextStart + (static_cast<size_t>(y) * nextWidth + x) * 4 + c] = static_cast<uint8_t>((sum + 2) / 4);
				}
			}
		}
		levelStart = nextStart;
		width = nextWidth;
		height = nextHeight;
		++levels;
	}
	if (levelCount != nullptr)
	{
		*levelCount = levels;
	}
	return chain;
}

MipImage MakeMipImage(const mesh::Image& image)
{
	MipImage result {.name = image.name, .width = image.width, .height = image.height, .levels = 0, .pixels = {}};
	if (image.width == 0 || image.height == 0 || image.pixels.size() != static_cast<size_t>(image.width) * image.height * 4)
	{
		return result;
	}
	result.pixels = MakeMipChain(image, &result.levels);
	return result;
}

std::shared_ptr<GpuTexture> MakeGpuTexture(const MipImage& image, bool sRgb)
{
	if (image.width == 0 || image.height == 0 || image.width > 0xffff || image.height > 0xffff || image.levels == 0)
	{
		return nullptr;
	}
	size_t expected = 0;
	for (uint32_t level = 0, width = image.width, height = image.height; level < image.levels; ++level)
	{
		expected += static_cast<size_t>(width) * height * 4;
		width = std::max(1u, width / 2);
		height = std::max(1u, height / 2);
	}
	if (image.pixels.size() != expected)
	{
		return nullptr;
	}
	const uint64_t flags = BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC | (sRgb ? BGFX_TEXTURE_SRGB : 0);
	const auto handle = bgfx::createTexture2D(static_cast<uint16_t>(image.width), static_cast<uint16_t>(image.height),
	                                          image.levels > 1, 1, bgfx::TextureFormat::RGBA8, flags,
	                                          bgfx::copy(image.pixels.data(), static_cast<uint32_t>(image.pixels.size())));
	if (!bgfx::isValid(handle))
	{
		return nullptr;
	}
	return std::make_shared<GpuTexture>(handle, image.width, image.height);
}

} // namespace moa::graphics
