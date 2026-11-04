$input v_color0, v_texcoord0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

SAMPLER2D(s_texture, 0);

// Multiply the colour of the vertex by the texture: the font atlas, an icon or an image.
void main()
{
	gl_FragColor = v_color0 * texture2D(s_texture, v_texcoord0);
}
