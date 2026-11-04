/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <entt/entity/registry.hpp>
#include <gtest/gtest.h>

// This test makes sure that the test target builds and links with the engine library.
// The format components will add the real tests.
TEST(Engine, RegistryKeepsEntities)
{
	entt::registry registry;
	const auto entity = registry.create();
	EXPECT_TRUE(registry.valid(entity));
	registry.destroy(entity);
	EXPECT_FALSE(registry.valid(entity));
}
