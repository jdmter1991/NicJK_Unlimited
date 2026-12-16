// NicJK: the Ahsoka (cg_SFXSabers 7) motion trail - the game's saberBlur trail made over in the Ahsoka colours:
// <colour>_glow = the game's blurglow in the Ahsoka glow colour (the ahsoka_<colour>_glow peak, at full strength),
// <colour>_core = the game's blurcore in the Ahsoka blade's inner white (ahsoka_<colour>_blade). The rgb one takes
// the custom colour from the vertex colour, as the game's trail does.

gfx/effects/sabers/ahsokatrail_red
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_red_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_red_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_orange
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_orange_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_orange_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_yellow
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_yellow_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_yellow_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_green
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_green_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_green_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_blue
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_blue_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_blue_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_purple
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_purple_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen identity
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_purple_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}

gfx/effects/sabers/ahsokatrail_rgb
{
	nopicmip
	notc
	cull	twosided
	{
		clampmap gfx/effects/sabers/ahsokatrail_rgb_glow
		blendFunc GL_ONE GL_ONE
		glow
		rgbGen vertex
	}
	{
		clampmap gfx/effects/sabers/ahsokatrail_rgb_core
		blendFunc GL_ONE GL_ONE
		rgbGen identity
	}
}
