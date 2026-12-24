// NicJK: the tabs over the portraits of the character menus. They show the models by the skeleton they move with; the sorting
// is in codemp/ui/ui_modelstyle.c, which also explains the numbers. Each tab is there twice: to be clicked, and lit up while it is
// chosen. MODEL_STYLE_X, MODEL_STYLE_Y: where the row begins.

#define MODEL_STYLE_TAB( number, id, label, xoff, w, about ) \
		itemDef \
		{ \
			name			id \
			style			WINDOW_STYLE_EMPTY \
			type			ITEM_TYPE_BUTTON \
			text			label \
			descText		about \
			rect			$evalint( MODEL_STYLE_X + xoff ) MODEL_STYLE_Y w 14 \
			textalign		ITEM_ALIGN_CENTER \
			textalignx		$evalint( w / 2 ) \
			textaligny		-1 \
			font			2 \
			textscale		.6 \
			forecolor		.615 .615 .956 1 \
			cvarTest		"ui_modelStyle" \
			hideCvar		{ number } \
			visible			1 \
			action \
			{ \
				play		"sound/interface/button1.wav" ; \
				uiScript	modelStyle number \
			} \
			mouseEnter		{ setitemcolor id forecolor 1 1 1 1 } \
			mouseExit		{ setitemcolor id forecolor .615 .615 .956 1 } \
		} \
		itemDef \
		{ \
			name			modelstyle_lit \
			style			WINDOW_STYLE_EMPTY \
			text			label \
			rect			$evalint( MODEL_STYLE_X + xoff ) MODEL_STYLE_Y w 14 \
			textalign		ITEM_ALIGN_CENTER \
			textalignx		$evalint( w / 2 ) \
			textaligny		-1 \
			font			2 \
			textscale		.6 \
			forecolor		1 .682 0 1 \
			cvarTest		"ui_modelStyle" \
			showCvar		{ number } \
			visible			1 \
			decoration \
		}

MODEL_STYLE_TAB( "0", modelstyle_all, "ALL", 0, 24, "Player models of all kinds" )
MODEL_STYLE_TAB( "1", modelstyle_ja, "JA", 24, 22, "Models with Jedi Academy's skeleton and moves" )
MODEL_STYLE_TAB( "2", modelstyle_rots, "ROTS", 46, 36, "Revenge of the Sith: original fighters, ported models and the Jedi Academy versions" )
MODEL_STYLE_TAB( "3", modelstyle_swtor, "SWTOR", 82, 42, "Models with SWTOR's moves" )
MODEL_STYLE_TAB( "4", modelstyle_wow, "WOW", 124, 34, "Models with World of Warcraft's moves" )
MODEL_STYLE_TAB( "5", modelstyle_other, "OTHER", 158, 42, "Droids, animals, vehicles" )
