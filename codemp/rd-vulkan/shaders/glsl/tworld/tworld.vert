#version 450

// Cooked static world ("tworld"), instanced path. One draw call per (mesh detail level, material) with
// instanceCount placements. Per-instance data: three rows of the placement matrix, a tint and parameters.
// Lighting: one sun and an ambient colour, taken from the entity uniform block that the pass fills once
// per view. Same response curve as the model shader's "rgbGen lightingDiffuse". The ambient and the sun
// part go to the fragment shader separately, so that it can remove the sun part where the baked sun
// shadow map says the point is occluded.
//
// Animation (in_params.z): 0 none, 1 water (fragment shader), 2 vegetation swaying in the wind,
// 3 cloth hanging from its top edge, 4 falling water / foam (fragment shader). Time is u_entity.ambientLight.a.
// 6 billboard (the source's backdrop trees: one bent card each, turned towards the camera about the vertical axis
// as the original game does): in_position is the plant's base plus the vertex height, in_tex_coord.zw the
// vertex offset in the card's own frame (x: depth, the card faces -x; y: sideways), in_normal is in that frame.
// Foam meshes carry a fade factor in the length of their normals (0.25 = fully faded .. 1).

layout(push_constant) uniform Transform {
	mat4 mvp;				// world -> clip
};

layout(set = 0, binding = 0) uniform TWorld {
	vec4 eye;
	vec4 skyZenith;
	vec4 skyHorizon;
	vec4 spare;				// y: light reaching foliage (leaves shade each other; the source's canopies are dark inside)
	vec4 lightPos[4];
	vec4 lightColor[4];		// [0].a: share of the ambient light that reaches a fully enclosed placement
} u_tw;

layout(set = 0, binding = 2) uniform Entity {
	vec4 ambientLight;		// rgb ambient colour, a: time in seconds
	vec4 directedLight;
	vec4 localLightOrigin;	// xyz: unit vector towards the sun
	vec4 localViewOrigin;	// reused: x intensity, y 1/gamma, z overbright scale for textures that were not light-scaled
	mat4 modelMatrix;		// reused for the sun shadow map: [0] [1] world -> texel x, y; [2] world -> depth 0..1;
							// [3] x: receiver offset along its normal (units), y: depth bias, z: shadow strength (0 = off)
} u_entity;

layout(set = 6, binding = 0) uniform sampler2D texture5;	// baked light per vertex of every placement of repeated meshes (maps/<name>_gi.dds); white when unused

layout(location = 0) in vec4 in_position4;		// xyz position, w: ambient openness of the vertex (1 = open; maps/<name>.tao)
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec4 in_tex_coord;		// xy: texture coordinates, zw: second set for the normal map (same as xy unless the map has a .tuv2 file)

layout(location = 3) in vec4 in_row0;		// per instance
layout(location = 4) in vec4 in_row1;
layout(location = 5) in vec4 in_row2;
layout(location = 6) in vec4 in_tint;		// rgb tint, a opacity
layout(location = 7) in vec4 in_params;		// x: > 0 detail texture repeats per unit of UV; < 0: the second texture is a
											//    normal map with -x repeats per unit of UV (physically based path); 0: neither
											// y: packed: bit 0 = the base texture is pre-compressed and still needs the light
											//    scale; + 2 * tile repeats in U + 1024 * tile repeats in V (0 = no tiling layer)
											// z: animation type
											// w: reference height in mesh space (base for vegetation, top for cloth);
											//    foam: 1 = second noise texture; otherwise packed material values for the
											//    physically based path: roughness * 255 + 256 * metallic * 255 + 65536 * flags

layout(location = 0) out vec2 frag_tex_coord;
layout(location = 1) out vec4 frag_color;
// (location 2, the detail texture coordinates, is computed in the fragment shader: tex_coord * frag_detail)
layout(location = 3) flat out float frag_detail;
layout(location = 4) flat out float frag_texapply;	// 1 = apply the texture's intensity, gamma and overbright scale (from u_entity.localViewOrigin)
layout(location = 5) out vec3 frag_world;
layout(location = 6) flat out vec2 frag_anim;		// x animation type, y time
layout(location = 7) out vec3 frag_sun;				// sun part of the light times the tint
layout(location = 8) out vec3 frag_shadow;			// shadow map texel x, y and depth
layout(location = 9) out float frag_fade;			// foam: the mesh's fade factor
layout(location = 10) flat out float frag_ref;		// in_params.w
layout(location = 11) out vec3 frag_normal;			// world-space normal
layout(location = 12) flat out vec3 frag_tint;
layout(location = 13) flat out vec2 frag_tile;
layout(location = 14) out vec2 frag_tex_coord2;
layout(location = 16) out float frag_ao;				// the vertex's ambient openness after the strength setting
layout(location = 8) in vec4 in_lamps;		// lamps that reach the placement (two indices + 1 per value), see tworld.frag
layout(location = 17) flat out vec4 frag_lamps;
layout(location = 21) flat out vec4 frag_fx;		// WoW effect (tile code 251): scroll of the first texture (xy) and the second (zw), UV per second
layout(location = 19) flat out float frag_coarse;	// 1: drawn with a coarse mesh (tr_tworld.cpp, r_tworldShadowFineLod)
layout(location = 10) in vec2 in_wvl;		// WoW lighting: WMO vertex light, x = 1 + r + 256 g + 65536 b (0 = none), y = lit from outside 0..1
layout(location = 20) out vec4 frag_wvl;		// rgb: precomputed light (2 x MOCV / 255), a: lit from outside
layout(location = 9) in vec4 in_gi;			// per instance: baked sky and bounce light per unit of the facing factor, a = 1: valid (maps/<name>.tgi)
layout(location = 18) out vec4 frag_gi;		// rgb: sky and bounce light in the source scene's units, a = 1: light this fragment the source's way
layout(location = 15) flat out float frag_amb;		// how much of the sky this placement cannot see (0 .. 1)		// second UV set (normal map)		// repeats of the tiling colour layer per unit of UV, 0 = none

out gl_PerVertex {
	vec4 gl_Position;
};

void main() {
	vec3 in_position = in_position4.xyz;
	vec4 p = vec4( in_position, 1.0 );
	vec3 world = vec3( dot( in_row0, p ), dot( in_row1, p ), dot( in_row2, p ) );
	vec3 n = normalize( vec3( dot( in_row0.xyz, in_normal ), dot( in_row1.xyz, in_normal ), dot( in_row2.xyz, in_normal ) ) );

	float time = u_entity.ambientLight.a;
	// the comparison views (r_tworldView, lightColor[3].a >= 2) show plants and cloth at rest, as the source's still does
	float windOn = ( u_tw.lightColor[3].a > 1.5 ) ? 0.0 : 1.0;
	// in_params.z: animation type plus, in its fraction, how much of the sky the placement cannot see (0 .. 0.98)
	float animf = floor( in_params.z + 0.005 );
	int anim = int( animf + 0.5 );
	float occ = clamp( ( in_params.z - animf ) / 0.98, 0.0, 1.0 );
	// 16 and 32 added to the type are material flags for the fragment shader (leaves that let light through, a
	// normal map the source reads as sRGB): passed on in the fraction of frag_anim.x (0.125 and 0.25)
	float leafBits = ( ( anim & 16 ) != 0 ? 0.125 : 0.0 ) + ( ( anim & 32 ) != 0 ? 0.25 : 0.0 ) + ( ( anim & 64 ) != 0 ? 0.0625 : 0.0 );		// 64: clear glass
	bool coarse = ( anim & 128 ) != 0;
	frag_coarse = coarse ? 1.0 : 0.0;		// 128: coarse mesh, sun shadow from the main map only
	bool leaf = ( anim & 16 ) != 0;
	anim &= 15;
	animf = float( anim );
	// interior lighting only for placements that are all but closed in (0.80 .. 0.97, the band of the sun cut-off below).
	// It used to grow from zero (occ * occ): every outdoor placement got its own share of the darkening and of the warm
	// cast, so neighbouring ground tiles and paving pieces differed in brightness and tint along straight edges
	float enc = smoothstep( 0.80, 0.97, occ );
	float ambShare = mix( 1.0, u_tw.lightColor[0].a, enc );
	// the mesh's own occlusion (reveals, cornices, arcades), strength in lightColor[2].a
	float vao = mix( 1.0, in_position4.w < 0.0 ? 1.0 : clamp( in_position4.w, 0.0, 1.0 ), u_tw.lightColor[2].a );		// w < 0: a baked light value instead
	ambShare *= vao;

	if ( anim == 2 ) {
		// vegetation, in layers that each move on top of the part they hang on, so leaves stay on their branches.
		// Every term is a smooth function of the vertex's place in the plant (the trunk stands at the mesh origin),
		// so a leaf and the branch point it grows from move alike.
		// Trunk: the base stays in the ground; a slow bend, a few seconds per swing, growing with the square of the
		//   height (a 10 m tree's top moves about 3 cm).
		// Branches: the trunk's bend plus their own sway, faster and larger, growing with the distance from the trunk.
		// Leaves (material flag 16): their branch's motion plus a fast, small flutter.
		// Branch sway and flutter fade in over the first 60 units above the base: whatever lies on the ground (leaf
		// litter, fallen petals, wide and flat) stays still.
		float h = max( in_position.z - in_params.w, 0.0 );
		float up = min( h * ( 1.0 / 60.0 ), 1.0 );
		float phase = dot( vec2( in_row0.w, in_row1.w ), vec2( 0.0031, 0.0047 ) );	// per placement
		float wind = windOn * ( 1.0 - smoothstep( 0.35, 0.7, occ ) );		// plants indoors stand still too
		// (one sine per layer: the vertex shader of the plants is the costly part of a view over the city)
		float bend = sin( time * 1.45 + phase ) * h * h * 6.6e-6;
		float r = abs( in_position.x ) + abs( in_position.y );		// distance from the trunk (cheaper than length)
		float branch = sin( time * 2.4 + phase * 2.1 + dot( in_position, vec3( 0.0041, 0.0057, 0.0023 ) ) ) * r * ( 0.0045 * up );
		world.xy += vec2( 0.8, 0.6 ) * ( ( bend + branch ) * wind );
		world.z += branch * 0.35 * wind;
		if ( leaf ) {
			float flutter = sin( time * 7.0 + dot( in_position, vec3( 0.11, 0.13, 0.17 ) ) );
			world += n * ( flutter * 0.22 * wind * up );
		}
	} else if ( anim == 6 ) {
		vec2 tc = u_tw.eye.xy - world.xy;
		tc *= inversesqrt( max( dot( tc, tc ), 1e-6 ) );
		vec2 side = vec2( tc.y, -tc.x );
		world.xy += side * in_tex_coord.w - tc * in_tex_coord.z;
		n = normalize( vec3( side * in_normal.y - tc * in_normal.x, in_normal.z ) );
	} else if ( anim == 3 ) {
		// cloth: pinned along its top edge, waves travel across it, stronger towards the free edge. in_params.w: top of
		// the cloth + 4096 * ( 1 + length down to the still part that holds it, a metal bar or frame ); 0 = hangs free.
		// Held cloth waves only between the two and not at all where it meets the metal; the metal itself stays still
		float pinN = floor( ( in_params.w + 2048.0 ) / 4096.0 );
		float top = in_params.w - 4096.0 * pinN;
		float h = max( top - in_position.z, 0.0 );
		if ( pinN > 0.5 )
			h = max( min( h, in_position.z - ( top - ( pinN - 1.0 ) ) ), 0.0 );
		float wave = sin( time * 1.7 + dot( world.xy, vec2( 0.020, 0.027 ) ) + in_position.z * 0.05 )
				   + 0.5 * sin( time * 3.1 + in_position.z * 0.11 );
		world += n * ( wave * min( h, 120.0 ) * 0.025 * windOn * ( 1.0 - smoothstep( 0.35, 0.7, occ ) ) );		// no wind indoors
	}

	float ndl = dot( n, u_entity.localLightOrigin.xyz );
	vec3 sunLight = u_entity.directedLight.rgb * ( 1.2 * clamp( ndl, 0.001, 1.0 ) );
	// ambient: sky light from above, a weaker warm bounce from the ground below (walls get 0.85, floors 1.15,
	// undersides 0.5), with a slight lean towards the sun side
	float hemi = mix( 0.5, 1.15, n.z * 0.5 + 0.5 ) * ( 0.92 + 0.08 * ndl );
	// Colour of the ambient light by facing, measured in the source scene (tools/audit_light.py, Cycles light passes
	// at 21 cameras): the ambient colour itself is what an upward face gets in shade (71 % blue sky light). A wall in
	// shade gets 62 % of its light as warm bounce off stone and ground (R/G 1.27, B/G 0.83 against the sky's 0.77,
	// 1.43), an underside 56 %. Without this, shaded walls came out greyer and cooler than the source.
	vec3 ambFacing = n.z > 0.0 ? mix( vec3( 1.11, 1.0, 0.93 ), vec3( 1.0 ), n.z ) : mix( vec3( 1.11, 1.0, 0.93 ), vec3( 1.15, 1.0, 0.89 ), -n.z );
	vec3 ambLight = u_entity.ambientLight.rgb * ( 1.7 * hemi * ambShare ) * ambFacing;

	// enclosed placements: the baked sun shadow map does not know the roofs above them well enough, so the direct
	// sun is faded out there, and the ambient light turns warm (light that has bounced off stone and wood)
	sunLight *= 1.0 - enc;
	ambLight *= mix( vec3( 1.0 ), vec3( 1.22, 1.0, 0.80 ), enc );

	if ( anim == 2 || anim == 6 ) {
		ambLight *= u_tw.spare.y;
		sunLight *= 0.5 + 0.5 * u_tw.spare.y;
	}

	// Source light (u_tw.lightColor[3].a): what the surface receives besides direct sun, baked from the source scene's own
	// sky, sun and surface colours (tools/bake_vertex_gi.cpp). A vertex of a mesh that is placed once carries its own
	// value in position.w; other placements carry one value, shaped here by facing and the mesh's own occlusion.
	// Interior placements, water, foam, glow and window panes keep the older lighting.
	// WoW lighting (lightColor[3].a = -1, maps/<name>.twlight; tworld.frag): the same baked light, per unit of the facing
	// factor (the fragment shader applies the viewer's hemisphere by the normal instead), for every placement whatever
	// its sky occlusion; a = -1: a material that takes no light (in_gi.a = -1)
	bool wow = u_tw.lightColor[3].a < -0.5;
	frag_gi = vec4( 0.0 );
	if ( wow ) {
		float facing = mix( 0.5, 1.15, n.z * 0.5 + 0.5 );
		if ( in_gi.a < -0.5 ) {
			frag_gi = vec4( 0.0, 0.0, 0.0, -1.0 );
		} else if ( anim == 0 || anim == 2 || anim == 3 || anim == 6 ) {
			if ( in_position4.w < -0.5 ) {
				float pk = -in_position4.w - 1.0;
				float pb = floor( pk / 65536.0 );
				float pg = floor( ( pk - pb * 65536.0 ) / 256.0 );
				vec3 e = vec3( pk - pb * 65536.0 - pg * 256.0, pg, pb ) * ( 1.0 / 255.0 );
				frag_gi = vec4( e * e * ( 2.0 / facing ), 1.0 );
			} else if ( in_gi.a > 1.5 ) {
				int si = ( int( in_gi.g ) * 4096 + int( in_gi.r ) + gl_VertexIndex - int( in_gi.b ) ) * 2;
				int t0 = int( texelFetch( texture5, ivec2( si & 8191, si >> 13 ), 0 ).r * 65535.0 + 0.5 );
				int t1 = int( texelFetch( texture5, ivec2( ( si + 1 ) & 8191, si >> 13 ), 0 ).r * 65535.0 + 0.5 );
				vec3 e = vec3( float( t0 & 255 ), float( t0 >> 8 ), float( t1 & 255 ) ) * ( 1.0 / 255.0 );
				frag_gi = vec4( e * e * ( 2.0 / facing ), 1.0 );
			} else if ( in_gi.a > 0.5 ) {
				frag_gi = vec4( in_gi.rgb * vao, 1.0 );
			}
		}
	} else if ( in_gi.a < -0.5 ) {
		frag_gi = vec4( 0.0, 0.0, 0.0, -1.0 );		// no light on any map (TWMAT_UNLIT)
	} else if ( u_tw.lightColor[3].a > 0.5 && enc <= 0.0 && ( anim == 0 || anim == 2 || anim == 3 || anim == 6 ) ) {
		if ( in_position4.w < -0.5 ) {
			float pk = -in_position4.w - 1.0;
			float pb = floor( pk / 65536.0 );
			float pg = floor( ( pk - pb * 65536.0 ) / 256.0 );
			vec3 e = vec3( pk - pb * 65536.0 - pg * 256.0, pg, pb ) * ( 1.0 / 255.0 );
			frag_gi = vec4( e * e * 2.0, 1.0 );
		} else if ( in_gi.a > 1.5 ) {
			// a repeated mesh: this placement's own value for this vertex, from the light texture (8192 samples per row)
			// (a 16-bit data texture, two texels per sample: red + 256 * green, then blue)
			int si = ( int( in_gi.g ) * 4096 + int( in_gi.r ) + gl_VertexIndex - int( in_gi.b ) ) * 2;	// in_gi.b: the mesh's offset in a shared buffer
			int t0 = int( texelFetch( texture5, ivec2( si & 8191, si >> 13 ), 0 ).r * 65535.0 + 0.5 );
			int t1 = int( texelFetch( texture5, ivec2( ( si + 1 ) & 8191, si >> 13 ), 0 ).r * 65535.0 + 0.5 );
			vec3 e = vec3( float( t0 & 255 ), float( t0 >> 8 ), float( t1 & 255 ) ) * ( 1.0 / 255.0 );
			frag_gi = vec4( e * e * 2.0, 1.0 );
		} else if ( in_gi.a > 0.5 ) {
			frag_gi = vec4( in_gi.rgb * ( mix( 0.5, 1.15, n.z * 0.5 + 0.5 ) * vao ), 1.0 );
		}
	}

	frag_color = vec4( ambLight * in_tint.rgb, in_tint.a );
	frag_sun = sunLight * in_tint.rgb;

	// look the receiver up a little in front of its surface: removes self-shadowing without a large depth bias.
	// A coarse mesh lies partly inside the curved surface it stands for (its flat faces cut across a dome), and the
	// sun map was baked from the full one: the dome shadowed its own coarse copy in round patches (the palace
	// backdrop towers from the loading-screen view). It is drawn only where it is small on screen (radius under
	// 0.12 of its distance for level 1, 0.035 for level 2), and its faces sink at most about 2 % (level 1) and 5 %
	// (level 2) of its radius, under 0.003 of the distance: it looks up 0.004 of its distance in front instead.
	// (An earlier timing that blamed this for 4 % ran with the detail levels switched off, where no mesh is coarse.)
	float recvOff = u_entity.modelMatrix[3].x;
	if ( coarse ) recvOff = max( recvOff, 0.004 * distance( u_tw.eye.xyz, world ) );
	vec4 sp = vec4( world + n * recvOff, 1.0 );
	frag_shadow = vec3( dot( u_entity.modelMatrix[0], sp ), dot( u_entity.modelMatrix[1], sp ), dot( u_entity.modelMatrix[2], sp ) );
	frag_tex_coord = in_tex_coord.xy;
	frag_tex_coord2 = ( anim == 6 ) ? in_tex_coord.xy : in_tex_coord.zw;
	frag_detail = in_params.x;
	float py = in_params.y;
	float tv = floor( py / 1024.0 );
	float tu = floor( ( py - tv * 1024.0 ) * 0.5 );
	frag_tile = vec2( tu, tv );
	frag_texapply = py - tv * 1024.0 - tu * 2.0;
	frag_world = world;
	frag_fade = clamp( ( length( in_normal ) - 0.25 ) / 0.75, 0.0, 1.0 );
	frag_ref = in_params.w;
	frag_normal = n;
	frag_tint = in_tint.rgb;
	frag_anim = vec2( animf + leafBits, time );
	frag_amb = occ;
	frag_ao = vao;
	frag_lamps = in_lamps;
	frag_fx = vec4( 0.0 );
	if ( tv > 250.5 && tv < 251.5 ) {
		// a WoW effect card (maps/<name>.twfx): the lamp values carry its scroll; the fade value, how much it faces
		// the viewer, WoW's Diffuse_EdgeFade: ( N.V )^2
		frag_fx = in_lamps;
		frag_lamps = vec4( 0.0 );
		float ndv = dot( n, normalize( u_tw.eye.xyz - world ) );
		frag_fade = clamp( ndv * ndv, 0.0, 1.0 );
	}
	// WoW lighting: the WMO's vertex light (the client's precomputed light: 2 x the prepared MOCV, WebWowViewerCpp
	// wmoShader) and how much the vertex is lit from outside; surfaces without it are lit from outside only
	frag_wvl = vec4( 0.0, 0.0, 0.0, 1.0 );
	if ( in_wvl.x > 0.5 ) {
		float pk = in_wvl.x - 1.0;
		float pb = floor( pk / 65536.0 );
		float pg = floor( ( pk - pb * 65536.0 ) / 256.0 );
		frag_wvl = vec4( vec3( pk - pb * 65536.0 - pg * 256.0, pg, pb ) * ( 2.0 / 255.0 ), clamp( in_wvl.y, 0.0, 1.0 ) );
	}
	gl_Position = mvp * vec4( world, 1.0 );
}
