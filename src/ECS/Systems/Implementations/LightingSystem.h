/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#if !defined(LOCATOR_IMPLEMENTATIONS)
#error "Include this file only in Locator.cpp and in tests that make their own systems"
#endif

#include "ECS/Systems/LightingSystemInterface.h"

namespace moa::ecs::systems
{

class LightingSystem final: public LightingSystemInterface
{
public:
	void Update(Registry& registry, resources::ResourcesInterface& resources, float cameraHeight) override;
};

} // namespace moa::ecs::systems
