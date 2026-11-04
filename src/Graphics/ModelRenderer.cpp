/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ModelRenderer.h"

#include <cstdint>
#include <cstring>

#include <algorithm>
#include <functional>

#include <bgfx/embedded_shader.h>
#include <glm/gtc/type_ptr.hpp>
#include <spdlog/spdlog.h>

// clang-format off
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/fs_model.sc.bin.h"
#include "Shaders/generated/glsl/vs_model.sc.bin.h"
#include "Shaders/generated/glsl/fs_shadow_model.sc.bin.h"
#include "Shaders/generated/glsl/fs_water.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/fs_model.sc.bin.h"
#include "Shaders/generated/dx11/vs_model.sc.bin.h"
#include "Shaders/generated/dx11/fs_shadow_model.sc.bin.h"
#include "Shaders/generated/dx11/fs_water.sc.bin.h"
#endif
#include "Shaders/generated/essl/fs_model.sc.bin.h"
#include "Shaders/generated/essl/vs_model.sc.bin.h"
#include "Shaders/generated/essl/fs_shadow_model.sc.bin.h"
#include "Shaders/generated/essl/fs_water.sc.bin.h"
#include "Shaders/generated/spirv/fs_model.sc.bin.h"
#include "Shaders/generated/spirv/vs_model.sc.bin.h"
#include "Shaders/generated/spirv/fs_shadow_model.sc.bin.h"
#include "Shaders/generated/spirv/fs_water.sc.bin.h"
// clang-format on

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_model), BGFX_EMBEDDED_SHADER(fs_model), BGFX_EMBEDDED_SHADER(fs_shadow_model),
    BGFX_EMBEDDED_SHADER(fs_water), BGFX_EMBEDDED_SHADER_END(),
};

/// Only the depth, with no culling, so that thin surfaces cast shadows from both sides.
constexpr uint64_t k_ShadowState = BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS;
constexpr uint64_t k_State =
    BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA;
constexpr uint16_t k_InstanceStride = sizeof(glm::mat4);

template <typename Handle>
void DestroyIfValid(Handle handle)
{
	if (bgfx::isValid(handle))
	{
		bgfx::destroy(handle);
	}
}
} // namespace

size_t ModelRenderer::GroupKeyHash::operator()(const GroupKey& key) const
{
	const auto a = std::hash<const void*> {}(key.mesh);
	const auto b = std::hash<const void*> {}(key.material);
	return a ^ (b * 0x9e3779b97f4a7c15ull) ^ (static_cast<size_t>(key.subMesh) << 1);
}

std::optional<ModelRenderer> ModelRenderer::Create()
{
	if ((bgfx::getCaps()->supported & BGFX_CAPS_INSTANCING) == 0)
	{
		spdlog::warn("the GPU has no instances; the 3D view shows boxes for the objects");
		return std::nullopt;
	}
	const auto type = bgfx::getRendererType();
	Handles handles;
	handles.program = bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_model"),
	                                      bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_model"), true);
	handles.waterProgram = bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_model"),
	                                           bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_water"), true);
	handles.shadowProgram = bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_model"),
	                                            bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_shadow_model"), true);
	if (!bgfx::isValid(handles.program))
	{
		spdlog::error("the model shaders do not load for the {} renderer", bgfx::getRendererName(type));
		return std::nullopt;
	}
	handles.baseColourSampler = bgfx::createUniform("s_baseColour", bgfx::UniformType::Sampler);
	handles.normalSampler = bgfx::createUniform("s_normalMap", bgfx::UniformType::Sampler);
	handles.baseColour = bgfx::createUniform("u_baseColour", bgfx::UniformType::Vec4);
	handles.materialFlags = bgfx::createUniform("u_materialFlags", bgfx::UniformType::Vec4);
	handles.textureTransform = bgfx::createUniform("u_textureTransform", bgfx::UniformType::Vec4);
	const uint32_t white = 0xffffffff;
	handles.white = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, 0, bgfx::copy(&white, sizeof(white)));
	const auto* triangle = bgfx::alloc(3 * ModelVertexLayout().getStride());
	std::memset(triangle->data, 0, triangle->size);
	handles.warmVertices = bgfx::createVertexBuffer(triangle, ModelVertexLayout());
	return ModelRenderer(handles);
}

ModelRenderer::ModelRenderer(Handles handles)
    : _handles(handles)
{
}

ModelRenderer::ModelRenderer(ModelRenderer&& other) noexcept
    : _handles(other._handles)
    , _surfaces(std::move(other._surfaces))
    , _light(std::move(other._light))
    , _groups(std::move(other._groups))
    , _partGroups(std::move(other._partGroups))
    , _drawCount(other._drawCount)
    , _instanceCount(other._instanceCount)
    , _owner(other._owner)
    , _warm(other._warm)
{
	other._owner = false;
}

ModelRenderer::~ModelRenderer()
{
	if (!_owner)
	{
		return;
	}
	DestroyIfValid(_handles.program);
	DestroyIfValid(_handles.shadowProgram);
	DestroyIfValid(_handles.waterProgram);
	DestroyIfValid(_handles.baseColourSampler);
	DestroyIfValid(_handles.normalSampler);
	DestroyIfValid(_handles.baseColour);
	DestroyIfValid(_handles.materialFlags);
	DestroyIfValid(_handles.textureTransform);
	DestroyIfValid(_handles.white);
	DestroyIfValid(_handles.warmVertices);
}

void ModelRenderer::WarmUp(bgfx::ViewId view)
{
	_warm = true;
	if (!bgfx::isValid(_handles.warmVertices) || bgfx::getAvailInstanceDataBuffer(1, k_InstanceStride) < 1)
	{
		return;
	}
	bgfx::InstanceDataBuffer instance;
	bgfx::allocInstanceDataBuffer(&instance, 1, k_InstanceStride);
	std::memset(instance.data, 0, k_InstanceStride);
	const glm::vec4 zero(0.0f);
	const glm::vec4 one(1.0f);
	_light.Set(SceneLight {});
	bgfx::setUniform(_handles.baseColour, glm::value_ptr(one));
	bgfx::setUniform(_handles.materialFlags, glm::value_ptr(zero));
	bgfx::setUniform(_handles.textureTransform, glm::value_ptr(one));
	bgfx::setTexture(0, _handles.baseColourSampler, _handles.white);
	bgfx::setTexture(1, _handles.normalSampler, _handles.white);
	_surfaces.Bind(nullptr, 0.0f);
	bgfx::setVertexBuffer(0, _handles.warmVertices);
	bgfx::setInstanceDataBuffer(&instance);
	bgfx::setState(k_State);
	bgfx::submit(view, _handles.program);
}

void ModelRenderer::Begin()
{
	// Keep the groups and their memory from frame to frame; only the places change.
	for (auto& [key, group] : _groups)
	{
		group.worlds.clear();
	}
}

ModelRenderer::Group& ModelRenderer::GroupOf(const RenderPart& part)
{
	const GroupKey key {.mesh = part.mesh.get(), .subMesh = part.subMesh, .material = part.material.get()};
	auto [it, added] = _groups.try_emplace(key);
	if (added)
	{
		auto& group = it->second;
		group.mesh = key.mesh;
		group.subMesh = key.subMesh;
		group.material = key.material;
		const auto* material = key.material;
		const auto handle = [](const std::shared_ptr<const GpuTexture>& texture, uint16_t absent) {
			return texture ? texture->Handle().idx : absent;
		};
		// The base and normal textures are white when absent. The surface textures are part of the binding too; an
		// absent one is the same as any other absent one.
		const auto white = _handles.white.idx;
		const bool has = material != nullptr;
		group.textures =
		    (static_cast<uint64_t>(has ? handle(material->baseTexture, white) : white) << 48) |
		    (static_cast<uint64_t>(has ? handle(material->normalTexture, white) : white) << 32) |
		    (static_cast<uint64_t>(has ? handle(material->occlusionRoughnessMetallicTexture, 0xffff) : 0xffff) << 16) |
		    (has ? handle(material->emissiveTexture, 0xffff) : uint16_t {0xffff});
	}
	return it->second;
}

void ModelRenderer::Add(std::span<const RenderPart> parts, const glm::mat4& world, bool showPlants)
{
	if (parts.empty())
	{
		return;
	}
	// The groups stay in the map from frame to frame, so their addresses do not change.
	auto& groups = _partGroups[parts.data()];
	if (groups.size() != parts.size())
	{
		groups.assign(parts.size(), nullptr);
	}
	for (size_t i = 0; i < parts.size(); ++i)
	{
		const auto& part = parts[i];
		if (part.material != nullptr && (part.material->hidden || (part.material->plant && !showPlants)))
		{
			continue;
		}
		auto*& group = groups[i];
		if (group == nullptr || !Matches(*group, part))
		{
			group = &GroupOf(part);
		}
		group->worlds.push_back(world * part.local);
	}
}

void ModelRenderer::Draw(bgfx::ViewId view, const SceneLight& light)
{
	_drawCount = 0;
	_instanceCount = 0;
	_bindingCount = 0;
	_skippedDraws = 0;
	if (!_warm)
	{
		WarmUp(view);
	}
	// Put the draws with the same textures next to each other. bgfx keeps the order of draws with the same program and
	// sort depth, and the depth of each draw is the index of its texture set, so the order stays.
	_order.clear();
	for (auto& [key, group] : _groups)
	{
		if (!group.worlds.empty() && group.mesh != nullptr && group.subMesh < group.mesh->SubMeshes().size())
		{
			_order.push_back(&group);
		}
	}
	std::ranges::sort(_order, [](const Group* a, const Group* b) {
		return a->textures != b->textures ? a->textures < b->textures
		       : a->mesh != b->mesh       ? std::less<> {}(a->mesh, b->mesh)
		                                  : a->subMesh < b->subMesh;
	});
	const size_t bindingBudget = bgfx::getRendererType() == bgfx::RendererType::Vulkan ? k_VulkanBindingBudget : SIZE_MAX;
	uint64_t lastTextures = UINT64_MAX;
	for (auto* groupPointer : _order)
	{
		auto& group = *groupPointer;
		if (group.material != nullptr && group.material->water)
		{
			// The water draws after the post-processing (DrawWater).
			continue;
		}
		const auto count = static_cast<uint32_t>(group.worlds.size());
		const auto pair = group.textures;
		if (pair != lastTextures)
		{
			if (_bindingCount >= bindingBudget)
			{
				++_skippedDraws;
				continue;
			}
			lastTextures = pair;
			++_bindingCount;
		}
		if (bgfx::getAvailInstanceDataBuffer(count, k_InstanceStride) < count)
		{
			// The instance memory of this frame is full. The rest of the models wait for the next frame.
			++_skippedDraws;
			continue;
		}
		bgfx::InstanceDataBuffer instances;
		bgfx::allocInstanceDataBuffer(&instances, count, k_InstanceStride);
		std::memcpy(instances.data, group.worlds.data(), static_cast<size_t>(count) * k_InstanceStride);

		const auto* material = group.material;
		const glm::vec4 baseColour = material != nullptr ? material->baseColour : glm::vec4(1.0f);
		const glm::vec4 transform = material != nullptr ? material->textureTransform : glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
		const bool hasNormal = material != nullptr && material->normalTexture != nullptr;
		const auto* baseTexture = material != nullptr ? material->baseTexture.get() : nullptr;
		const glm::vec4 flags(hasNormal ? 1.0f : 0.0f, material != nullptr ? material->alphaCutoff : 0.0f,
		                      baseTexture != nullptr ? static_cast<float>(baseTexture->Width()) : 1.0f,
		                      baseTexture != nullptr ? static_cast<float>(baseTexture->Height()) : 1.0f);
		const auto base = material != nullptr && material->baseTexture ? material->baseTexture->Handle() : _handles.white;
		const auto normal = hasNormal ? material->normalTexture->Handle() : _handles.white;

		const auto& range = group.mesh->SubMeshes()[group.subMesh];
		if (_drawCount == 0)
		{
			_light.SetUniforms(light);
		}
		_light.BindTextures(light);
		bgfx::setUniform(_handles.baseColour, glm::value_ptr(baseColour));
		bgfx::setUniform(_handles.materialFlags, glm::value_ptr(flags));
		bgfx::setUniform(_handles.textureTransform, glm::value_ptr(transform));
		bgfx::setTexture(0, _handles.baseColourSampler, base);
		bgfx::setTexture(1, _handles.normalSampler, normal);
		_surfaces.Bind(material, light.time);
		bgfx::setVertexBuffer(0, group.mesh->Vertices());
		bgfx::setIndexBuffer(group.mesh->Indices(), range.firstIndex, range.indexCount);
		bgfx::setInstanceDataBuffer(&instances);
		bgfx::setState(ModelMaterialBinding::State(material, k_State));
		bgfx::submit(view, _handles.program, static_cast<uint32_t>(_bindingCount));
		++_drawCount;
		_instanceCount += count;
	}
}

void ModelRenderer::DrawWater(bgfx::ViewId view, const SceneLight& light)
{
	if (!bgfx::isValid(_handles.waterProgram))
	{
		return;
	}
	for (const auto* groupPointer : _order)
	{
		const auto& group = *groupPointer;
		const auto* material = group.material;
		if (material == nullptr || !material->water)
		{
			continue;
		}
		const auto count = static_cast<uint32_t>(group.worlds.size());
		if (bgfx::getAvailInstanceDataBuffer(count, k_InstanceStride) < count)
		{
			continue;
		}
		bgfx::InstanceDataBuffer instances;
		bgfx::allocInstanceDataBuffer(&instances, count, k_InstanceStride);
		std::memcpy(instances.data, group.worlds.data(), static_cast<size_t>(count) * k_InstanceStride);
		const bool hasNormal = material->normalTexture != nullptr;
		const auto* baseTexture = material->baseTexture.get();
		const glm::vec4 flags(hasNormal ? 1.0f : 0.0f, material->alphaCutoff,
		                      baseTexture != nullptr ? static_cast<float>(baseTexture->Width()) : 1.0f,
		                      baseTexture != nullptr ? static_cast<float>(baseTexture->Height()) : 1.0f);
		const auto base = baseTexture != nullptr ? baseTexture->Handle() : _handles.white;
		const auto normal = hasNormal ? material->normalTexture->Handle() : _handles.white;
		const auto& range = group.mesh->SubMeshes()[group.subMesh];
		_light.SetWater(light);
		bgfx::setUniform(_handles.baseColour, glm::value_ptr(material->baseColour));
		bgfx::setUniform(_handles.materialFlags, glm::value_ptr(flags));
		bgfx::setUniform(_handles.textureTransform, glm::value_ptr(material->textureTransform));
		bgfx::setTexture(0, _handles.baseColourSampler, base);
		bgfx::setTexture(1, _handles.normalSampler, normal);
		_surfaces.Bind(material, light.time);
		bgfx::setVertexBuffer(0, group.mesh->Vertices());
		bgfx::setIndexBuffer(group.mesh->Indices(), range.firstIndex, range.indexCount);
		bgfx::setInstanceDataBuffer(&instances);
		bgfx::setState(ModelMaterialBinding::State(material, k_State));
		bgfx::submit(view, _handles.waterProgram);
		++_drawCount;
		_instanceCount += count;
	}
}

void ModelRenderer::DrawShadows(bgfx::ViewId view, glm::vec3 centre, float radius)
{
	_shadowDrawCount = 0;
	if (!bgfx::isValid(_handles.shadowProgram))
	{
		return;
	}
	// Large models (cliffs) reach far from their origin, so the test of the origin has a margin.
	constexpr float k_Margin = 80.0f;
	const float reach2 = (radius + k_Margin) * (radius + k_Margin);
	const size_t bindingBudget = bgfx::getRendererType() == bgfx::RendererType::Vulkan ? k_VulkanBindingBudget : SIZE_MAX;
	size_t bindings = _bindingCount;
	uint16_t lastTexture = UINT16_MAX;
	for (const auto* groupPointer : _order)
	{
		const auto& group = *groupPointer;
		const auto* material = group.material;
		if (material != nullptr && (material->blend || material->water))
		{
			continue;
		}
		_shadowWorlds.clear();
		for (const auto& world : group.worlds)
		{
			const glm::vec3 offset = glm::vec3(world[3]) - centre;
			if (glm::dot(offset, offset) <= reach2)
			{
				_shadowWorlds.push_back(world);
			}
		}
		const auto count = static_cast<uint32_t>(_shadowWorlds.size());
		if (count == 0 || bgfx::getAvailInstanceDataBuffer(count, k_InstanceStride) < count)
		{
			continue;
		}
		const auto base = material != nullptr && material->baseTexture ? material->baseTexture->Handle() : _handles.white;
		if (base.idx != lastTexture)
		{
			if (bindings >= bindingBudget)
			{
				continue;
			}
			lastTexture = base.idx;
			++bindings;
		}
		bgfx::InstanceDataBuffer instances;
		bgfx::allocInstanceDataBuffer(&instances, count, k_InstanceStride);
		std::memcpy(instances.data, _shadowWorlds.data(), static_cast<size_t>(count) * k_InstanceStride);
		const glm::vec4 baseColour = material != nullptr ? material->baseColour : glm::vec4(1.0f);
		const glm::vec4 transform = material != nullptr ? material->textureTransform : glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
		const glm::vec4 flags(0.0f, material != nullptr ? material->alphaCutoff : 0.0f, 1.0f, 1.0f);
		const auto& range = group.mesh->SubMeshes()[group.subMesh];
		bgfx::setUniform(_handles.baseColour, glm::value_ptr(baseColour));
		bgfx::setUniform(_handles.materialFlags, glm::value_ptr(flags));
		bgfx::setUniform(_handles.textureTransform, glm::value_ptr(transform));
		bgfx::setTexture(0, _handles.baseColourSampler, base);
		bgfx::setVertexBuffer(0, group.mesh->Vertices());
		bgfx::setIndexBuffer(group.mesh->Indices(), range.firstIndex, range.indexCount);
		bgfx::setInstanceDataBuffer(&instances);
		bgfx::setState(k_ShadowState);
		bgfx::submit(view, _handles.shadowProgram, static_cast<uint32_t>(bindings));
		++_shadowDrawCount;
	}
}

} // namespace moa::graphics
