/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/HandPowers.h>

#include "TestData.h"

using namespace moa;
using gamestate::HandPowerField;

namespace
{
/// Two hand powers in the form of the game: one line, most numbers as text, some as JSON numbers, empty texts.
constexpr std::string_view k_Powers =
    R"([{"id":"aa01","m_indexer":"Dig1","m_name":"Dig","m_level":1,"m_baseDamage":"5.00","m_minDamage":"",)"
    R"("m_knockbackPower":"","m_numOfHits":"","m_perChainDamageModifier":"","m_aoeRadius":"","m_attackWidth":"",)"
    R"("m_attackLength":"","m_bonusAttackChance":"","m_tickSpeed":"0.25","m_manaCost":0,"m_manaCostPerSecond":"",)"
    R"("m_baseCooldownTime":"1.00","m_title":"Dig Level 1","m_description":"Grants the power to dig.",)"
    R"("m_targetAnimOverride":""},{"id":"bb02","m_indexer":"Fireball1","m_name":"Fireball","m_level":1,)"
    R"("m_baseDamage":"85.00","m_minDamage":10,"m_knockbackPower":"2.50","m_numOfHits":3,)"
    R"("m_perChainDamageModifier":"","m_aoeRadius":"4.00","m_attackWidth":"","m_attackLength":"",)"
    R"("m_bonusAttackChance":"0.10","m_tickSpeed":"","m_manaCost":25,"m_manaCostPerSecond":"",)"
    R"("m_baseCooldownTime":"2.00","m_title":"Fireball Level 1","m_description":"A ball of \"fire\".",)"
    R"("m_targetAnimOverride":"Burn"}])";

std::vector<gamestate::HandPower> Parse(std::string_view json)
{
	auto powers = gamestate::ParseHandPowers(json);
	EXPECT_TRUE(powers) << powers.GetError().message;
	return powers ? std::move(*powers) : std::vector<gamestate::HandPower> {};
}

std::string Write(std::string_view json, const std::vector<gamestate::HandPower>& powers)
{
	auto written = gamestate::WriteHandPowers(json, powers);
	EXPECT_TRUE(written) << written.GetError().message;
	return written ? std::move(*written) : std::string {};
}

/// Replace the first occurrence of a text, for the expected output of a test.
std::string Replaced(std::string_view text, std::string_view from, std::string_view to)
{
	std::string out(text);
	const auto at = out.find(from);
	EXPECT_NE(at, std::string::npos) << from;
	out.replace(at, from.size(), to);
	return out;
}

std::string ReadFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const std::filesystem::path k_Extracted = moa::test::ExtractedFolder();
} // namespace

TEST(HandPowers, ReadsTheRecords)
{
	const auto powers = Parse(k_Powers);
	ASSERT_EQ(powers.size(), 2u);
	const auto& dig = powers[0];
	EXPECT_EQ(dig.id, "aa01");
	EXPECT_EQ(dig.indexer, "Dig1");
	EXPECT_EQ(dig.name, "Dig");
	EXPECT_EQ(dig.level, 1);
	EXPECT_EQ(dig.title, "Dig Level 1");
	EXPECT_EQ(dig.Value(HandPowerField::BaseDamage), 5.0f);
	EXPECT_EQ(dig.Value(HandPowerField::TickSpeed), 0.25f);
	EXPECT_EQ(dig.Value(HandPowerField::ManaCost), 0.0f);
	EXPECT_FALSE(dig.Value(HandPowerField::MinDamage));
	EXPECT_FALSE(dig.Value(HandPowerField::ManaCostPerSecond));
	const auto& fireball = powers[1];
	EXPECT_EQ(fireball.Value(HandPowerField::MinDamage), 10.0f);
	EXPECT_EQ(fireball.Value(HandPowerField::NumOfHits), 3.0f);
	EXPECT_EQ(fireball.Value(HandPowerField::BonusAttackChance), 0.1f);
	EXPECT_EQ(fireball.description, "A ball of \"fire\".");
	EXPECT_EQ(fireball.targetAnimOverride, "Burn");
}

TEST(HandPowers, RefusesBadText)
{
	EXPECT_FALSE(gamestate::ParseHandPowers("{}"));
	EXPECT_FALSE(gamestate::ParseHandPowers("[1]"));
	EXPECT_FALSE(gamestate::ParseHandPowers("[{"));
}

TEST(HandPowers, NoEditGivesTheSameText)
{
	EXPECT_EQ(Write(k_Powers, Parse(k_Powers)), k_Powers);
}

TEST(HandPowers, EditsKeepTheFormOfEachValue)
{
	auto powers = Parse(k_Powers);
	powers[0].Value(HandPowerField::BaseDamage) = 7.5f;          // text: two decimals
	powers[0].Value(HandPowerField::ManaCost) = 12.0f;           // number: a whole number
	powers[0].Value(HandPowerField::MinDamage) = 1.0f;           // empty text: a text
	powers[1].Value(HandPowerField::KnockbackPower).reset();     // text: an empty text
	powers[1].Value(HandPowerField::BonusAttackChance) = 0.125f; // two decimals change the value
	powers[1].title = "Big Fireball";

	auto expected = Replaced(k_Powers, R"("m_baseDamage":"5.00")", R"("m_baseDamage":"7.50")");
	expected = Replaced(expected, R"("m_manaCost":0,)", R"("m_manaCost":12,)");
	expected = Replaced(expected, R"("m_minDamage":"",)", R"("m_minDamage":"1.00",)");
	expected = Replaced(expected, R"("m_knockbackPower":"2.50")", R"("m_knockbackPower":"")");
	expected = Replaced(expected, R"("m_bonusAttackChance":"0.10")", R"("m_bonusAttackChance":"0.125")");
	expected = Replaced(expected, R"("m_title":"Fireball Level 1")", R"("m_title":"Big Fireball")");
	const auto written = Write(k_Powers, powers);
	EXPECT_EQ(written, expected);

	const auto reread = Parse(written);
	ASSERT_EQ(reread.size(), 2u);
	EXPECT_EQ(reread[0].Value(HandPowerField::BaseDamage), 7.5f);
	EXPECT_EQ(reread[1].Value(HandPowerField::BonusAttackChance), 0.125f);
	EXPECT_FALSE(reread[1].Value(HandPowerField::KnockbackPower));
}

TEST(HandPowers, RefusesAListThatIsNotTheOriginal)
{
	auto powers = Parse(k_Powers);
	powers.pop_back();
	EXPECT_FALSE(gamestate::WriteHandPowers(k_Powers, powers));
	powers = Parse(k_Powers);
	std::swap(powers[0], powers[1]);
	EXPECT_FALSE(gamestate::WriteHandPowers(k_Powers, powers));
}

TEST(HandPowers, TheManaOfTheHandChangesOnlyItsNumber)
{
	constexpr std::string_view json = "{\n    \"m_version\": 1,\n    \"m_powerMana\": 500.0,\n    \"m_other\": 2\n}\n";
	auto state = gamestate::ParseGameState(json);
	ASSERT_TRUE(state);
	EXPECT_EQ(state->powerMana, 500.0f);
	auto edited = gamestate::Unchanged(*state);
	auto written = gamestate::WriteGameState(json, edited);
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, json);
	edited.powerMana = 250.5f;
	written = gamestate::WriteGameState(json, edited);
	ASSERT_TRUE(written);
	EXPECT_EQ(*written, Replaced(json, "500.0", "250.5"));

	// A GameState with no mana refuses a new mana.
	constexpr std::string_view noMana = "{\"m_version\": 1}";
	auto other = gamestate::ParseGameState(noMana);
	ASSERT_TRUE(other);
	EXPECT_FALSE(other->powerMana);
	auto withMana = gamestate::Unchanged(*other);
	EXPECT_EQ(*gamestate::WriteGameState(noMana, withMana), noMana);
	withMana.powerMana = 1.0f;
	EXPECT_FALSE(gamestate::WriteGameState(noMana, withMana));
}

TEST(HandPowersRealData, TheHandPowersReadAndWriteBack)
{
	const auto path = k_Extracted / "MAHandPowerInfo.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted MAHandPowerInfo";
	}
	const auto json = ReadFile(path);
	auto powers = Parse(json);
	ASSERT_EQ(powers.size(), 30u);
	EXPECT_EQ(Write(json, powers), json);

	// A new mana cost of one power changes only its value.
	auto& fireball = *std::ranges::find(powers, "Fireball2", &gamestate::HandPower::indexer);
	ASSERT_EQ(fireball.Value(HandPowerField::ManaCost), 35.0f);
	fireball.Value(HandPowerField::ManaCost) = 30.0f;
	const auto written = Write(json, powers);
	ASSERT_EQ(written.size(), json.size());
	size_t different = 0;
	for (size_t i = 0; i < json.size(); ++i)
	{
		different += json[i] != written[i] ? 1 : 0;
	}
	EXPECT_EQ(different, 1u);
}
