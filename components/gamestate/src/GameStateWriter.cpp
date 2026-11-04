/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/GameStateWriter.h"

#include <cstdint>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <set>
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

// ---- Records ------------------------------------------------------------------------------------------------

void Apply(Patch& patch, const Value& record, const Building& value)
{
	RecordEdit edit(patch, record);
	edit.SetText("m_name", value.name);
	edit.SetText("m_title", value.title);
	edit.SetText("m_setPiecePrefab", value.setPiecePrefab);
	edit.SetFloat("m_x", value.x);
	edit.SetFloat("m_z", value.z);
	edit.SetFloat("m_direction", value.direction);
	edit.SetInt("m_id", value.id);
}

void Apply(Patch& patch, const Value& record, const Decoration& value)
{
	RecordEdit edit(patch, record);
	edit.SetText("m_name", value.name);
	edit.SetText("m_displayName", value.displayName);
	edit.SetVec3("m_position", value.position);
	edit.SetVec3("m_rotation", value.rotation);
	edit.SetVec3("m_scale", value.scale);
}

void Apply(Patch& patch, const Value& record, const NamedPoint& value)
{
	RecordEdit edit(patch, record);
	edit.SetText("m_name", value.name);
	edit.SetVec2("m_position", value.position);
	edit.SetFloat("m_yRotation", value.yRotation);
	edit.SetText("m_subScene", value.subScene);
}

void Apply(Patch& patch, const Value& record, const TreasurePit& value)
{
	RecordEdit edit(patch, record);
	edit.SetVec3("m_position", value.position);
	edit.SetFloat("m_rotation", value.rotation);
	edit.SetText("m_content", value.content);
	edit.SetText("m_prefab", value.prefab);
}

void Apply(Patch& patch, const Value& record, const TreasureChest& value)
{
	RecordEdit edit(patch, record);
	edit.SetText("m_prefab", value.prefab);
	edit.SetVec3("m_position", value.position);
	edit.SetFloat("m_rotation", value.rotation);
	edit.SetText("m_content", value.content);
	edit.SetFlag("m_isOpen", value.open);
}

void Apply(Patch& patch, const Value& record, const Grotesque& value)
{
	RecordEdit edit(patch, record);
	edit.SetText("m_prefab", value.prefab);
	edit.SetText("m_explodeSaveId", value.saveId);
	edit.SetVec3("m_position", value.position);
	edit.SetFloat("m_rotation", value.rotation);
	edit.SetFlag("m_isDestroyed", value.destroyed);
}

void Apply(Patch& patch, const Value& record, const WildBlock& value)
{
	RecordEdit edit(patch, record);
	edit.SetInt("m_id", value.id);
	edit.SetText("m_blockDesign", value.design);
	edit.SetVec3("m_position", value.position);
	edit.SetVec3("m_rotation", value.rotation);
}

void Apply(Patch& patch, const Value& record, const Farm& value)
{
	RecordEdit edit(patch, record);
	edit.SetVec3("m_position", value.position);
	edit.SetFloat("m_radius", value.radius);
}

// ---- New records --------------------------------------------------------------------------------------------

/// The text of an empty dictionary of the game (`SDictionary`), in the style of the document.
[[nodiscard]] std::string EmptyDictionary(const Document& document, std::string_view indent)
{
	const std::array<std::pair<std::string_view, std::string>, 2> members {{{"m_keys", "[]"}, {"m_values", "[]"}}};
	return json::FormatObject(document, members, indent);
}

/// Clear the fields of a new record that link it to other data. A new record copies another record, and it must not
/// share the state of that record. The other kinds keep the fields of the record that they copy.
template <typename T>
void ClearLinks(Patch& patch, const Value& record, const T& value)
{
	static_cast<void>(patch);
	static_cast<void>(record);
	static_cast<void>(value);
}

void ClearLinks(Patch& patch, const Value& record, const Building& value)
{
	static_cast<void>(value);
	RecordEdit edit(patch, record);
	if (const auto* blocks = record.Find("m_lastWildBlocks"); blocks != nullptr && blocks->IsArray() && !blocks->items.empty())
	{
		edit.Set("m_lastWildBlocks", "[]");
	}
}

void ClearLinks(Patch& patch, const Value& record, const NamedPoint& value)
{
	static_cast<void>(value);
	// The game finds the spawned group and the nest of a point by these ids. A new point has none.
	RecordEdit edit(patch, record);
	edit.SetInt("m_spawnedGroupID", -1);
	edit.SetInt("m_spawnedNestID", -1);
	edit.SetInt("m_daySpawnedGroupDied", -1);
}

void ClearLinks(Patch& patch, const Value& record, const WildBlock& value)
{
	static_cast<void>(value);
	const auto& document = patch.GetDocument();
	RecordEdit edit(patch, record);
	edit.SetVec3("m_velocity", {});
	edit.SetVec3("m_angularVelocity", {});
	edit.SetFlag("m_doNotAllowDelete", false);
	edit.SetFloat("m_plantLevel", 0.0f);
	edit.SetFlag("m_hasEverBeenUnlocked", false);
	// With no component ids, the game gives the components of the block new ids. Copied ids share saved state.
	if (const auto* ids = record.Find("m_componentIds"); ids != nullptr)
	{
		edit.Set("m_componentIds", EmptyDictionary(document, edit.FieldIndent("m_componentIds")));
	}
}

/// Write the text of one point of a path: the original point with the changed numbers, or a new point.
std::string PointText(const Document& document, const Value* original, const Vec3& point, std::string_view indent)
{
	if (original != nullptr && original->IsObject())
	{
		Patch patch(document, *original);
		RecordEdit edit(patch, *original);
		edit.SetFloat("x", point.x);
		edit.SetFloat("y", point.y);
		edit.SetFloat("z", point.z);
		return patch.Render();
	}
	const std::array<std::pair<std::string_view, std::string>, 3> members {{
	    {"x", json::FormatNumber(point.x)},
	    {"y", json::FormatNumber(point.y)},
	    {"z", json::FormatNumber(point.z)},
	}};
	return json::FormatObject(document, members, indent);
}

/// Replace an array of the original text with new items, if the text changes.
void ReplaceArray(Patch& patch, const Value& array, std::span<const std::string> items)
{
	const auto& document = patch.GetDocument();
	auto text = json::FormatArray(document, array, items);
	if (text != document.Span(array))
	{
		patch.Replace(array, std::move(text));
	}
}

void Apply(Patch& patch, const Value& record, const Path& value)
{
	const auto& document = patch.GetDocument();
	RecordEdit edit(patch, record);
	edit.SetInt("m_roadType", value.roadType);
	// Keep the original text of each point that did not change, and add or remove points at the end.
	if (const auto* points = record.Find("m_path"); points != nullptr && points->IsArray())
	{
		const auto indent = json::ItemIndent(document, *points);
		std::vector<std::string> items;
		for (size_t i = 0; i < value.points.size(); ++i)
		{
			const auto* original = i < points->items.size() ? &points->items[i] : nullptr;
			items.push_back(PointText(document, original, value.points[i], indent));
		}
		ReplaceArray(patch, *points, items);
	}
	else
	{
		const auto fieldIndent = edit.FieldIndent("m_path");
		const auto indent = fieldIndent + std::string(document.IndentUnit());
		std::string text = "[";
		for (size_t i = 0; i < value.points.size(); ++i)
		{
			text += i == 0 ? "" : ",";
			text += document.Newline();
			text += indent;
			text += PointText(document, nullptr, value.points[i], indent);
		}
		text += value.points.empty() ? "]" : std::format("{}{}]", document.Newline(), fieldIndent);
		edit.Set("m_path", std::move(text));
	}
	edit.SetFlag("m_isPlayerPath", value.playerPath);
	edit.SetFlag("m_isConstructionValid", value.constructionValid);
	edit.SetInt("m_cachedIndex", value.cachedIndex);
	edit.SetFloat("m_finishedDistance", value.finishedDistance);
	edit.SetFloat("m_cachedLength", value.cachedLength);
	edit.SetFloat("m_cachedLocStep", value.cachedLocStep);
}

/// Return true if a list of the root holds items.
[[nodiscard]] bool HasItems(const Value& root, std::string_view key)
{
	const auto* list = root.Find(key);
	if (list == nullptr)
	{
		return false;
	}
	if (list->IsArray())
	{
		return !list->items.empty();
	}
	// `m_pathUndo` is an object with a list of entries.
	const auto* entries = list->Find("m_entries");
	return entries != nullptr && entries->IsArray() && !entries->items.empty();
}

/// The whole number of a field of a record, or a default value.
[[nodiscard]] int64_t IntField(const Document& document, const Value& record, std::string_view key, int64_t fallback)
{
	const auto* field = record.Find(key);
	return field != nullptr ? document.Integer(*field).value_or(fallback) : fallback;
}

/// Gives each new building its own copy of the design that it points to, with a new reference id. The components of
/// the copy get new ids and new saved states, so that the copy does not share the saved state of its source.
class DesignCopies
{
public:
	explicit DesignCopies(const Document& document)
	    : _document(document)
	{
		const auto& root = document.Root();
		const auto* references = root.Find("references");
		const auto* refIds = references != nullptr ? references->Find("RefIds") : nullptr;
		if (refIds != nullptr && refIds->IsArray())
		{
			_refIds = refIds;
			for (const auto& item : refIds->items)
			{
				_nextRid = std::max(_nextRid, IntField(document, item, "rid", 0) + 1);
			}
		}
		if (const auto* highest = root.Find("m_highestComponentId"); highest != nullptr && highest->IsNumber())
		{
			_highestComponentId = document.Integer(*highest);
		}
		ReadComponentStates(root);
		_nextComponentId = std::max(_highestComponentId.value_or(0), _largestStateKey) + 1;
	}

	/// Point a new building to a new copy of its design.
	Result<void> Copy(Patch& building, const Value& record)
	{
		if (_refIds == nullptr)
		{
			return MakeError("the GameState has no 'references.RefIds' for the designs of new buildings");
		}
		const auto* design = record.Find("m_buildingDesign");
		const auto* ridField = design != nullptr ? design->Find("rid") : nullptr;
		if (ridField == nullptr)
		{
			return {};
		}
		const auto rid = _document.Integer(*ridField);
		const auto source = std::ranges::find_if(
		    _refIds->items, [&](const Value& item) { return rid && IntField(_document, item, "rid", -1) == *rid; });
		if (source == _refIds->items.end())
		{
			return MakeError("the design reference {} is not in 'references.RefIds'", rid.value_or(-1));
		}
		Patch copy(_document, *source);
		RecordEdit(copy, *source).SetInt("rid", _nextRid);
		if (const auto* data = source->Find("data"); data != nullptr && data->IsObject())
		{
			if (const auto* ids = data->Find("m_componentIds"); ids != nullptr)
			{
				CopyComponents(copy, *data, *ids);
			}
		}
		_copies.push_back(copy.Render());
		building.Replace(*ridField, json::FormatInteger(_nextRid));
		++_nextRid;
		return {};
	}

	[[nodiscard]] bool HasCopies() const { return !_copies.empty(); }

	/// The new value of `m_highestComponentId`, or no value if the value does not change.
	[[nodiscard]] std::optional<int64_t> HighestComponentId() const
	{
		if (!HasCopies() || !_highestComponentId)
		{
			return std::nullopt;
		}
		// The game gives a component with no id the next value. The value must be at least the id of each saved state.
		return _nextComponentId - 1;
	}

	/// Add the copies of the designs at the end of `references.RefIds`, and the states of their components at the end
	/// of `m_maComponentData`.
	void Write(Patch& patch) const
	{
		if (_copies.empty())
		{
			return;
		}
		std::vector<std::string> items;
		for (const auto& item : _refIds->items)
		{
			items.emplace_back(_document.Span(item));
		}
		items.insert(items.end(), _copies.begin(), _copies.end());
		ReplaceArray(patch, *_refIds, items);
		if (_newStates.empty())
		{
			return;
		}
		std::vector<std::string> keys;
		std::vector<std::string> values;
		for (const auto& key : _stateKeys->items)
		{
			keys.emplace_back(_document.Span(key));
		}
		for (const auto& value : _stateValues->items)
		{
			values.emplace_back(_document.Span(value));
		}
		for (const auto& [id, text] : _newStates)
		{
			keys.push_back(json::FormatInteger(id));
			values.push_back(text);
		}
		ReplaceArray(patch, *_stateKeys, keys);
		ReplaceArray(patch, *_stateValues, values);
	}

private:
	/// Read the saved state of each component (`m_maComponentData`), by component id.
	void ReadComponentStates(const Value& root)
	{
		const auto* data = root.Find("m_maComponentData");
		const auto* keys = data != nullptr ? data->Find("m_keys") : nullptr;
		const auto* values = data != nullptr ? data->Find("m_values") : nullptr;
		if (keys == nullptr || values == nullptr || !keys->IsArray() || !values->IsArray())
		{
			return;
		}
		for (size_t i = 0; i < keys->items.size(); ++i)
		{
			const auto key = _document.Integer(keys->items[i]);
			if (!key)
			{
				continue;
			}
			_largestStateKey = std::max(_largestStateKey, *key);
			if (i < values->items.size() && values->items[i].IsObject())
			{
				_states.emplace(*key, &values->items[i]);
			}
		}
		// The writer adds states only when the two lists have the same length. Then each key keeps its value.
		if (keys->items.size() == values->items.size())
		{
			_stateKeys = keys;
			_stateValues = values;
		}
	}

	/// Find the id values of a design and their saved states. Return no value if an id has no saved state.
	/// An id of 0 is a component that the game does not save: it has no saved state, and the copy keeps 0.
	[[nodiscard]] std::optional<std::vector<std::pair<const Value*, const Value*>>> FindStates(const Value& ids) const
	{
		const auto* lists = ids.Find("m_values");
		if (lists == nullptr || !lists->IsArray())
		{
			return std::nullopt;
		}
		std::vector<std::pair<const Value*, const Value*>> components;
		for (const auto& list : lists->items)
		{
			const auto* array = list.Find("m_array");
			if (array == nullptr || !array->IsArray())
			{
				return std::nullopt;
			}
			for (const auto& id : array->items)
			{
				const auto value = _document.Integer(id);
				if (!value)
				{
					return std::nullopt;
				}
				if (*value <= 0)
				{
					continue;
				}
				const auto state = _states.find(*value);
				if (state == _states.end())
				{
					return std::nullopt;
				}
				components.emplace_back(&id, state->second);
			}
		}
		return components;
	}

	/// Give each component of a copied design a new id and a new saved state.
	///
	/// The game loads the components of a building with no change only when each component id has a saved state. If
	/// the writer cannot make a state for each id, the copy gets no component ids. Then the game makes new ids.
	void CopyComponents(Patch& copy, const Value& data, const Value& ids)
	{
		const auto components = _highestComponentId && _stateKeys != nullptr ? FindStates(ids) : std::nullopt;
		if (!components)
		{
			RecordEdit edit(copy, data);
			edit.Set("m_componentIds", EmptyDictionary(_document, edit.FieldIndent("m_componentIds")));
			return;
		}
		for (const auto& [id, state] : *components)
		{
			const auto newId = _nextComponentId++;
			copy.Replace(*id, json::FormatInteger(newId));
			_newStates.emplace_back(newId, FreshState(*state, newId));
		}
	}

	/// Make the saved state of a new component with the type and block of a saved state of the source. The new state
	/// has no saved text, so the game keeps the values of a new component. The state does not copy stock or progress.
	[[nodiscard]] std::string FreshState(const Value& source, int64_t id) const
	{
		Patch state(_document, source);
		RecordEdit edit(state, source);
		edit.SetInt("m_uid", id);
		edit.SetText("m_saveString", "");
		edit.SetFlag("m_loadSeedData", false);
		return state.Render();
	}

	const Document& _document;
	const Value* _refIds = nullptr;
	int64_t _nextRid = 0;
	std::vector<std::string> _copies;
	std::optional<int64_t> _highestComponentId;
	int64_t _largestStateKey = 0;
	int64_t _nextComponentId = 1;
	std::map<int64_t, const Value*> _states;
	const Value* _stateKeys = nullptr;
	const Value* _stateValues = nullptr;
	std::vector<std::pair<int64_t, std::string>> _newStates;
};

/// Write one list. Return an error if a record index is not in the original list.
template <typename T>
Result<void> WriteList(Patch& patch, const char* key, const std::vector<EditedRecord<T>>& records, bool copiesAllowed,
                       DesignCopies* designs = nullptr)
{
	const auto& document = patch.GetDocument();
	const auto* list = document.Root().Find(key);
	if (list == nullptr || !list->IsArray())
	{
		if (records.empty())
		{
			return {};
		}
		return MakeError("the original GameState has no list '{}'", key);
	}
	const auto size = static_cast<int32_t>(list->items.size());
	std::vector<std::string> items;
	items.reserve(records.size());
	for (const auto& record : records)
	{
		const Value* source = nullptr;
		if (record.sourceIndex >= 0)
		{
			if (record.sourceIndex >= size)
			{
				return MakeError("'{}' has no record {}", key, record.sourceIndex);
			}
			source = &list->items[static_cast<size_t>(record.sourceIndex)];
		}
		else
		{
			if (!copiesAllowed)
			{
				return MakeError("new records in '{}' are not supported", key);
			}
			if (record.copyOf < 0 || record.copyOf >= size)
			{
				return MakeError("a new record in '{}' needs a record of the original list to copy", key);
			}
			source = &list->items[static_cast<size_t>(record.copyOf)];
		}
		if (!source->IsObject())
		{
			return MakeError("a record of '{}' is not an object", key);
		}
		Patch item(document, *source);
		Apply(item, *source, record.value);
		if (record.sourceIndex < 0)
		{
			ClearLinks(item, *source, record.value);
		}
		if (record.sourceIndex < 0 && designs != nullptr)
		{
			if (auto copied = designs->Copy(item, *source); !copied)
			{
				return copied.GetError();
			}
		}
		items.push_back(item.Render());
	}
	ReplaceArray(patch, *list, items);
	return {};
}

/// Remove the build helpers that name a building or a wild block that is not in the map any more.
void RemoveOrphanHelpers(Patch& patch, const std::set<int64_t>& removedBuildings, const std::set<int64_t>& removedBlocks)
{
	const auto& document = patch.GetDocument();
	const auto* helpers = document.Root().Find("m_buildHelpers");
	if (helpers == nullptr || !helpers->IsArray() || (removedBuildings.empty() && removedBlocks.empty()))
	{
		return;
	}
	std::vector<std::string> kept;
	for (const auto& helper : helpers->items)
	{
		const auto building = IntField(document, helper, "m_buildingID", -1);
		const auto block = IntField(document, helper, "m_wildBlockID", -1);
		if (!removedBuildings.contains(building) && !removedBlocks.contains(block))
		{
			kept.emplace_back(document.Span(helper));
		}
	}
	ReplaceArray(patch, *helpers, kept);
}

/// Return the ids of the records of a list that the edit deletes.
std::set<int64_t> RemovedIds(const Document& document, const char* key, const std::vector<int32_t>& keptIndices)
{
	std::set<int64_t> removed;
	const auto* list = document.Root().Find(key);
	if (list == nullptr || !list->IsArray())
	{
		return removed;
	}
	for (const auto& item : list->items)
	{
		removed.insert(IntField(document, item, "m_id", -1));
	}
	for (const auto index : keptIndices)
	{
		if (index >= 0 && index < static_cast<int32_t>(list->items.size()))
		{
			removed.erase(IntField(document, list->items[static_cast<size_t>(index)], "m_id", -1));
		}
	}
	return removed;
}

[[nodiscard]] std::string KeyText(const std::string& key)
{
	return std::format("name '{}'", key);
}

[[nodiscard]] std::string KeyText(int64_t key)
{
	return std::format("id {}", key);
}

/// Return an error if a new record has the key of another record: the game would load the two as one object.
template <typename T, typename Key>
Result<void> CheckNewKey(const std::vector<EditedRecord<T>>& records, auto&& keyOf, std::string_view what)
{
	std::set<Key> keys;
	for (const auto& record : records)
	{
		if (record.sourceIndex >= 0)
		{
			keys.insert(keyOf(record.value));
		}
	}
	for (const auto& record : records)
	{
		if (record.sourceIndex < 0 && !keys.insert(keyOf(record.value)).second)
		{
			return MakeError("a new {} has the {} of another one", what, KeyText(keyOf(record.value)));
		}
	}
	return {};
}

Result<void> CheckNewKeys(const EditedGameState& edited)
{
	for (auto result : {
	         CheckNewKey<NamedPoint, std::string>(
	             edited.namedPoints, [](const NamedPoint& p) { return p.name; }, "named point"),
	         CheckNewKey<Grotesque, std::string>(
	             edited.grotesques, [](const Grotesque& g) { return g.saveId; }, "grotesque"),
	         CheckNewKey<WildBlock, int64_t>(
	             edited.wildBlocks, [](const WildBlock& b) { return int64_t {b.id}; }, "wild block"),
	         CheckNewKey<Building, int64_t>(
	             edited.buildings, [](const Building& b) { return int64_t {b.id}; }, "building"),
	     })
	{
		if (!result)
		{
			return result;
		}
	}
	return {};
}

template <typename T>
std::vector<int32_t> SourceIndices(const std::vector<EditedRecord<T>>& records)
{
	std::vector<int32_t> indices;
	for (const auto& record : records)
	{
		indices.push_back(record.sourceIndex);
	}
	return indices;
}

template <typename T>
std::vector<EditedRecord<T>> UnchangedList(const std::vector<T>& items)
{
	std::vector<EditedRecord<T>> records;
	records.reserve(items.size());
	for (size_t i = 0; i < items.size(); ++i)
	{
		records.push_back({.value = items[i], .sourceIndex = static_cast<int32_t>(i), .copyOf = -1});
	}
	return records;
}
} // namespace

Result<std::string> WriteGameState(std::string_view originalJson, const EditedGameState& edited)
{
	const auto parsed = Document::Parse(originalJson);
	if (!parsed || !parsed->Root().IsObject())
	{
		return MakeError("the original GameState is not a JSON object");
	}
	const auto& document = *parsed;
	const auto& root = document.Root();
	// The writer copies the original text, and replaces only the values that change.
	Patch patch(document);

	// Find the deleted ids in the original lists.
	const auto removedBuildings = RemovedIds(document, "m_buildings", SourceIndices(edited.buildings));
	const auto removedBlocks = RemovedIds(document, "m_wildBlocks", SourceIndices(edited.wildBlocks));

	if (auto unique = CheckNewKeys(edited); !unique)
	{
		return unique.GetError();
	}

	DesignCopies designs(document);
	for (auto result : {
	         WriteList(patch, "m_buildings", edited.buildings, true, &designs),
	         WriteList(patch, "m_decorations", edited.decorations, true),
	         WriteList(patch, "m_namedPoints", edited.namedPoints, true),
	         WriteList(patch, "m_treasurePits", edited.treasurePits, true),
	         WriteList(patch, "m_treasureChests", edited.treasureChests, true),
	         WriteList(patch, "m_grotesques", edited.grotesques, true),
	         WriteList(patch, "m_wildBlocks", edited.wildBlocks, true),
	         WriteList(patch, "m_farms", edited.farms, true),
	     })
	{
		if (!result)
		{
			return result.GetError();
		}
	}
	if (edited.paths)
	{
		const auto* paths = root.Find("m_paths");
		const auto original = paths != nullptr && paths->IsArray() ? paths->items.size() : 0;
		if (edited.paths->size() < original && (HasItems(root, "m_pathBreaks") || HasItems(root, "m_pathUndo")))
		{
			return MakeError("a path cannot be deleted while m_pathBreaks or m_pathUndo refers to paths by index");
		}
		// A new path before an original path changes the index of the original path.
		const auto firstNew = std::ranges::find_if(*edited.paths, [](const auto& path) { return path.sourceIndex < 0; });
		if (std::any_of(firstNew, edited.paths->end(), [](const auto& path) { return path.sourceIndex >= 0; }))
		{
			return MakeError("a new path must come after the paths of the original");
		}
		if (auto written = WriteList(patch, "m_paths", *edited.paths, true); !written)
		{
			return written.GetError();
		}
	}
	if (edited.questSaveData)
	{
		if (root.Find("m_questSaveData") == nullptr)
		{
			return MakeError("the original GameState has no m_questSaveData");
		}
		RecordEdit(patch, root).SetText("m_questSaveData", *edited.questSaveData);
	}
	if (edited.powerMana)
	{
		if (const auto* mana = root.Find("m_powerMana"); mana == nullptr || !mana->IsNumber())
		{
			return MakeError("the original GameState has no m_powerMana number");
		}
		RecordEdit(patch, root).SetFloat("m_powerMana", *edited.powerMana);
	}
	designs.Write(patch);
	if (const auto highest = designs.HighestComponentId(); highest)
	{
		RecordEdit(patch, root).SetInt("m_highestComponentId", *highest);
	}
	RemoveOrphanHelpers(patch, removedBuildings, removedBlocks);
	// The game gives the next wild block this id. It must be more than the id of each wild block.
	if (const auto* next = root.Find("m_nextWildBlockId"); next != nullptr && next->IsNumber())
	{
		int64_t highest = document.Integer(*next).value_or(0) - 1;
		for (const auto& block : edited.wildBlocks)
		{
			highest = std::max<int64_t>(highest, block.value.id);
		}
		RecordEdit(patch, root).SetInt("m_nextWildBlockId", highest + 1);
	}
	return patch.Render();
}

EditedGameState Unchanged(const GameState& state)
{
	return {
	    .buildings = UnchangedList(state.buildings),
	    .decorations = UnchangedList(state.decorations),
	    .namedPoints = UnchangedList(state.namedPoints),
	    .treasurePits = UnchangedList(state.treasurePits),
	    .treasureChests = UnchangedList(state.treasureChests),
	    .grotesques = UnchangedList(state.grotesques),
	    .wildBlocks = UnchangedList(state.wildBlocks),
	    .farms = UnchangedList(state.farms),
	    .paths = UnchangedList(state.paths),
	    .questSaveData = state.questSaveData.empty() ? std::nullopt : std::optional(state.questSaveData),
	    .powerMana = state.powerMana,
	};
}

} // namespace moa::gamestate
