// NicJK campaign. Shared by the game and the listen server's menu-time
// loader so a malformed state is rejected before changing the map.
// GPLv2, see LICENSE.txt.
#pragma once

// V1 used profile sabers. V2 adds the academy rewards to the numeric payload.
#define CAMPAIGN_SAVE_VERSION 2
#define CAMPAIGN_SINGLE_STYLES ((1<<SS_FAST) | (1<<SS_MEDIUM) | (1<<SS_STRONG))
typedef struct {
	int known, style;
	int hilt[2], color[2]; // 0/0 for the original profile, otherwise stock hilt numbers
} campaignSaber_t;

static qboolean Campaign_ValidSaber( const campaignSaber_t *s ) {
	if ( !(s->known & (1 << SS_MEDIUM)) || (s->known & ~CAMPAIGN_SINGLE_STYLES) ) return qfalse;
	const qboolean dual = s->style == SS_DUAL ? qtrue : qfalse;
	const qboolean staff = s->style == SS_STAFF ? qtrue : qfalse;
	if ( !dual && !staff && (s->style < SS_FAST || s->style > SS_STRONG ||
		!(s->known & (1 << s->style))) ) return qfalse;
	if ( !s->hilt[0] ) {
		return !dual && !staff && !s->hilt[1] && !s->color[0] && !s->color[1] ? qtrue : qfalse;
	}
	if ( s->hilt[0] < 1 || s->hilt[0] > (staff ? 5 : 9) ||
		s->color[0] < SABER_ORANGE || s->color[0] > SABER_PURPLE ) return qfalse;
	if ( !dual ) return !s->hilt[1] && !s->color[1] ? qtrue : qfalse;
	return s->hilt[1] >= 1 && s->hilt[1] <= 9 && s->color[1] >= SABER_ORANGE && s->color[1] <= SABER_PURPLE ? qtrue : qfalse;
}

typedef struct {
	qboolean	valid;
	int			health, armor;
	int			weapons, weapon;
	int			holdables, holdable;
	int			forceKnown, forcePower;
	int			ammo[AMMO_MAX];
	int			forceLevel[NUM_FORCE_POWERS];
	campaignSaber_t saber;
} campaignLoadout_t;

// The wire format is the original decimal playersave with explicit counts.
// Read into a temporary structure so a rejected record cannot go live.
static qboolean Campaign_ReadInt( const char **text, int *out ) {
	const char *p = *text;
	int value = 0;
	const qboolean negative = *p == '-' ? qtrue : qfalse;
	if ( negative ) ++p;
	if ( *p < '0' || *p > '9' ) return qfalse;
	do {
		int digit = *p++ - '0';
		if ( value > ( 2147483647 - digit ) / 10 ) return qfalse;
		value = value * 10 + digit;
	} while ( *p >= '0' && *p <= '9' );
	if ( *p && ( *p != ' ' || !p[1] ) ) return qfalse;
	*text = *p ? p + 1 : p;
	*out = negative ? -value : value;
	return qtrue;
}

static qboolean Campaign_Parse( const char *s, campaignLoadout_t *out ) {
	campaignLoadout_t l;
	int version, count;
	memset( &l, 0, sizeof( l ) );
	if ( !Campaign_ReadInt( &s, &version ) || (version != 1 && version != CAMPAIGN_SAVE_VERSION)
		|| !Campaign_ReadInt( &s, &l.health ) || !Campaign_ReadInt( &s, &l.armor )
		|| !Campaign_ReadInt( &s, &l.weapons ) || !Campaign_ReadInt( &s, &l.weapon )
		|| !Campaign_ReadInt( &s, &l.holdables ) || !Campaign_ReadInt( &s, &l.holdable )
		|| !Campaign_ReadInt( &s, &l.forceKnown ) || !Campaign_ReadInt( &s, &l.forcePower )
		|| !Campaign_ReadInt( &s, &count ) || count != AMMO_MAX ) return qfalse;
	for ( int i = 0; i < AMMO_MAX; ++i )
		if ( !Campaign_ReadInt( &s, &l.ammo[i] ) ) return qfalse;
	if ( !Campaign_ReadInt( &s, &count ) || count != NUM_FORCE_POWERS ) return qfalse;
	for ( int i = 0; i < NUM_FORCE_POWERS; ++i )
		if ( !Campaign_ReadInt( &s, &l.forceLevel[i] ) ) return qfalse;
	if ( version == 2 ) {
		if ( !Campaign_ReadInt( &s, &l.saber.known ) || !Campaign_ReadInt( &s, &l.saber.style ) ||
			!Campaign_ReadInt( &s, &l.saber.hilt[0] ) || !Campaign_ReadInt( &s, &l.saber.color[0] ) ||
			!Campaign_ReadInt( &s, &l.saber.hilt[1] ) || !Campaign_ReadInt( &s, &l.saber.color[1] ) ||
			!Campaign_ValidSaber( &l.saber ) ) return qfalse;
	}
	if ( *s || l.health < 1 || l.health > 999 ) return qfalse;
	l.valid = qtrue;
	*out = l;
	return qtrue;
}
