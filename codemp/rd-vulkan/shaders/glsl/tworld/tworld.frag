#version 450

// Cooked static world, instanced path: one texture times the lit, tinted vertex colour, with an optional
// tiling detail layer (mean grey 0.5, applied as a x2 multiply).
// Water (animation type 1), after the source scene's material: a dark, mirror-like surface. The second texture
// holds a tiling noise (R height, G/B its gradient); two layers of it (0.35 and 1.3 per metre, drifting at
// (0.4, 0.15) and (-0.25, 0.3) m/s) tilt the normal slightly. The surface shows its own dark colour looking down
// and the sky colour towards the horizon (Fresnel), plus a tight sun glint.
// Physically based path (u_tw.spare.x = 1, materials without animation): metallic / roughness shading with the
// sun, a sky / ground ambient and a sky reflection, computed in linear light and returned to display space. The
// light levels are chosen so that a rough, non-metallic surface comes out as bright as on the classic path.
// The normal map (second texture, when in_params.x < 0) is applied through a tangent frame built from screen-space
// derivatives, so meshes need no tangents. Roughness can come from the base texture's alpha (smoothness), metallic
// from the normal map's alpha or blue channel; otherwise per-material constants.
// Glow (animation type 5), the source's emissive light decorations: unlit, the texture's alpha is the intensity,
// the tint its colour and gain; drawn additively (blend state from the material's shader script).
// Tiling colour layer (frag_tile > 0): materials whose source formula is a repeating colour texture times
// everything else keep that texture as a layer of its own; colour = base x tile x 2.
// Mask layer (frag_tile.y = 252): the source multiplies everything else by a colour texture on the other UV set
// (the palace backdrop towers). Base = that mask, the layer = everything else on the second set; colour = their
// product in linear light, smoothness from the layer's alpha.
// Ground (frag_tile.y = 255): the layer is projected from world position, frag_tile.x / 256 repeats per metre, and
// the base map's alpha says how much of the pixel belongs to that layer: colour = base x mix(1, tile x 2, alpha).
// Blended ground (frag_tile.y = 254): where the source blends several tiling textures. The second texture holds
// the share of the pixel's light that comes from layers 1-4 (RGBA, mapped like the base), the tiling texture holds
// each layer's brightness relative to its mean x 0.5 (RGBA): colour = base x (1 + sum w_i x (2 x pack_i - 1)).
// Falling water / foam (animation type 4): white, alpha = (n1.r + n2.r) * n3.b [* m.g] * fade * 0.75 with three
// scrolling samples of the first texture and optionally one of the second, as in the source material.
// Alpha test uses the same specialization constants as the generic fragment shader.
// Sun shadows: a baked depth map seen from the sun (16-bit, one channel). The fragment's depth in sun space
// is compared against a 4x4 block of texels with bilinear weights (a 3x3 box of bilinear lookups).

layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(set = 2, binding = 0) uniform sampler2D texture1;	// detail or ripple pattern; a white image when unused
layout(set = 3, binding = 0) uniform sampler2D texture2;	// sun shadow depth map; a white image when unused
layout(set = 4, binding = 0) uniform sampler2D texture3;	// tiling colour layer; a white image when unused
layout(set = 7, binding = 0) uniform sampler2D texture6;	// finer sun shadow map of the central area; a white image when unused
layout(set = 5, binding = 0) uniform sampler2D texture4;	// layered stone: the grunge pattern; a white image when unused

layout(set = 0, binding = 0) uniform TWorld {
	vec4 eye;				// xyz: camera position (world units), w: metres per world unit
	vec4 skyZenith;			// rgb: sky colour straight up, a: water ripple slope scale
	vec4 skyHorizon;		// rgb: sky colour just above the horizon
	vec4 spare;				// x: 1 = physically based path, y: foliage light (vertex shader),
							// z: haze, share of the view lost per world unit (0 = off)
	vec4 lightPos[4];		// the four local lights nearest the camera: xyz position, w = 1 / radius^2 (0 = unused)
	vec4 lightColor[4];		// rgb colour times intensity
} u_tw;


layout(set = 0, binding = 2) uniform Entity {
	vec4 ambientLight;
	vec4 directedLight;
	vec4 localLightOrigin;
	vec4 localViewOrigin;
	mat4 modelMatrix;		// [3] x: receiver offset, y: depth bias, z: shadow strength (0 = off)
} u_entity;

// Layered stone (frag_tile.y = 253, maps/<name>.tlayer, tools/naboo/pipeline/layered_materials.py): the source
// computes its "concrete" materials (balustrades, trims, stairs, plain walls) as
//   g      = grunge.G( world position, projected along X or along Y by the way the surface faces ) * ( 1 - Nz^2 )
//   stone  = rock( tile uv ) * tint * 2, darkened towards stone * grungeTint * 2 by g
//   a      = mix( edge mask, stone + edge, mix( cavity mask, cavity colour, stone ) )
//   d      = clamp( clamp( ( 1 - clamp( dirt.A * gain ) ) * Nz * slope + offset ) * amount )      dirt lies on upward faces
//   colour = mix( d, a, dirt.RGB * dirtTint )            smoothness likewise from rock.A, a mask channel and dirt.A
// with N the surface normal and the position in the source scene's metres. No texture baked over the UV square holds
// that, so the formula itself runs here: texture0 = dirt, texture1 = the masks (the material's normal map, B and A),
// texture3 = rock, texture4 = grunge. Texture coordinates are the source's (V up), flipped at each lookup.
layout(set = 0, binding = 5) uniform Layered {
	vec4 uvPre;			// the mesh's UV -> the source's UV0: scale xy, offset zw (after undoing the V flip)
	vec4 rockST;		// rock coordinates from UV0: scale xy, offset zw
	vec4 dirtST;		// dirt coordinates from UV0
	vec4 tint;			// rgb: rock tint x 2; a: grunge repeats per metre
	vec4 grungeMul;		// rgb: grunge tint x 2; a: |Nx| above which the grunge is projected along X
	vec4 edge;			// rgb: added where the edge mask is 0; a: sharpness of that switch
	vec4 cavity;		// rgb: colour where the cavity mask is 0; a: dirt amount (0 = no dirt layer)
	vec4 dirtTint;		// rgb; a: dirt alpha gain
	vec4 misc;			// x: dirt slope gain, y: dirt slope offset, z: edge mask constant (< 0: texture1.a), w: cavity mask constant (< 0: texture1.b)
	vec4 misc2;			// x: smoothness mask constant (< 0: a channel of texture1), y: that channel 0..3, z: smoothness factor under grunge, w: source-scene z of the world origin (m)
	vec4 flags;			// x: 1 = the rock texture holds display values (decode), y: the same for dirt, z: 1 = UV0 is the mesh's second UV set
} u_layer;

layout(location = 0) in vec2 frag_tex_coord;
layout(location = 1) in vec4 frag_color;
layout(location = 3) flat in float frag_detail;
layout(location = 4) flat in float frag_texapply;	// 1 = apply intensity, 1/gamma, overbright scale (u_entity.localViewOrigin.xyz)
layout(location = 5) in vec3 frag_world;
layout(location = 6) flat in vec2 frag_anim;		// x animation type, y time
layout(location = 7) in vec3 frag_sun;
layout(location = 8) in vec3 frag_shadow;
layout(location = 9) in float frag_fade;
layout(location = 10) flat in float frag_ref;
layout(location = 11) in vec3 frag_normal;
layout(location = 12) flat in vec3 frag_tint;
layout(location = 13) flat in vec2 frag_tile;
layout(location = 14) in vec2 frag_tex_coord2;
layout(location = 15) flat in float frag_amb;
layout(location = 16) in float frag_ao;
layout(location = 17) flat in vec4 frag_lamps;		// lamps that reach this placement: two indices + 1 per value
layout(location = 21) flat in vec4 frag_fx;			// WoW effect (tile code 251): texture scroll, UV per second (tworld.vert)
layout(location = 19) flat in float frag_coarse;		// 1: drawn with a coarse mesh (tr_tworld.cpp, r_tworldShadowFineLod)
layout(location = 20) in vec4 frag_wvl;		// WoW lighting: WMO precomputed light (rgb) and how much the vertex is lit from outside (a)

// light from the nearby lamps on a surface with normal n (display-space, added to the diffuse light)
vec3 local_lights( vec3 n ) {
	vec3 sum = vec3( 0.0 );
	if ( u_tw.lightColor[3].a < -0.5 )
		return sum;			// WoW lighting: these slots hold its colours (tr_tworld.cpp)
	for ( int i = 0; i < 4; i++ ) {
		if ( u_tw.lightPos[i].w <= 0.0 )
			continue;
		vec3 d = u_tw.lightPos[i].xyz - frag_world;
		float q = dot( d, d ) * u_tw.lightPos[i].w;
		if ( q >= 1.0 )
			continue;
		float att = ( 1.0 - q ) * ( 1.0 - q );
		float wrap = 0.35 + 0.65 * max( dot( n, d ) * inversesqrt( max( dot( d, d ), 1e-6 ) ), 0.0 );
		sum += u_tw.lightColor[i].rgb * ( att * wrap );
	}
	return sum;
}

// every lamp at any distance (maps/<name>.tlampocc): the lamps that reach this placement, read from the rows below
// the sun map in the shadow texture (texture2): parameters from row S on, one 64 x 64 octahedral occlusion tile per lamp
// from row lightPos[1].x on. A lamp lights the fragment when nothing nearer stood between them when the map was baked.
// lamp parameters: two 2 x 2 blocks per lamp from row S on, W / 4 lamps per two rows: [x y / z radius] and [r g / b 0];
// one gather reads a block (gather order: x = (c, r+1), y = (c+1, r+1), z = (c+1, r), w = (c, r))
vec4 lamp_block( int idx, int blk, int S, vec2 size ) {
	int per = int( size.x ) / 4;
	vec2 corner = vec2( float( ( idx % per ) * 4 + blk * 2 + 1 ), float( S + ( idx / per ) * 2 + 1 ) );
	return textureGather( texture2, corner / size, 0 ) * 65535.0;
}
vec3 baked_lamps( vec3 n ) {
	int S = int( u_entity.modelMatrix[3].w + 0.5 );
	if ( u_tw.lightPos[0].y < 0.5 || S <= 0 )
		return vec3( 0.0 );
	// only within r_tworldLampDistance of the camera, fading over its last quarter: the pools of distant lamps are a
	// few pixels, the per-pixel lamp loop is the cost
	float camFade = 1.0 - smoothstep( 0.75, 1.0, distance( frag_world, u_tw.eye.xyz ) / u_tw.lightPos[1].y );
	if ( camFade <= 0.0 )
		return vec3( 0.0 );
	vec2 size = vec2( textureSize( texture2, 0 ) );
	int tilesPerRow = int( size.x ) / 64;
	int tileRow = int( u_tw.lightPos[1].x + 0.5 );
	vec3 sum = vec3( 0.0 );
	for ( int k = 0; k < 8; k++ ) {
		float pv = frag_lamps[k >> 1];
		int idx = ( ( k & 1 ) == 0 ) ? int( mod( pv, 4096.0 ) ) : int( pv / 4096.0 );
		if ( idx == 0 )
			continue;
		idx -= 1;
		vec4 pr = lamp_block( idx, 0, S, size );
		vec3 L = vec3( pr.w, pr.z, pr.x ) - 32768.0;
		float r = pr.y;
		vec3 d = L - frag_world;
		float dd = dot( d, d );
		float q = dd / max( r * r, 1.0 );
		if ( q >= 1.0 )
			continue;
		float dist = sqrt( dd );
		// occlusion: octahedral direction from the lamp to the fragment, the 2 x 2 texels around it in one gather, each a
		// soft pass / fail, blended bilinearly: smooth edges instead of the map's texels
		vec3 v = -d / max( dist, 1e-3 );
		v /= ( abs( v.x ) + abs( v.y ) + abs( v.z ) );
		vec2 o = v.xy;
		if ( v.z < 0.0 )
			o = ( 1.0 - abs( v.yx ) ) * vec2( v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0 );
		vec2 tc = clamp( ( o * 0.5 + 0.5 ) * 64.0 - 0.5, vec2( 0.0 ), vec2( 62.999 ) );
		vec2 t0 = floor( tc );
		vec2 fr = tc - t0;
		vec2 base = vec2( float( ( idx % tilesPerRow ) * 64 ), float( tileRow + ( idx / tilesPerRow ) * 64 ) );
		vec4 occ = textureGather( texture2, ( base + t0 + 1.0 ) / size, 0 ) * r;
		float bias = 32.0 + 0.12 * dist;
		vec4 vis4 = clamp( ( occ + bias - dist ) / bias + 0.5, 0.0, 1.0 );
		float lampVis = mix( mix( vis4.w, vis4.z, fr.x ), mix( vis4.x, vis4.y, fr.x ), fr.y );
		if ( u_tw.lightPos[0].z > 0.5 )
			lampVis = 1.0;
		if ( lampVis <= 0.0 )
			continue;
		vec4 cb = lamp_block( idx, 1, S, size ) / 16384.0;
		vec3 col = vec3( cb.w, cb.z, cb.x );
		float att = ( 1.0 - q ) * ( 1.0 - q );
		float wrap = 0.35 + 0.65 * max( dot( n, d ) / max( dist, 1e-3 ), 0.0 );
		sum += col * ( att * wrap * lampVis );
	}
	// many lamps overlapping (a candle row, a chandelier) must not burn a surface white
	sum *= u_tw.lightPos[0].x * camFade;
	return sum / ( 1.0 + max( max( sum.r, sum.g ), sum.b ) * 0.6 );
}

// share of the sun that reaches the fragment: 1 = fully lit
// One bilinear lookup of the finer sun map: four comparisons, each against the depth the receiver's own plane has at
// that texel's centre (ref: the receiver's depth at the lookup point, slope: depth per texel along the map's axes).
// minDepth: the nearest of the four texels.
float sun_fine_tap( ivec2 b2, vec2 f2, float ref, vec2 slope, float behindMargin, out float minDepth ) {
	// (four fetches: textureGather returns nothing usable from these 16-bit data textures here)
	vec2 t00 = texelFetch( texture6, b2, 0 ).rg, t10 = texelFetch( texture6, b2 + ivec2( 1, 0 ), 0 ).rg;
	vec2 t01 = texelFetch( texture6, b2 + ivec2( 0, 1 ), 0 ).rg, t11 = texelFetch( texture6, b2 + ivec2( 1, 1 ), 0 ).rg;
	vec4 d4 = vec4( t00.x, t10.x, t01.x, t11.x );
	// lightColor[2].z = 2: the second value of a texel is the share of it that its caster covers (the caster's
	// edge runs through the texel, with something farther behind). What lies behind is shadowed by that share,
	// and the blend below then passes one half where the edge is, to a fraction of a texel.
	// The value is packed (tools/shadow_raster.cpp): low 4 bits the share in fifteenths, high 12 bits how many depth
	// steps behind the edge the surface in the rest of the texel lies (4095: nothing there). The light that passes
	// the edge reaches that surface only; what lies deeper still has that surface in the way as well.
	vec4 g16 = floor( vec4( t00.y, t10.y, t01.y, t11.y ) * 65535.0 + 0.5 );
	bool packed = u_tw.lightColor[2].z > 1.5;
	vec4 c4 = packed ? min( mod( g16, 16.0 ) * ( 1.0 / 15.0 ), vec4( 1.0 ) ) : vec4( 1.0 );
	vec4 back = floor( g16 * ( 1.0 / 16.0 ) );
	vec4 r4 = vec4( ref ) + vec4( dot( slope, -f2 ), dot( slope, vec2( 1.0, 0.0 ) - f2 ), dot( slope, vec2( 0.0, 1.0 ) - f2 ), dot( slope, vec2( 1.0 ) - f2 ) );
	// an edge texel holds the depth of the caster's deepest sample in it, which can sit a third of a texel from
	// the centre: that much of the receiver's own slope is allowed there, so the caster never shades itself
	r4 -= step( c4, vec4( 0.999 ) ) * ( 0.36 * ( abs( slope.x ) + abs( slope.y ) ) );
	vec4 passes = vec4( 1.0 ) - c4;
	if ( packed ) {
		vec4 limit = d4 + back * ( 1.0 / 65535.0 ) + vec4( behindMargin + 0.5 * ( abs( slope.x ) + abs( slope.y ) ) );
		passes *= max( vec4( lessThanEqual( r4, limit ) ), step( vec4( 4094.5 ), back ) );
	}
	vec4 l4 = max( vec4( greaterThanEqual( d4, r4 ) ), passes );
	minDepth = min( min( d4.x, d4.y ), min( d4.z, d4.w ) );
	return mix( mix( l4.x, l4.y, f2.x ), mix( l4.z, l4.w, f2.x ), f2.y );
}

// The same test for one texel of the finer map, r: the receiver plane's depth at that texel's centre. A texel's answer
// depends only on the texel and that plane, so lookups that overlap can share it (the soft blend in sun_visibility).
float sun_fine_texel( ivec2 t, float r, vec2 slope, float behindMargin, out float d ) {
	vec2 tx = texelFetch( texture6, t, 0 ).rg;
	d = tx.x;
	float g16 = floor( tx.y * 65535.0 + 0.5 );
	bool packed = u_tw.lightColor[2].z > 1.5;
	float c = packed ? min( mod( g16, 16.0 ) * ( 1.0 / 15.0 ), 1.0 ) : 1.0;
	float back = floor( g16 * ( 1.0 / 16.0 ) );
	r -= step( c, 0.999 ) * ( 0.36 * ( abs( slope.x ) + abs( slope.y ) ) );
	float passes = 1.0 - c;
	if ( packed ) {
		float limit = d + back * ( 1.0 / 65535.0 ) + behindMargin + 0.5 * ( abs( slope.x ) + abs( slope.y ) );
		passes *= max( ( r <= limit ) ? 1.0 : 0.0, step( 4094.5, back ) );
	}
	return max( ( d >= r ) ? 1.0 : 0.0, passes );
}

float sun_visibility() {
	float strength = min( u_entity.modelMatrix[3].z, 1.0 );
	if ( strength <= 0.0 )
		return 1.0;
	// The finer map of the central area: the same sun-space axes and depth, lightColor[1].z texels per main texel from
	// (lightColor[1].xy) on. Thin casters (balusters, railings, lamp posts) exist only there. One bilinear lookup of
	// four comparisons, sharpened to the width the source's sun gives.
	// (not for a placement drawn with a coarse mesh, instance flag 128: the finer map holds the full-detail
	// surface, which a coarse dome or roof lies below in patches; tr_tworld.cpp, r_tworldShadowFineLod)
	bool coarseMesh = frag_coarse > 0.5;
	if ( u_entity.directedLight.a > 0.5 && !coarseMesh ) {
		vec4 sp2 = vec4( frag_world, 1.0 );
		vec3 sh2 = vec3( dot( u_entity.modelMatrix[0], sp2 ), dot( u_entity.modelMatrix[1], sp2 ), dot( u_entity.modelMatrix[2], sp2 ) );
		vec2 uv2 = ( sh2.xy - u_tw.lightColor[1].xy ) * u_tw.lightColor[1].z - 0.5;
		if ( uv2.x >= 1.0 && uv2.y >= 1.0 && uv2.x <= u_tw.lightColor[2].x - 3.0 && uv2.y <= u_tw.lightColor[2].y - 3.0 ) {
			ivec2 b2 = ivec2( floor( uv2 ) );
			vec2 f2 = fract( uv2 );
			// The receiver is not moved along its normal here (the main map's two texels of offset would put every
			// shadow on the ground a hand's width nearer to what casts it). Instead each of the four texels is compared
			// with the depth the receiver's own plane has at that texel's centre: the plane is known from the surface.
			float texels = length( u_entity.modelMatrix[0].xyz ) * u_tw.lightColor[1].z;		// per unit
			float perUnit = length( u_entity.modelMatrix[2].xyz );								// depth per unit
			vec3 ng = cross( dFdx( frag_world ), dFdy( frag_world ) );
			float nl = dot( ng, u_entity.localLightOrigin.xyz );
			vec3 ngs = ng * ( ( nl < 0.0 ? -1.0 : 1.0 ) / max( length( ng ), 1e-12 ) );
			float nls = max( abs( nl ) / max( length( ng ), 1e-12 ), 0.12 );
			// depth per texel along each axis of the map, limited where the surface is nearly edge-on to the sun
			vec2 slope = vec2( dot( ngs, u_entity.modelMatrix[0].xyz ), dot( ngs, u_entity.modelMatrix[1].xyz ) ) / ( length( u_entity.modelMatrix[0].xyz ) * nls ) * ( perUnit / texels );
			// A texel that one surface fills holds that surface's depth at its centre, so a small margin is enough (one
			// unit: the depth steps are half a unit) and a shadow starts right at the foot of what casts it.
			float ref2 = sh2.z - u_entity.modelMatrix[3].y / ( 3.0 * u_tw.lightColor[1].z );
			float dmin;
			float behindMargin = 4.0 * perUnit;		// four units of depth
			float v = sun_fine_tap( b2, f2, ref2, slope, behindMargin, dmin );
			float v0 = v;		// the unsharpened centre lookup: the soft blend's middle tap below is this same lookup
			// The map holds who owns each texel's centre, so the shadow's edge is where this blend passes one half. The
			// blend itself is a ramp one texel wide; the edge is drawn as wide as it is in the source instead: the sun is
			// 0.58 degrees across, which is one hundredth of the way to whatever casts the shadow, and never narrower
			// than a pixel.
			float gap = max( sh2.z - dmin, 0.0 ) / perUnit;
			vec2 px = fwidth( frag_shadow.xy ) * u_tw.lightColor[1].z;
			float wide = clamp( max( max( px.x, px.y ), gap * 0.0101 * texels ), 0.05, 1.0 );
			v = clamp( ( v - 0.5 ) / wide + 0.5, 0.0, 1.0 );
			// Under something high (a tree's crown, a roof) that hundredth is several texels: the specks of sun that
			// pass between leaves are smaller than it and melt into an even half-light in the source. Nine lookups one
			// texel apart find what shades this spot and its nearest surroundings; the mean depth of those casters gives
			// the width, and the nine are blended over that width. Only the casters that are really there count: a
			// lamp post or a tree next to a balustrade does not soften the balustrade's shadow (taking the height from
			// the main map did that). The main map only saves the nine lookups where nothing can change: open ground
			// in full sun, and deep inside a shadow.
			ivec2 bc = ivec2( floor( frag_shadow.xy - 0.5 ) );
			vec4 dm4 = vec4( texelFetch( texture2, bc, 0 ).r, texelFetch( texture2, bc + ivec2( 1, 0 ), 0 ).r,
							 texelFetch( texture2, bc + ivec2( 0, 1 ), 0 ).r, texelFetch( texture2, bc + ivec2( 1, 1 ), 0 ).r );
			float refc = frag_shadow.z - u_entity.modelMatrix[3].y;
			float dmNear = min( min( dm4.x, dm4.y ), min( dm4.z, dm4.w ) );
			bool open = v >= 1.0 && dmNear >= refc;
			bool deep = v <= 0.0 && max( max( dm4.x, dm4.y ), max( dm4.z, dm4.w ) ) < refc;
			// and where nothing near is high enough above this spot for its edge to be a texel wide (balusters,
			// benches, kerbs): the single sharp lookup above is the answer
			bool low = max( refc - dmNear, 0.0 ) / perUnit * 0.0101 * texels <= 1.0 && gap * 0.0101 * texels <= 1.0;
			if ( !open && !deep && !low ) {
				float tv[9];
				float occ = 0.0, occN = 0.0;
				// the nine 2x2 lookups one texel apart cover a 4x4 block: each texel is tested once (16 reads, not 36)
				float lt[16], dt[16];
				for ( int j = 0; j < 4; j++ ) {
					for ( int i = 0; i < 4; i++ )
						lt[j * 4 + i] = sun_fine_texel( b2 + ivec2( i - 1, j - 1 ), ref2 + dot( slope, vec2( float( i - 1 ), float( j - 1 ) ) - f2 ), slope, behindMargin, dt[j * 4 + i] );
				}
				for ( int k = 0; k < 9; k++ ) {
					int q = ( k / 3 ) * 4 + k % 3;
					float dk = dmin;
					if ( k == 4 )
						tv[k] = v0;
					else {
						tv[k] = mix( mix( lt[q], lt[q + 1], f2.x ), mix( lt[q + 4], lt[q + 5], f2.x ), f2.y );
						dk = min( min( dt[q], dt[q + 1] ), min( dt[q + 4], dt[q + 5] ) );
					}
					if ( tv[k] < 0.999 ) { occ += dk; occN += 1.0; }
				}
				if ( occN > 0.0 ) {
					float pen = max( sh2.z - occ / occN, 0.0 ) / perUnit * 0.0101 * texels;		// the sun's width there, in texels
					if ( pen > 1.0 ) {
						float ws = clamp( ( pen - 1.0 ) * 0.5, 0.0, 1.0 );		// the side lookups count fully from three texels on
						float wc = ws * ws;
						float soft = ( tv[4] + ws * ( tv[1] + tv[3] + tv[5] + tv[7] ) + wc * ( tv[0] + tv[2] + tv[6] + tv[8] ) ) / ( 1.0 + 4.0 * ws + 4.0 * wc );
						v = mix( v, soft, clamp( ( pen - 1.0 ) * 2.0, 0.0, 1.0 ) );
					}
				}
			}
			return 1.0 - strength * ( 1.0 - v );
		}
	}
	ivec2 size = textureSize( texture2, 0 );
	if ( u_entity.modelMatrix[3].w > 0.5 )
		size.y = int( u_entity.modelMatrix[3].w + 0.5 );		// the lamp rows below the sun map are not sun
	vec2 uv = frag_shadow.xy - 0.5;
	if ( uv.x < 1.0 || uv.y < 1.0 || uv.x > float( size.x ) - 3.0 || uv.y > float( size.y ) - 3.0 )
		return 1.0;										// outside the baked region
	ivec2 base = ivec2( floor( uv ) );
	vec2 f = fract( uv );
	float ref = frag_shadow.z - u_entity.modelMatrix[3].y;
	vec4 wx = vec4( 1.0 - f.x, 1.0, 1.0, f.x );
	vec4 wy = vec4( 1.0 - f.y, 1.0, 1.0, f.y );
	float lit = 0.0;
	for ( int j = 0; j < 4; j++ ) {
		for ( int i = 0; i < 4; i++ ) {
			float d = texelFetch( texture2, base + ivec2( i - 1, j - 1 ), 0 ).r;
			lit += ( ref <= d ) ? wx[i] * wy[j] : 0.0;
		}
	}
	return 1.0 - strength * ( 1.0 - lit / 9.0 );
}

layout(location = 18) in vec4 frag_gi;		// rgb: baked sky and bounce light (source units), a > 0.5: source light

layout(location = 0) out vec4 out_color;

// The source scene's view transform (Blender "AgX", look None, exposure 0), measured on a ramp and on random colours
// pushed through the scene's own display settings (tools/audit_agx_probe.py): an inset matrix, one curve over
// log2 of each channel (-12.5 .. 4.1, a degree-8 fit), an outset matrix in linear light. Against Blender itself:
// 0.9 / 255 on greys, 1.2 / 255 on colours of moderate saturation.
vec3 agx( vec3 c ) {
	const mat3 inset = mat3( 0.701989, 0.083298, 0.067865, 0.198952, 0.808587, 0.139768, 0.077342, 0.095611, 0.770925 );
	const mat3 outset = mat3( 1.398845, -0.073589, -0.096968, -0.225354, 1.084129, -0.160073, -0.136791, 0.000204, 1.281611 );
	vec3 v = max( inset * c, vec3( 1e-10 ) );
	vec3 t = clamp( ( log2( v ) - ( -12.5000 ) ) * ( 1.0 / 16.6000 ), 0.0, 1.0 );
	vec3 p = clamp( ( ( ( ( ( ( ( ( vec3( -257.069643 ) * t + 1028.28066 ) * t + -1644.30613 ) * t + 1341.89753 ) * t + -597.783529 ) * t + 147.009299 ) * t + -17.8990166 ) * t + 0.879824114 ) * t + -0.0101581229 ), 0.0, 1.0 );
	return pow( max( outset * pow( p, vec3( 2.2 ) ), vec3( 0.0 ) ), vec3( 1.0 / 2.2 ) );
}


// Share of the light that the glossy layer of the source's material model keeps from the diffuse layer (Blender's
// Principled BSDF, specular level 0.5): measured from Blender's diffuse colour pass on grey planes
// (tools/naboo/pipeline: audit notes, export/audit/diffcol_grid). Rows: sqrt( 1 - N.V ) from 0 to 0.96 in 9 steps;
// columns: roughness 0 to 1 in 9 steps. 0.04 looking straight at a surface, more at a glancing angle.
const float DIFFUSE_LOSS[81] = float[81]( 0.0400, 0.0400, 0.0399, 0.0392, 0.0372, 0.0330, 0.0268, 0.0200, 0.0138, 0.0401, 0.0401, 0.0401, 0.0395, 0.0376, 0.0334, 0.0271, 0.0203, 0.0141, 0.0403, 0.0403, 0.0403, 0.0398, 0.0379, 0.0337, 0.0275, 0.0206, 0.0145, 0.0421, 0.0422, 0.0423, 0.0420, 0.0399, 0.0353, 0.0288, 0.0218, 0.0155, 0.0472, 0.0473, 0.0476, 0.0471, 0.0442, 0.0385, 0.0311, 0.0238, 0.0172, 0.0600, 0.0601, 0.0604, 0.0585, 0.0529, 0.0445, 0.0354, 0.0272, 0.0199, 0.0998, 0.0997, 0.0978, 0.0883, 0.0732, 0.0577, 0.0443, 0.0339, 0.0252, 0.2154, 0.2129, 0.1958, 0.1544, 0.1140, 0.0836, 0.0619, 0.0471, 0.0358, 0.6356, 0.6053, 0.4929, 0.3912, 0.3175, 0.2668, 0.2503, 0.2322, 0.2140 );
float diffuse_loss( float ndv, float rough ) {
	float a = clamp( sqrt( max( 1.0 - ndv, 0.0 ) ) * ( 8.0 / 0.96 ), 0.0, 8.0 );
	float b = clamp( rough, 0.0, 1.0 ) * 8.0;
	int a0 = min( int( a ), 7 ), b0 = min( int( b ), 7 );
	float fa = a - float( a0 ), fb = b - float( b0 );
	return mix( mix( DIFFUSE_LOSS[a0 * 9 + b0], DIFFUSE_LOSS[a0 * 9 + b0 + 1], fb ), mix( DIFFUSE_LOSS[a0 * 9 + 9 + b0], DIFFUSE_LOSS[a0 * 9 + 9 + b0 + 1], fb ), fa );
}

vec3 srgb_decode( vec3 c ) {
	return mix( c * ( 1.0 / 12.92 ), pow( ( c + 0.055 ) * ( 1.0 / 1.055 ), vec3( 2.4 ) ), step( vec3( 0.04045 ), c ) );
}

vec3 srgb_encode( vec3 c ) {
	return mix( c * 12.92, 1.055 * pow( max( c, vec3( 1e-8 ) ), vec3( 1.0 / 2.4 ) ) - 0.055, step( vec3( 0.0031308 ), c ) );
}

// WoW's terrain (tile code 250, maps/<name>.twterrain, tr_tworld.cpp TW_ReadWoWTerrain): the ground drawn as WoW and the
// wow.export map viewer draw it (mpv_terrain_full.fragment): per map chunk up to eight tiling ground textures, each
// repeated chunk_uv * ( 8 / layer scale ), weighted by the chunk's alpha maps (layer 0 = 1 - the others) and WoW's height
// blend (each texture's height times its height scale plus its height offset; the most prominent layer wins, the others
// fade over one unit), times the vertex colour (MCCV) x 2 (frag_wvl). The second UV set holds the chunk's place:
// 2 * column + u, 2 * row + v. texture1 = the tile's chunk table (per chunk and layer its ground material, then per
// material its atlas cell, texture size, layer scale, height scale and offset), texture4 = the tile's alpha maps (64 x 64
// per chunk, RGBA = layers 1-4, layers 5-7 in a second half), texture3 = the map's ground texture atlas (cells with
// wrapped borders of max( 64, size / 4 ) texels at every mip level, rgb colour, a height). Filtered lookups are limited
// to half a border, and where a pixel covers more than half a texel of the baked tile texture (texture0) that bake takes
// over, as WoW's far terrain.
vec3 wow_terrain( vec3 bake ) {
	vec2 uv = frag_tex_coord2;
	vec2 dx = dFdx( uv ), dy = dFdy( uv );
	float bakeTexels = float( textureSize( texture0, 0 ).x ) * ( 1.0 / 16.0 );		// per chunk
	float foot = sqrt( max( length( dx ) * length( dy ), 1e-12 ) ) * bakeTexels;
	float far = smoothstep( 0.5, 1.0, foot );
	if ( far >= 1.0 )
		return bake;
	vec2 cc = floor( uv * 0.5 );
	vec2 cuv = clamp( uv - cc * 2.0, vec2( 0.0 ), vec2( 1.0 ) );
	ivec2 ci = ivec2( cc );

	// alpha maps: clamped to the chunk's own 64 x 64 texels, as the viewer's clamp-to-edge does
	vec2 asz = vec2( textureSize( texture4, 0 ) );
	vec2 at = cc * 64.0 + clamp( cuv * 64.0, vec2( 0.5 ), vec2( 63.5 ) );
	vec4 a0 = texture( texture4, at / asz );
	vec4 a1 = ( asz.x > 1536.0 ) ? texture( texture4, ( at + vec2( 1024.0, 0.0 ) ) / asz ) : vec4( 0.0 );
	float al[8] = float[8]( 1.0, a0.r, a0.g, a0.b, a0.a, a1.r, a1.g, a1.b );

	vec2 atlasSize = vec2( textureSize( texture3, 0 ) );
	float pct[8];
	vec3 col[8];
	int mat[8];
	int n = 0;
	for ( int i = 0; i < 8; i++ ) {
		mat[i] = int( texelFetch( texture1, ivec2( ci.x * 8 + i, ci.y ), 0 ).r * 255.0 + 0.5 );
		if ( mat[i] == 255 )
			break;
		n = i + 1;
	}
	if ( n == 0 )
		return bake;
	float asum = 0.0;
	for ( int i = 1; i < 8; i++ )
		asum += ( i < n ) ? al[i] : 0.0;
	float mx = 0.0;
	for ( int i = 0; i < 8; i++ ) {
		float w = ( i == 0 ) ? 1.0 - clamp( asum, 0.0, 1.0 ) : ( ( i < n ) ? al[i] : 0.0 );
		pct[i] = 0.0;
		col[i] = vec3( 0.0 );
		if ( w <= 0.0 )
			continue;		// (a layer of no weight adds nothing: not sampled)
		int t0 = mat[i] * 2;
		vec4 p0 = floor( texelFetch( texture1, ivec2( t0 & 127, 16 + ( t0 >> 7 ) ), 0 ) * 255.0 + 0.5 );
		vec4 p1 = floor( texelFetch( texture1, ivec2( ( t0 + 1 ) & 127, 16 + ( ( t0 + 1 ) >> 7 ) ), 0 ) * 255.0 + 0.5 );
		float S = exp2( p0.b );
		float rep = 8.0 / exp2( p0.a );
		float g = max( 64.0, S * 0.25 );
		vec2 org = p0.rg * 128.0 + g;
		vec2 tc = cuv * rep;
		vec2 gx = dx * ( rep * S ), gy = dy * ( rep * S );		// texels per pixel
		float lim = 0.5 * g;
		float lgx = length( gx ), lgy = length( gy );
		if ( lgx > lim ) gx *= lim / lgx;
		if ( lgy > lim ) gy *= lim / lgy;
		vec4 s = textureGrad( texture3, ( org + fract( tc ) * S ) / atlasSize, gx / atlasSize, gy / atlasSize );
		float hs = ( p1.r + p1.g * 256.0 - 32768.0 ) * ( 1.0 / 1024.0 );
		float ho = ( p1.b + p1.a * 256.0 - 32768.0 ) * ( 1.0 / 1024.0 );
		pct[i] = w * ( s.a * hs + ho );
		col[i] = s.rgb;
		mx = max( mx, pct[i] );
	}
	float psum = 0.0;
	for ( int i = 0; i < 8; i++ ) {
		pct[i] *= 1.0 - clamp( mx - pct[i], 0.0, 1.0 );
		psum += pct[i];
	}
	vec3 c = vec3( 0.0 );
	for ( int i = 0; i < 8; i++ )
		c += col[i] * ( psum > 0.0 ? pct[i] / psum : pct[i] );
	c *= frag_wvl.rgb;		// MCCV x 2
	// the atlas reached the GPU unscaled (.dds): the engine's texture light curve, as the bake got it on upload
	c = pow( min( c * u_entity.localViewOrigin.x, vec3( 1.0 ) ), vec3( u_entity.localViewOrigin.y ) ) * u_entity.localViewOrigin.z;
	return mix( c, bake, far );
}

layout (constant_id = 0) const int alpha_test_func = 0;
layout (constant_id = 1) const float alpha_test_value = 0.0;

void main() {
	vec4 base = texture( texture0, frag_tex_coord );

	if ( alpha_test_func == 1 ) {
		if ( base.a == alpha_test_value ) discard;
	} else if ( alpha_test_func == 2 ) {
		if ( base.a >= alpha_test_value ) discard;
	} else if ( alpha_test_func == 3 ) {
		if ( base.a < alpha_test_value ) discard;
	}

	float groundSmooth = -1.0;
	bool groundPack = frag_tile.y > 253.5 && frag_tile.y < 254.5;
	bool layered = frag_tile.y > 252.5 && frag_tile.y < 253.5;
	vec3 layerAlb = vec3( 0.0 );
	if ( layered ) {
		vec3 Nw = normalize( frag_normal );
		vec2 uvm = ( u_layer.flags.z > 0.5 ) ? frag_tex_coord2 : frag_tex_coord;
		vec2 uv0 = vec2( uvm.x, 1.0 - uvm.y ) * u_layer.uvPre.xy + u_layer.uvPre.zw;
		vec3 pm = frag_world * u_tw.eye.w + vec3( u_tw.skyHorizon.a, u_tw.spare.w, u_layer.misc2.w );		// source metres
		float gs = u_layer.tint.a;
		float ga = texture( texture4, vec2( pm.x * gs, 1.0 + pm.z * gs ) ).g;
		float gb = texture( texture4, vec2( -pm.y * gs, 1.0 + pm.z * gs ) ).g;
		float g = clamp( mix( ga, gb, clamp( ( abs( Nw.x ) - u_layer.grungeMul.a ) * u_layer.edge.a, 0.0, 1.0 ) ) * ( 1.0 - Nw.z * Nw.z ), 0.0, 1.0 );
		vec2 ruv = uv0 * u_layer.rockST.xy + u_layer.rockST.zw;
		vec4 rk = texture( texture3, vec2( ruv.x, 1.0 - ruv.y ) );
		vec3 stone = ( u_layer.flags.x > 0.5 ? srgb_decode( rk.rgb ) : rk.rgb ) * u_layer.tint.rgb;
		vec3 G = mix( stone, stone * u_layer.grungeMul.rgb, g );
		vec4 mk = texture( texture1, vec2( uv0.x, 1.0 - uv0.y ) );
		float ma = ( u_layer.misc.z < 0.0 ) ? mk.a : u_layer.misc.z;
		float mb = ( u_layer.misc.w < 0.0 ) ? mk.b : u_layer.misc.w;
		vec3 a = mix( G + u_layer.edge.rgb, mix( u_layer.cavity.rgb, G, mb ), ma );
		float smk = ( u_layer.misc2.x < 0.0 ) ? ( u_layer.misc2.y < 0.5 ? mk.r : u_layer.misc2.y < 1.5 ? mk.g : u_layer.misc2.y < 2.5 ? mk.b : mk.a ) : u_layer.misc2.x;
		float sm = rk.a * smk;
		if ( u_layer.cavity.a > 0.0 ) {
			vec2 duv = uv0 * u_layer.dirtST.xy + u_layer.dirtST.zw;
			vec4 dt = texture( texture0, vec2( duv.x, 1.0 - duv.y ) );
			float d = clamp( clamp( ( 1.0 - clamp( dt.a * u_layer.dirtTint.a, 0.0, 1.0 ) ) * Nw.z * u_layer.misc.x + u_layer.misc.y, 0.0, 1.0 ) * u_layer.cavity.a, 0.0, 1.0 );
			a = mix( a, ( u_layer.flags.y > 0.5 ? srgb_decode( dt.rgb ) : dt.rgb ) * u_layer.dirtTint.rgb, d );
			sm = mix( sm, dt.a, d );
		}
		sm = mix( sm, sm * u_layer.misc2.z, g );
		layerAlb = max( a, vec3( 0.0 ) );
		base = vec4( srgb_encode( min( layerAlb, vec3( 1.0 ) ) ), clamp( sm, 0.0, 1.0 ) );
	} else if ( groundPack ) {
		vec2 guv = ( frag_world.xy * u_tw.eye.w + vec2( u_tw.skyHorizon.a, u_tw.spare.w ) ) * ( frag_tile.x / 256.0 );
		vec4 gt = texture( texture3, vec2( guv.x, 1.0 - guv.y ) );
		vec4 gw = texture( texture1, frag_tex_coord );
		base.rgb = clamp( base.rgb * ( 1.0 + dot( gw, gt * 2.0 - 1.0 ) ), vec3( 0.0 ), vec3( 1.0 ) );
		base.a = 1.0;
	} else if ( frag_tile.y > 254.5 ) {
		// source-scene metres: world units * metres per unit + the scene origin (skyHorizon.a, spare.w)
		vec2 guv = ( frag_world.xy * u_tw.eye.w + vec2( u_tw.skyHorizon.a, u_tw.spare.w ) ) * ( frag_tile.x / 256.0 );
		vec4 gt = texture( texture3, vec2( guv.x, 1.0 - guv.y ) );
		base.rgb = min( base.rgb * mix( vec3( 1.0 ), gt.rgb * 2.0, base.a ), vec3( 1.0 ) );
		groundSmooth = gt.a * base.a;
		base.a = 1.0;
	} else if ( frag_tile.y > 251.5 && frag_tile.y < 252.5 ) {
		// mask on its own UV set (the base texture) x everything else, baked over frag_tile.x units of the other set
		vec2 ruv = vec2( frag_tex_coord2.x, frag_tex_coord2.y - 1.0 ) / frag_tile.x + vec2( 0.0, 1.0 );
		vec4 rt = texture( texture3, ruv );
		base = vec4( srgb_encode( min( srgb_decode( base.rgb ) * srgb_decode( rt.rgb ), vec3( 1.0 ) ) ), rt.a );
	} else if ( frag_tile.y > 250.5 && frag_tile.y < 251.5 ) {
		// WoW's effect cards (maps/<name>.twfx, tr_tworld.cpp R_LoadTWorldWoWFx), as the map viewer's mpv_m2 draws them
		// plus WoW's texture scrolling: Combiners_Mod_Mod t1 x t2, Mod_Mod2x 2 x t1 x t2 (alpha too), the second
		// texture (tile slot) on the second UV set or the first; Diffuse_EdgeFade: alpha x ( N.V )^2
		int md = int( frag_tile.x + 0.5 );
		float t = frag_anim.y;
		vec4 c = texture( texture0, frag_tex_coord + t * frag_fx.xy );
		if ( ( md & 8 ) != 0 ) {
			vec2 uv2 = ( ( md & 16 ) != 0 ) ? frag_tex_coord2 : frag_tex_coord;
			c *= texture( texture3, uv2 + t * frag_fx.zw );
			if ( ( md & 3 ) == 2 )
				c *= 2.0;
		}
		if ( ( md & 4 ) != 0 )
			c.a *= frag_fade;
		base = vec4( min( c.rgb, vec3( 1.0 ) ), clamp( c.a, 0.0, 1.0 ) );
	} else if ( frag_tile.y > 249.5 && frag_tile.y < 250.5 ) {
		base = vec4( wow_terrain( base.rgb ), 1.0 );
	} else if ( frag_tile.x > 0.5 ) {
		base.rgb = min( base.rgb * texture( texture3, frag_tex_coord * frag_tile ).rgb * 2.0, vec3( 1.0 ) );
	}

	// The engine brightens uncompressed textures on upload (intensity, and gamma / overbright when the
	// display cannot do it). Pre-compressed textures skip that step, so the same curve is applied here.
	if ( frag_texapply > 0.5 && !layered ) {
		base.rgb = pow( min( base.rgb * u_entity.localViewOrigin.x, vec3( 1.0 ) ), vec3( u_entity.localViewOrigin.y ) ) * u_entity.localViewOrigin.z;
	}

	if ( frag_detail > 0.0 ) {
		base.rgb *= texture( texture1, frag_tex_coord * frag_detail ).rgb * 2.0;
	}

	// WoW lighting (maps/<name>.twlight, lightColor[3].a = -1): static surfaces, vegetation, cloth and billboards; water,
	// foam, glow and window panes keep their own shading
	bool wow = u_tw.lightColor[3].a < -0.5;
	bool wowLit = wow && ( frag_anim.x < 0.5 || ( frag_anim.x > 1.5 && frag_anim.x < 3.5 ) || ( frag_anim.x > 5.5 && frag_anim.x < 6.5 ) );
	if ( frag_gi.a < -0.5 )
		wowLit = true;		// a material that takes no light, on any map: the branch below draws it as it is
	bool pbr = u_tw.spare.x > 0.0 && ( frag_anim.x < 0.5 || frag_anim.x > 5.5 ) && !wowLit;		// 6 = billboard: shaded like a static surface

	// Leaves that let light through (material flag 16, tools/set_leaf_translucency.py): the source mixes 30 % of a
	// translucent layer into its canopies, backdrop trees, ground leaves, twigs and grass. A leaf seen against the
	// sun shows 30 % of the sunlight on its far side, a leaf lit from the viewer's side 70 %.
	// The flags arrive in the fraction of the animation type (0.125, and 0.25 for a normal map the source reads as sRGB).
	int matBits = int( fract( frag_anim.x + 0.005 ) * 16.0 + 0.5 );		// sixteenths: 1 clear glass, 2 leaves, 4 skewed normal map
	float transl = ( matBits & 2 ) != 0 ? 0.3 : 0.0;
	bool skewedNormals = ( matBits & 4 ) != 0;
	bool clearGlass = ( matBits & 1 ) != 0;
	// a surface that faces away from the sun is in its own shadow: no need to look the shadow map up
	float vis = ( dot( frag_normal, u_entity.localLightOrigin.xyz ) > 0.0 || frag_anim.x > 0.5 || transl > 0.0 ) ? sun_visibility() : 0.0;
	// The classic light (and the lamps by the geometric normal) only for surfaces off the physically based path: a
	// PBR surface computes its own light below and overwrote all of this (same picture, less work per pixel)
	vec3 lamps = vec3( 0.0 ), lit = vec3( 0.0 );
	vec4 color = vec4( 0.0, 0.0, 0.0, base.a * frag_color.a );
	if ( !pbr && !wowLit ) {
		lamps = local_lights( normalize( frag_normal ) ) + baked_lamps( normalize( frag_normal ) );
		if ( u_tw.lightPos[0].z > 1.5 && ( frag_lamps.x > 0.5 ) )
			lamps += vec3( 4.0, 0.0, 0.0 );
		lit = frag_color.rgb + frag_sun * vis + frag_tint * lamps;
		color.rgb = base.rgb * lit;
	}
	// Source light: linear light in the source scene's units (baked sky and bounce, the source sun where the shadow map
	// lets it through), the texture decoded to linear, the scene's own tone curve at the end. The lamps keep their
	// tuned strength: the older model's light to the power 2.2 is 2.25 times the source units (shaded ground matches).
	bool srcLight = frag_gi.a > 0.5 && !wow;
	vec3 sunSrc = u_tw.lightPos[3].xyz * clamp( dot( normalize( frag_normal ), u_entity.localLightOrigin.xyz ), 0.0, 1.0 );
	if ( transl > 0.0 ) {
		// two-sided leaf: the side the viewer sees, and the light that comes through from the other side
		float sgl = dot( normalize( frag_normal ), u_entity.localLightOrigin.xyz );
		if ( dot( frag_normal, u_tw.eye.xyz - frag_world ) < 0.0 )
			sgl = -sgl;
		sunSrc = u_tw.lightPos[3].xyz * ( ( 1.0 - transl ) * max( sgl, 0.0 ) + transl * max( -sgl, 0.0 ) );
	}
	// Swaying leaves are shaded by their card's normal here, not by their normal map. Where the source reads that
	// map as sRGB (bush leaves) every normal leans about 55 degrees and the surface keeps 0.69 of the sunlight on
	// average over the directions a card can have (the same share the bake takes off its sky and bounce light).
	if ( skewedNormals && frag_anim.x > 1.5 && frag_anim.x < 2.5 )
		sunSrc *= 0.69;
	// surface colour and light as numbers, for the comparison views (r_tworldView)
	vec3 albLin = layered ? layerAlb : srgb_decode( min( base.rgb * frag_tint, vec3( 1.0 ) ) );
	vec3 dbgNR = vec3( 0.0 );	// comparison view 4: N.V, roughness, share of the diffuse layer kept
	float diffKeep = 1.0;		// what the glossy layer leaves of the diffuse layer (source light, physically based path)
	float viewMetal = 0.0;		// the surface's metal share, for the colour-only comparison view
	vec3 lightLin = vec3( 0.0 );
	if ( !pbr && !wowLit ) {
		lightLin = frag_gi.rgb + sunSrc * vis + pow( max( lamps, vec3( 1e-5 ) ), vec3( 2.2 ) ) * ( 1.0 / 2.25 );
		if ( srcLight )
			color.rgb = agx( albLin * lightLin );
	}

	if ( pbr ) {
		float rough = 0.85, metal = 0.0;
		int flags = 0;
		if ( frag_ref > 0.5 ) {
			float fl = floor( frag_ref / 65536.0 );
			float rest = frag_ref - fl * 65536.0;
			float mc = floor( rest / 256.0 );
			rough = ( rest - mc * 256.0 ) / 255.0;
			metal = mc / 255.0;
			flags = int( fl + 0.5 );
		}
		vec3 Ng = normalize( frag_normal );
		vec3 V = normalize( u_tw.eye.xyz - frag_world );
		if ( dot( Ng, V ) < 0.0 )
			Ng = -Ng;								// two-sided materials
		vec3 N = Ng;
		if ( frag_detail < 0.0 ) {
			vec2 nuv = frag_tex_coord2 * ( -frag_detail );		// the normal map's own UV set
			vec4 nt = texture( texture1, nuv );
			vec2 xy = nt.rg * 2.0 - 1.0;
			float z = sqrt( max( 1.0 - dot( xy, xy ), 0.0 ) );
			vec3 dp1 = dFdx( frag_world ), dp2 = dFdy( frag_world );
			vec2 d1 = dFdx( nuv ), d2 = dFdy( nuv );
			vec3 dp2p = cross( dp2, Ng ), dp1p = cross( Ng, dp1 );
			vec3 T = dp2p * d1.x + dp1p * d2.x;
			vec3 B = dp2p * d1.y + dp1p * d2.y;
			float im = inversesqrt( max( max( dot( T, T ), dot( B, B ) ), 1e-20 ) );
			N = normalize( T * ( xy.x * im ) + B * ( xy.y * im ) + Ng * z );
			if ( ( flags & 2 ) != 0 )		metal = nt.a;
			else if ( ( flags & 4 ) != 0 )	metal = nt.b;
		}
		if ( ( flags & 1 ) != 0 || layered )
			rough = clamp( 1.0 - base.a, 0.06, 1.0 );		// the base texture's alpha is smoothness
		if ( groundSmooth >= 0.0 )
			rough = mix( 0.85, 1.0 - groundSmooth, 0.8 );		// the tiling layer's alpha is its smoothness
		if ( ( flags & 8 ) != 0 )
			rough *= rough;									// materials whose source squares the roughness (palace interior)
		rough = clamp( rough, 0.06, 1.0 );

		vec3 L = u_entity.localLightOrigin.xyz;
		float ndl = max( dot( N, L ), 0.0 );
		float ndv = max( dot( N, V ), 0.001 );
		vec3 H = normalize( L + V );
		float ndh = max( dot( N, H ), 0.0 ), vdh = max( dot( V, H ), 0.0 );

		// source light: the texture decoded the way the source decodes it (the display curve, not a plain power)
		vec3 albedo = srcLight ? albLin : pow( min( base.rgb * frag_tint, vec3( 1.0 ) ), vec3( 2.2 ) );
		float enc = smoothstep( 0.80, 0.97, frag_amb );		// interior lighting: see tworld.vert
		float ambShare = mix( 1.0, u_tw.lightColor[0].a, enc ) * frag_ao;
		vec3 ambL = u_entity.ambientLight.rgb * ( 1.7 * ambShare ) * mix( vec3( 1.0 ), vec3( 1.22, 1.0, 0.80 ), enc );
		vec3 sunL = u_entity.directedLight.rgb * ( 1.2 * ( 1.0 - enc ) );
		// the classic path's light, split into its ambient and sun parts in linear terms: a rough non-metal ends up
		// exactly as bright as there
		// the same sky / ground hemisphere as the vertex shader, here with the normal map's normal
		float sunBump = 1.0;
		vec3 sunThrough = vec3( 0.0 );
		vec3 Eamb, Esun;
		if ( !srcLight ) {
			float hemi = mix( 0.5, 1.15, N.z * 0.5 + 0.5 ) * ( 0.92 + 0.08 * dot( N, L ) );
			vec3 ambF = ambL * hemi * ( N.z > 0.0 ? mix( vec3( 1.11, 1.0, 0.93 ), vec3( 1.0 ), N.z ) : mix( vec3( 1.11, 1.0, 0.93 ), vec3( 1.15, 1.0, 0.89 ), -N.z ) );		// as the vertex shader
			Eamb = pow( ambF, vec3( 2.2 ) );
			Esun = pow( ambF + sunL * ( ndl * vis ), vec3( 2.2 ) ) - Eamb;
		} else {
			// the baked light belongs to the geometric normal: follow the normal map by the facing factor's ratio
			Eamb = frag_gi.rgb * ( mix( 0.5, 1.15, N.z * 0.5 + 0.5 ) / mix( 0.5, 1.15, Ng.z * 0.5 + 0.5 ) );
			Esun = u_tw.lightPos[3].xyz * ( ndl * vis );
			// The source render damps the diffuse sunlight on texels that the normal map tilts towards the sun (Cycles'
			// bump shadowing term, so a lit bump never looks brighter than its geometry allows at a grazing sun):
			// g = Ng.L / ( N.L * Ng.N ), factor -g^3 + g^2 + g below 1. The glossy part is not damped there either.
			// leaves: the glossy and diffuse layers keep 1 - transl, the rest is the light from the far side
			sunThrough = u_tw.lightPos[3].xyz * ( max( -dot( N, L ), 0.0 ) * vis * transl );
			Esun *= 1.0 - transl;
			float bd = ndl * dot( Ng, N );
			if ( bd > 1e-4 ) {
				float g = clamp( dot( Ng, L ) / bd, 0.0, 1.0 );
				sunBump = g + g * g * ( 1.0 - g );
			}
		}

		vec3 F0 = mix( vec3( 0.04 ), albedo, metal );
		float a2 = rough * rough; a2 *= a2;
		float dd = ndh * ndh * ( a2 - 1.0 ) + 1.0;
		float D = a2 / ( 3.14159265 * dd * dd );
		float k = ( rough + 1.0 ); k = k * k * 0.125;
		float G = ( ndl / ( ndl * ( 1.0 - k ) + k ) ) * ( ndv / ( ndv * ( 1.0 - k ) + k ) );
		vec3 F = F0 + ( 1.0 - F0 ) * pow( 1.0 - vdh, 5.0 );
		vec3 specSun = ( D * G / max( 4.0 * ndl * ndv, 0.001 ) ) * F * Esun * ( 1.0 / 3.14159265 );
		specSun = min( specSun, vec3( 4.0 ) );

		vec3 R = reflect( -V, N );
		vec3 specAmb = vec3( 0.0 );
		bool srcSky = srcLight && u_tw.lightPos[1].z > 0.0;		// the source's own sky below replaces this reflection
		if ( !srcSky ) {
			vec3 skyc = ( R.z > 0.0 ) ? mix( u_tw.skyHorizon.rgb, u_tw.skyZenith.rgb, pow( R.z, 0.5 ) ) : u_tw.skyHorizon.rgb * mix( 1.0, 0.35, clamp( -R.z * 4.0, 0.0, 1.0 ) );
			vec3 env = pow( skyc * ( 0.7 * ambShare ), vec3( 2.2 ) );		// enclosed placements do not mirror the sky
			// ... they mirror a room instead: warm walls with a broad band of window light on two opposite sides, which
			// gives polished columns and floors the streaks of light the source's interiors show
			if ( enc > 0.0 ) {
				float az = atan( R.y, R.x );
				float win = smoothstep( 0.45 - 0.35 * rough, 0.98, cos( az * 2.0 + 0.6 ) ) * smoothstep( -0.15, 0.1, R.z ) * ( 1.0 - smoothstep( 0.55, 0.85, R.z ) );
				vec3 room = vec3( 0.20, 0.15, 0.11 ) + vec3( 0.95, 0.86, 0.72 ) * win;
				env = mix( env, pow( room, vec3( 2.2 ) ) * ( 0.35 + u_tw.lightColor[0].a ), enc );
			}
			vec3 Fr = F0 + ( max( vec3( 1.0 - rough ), F0 ) - F0 ) * pow( 1.0 - ndv, 5.0 );
			specAmb = env * Fr * mix( ( 1.0 - rough ) * ( 1.0 - rough ), ( 1.0 - rough ) * 0.4, enc );		// rough surfaces show no sky reflection
		}

		// a mirror-smooth metal shows only reflections; a rough one scatters the light around it, which here is the
		// same light a non-metal receives, tinted by the metal's colour (without this, rough metals came out black)
		vec3 kd = vec3( 1.0 - metal * ( 1.0 - rough ) * ( 1.0 - rough ) );
		vec3 lampN = local_lights( N ) + baked_lamps( N );
		if ( u_tw.lightPos[0].z > 1.5 && frag_lamps.x > 0.5 )
			lampN += vec3( 4.0, 0.0, 0.0 );		// lamp debug view 2
		if ( srcLight ) {
			// the source's material model: the glossy layer's share of the light is missing from the diffuse layer
			diffKeep = 1.0 - ( 1.0 - metal ) * diffuse_loss( ndv, rough );
			dbgNR = vec3( ndv, rough, diffKeep );
			kd *= diffKeep;
			if ( u_tw.lightPos[1].z > 0.0 ) {
				// The source's own sky, by height above the horizon, in the baked light's units: a mirror shows it as
				// bright as it is. (The older model below showed about a fifth of it, which left poles, chains of bulbs
				// and domes dark where the source has them shining.)
				float up = clamp( R.z, 0.0, 1.0 ), mz = u_tw.lightPos[1].z;
				vec3 Lsky = ( up < mz ) ? mix( u_tw.lightColor[0].rgb, u_tw.lightPos[2].xyz, up / mz )
					: mix( u_tw.lightPos[2].xyz, u_tw.lightColor[3].rgb, ( up - mz ) / ( 1.0 - mz ) );
				// near and below the horizon, and where the baked light says the sky is hidden, the surroundings instead:
				// in a town a level line of sight ends on a building or a tree, so the sky only counts from a little above
				// the horizon. Surfaces of middling colour under the light this surface itself gets (a lamp pole seen
				// level measures 111, 110, 114 in the source and 114, 124, 134 with the sky down to the horizon).
				vec3 Lsur = ( Eamb + u_tw.lightPos[3].xyz * 0.3 ) * 0.45;
				vec3 Lr = mix( Lsur, Lsky, smoothstep( 0.0, 0.3, R.z ) * clamp( frag_gi.g * 2.5, 0.0, 1.0 ) );
				// a rough surface gathers its reflection from half the world, which is the light it receives
				Lr = mix( Lr, Eamb, rough * rough );
				// how much of it a surface of this roughness sends to the eye at this angle (the usual two-term fit)
				vec4 er = rough * vec4( -1.0, -0.0275, -0.572, 0.022 ) + vec4( 1.0, 0.0425, 1.04, -0.04 );
				float a004 = min( er.x * er.x, exp2( -9.28 * ndv ) ) * er.x + er.y;
				vec2 eab = vec2( -1.04, 1.04 ) * a004 + er.zw;
				vec3 Fe = F0 * eab.x + eab.y;
				Fe *= 1.0 + F0 * ( 1.0 / max( eab.x + eab.y, 0.05 ) - 1.0 );		// light that bounces between the facets
				specAmb = Lr * Fe;
				// and a metal has no diffuse layer in the source's material model
				kd = vec3( 1.0 - metal ) * diffKeep;
				viewMetal = metal;
			} else {
				// reflections of the sky in the older model's units, dimmed where the baked light says the sky is hidden
				specAmb *= clamp( frag_gi.g * 2.5, 0.0, 1.0 ) * ( 1.0 / 2.25 );
			}
			lightLin = Eamb + Esun * sunBump + sunThrough + pow( max( lampN, vec3( 1e-5 ) ), vec3( 2.2 ) ) * ( 1.0 / 2.25 );
			vec3 lin = kd * albedo * lightLin + specSun + specAmb;
			color.rgb = agx( lin );
		} else {
			vec3 lin = kd * albedo * ( Eamb + Esun * sunBump + pow( max( lampN, vec3( 1e-5 ) ), vec3( 2.2 ) ) ) + specSun + specAmb;
			color.rgb = pow( lin, vec3( 1.0 / 2.2 ) );
		}
	}

	// WoW lighting: the wow.export map viewer's formula (mpv_light.inc.glsl, calc_exterior_light) in display values, no
	// tone curve:  colour = texture x ( ambient(N) + direct x max( N.L, 0 ) ), ambient(N) = sky-facing ambient x max( Nz, 0 )
	// + horizon x ( 1 - |Nz| ) + ground x max( -Nz, 0 ). On top: the baked sun shadow on the direct part, and the
	// ambient part scaled by the baked AO (.tao) or, with a .tgi, by the baked light relative to an open upward
	// surface's (sky that reaches the surface + bounce light: the light the viewer adds as its precomputed light
	// without counting the sky twice). The normal is used as it is, as the viewer does (no flip for back faces).
	if ( wowLit ) {
		if ( frag_gi.a < -0.5 ) {
			color.rgb = base.rgb * frag_tint * ( wow ? u_tw.lightPos[0].w : 1.0 );		// a material that takes no light
		} else {
			// WoW's own light, as the client computes it (WebWowViewerCpp commonLightFunctions calcLight /
			// applyAndMixAmbients): the hemisphere of sky / horizon / ground ambient, each plus the surface's precomputed
			// light (WMO vertex light), times 0.7 .. 1.1 by how much the surface faces the sun (0.9 facing away), plus
			// the direct light. Interior WMO groups instead: their WMO's ambient colour plus the precomputed light,
			// with the client's default interior light direction for the same factor and no direct light; mixed by how
			// much the vertex is lit from outside. On top: the baked sun shadow on the direct part, and the baked
			// occlusion (.tao / .tgi) on the ambient part.
			vec3 N = normalize( frag_normal );
			float nz = clamp( N.z, -1.0, 1.0 );
			vec3 P = frag_wvl.rgb * ( 0.5 * u_tw.lightPos[1].w );		// frag_wvl holds 2 x MOCV / 255; lightPos[1].w = r_tworldWoWVertexLight
			if ( frag_tile.y > 249.5 && frag_tile.y < 250.5 )
				P = vec3( 0.0 );		// WoW terrain: frag_wvl is its vertex colour, already in the surface colour
			vec3 amb = ( u_entity.ambientLight.rgb + P ) * max( nz, 0.0 ) + ( u_tw.lightPos[2].xyz + P ) * ( 1.0 - abs( nz ) ) + ( u_tw.lightPos[3].xyz + P ) * max( -nz, 0.0 );
			float ndl = max( dot( N, u_entity.localLightOrigin.xyz ), 0.0 );
			amb *= mix( 0.7, 1.1, 0.5 + 0.5 * ndl );
			// (interior: the client's default interior sun, towards it ( 0.308, 0.308, 0.9 ) in WoW axes = ( 0.308, -0.308, 0.9 ) here)
			float ndlI = max( dot( N, vec3( 0.31751, -0.31751, 0.92776 ) ), 0.0 );
			vec3 ambI = ( frag_lamps.xyz + P ) * mix( 0.7, 1.1, 0.5 + 0.5 * ndlI );
			float ext = frag_wvl.a;
			vec3 occ = vec3( frag_ao );
			if ( frag_gi.a > 0.5 && u_tw.lightColor[3].g > 0.0 )
				occ = mix( vec3( 1.0 ), clamp( frag_gi.rgb / u_tw.lightColor[3].rgb, vec3( 0.0 ), vec3( 1.0 ) ), u_tw.lightPos[1].z );
			if ( frag_tile.y > 249.5 && frag_tile.y < 250.5 && u_tw.spare.z < 0.0 )
				occ = mix( vec3( 1.0 ), occ, -u_tw.spare.z - 1.0 );		// WoW terrain: r_tworldWoWTerrainAO of it (WoW's ground has none)
			lit = mix( ambI, amb, ext ) * occ + u_entity.directedLight.rgb * ( ndl * vis * ext );
			color.rgb = base.rgb * frag_tint * lit;
		}
	}

	if ( frag_anim.x > 0.5 && frag_anim.x < 1.5 ) {
		float t = frag_anim.y;
		vec2 pm = frag_world.xy * u_tw.eye.w;			// metres
		vec3 n1 = texture( texture1, ( pm + t * vec2( 0.40, 0.15 ) ) * ( 0.35 / 8.0 ) ).rgb;
		vec3 n2 = texture( texture1, ( pm + t * vec2( -0.25, 0.30 ) ) * ( 1.30 / 8.0 ) ).rgb;
		vec2 grad = ( ( n1.gb - 0.5 ) * 0.35 + ( n2.gb - 0.5 ) * 1.30 ) / 0.08;	// height change per metre
		vec3 N = normalize( vec3( -grad * u_tw.skyZenith.a, 1.0 ) );
		vec3 V = normalize( u_tw.eye.xyz - frag_world );
		float F = 0.02 + 0.98 * pow( 1.0 - max( dot( N, V ), 0.0 ), 5.0 );
		vec3 R = reflect( -V, N );
		vec3 sky = mix( u_tw.skyHorizon.rgb, u_tw.skyZenith.rgb, pow( clamp( R.z, 0.0, 1.0 ), 0.5 ) );
		float glint = pow( max( dot( R, u_entity.localLightOrigin.xyz ), 0.0 ), 1500.0 ) * 3.0 * vis;
		if ( wow ) {
			// WoW lighting: WoW's liquid (the map viewer's mpv_liquid, the client's liquid colour): the texture holds the
			// light zone's close river / ocean colour plus the liquid texture (wow.export JATWorldBuilder.liquid_material),
			// lit like a flat, upward surface with WoW's light, at the material's opacity (0.7); plus the sun's glint on
			// the ripples. (The tworld water below ignores the texture and showed its light alone: white with WoW's light.)
			float ndlW = max( u_entity.localLightOrigin.z, 0.0 );
			vec3 litW = u_entity.ambientLight.rgb * mix( 0.7, 1.1, 0.5 + 0.5 * ndlW ) + u_entity.directedLight.rgb * ( ndlW * vis );
			color.rgb = base.rgb * frag_tint * litW + u_entity.directedLight.rgb * glint;
			color.a = base.a * frag_color.a;
		} else {
			color.rgb = lit * ( 1.0 - F ) + sky * ( F * 0.7 ) + u_entity.directedLight.rgb * glint;	// 0.7: part of what a real surface would mirror is buildings, not sky
			color.a = mix( frag_color.a, 1.0, F );
		}
	} else if ( frag_anim.x > 4.5 && frag_anim.x < 5.5 ) {
		color = vec4( frag_tint * base.a, 1.0 );
		// fixtures the source leaves switched off in daylight (opacity value 0.5): lit only where the sky is occluded
		if ( frag_color.a < 0.75 )
			color.rgb *= smoothstep( 0.35, 0.65, frag_amb );
		// solid lamp glass and candles (opacity value 0.78): an opaque surface with its own light, brighter where
		// the emission mask is and where the sky is occluded; never darker than a dim, unlit lamp
		if ( frag_color.a > 0.75 && frag_color.a < 0.82 )
			color.rgb = frag_tint * mix( 0.42, 1.0, base.a ) * mix( 0.55, 1.0, smoothstep( 0.35, 0.65, frag_amb ) );
	} else if ( frag_anim.x > 3.5 && frag_anim.x < 4.5 ) {
		float t = frag_anim.y;
		vec2 uv = vec2( frag_tex_coord.x, 1.0 - frag_tex_coord.y );		// the source's UV space (V up)
		vec2 c1 = uv * vec2( 1.50, 0.50 ) + t * vec2( -0.012, 0.06 );
		vec2 c2 = uv * vec2( 1.25, 0.25 ) + t * vec2( 0.006, 0.12 );
		vec2 c3 = uv * vec2( 0.80, 0.20 ) + t * vec2( 0.012, 0.12 );
		float a = ( texture( texture0, vec2( c1.x, 1.0 - c1.y ) ).r + texture( texture0, vec2( c2.x, 1.0 - c2.y ) ).r )
				* texture( texture0, vec2( c3.x, 1.0 - c3.y ) ).b;
		if ( frag_ref > 0.5 ) {
			vec2 c4 = uv * vec2( 0.50, 0.05 ) + t * vec2( 0.0024, 0.012 );
			a *= texture( texture1, vec2( c4.x, 1.0 - c4.y ) ).g;
		}
		a = clamp( a * frag_fade * 0.75, 0.0, 1.0 );
		color = vec4( lit + vec3( 0.25, 0.28, 0.30 ) * a, a );
	}

	// window panes (animation type 7): seen from an enclosed place they show the daylight outside, as the
	// source's interior renders do; from outside they stay dark glass. lightColor[1].a = how enclosed the viewer is.
	if ( frag_anim.x > 6.5 ) {
		float w = u_tw.lightColor[1].a * smoothstep( 0.25, 0.5, frag_amb );
		vec3 day = min( mix( u_tw.skyHorizon.rgb, u_tw.skyZenith.rgb, 0.25 ) * 1.25 + vec3( 0.08 ), vec3( 1.0 ) );
		color = mix( color, vec4( day, 1.0 ), w );
	}

	// comparison views: the surface colour alone (display-encoded), or the light alone as sqrt( light / 4 )
	bool cmpView = u_tw.lightColor[3].a > 1.5 && srcLight && ( frag_anim.x < 0.5 || ( frag_anim.x > 1.5 && frag_anim.x < 3.5 ) || frag_anim.x > 5.5 );		// swaying leaves and cloth too
	if ( cmpView )
		color.rgb = ( u_tw.lightColor[3].a < 2.5 ) ? srgb_encode( min( albLin * ( diffKeep * ( 1.0 - viewMetal ) * ( 1.0 - transl ) ), vec3( 1.0 ) ) ) : ( u_tw.lightColor[3].a < 3.5 ) ? sqrt( min( lightLin * 0.25, vec3( 1.0 ) ) ) : ( u_tw.lightColor[3].a < 4.5 ) ? vec3( fract( gl_FragCoord.x / 256.0 ) ) : dbgNR;

	// Clear glass (vehicle and boat windows, table tops; material flag 64): in the source a pane of transmission 1 and
	// roughness 0.05, colour 0.9 0.95 0.95. It mirrors the sky by the angle it is seen at (4 % head-on, everything
	// at a grazing angle) and lets the rest through, tinted: the pane's own colour is the mirrored sky, its opacity
	// the mirrored share plus what the tint takes.
	if ( clearGlass && u_tw.lightColor[3].a < 1.5 ) {
		vec3 Vg = normalize( u_tw.eye.xyz - frag_world );
		vec3 Ngl = normalize( frag_normal );
		if ( dot( Ngl, Vg ) < 0.0 )
			Ngl = -Ngl;
		float Fg = 0.04 + 0.96 * pow( 1.0 - max( dot( Ngl, Vg ), 0.0 ), 5.0 );
		vec3 Rg = reflect( -Vg, Ngl );
		vec3 skg = ( Rg.z > 0.0 ) ? mix( u_tw.skyHorizon.rgb, u_tw.skyZenith.rgb, pow( Rg.z, 0.5 ) ) : u_tw.skyHorizon.rgb * mix( 1.0, 0.35, clamp( -Rg.z * 4.0, 0.0, 1.0 ) );
		float ag = Fg + ( 1.0 - Fg ) * 0.067;
		color = vec4( skg * ( Fg / ag ), ag );
	}

	// distance haze towards the sky's horizon colour, as the source's height fog greys the far city and hills. The
	// source's fog fills a box (maps/<name>.tfog): with |spare.x| - 1 = its half size in metres (centred on the scene
	// origin), only the part of the view ray inside it counts, so the far mountain backdrops keep their painted detail
	if ( u_tw.spare.z > 0.0 && !cmpView ) {
		float hazeLen = distance( u_tw.eye.xyz, frag_world );
		float boxH = abs( u_tw.spare.x ) - 1.0;
		if ( boxH > 0.5 ) {
			vec2 org = vec2( u_tw.skyHorizon.a, u_tw.spare.w );
			vec2 pm = frag_world.xy * u_tw.eye.w + org;			// source metres
			// most of what is drawn lies inside the box (the city): the whole distance counts there, and only points
			// beyond it (the far backdrops) pay for the ray test (the eye is inside: the box spans the playable map).
			// Measured on/off in one session (31 bots, 1080p): -0.04 .. +0.12 % of the cooked world's GPU time.
			if ( max( abs( pm.x ), abs( pm.y ) ) > boxH ) {
				vec2 e = u_tw.eye.xy * u_tw.eye.w + org;
				vec2 dv = pm - e + 1e-3;
				vec2 t0 = ( -boxH - e ) / dv, t1 = ( boxH - e ) / dv;
				vec2 tn = min( t0, t1 ), tf = max( t0, t1 );
				hazeLen *= clamp( min( min( tf.x, tf.y ), 1.0 ) - max( max( tn.x, tn.y ), 0.0 ), 0.0, 1.0 );
			}
		}
		float clear = exp( -hazeLen * u_tw.spare.z );
		if ( frag_anim.x > 4.5 && frag_anim.x < 5.5 )
			color.rgb *= clear;							// additive glow: fades out
		else
			color.rgb = mix( u_tw.skyHorizon.rgb, color.rgb, clear );
	}

	// WoW lighting's fog (maps/<name>.twlight "fog"): linear from start to end (game units) towards its colour; additive
	// glows fade out instead
	// WoW's weather fog (a negative end: minus its density per game unit): WoW's exponential fog from the start
	if ( wow && ( u_tw.lightPos[3].w > u_tw.lightPos[2].w || u_tw.lightPos[3].w < 0.0 ) ) {
		float d = distance( u_tw.eye.xyz, frag_world );
		float fz = ( u_tw.lightPos[3].w < 0.0 )
			? 1.0 - exp( max( d - u_tw.lightPos[2].w, 0.0 ) * u_tw.lightPos[3].w )
			: clamp( ( d - u_tw.lightPos[2].w ) / ( u_tw.lightPos[3].w - u_tw.lightPos[2].w ), 0.0, 1.0 );
		if ( frag_anim.x > 4.5 && frag_anim.x < 5.5 )
			color.rgb *= 1.0 - fz;
		else
			color.rgb = mix( color.rgb, u_tw.lightColor[0].rgb, fz );
	}

	// debugging aid (r_tworldShadows 2 / 3): the stored map depth / the receiver depth as repeating grey bands
	if ( u_entity.modelMatrix[3].z >= 1.5 ) {
		float v = ( u_entity.modelMatrix[3].z >= 2.5 ) ? frag_shadow.z : texelFetch( texture2, ivec2( floor( frag_shadow.xy ) ), 0 ).r;
		color = vec4( vec3( fract( v * 64.0 ) ), 1.0 );
	}

	out_color = color;
}
