/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ModelMaterialBinding.h"

#include <array>
#include <utility>

#include <glm/gtc/type_ptr.hpp>
#include <glm/vec4.hpp>

namespace moa::graphics
{

namespace
{
/// The sampler stages after the base colour (0) and the normal map (1).
constexpr uint8_t k_OrmStage = 2;
constexpr uint8_t k_EmissiveStage = 3;

template <typename Handle>
void DestroyIfValid(Handle& handle)
{
	if (bgfx::isValid(handle))
	{
		bgfx::destroy(handle);
	}
	handle = BGFX_INVALID_HANDLE;
}
} // namespace

ModelMaterialBinding::ModelMaterialBinding()
    : _ormSampler(bgfx::createUniform("s_occlusionRoughnessMetallic", bgfx::UniformType::Sampler))
    , _emissiveSampler(bgfx::createUniform("s_emissive", bgfx::UniformType::Sampler))
    , _surface(bgfx::createUniform("u_materialSurface", bgfx::UniformType::Vec4))
    , _emissive(bgfx::createUniform("u_emissive", bgfx::UniformType::Vec4))
    , _colour(bgfx::createUniform("u_materialColour", bgfx::UniformType::Vec4))
{
	constexpr std::array<uint8_t, 4> k_White {255, 255, 255, 255};
	_white = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_POINT,
	                               bgfx::copy(k_White.data(), static_cast<uint32_t>(k_White.size())));
}

ModelMaterialBinding::ModelMaterialBinding(ModelMaterialBinding&& other) noexcept
    : _ormSampler(std::exchange(other._ormSampler, BGFX_INVALID_HANDLE))
    , _emissiveSampler(std::exchange(other._emissiveSampler, BGFX_INVALID_HANDLE))
    , _surface(std::exchange(other._surface, BGFX_INVALID_HANDLE))
    , _emissive(std::exchange(other._emissive, BGFX_INVALID_HANDLE))
    , _colour(std::exchange(other._colour, BGFX_INVALID_HANDLE))
    , _white(std::exchange(other._white, BGFX_INVALID_HANDLE))
{
}

ModelMaterialBinding::~ModelMaterialBinding()
{
	DestroyIfValid(_ormSampler);
	DestroyIfValid(_emissiveSampler);
	DestroyIfValid(_surface);
	DestroyIfValid(_emissive);
	DestroyIfValid(_colour);
	DestroyIfValid(_white);
}

void ModelMaterialBinding::Bind(const GpuMaterial* material, float time) const
{
	const GpuMaterial plain;
	const auto& values = material != nullptr ? *material : plain;
	const auto& orm = values.occlusionRoughnessMetallicTexture;
	const auto& emissive = values.emissiveTexture;
	const glm::vec4 surface(values.metallic, values.roughness, values.blend ? 1.0f : 0.0f, 0.0f);
	const glm::vec4 emission(values.emissive, time);
	const glm::vec4 colour(values.colourAdjust, values.water ? 1.0f : 0.0f);
	bgfx::setTexture(k_OrmStage, _ormSampler, orm != nullptr ? orm->Handle() : _white);
	bgfx::setTexture(k_EmissiveStage, _emissiveSampler, emissive != nullptr ? emissive->Handle() : _white);
	bgfx::setUniform(_surface, glm::value_ptr(surface));
	bgfx::setUniform(_emissive, glm::value_ptr(emission));
	bgfx::setUniform(_colour, glm::value_ptr(colour));
}

uint64_t ModelMaterialBinding::State(const GpuMaterial* material, uint64_t opaqueState)
{
	if (material == nullptr || !material->blend)
	{
		return opaqueState;
	}
	// bgfx draws the blended surfaces of a view after its opaque surfaces.
	return (opaqueState & ~BGFX_STATE_WRITE_Z) | BGFX_STATE_BLEND_ALPHA;
}

} // namespace moa::graphics
