/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>

#include <utility>

#include <entt/entity/registry.hpp>

namespace moa::ecs
{

/// The registry of the map. Each map object is one entity. Data for the whole map goes in the context.
class Registry
{
public:
	[[nodiscard]] entt::entity Create() { return _registry.create(); }

	void Clear() { _registry.clear(); }

	template <typename Component, typename... Args>
	decltype(auto) Assign(entt::entity entity, Args&&... args)
	{
		return _registry.emplace<Component>(entity, std::forward<Args>(args)...);
	}

	void Destroy(entt::entity entity) { _registry.destroy(entity); }

	[[nodiscard]] bool Valid(entt::entity entity) const { return _registry.valid(entity); }

	template <typename Component, typename... Args>
	decltype(auto) AssignOrReplace(entt::entity entity, Args&&... args)
	{
		return _registry.emplace_or_replace<Component>(entity, std::forward<Args>(args)...);
	}

	template <typename Component>
	void Remove(entt::entity entity)
	{
		_registry.remove<Component>(entity);
	}

	template <typename Component>
	[[nodiscard]] bool Has(entt::entity entity) const
	{
		return _registry.all_of<Component>(entity);
	}

	template <typename Component>
	[[nodiscard]] decltype(auto) Get(entt::entity entity)
	{
		return _registry.get<Component>(entity);
	}

	template <typename Component>
	[[nodiscard]] decltype(auto) Get(entt::entity entity) const
	{
		return _registry.get<Component>(entity);
	}

	template <typename Component>
	[[nodiscard]] auto* TryGet(entt::entity entity)
	{
		return _registry.try_get<Component>(entity);
	}

	template <typename Component>
	[[nodiscard]] const auto* TryGet(entt::entity entity) const
	{
		return _registry.try_get<Component>(entity);
	}

	template <typename... Components>
	[[nodiscard]] auto View()
	{
		return _registry.view<Components...>();
	}

	/// A view of the entities with the components, but without the excluded components.
	template <typename... Components, typename... Excluded>
	[[nodiscard]] auto View(entt::exclude_t<Excluded...> excluded)
	{
		return _registry.view<Components...>(excluded);
	}

	template <typename... Components, typename... Excluded>
	[[nodiscard]] auto View(entt::exclude_t<Excluded...> excluded) const
	{
		return _registry.view<Components...>(excluded);
	}

	template <typename... Components>
	[[nodiscard]] auto View() const
	{
		return _registry.view<Components...>();
	}

	/// Return the number of entities that exist.
	[[nodiscard]] size_t Size() const
	{
		const auto* entities = _registry.storage<entt::entity>();
		return entities != nullptr ? entities->free_list() : 0;
	}

	[[nodiscard]] auto& Context() { return _registry.ctx(); }
	[[nodiscard]] const auto& Context() const { return _registry.ctx(); }

	[[nodiscard]] entt::registry& Raw() { return _registry; }

private:
	entt::registry _registry;
};

} // namespace moa::ecs
