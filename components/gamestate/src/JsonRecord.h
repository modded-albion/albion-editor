/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "moa/gamestate/GameState.h"
#include "moa/gamestate/JsonText.h"

namespace moa::gamestate::json
{

/// Write the fields of one record of a JSON text. A field changes only when its value is different from the original
/// value, so that each field that the editor does not change keeps its original text.
class RecordEdit
{
public:
	RecordEdit(Patch& patch, const Value& record)
	    : _patch(patch)
	    , _document(patch.GetDocument())
	    , _record(record)
	{
	}

	void SetText(std::string_view key, std::string_view value)
	{
		const auto* field = _record.Find(key);
		if (field == nullptr || _document.String(*field) != value)
		{
			Set(key, FormatString(value));
		}
	}

	/// Compare as a float: the text keeps the float as a double.
	void SetFloat(std::string_view key, float value)
	{
		const auto* field = _record.Find(key);
		const auto original = field != nullptr ? _document.Number(*field) : std::nullopt;
		if (!original || static_cast<float>(*original) != value)
		{
			Set(key, FormatNumber(value));
		}
	}

	void SetInt(std::string_view key, int64_t value)
	{
		const auto* field = _record.Find(key);
		if (field == nullptr || _document.Integer(*field) != value)
		{
			Set(key, FormatInteger(value));
		}
	}

	/// Write a flag in the form of the original value: the game keeps some flags as numbers.
	void SetFlag(std::string_view key, bool value)
	{
		const auto* field = _record.Find(key);
		if (field != nullptr && field->IsNumber())
		{
			const auto original = _document.Number(*field);
			if (!original || (*original != 0.0) != value)
			{
				_patch.Replace(*field, value ? "1" : "0");
			}
			return;
		}
		if (field == nullptr || _document.Bool(*field) != value)
		{
			Set(key, value ? "true" : "false");
		}
	}

	void SetVec2(std::string_view key, const Vec2& value)
	{
		SetVector(key, std::array {std::pair {"x", value.x}, std::pair {"y", value.y}});
	}

	void SetVec3(std::string_view key, const Vec3& value)
	{
		SetVector(key, std::array {std::pair {"x", value.x}, std::pair {"y", value.y}, std::pair {"z", value.z}});
	}

	/// Write a field with new JSON text: replace the value, or add the field at the end of the record.
	void Set(std::string_view key, std::string text)
	{
		if (const auto* field = _record.Find(key); field != nullptr)
		{
			_patch.Replace(*field, std::move(text));
		}
		else
		{
			_patch.AddMember(_record, key, std::move(text));
		}
	}

	/// The indent of a new value of a field: the indent of the line of the field.
	[[nodiscard]] std::string FieldIndent(std::string_view key) const
	{
		if (const auto* field = _record.Find(key); field != nullptr)
		{
			return std::string(_document.LineIndent(field->begin));
		}
		if (!_record.members.empty())
		{
			return std::string(_document.LineIndent(_record.members.back().value.begin));
		}
		return std::string(_document.LineIndent(_record.begin)) + std::string(_document.IndentUnit());
	}

private:
	template <size_t N>
	void SetVector(std::string_view key, const std::array<std::pair<const char*, float>, N>& components)
	{
		if (const auto* field = _record.Find(key); field != nullptr && field->IsObject())
		{
			RecordEdit vector(_patch, *field);
			for (const auto& [name, component] : components)
			{
				vector.SetFloat(name, component);
			}
			return;
		}
		std::array<std::pair<std::string_view, std::string>, N> members;
		for (size_t i = 0; i < N; ++i)
		{
			members[i] = {components[i].first, FormatNumber(components[i].second)};
		}
		Set(key, FormatObject(_document, members, FieldIndent(key)));
	}

	Patch& _patch;
	const Document& _document;
	const Value& _record;
};

} // namespace moa::gamestate::json
