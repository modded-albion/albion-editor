/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <string>
#include <string_view>
#include <vector>

#include <moa/common/Result.h>

/// Read and write the text form of the game's own serializer (`SSerializer`). Some values of a GameState JSON are
/// text in this form, for example `m_questSaveData` and `m_lipSyncSaveData`.
///
/// The form has these markers, each between two colons:
/// - `:<:` and `:>:` start and end an object. An object holds fields: `key:=:value:.:`.
/// - `:[:` and `:]:` start and end a list. A list holds items: `value:.:`.
/// - `:T:Name` before an object gives the type of the object.
/// - Any other text is a scalar value. The game writes each character of a string that is not a letter, a digit, a
///   space or `_` as its UTF-16 code in brackets, for example `[47]` for `/`.
///
/// The reader keeps the span of each value in the text. A writer copies the text and replaces only the spans of the
/// values that change, as the JSON text writer does.
namespace moa::gamestate::savetext
{

enum class Kind : uint8_t
{
	Scalar,
	Object,
	List,
};

struct Field;

/// One value of the text and its span. The span of an object starts at its type marker (if it has one) and ends
/// after `:>:`. The span of a list ends after `:]:`.
struct Value
{
	Kind kind = Kind::Scalar;
	size_t begin = 0;
	size_t end = 0;
	std::string typeName;      ///< The type of an object as the text gives it, or empty.
	std::vector<Field> fields; ///< The fields of an object, in the order of the text. A key can occur more than once.
	std::vector<Value> items;  ///< The items of a list.

	[[nodiscard]] bool IsScalar() const { return kind == Kind::Scalar; }
	[[nodiscard]] bool IsObject() const { return kind == Kind::Object; }
	[[nodiscard]] bool IsList() const { return kind == Kind::List; }

	/// Return the value of the last field with this key, or null. The game reads the fields in order, so the last
	/// field with a key gives the value.
	[[nodiscard]] const Value* Find(std::string_view key) const;
};

struct Field
{
	std::string key;
	Value value;
};

/// A text in the form of the serializer and the values in it. The document refers to the text: the text must stay
/// while the document is used.
class Document
{
public:
	/// Read a text. The text is one value and the end marker `:.:`.
	[[nodiscard]] static Result<Document> Parse(std::string_view text);

	[[nodiscard]] std::string_view Text() const { return _text; }
	[[nodiscard]] const Value& Root() const { return _root; }
	[[nodiscard]] std::string_view Span(const Value& value) const;

	/// The decoded text of a scalar, or an empty text for an object or a list.
	[[nodiscard]] std::string String(const Value& value) const;

private:
	std::string_view _text;
	Value _root;
};

/// Write a string in the form of the serializer: each character that is not a letter, a digit, a space or `_`
/// becomes its UTF-16 code in brackets. The input is UTF-8.
[[nodiscard]] std::string Encode(std::string_view text);

/// Read a string in the form of the serializer. The output is UTF-8. A bracket with no valid code stays as it is.
[[nodiscard]] std::string Decode(std::string_view text);

/// A short text that shows a value: a scalar, `{key: value, ...}` for an object, or `[value, ...]` for a list. A text
/// longer than the limit ends with `...`.
[[nodiscard]] std::string Summary(const Document& document, const Value& value, size_t limit);

/// The changes to a text: values to replace.
class Patch
{
public:
	explicit Patch(const Document& document);

	/// Replace a value with text in the form of the serializer. The replaced spans must not overlap.
	void Replace(const Value& value, std::string text);

	/// Return the text with the changes.
	[[nodiscard]] std::string Render() const;

	[[nodiscard]] const Document& GetDocument() const { return _document; }

private:
	struct Change
	{
		size_t begin;
		size_t end;
		std::string text;
	};

	const Document& _document;
	std::vector<Change> _changes;
};

} // namespace moa::gamestate::savetext
