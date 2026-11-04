/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own systems"
#endif

#include "ECS/Systems/PathShapeSystemInterface.h"

namespace moa::ecs::systems
{

class PathShapeSystem final: public PathShapeSystemInterface
{
public:
	void Update(Registry& registry, const ObjectModelSystemInterface& models) override;
	[[nodiscard]] uint64_t ShapesMade() const override { return _made; }

private:
	uint64_t _made = 0;
};

} // namespace moa::ecs::systems
