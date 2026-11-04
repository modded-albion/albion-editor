/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "moa/gamestate/DecorationInfo.h"

#include <nlohmann/json.hpp>

namespace moa::gamestate
{

namespace
{
using Json = nlohmann::json;

/// Read a value as text. The game keeps numbers and flags as text in most items, but not in all.
[[nodiscard]] std::string Text(const Json& item, const char* key)
{
	const auto it = item.find(key);
	if (it == item.end() || it->is_null())
	{
		return {};
	}
	return it->is_string() ? it->get<std::string>() : it->dump();
}

[[nodiscard]] bool Flag(const Json& item, const char* key)
{
	const auto it = item.find(key);
	if (it == item.end())
	{
		return false;
	}
	if (it->is_boolean())
	{
		return it->get<bool>();
	}
	return it->is_string() && (it->get<std::string>() == "True" || it->get<std::string>() == "true");
}
} // namespace

Result<std::vector<DecorationInfo>> ParseDecorationInfo(std::string_view json)
{
	const auto root = Json::parse(json, nullptr, false);
	if (root.is_discarded() || !root.is_array())
	{
		return MakeError("the decoration list is not a JSON list");
	}
	std::vector<DecorationInfo> decorations;
	decorations.reserve(root.size());
	for (const auto& item : root)
	{
		if (!item.is_object())
		{
			return MakeError("the decoration {} is not a JSON object", decorations.size());
		}
		auto name = Text(item, "m_name");
		if (name.empty())
		{
			return MakeError("the decoration {} has no name", decorations.size());
		}
		auto prefabName = Text(item, "m_prefabName");
		decorations.push_back({
		    .name = name,
		    .prefabName = prefabName.empty() ? name : std::move(prefabName),
		    .displayName = Text(item, "m_displayName"),
		    .description = Text(item, "m_description"),
		    .type = Text(item, "m_type"),
		    .onDecorationStrip = Flag(item, "m_isOnDecorationStrip"),
		});
	}
	return decorations;
}

} // namespace moa::gamestate
