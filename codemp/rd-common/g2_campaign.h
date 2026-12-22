// Campaign animation banks are per Ghoul2 instance. Changing the shared GLM
// would also animate every other actor wearing that model, including the player.
#pragma once

static bool G2_SelectCampaignGLA( CGhoul2Info *g, bool cinematic )
{
	if ( cinematic == (g->mCampaignGLA != 0) )
		return true;

	qhandle_t handle = 0;
	if ( cinematic )
	{
		char map[MAX_QPATH], file[MAX_QPATH];
		if ( ri.Cvar_VariableIntegerValue( "sv_running" ) || !tr.world )
			ri.Cvar_VariableStringBuffer( "mapname", map, sizeof( map ) );
		else
			Q_strncpyz( map, tr.world->baseName, sizeof( map ) );
		const char *base = COM_SkipPath( map );
		Com_sprintf( file, sizeof( file ), "models/players/_humanoid_%s/_humanoid_%s.gla", base, base );
		handle = RE_RegisterServerModel( file );
		if ( !handle )
			return false;
		const model_t *model = R_GetModelByHandle( handle );
		if ( !model || model->type != MOD_MDXA )
			return false;
		const mdxaHeader_t *bank = CAMPAIGN_GLA_HEADER( model );
		if ( !bank || bank->numBones != g->aHeader->numBones )
			return false;
		// Slots, bolts and surface weights use bone numbers, not names.
		const mdxaSkelOffsets_t *a = (const mdxaSkelOffsets_t *)(g->aHeader + 1);
		const mdxaSkelOffsets_t *b = (const mdxaSkelOffsets_t *)(bank + 1);
		for ( int i = 0; i < bank->numBones; ++i )
		{
			const mdxaSkel_t *src = (const mdxaSkel_t *)((const byte *)a + a->offsets[i]);
			const mdxaSkel_t *dst = (const mdxaSkel_t *)((const byte *)b + b->offsets[i]);
			if ( src->parent != dst->parent || Q_stricmp( src->name, dst->name ) )
				return false;
		}
	}

	// A frame number (including a blend source) belongs to one bank only.
	// Keep bolt and angle overrides and invalidate the skeleton and pointer caches.
	for ( auto &bone : g->mBlist )
		bone.flags &= ~BONE_ANIM_TOTAL;
	g->mCampaignGLA = handle;
	g->currentAnimModelSize = 0;
	g->mValid = false;
	g->mSkelFrameNum = 0;
	return G2_SetupModelPointers( g ) != qfalse;
}
#undef CAMPAIGN_GLA_HEADER

