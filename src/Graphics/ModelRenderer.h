/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <algorithm>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>

#include "ModelGpu.h"
#include "ModelMaterialBinding.h"
#include "SceneRenderers.h"

namespace moa::graphics
{

/// Draw the parts of prefab models with instances. Each frame, the caller adds the parts of each model at its world
/// matrix; the renderer puts the places of the same sub-mesh and material in one draw.
class ModelRenderer
{
public:
	/// Return an empty value when the shaders do not load or the GPU has no instances.
	[[nodiscard]] static std::optional<ModelRenderer> Create();

	ModelRenderer(const ModelRenderer&) = delete;
	ModelRenderer& operator=(const ModelRenderer&) = delete;
	ModelRenderer(ModelRenderer&& other) noexcept;
	ModelRenderer& operator=(ModelRenderer&&) = delete;
	~ModelRenderer();

	/// Forget the parts of the last frame.
	void Begin();

	/// The Vulkan renderer of bgfx makes a descriptor set for each draw whose textures are not the textures of the
	/// draw before it. Its pool has sets for 1024 such changes in a frame, for all views together; after that the
	/// driver fails. The model draws are in the order of their textures, so the limit is on the different texture
	/// pairs of a frame, not on the draws. The rest of the sets is for the land, the boxes and the user interface.
	static constexpr size_t k_VulkanBindingBudget = 900;

	/// Add the parts of a model at a world matrix.
	void Add(std::span<const RenderPart> parts, const glm::mat4& world, bool showPlants = true);

	/// Draw all the parts that were added since `Begin`: one instanced draw for each sub-mesh and material, in the
	/// order of their textures.
	void Draw(bgfx::ViewId view, const SceneLight& light);

	/// Draw the water parts of the last draw with the light of the water, after the post-processing.
	void DrawWater(bgfx::ViewId view, const SceneLight& light);

	/// Draw the depth of the parts of the last draw into a shadow map view: the parts whose origin is in a sphere around
	/// the part of the view that gets shadows. Water and blended surfaces cast no shadow.
	void DrawShadows(bgfx::ViewId view, glm::vec3 centre, float radius);
	[[nodiscard]] size_t ShadowDrawCount() const { return _shadowDrawCount; }

	/// The draws, the instances and the texture changes of the last `Draw`, and the draws that it left out because of
	/// the binding budget or because the instance memory of the frame was full.
	[[nodiscard]] size_t DrawCount() const { return _drawCount; }
	[[nodiscard]] size_t InstanceCount() const { return _instanceCount; }
	[[nodiscard]] size_t BindingCount() const { return _bindingCount; }
	[[nodiscard]] size_t SkippedDraws() const { return _skippedDraws; }

private:
	struct Handles
	{
		bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle shadowProgram = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle waterProgram = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle baseColourSampler = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle normalSampler = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle baseColour = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle materialFlags = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle textureTransform = BGFX_INVALID_HANDLE;
		bgfx::TextureHandle white = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle warmVertices = BGFX_INVALID_HANDLE; ///< One triangle with no area.
	};

	/// Draw a triangle with no area, so that the GPU makes the pipeline of the models in the first frame of the view
	/// and not when the first model loads.
	void WarmUp(bgfx::ViewId view);

	/// The parts that share one draw: a sub-mesh with a material.
	struct Group
	{
		const GpuMesh* mesh = nullptr;
		uint32_t subMesh = 0;
		const GpuMaterial* material = nullptr;
		std::vector<glm::mat4> worlds;
		uint64_t textures = 0; ///< The texture handles of the material, the key of the draw order.
	};

	/// Return the group of a part, and make it if it is not there.
	[[nodiscard]] Group& GroupOf(const RenderPart& part);

	/// Return true if the group is the group of the part.
	[[nodiscard]] static bool Matches(const Group& group, const RenderPart& part)
	{
		return group.mesh == part.mesh.get() && group.subMesh == part.subMesh && group.material == part.material.get();
	}

	struct GroupKey
	{
		const GpuMesh* mesh;
		uint32_t subMesh;
		const GpuMaterial* material;
		bool operator==(const GroupKey&) const = default;
	};

	struct GroupKeyHash
	{
		size_t operator()(const GroupKey& key) const;
	};

	explicit ModelRenderer(Handles handles);

	Handles _handles;
	ModelMaterialBinding _surfaces;
	SceneLightUniforms _light;
	std::unordered_map<GroupKey, Group, GroupKeyHash> _groups;
	/// The groups of the parts of each model that the renderer saw, by the address of its first part. A model adds
	/// all its parts with one search. `Add` checks each group against its part, so a list at an address that a new
	/// model uses again gets new groups.
	std::unordered_map<const RenderPart*, std::vector<Group*>> _partGroups;
	std::vector<Group*> _order; ///< The groups with places in this frame, in the order of their textures.
	size_t _drawCount = 0;
	size_t _instanceCount = 0;
	size_t _bindingCount = 0;
	size_t _skippedDraws = 0;
	size_t _shadowDrawCount = 0;
	std::vector<glm::mat4> _shadowWorlds;
	bool _owner = true;
	bool _warm = false;
};

} // namespace moa::graphics
