$input v_worldPos, v_normal

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The land in the shadow map: only its depth.
void main()
{
	gl_FragColor = vec4_splat(0.0);
}
