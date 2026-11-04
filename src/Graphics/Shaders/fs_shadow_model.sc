$input v_worldPos, v_normal, v_tangent, v_texcoord0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// A model in the shadow map: only its depth. A cut-out surface (leaves) casts a shadow only where it is solid.
SAMPLER2D(s_baseColour, 0);

uniform vec4 u_baseColour;    // Linear
uniform vec4 u_materialFlags; // y: the alpha cutoff, 0 for none

void main()
{
	if (u_materialFlags.y > 0.0 && texture2D(s_baseColour, v_texcoord0).a * u_baseColour.a < u_materialFlags.y)
	{
		discard;
	}
	gl_FragColor = vec4_splat(0.0);
}
