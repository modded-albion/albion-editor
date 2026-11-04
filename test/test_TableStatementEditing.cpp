/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system and resources, so it can include the implementations.
#define LOCATOR_IMPLEMENTATIONS

#include <cstddef>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/KnackTable.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/ScriptEdit.h>

#include "ECS/Archetypes/RegionArchetypes.h"
#include "ECS/Archetypes/TableStatementArchetypes.h"
#include "ECS/Commands/TableStatementCommands.h"
#include "ECS/Components/Regions.h"
#include "ECS/Components/TableStatements.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/TableStatements.h"
#include "Resources/Resources.h"

using namespace moa;

namespace
{
using ecs::components::TableStatement;
using ecs::components::TableStatementText;

/// A gift table in the form of the game: minified JSON, one row of each kind that matters.
constexpr std::string_view k_Gifts =
    R"j([{"id":"a1","m_name":"CottersLandDeed","m_type":"Unlock","m_power":"Unlock(District14)","m_rewardFunction":""},)j"
    R"j({"id":"a2","m_name":"CottersMealDeal","m_type":"Unlock","m_power":"UnlockRegion(District14)","m_rewardFunction":""},)j"
    R"j({"id":"a3","m_name":"Money","m_type":"Currency","m_power":"Money","m_rewardFunction":"RoadBuilderTutorial"},)j"
    R"j({"id":"a4","m_name":"Deed","m_type":"Unlock","m_power":"","m_rewardFunction":"ShowLandDeed(Region[District11])"}])j";

struct Fixture
{
	ecs::Registry registry;
	resources::Resources resources;
	std::unique_ptr<ecs::systems::CommandSystem> commands;

	Fixture()
	{
		auto table = resources::LoadResource(resources.GetScriptFunctions(), resources::ids::k_ScriptFunctions,
		                                     maparser::BuiltInFunctionTable());
		EXPECT_TRUE(table);
		registry.Context().insert_or_assign(ecs::components::ScriptFunctions {.table = table.handle()});
		const auto id = resources::ids::KnackTableId("NGBusinessGift");
		unityfs::TextAsset asset {.name = "NGBusinessGift", .bytes = {}};
		asset.bytes.resize(k_Gifts.size());
		std::ranges::transform(k_Gifts, asset.bytes.begin(), [](char c) { return static_cast<std::byte>(c); });
		auto text = resources::LoadResourceAt(resources.GetTextAssets(), id, std::move(asset));
		EXPECT_TRUE(text);
		auto rows = resources::LoadResourceAt(resources.GetKnackTables(), id, *text);
		EXPECT_TRUE(rows);
		const std::vector<gamestate::Region> regions {
		    {.id = "r1", .districtId = "District14", .name = "The Cotterswolds"},
		    {.id = "r2", .districtId = "District9", .name = "Briar Lakes"},
		    {.id = "r3", .districtId = "District11", .name = "ready for naming"},
		};
		ecs::archetypes::CreateRegions(registry, regions);
		auto names = std::make_shared<maparser::StatementNames>();
		for (const auto& region : regions)
		{
			names->regions.insert(maparser::NormaliseRegionId(region.districtId));
		}
		registry.Context().insert_or_assign(ecs::components::TableStatementNames {.names = std::move(names)});
		EXPECT_EQ(ecs::archetypes::CreateTableStatements(registry, "NGBusinessGift", *rows), 4u);
		commands = std::make_unique<ecs::systems::CommandSystem>(registry);
	}

	[[nodiscard]] entt::entity Field(std::string_view rowName, std::string_view key)
	{
		for (const auto& [entity, field] : registry.View<const TableStatement>().each())
		{
			if (field.rowName == rowName && field.key == key)
			{
				return entity;
			}
		}
		return entt::null;
	}

	[[nodiscard]] const gamestate::Region& Region(std::string_view id)
	{
		for (const auto& [entity, row] : registry.View<const ecs::components::RegionRow>().each())
		{
			if (row.value.districtId == id)
			{
				return row.value;
			}
		}
		throw std::runtime_error("no region");
	}
};

} // namespace

TEST(TableStatementEditing, TheFieldsBecomeEntitiesWithTheirChecks)
{
	Fixture fixture;
	// The power of a currency gift is a name, not a statement; empty fields give no entity.
	EXPECT_TRUE(fixture.Field("Money", "m_power") == entt::null);
	EXPECT_TRUE(fixture.Field("Deed", "m_power") == entt::null);
	const auto deed = fixture.Field("CottersLandDeed", "m_power");
	ASSERT_TRUE(deed != entt::null);
	const auto& field = fixture.registry.Get<TableStatement>(deed);
	EXPECT_EQ(field.row, 0);
	EXPECT_EQ(field.rowType, "Unlock");
	EXPECT_EQ(field.form, maparser::StatementForm::PowerList);
	EXPECT_EQ(fixture.registry.Get<TableStatementText>(deed).script.diagnostics.size(), 1u);
	const auto reward = fixture.Field("Money", "m_rewardFunction");
	ASSERT_TRUE(reward != entt::null);
	EXPECT_EQ(fixture.registry.Get<TableStatementText>(reward).script.diagnostics.front().severity, maparser::Severity::Error);
	auto none = editor::CollectTableStatementEdits(fixture.resources, fixture.registry);
	ASSERT_TRUE(none);
	EXPECT_TRUE(none->empty());
}

TEST(TableStatementEditing, AnEditIsACommandAndTheExportPatchesOnlyIt)
{
	Fixture fixture;
	const auto deed = fixture.Field("CottersLandDeed", "m_power");
	const auto& call = fixture.registry.Get<TableStatementText>(deed).script.lines.at(0).calls.at(0);
	const maparser::TextEdit edit {.span = call.name, .text = "UnlockRegion"};
	auto command = ecs::commands::MakeEditTableStatement(fixture.registry, deed, std::span(&edit, 1), "Change", 0);
	ASSERT_TRUE(command) << command.GetError().message;
	fixture.commands->Execute(std::move(*command));
	const auto& text = fixture.registry.Get<TableStatementText>(deed);
	EXPECT_EQ(text.text, "UnlockRegion(District14)");
	EXPECT_TRUE(text.script.diagnostics.empty());
	EXPECT_TRUE(editor::IsTableStatementEdited(fixture.resources, fixture.registry.Get<TableStatement>(deed), text));

	auto updates = editor::CollectTableStatementEdits(fixture.resources, fixture.registry);
	ASSERT_TRUE(updates) << updates.GetError().message;
	ASSERT_EQ(updates->size(), 1u);
	EXPECT_EQ((*updates)[0].name, "NGBusinessGift");
	EXPECT_FALSE((*updates)[0].pathId.has_value());
	std::string expected(k_Gifts);
	expected.replace(expected.find("\"Unlock(District14)\""), 20, "\"UnlockRegion(District14)\"");
	EXPECT_EQ((*updates)[0].text, expected);

	EXPECT_TRUE(fixture.commands->Undo());
	EXPECT_EQ(fixture.registry.Get<TableStatementText>(deed).text, "Unlock(District14)");
	updates = editor::CollectTableStatementEdits(fixture.resources, fixture.registry);
	ASSERT_TRUE(updates);
	EXPECT_TRUE(updates->empty());
	EXPECT_TRUE(fixture.commands->Redo());
	EXPECT_FALSE(ecs::commands::MakeSetTableStatement(fixture.registry, deed, "UnlockRegion(District14)", "Same", 0));
}

TEST(TableStatementEditing, TheRegionLinksFindAndChangeTheRegion)
{
	Fixture fixture;
	auto links = editor::FindRegionLinks(fixture.registry, fixture.Region("District14"));
	ASSERT_EQ(links.size(), 2u);
	// The call that unlocks comes first.
	EXPECT_TRUE(links[0].argument.unlocks);
	EXPECT_EQ(fixture.registry.Get<TableStatement>(links[0].entity).rowName, "CottersMealDeal");
	EXPECT_EQ(links[1].argument.function, "Unlock");
	const auto deedLinks = editor::FindRegionLinks(fixture.registry, fixture.Region("District11"));
	ASSERT_EQ(deedLinks.size(), 1u);
	EXPECT_EQ(deedLinks[0].argument.function, "ShowLandDeed");

	auto command = editor::MakeSetLinkRegion(fixture.registry, links[0], "District9");
	ASSERT_TRUE(command) << command.GetError().message;
	fixture.commands->Execute(std::move(*command));
	EXPECT_EQ(fixture.registry.Get<TableStatementText>(links[0].entity).text, "UnlockRegion(District9)");
	EXPECT_EQ(editor::FindRegionLinks(fixture.registry, fixture.Region("District14")).size(), 1u);
	EXPECT_EQ(editor::FindRegionLinks(fixture.registry, fixture.Region("District9")).size(), 1u);
	EXPECT_FALSE(editor::MakeSetLinkRegion(fixture.registry, links[1], "District(9)"));
	EXPECT_TRUE(fixture.commands->Undo());
	EXPECT_EQ(editor::FindRegionLinks(fixture.registry, fixture.Region("District14")).size(), 2u);
}
