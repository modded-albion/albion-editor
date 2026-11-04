/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cctype>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/KnackTable.h>
#include <moa/maparser/Functions.h>
#include <moa/maparser/ScriptEdit.h>
#include <moa/maparser/TableStatement.h>

#include "TestData.h"

namespace
{
using namespace moa::maparser;
using moa::gamestate::KnackTextEdit;

[[nodiscard]] const FunctionTable& Table()
{
	static const auto table = [] {
		auto parsed = ParseFunctionTable(BuiltInFunctionTable());
		EXPECT_TRUE(parsed);
		return parsed ? std::move(*parsed) : FunctionTable {};
	}();
	return table;
}

[[nodiscard]] Script Checked(std::string_view text, StatementForm form, const StatementNames* names = nullptr)
{
	auto script = ParseTableStatement(text, form);
	ValidateTableStatement(script, text, form, &Table(), names);
	return script;
}

[[nodiscard]] bool HasMessage(const Script& script, std::string_view part, Severity severity)
{
	return std::ranges::any_of(script.diagnostics, [&](const Diagnostic& d) {
		return d.severity == severity && d.message.find(part) != std::string::npos;
	});
}

[[nodiscard]] size_t Statements(const Script& script)
{
	return static_cast<size_t>(std::ranges::count(script.lines, LineKind::Statement, &Line::kind));
}

/// Replace each `<` and `>` of a text with the JSON escapes of the curly quotes, as the game's tables keep them.
[[nodiscard]] std::string CurlyEscapes(std::string text)
{
	const std::string open = std::string("\\") + "u201c";
	const std::string close = std::string("\\") + "u201d";
	std::string result;
	for (const char c : text)
	{
		result += c == '<' ? open : c == '>' ? close : std::string(1, c);
	}
	return result;
}

/// A small gift table in the form of the game's Knack tables: minified, with escapes.
const std::string k_Gifts = CurlyEscapes(
    R"j([{"id":"a1","m_name":"CottersLandDeed","m_type":"Unlock","m_quantity":1.0,"m_power":"Unlock(District14)","m_rewardFunction":""},)j"
    R"j({"id":"a2","m_name":"Fresco","m_type":"ParserCall","m_quantity":1.0,"m_power":"ShowFresco(<Malmus_Intro>)","m_rewardFunction":"RoadBuilderTutorial"},)j"
    R"j({"id":"a3","m_name":"Money","m_type":"Currency","m_quantity":25,"m_power":"Money","m_rewardFunction":"Line\nTwo \"quoted\""}])j");

/// The curly quotes in UTF-8.
constexpr std::string_view k_Open = "\xE2\x80\x9C";
constexpr std::string_view k_Close = "\xE2\x80\x9D";

} // namespace

TEST(TableStatements, TheFieldsNameTheirTablesAndTypes)
{
	const auto fields = StatementFields();
	const auto power =
	    std::ranges::find_if(fields, [](const StatementField& f) { return f.table == "NGBusinessGift" && f.key == "m_power"; });
	ASSERT_NE(power, fields.end());
	EXPECT_EQ(power->form, StatementForm::PowerList);
	EXPECT_TRUE(power->HoldsStatements("Unlock"));
	EXPECT_TRUE(power->HoldsStatements("ParserCall"));
	EXPECT_FALSE(power->HoldsStatements("Currency"));
	const auto nightReward = std::ranges::find_if(fields, [](const StatementField& f) { return f.key == "m_nightReward"; });
	ASSERT_NE(nightReward, fields.end());
	EXPECT_FALSE(nightReward->runs);
	EXPECT_TRUE(UsesMaParser(StatementForm::WaypointList));
	EXPECT_FALSE(UsesMaParser(StatementForm::NightCardCommands));
	EXPECT_NE(FormCommands(StatementForm::TournamentWave), nullptr);
	EXPECT_EQ(FormCommands(StatementForm::Statement), nullptr);
}

TEST(TableStatements, APowerListDividesAtBarsSemicolonsAndLineEnds)
{
	const std::string text = "Unlock(Paints)|Unlock(Patterns);UnlockRegion(District14)\nGiveRing(Good)";
	const auto script = Checked(text, StatementForm::PowerList);
	ASSERT_EQ(script.lines.size(), 4u);
	EXPECT_EQ(script.lines[0].span.In(text), "Unlock(Paints)");
	EXPECT_EQ(script.lines[0].end.In(text), "|");
	EXPECT_EQ(script.lines[2].calls.front().nameText, "UnlockRegion");
	EXPECT_EQ(script.lines[3].span.In(text), "GiveRing(Good)");
	EXPECT_TRUE(script.diagnostics.empty()) << script.diagnostics.front().message;
}

TEST(TableStatements, ASemicolonInAPositionBreaksAPowerList)
{
	const std::string text = "CreateDistrictUnlockSphere(Pos[1;2;3], 10)";
	const auto script = Checked(text, StatementForm::PowerList);
	EXPECT_EQ(script.lines.size(), 3u);
	EXPECT_TRUE(HasMessage(script, "divides a gift power at each ';'", Severity::Error));
}

TEST(TableStatements, UnlockWithARegionIdDoesNothing)
{
	StatementNames names;
	names.regions = {"district14", "the cotterswolds"};
	const auto unlock = Checked("Unlock(District14)", StatementForm::PowerList, &names);
	EXPECT_TRUE(HasMessage(unlock, "use 'UnlockRegion'", Severity::Warning));
	const auto flag = Checked("Unlock(Roads)", StatementForm::PowerList, &names);
	EXPECT_TRUE(flag.diagnostics.empty());
	const auto value = Checked("Unlock(m_handPowerDig=true)", StatementForm::PowerList, &names);
	EXPECT_TRUE(value.diagnostics.empty());
	const auto region = Checked("UnlockRegion(d14)", StatementForm::PowerList, &names);
	EXPECT_TRUE(region.diagnostics.empty());
	const auto byName = Checked("UnlockRegion(The Cotterswolds)", StatementForm::PowerList, &names);
	EXPECT_TRUE(byName.diagnostics.empty());
	const auto unknown = Checked("UnlockRegion(District99)", StatementForm::PowerList, &names);
	EXPECT_TRUE(HasMessage(unknown, "no region has the id", Severity::Warning));
}

TEST(TableStatements, ARewardFunctionWithNoBracketRunsAsDialog)
{
	const auto script = Checked("RoadBuilderTutorial", StatementForm::RewardFunction);
	ASSERT_EQ(script.lines.size(), 1u);
	EXPECT_TRUE(script.lines[0].calls.empty());
	EXPECT_TRUE(HasMessage(script, "'Dialog(RoadBuilderTutorial)'", Severity::Error));
	const auto call = Checked("UnlockBlock(MA_Bread_LongLoaf)", StatementForm::RewardFunction);
	EXPECT_TRUE(call.diagnostics.empty());
	const auto unknown = Checked("Resource(RawMaterialProduce,15)", StatementForm::RewardFunction);
	EXPECT_TRUE(HasMessage(unknown, "is not a function of the game", Severity::Error));
}

TEST(TableStatements, WaveControlHasOneStatementOnEachLine)
{
	const std::string text = "WaveEndFlow(0, Execute(MiscDialogue/WaveEndDialogues, DialogueDay10WaveEnd0))\n"
	                         "\n"
	                         "WaveCompletion(CreatureKills, Kill [Value] Creatures, 20, 0)\r\n"
	                         "WavePauseDuration(0, 10)";
	const auto script = Checked(text, StatementForm::StatementLines);
	ASSERT_EQ(script.lines.size(), 4u);
	EXPECT_EQ(script.lines[1].kind, LineKind::Blank);
	EXPECT_EQ(script.lines[2].end.In(text), "\r\n");
	EXPECT_EQ(Statements(script), 3u);
	EXPECT_TRUE(script.diagnostics.empty()) << script.diagnostics.front().message;
}

TEST(TableStatements, EachWaypointPartMustGiveAWaypoint)
{
	const std::string text = "Waypoint(Pos[-156.08;-149.35])|Waypoint(Pos[1;2], \"Gift(MA_X)\")\nUnlockRegion(District9)";
	const auto script = Checked(text, StatementForm::WaypointList);
	ASSERT_EQ(script.lines.size(), 3u);
	EXPECT_TRUE(HasMessage(script, "does not give a waypoint", Severity::Warning));
	EXPECT_EQ(std::ranges::count(script.diagnostics, size_t {2}, &Diagnostic::line), 1);
}

TEST(TableStatements, NightCardCommandsHaveTheirOwnGrammar)
{
	StatementNames names;
	names.gifts = {"MA_RL_Armoury_Base"};
	names.nightCards = {"Buildings_Turret_Ballista"};
	const std::string text = "Unlock(BuildArmorer=true)\n"
	                         "Gift(MA_RL_Armoury_Base)\n"
	                         "GiveBuffCard(Buildings_Turret_Ballista)\n"
	                         "Give(Cash, 200)\n"
	                         "Upgrade(m_workRateMultiplier,1.1)\n"
	                         "None";
	const auto script = Checked(text, StatementForm::NightCardCommands, &names);
	EXPECT_EQ(Statements(script), 6u);
	EXPECT_TRUE(script.diagnostics.empty()) << script.diagnostics.front().message;
	// The game does not trim the arguments of a night card command.
	EXPECT_EQ(script.lines[3].calls.front().arguments[1].text, " 200");
	EXPECT_EQ(script.lines[0].calls.front().nameText, "Unlock");
}

TEST(TableStatements, TheFaultsOfTheGestureCardsShow)
{
	const std::string text = "Unlock((m_handGesturePeace=true) Flow(ArcadiumExplains/Gestures)";
	const auto script = Checked(text, StatementForm::NightCardCommands);
	EXPECT_TRUE(HasMessage(script, "the argument is empty", Severity::Error));
	EXPECT_TRUE(HasMessage(script, "ignores the text after the end of the argument", Severity::Warning));
	EXPECT_FALSE(HasMessage(script, "of 'Unlock' is empty", Severity::Warning));
}

TEST(TableStatements, NightCardChecksFindBadCommands)
{
	StatementNames names;
	names.gifts = {"MA_RL_Armoury_Base"};
	const auto unknown = Checked("gift(MA_RL_Armoury_Base)", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(unknown, "ignores the command 'gift'", Severity::Warning));
	const auto noBrackets = Checked("Gift", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(noBrackets, "needs its arguments in brackets", Severity::Error));
	const auto noGift = Checked("Gift(MA_Missing)", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(noGift, "no gift has the name", Severity::Warning));
	const auto badNumber = Checked("Give(Cash, lots)", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(badNumber, "bad float value", Severity::Warning));
	const auto oneArgument = Checked("Upgrade(m_workRateMultiplier)", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(oneArgument, "needs 2 arguments", Severity::Error));
	const auto noChange = Checked("Unlock(BuildArmorer)", StatementForm::NightCardCommands, &names);
	EXPECT_TRUE(HasMessage(noChange, "Name=Value", Severity::Warning));
}

TEST(TableStatements, TournamentWaveCallsHaveTheirOwnGrammar)
{
	StatementNames names;
	names.creatures = {"ArenaZombie", "ArenaUndead"};
	const std::string text = "Gate(ArenaZombie, 3)\nArena(ArenaUndead, -15, -8, 3, 10)|  Gate( ArenaZombie ,2 )  ";
	const auto script = Checked(text, StatementForm::TournamentWave, &names);
	ASSERT_EQ(Statements(script), 3u);
	EXPECT_TRUE(script.diagnostics.empty()) << script.diagnostics.front().message;
	EXPECT_EQ(script.lines[2].calls.front().arguments[0].text, "ArenaZombie");

	const auto bad =
	    Checked("Gate(ArenaZombie)\nSpawn(ArenaZombie, 1)\nGate ArenaZombie\nGate(Nobody, 1)\nArena(ArenaUndead, a, -8, "
	            "3.5, 10)",
	            StatementForm::TournamentWave, &names);
	EXPECT_TRUE(HasMessage(bad, "needs 2 arguments, not 1", Severity::Error));
	EXPECT_TRUE(HasMessage(bad, "Unknown function: Spawn", Severity::Error));
	EXPECT_TRUE(HasMessage(bad, "Invalid tournament wave function call", Severity::Error));
	EXPECT_TRUE(HasMessage(bad, "no creature has the name 'Nobody'", Severity::Error));
	EXPECT_TRUE(HasMessage(bad, "'x' is not a number", Severity::Error));
	EXPECT_TRUE(HasMessage(bad, "'count' is not a whole number", Severity::Error));
}

TEST(TableStatements, AnArgumentEditKeepsTheOtherParts)
{
	const std::string text = "Unlock(Paints)|UnlockRegion(District14)";
	const auto script = ParseTableStatement(text, StatementForm::PowerList);
	const auto& argument = script.lines[1].calls.front().arguments.front();
	auto edit = SetArgument(argument, "District9");
	ASSERT_TRUE(edit);
	auto changed = ApplyEdits(text, std::span(&*edit, 1));
	ASSERT_TRUE(changed);
	EXPECT_EQ(*changed, "Unlock(Paints)|UnlockRegion(District9)");
}

TEST(TableStatements, RegionArgumentsAreFound)
{
	const std::string text = "UnlockRegion(District14)|ShowLandDeed(Region[District11])|Unlock(Roads)|GiveGift(MA_X)";
	const auto script = ParseTableStatement(text, StatementForm::PowerList);
	const auto found = FindRegionArguments(script, text);
	ASSERT_EQ(found.size(), 3u);
	EXPECT_EQ(found[0].id.In(text), "District14");
	EXPECT_TRUE(found[0].unlocks);
	EXPECT_EQ(found[1].id.In(text), "District11");
	EXPECT_EQ(found[1].function, "ShowLandDeed");
	EXPECT_FALSE(found[1].unlocks);
	EXPECT_EQ(found[2].function, "Unlock");
	EXPECT_EQ(NormaliseRegionId(" D9 "), "district9");
	EXPECT_EQ(NormaliseRegionId("9"), "district9");
	EXPECT_EQ(NormaliseRegionId("District14"), "district14");
	EXPECT_EQ(NormaliseRegionId("Metal"), "metal");
}

TEST(KnackTable, TheRowsReadWithTheirTexts)
{
	auto rows = moa::gamestate::ParseKnackTable(k_Gifts);
	ASSERT_TRUE(rows) << rows.GetError().message;
	ASSERT_EQ(rows->size(), 3u);
	EXPECT_EQ((*rows)[0].Get("m_power"), "Unlock(District14)");
	EXPECT_EQ((*rows)[1].Get("m_power"), std::format("ShowFresco({}Malmus_Intro{})", k_Open, k_Close));
	EXPECT_EQ((*rows)[2].Get("m_rewardFunction"), "Line\nTwo \"quoted\"");
	EXPECT_EQ((*rows)[2].Get("m_quantity"), "25");
	EXPECT_EQ((*rows)[2].Get("m_missing"), "");
}

TEST(KnackTable, NoEditGivesTheOriginalBytes)
{
	auto written = moa::gamestate::WriteKnackTable(k_Gifts, {});
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, k_Gifts);
	// An edit to the same text changes nothing, also for a text with escapes.
	const std::vector<KnackTextEdit> same {
	    {.row = 1, .key = "m_power", .value = std::format("ShowFresco({}Malmus_Intro{})", k_Open, k_Close)},
	    {.row = 2, .key = "m_rewardFunction", .value = "Line\nTwo \"quoted\""}};
	written = moa::gamestate::WriteKnackTable(k_Gifts, same);
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, k_Gifts);
}

TEST(KnackTable, AnEditChangesOnlyItsValue)
{
	const std::vector<KnackTextEdit> edits {
	    {.row = 0, .key = "m_power", .value = "UnlockRegion(District14)"},
	    {.row = 1, .key = "m_power", .value = std::format("ShowFresco({}Bandit{})\nX", k_Open, k_Close)}};
	auto written = moa::gamestate::WriteKnackTable(k_Gifts, edits);
	ASSERT_TRUE(written) << written.GetError().message;
	std::string expected(k_Gifts);
	auto replace = [&](std::string_view from, std::string_view to) {
		const auto at = expected.find(from);
		ASSERT_NE(at, std::string::npos);
		expected.replace(at, from.size(), to);
	};
	replace(R"j("Unlock(District14)")j", R"j("UnlockRegion(District14)")j");
	replace(CurlyEscapes(R"j("ShowFresco(<Malmus_Intro>)")j"), CurlyEscapes(R"j("ShowFresco(<Bandit>)\nX")j"));
	EXPECT_EQ(*written, expected);
	auto rows = moa::gamestate::ParseKnackTable(*written);
	ASSERT_TRUE(rows);
	EXPECT_EQ((*rows)[0].Get("m_power"), "UnlockRegion(District14)");
}

TEST(KnackTable, BadEditsAreErrors)
{
	using Edits = std::vector<KnackTextEdit>;
	EXPECT_FALSE(moa::gamestate::WriteKnackTable(k_Gifts, Edits {{.row = 9, .key = "m_power", .value = ""}}));
	EXPECT_FALSE(moa::gamestate::WriteKnackTable(k_Gifts, Edits {{.row = 0, .key = "m_quantity", .value = "2"}}));
	EXPECT_FALSE(moa::gamestate::WriteKnackTable(
	    k_Gifts, Edits {{.row = 0, .key = "m_power", .value = "A"}, {.row = 0, .key = "m_power", .value = "B"}}));
	EXPECT_FALSE(moa::gamestate::ParseKnackTable("{\"a\":1}"));
	const std::string backslash = "\\";
	EXPECT_EQ(moa::gamestate::FormatKnackString("\xF0\x9F\x98\x80"), "\"" + backslash + "ud83d" + backslash + "ude00\"");
}

namespace
{
[[nodiscard]] std::string ReadBytes(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

[[nodiscard]] std::set<std::string, std::less<>> Names(const std::vector<moa::gamestate::KnackRow>& rows, std::string_view key,
                                                       bool lower)
{
	std::set<std::string, std::less<>> names;
	for (const auto& row : rows)
	{
		auto name = std::string(row.Get(key));
		if (lower)
		{
			std::ranges::transform(name, name.begin(), [](char c) { return static_cast<char>(std::tolower(c)); });
		}
		names.insert(std::move(name));
	}
	return names;
}
} // namespace

TEST(TableStatementsRealData, EveryTableReadsChecksAndWritesBack)
{
	for (const auto* build : {"2ec5298a", "8a91370f"})
	{
		const auto folder = moa::test::ExtractedFolder() / std::format("tables-{}", build);
		if (!std::filesystem::exists(folder / "NGBusinessGift.bytes"))
		{
			GTEST_SKIP() << "no extracted tables in " << folder.string();
		}
		const auto load = [&](std::string_view table) {
			const auto text = ReadBytes(folder / std::format("{}.bytes", table));
			auto rows = moa::gamestate::ParseKnackTable(text);
			EXPECT_TRUE(rows) << table;
			return std::pair(text, rows ? std::move(*rows) : std::vector<moa::gamestate::KnackRow> {});
		};
		StatementNames names;
		names.gifts = Names(load("NGBusinessGift").second, "m_name", false);
		names.nightCards = Names(load("MANightCardInfo").second, "m_name", false);
		names.creatures = Names(load("MACreatureInfo").second, "m_name", false);
		const auto regions = load("ReactDistrictTable").second;
		names.regions = Names(regions, "m_districtID", true);
		names.regions.merge(Names(regions, "m_districtName", true));
		std::cout << build << ":\n";
		std::chrono::steady_clock::duration regionSearch {};
		for (const auto& field : StatementFields())
		{
			const auto [text, rows] = load(field.table);
			auto written = moa::gamestate::WriteKnackTable(text, {});
			ASSERT_TRUE(written);
			EXPECT_EQ(*written, text);
			size_t count = 0;
			size_t errors = 0;
			size_t warnings = 0;
			std::vector<KnackTextEdit> same;
			for (size_t r = 0; r < rows.size(); ++r)
			{
				const auto value = rows[r].Get(field.key);
				if (value.empty() || !field.HoldsStatements(rows[r].Get(field.typeKey)))
				{
					continue;
				}
				++count;
				same.push_back({.row = r, .key = std::string(field.key), .value = std::string(value)});
				const auto script = Checked(value, field.form, &names);
				// The Regions panel looks for the region arguments of each field in each frame.
				const auto start = std::chrono::steady_clock::now();
				static_cast<void>(FindRegionArguments(script, value));
				regionSearch += std::chrono::steady_clock::now() - start;
				for (const auto& diagnostic : script.diagnostics)
				{
					(diagnostic.severity == Severity::Error ? errors : warnings) += 1;
					std::cout << "  " << rows[r].Get(field.nameKey) << ": " << diagnostic.message << "\n";
				}
			}
			// Edits to the same texts give the original bytes.
			written = moa::gamestate::WriteKnackTable(text, same);
			ASSERT_TRUE(written);
			EXPECT_EQ(*written, text);
			std::cout << std::format("  {}.{}: {} rows, {} errors, {} warnings\n", field.table, field.key, count, errors,
			                         warnings);
		}
		std::cout << std::format("  the search of the region arguments of all fields takes {} microseconds\n",
		                         std::chrono::duration_cast<std::chrono::microseconds>(regionSearch).count());
	}
}
