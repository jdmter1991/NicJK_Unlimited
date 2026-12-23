// Stock campaigns shared by the UI and both game modules.
#ifndef NICJK_CAMPAIGN_MAPS_H
#define NICJK_CAMPAIGN_MAPS_H
typedef struct { const char *map, *title; } campaignMap_t;
static const campaignMap_t academyMaps[] = {
	{ "yavin1", "Arrival on Yavin 4" },
	{ "yavin1b", "Jungle Approach" },
	{ "academy1", "Academy Welcome" },
	{ "yavin2", "Training Grounds" },
	{ "t1_sour", "Tatooine - Mercenaries" },
	{ "t1_surprise", "Tatooine - Droid Recovery" },
	{ "t1_fatal", "Bakura" },
	{ "t1_danger", "Blenjeel" },
	{ "t1_rail", "Corellia" },
	{ "t1_inter", "Interdiction" },
	{ "academy2", "Hoth Briefing" },
	{ "hoth2", "Hoth Wasteland" },
	{ "hoth3", "Echo Base" },
	{ "academy3", "Saber Training" },
	{ "t2_rancor", "Nar Kreeta" },
	{ "t2_trip", "Zonju V" },
	{ "t2_wedge", "Kril'dor" },
	{ "t2_rogue", "Coruscant" },
	{ "t2_dpred", "Dosuun" },
	{ "academy4", "Vjun Briefing" },
	{ "vjun1", "Vjun Approach" },
	{ "vjun2", "Bast Castle" },
	{ "vjun3", "Castle Summit" },
	{ "academy5", "Saber Construction" },
	{ "t3_rift", "Chandrila" },
	{ "t3_stamp", "Tanaab" },
	{ "t3_hevil", "Yalara" },
	{ "t3_byss", "Byss" },
	{ "t3_bounty", "Ord Mantell" },
	{ "academy6", "Taspir Briefing" },
	{ "taspir1", "Taspir Approach" },
	{ "taspir2", "Taspir Facility" },
	{ "kor1", "Korriban" },
	{ "kor2", "Tomb of Ragnos" },
};

static const campaignMap_t outcastMaps[] = {
	{ "kejim_post", "Kejim Outpost" },
	{ "kejim_base", "Kejim Base" },
	{ "artus_mine", "Artus Mine" },
	{ "artus_detention", "Artus Detention" },
	{ "artus_topside", "Artus Topside" },
	{ "valley", "Valley of the Jedi" },
	{ "yavin_temple", "Yavin Temple" },
	{ "yavin_trial", "Yavin Trial" },
	{ "ns_streets", "Nar Shaddaa Streets" },
	{ "ns_hideout", "Nar Shaddaa Hideout" },
	{ "ns_starpad", "Nar Shaddaa Starpad" },
	{ "bespin_undercity", "Bespin Undercity" },
	{ "bespin_streets", "Bespin Streets" },
	{ "bespin_platform", "Bespin Platform" },
	{ "cairn_bay", "Cairn Bay" },
	{ "cairn_assembly", "Cairn Assembly" },
	{ "cairn_reactor", "Cairn Reactor" },
	{ "cairn_dock1", "Cairn Dock" },
	{ "doom_comm", "Doomgiver Communications" },
	{ "doom_detention", "Doomgiver Detention" },
	{ "doom_shields", "Doomgiver Shields" },
	{ "yavin_swamp", "Yavin Swamp" },
	{ "yavin_canyon", "Yavin Canyon" },
	{ "yavin_courtyard", "Yavin Courtyard" },
	{ "yavin_final", "Yavin Finale" },
};

#if defined(_GAME) || defined(_CGAME)
// Shared by game and cgame. Pickups, the mission menu, movement prediction
// and the ammo meter must see the same capacities before the first snapshot.
static qboolean BG_ConfigureCampaignAmmo( int gametype, const char *map ) {
	// Only the entries that differ in Academy's ext_data/weapons.dat.
	static const struct { int ammo, capacity; } limits[] = {
		{ AMMO_METAL_BOLTS, 400 }, { AMMO_ROCKETS, 10 }, { AMMO_EMPLACED, 999 },
		{ AMMO_TRIPMINE, 5 }, { AMMO_DETPACK, 5 }
	};
	static int original[ARRAY_LEN( limits )];
	static qboolean active;
	qboolean academy = qfalse;

	if ( gametype == GT_SINGLE_PLAYER && map && *map ) {
		// CG_ParseServerinfo prefixes rawmapname with "maps/".
		if ( !Q_stricmpn( map, "maps/", 5 ) ) map += 5;
		for ( int i = 0; i < ARRAY_LEN( academyMaps ); ++i ) {
			if ( !Q_stricmp( map, academyMaps[i].map ) ) {
				academy = qtrue;
				break;
			}
		}
	}
	// A module can survive a map restart. Keep its original limits, including
	// any custom MP values, and restore them when leaving the campaign.
	for ( int i = 0; i < ARRAY_LEN( limits ); ++i ) {
		const int slot = limits[i].ammo;
		if ( academy ) {
			if ( !active ) original[i] = ammoData[slot].max;
			ammoData[slot].max = limits[i].capacity;
		} else if ( active ) {
			ammoData[slot].max = original[i];
		}
	}
	active = academy;
	return academy;
}
#endif
#endif
