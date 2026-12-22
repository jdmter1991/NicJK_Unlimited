// Stock campaign order. Only the UI and campaign game module consume this list.
#ifndef NICJK_CAMPAIGN_MAPS_H
#define NICJK_CAMPAIGN_MAPS_H
typedef struct { const char *map, *title; } campaignMap_t;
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
#endif
