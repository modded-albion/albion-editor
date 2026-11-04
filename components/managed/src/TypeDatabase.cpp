/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/managed/TypeDatabase.h"

#include <algorithm>
#include <fstream>

#include <nlohmann/json.hpp>

namespace moa::managed
{

namespace
{
/// Make the index key of a name: nested types use "." in field types and "/" in the dump, so the key uses ".".
[[nodiscard]] std::string Key(std::string_view name)
{
	std::string key(name);
	std::ranges::replace(key, '/', '.');
	std::ranges::replace(key, '+', '.');
	return key;
}
} // namespace

Result<TypeDatabase> TypeDatabase::Load(std::istream& lines)
{
	TypeDatabase database;
	size_t number = 0;
	for (std::string line; std::getline(lines, line);)
	{
		++number;
		if (line.empty())
		{
			continue;
		}
		const auto json = nlohmann::json::parse(line, nullptr, false);
		if (json.is_discarded() || !json.is_object())
		{
			return MakeError("line {} of the type list is not a JSON object", number);
		}
		TypeInfo type;
		type.fullName = json.value("fullName", std::string());
		type.parent = json.value("parent", std::string());
		type.flags = json.value("flags", 0);
		type.valueType = json.value("valueType", false);
		type.isEnum = json.value("enum", false);
		for (const auto& field : json.value("fields", nlohmann::json::array()))
		{
			type.fields.push_back({
			    .name = field.value("name", std::string()),
			    .type = field.value("type", std::string()),
			    .isStatic = field.value("static", false),
			    .serialized = field.value("serialized", false),
			    .serializeReference = field.value("serializeReference", false),
			});
		}
		database.Add(std::move(type));
	}
	return database;
}

Result<TypeDatabase> TypeDatabase::LoadFile(const std::filesystem::path& path)
{
	std::ifstream file(path);
	if (!file)
	{
		return MakeError("cannot open the type list {}", path.string());
	}
	return Load(file);
}

void TypeDatabase::Add(TypeInfo type)
{
	auto key = Key(type.fullName);
	_index.insert_or_assign(std::move(key), _types.size());
	_types.push_back(std::move(type));
}

const TypeInfo* TypeDatabase::Find(std::string_view name) const
{
	const auto it = _index.find(Key(name));
	return it == _index.end() ? nullptr : &_types[it->second];
}

bool TypeDatabase::DerivesFrom(std::string_view name, std::string_view base) const
{
	const auto baseKey = Key(base);
	std::string current(name);
	// A limit stops a loop in bad data.
	for (int depth = 0; depth < 64 && !current.empty(); ++depth)
	{
		if (Key(current) == baseKey)
		{
			return true;
		}
		const auto* type = Find(current);
		if (type == nullptr)
		{
			return false;
		}
		current = type->parent;
	}
	return false;
}

} // namespace moa::managed
