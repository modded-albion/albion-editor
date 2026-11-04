/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/managed/MonoBehaviourReader.h"

#include <cctype>
#include <cstdint>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <moa/common/BinaryReader.h>

namespace moa::managed
{

namespace
{
// Unity stops at this depth for fields of a reference type (a class) in a class.
constexpr int k_MaxClassDepth = 10;
constexpr int32_t k_MaxElements = 50'000'000;

enum class Primitive : uint8_t
{
	Bool,
	Int8,
	UInt8,
	Char,
	Int16,
	UInt16,
	Int32,
	UInt32,
	Int64,
	UInt64,
	Float,
	Double,
};

[[nodiscard]] std::optional<Primitive> FindPrimitive(std::string_view name)
{
	static const std::map<std::string_view, Primitive> k_Primitives {
	    {"System.Boolean", Primitive::Bool},  {"System.SByte", Primitive::Int8},    {"System.Byte", Primitive::UInt8},
	    {"System.Char", Primitive::Char},     {"System.Int16", Primitive::Int16},   {"System.UInt16", Primitive::UInt16},
	    {"System.Int32", Primitive::Int32},   {"System.UInt32", Primitive::UInt32}, {"System.Int64", Primitive::Int64},
	    {"System.UInt64", Primitive::UInt64}, {"System.Single", Primitive::Float},  {"System.Double", Primitive::Double},
	};
	const auto it = k_Primitives.find(name);
	return it == k_Primitives.end() ? std::nullopt : std::optional(it->second);
}

[[nodiscard]] size_t PrimitiveSize(Primitive primitive)
{
	switch (primitive)
	{
	case Primitive::Bool:
	case Primitive::Int8:
	case Primitive::UInt8:
		return 1;
	case Primitive::Char:
	case Primitive::Int16:
	case Primitive::UInt16:
		return 2;
	case Primitive::Int32:
	case Primitive::UInt32:
	case Primitive::Float:
		return 4;
	case Primitive::Int64:
	case Primitive::UInt64:
	case Primitive::Double:
		return 8;
	}
	return 4;
}

/// A type name split into its base name, generic arguments and array mark. "A.B<X,Y<Z>>[]" gives "A.B", {"X", "Y<Z>"}
/// and array = true.
struct TypeName
{
	std::string base;
	std::vector<std::string> arguments;
	bool array = false;
	bool multiArray = false;
};

[[nodiscard]] TypeName ParseTypeName(std::string_view text)
{
	TypeName name;
	if (text.ends_with("]"))
	{
		const auto open = text.rfind('[');
		const auto inside = text.substr(open + 1, text.size() - open - 2);
		name.array = true;
		name.multiArray = inside.find(',') != std::string_view::npos;
		name.base = std::string(text.substr(0, open));
		return name;
	}
	const auto open = text.find('<');
	if (open == std::string_view::npos || !text.ends_with(">"))
	{
		name.base = std::string(text);
		return name;
	}
	name.base = std::string(text.substr(0, open));
	int depth = 0;
	size_t start = open + 1;
	for (size_t i = open + 1; i + 1 < text.size(); ++i)
	{
		if (text[i] == '<')
		{
			++depth;
		}
		else if (text[i] == '>')
		{
			--depth;
		}
		else if (text[i] == ',' && depth == 0)
		{
			name.arguments.emplace_back(text.substr(start, i - start));
			start = i + 1;
		}
	}
	name.arguments.emplace_back(text.substr(start, text.size() - 1 - start));
	for (auto& argument : name.arguments)
	{
		argument.erase(0, argument.find_first_not_of(' '));
	}
	return name;
}

/// Replace whole-word generic parameter names in a type name, for example "List<TKey>" with TKey -> System.String.
[[nodiscard]] std::string Substitute(const std::string& type, const std::map<std::string, std::string>& parameters)
{
	if (parameters.empty())
	{
		return type;
	}
	std::string out;
	size_t i = 0;
	while (i < type.size())
	{
		const auto isWord = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '`'; };
		if (isWord(type[i]) && (i == 0 || !isWord(type[i - 1])) && (i == 0 || type[i - 1] != '.'))
		{
			auto end = i;
			while (end < type.size() && (isWord(type[end]) || type[end] == '.'))
			{
				++end;
			}
			const auto word = type.substr(i, end - i);
			const auto it = parameters.find(word);
			out += it == parameters.end() ? word : it->second;
			i = end;
		}
		else
		{
			out += type[i++];
		}
	}
	return out;
}

constexpr std::array k_StopTypes {
    std::string_view("UnityEngine.MonoBehaviour"),
    std::string_view("UnityEngine.Behaviour"),
    std::string_view("UnityEngine.Component"),
    std::string_view("UnityEngine.Object"),
    std::string_view("UnityEngine.ScriptableObject"),
    std::string_view("System.Object"),
    std::string_view("System.ValueType"),
};

class Reader
{
public:
	Reader(std::span<const std::byte> data, size_t start, const TypeDatabase& types, const FieldTrace& trace)
	    : _reader(data)
	    , _types(types)
	    , _trace(trace)
	{
		_reader.Seek(start);
	}

	[[nodiscard]] bool Failed() const { return !_error.empty() || _reader.Failed(); }
	[[nodiscard]] std::string Error() const
	{
		return !_error.empty() ? _error : std::format("the data ends before {} is read", _path);
	}
	[[nodiscard]] BinaryReader& Bytes() { return _reader; }

	void Fail(std::string message)
	{
		if (_error.empty())
		{
			_error = std::format("{}: {}", _path, message);
		}
	}

	/// Read the fields of a class and of its base classes, base classes first.
	nlohmann::json ReadObjectFields(const TypeInfo& type, const std::map<std::string, std::string>& parameters, int depth)
	{
		std::vector<const TypeInfo*> chain;
		for (const auto* current = &type; current != nullptr;)
		{
			if (std::ranges::find(k_StopTypes, current->fullName) != k_StopTypes.end())
			{
				break;
			}
			chain.push_back(current);
			current = current->parent.empty() ? nullptr : _types.Find(ParseTypeName(current->parent).base);
		}
		auto out = nlohmann::json::object();
		for (auto it = chain.rbegin(); it != chain.rend() && !Failed(); ++it)
		{
			const auto& typeParameters = *it == &type ? parameters : std::map<std::string, std::string> {};
			for (const auto& field : (*it)->fields)
			{
				if (field.isStatic || !field.serialized)
				{
					continue;
				}
				const auto saved = _path;
				_path += "." + field.name;
				if (_trace)
				{
					_trace(_path, field.type, _reader.Position());
				}
				if (field.serializeReference)
				{
					out[field.name] = {{"rid", _reader.Read<int64_t>()}};
					_hasReferences = true;
				}
				else if (auto value = ReadValue(Substitute(field.type, typeParameters), depth, true); value)
				{
					out[field.name] = std::move(*value);
				}
				_path = saved;
				if (Failed())
				{
					break;
				}
			}
		}
		return out;
	}

	/// Read one value of a type. Return an empty value when Unity does not serialize the type (then no bytes are read).
	std::optional<nlohmann::json> ReadValue(const std::string& typeText, int depth, bool fieldLevel)
	{
		const auto name = ParseTypeName(typeText);
		if (name.array || name.base == "System.Collections.Generic.List")
		{
			if (name.multiArray)
			{
				return std::nullopt;
			}
			const auto element = name.array ? name.base : (name.arguments.empty() ? std::string() : name.arguments[0]);
			const auto elementName = ParseTypeName(element);
			if (elementName.array || elementName.base == "System.Collections.Generic.List" || !IsSerialized(element))
			{
				return std::nullopt;
			}
			return ReadArray(element, depth);
		}
		if (const auto primitive = FindPrimitive(name.base); primitive)
		{
			return ReadPrimitive(*primitive, fieldLevel);
		}
		if (name.base == "System.String")
		{
			auto text = _reader.ReadSizedString();
			_reader.Align(4);
			return text;
		}
		if (auto builtin = ReadBuiltin(name.base); builtin)
		{
			return builtin;
		}
		const auto* type = FindType(name);
		if (type == nullptr || !IsSerializedType(*type, name))
		{
			return std::nullopt;
		}
		if (type->isEnum)
		{
			const auto underlying = std::ranges::find(type->fields, "value__", &FieldInfo::name);
			const auto primitive = underlying != type->fields.end() ? FindPrimitive(underlying->type) : std::nullopt;
			return ReadPrimitive(primitive.value_or(Primitive::Int32), fieldLevel);
		}
		if (_types.DerivesFrom(type->fullName, "UnityEngine.Object"))
		{
			return ReadPPtr();
		}
		if (!type->valueType)
		{
			if (depth >= k_MaxClassDepth)
			{
				return std::nullopt;
			}
			++depth;
		}
		return ReadObjectFields(*type, GenericParameters(*type, name), depth);
	}

	/// After the fields: the registry of [SerializeReference] objects, if a field used one.
	nlohmann::json ReadReferences()
	{
		auto out = nlohmann::json::object();
		const auto saved = _path;
		_path = "references";
		out["version"] = _reader.Read<int32_t>();
		const auto count = _reader.Read<int32_t>();
		if (count < 0 || count > k_MaxElements)
		{
			Fail(std::format("the reference count {} is not valid", count));
			return out;
		}
		auto items = nlohmann::json::array();
		for (int32_t i = 0; i < count && !Failed(); ++i)
		{
			nlohmann::json item;
			item["rid"] = _reader.Read<int64_t>();
			const auto className = ReadAlignedString();
			const auto space = ReadAlignedString();
			const auto assembly = ReadAlignedString();
			item["type"] = space.empty() ? className : space + "." + className;
			if (!className.empty())
			{
				const auto* type = _types.Find(space.empty() ? className : space + "." + className);
				if (type == nullptr)
				{
					Fail(std::format("the reference type {}.{} is not in the type list", space, className));
					break;
				}
				item["data"] = ReadObjectFields(*type, {}, 0);
			}
			items.push_back(std::move(item));
		}
		out["RefIds"] = std::move(items);
		_path = saved;
		return out;
	}

	[[nodiscard]] bool HasReferences() const { return _hasReferences; }

	/// Return true if Unity writes the registry of [SerializeReference] objects for this class: the class, a base
	/// class or a serialized field type (at any depth) has a [SerializeReference] field. Unity writes the registry also
	/// when no field holds a reference.
	[[nodiscard]] bool UsesReferences(const TypeInfo& type)
	{
		std::vector<std::string> visited;
		return UsesReferences(type, visited);
	}

private:
	bool UsesReferences(const TypeInfo& type, std::vector<std::string>& visited)
	{
		if (std::ranges::find(visited, type.fullName) != visited.end())
		{
			return false;
		}
		visited.push_back(type.fullName);
		for (const auto* current = &type; current != nullptr;)
		{
			if (std::ranges::find(k_StopTypes, current->fullName) != k_StopTypes.end())
			{
				break;
			}
			for (const auto& field : current->fields)
			{
				if (field.isStatic || !field.serialized)
				{
					continue;
				}
				if (field.serializeReference)
				{
					return true;
				}
				if (!IsSerialized(field.type))
				{
					continue;
				}
				auto name = ParseTypeName(field.type);
				if (name.array || name.base == "System.Collections.Generic.List")
				{
					name = ParseTypeName(name.array ? name.base : (name.arguments.empty() ? std::string() : name.arguments[0]));
				}
				const auto* fieldType = FindType(name);
				if (fieldType != nullptr && !fieldType->isEnum &&
				    !_types.DerivesFrom(fieldType->fullName, "UnityEngine.Object") && UsesReferences(*fieldType, visited))
				{
					return true;
				}
			}
			current = current->parent.empty() ? nullptr : _types.Find(ParseTypeName(current->parent).base);
		}
		return false;
	}

	std::string ReadAlignedString()
	{
		auto text = _reader.ReadSizedString();
		_reader.Align(4);
		return text;
	}

	nlohmann::json ReadPrimitive(Primitive primitive, bool fieldLevel)
	{
		nlohmann::json value;
		switch (primitive)
		{
		case Primitive::Bool:
			value = _reader.Read<uint8_t>() != 0;
			break;
		case Primitive::Int8:
			value = _reader.Read<int8_t>();
			break;
		case Primitive::UInt8:
			value = _reader.Read<uint8_t>();
			break;
		case Primitive::Char:
		case Primitive::UInt16:
			value = _reader.Read<uint16_t>();
			break;
		case Primitive::Int16:
			value = _reader.Read<int16_t>();
			break;
		case Primitive::Int32:
			value = _reader.Read<int32_t>();
			break;
		case Primitive::UInt32:
			value = _reader.Read<uint32_t>();
			break;
		case Primitive::Int64:
			value = _reader.Read<int64_t>();
			break;
		case Primitive::UInt64:
			value = _reader.Read<uint64_t>();
			break;
		case Primitive::Float:
			value = _reader.Read<float>();
			break;
		case Primitive::Double:
			value = _reader.Read<double>();
			break;
		}
		// A field smaller than 4 bytes is followed by padding to 4 bytes. Elements of an array are not.
		if (fieldLevel && PrimitiveSize(primitive) < 4)
		{
			_reader.Align(4);
		}
		return value;
	}

	nlohmann::json ReadPPtr()
	{
		const auto fileId = _reader.Read<int32_t>();
		const auto pathId = _reader.Read<int64_t>();
		return {{"fileId", fileId}, {"pathId", pathId}};
	}

	nlohmann::json ReadArray(const std::string& element, int depth)
	{
		const auto count = _reader.Read<int32_t>();
		auto items = nlohmann::json::array();
		if (count < 0 || count > k_MaxElements || static_cast<size_t>(count) > _reader.Remaining())
		{
			if (count != 0)
			{
				Fail(std::format("the element count {} is not valid", count));
			}
			return items;
		}
		const auto saved = _path;
		for (int32_t i = 0; i < count && !Failed(); ++i)
		{
			_path = std::format("{}[{}]", saved, i);
			auto value = ReadValue(element, depth, false);
			items.push_back(value ? std::move(*value) : nlohmann::json());
		}
		_path = saved;
		_reader.Align(4);
		return items;
	}

	nlohmann::json ReadFloats(std::initializer_list<const char*> names)
	{
		auto out = nlohmann::json::object();
		for (const auto* name : names)
		{
			out[name] = _reader.Read<float>();
		}
		return out;
	}

	/// Unity types whose serialized layout is not the list of their managed fields.
	std::optional<nlohmann::json> ReadBuiltin(const std::string& name)
	{
		if (name == "UnityEngine.Color32" || name == "UnityEngine.RenderingLayerMask")
		{
			return _reader.Read<uint32_t>();
		}
		if (name == "UnityEngine.Vector2Int")
		{
			return nlohmann::json {{"x", _reader.Read<int32_t>()}, {"y", _reader.Read<int32_t>()}};
		}
		if (name == "UnityEngine.Vector3Int")
		{
			return nlohmann::json {
			    {"x", _reader.Read<int32_t>()}, {"y", _reader.Read<int32_t>()}, {"z", _reader.Read<int32_t>()}};
		}
		if (name == "UnityEngine.Bounds")
		{
			return nlohmann::json {{"center", ReadFloats({"x", "y", "z"})}, {"extent", ReadFloats({"x", "y", "z"})}};
		}
		if (name == "UnityEngine.BoundsInt")
		{
			nlohmann::json out;
			for (const auto* part : {"position", "size"})
			{
				out[part] = {_reader.Read<int32_t>(), _reader.Read<int32_t>(), _reader.Read<int32_t>()};
			}
			return out;
		}
		if (name == "UnityEngine.Hash128")
		{
			return nlohmann::json {_reader.Read<uint32_t>(), _reader.Read<uint32_t>(), _reader.Read<uint32_t>(),
			                       _reader.Read<uint32_t>()};
		}
		if (name == "UnityEngine.RectOffset")
		{
			return nlohmann::json {{"left", _reader.Read<int32_t>()},
			                       {"right", _reader.Read<int32_t>()},
			                       {"top", _reader.Read<int32_t>()},
			                       {"bottom", _reader.Read<int32_t>()}};
		}
		if (name == "UnityEngine.AnimationCurve")
		{
			nlohmann::json out;
			const auto count = _reader.Read<int32_t>();
			auto keys = nlohmann::json::array();
			for (int32_t i = 0; i < count && count < k_MaxElements && !_reader.Failed(); ++i)
			{
				auto key = ReadFloats({"time", "value", "inSlope", "outSlope"});
				key["weightedMode"] = _reader.Read<int32_t>();
				key["inWeight"] = _reader.Read<float>();
				key["outWeight"] = _reader.Read<float>();
				keys.push_back(std::move(key));
			}
			_reader.Align(4);
			out["keys"] = std::move(keys);
			out["preInfinity"] = _reader.Read<int32_t>();
			out["postInfinity"] = _reader.Read<int32_t>();
			out["rotationOrder"] = _reader.Read<int32_t>();
			return out;
		}
		if (name == "UnityEngine.Gradient")
		{
			nlohmann::json out;
			auto colours = nlohmann::json::array();
			for (int i = 0; i < 8; ++i)
			{
				colours.push_back(ReadFloats({"r", "g", "b", "a"}));
			}
			out["keys"] = std::move(colours);
			auto colourTimes = nlohmann::json::array();
			auto alphaTimes = nlohmann::json::array();
			for (int i = 0; i < 8; ++i)
			{
				colourTimes.push_back(_reader.Read<uint16_t>());
			}
			for (int i = 0; i < 8; ++i)
			{
				alphaTimes.push_back(_reader.Read<uint16_t>());
			}
			out["colourTimes"] = std::move(colourTimes);
			out["alphaTimes"] = std::move(alphaTimes);
			// Unity 6000.5 writes these four values as one byte each, with no padding (164 bytes in all).
			out["mode"] = _reader.Read<int8_t>();
			out["colourSpace"] = _reader.Read<int8_t>();
			out["colourKeys"] = _reader.Read<uint8_t>();
			out["alphaKeys"] = _reader.Read<uint8_t>();
			return out;
		}
		return std::nullopt;
	}

	[[nodiscard]] const TypeInfo* FindType(const TypeName& name) const
	{
		if (name.arguments.empty())
		{
			return _types.Find(name.base);
		}
		return _types.Find(std::format("{}`{}", name.base, name.arguments.size()));
	}

	/// Return true if Unity serializes a value of this type in a field.
	[[nodiscard]] bool IsSerialized(const std::string& typeText) const
	{
		const auto name = ParseTypeName(typeText);
		if (name.array || name.base == "System.Collections.Generic.List")
		{
			return !name.multiArray;
		}
		if (FindPrimitive(name.base) || name.base == "System.String" || name.base == "UnityEngine.Color32" ||
		    name.base == "UnityEngine.RenderingLayerMask" || name.base == "UnityEngine.Vector2Int" ||
		    name.base == "UnityEngine.Vector3Int" || name.base == "UnityEngine.Bounds" ||
		    name.base == "UnityEngine.BoundsInt" || name.base == "UnityEngine.Hash128" ||
		    name.base == "UnityEngine.RectOffset" || name.base == "UnityEngine.AnimationCurve" ||
		    name.base == "UnityEngine.Gradient")
		{
			return true;
		}
		const auto* type = FindType(name);
		return type != nullptr && IsSerializedType(*type, name);
	}

	[[nodiscard]] bool IsSerializedType(const TypeInfo& type, const TypeName& name) const
	{
		if (type.isEnum || _types.DerivesFrom(type.fullName, "UnityEngine.Object"))
		{
			return true;
		}
		if ((type.flags & type_flags::k_Interface) != 0 || (type.flags & type_flags::k_Abstract) != 0)
		{
			return false;
		}
		if (type.fullName.starts_with("System.") || _types.DerivesFrom(type.fullName, "System.Delegate"))
		{
			return false;
		}
		if (!name.arguments.empty() && GenericParameters(type, name).size() != name.arguments.size())
		{
			return false;
		}
		return (type.flags & type_flags::k_Serializable) != 0;
	}

	/// Find the names of the generic parameters of a generic type from its field types, in the order that they first
	/// show, and pair them with the arguments. The dump has no list of parameter names.
	[[nodiscard]] std::map<std::string, std::string> GenericParameters(const TypeInfo& type, const TypeName& name) const
	{
		std::map<std::string, std::string> parameters;
		if (name.arguments.empty())
		{
			return parameters;
		}
		std::vector<std::string> found;
		for (const auto& field : type.fields)
		{
			if (field.isStatic)
			{
				continue;
			}
			std::string word;
			const auto flush = [&] {
				if (!word.empty() && word.find('.') == std::string::npos && !FindPrimitive(word) &&
				    _types.Find(word) == nullptr && std::ranges::find(found, word) == found.end())
				{
					found.push_back(word);
				}
				word.clear();
			};
			for (const auto c : field.type)
			{
				if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.' || c == '`')
				{
					word += c;
				}
				else
				{
					flush();
				}
			}
			flush();
		}
		for (size_t i = 0; i < found.size() && i < name.arguments.size(); ++i)
		{
			parameters[found[i]] = name.arguments[i];
		}
		return parameters;
	}

	BinaryReader _reader;
	const TypeDatabase& _types;
	const FieldTrace& _trace;
	std::string _error;
	std::string _path = "fields";
	bool _hasReferences = false;
};
} // namespace

Result<nlohmann::json> ReadScriptFields(std::span<const std::byte> data, size_t scriptDataOffset, const TypeDatabase& types,
                                        std::string_view className, const FieldTrace& trace)
{
	const auto* type = types.Find(className);
	if (type == nullptr)
	{
		return MakeError("the class {} is not in the type list", className);
	}
	Reader reader(data, scriptDataOffset, types, trace);
	auto fields = reader.ReadObjectFields(*type, {}, 0);
	if (!reader.Failed() && (reader.HasReferences() || reader.UsesReferences(*type)))
	{
		fields["references"] = reader.ReadReferences();
	}
	if (reader.Failed())
	{
		return MakeError("{}: {}", className, reader.Error());
	}
	if (reader.Bytes().Remaining() != 0)
	{
		return MakeError("{}: the fields leave {} of {} bytes", className, reader.Bytes().Remaining(), data.size());
	}
	return fields;
}

} // namespace moa::managed
