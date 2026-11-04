$input a_position, a_texcoord0
$output v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// One triangle that covers the screen. a_position is in clip space; the texture coordinates follow the origin of the
// textures of the renderer.
void main()
{
	v_texcoord0 = a_texcoord0;
	v_ndc = a_position.xy;
	gl_Position = vec4(a_position.xy, 1.0, 1.0);
}
