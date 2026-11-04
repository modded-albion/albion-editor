/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <bgfx/bgfx.h>

#include "ModelGpu.h"

namespace moa::graphics
{

/// The surface values of the model shader that come after the base colour and the normal map: the occlusion,
/// roughness and metallic texture, the emission, and the transparency. It keeps the samplers and uniforms of these
/// values, and gives the render state of a material.
class ModelMaterialBinding
{
public:
	ModelMaterialBinding();
	ModelMaterialBinding(const ModelMaterialBinding&) = delete;
	ModelMaterialBinding& operator=(const ModelMaterialBinding&) = delete;
	ModelMaterialBinding(ModelMaterialBinding&& other) noexcept;
	ModelMaterialBinding& operator=(ModelMaterialBinding&&) = delete;
	~ModelMaterialBinding();

	/// Set the surface textures and uniforms of a material for the next draw. Null gives a plain surface. `time` (in
	/// seconds) moves water.
	void Bind(const GpuMaterial* material, float time) const;

	/// Return the render state of a material from the state of an opaque surface: a transparent material blends by its
	/// alpha and does not write depth.
	[[nodiscard]] static uint64_t State(const GpuMaterial* material, uint64_t opaqueState);

private:
	bgfx::UniformHandle _ormSampler = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _emissiveSampler = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _surface = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _emissive = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _colour = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle _white = BGFX_INVALID_HANDLE;
};

} // namespace moa::graphics
