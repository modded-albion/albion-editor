/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <cstddef>

#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/HandPowers.h>

#include "ECS/Archetypes/HandPowerArchetypes.h"
#include "ECS/Commands/HandPowerCommands.h"
#include "ECS/Components/HandPowers.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/MapSaver.h"
#include "Resources/ResourcesInterface.h"

using namespace moa;
using namespace entt::literals;
using gamestate::HandPowerField;

namespace
{
constexpr std::string_view k_Powers =
    R"([{"id":"aa01","m_indexer":"Dig1","m_name":"Dig","m_level":1,"m_baseDamage":"5.00","m_manaCost":0,)"
    R"("m_title":"Dig Level 1","m_description":"Dig."},{"id":"bb02","m_indexer":"Fireball1","m_name":"Fireball",)"
    R"("m_level":1,"m_baseDamage":"85.00","m_manaCost":25,"m_title":"Fireball Level 1","m_description":"Fire."}])";

unityfs::TextAsset Text(std::string_view name, std::string_view text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {.name = std::string(name), .bytes = {bytes.begin(), bytes.end()}};
}

entt::entity FindPower(ecs::Registry& registry, std::string_view indexer)
{
	for (const auto& [entity, power] : registry.View<const ecs::components::HandPower>().each())
	{
		if (power.value.indexer == indexer)
		{
			return entity;
		}
	}
	return entt::null;
}

/// Write the hand powers of the registry, as the export does.
std::string WritePowers(const ecs::Registry& registry, const std::vector<gamestate::HandPower>& original)
{
	auto powers = original;
	for (const auto& [entity, power] : registry.View<const ecs::components::HandPower>().each())
	{
		powers[power.sourceIndex] = power.value;
	}
	auto written = gamestate::WriteHandPowers(k_Powers, powers);
	EXPECT_TRUE(written) << written.GetError().message;
	return written ? *written : std::string {};
}
} // namespace

TEST(HandPowerEditing, TheCacheReadsTheHandPowers)
{
	resources::HandPowersCache cache;
	auto powers = resources::LoadResource(cache, "MAHandPowerInfo"_hs, Text("MAHandPowerInfo", k_Powers));
	ASSERT_TRUE(powers);
	ASSERT_EQ(powers->size(), 2u);
	EXPECT_EQ((*powers)[1].indexer, "Fireball1");
	EXPECT_FALSE(resources::LoadResource(cache, "broken"_hs, Text("broken", "{")));
	EXPECT_FALSE(cache.contains("broken"_hs.value()));
}

TEST(HandPowerEditing, AnEditIsOneEntryThatUndoReverses)
{
	const auto original = *gamestate::ParseHandPowers(k_Powers);
	ecs::Registry registry;
	EXPECT_EQ(ecs::archetypes::CreateHandPowers(registry, original), 2u);
	ecs::systems::CommandSystem commands(registry);
	const auto fireball = FindPower(registry, "Fireball1");
	ASSERT_TRUE(fireball != entt::null);

	// The frames of one edit join into one command.
	for (const float cost : {2.0f, 20.0f, 30.0f})
	{
		auto value = registry.Get<ecs::components::HandPower>(fireball).value;
		value.Value(HandPowerField::ManaCost) = cost;
		auto command = ecs::commands::MakeSetHandPower(registry, fireball, value, 7);
		ASSERT_TRUE(command) << command.GetError().message;
		commands.Execute(std::move(*command));
	}
	commands.EndMerge();
	ASSERT_EQ(commands.Descriptions().size(), 1u);
	EXPECT_EQ(commands.Descriptions()[0], "Change hand power Fireball1");
	EXPECT_EQ(WritePowers(registry, original), std::string(k_Powers).replace(std::string(k_Powers).find("25"), 2, "30"));

	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(registry.Get<ecs::components::HandPower>(fireball).value.Value(HandPowerField::ManaCost), 25.0f);
	EXPECT_EQ(WritePowers(registry, original), k_Powers);
	EXPECT_TRUE(commands.Redo());
	EXPECT_EQ(registry.Get<ecs::components::HandPower>(fireball).value.Value(HandPowerField::ManaCost), 30.0f);
}

TEST(HandPowerEditing, RefusesEditsThatChangeNothingOrTheId)
{
	const auto original = *gamestate::ParseHandPowers(k_Powers);
	ecs::Registry registry;
	ecs::archetypes::CreateHandPowers(registry, original);
	const auto dig = FindPower(registry, "Dig1");
	auto value = registry.Get<ecs::components::HandPower>(dig).value;
	EXPECT_FALSE(ecs::commands::MakeSetHandPower(registry, dig, value, 0));
	// A new id or level is not an edit: only the title, the description and the numbers change.
	value.id = "other";
	value.level = 9;
	EXPECT_FALSE(ecs::commands::MakeSetHandPower(registry, dig, value, 0));
	value.Value(HandPowerField::BaseDamage) = std::numeric_limits<float>::quiet_NaN();
	EXPECT_FALSE(ecs::commands::MakeSetHandPower(registry, dig, value, 0));
	EXPECT_FALSE(ecs::commands::MakeSetHandPower(registry, registry.Create(), value, 0));
}

TEST(HandPowerEditing, TheManaOfTheHandIsACommandAndGoesToTheStartMap)
{
	constexpr std::string_view json = "{\n    \"m_version\": 1,\n    \"m_powerMana\": 500.0\n}\n";
	const auto state = *gamestate::ParseGameState(json);
	ecs::Registry registry;
	EXPECT_FALSE(ecs::commands::MakeSetHandMana(registry, 10.0f, 0));
	registry.Context().insert_or_assign(ecs::components::HandMana {.mana = state.powerMana});
	ecs::systems::CommandSystem commands(registry);

	// With no edit, the start map does not change.
	EXPECT_FALSE(editor::CollectEdits(registry, state).powerMana);
	EXPECT_FALSE(ecs::commands::MakeSetHandMana(registry, 500.0f, 0));
	EXPECT_FALSE(ecs::commands::MakeSetHandMana(registry, -1.0f, 0));

	auto command = ecs::commands::MakeSetHandMana(registry, 750.0f, 0);
	ASSERT_TRUE(command);
	commands.Execute(std::move(*command));
	EXPECT_EQ(registry.Context().get<ecs::components::HandMana>().mana, 750.0f);
	const auto edits = editor::CollectEdits(registry, state);
	EXPECT_EQ(edits.powerMana, 750.0f);
	EXPECT_EQ(*gamestate::WriteGameState(json, edits), "{\n    \"m_version\": 1,\n    \"m_powerMana\": 750.0\n}\n");

	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(registry.Context().get<ecs::components::HandMana>().mana, 500.0f);
	EXPECT_FALSE(editor::CollectEdits(registry, state).powerMana);
}
