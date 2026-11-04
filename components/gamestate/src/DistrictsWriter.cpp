/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/DistrictsWriter.h"

#include <cstddef>

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "JsonRecord.h"
#include "moa/gamestate/JsonText.h"

namespace moa::gamestate
{

namespace
{
using json::Document;
using json::Patch;
using json::RecordEdit;
using json::Value;

/// Return the list of the original text, or null.
[[nodiscard]] const Value* OriginalList(const Document& document, const char* key)
{
	const auto* list = document.Root().Find(key);
	return list != nullptr && list->IsArray() ? list : nullptr;
}

[[nodiscard]] Result<const Value*> Record(const Value* list, int32_t index, const char* what)
{
	if (list == nullptr || index < 0 || static_cast<size_t>(index) >= list->items.size() ||
	    !list->items[static_cast<size_t>(index)].IsObject())
	{
		return MakeError("the {} {} is not in the original districts", what, index);
	}
	return &list->items[static_cast<size_t>(index)];
}

/// The indent of a new item of a list, which can be missing from the original text.
[[nodiscard]] std::string NewItemIndent(const Document& document, const Value* list)
{
	if (list != nullptr)
	{
		return json::ItemIndent(document, *list);
	}
	return std::string(document.IndentUnit()) + std::string(document.IndentUnit());
}

/// Write a list as the new value of a key of the root: replace the original list, or add the key.
void WriteRootList(Patch& patch, const char* key, const Value* original, std::span<const std::string> items)
{
	const auto& document = patch.GetDocument();
	if (original != nullptr)
	{
		auto text = json::FormatArray(document, *original, items);
		if (text != document.Span(*original))
		{
			patch.Replace(*original, std::move(text));
		}
		return;
	}
	const auto indent = std::string(document.IndentUnit());
	std::string text = "[";
	for (size_t i = 0; i < items.size(); ++i)
	{
		text += i == 0 ? "" : ",";
		text += document.Newline();
		text += indent;
		text += indent;
		text += items[i];
	}
	text += items.empty() ? "]" : std::string(document.Newline()) + indent + "]";
	RecordEdit(patch, document.Root()).Set(key, std::move(text));
}

/// Write a list of numbers on separate lines. `indent` is the indent of the line that holds the opening bracket.
[[nodiscard]] std::string ListText(const Document& document, std::span<const std::string> items, std::string_view indent)
{
	std::string text = "[";
	for (size_t i = 0; i < items.size(); ++i)
	{
		text += i == 0 ? "" : ",";
		text += document.Newline();
		text += indent;
		text += document.IndentUnit();
		text += items[i];
	}
	text += items.empty() ? "]" : std::string(document.Newline()) + std::string(indent) + "]";
	return text;
}

[[nodiscard]] std::string VectorText(const Document& document, Vec2 value, std::string_view indent)
{
	const std::array<std::pair<std::string_view, std::string>, 2> members {{
	    {"x", json::FormatNumber(value.x)},
	    {"y", json::FormatNumber(value.y)},
	}};
	return json::FormatObject(document, members, indent);
}
} // namespace

Result<std::string> WriteDistricts(std::string_view originalJson, const EditedDistricts& edited)
{
	const auto parsed = Document::Parse(originalJson);
	if (!parsed || !parsed->Root().IsObject())
	{
		return MakeError("the original districts are not a JSON object");
	}
	const auto& document = *parsed;
	// The writer copies the original text, and replaces only the values that change. The line ends and the indent
	// of new text come from the original text.
	Patch patch(document);
	const auto vertexCount = static_cast<int32_t>(edited.vertices.size());
	const auto edgeCount = static_cast<int32_t>(edited.edges.size());
	const auto districtCount = static_cast<int32_t>(edited.districts.size());
	if (edited.districts.empty())
	{
		return MakeError("the districts must keep at least one district");
	}

	const auto* originalVertices = OriginalList(document, "m_districtVertices");
	const auto vertexIndent = NewItemIndent(document, originalVertices);
	std::vector<std::string> vertices;
	for (const auto& vertex : edited.vertices)
	{
		if (vertex.sourceIndex < 0)
		{
			vertices.push_back(VectorText(document, vertex.position, vertexIndent));
			continue;
		}
		const auto original = Record(originalVertices, vertex.sourceIndex, "vertex");
		if (!original)
		{
			return original.GetError();
		}
		Patch item(document, **original);
		RecordEdit edit(item, **original);
		edit.SetFloat("x", vertex.position.x);
		edit.SetFloat("y", vertex.position.y);
		vertices.push_back(item.Render());
	}

	const auto* originalEdges = OriginalList(document, "m_districtEdges");
	const auto edgeIndent = NewItemIndent(document, originalEdges);
	std::vector<std::string> edges;
	for (const auto& edge : edited.edges)
	{
		if (edge.vertex1 < 0 || edge.vertex1 >= vertexCount || edge.vertex2 < 0 || edge.vertex2 >= vertexCount)
		{
			return MakeError("an edited edge has a vertex outside the {} vertices", vertexCount);
		}
		if (edge.district1 < -1 || edge.district1 >= districtCount || edge.district2 < -1 || edge.district2 >= districtCount)
		{
			return MakeError("an edited edge has a district outside the {} districts", districtCount);
		}
		const auto base = edge.sourceIndex >= 0 ? edge.sourceIndex : edge.copyOf;
		if (base < 0)
		{
			if (!edge.perpendicular)
			{
				return MakeError("a new edge has no normal");
			}
			const auto memberIndent = edgeIndent + std::string(document.IndentUnit());
			const std::array<std::pair<std::string_view, std::string>, 5> members {{
			    {"m_vertex1", json::FormatInteger(edge.vertex1)},
			    {"m_vertex2", json::FormatInteger(edge.vertex2)},
			    {"m_district1", json::FormatInteger(edge.district1)},
			    {"m_district2", json::FormatInteger(edge.district2)},
			    {"m_district1EdgePerpendicular", VectorText(document, *edge.perpendicular, memberIndent)},
			}};
			edges.push_back(json::FormatObject(document, members, edgeIndent));
			continue;
		}
		const auto original = Record(originalEdges, base, "edge");
		if (!original)
		{
			return original.GetError();
		}
		Patch item(document, **original);
		RecordEdit edit(item, **original);
		edit.SetInt("m_vertex1", edge.vertex1);
		edit.SetInt("m_vertex2", edge.vertex2);
		edit.SetInt("m_district1", edge.district1);
		edit.SetInt("m_district2", edge.district2);
		if (edge.perpendicular)
		{
			edit.SetVec2("m_district1EdgePerpendicular", *edge.perpendicular);
		}
		else if ((*original)->Find("m_district1EdgePerpendicular") == nullptr)
		{
			return MakeError("a new edge has no normal");
		}
		edges.push_back(item.Render());
	}

	const auto* polygons = OriginalList(document, "m_districtPolygons");
	const auto districtIndent = NewItemIndent(document, polygons);
	std::vector<std::string> districts;
	int32_t lastSource = -1;
	bool newDistricts = false;
	for (const auto& district : edited.districts)
	{
		std::vector<std::string> list;
		for (const auto index : district.edges)
		{
			if (index < 0 || index >= edgeCount)
			{
				return MakeError("the district '{}' has the edge {}, outside the {} edges", district.name, index, edgeCount);
			}
			list.push_back(json::FormatInteger(index));
		}
		if (district.sourceIndex < 0)
		{
			newDistricts = true;
			const auto memberIndent = districtIndent + std::string(document.IndentUnit());
			const std::array<std::pair<std::string_view, std::string>, 3> members {{
			    {"m_edges", ListText(document, list, memberIndent)},
			    {"m_name", json::FormatString(district.name)},
			    {"m_audioID", json::FormatString(district.audioId)},
			}};
			districts.push_back(json::FormatObject(document, members, districtIndent));
			continue;
		}
		if (newDistricts || district.sourceIndex <= lastSource)
		{
			return MakeError("the districts of the original must come first, in their original order");
		}
		lastSource = district.sourceIndex;
		const auto original = Record(polygons, district.sourceIndex, "district");
		if (!original)
		{
			return original.GetError();
		}
		const auto& record = **original;
		Patch item(document, record);
		RecordEdit edit(item, record);
		edit.SetText("m_name", district.name);
		// Keep the original text of the list when the indices are the same.
		const auto* current = record.Find("m_edges");
		const bool same = current != nullptr && current->IsArray() &&
		                  std::ranges::equal(current->items, district.edges, {},
		                                     [&](const Value& value) { return document.Integer(value).value_or(-1); });
		if (!same)
		{
			if (current != nullptr && current->IsArray())
			{
				item.Replace(*current, json::FormatArray(document, *current, list));
			}
			else
			{
				edit.Set("m_edges", ListText(document, list, edit.FieldIndent("m_edges")));
			}
		}
		districts.push_back(item.Render());
	}

	if (originalVertices != nullptr || !edited.vertices.empty())
	{
		WriteRootList(patch, "m_districtVertices", originalVertices, vertices);
	}
	if (originalEdges != nullptr || !edited.edges.empty())
	{
		WriteRootList(patch, "m_districtEdges", originalEdges, edges);
	}
	if (polygons != nullptr || !edited.districts.empty())
	{
		WriteRootList(patch, "m_districtPolygons", polygons, districts);
	}
	return patch.Render();
}

EditedDistricts UnchangedDistricts(const DistrictMap& map)
{
	EditedDistricts edited;
	for (size_t i = 0; i < map.vertices.size(); ++i)
	{
		edited.vertices.push_back({.position = map.vertices[i], .sourceIndex = static_cast<int32_t>(i)});
	}
	for (size_t i = 0; i < map.edges.size(); ++i)
	{
		const auto& edge = map.edges[i];
		edited.edges.push_back({
		    .vertex1 = edge.vertex1,
		    .vertex2 = edge.vertex2,
		    .district1 = edge.district1,
		    .district2 = edge.district2,
		    .perpendicular = std::nullopt,
		    .sourceIndex = static_cast<int32_t>(i),
		    .copyOf = -1,
		});
	}
	for (size_t i = 0; i < map.districts.size(); ++i)
	{
		edited.districts.push_back({.name = map.districts[i].name,
		                            .edges = map.districts[i].edges,
		                            .sourceIndex = static_cast<int32_t>(i),
		                            .audioId = {}});
	}
	return edited;
}

} // namespace moa::gamestate
