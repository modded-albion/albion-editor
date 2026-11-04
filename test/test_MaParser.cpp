/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/Script.h>
#include <moa/maparser/ScriptEdit.h>

#include "TestData.h"

namespace
{
using namespace moa::maparser;

/// The flow scripts that the extract of each game build keeps (not game data in the repository).
const std::filesystem::path k_Extracted = moa::test::ExtractedFolder();

constexpr std::string_view k_RegionScript = "section TheCotterswolds\r\n"
                                            "{\r\n"
                                            "    //1\r\n"
                                            "    AddRewardToRegionUnlockDialog(\"New blocks, and paints.\")\r\n"
                                            "    GiveGift(MA_Farm_More_Blocks)\r\n"
                                            "    LoadDispatchOrders(food, silvia_plinth_1)\r\n"
                                            "}\r\n"
                                            "section UnlockWyrmscar\r\n"
                                            "{\r\n"
                                            "    Message(Valmey, Audio:JustAudio, Valmey_Confident, \"Ooh, look!\", Id)\r\n"
                                            "    Where(HasBuildingMoved(Building[Tavern], 0.2))\r\n"
                                            "    {\r\n"
                                            "        StartCameraTransition(Pos[-36.3;133.8;32.1], Rot[25;-89.3;0])\r\n"
                                            "    }\r\n"
                                            "    Else\r\n"
                                            "    {\r\n"
                                            "        Unsave(Beam, DestroyGodBeam(\"TardisCrypt\"))\r\n"
                                            "    }\r\n"
                                            "}";

[[nodiscard]] FunctionTable Table()
{
	auto table = ParseFunctionTable(BuiltInFunctionTable());
	EXPECT_TRUE(table) << (table ? "" : table.GetError().message);
	return table ? std::move(*table) : FunctionTable {};
}

[[nodiscard]] std::string ReadFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

[[nodiscard]] size_t Count(const Script& script, Severity severity)
{
	return static_cast<size_t>(std::ranges::count(script.diagnostics, severity, &Diagnostic::severity));
}

} // namespace

TEST(MaParserScript, TheSectionsAndLinesRead)
{
	const auto script = ParseScript(k_RegionScript);
	ASSERT_EQ(script.sections.size(), 2u);
	EXPECT_EQ(script.sections[0].name, "TheCotterswolds");
	EXPECT_EQ(script.sections[0].open, 1u);
	EXPECT_EQ(script.sections[0].close, 6u);
	EXPECT_EQ(script.sections[1].name, "UnlockWyrmscar");
	EXPECT_EQ(script.sections[1].close, script.lines.size() - 1);
	EXPECT_TRUE(script.sections[1].complete);
	EXPECT_EQ(script.lines[2].kind, LineKind::Comment);
	EXPECT_EQ(script.lines[3].kind, LineKind::Statement);
	EXPECT_EQ(script.lines[3].section, 0);
	EXPECT_EQ(script.lines[0].end.Size(), 2u);
	EXPECT_TRUE(script.lines.back().end.Empty());
	EXPECT_TRUE(script.diagnostics.empty()) << script.diagnostics.front().message;
	EXPECT_EQ(script.FindSection("UnlockWyrmscar"), 1);
	EXPECT_EQ(script.FindSection("Missing"), -1);
}

TEST(MaParserScript, TheArgumentsReadAsTheGameReadsThem)
{
	const auto script = ParseScript(k_RegionScript);
	const auto& message = script.lines[9].calls.at(0);
	EXPECT_EQ(message.nameText, "Message");
	ASSERT_EQ(message.arguments.size(), 5u);
	EXPECT_EQ(message.arguments[1].text, " Audio:JustAudio");
	EXPECT_EQ(message.arguments[3].text, " Ooh, look!");
	EXPECT_TRUE(message.arguments[3].quoted);
	EXPECT_EQ(message.arguments[3].value.In(k_RegionScript), "\"Ooh, look!\"");

	// Brackets in an argument stay in its text; a nested call is read for its parts.
	const auto& where = script.lines[10].calls.at(0);
	ASSERT_EQ(where.arguments.size(), 1u);
	EXPECT_EQ(where.arguments[0].text, "HasBuildingMoved(Building[Tavern], 0.2)");
	ASSERT_EQ(where.arguments[0].nested.size(), 1u);
	EXPECT_EQ(where.arguments[0].nested[0].nameText, "HasBuildingMoved");
	EXPECT_EQ(where.arguments[0].nested[0].CountedArguments(), 2u);

	const auto& unsave = script.lines[16].calls.at(0);
	EXPECT_EQ(unsave.arguments[1].text, " DestroyGodBeam(TardisCrypt)");
	ASSERT_EQ(unsave.arguments[1].nested.size(), 1u);
	EXPECT_EQ(unsave.arguments[1].nested[0].arguments.at(0).text, "TardisCrypt");
}

TEST(MaParserScript, EmptyArgumentsCountAsTheGameCountsThem)
{
	constexpr std::string_view text = "section A\n{\n  Message(Valmey, , , \"Hi\", )\n  SaveDay()\n  Nop(\"\")\n}\n";
	const auto script = ParseScript(text);
	const auto& message = script.lines[2].calls.at(0);
	// An argument of spaces is a text of spaces for the game.
	EXPECT_EQ(message.CountedArguments(), 5u);
	EXPECT_EQ(script.lines[3].calls.at(0).CountedArguments(), 0u);
	EXPECT_TRUE(script.lines[3].calls.at(0).arguments.empty());
	// An empty quoted value is no argument.
	ASSERT_EQ(script.lines[4].calls.at(0).arguments.size(), 1u);
	EXPECT_EQ(script.lines[4].calls.at(0).CountedArguments(), 0u);
}

TEST(MaParserScript, ProblemsGiveDiagnostics)
{
	constexpr std::string_view text = "section A\n{\n  GiveGift(Name\n  Message(\"open)\n  x, GiveGift(B)\n"
	                                  "  Outside()\n}\nGiveGift(C)\nsection B\n{\n  SaveDay()\n";
	const auto script = ParseScript(text);
	const auto on = [&](size_t line) { return std::ranges::count(script.diagnostics, line, &Diagnostic::line); };
	EXPECT_EQ(on(2), 1);
	EXPECT_EQ(on(3), 1);
	EXPECT_EQ(on(4), 1);
	EXPECT_EQ(on(7), 1); // outside a section
	EXPECT_EQ(on(8), 1); // no close brace
	EXPECT_FALSE(script.sections[1].complete);
}

TEST(MaParserScript, ATextWithNoSectionIsNotAScript)
{
	const auto script = ParseScript("Welcome, friend.\n\nThank you (for all).\n");
	EXPECT_TRUE(script.sections.empty());
	EXPECT_TRUE(script.diagnostics.empty());
	EXPECT_EQ(script.lines[0].kind, LineKind::Text);
	EXPECT_EQ(script.lines[1].kind, LineKind::Blank);
	EXPECT_TRUE(script.lines[2].calls.empty());
}

TEST(MaParserScript, TheTokensCoverTheLine)
{
	const auto script = ParseScript(k_RegionScript);
	for (const auto& line : script.lines)
	{
		size_t position = line.span.begin;
		for (const auto& token : line.tokens)
		{
			EXPECT_EQ(token.span.begin, position);
			position = token.span.end;
		}
		EXPECT_EQ(position, line.tokens.empty() ? line.span.begin : line.span.end);
	}
	const auto kindAt = [&](size_t lineIndex, std::string_view part) {
		const auto& line = script.lines[lineIndex];
		const auto position = k_RegionScript.find(part, line.span.begin);
		const auto it = std::ranges::find_if(line.tokens, [&](const Token& t) { return t.span.Contains(position); });
		return it == line.tokens.end() ? TokenKind::Text : it->kind;
	};
	EXPECT_EQ(kindAt(0, "section"), TokenKind::SectionKeyword);
	EXPECT_EQ(kindAt(0, "TheCotterswolds"), TokenKind::SectionName);
	EXPECT_EQ(kindAt(2, "//1"), TokenKind::Comment);
	EXPECT_EQ(kindAt(3, "AddReward"), TokenKind::Function);
	EXPECT_EQ(kindAt(3, "\"New"), TokenKind::String);
	EXPECT_EQ(kindAt(9, "Audio"), TokenKind::Option);
	EXPECT_EQ(kindAt(10, "HasBuildingMoved"), TokenKind::Function);
	EXPECT_EQ(kindAt(10, "Building["), TokenKind::Reference);
	EXPECT_EQ(kindAt(10, "0.2"), TokenKind::Number);
	EXPECT_EQ(kindAt(11, "{"), TokenKind::Brace);
}

TEST(MaParserFunctions, TheBuiltInTableHasTheFunctionsOfTheGame)
{
	const auto table = Table();
	EXPECT_EQ(table.build, "8a91370f9f7845a695fb431c39155434");
	EXPECT_EQ(table.functions.size(), 492u);
	const auto* giveGift = table.Find("GiveGift");
	ASSERT_NE(giveGift, nullptr);
	EXPECT_EQ(giveGift->overloads.size(), 2u);
	EXPECT_EQ(table.Find("givegift"), nullptr);
	const auto* waitForTime = table.Find("WaitForTime");
	ASSERT_NE(waitForTime, nullptr);
	EXPECT_TRUE(waitForTime->overloads.at(0).Waits());
	EXPECT_EQ(Signature(*waitForTime, waitForTime->overloads.at(0)), "WaitForTime(float _time) -> bool");
	const auto starting = table.StartingWith("unlockreg", 10);
	ASSERT_EQ(starting.size(), 2u);
	EXPECT_EQ(starting[0]->name, "UnlockRegion");
}

TEST(MaParserFunctions, ValidationFindsUnknownFunctionsAndWrongArguments)
{
	const auto table = Table();
	constexpr std::string_view text = "section A\n{\n  GiveGift(MA_Paints)\n  GiveGift(A, 1, 2)\n  NoSuchThing()\n"
	                                  "  WaitForTime(soon)\n  Where(NoSuchCheck())\n  ToggleTODHUD(true)\n}\n";
	auto script = ParseScript(text);
	Validate(script, table);
	const auto on = [&](size_t line, Severity severity) {
		return std::ranges::count_if(script.diagnostics,
		                             [&](const Diagnostic& d) { return d.line == line && d.severity == severity; });
	};
	EXPECT_EQ(on(2, Severity::Error) + on(2, Severity::Warning), 0);
	EXPECT_EQ(on(3, Severity::Error), 1);   // too many arguments
	EXPECT_EQ(on(4, Severity::Error), 1);   // unknown function
	EXPECT_EQ(on(5, Severity::Warning), 1); // not a number
	EXPECT_EQ(on(6, Severity::Warning), 1); // unknown nested function
	EXPECT_EQ(on(7, Severity::Error) + on(7, Severity::Warning), 0);
}

TEST(MaParserEdit, NoEditGivesTheSameBytes)
{
	const auto written = ApplyEdits(k_RegionScript, {});
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, k_RegionScript);
}

TEST(MaParserEdit, AnArgumentEditChangesOnlyItsBytes)
{
	const auto script = ParseScript(k_RegionScript);
	const auto& gift = script.lines[4].calls.at(0).arguments.at(0);
	auto edit = SetArgument(gift, "MA_Paints_Wyrmscar");
	ASSERT_TRUE(edit);
	const std::vector<TextEdit> edits {*edit};
	const auto written = ApplyEdits(k_RegionScript, edits);
	ASSERT_TRUE(written);
	std::string expected(k_RegionScript);
	expected.replace(expected.find("MA_Farm_More_Blocks"), 19, "MA_Paints_Wyrmscar");
	EXPECT_EQ(*written, expected);

	// A quoted value stays quoted; a value with a comma gets quotes.
	const auto& reward = script.lines[3].calls.at(0).arguments.at(0);
	EXPECT_EQ(SetArgument(reward, "Two")->text, "\"Two\"");
	EXPECT_EQ(*ArgumentText("a, b", false), "\"a, b\"");
	EXPECT_EQ(*ArgumentText("Building[Mill]", false), "Building[Mill]");
	EXPECT_EQ(*ArgumentText(" x", false), "\" x\"");
	EXPECT_FALSE(ArgumentText("say \"hi\"", false));
}

TEST(MaParserEdit, ALineEditKeepsTheLineEnds)
{
	const auto script = ParseScript(k_RegionScript);
	auto edit = SetLine(script.lines[5], "    LoadDispatchOrders(metal, rod)");
	ASSERT_TRUE(edit);
	const std::vector<TextEdit> edits {*edit};
	const auto written = ApplyEdits(k_RegionScript, edits);
	ASSERT_TRUE(written);
	EXPECT_NE(written->find("LoadDispatchOrders(metal, rod)\r\n}\r\n"), std::string::npos);
	EXPECT_EQ(written->size(),
	          k_RegionScript.size() - std::string_view("food, silvia_plinth_1").size() + std::string_view("metal, rod").size());
	EXPECT_FALSE(SetLine(script.lines[5], "a\nb"));
	const std::vector<TextEdit> overlapping {{.span = {.begin = 0, .end = 4}, .text = "x"},
	                                         {.span = {.begin = 2, .end = 3}, .text = "y"}};
	EXPECT_FALSE(ApplyEdits(k_RegionScript, overlapping));
}

/// Read every flow script of each extracted game build, write it back with no edit, and check that the region
/// unlock script that the game runs has no errors.
TEST(MaParserRealData, EveryFlowScriptReadsAndWritesBack)
{
	const auto table = Table();
	size_t scripts = 0;
	for (const auto* build : {"flows-8a91370f", "flows-2ec5298a"})
	{
		const auto folder = k_Extracted / build;
		if (!std::filesystem::exists(folder))
		{
			continue;
		}
		size_t errors = 0;
		size_t warnings = 0;
		size_t liveErrors = 0; // errors in the scripts of the folder that the game runs
		size_t sections = 0;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
		{
			if (!entry.is_regular_file())
			{
				continue;
			}
			const auto text = ReadFile(entry.path());
			auto script = ParseScript(text);
			Validate(script, table);
			const auto written = ApplyEdits(text, {});
			ASSERT_TRUE(written);
			EXPECT_EQ(*written, text) << entry.path();
			errors += Count(script, Severity::Error);
			if (entry.path().parent_path().parent_path().filename() == "flows" ||
			    entry.path().parent_path().filename() == "flows")
			{
				liveErrors += Count(script, Severity::Error);
			}
			warnings += Count(script, Severity::Warning);
			sections += script.sections.size();
			++scripts;
			// The spans of the lines and their ends cover the text.
			size_t position = 0;
			for (const auto& line : script.lines)
			{
				EXPECT_EQ(line.span.begin, position);
				position = line.end.end;
			}
			EXPECT_EQ(position, text.size());
		}
		std::cout << build << ": " << sections << " sections, " << errors << " errors, " << warnings << " warnings\n";

		const auto region = ReadFile(folder / "flows/regionunlocks/regionunlockscripts.txt");
		auto script = ParseScript(region);
		Validate(script, table);
		EXPECT_EQ(Count(script, Severity::Error), 0u);
		EXPECT_GE(script.sections.size(), 10u);
		EXPECT_GE(script.FindSection("UnlockWyrmscar"), 0);
	}
	if (scripts == 0)
	{
		GTEST_SKIP() << "no extracted flow scripts";
	}
}
