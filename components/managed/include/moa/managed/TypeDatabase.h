/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <filesystem>
#include <istream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <moa/common/Result.h>

namespace moa::managed
{

/// Attributes of a managed type, from ECMA-335.
namespace type_flags
{
constexpr int32_t k_Interface = 0x20;
constexpr int32_t k_Abstract = 0x80;
constexpr int32_t k_Serializable = 0x2000;
} // namespace type_flags

struct FieldInfo
{
	std::string name;
	std::string type;
	bool isStatic = false;
	bool serialized = false; ///< Public or [SerializeField], and not [NonSerialized] or read-only.
	bool serializeReference = false;
};

struct TypeInfo
{
	std::string fullName; ///< "Namespace.Name", nested types as "Outer/Inner".
	std::string parent;
	int32_t flags = 0;
	bool valueType = false;
	bool isEnum = false;
	std::vector<FieldInfo> fields;
};

/// The managed types of the game, from a `types.jsonl` file of the managed types.
class TypeDatabase
{
public:
	/// Read one JSON object for each line, as the dump writes it.
	[[nodiscard]] static Result<TypeDatabase> Load(std::istream& lines);
	[[nodiscard]] static Result<TypeDatabase> LoadFile(const std::filesystem::path& path);

	void Add(TypeInfo type);

	/// Find a type by the name that a field type gives. Nested types can use "." or "/", generic types use their
	/// definition name ("List`1"). Return null if the database has no such type.
	[[nodiscard]] const TypeInfo* Find(std::string_view name) const;

	/// Return true if the type is the base type or derives from it.
	[[nodiscard]] bool DerivesFrom(std::string_view name, std::string_view base) const;

	[[nodiscard]] size_t Size() const { return _types.size(); }

private:
	std::vector<TypeInfo> _types;
	std::unordered_map<std::string, size_t> _index;
};

} // namespace moa::managed
