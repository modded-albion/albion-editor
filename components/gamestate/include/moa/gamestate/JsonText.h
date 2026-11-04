/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <moa/common/Result.h>

/// Read a JSON text and write a changed copy of it that keeps the bytes of each value that does not change.
///
/// The reader keeps, for each value, its span in the original text. A writer copies the original text and replaces
/// only the spans of the values that change. Thus the numbers, the strings, the spaces and the line ends that the
/// editor does not change stay as the game wrote them.
namespace moa::gamestate::json
{

enum class Kind : uint8_t
{
	Null,
	False,
	True,
	Number,
	String,
	Array,
	Object,
};

struct Member;

/// One value of the text and its span. The span of an object or an array includes its brackets.
struct Value
{
	Kind kind = Kind::Null;
	size_t begin = 0;
	size_t end = 0;
	std::vector<Member> members; ///< The members of an object, in the order of the text.
	std::vector<Value> items;    ///< The items of an array.

	[[nodiscard]] bool IsObject() const { return kind == Kind::Object; }
	[[nodiscard]] bool IsArray() const { return kind == Kind::Array; }
	[[nodiscard]] bool IsNumber() const { return kind == Kind::Number; }
	[[nodiscard]] bool IsString() const { return kind == Kind::String; }
	[[nodiscard]] bool IsBool() const { return kind == Kind::False || kind == Kind::True; }

	/// Return the value of the first member with this key, or null if the value is not an object or has no member.
	[[nodiscard]] const Value* Find(std::string_view key) const;
};

struct Member
{
	std::string key; ///< The key with its escapes decoded.
	Value value;
};

/// A JSON text and the values in it. The document refers to the text: the text must stay while the document is used.
class Document
{
public:
	[[nodiscard]] static Result<Document> Parse(std::string_view text);

	[[nodiscard]] std::string_view Text() const { return _text; }
	[[nodiscard]] const Value& Root() const { return _root; }
	[[nodiscard]] std::string_view Span(const Value& value) const;

	/// The value of a number, a whole number, a string or a flag. Empty if the value is of a different kind.
	[[nodiscard]] std::optional<double> Number(const Value& value) const;
	[[nodiscard]] std::optional<int64_t> Integer(const Value& value) const;
	[[nodiscard]] std::optional<std::string> String(const Value& value) const;
	[[nodiscard]] std::optional<bool> Bool(const Value& value) const;

	/// The line end of the text: CR LF if the text has one, or else LF.
	[[nodiscard]] std::string_view Newline() const { return _newline; }
	/// The spaces of one level of indent, from the first indented line. Four spaces if the text has no indent.
	[[nodiscard]] std::string_view IndentUnit() const { return _indentUnit; }
	/// The spaces at the start of the line that holds a position of the text.
	[[nodiscard]] std::string_view LineIndent(size_t position) const;

private:
	std::string_view _text;
	Value _root;
	std::string_view _newline = "\n";
	std::string _indentUnit = "    ";
};

/// Write a number in the style of the game: the shortest text that reads back to the same double, a decimal point in
/// each whole number (`507.0`), and an exponent only below 1e-6 or from 1e21 (`9.25e-7`).
[[nodiscard]] std::string FormatNumber(double value);
[[nodiscard]] std::string FormatInteger(int64_t value);
/// Write a string with quotes. The writer escapes quotes, backslashes and control characters, and keeps all other
/// characters (UTF-8) as they are.
[[nodiscard]] std::string FormatString(std::string_view value);
/// Write a new object in the style of a document. The values are JSON text. `indent` is the indent of the line that
/// holds the opening bracket.
[[nodiscard]] std::string FormatObject(const Document& style, std::span<const std::pair<std::string_view, std::string>> members,
                                       std::string_view indent);

/// The indent of the items of an array: the indent of its first item, or one level more than the line of the array.
[[nodiscard]] std::string ItemIndent(const Document& document, const Value& array);

/// Write an array with new items in the style of an original array. The items are JSON text. The text before the
/// first item, between items and after the last item comes from the original array, so that an array with its
/// original items gives the original text.
[[nodiscard]] std::string FormatArray(const Document& document, const Value& array, std::span<const std::string> items);

/// The changes to one span of a text: values to replace, and text to insert.
class Patch
{
public:
	/// A patch of the full text.
	explicit Patch(const Document& document);
	/// A patch of the span of one value.
	Patch(const Document& document, const Value& value);

	/// Replace a value in the span with JSON text. The replaced spans must not overlap.
	void Replace(const Value& value, std::string text);
	/// Add a member at the end of an object, on a new line with the indent of the last member.
	void AddMember(const Value& object, std::string_view key, std::string valueText);

	/// Return the text of the span with the changes.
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
	size_t _begin;
	size_t _end;
	std::vector<Change> _changes;
};

} // namespace moa::gamestate::json
