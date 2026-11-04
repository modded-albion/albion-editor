/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// This test makes its own command system, so it can include the implementation.
#define LOCATOR_IMPLEMENTATIONS

#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/ScriptEdit.h>

#include "ECS/Archetypes/ScriptArchetypes.h"
#include "ECS/Commands/ScriptCommands.h"
#include "ECS/Components/Scripts.h"
#include "ECS/Registry.h"
#include "ECS/Systems/Implementations/CommandSystem.h"
#include "Editor/MapSaver.h"
#include "Resources/ResourcesInterface.h"

using namespace moa;
using namespace entt::literals;

namespace
{
constexpr std::string_view k_Text = "section UnlockWyrmscar\r\n{\r\n    GiveGift(MA_Paints_Wyrmscar)\r\n"
                                    "    SetTavernWorkerLevel(1)\r\n}\r\n";

const std::vector<resources::FlowScriptEntry> k_Entries {
    {.path = "flows/regionunlocks/regionunlockscripts", .name = "RegionUnlockScripts", .pathId = 18657},
    {.path = "pdmflows/regionunlocks/regionunlockscripts", .name = "RegionUnlockScripts", .pathId = 18437},
};

/// Make a registry with the two scripts and the function table, and open the first script.
entt::entity Prepare(ecs::Registry& registry, resources::FlowScriptCache& originals, resources::ScriptFunctionsCache& functions)
{
	EXPECT_EQ(ecs::archetypes::CreateFlowScripts(registry, k_Entries), 2u);
	auto table = resources::LoadResource(functions, resources::ids::k_ScriptFunctions, maparser::BuiltInFunctionTable());
	EXPECT_TRUE(table);
	registry.Context().insert_or_assign(ecs::components::ScriptFunctions {.table = table.handle()});
	auto original = resources::LoadResourceAt(originals, resources::ids::FlowScriptId(k_Entries[0].path),
	                                          resources::FlowScript {.entry = k_Entries[0], .text = std::string(k_Text)});
	EXPECT_TRUE(original);
	for (const auto& [entity, script] : registry.View<const ecs::components::FlowScript>().each())
	{
		if (script.pathId == k_Entries[0].pathId)
		{
			registry.Assign<ecs::components::ScriptText>(
			    entity,
			    ecs::components::MakeScriptText(original->text, registry.Context().find<ecs::components::ScriptFunctions>()));
			return entity;
		}
	}
	return entt::null;
}
} // namespace

TEST(ScriptEditing, TheCachesReadTheTableAndKeepTheScripts)
{
	resources::ScriptFunctionsCache functions;
	auto table = resources::LoadResource(functions, resources::ids::k_ScriptFunctions, maparser::BuiltInFunctionTable());
	ASSERT_TRUE(table);
	EXPECT_NE(table->Find("UnlockRegion"), nullptr);
	EXPECT_FALSE(resources::LoadResource(functions, "broken"_hs, std::string_view("{")));
	EXPECT_FALSE(functions.contains("broken"_hs.value()));
	EXPECT_NE(resources::ids::FlowScriptId(k_Entries[0].path), resources::ids::FlowScriptId(k_Entries[1].path));
}

TEST(ScriptEditing, AnArgumentEditIsACommandThatUndoReverses)
{
	ecs::Registry registry;
	resources::FlowScriptCache originals;
	resources::ScriptFunctionsCache functions;
	const auto entity = Prepare(registry, originals, functions);
	ASSERT_TRUE(entity != entt::null);
	ecs::systems::CommandSystem commands(registry);
	EXPECT_TRUE(editor::CollectScriptEdits(originals, registry).empty());

	const auto& script = registry.Get<ecs::components::ScriptText>(entity).script;
	EXPECT_TRUE(script.diagnostics.empty());
	const auto& gift = script.lines.at(2).calls.at(0).arguments.at(0);
	auto edit = maparser::SetArgument(gift, "MA_Paints_EckoBeach");
	ASSERT_TRUE(edit);
	auto command = ecs::commands::MakeEditScript(registry, entity, std::span(&*edit, 1), "Set an argument", 0);
	ASSERT_TRUE(command) << command.GetError().message;
	commands.Execute(std::move(*command));

	std::string expected(k_Text);
	expected.replace(expected.find("MA_Paints_Wyrmscar"), 18, "MA_Paints_EckoBeach");
	EXPECT_EQ(registry.Get<ecs::components::ScriptText>(entity).text, expected);
	const auto edits = editor::CollectScriptEdits(originals, registry);
	ASSERT_EQ(edits.size(), 1u);
	EXPECT_EQ(edits[0].name, "RegionUnlockScripts");
	EXPECT_EQ(edits[0].pathId, 18657);
	EXPECT_EQ(edits[0].text, expected);

	EXPECT_TRUE(commands.Undo());
	EXPECT_EQ(registry.Get<ecs::components::ScriptText>(entity).text, k_Text);
	EXPECT_TRUE(editor::CollectScriptEdits(originals, registry).empty());
	EXPECT_TRUE(commands.Redo());
	EXPECT_EQ(editor::CollectScriptEdits(originals, registry).size(), 1u);
}

TEST(ScriptEditing, TheChecksFollowTheText)
{
	ecs::Registry registry;
	resources::FlowScriptCache originals;
	resources::ScriptFunctionsCache functions;
	const auto entity = Prepare(registry, originals, functions);
	ecs::systems::CommandSystem commands(registry);

	// The frames of one edit join into one command; the parts and the checks follow the text.
	for (const std::string_view text : {"    SetTavernWorkerLevel(", "    SetTavernWorkerLevel(x)", "    NoSuchFunction(2)"})
	{
		// Each edit reads the parts again, so the line comes from the latest text.
		const auto& line = registry.Get<ecs::components::ScriptText>(entity).script.lines.at(3);
		auto edit = maparser::SetLine(line, text);
		ASSERT_TRUE(edit);
		auto command = ecs::commands::MakeEditScript(registry, entity, std::span(&*edit, 1), "Change a line", 42);
		ASSERT_TRUE(command) << command.GetError().message;
		commands.Execute(std::move(*command));
	}
	commands.EndMerge();
	ASSERT_EQ(commands.Descriptions().size(), 1u);
	const auto& text = registry.Get<ecs::components::ScriptText>(entity);
	ASSERT_EQ(text.script.diagnostics.size(), 1u);
	EXPECT_EQ(text.script.diagnostics[0].severity, maparser::Severity::Error);
	EXPECT_EQ(text.script.diagnostics[0].line, 3u);

	EXPECT_TRUE(commands.Undo());
	EXPECT_TRUE(registry.Get<ecs::components::ScriptText>(entity).script.diagnostics.empty());
}

TEST(ScriptEditing, RefusesEditsOfAClosedScriptOrWithNoChange)
{
	ecs::Registry registry;
	resources::FlowScriptCache originals;
	resources::ScriptFunctionsCache functions;
	const auto entity = Prepare(registry, originals, functions);
	EXPECT_FALSE(ecs::commands::MakeSetScriptText(registry, entity, std::string(k_Text), "No change", 0));
	for (const auto& [other, script] : registry.View<const ecs::components::FlowScript>().each())
	{
		if (other != entity)
		{
			EXPECT_FALSE(ecs::commands::MakeSetScriptText(registry, other, "x", "Closed", 0));
		}
	}
	const std::vector<maparser::TextEdit> outside {{.span = {.begin = 0, .end = 9999}, .text = "x"}};
	EXPECT_FALSE(ecs::commands::MakeEditScript(registry, entity, outside, "Outside", 0));
}
