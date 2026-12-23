#pragma once
// ui_expforce.h - NicJK: the expanded Force powers in the options (newmenu_tab4.menu)

#include "ui_shared.h"

void		UI_ExpForce_Script( const char *what );			// uiScript expforce <what>
int			UI_ExpForce_Count( void );						// FEEDER_EXPFORCE
const char	*UI_ExpForce_Text( int index, int column );
void		UI_ExpForce_Select( int index );
void		UI_ExpForce_DrawDetail( const rectDef_t *rect, float scale, vec4_t color, int font );	// UI_EXPFORCE_DETAIL
