$input v_worldPos, v_normal, v_color0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>
#include "scene_lighting.sh"

void main()
{
	// The marker colours are colours of the screen. The scene shaders light in linear colour.
	vec3 albedo = pow(max(v_color0.rgb, vec3_splat(0.0)), vec3_splat(2.2));
	vec3 colour = SceneLight(albedo, normalize(v_normal)) + albedo * 0.25;
	gl_FragColor = vec4(SceneFog(colour, v_worldPos), 1.0);
}
