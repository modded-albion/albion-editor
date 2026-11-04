/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <cmath>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <moa/gamestate/DistrictsWriter.h>
#include <moa/gamestate/GameState.h>
#include <moa/gamestate/GameStateWriter.h>
#include <moa/gamestate/JsonText.h>

#include "TestData.h"

using namespace moa;
namespace json = moa::gamestate::json;

namespace
{
/// A GameState in the style of the game, with numbers in unusual forms and strings with escapes.
constexpr std::string_view k_GameState = R"({
    "m_header": 815991328,
    "m_odd": [1E+2, -0.0, 1.50, 0.000001, 9.254577548745147e-7, -30.358430862426759],
    "m_buildings": [
        {
            "m_buildingDesign": {
                "rid": 1000
            },
            "m_name": "CottersHouse",
            "m_title": "A \"quoted\" title \u00e9 \ud83d\ude00 \/ \n",
            "m_setPiecePrefab": "",
            "m_x": -33.03504943847656,
            "m_z": 36.4727897644043,
            "m_direction": 507.0,
            "m_id": 43
        },
        {
            "m_buildingDesign": {
                "rid": 1001
            },
            "m_name": "Mill",
            "m_title": "",
            "m_setPiecePrefab": "",
            "m_x": 10.0,
            "m_z": 2E1,
            "m_direction": 0,
            "m_id": 101
        }
    ],
    "m_decorations": [
        {
            "m_name": "Bench",
            "m_displayName": "A bench",
            "m_position": {
                "x": 1.5,
                "y": 2.0,
                "z": 3.25
            },
            "m_rotation": {
                "x": 0.0,
                "y": 90.0,
                "z": 0.0
            },
            "m_scale": {
                "x": 1.0,
                "y": 1.0,
                "z": 1.0
            },
            "m_health": 7
        }
    ],
    "m_buildHelpers": [
        {
            "m_wildBlockID": 333,
            "m_buildingID": 101
        },
        {
            "m_wildBlockID": 334,
            "m_buildingID": 43
        }
    ],
    "m_paths": [
        {
            "m_roadType": 1,
            "m_path": [
                {
                    "x": 0.0,
                    "y": 0.0,
                    "z": 0.0
                },
                {
                    "x": 4.0,
                    "y": 0.0,
                    "z": 0.0
                }
            ],
            "m_isPlayerPath": false,
            "m_isConstructionValid": 1,
            "m_cachedIndex": 0,
            "m_finishedDistance": 4.0,
            "m_cachedLength": 4.0,
            "m_cachedLocStep": 0.2
        }
    ],
    "references": {
        "version": 2,
        "RefIds": [
            {
                "rid": 1000,
                "type": {
                    "class": "GameState_Design"
                },
                "data": {
                    "m_design": "a|b"
                }
            },
            {
                "rid": 1001,
                "type": {
                    "class": "GameState_Design"
                },
                "data": {
                    "m_design": "c|d"
                }
            }
        ]
    }
}
)";

std::string WithCrLf(std::string_view text)
{
	std::string out;
	for (const auto c : text)
	{
		if (c == '\n')
		{
			out += '\r';
		}
		out += c;
	}
	return out;
}

std::string Write(std::string_view original, const gamestate::EditedGameState& edited)
{
	auto json = gamestate::WriteGameState(original, edited);
	EXPECT_TRUE(json) << (json ? "" : json.GetError().message);
	return json ? *json : std::string {};
}

gamestate::GameState Parse(std::string_view text)
{
	auto state = gamestate::ParseGameState(text);
	EXPECT_TRUE(state) << (state ? "" : state.GetError().message);
	return state ? std::move(*state) : gamestate::GameState {};
}

std::vector<std::string> Lines(std::string_view text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (start <= text.size())
	{
		const auto end = text.find('\n', start);
		lines.emplace_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
		if (end == std::string_view::npos)
		{
			break;
		}
		start = end + 1;
	}
	return lines;
}

/// The lines that an edit removes and adds, after the lines that stay the same at the start and at the end.
struct LineChange
{
	std::vector<std::string> removed;
	std::vector<std::string> added;
};

/// Compare two texts line by line, and return each block of lines that is different. The texts must be in the same
/// order, so that a common subsequence of lines shows the changes.
std::vector<LineChange> LineDiff(std::string_view before, std::string_view after)
{
	const auto a = Lines(before);
	const auto b = Lines(after);
	std::vector<LineChange> changes;
	size_t i = 0;
	size_t j = 0;
	while (i < a.size() || j < b.size())
	{
		if (i < a.size() && j < b.size() && a[i] == b[j])
		{
			++i;
			++j;
			continue;
		}
		// Find the next line that is the same in both texts, near the change.
		LineChange change;
		bool found = false;
		for (size_t distance = 1; distance < 4096 && !found; ++distance)
		{
			for (size_t skipA = 0; skipA <= distance && !found; ++skipA)
			{
				const auto skipB = distance - skipA;
				if (i + skipA < a.size() && j + skipB < b.size() && a[i + skipA] == b[j + skipB] &&
				    (i + skipA + 1 >= a.size() || j + skipB + 1 >= b.size() || a[i + skipA + 1] == b[j + skipB + 1]))
				{
					change.removed.assign(a.begin() + static_cast<ptrdiff_t>(i), a.begin() + static_cast<ptrdiff_t>(i + skipA));
					change.added.assign(b.begin() + static_cast<ptrdiff_t>(j), b.begin() + static_cast<ptrdiff_t>(j + skipB));
					i += skipA;
					j += skipB;
					found = true;
				}
			}
		}
		if (!found)
		{
			change.removed.assign(a.begin() + static_cast<ptrdiff_t>(i), a.end());
			change.added.assign(b.begin() + static_cast<ptrdiff_t>(j), b.end());
			i = a.size();
			j = b.size();
		}
		changes.push_back(std::move(change));
	}
	return changes;
}

std::string ReadFile(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(file), {}};
}

const std::filesystem::path k_Extracted = moa::test::ExtractedFolder();
} // namespace

// ---- The reader -------------------------------------------------------------------------------------------------

TEST(JsonText, ReadsTheSpansOfValues)
{
	constexpr std::string_view text = R"( {"a": [1, "x\"y", {"b": true}], "c": null} )";
	auto document = json::Document::Parse(text);
	ASSERT_TRUE(document) << document.GetError().message;
	const auto& root = document->Root();
	ASSERT_TRUE(root.IsObject());
	EXPECT_EQ(document->Span(root), R"({"a": [1, "x\"y", {"b": true}], "c": null})");
	const auto* a = root.Find("a");
	ASSERT_NE(a, nullptr);
	ASSERT_EQ(a->items.size(), 3u);
	EXPECT_EQ(document->Span(a->items[1]), R"("x\"y")");
	EXPECT_EQ(document->String(a->items[1]), "x\"y");
	EXPECT_EQ(document->Integer(a->items[0]), 1);
	EXPECT_EQ(document->Bool(*a->items[2].Find("b")), true);
	EXPECT_EQ(root.Find("c")->kind, json::Kind::Null);
	EXPECT_EQ(root.Find("d"), nullptr);
}

TEST(JsonText, DecodesEscapes)
{
	constexpr std::string_view text = R"(["\u00e9\ud83d\ude00\/\\\b\f\n\r\t"])";
	auto document = json::Document::Parse(text);
	ASSERT_TRUE(document);
	EXPECT_EQ(document->String(document->Root().items[0]), "\xC3\xA9\xF0\x9F\x98\x80/\\\b\f\n\r\t");
}

TEST(JsonText, RefusesBadText)
{
	for (const std::string_view text : {"", "{", "[1,]", "{\"a\" 1}", "01", "1.", "-", "\"\\x\"", "[1] 2", "tru"})
	{
		EXPECT_FALSE(json::Document::Parse(text)) << text;
	}
}

TEST(JsonText, FindsTheStyleOfTheText)
{
	const auto lf = json::Document::Parse(k_GameState);
	ASSERT_TRUE(lf);
	EXPECT_EQ(lf->Newline(), "\n");
	EXPECT_EQ(lf->IndentUnit(), "    ");
	const auto crlfText = WithCrLf(k_GameState);
	const auto crlf = json::Document::Parse(crlfText);
	ASSERT_TRUE(crlf);
	EXPECT_EQ(crlf->Newline(), "\r\n");
}

TEST(JsonText, NumbersInTheStyleOfTheGame)
{
	EXPECT_EQ(json::FormatNumber(507.0), "507.0");
	EXPECT_EQ(json::FormatNumber(0.0), "0.0");
	EXPECT_EQ(json::FormatNumber(-40.0), "-40.0");
	EXPECT_EQ(json::FormatNumber(static_cast<double>(-33.03504943847656f)), "-33.03504943847656");
	// The game wrote this number with a last digit of 4; the shortest form ends with 3.
	EXPECT_EQ(json::FormatNumber(0.0000017024382259478444), "0.0000017024382259478443");
	EXPECT_EQ(json::FormatNumber(9.254577548745146e-7), "9.254577548745146e-7");
	EXPECT_EQ(json::FormatNumber(1e21), "1e+21");
	EXPECT_EQ(json::FormatNumber(123456789012345680000.0), "123456789012345680000.0");
	// Each number reads back to the same float.
	for (const auto value : {0.1f, -30.358430862426758f, 3.4e38f, 1e-30f, 4636.9053f})
	{
		const auto text = json::FormatNumber(value);
		EXPECT_EQ(static_cast<float>(std::stod(text)), value) << text;
	}
}

TEST(JsonText, StringsKeepTheirCharacters)
{
	EXPECT_EQ(json::FormatString("a\"b\\c\nd\x01\xC3\xA9/"), "\"a\\\"b\\\\c\\nd\\u0001\xC3\xA9/\"");
}

// ---- The writers --------------------------------------------------------------------------------------------------

TEST(JsonTextPatch, NoEditGivesTheSameBytes)
{
	const auto state = Parse(k_GameState);
	EXPECT_EQ(Write(k_GameState, gamestate::Unchanged(state)), k_GameState);
	const auto crlf = WithCrLf(k_GameState);
	EXPECT_EQ(Write(crlf, gamestate::Unchanged(Parse(crlf))), crlf);
}

TEST(JsonTextPatch, OneChangedValueChangesOnlyItsSpan)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.buildings[0].value.x = -40.0f;
	const auto written = Write(k_GameState, edited);
	std::string expected(k_GameState);
	const auto position = expected.find("-33.03504943847656");
	expected.replace(position, std::string_view("-33.03504943847656").size(), "-40.0");
	EXPECT_EQ(written, expected);
}

TEST(JsonTextPatch, ANestedValueChangesOnlyItsSpan)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.decorations[0].value.position.y = 2.5f;
	std::string expected(k_GameState);
	const auto position = expected.find("\"y\": 2.0");
	expected.replace(position, std::string_view("\"y\": 2.0").size(), "\"y\": 2.5");
	EXPECT_EQ(Write(k_GameState, edited), expected);
}

TEST(JsonTextPatch, StringsWithEscapesStay)
{
	const auto state = Parse(k_GameState);
	ASSERT_EQ(state.buildings[0].title, "A \"quoted\" title \xC3\xA9 \xF0\x9F\x98\x80 / \n");
	auto edited = gamestate::Unchanged(state);
	edited.buildings[1].value.title = "New \"one\"";
	const auto written = Write(k_GameState, edited);
	EXPECT_NE(written.find(R"("m_title": "A \"quoted\" title \u00e9 \ud83d\ude00 \/ \n",)"), std::string::npos);
	EXPECT_NE(written.find(R"("m_title": "New \"one\"",)"), std::string::npos);
	const auto changes = LineDiff(k_GameState, written);
	ASSERT_EQ(changes.size(), 1u);
	EXPECT_EQ(changes[0].added, std::vector<std::string> {R"(            "m_title": "New \"one\"",)"});
}

TEST(JsonTextPatch, AnAppendedItemKeepsTheTextAround)
{
	for (const auto& original : {std::string(k_GameState), WithCrLf(k_GameState)})
	{
		const auto state = Parse(original);
		auto edited = gamestate::Unchanged(state);
		auto copy = edited.decorations[0];
		copy.sourceIndex = -1;
		copy.copyOf = 0;
		copy.value.position.x = 8.0f;
		edited.decorations.push_back(copy);
		const auto written = Write(original, edited);

		// The original record gets a comma, and the new record follows it with the same text and one new number.
		const auto first = original.find("\"m_decorations\"");
		const auto end = original.find("\"m_buildHelpers\"");
		const auto block = original.substr(first, end - first);
		const auto recordBegin = block.find('{');
		const auto recordEnd = block.rfind('}') + 1;
		const auto record = block.substr(recordBegin, recordEnd - recordBegin);
		const auto newline = original.find('\r') != std::string::npos ? std::string("\r\n") : std::string("\n");
		auto newRecord = record;
		newRecord.replace(newRecord.find("\"x\": 1.5"), 8, "\"x\": 8.0");
		std::string expected = original;
		expected.insert(first + recordEnd, "," + newline + "        " + newRecord);
		EXPECT_EQ(written, expected);
	}
}

TEST(JsonTextPatch, ARemovedItemKeepsTheTextAround)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	edited.buildings.erase(edited.buildings.begin()); // The cotter's house, id 43.
	const auto written = Write(k_GameState, edited);
	const auto changes = LineDiff(k_GameState, written);
	// The building (12 lines) and its build helper (4 lines) go. All other lines stay.
	ASSERT_EQ(changes.size(), 2u);
	EXPECT_EQ(changes[0].removed.size(), 12u);
	EXPECT_TRUE(changes[0].added.empty());
	EXPECT_EQ(changes[1].removed, std::vector<std::string>({"        },", "        {", "            \"m_wildBlockID\": 334,",
	                                                        "            \"m_buildingID\": 43"}));
	EXPECT_TRUE(changes[1].added.empty());
	EXPECT_EQ(written.find("\"m_id\": 43"), std::string::npos);
	EXPECT_TRUE(gamestate::ParseGameState(written));
}

TEST(JsonTextPatch, AnEmptyListGetsTheIndentOfTheText)
{
	constexpr std::string_view text = "{\r\n    \"m_buildings\": [],\r\n    \"m_farms\": [\r\n        {\r\n"
	                                  "            \"m_position\": {\r\n                \"x\": 1.0,\r\n"
	                                  "                \"y\": 2.0,\r\n                \"z\": 3.0\r\n            },\r\n"
	                                  "            \"m_radius\": 4.0\r\n        }\r\n    ]\r\n}";
	const auto state = Parse(text);
	auto edited = gamestate::Unchanged(state);
	edited.farms.erase(edited.farms.begin());
	EXPECT_EQ(Write(text, edited), "{\r\n    \"m_buildings\": [],\r\n    \"m_farms\": []\r\n}");
}

TEST(JsonTextPatch, PathPointsAreAddedAndRemovedAtTheEnd)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	auto& path = (*edited.paths)[0].value;
	path.points.push_back({8.0f, 0.0f, 0.0f});
	const auto added = Write(k_GameState, edited);
	// The new point follows the last point with the separator and the indent of the list.
	std::string expected(k_GameState);
	const auto last = expected.find("}", expected.find("\"x\": 4.0")) + 1;
	expected.insert(last, ",\n                {\n                    \"x\": 8.0,\n                    \"y\": 0.0,\n"
	                      "                    \"z\": 0.0\n                }");
	EXPECT_EQ(added, expected);
	path.points.resize(1);
	const auto removed = Write(k_GameState, edited);
	const auto removedChanges = LineDiff(k_GameState, removed);
	ASSERT_EQ(removedChanges.size(), 1u);
	EXPECT_EQ(removedChanges[0].removed.size(), 5u);
	EXPECT_TRUE(removedChanges[0].added.empty());
}

TEST(JsonTextPatch, ACopiedBuildingGetsANewDesignAtTheEnd)
{
	const auto state = Parse(k_GameState);
	auto edited = gamestate::Unchanged(state);
	auto copy = edited.buildings[1];
	copy.sourceIndex = -1;
	copy.copyOf = 1;
	copy.value.id = 102;
	edited.buildings.push_back(copy);
	const auto written = Write(k_GameState, edited);
	const auto result = Parse(written);
	ASSERT_EQ(result.buildings.size(), 3u);
	EXPECT_EQ(result.buildings[2].design, "c|d");
	EXPECT_NE(written.find("\"rid\": 1002"), std::string::npos);
	// The numbers of the original record stay in their original form in the copy.
	EXPECT_NE(written.rfind("\"m_z\": 2E1"), written.find("\"m_z\": 2E1"));
}

TEST(JsonTextPatch, ADistrictCornerChangesOneLineAndKeepsCrLf)
{
	constexpr std::string_view text =
	    "{\r\n    \"m_districtPolygons\": [\r\n        {\r\n            \"m_edges\": [\r\n                0,\r\n"
	    "                1,\r\n                2\r\n            ],\r\n            \"m_name\": \"A\"\r\n        }\r\n    ],\r\n"
	    "    \"m_districtEdges\": [\r\n"
	    "        {\r\n            \"m_vertex1\": 0,\r\n            \"m_vertex2\": 1,\r\n            \"m_district1\": 0,\r\n"
	    "            \"m_district2\": -1,\r\n            \"m_district1EdgePerpendicular\": {\r\n"
	    "                \"x\": 0.0,\r\n                \"y\": 1.0\r\n            }\r\n        },\r\n"
	    "        {\r\n            \"m_vertex1\": 1,\r\n            \"m_vertex2\": 2,\r\n            \"m_district1\": 0,\r\n"
	    "            \"m_district2\": -1,\r\n            \"m_district1EdgePerpendicular\": {\r\n"
	    "                \"x\": -0.7071067690849304,\r\n                \"y\": -0.7071067690849304\r\n            }\r\n"
	    "        },\r\n"
	    "        {\r\n            \"m_vertex1\": 2,\r\n            \"m_vertex2\": 0,\r\n            \"m_district1\": 0,\r\n"
	    "            \"m_district2\": -1,\r\n            \"m_district1EdgePerpendicular\": {\r\n"
	    "                \"x\": 1.0,\r\n                \"y\": 0.0\r\n            }\r\n        }\r\n    ],\r\n"
	    "    \"m_districtVertices\": [\r\n        {\r\n            \"x\": 0.0,\r\n            \"y\": 0.0\r\n        },\r\n"
	    "        {\r\n            \"x\": 10.0,\r\n            \"y\": 0.0\r\n        },\r\n"
	    "        {\r\n            \"x\": 0.0,\r\n            \"y\": 10.000000000000001E0\r\n        }\r\n    ]\r\n}\r\n";
	auto map = gamestate::ParseDistricts(text);
	ASSERT_TRUE(map) << map.GetError().message;
	auto edited = gamestate::UnchangedDistricts(*map);
	auto unchanged = gamestate::WriteDistricts(text, edited);
	ASSERT_TRUE(unchanged) << unchanged.GetError().message;
	EXPECT_EQ(*unchanged, text);

	edited.vertices[1].position.x = 12.5f;
	auto moved = gamestate::WriteDistricts(text, edited);
	ASSERT_TRUE(moved);
	auto changes = LineDiff(text, *moved);
	ASSERT_EQ(changes.size(), 1u);
	EXPECT_EQ(changes[0].added, std::vector<std::string> {"            \"x\": 12.5,\r"});

	// A new vertex and a new edge are new lines in the style of the text.
	edited.vertices.push_back({.position = {5.0f, 5.0f}, .sourceIndex = -1});
	edited.edges.push_back({.vertex1 = 2,
	                        .vertex2 = 3,
	                        .district1 = 0,
	                        .district2 = -1,
	                        .perpendicular = gamestate::Vec2 {0.0f, 1.0f},
	                        .sourceIndex = -1,
	                        .copyOf = -1});
	edited.districts[0].edges.push_back(3);
	auto grown = gamestate::WriteDistricts(text, edited);
	ASSERT_TRUE(grown) << grown.GetError().message;
	EXPECT_EQ(grown->find("\n", 0) - 1, grown->find("\r\n"));
	EXPECT_EQ(std::ranges::count(*grown, '\n'), std::ranges::count(*grown, '\r'));
	EXPECT_NE(grown->find("        {\r\n            \"x\": 5.0,\r\n            \"y\": 5.0\r\n        }\r\n    ]"),
	          std::string::npos);
	EXPECT_NE(grown->find("                2,\r\n                3\r\n            ],"), std::string::npos);
	EXPECT_NE(grown->find("            \"m_district1EdgePerpendicular\": {\r\n                \"x\": 0.0,\r\n"
	                      "                \"y\": 1.0\r\n            }\r\n        }\r\n    ],"),
	          std::string::npos);
	auto reread = gamestate::ParseDistricts(*grown);
	ASSERT_TRUE(reread) << reread.GetError().message;
	EXPECT_EQ(reread->vertices.size(), 4u);
	EXPECT_EQ(reread->edges.size(), 4u);
}

// ---- The data of the game, where the extracted files are ----------------------------------------------------------

TEST(JsonTextRealData, TheStartMapWritesBackByteForByte)
{
	const auto path = k_Extracted / "seedmoa.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted seedmoa";
	}
	const auto text = ReadFile(path);
	const auto state = Parse(text);
	const auto written = Write(text, gamestate::Unchanged(state));
	EXPECT_EQ(written.size(), text.size());
	EXPECT_TRUE(written == text);
}

TEST(JsonTextRealData, TheDistrictsWriteBackByteForByte)
{
	const auto path = k_Extracted / "MOADistricts.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted MOADistricts";
	}
	const auto text = ReadFile(path);
	auto map = gamestate::ParseDistricts(text);
	ASSERT_TRUE(map);
	auto written = gamestate::WriteDistricts(text, gamestate::UnchangedDistricts(*map));
	ASSERT_TRUE(written) << written.GetError().message;
	EXPECT_EQ(written->size(), text.size());
	EXPECT_TRUE(*written == text);
}

TEST(JsonTextRealData, EditsChangeOnlyTheEditedLines)
{
	const auto path = k_Extracted / "seedmoa.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted seedmoa";
	}
	const auto text = ReadFile(path);
	const auto state = Parse(text);

	// Move a building: one line.
	{
		auto edited = gamestate::Unchanged(state);
		edited.buildings[10].value.x += 2.0f;
		const auto changes = LineDiff(text, Write(text, edited));
		ASSERT_EQ(changes.size(), 1u);
		ASSERT_EQ(changes[0].added.size(), 1u);
		EXPECT_NE(changes[0].added[0].find("\"m_x\": "), std::string::npos);
	}
	// Move a point of a path: the point and the values that the game computes.
	{
		auto edited = gamestate::Unchanged(state);
		auto& path40 = (*edited.paths)[40].value;
		path40.points[0].x += 2.0f;
		path40.cachedLength = 0.0f;
		path40.cachedLocStep = 0.0f;
		const auto changes = LineDiff(text, Write(text, edited));
		size_t lines = 0;
		for (const auto& change : changes)
		{
			EXPECT_EQ(change.removed.size(), change.added.size());
			for (const auto& line : change.added)
			{
				const bool expected = line.find("\"x\": ") != std::string::npos ||
				                      line.find("\"m_cachedLength\": 0.0") != std::string::npos ||
				                      line.find("\"m_cachedLocStep\": 0.0") != std::string::npos;
				EXPECT_TRUE(expected) << line;
				++lines;
			}
		}
		EXPECT_GE(lines, 1u);
		EXPECT_LE(lines, 3u);
	}
	// Add a decoration: the new record, and a comma after the record before it.
	{
		auto edited = gamestate::Unchanged(state);
		auto copy = edited.decorations.back();
		copy.sourceIndex = -1;
		copy.copyOf = static_cast<int32_t>(edited.decorations.size() - 1);
		copy.value.position.x += 3.0f;
		edited.decorations.push_back(copy);
		const auto written = Write(text, edited);
		const auto changes = LineDiff(text, written);
		// The record before the new record gets a comma: the diff shows it as one changed line, or as the closing
		// line of the new record.
		ASSERT_EQ(changes.size(), 1u);
		EXPECT_LE(changes[0].removed.size(), 1u);
		EXPECT_GT(changes[0].added.size(), 3u);
		EXPECT_EQ(changes[0].added.front(), "        },");
		EXPECT_EQ(Parse(written).decorations.size(), state.decorations.size() + 1);
	}
}

TEST(JsonTextRealData, ADistrictCornerChangesOnlyItsLine)
{
	const auto path = k_Extracted / "MOADistricts.bytes";
	if (!std::filesystem::exists(path))
	{
		GTEST_SKIP() << "no extracted MOADistricts";
	}
	const auto text = ReadFile(path);
	auto map = gamestate::ParseDistricts(text);
	ASSERT_TRUE(map);
	auto edited = gamestate::UnchangedDistricts(*map);
	edited.vertices[7].position.y += 1.5f;
	auto written = gamestate::WriteDistricts(text, edited);
	ASSERT_TRUE(written) << written.GetError().message;
	const auto changes = LineDiff(text, *written);
	ASSERT_EQ(changes.size(), 1u);
	ASSERT_EQ(changes[0].added.size(), 1u);
	EXPECT_NE(changes[0].added[0].find("\"y\": "), std::string::npos);
	EXPECT_EQ(changes[0].added[0].back(), '\r');
}
