//----------------------------------------------------------------------------------------------
//
//  newmenuext.h
//
//  Shared constants and item macros for the split newmenu implementation.
//  Include this before newmenuconfig.h in menu files: config uses the base layout constants here,
//  and a few helper macros here intentionally expand config-defined hide helpers later.
//
//  Usage notes / banana peels:
//  - Keep geometry derived from the screen/menu/padding/count constants instead of hard-coding
//    rects in the menu files.
//  - HEADER_* names describe the top layout region. MENU_CHROME_GROUP is the shared item group
//    that shows/hides the repeated frame, title, tab buttons, and other menu chrome.
//  - Each page body currently has 24 row slots. Adding more visible rows to a page means adding
//    more row geometry here or changing the paging/layout strategy.
//  - Do not nest $evalint. Put arithmetic in *_EXPR macros, reference other *_EXPR macros inside
//    that arithmetic, then expose exactly one final $evalint(...) value or rect component.
//  - Multi-line macros are fragile: every continued line needs a trailing backslash, and command
//    fragments that expand inside action blocks should keep their semicolons.
//  - Empty placeholder macros are not safe here: this preprocessor treats an empty define
//    expansion as a failed token read. ACT_NONE is deliberately a script semicolon, and itemDef
//    "no extra tokens" cases use separate helper macros instead of passing an empty argument.
//  - Use menu show/hide commands directly. "uiScript show" is not a valid uiScript command.
//  - show/hide only search the menu running the script. A popup can't hide items in the tab
//    underneath it.
//  - Menu scripts are cut off at 2048 characters once parsed, with no warning. Keep onOpen and
//    action blocks short.
//
//----------------------------------------------------------------------------------------------
#ifndef NEWMENU_EXT_H
#define NEWMENU_EXT_H

// Base screen, menu, and font constants.
#define SCREEN_HEIGHT 480
#define SCREEN_WIDTH 640
#define MAX_CHARS 26

#define FONT_SMALL 1
#define FONT_MEDIUM 2
#define FONT_LARGE 3
#define FONT_SMALL2 4

#define MENU_WIDTH 600
#define MENU_X_EXPR (15)
#define MENU_X $evalint(MENU_X_EXPR)
#define MENU_Y 20
#define MENU_HEIGHT 415

// The look is the one of Jedi Academy's own windows in the game (ingame_setup.menu): its frame, the
// title on a blue bar, golden buttons on the left whose chosen one is white, rows with the value
// behind the name and a blue bar under the mouse.
#define WINDOW_SHADER "gfx/menus/menu_box_ingame"
#define WINDOW_RECT 0 0 615 415
#define BAR_SHADER "gfx/menus/menu_blendbox"
#define NAV_SHADER "gfx/menus/menu_blendbox2"
#define TITLE_RECT 20 4 560 26
#define TITLE_TEXT_X 280

// Shared item groups.
#define MENU_CHROME_GROUP menu_chrome

// Title.
#define HEADER_TITLE "NicJK Options"

// Shared colors: those of Jedi Academy's menus.
#define COL_TITLE .549 .854 1 1
#define COL_BUTTON 1 .682 0 1
#define COL_BUTTON_CHOSEN 1 1 1 1
#define COL_ROW .615 .615 .956 1
#define COL_DISABLED .5 .5 .5 1
#define COL_DESC_TEXT 1 .682 0 .8
#define COL_APPLY 1 0 0 1
#define COL_LIST_BACK 0 0 0 .4
#define COL_LIST_BORDER .265 .435 .612 1
#define COL_LIST_CHOSEN .25 .464 .578 .5
#define COL_BLACK 0.01 0.01 0.01 1
#define COL_NONE 0 0 0 0
#define COL_WHITE 1 1 1 1

// Header and body text styling.
#define HEADER_FONT 3
#define HEADER_FONT_SIZE 0.9
#define HEADER_FONT_STYLE 3
#define MENU_TAB_FONT_SIZE 0.85
#define PAGE_BUTTON_FONT_SIZE 0.65

#define BODY_FONT 4
#define BODY_FONT_SIZE 0.75

#define BODY_ELEMENT_HEIGHT 15
#define BODY_PADDING 5

// Hover description text placement.
#define DESC_TEXT_X_EXPR (MENU_X_EXPR + 300)
#define DESC_TEXT_Y_EXPR (MENU_Y + MENU_HEIGHT - 28)
#define DESC_TEXT_X $evalint(DESC_TEXT_X_EXPR)
#define DESC_TEXT_Y $evalint(DESC_TEXT_Y_EXPR)
#define DESC_TEXT_SCALE 0.8

#define INVISIBLE 0
#define VISIBLE 1

// The buttons on the left: the tabs, under them the pages of this one.
#define NAV_X 20
#define NAV_W 150
#define NAV_TEXT_X 145
#define TAB_BUTTON_HEIGHT 28
#define TAB_BUTTON_TEXT_Y 4
#define PAGE_BUTTON_HEIGHT 24
#define PAGE_BUTTON_TEXT_Y 5
#define TAB_TOP_Y_EXPR (38)
#define PAGE_TOP_Y_EXPR (166)
#define APPLY_CHANGES_RECT NAV_X 316 NAV_W TAB_BUTTON_HEIGHT
#define EXIT_RECT NAV_X 368 NAV_W TAB_BUTTON_HEIGHT

#define BODY_TOP_Y_EXPR (34)
#define BODY_TOP_Y $evalint(BODY_TOP_Y_EXPR)

// Body row positions.
#define BODY_ROW_1_Y_EXPR  ((1-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_2_Y_EXPR  ((2-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_3_Y_EXPR  ((3-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_4_Y_EXPR  ((4-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_5_Y_EXPR  ((5-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_6_Y_EXPR  ((6-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_7_Y_EXPR  ((7-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_8_Y_EXPR  ((8-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_9_Y_EXPR  ((9-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_10_Y_EXPR ((10-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_11_Y_EXPR ((11-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_12_Y_EXPR ((12-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_13_Y_EXPR ((13-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_14_Y_EXPR ((14-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_15_Y_EXPR ((15-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_16_Y_EXPR ((16-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_17_Y_EXPR ((17-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_18_Y_EXPR ((18-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_19_Y_EXPR ((19-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_20_Y_EXPR ((20-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_21_Y_EXPR ((21-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_22_Y_EXPR ((22-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_23_Y_EXPR ((23-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)
#define BODY_ROW_24_Y_EXPR ((24-1) * BODY_ELEMENT_HEIGHT + BODY_TOP_Y_EXPR)

#define BODY_ROW_1_Y $evalint(BODY_ROW_1_Y_EXPR)
#define BODY_ROW_2_Y $evalint(BODY_ROW_2_Y_EXPR)
#define BODY_ROW_3_Y $evalint(BODY_ROW_3_Y_EXPR)
#define BODY_ROW_4_Y $evalint(BODY_ROW_4_Y_EXPR)
#define BODY_ROW_5_Y $evalint(BODY_ROW_5_Y_EXPR)
#define BODY_ROW_6_Y $evalint(BODY_ROW_6_Y_EXPR)
#define BODY_ROW_7_Y $evalint(BODY_ROW_7_Y_EXPR)
#define BODY_ROW_8_Y $evalint(BODY_ROW_8_Y_EXPR)
#define BODY_ROW_9_Y $evalint(BODY_ROW_9_Y_EXPR)
#define BODY_ROW_10_Y $evalint(BODY_ROW_10_Y_EXPR)
#define BODY_ROW_11_Y $evalint(BODY_ROW_11_Y_EXPR)
#define BODY_ROW_12_Y $evalint(BODY_ROW_12_Y_EXPR)
#define BODY_ROW_13_Y $evalint(BODY_ROW_13_Y_EXPR)
#define BODY_ROW_14_Y $evalint(BODY_ROW_14_Y_EXPR)
#define BODY_ROW_15_Y $evalint(BODY_ROW_15_Y_EXPR)
#define BODY_ROW_16_Y $evalint(BODY_ROW_16_Y_EXPR)
#define BODY_ROW_17_Y $evalint(BODY_ROW_17_Y_EXPR)
#define BODY_ROW_18_Y $evalint(BODY_ROW_18_Y_EXPR)
#define BODY_ROW_19_Y $evalint(BODY_ROW_19_Y_EXPR)
#define BODY_ROW_20_Y $evalint(BODY_ROW_20_Y_EXPR)
#define BODY_ROW_21_Y $evalint(BODY_ROW_21_Y_EXPR)
#define BODY_ROW_22_Y $evalint(BODY_ROW_22_Y_EXPR)
#define BODY_ROW_23_Y $evalint(BODY_ROW_23_Y_EXPR)
#define BODY_ROW_24_Y $evalint(BODY_ROW_24_Y_EXPR)

// Body option column layout.
#define BODY_OPTION_OFFSET 0
#define BODY_OPTION_FONT FONT_SMALL2
#define BODY_OPTION_SCALE 0.8
#define BODY_NAME_END 200	// here the name of a row ends, its value stands behind it
#define BODY_SECTION_TEXT_X 202
#define BODY_SECTION_SCALE 0.55
#define BODY_LABEL_X 180
#define BODY_CONTROL_X 385
#define BODY_COLUMN_W 200
#define BODY_FULL_X 180
#define BODY_FULL_W 405
#define BODY_ROW_H BODY_ELEMENT_HEIGHT
#define BODY_ROW_H2_EXPR (BODY_ROW_H * 2)
#define BODY_ROW_H2 $evalint(BODY_ROW_H2_EXPR)

// Shared popup menu names.
#define NEWMENU_VIDEO_WARNING newmenu_video_warning_menu
#define NEWMENU_VIDEO_RESTART newmenu_video_restart_menu

// Video dirty-state helpers. The apply button follows ui_r_modified, which getvideosetup and
// updatevideosetup reset.
#define MARK_VIDEO_DIRTY \
    setcvar    ui_r_modified 1 ;

#define MARK_VIDEO_RESTART \
    setcvar    ui_r_modified 1 ; \
    setcvar    ui_vidrestart 1 ;

// Hover/focus helpers.
// The hover highlight is one shared item that MAKE_INTERACTIVE moves under the cursor and parks
// again (RESET_HOVER) when the cursor leaves. Menus stay loaded between visits, so tabs park it
// when they open too, or one closed under the cursor would reopen with a stale highlight.
// MAKE_INTERACTIVE also hands focus to newmenu_focus_dummy on mouseExit, so the item left behind
// stops pulsing in focusColor. setfocus always plays the roam sound (Script_SetFocus), so moving
// between items plays it twice and leaving the panel plays it once. A silent clearfocus script
// command (Menu_ClearFocus without the sound) in the UI module would fix that.
#define RESET_HOVER \
    setitemrect newmenu_hover_highlight 0 0 0 0 ; \
    setitemrect newmenu_hover_button 0 0 0 0 ;

#define HIGHLIGHT \
itemDef \
{ \
    name                newmenu_hover_highlight \
    rect                0 0 0 0 \
    style               WINDOW_STYLE_SHADER \
    background          BAR_SHADER \
    forecolor           COL_WHITE \
    visible             1 \
    decoration \
} \
itemDef \
{ \
    name                newmenu_hover_button \
    rect                0 0 0 0 \
    style               WINDOW_STYLE_SHADER \
    background          NAV_SHADER \
    forecolor           COL_WHITE \
    visible             1 \
    decoration \
}

// Takes focus on mouseExit (see MAKE_INTERACTIVE). It must not be a decoration: setfocus ignores
// decorations.
#define DUMMYHIGHLIGHT \
itemDef \
{ \
    name                newmenu_focus_dummy \
    rect                0 0 0 0 \
    style               WINDOW_STYLE_FILLED \
    forecolor           COL_BLACK \
    backcolor           COL_BLACK \
    visible             0 \
}

#define MAKE_BUTTON(interactiveRect) \
    mouseEnter { \
        setitemrect newmenu_hover_button interactiveRect ; \
    } \
    mouseExit { \
        RESET_HOVER \
        setfocus newmenu_focus_dummy ; \
    }

#define MAKE_INTERACTIVE(interactiveRect) \
    mouseEnter { \
        setitemrect newmenu_hover_highlight interactiveRect ; \
    } \
    mouseExit { \
        RESET_HOVER \
        setfocus newmenu_focus_dummy ; \
    }

#define NOBORDER \
    border      0 \
    bordercolor COL_NONE

// Conditional visibility/enabling fragments.
// OpenJK supports exactly one show/hide/enable/disable condition per item.
// Low-level direct-use helpers only. Do not pass ROW_COND_*(...) through *_EX itemExtra
// arguments; the botlib macro parser strips nested parentheses before the helper can expand.
// For *_EX helpers, pass the raw fragment instead: cvarTest foo showCvar { 1 }
#define ROW_COND_SHOW(testCvar, values) \
    cvarTest        testCvar \
    showCvar        values

#define ROW_COND_HIDE(testCvar, values) \
    cvarTest        testCvar \
    hideCvar        values

#define ROW_COND_ENABLE(testCvar, values) \
    cvarTest        testCvar \
    enableCvar      values

#define ROW_COND_DISABLE(testCvar, values) \
    cvarTest        testCvar \
    disableCvar     values

// Generic item building blocks.
#define ITEM_COMMON(itemName, itemGroup, itemRect, itemStyle, itemColor, itemBorder, itemVisible) \
    name        itemName \
    group       itemGroup \
    rect        itemRect \
    style       itemStyle \
    backcolor   itemColor \
    forecolor   itemColor \
    itemBorder \
    visible     itemVisible

#define ITEM_BACKGROUND(itemName, itemGroup, itemRect, itemColor) \
    itemDef { \
        ITEM_COMMON(itemName, itemGroup, itemRect, WINDOW_STYLE_FILLED, itemColor, NOBORDER, INVISIBLE) \
        decoration \
    }

// Standalone widget helpers.
// These are intentionally ITEM_* helpers, not ROW_* helpers: listboxes, ownerdraws,
// models, shader images, and text scrolls are full widgets/containers rather than
// label+control body rows.
// Textscroll is static text/cvar-driven in the engine; feeders belong to listbox/multi items.
#define ITEM_SHADER(itemName, itemGroup, itemRect, itemShader, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_SHADER \
        background      itemShader \
        forecolor       COL_WHITE \
        visible         itemVisible \
        decoration \
    }

#define ITEM_SHADER_EX(itemName, itemGroup, itemRect, itemShader, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_SHADER \
        background      itemShader \
        forecolor       COL_WHITE \
        visible         itemVisible \
        itemExtra \
    }

#define ITEM_SHADER_COLOR(itemName, itemGroup, itemRect, itemShader, itemColor, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_SHADER \
        background      itemShader \
        forecolor       itemColor \
        visible         itemVisible \
        decoration \
    }

#define ITEM_OWNERDRAW(itemName, itemGroup, itemRect, itemOwnerdraw, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_EMPTY \
        ownerdraw       itemOwnerdraw \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        textalign       ITEM_ALIGN_LEFT \
        textalignx      BODY_PADDING \
        textaligny      BODY_OPTION_OFFSET \
        forecolor       COL_ROW \
        visible         itemVisible \
    }

#define ITEM_OWNERDRAW_EX(itemName, itemGroup, itemRect, itemOwnerdraw, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_EMPTY \
        ownerdraw       itemOwnerdraw \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        textalign       ITEM_ALIGN_LEFT \
        textalignx      BODY_PADDING \
        textaligny      BODY_OPTION_OFFSET \
        forecolor       COL_ROW \
        visible         itemVisible \
        itemExtra \
    }

#define ITEM_LISTBOX_TEXT(itemName, itemGroup, itemRect, itemFeeder, itemElementHeight, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_LISTBOX \
        style           WINDOW_STYLE_FILLED \
        feeder          itemFeeder \
        elementtype     LISTBOX_TEXT \
        elementwidth    BODY_COLUMN_W \
        elementheight   itemElementHeight \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        textaligny      BODY_OPTION_OFFSET \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
    }

#define ITEM_LISTBOX_TEXT_EX(itemName, itemGroup, itemRect, itemFeeder, itemElementHeight, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_LISTBOX \
        style           WINDOW_STYLE_FILLED \
        feeder          itemFeeder \
        elementtype     LISTBOX_TEXT \
        elementwidth    BODY_COLUMN_W \
        elementheight   itemElementHeight \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        textaligny      BODY_OPTION_OFFSET \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
        itemExtra \
    }

#define ITEM_MODEL(itemName, itemGroup, itemRect, itemModel, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_MODEL \
        asset_model     itemModel \
        style           WINDOW_STYLE_EMPTY \
        forecolor       COL_WHITE \
        visible         itemVisible \
    }

#define ITEM_MODEL_EX(itemName, itemGroup, itemRect, itemModel, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_MODEL \
        asset_model     itemModel \
        style           WINDOW_STYLE_EMPTY \
        forecolor       COL_WHITE \
        visible         itemVisible \
        itemExtra \
    }

#define ITEM_TEXTSCROLL_COMMON(itemText, itemMaxLineChars, itemLineHeight) \
        text            itemText \
        maxLineChars    itemMaxLineChars \
        lineHeight      itemLineHeight

#define ITEM_TEXTSCROLL_CVAR_COMMON(itemCvar, itemText, itemMaxLineChars, itemLineHeight) \
        cvar            itemCvar \
        ITEM_TEXTSCROLL_COMMON(itemText, itemMaxLineChars, itemLineHeight)

#define ITEM_TEXTSCROLL(itemName, itemGroup, itemRect, itemText, itemMaxLineChars, itemLineHeight, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_TEXTSCROLL \
        style           WINDOW_STYLE_FILLED \
        ITEM_TEXTSCROLL_COMMON(itemText, itemMaxLineChars, itemLineHeight) \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
    }

#define ITEM_TEXTSCROLL_EX(itemName, itemGroup, itemRect, itemText, itemMaxLineChars, itemLineHeight, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_TEXTSCROLL \
        style           WINDOW_STYLE_FILLED \
        ITEM_TEXTSCROLL_COMMON(itemText, itemMaxLineChars, itemLineHeight) \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
        itemExtra \
    }

#define ITEM_TEXTSCROLL_CVAR(itemName, itemGroup, itemRect, itemCvar, itemText, itemMaxLineChars, itemLineHeight, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_TEXTSCROLL \
        style           WINDOW_STYLE_FILLED \
        ITEM_TEXTSCROLL_CVAR_COMMON(itemCvar, itemText, itemMaxLineChars, itemLineHeight) \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
    }

#define ITEM_TEXTSCROLL_CVAR_EX(itemName, itemGroup, itemRect, itemCvar, itemText, itemMaxLineChars, itemLineHeight, itemVisible, itemExtra) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        type            ITEM_TYPE_TEXTSCROLL \
        style           WINDOW_STYLE_FILLED \
        ITEM_TEXTSCROLL_CVAR_COMMON(itemCvar, itemText, itemMaxLineChars, itemLineHeight) \
        font            BODY_FONT \
        textscale       BODY_FONT_SIZE \
        forecolor       COL_ROW \
        backcolor       COL_LIST_BACK \
        border          1 \
        bordercolor     COL_LIST_BORDER \
        visible         itemVisible \
        itemExtra \
    }

// Header and menu chrome items.
#define ITEM_EXIT(itemName, itemGroup, currentMenu) \
    itemDef { \
        name            itemName \
        group           itemGroup \
        text            "Close" \
        type            ITEM_TYPE_BUTTON \
        style           WINDOW_STYLE_EMPTY \
        rect            EXIT_RECT \
        font            HEADER_FONT \
        textscale       MENU_TAB_FONT_SIZE \
        textalign       ITEM_ALIGN_RIGHT \
        textalignx      NAV_TEXT_X \
        textaligny      TAB_BUTTON_TEXT_Y \
        textstyle       HEADER_FONT_STYLE \
        forecolor       COL_BUTTON \
        visible         INVISIBLE \
        descText        "Back to the game." \
        MAKE_BUTTON(EXIT_RECT) \
        action \
        { \
            play  "sound/interface/button1" ; \
            defer VideoSetup NEWMENU_VIDEO_WARNING ; \
            close currentMenu ; \
        } \
    }

#define ITEM_APPLY_CHANGES \
    itemDef \
    { \
        name            applyChanges \
        group           applyChanges \
        text            @MENUS_APPLY_CHANGES \
        type            ITEM_TYPE_BUTTON \
        style           WINDOW_STYLE_EMPTY \
        rect            APPLY_CHANGES_RECT \
        font            BODY_FONT \
        textscale       1 \
        textalign       ITEM_ALIGN_RIGHT \
        textalignx      NAV_TEXT_X \
        textaligny      TAB_BUTTON_TEXT_Y \
        textstyle       HEADER_FONT_STYLE \
        forecolor       COL_APPLY \
        cvarTest        ui_r_modified \
        showCvar        { 1 } \
        visible         1 \
        descText        "Apply modified video settings." \
        MAKE_BUTTON(APPLY_CHANGES_RECT) \
        action \
        { \
            play        "sound/interface/button1" ; \
            open        NEWMENU_VIDEO_RESTART ; \
        } \
    }

// Text and navigation items.
#define ITEM_TEXT(itemName, itemGroup, itemRect, itemStyle, itemColor, itemBorder, itemVisible, itemText, itemTextAlign, itemFont, itemTextScale, itemTextAlignX, itemTextAlignY, itemOutlineColor, itemTextStyle) \
        ITEM_COMMON(itemName, itemGroup, itemRect, itemStyle, itemColor, itemBorder, itemVisible) \
        text            itemText \
        textalign       itemTextAlign \
        font            itemFont \
        textscale       itemTextScale \
        textalignx      itemTextAlignX \
        textaligny      itemTextAlignY \
        outlinecolor    itemOutlineColor \
        textstyle       itemTextStyle

#define TEXT_BOX_HEADER(itemName, itemGroup, itemRect, itemVisible, itemText) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        rect            itemRect \
        style           WINDOW_STYLE_SHADER \
        background      BAR_SHADER \
        text            itemText \
        textalign       ITEM_ALIGN_CENTER \
        textalignx      TITLE_TEXT_X \
        textaligny      1 \
        font            HEADER_FONT \
        textscale       HEADER_FONT_SIZE \
        forecolor       COL_TITLE \
        visible         itemVisible \
        decoration \
    }

// A heading between the rows.
#define TEXT_BOX_SECTION(itemName, itemGroup, itemRect, itemVisible, itemText, itemDesc) \
    itemDef \
    { \
    ITEM_TEXT(itemName, itemGroup, itemRect, WINDOW_STYLE_EMPTY, COL_TITLE, NOBORDER, itemVisible, itemText, ITEM_ALIGN_CENTER, HEADER_FONT, BODY_SECTION_SCALE, BODY_SECTION_TEXT_X,  0, COL_NONE, ITEM_TEXTSTYLE_NORMAL) \
    descText        itemDesc \
    }

#define TEXT_BOX_SECTION_EX(itemName, itemGroup, itemRect, itemVisible, itemText, itemDesc, itemExtra) \
    itemDef \
    { \
    ITEM_TEXT(itemName, itemGroup, itemRect, WINDOW_STYLE_EMPTY, COL_TITLE, NOBORDER, itemVisible, itemText, ITEM_ALIGN_CENTER, HEADER_FONT, BODY_SECTION_SCALE, BODY_SECTION_TEXT_X,  0, COL_NONE, ITEM_TEXTSTYLE_NORMAL) \
    descText        itemDesc \
    itemExtra \
    }

#define TEXT_BOX_BODY(itemName, itemGroup, itemRect, itemVisible, itemText, itemDesc) \
    itemDef \
    { \
    ITEM_TEXT(itemName, itemGroup, itemRect, WINDOW_STYLE_EMPTY, COL_ROW, NOBORDER, itemVisible, itemText, ITEM_ALIGN_CENTER, BODY_FONT, BODY_FONT_SIZE, BODY_SECTION_TEXT_X,  0, COL_NONE, ITEM_TEXTSTYLE_NORMAL) \
    descText        itemDesc \
    MAKE_INTERACTIVE(itemRect) \
    }

#define TEXT_BOX_BODY2Y(itemName, itemGroup, itemRect, itemVisible, itemText, itemText2, itemText2AlignY, itemDesc) \
    itemDef \
    { \
    ITEM_TEXT(itemName, itemGroup, itemRect, WINDOW_STYLE_EMPTY, COL_ROW, NOBORDER, itemVisible, itemText, ITEM_ALIGN_CENTER, BODY_FONT, BODY_FONT_SIZE, BODY_SECTION_TEXT_X, 0, COL_NONE, ITEM_TEXTSTYLE_NORMAL) \
    text2           itemText2 \
    text2aligny     itemText2AlignY \
    descText        itemDesc \
    MAKE_INTERACTIVE(itemRect) \
    }

#define TEXT_BOX_BODY2(itemName, itemGroup, itemRect, itemVisible, itemText, itemText2, itemDesc) \
    TEXT_BOX_BODY2Y(itemName, itemGroup, itemRect, itemVisible, itemText, itemText2, BODY_ROW_H, itemDesc)

#define ITEM_BODY_TEXT_BOX(itemName, itemGroup, rowY, itemText, itemDesc) \
    TEXT_BOX_BODY(itemName, itemGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, INVISIBLE, itemText, itemDesc)

// hidePages is the tab's HIDE_OPTIONS_TAB_n_PAGE_BODIES helper.
#define ITEM_TAB_BUTTON(itemName, itemGroup, itemText, itemRect, itemDesc, hidePages, targetDefaultPage, targetPageButtons, targetPageButton, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        text            itemText \
        style           WINDOW_STYLE_EMPTY \
        type            ITEM_TYPE_BUTTON \
        rect            itemRect \
        font            HEADER_FONT \
        textscale       MENU_TAB_FONT_SIZE \
        textalignx      NAV_TEXT_X \
        textaligny      TAB_BUTTON_TEXT_Y \
        textstyle       HEADER_FONT_STYLE \
        textalign       ITEM_ALIGN_RIGHT \
        forecolor       COL_BUTTON_CHOSEN \
        visible         itemVisible \
        descText        itemDesc \
        MAKE_BUTTON(itemRect) \
        action \
        { \
            play        "sound/interface/button1.wav" ; \
            defer       VideoSetup NEWMENU_VIDEO_WARNING ; \
            hidePages \
            show        targetDefaultPage ; \
            setitemcolor targetPageButtons forecolor COL_BUTTON ; \
            setitemcolor targetPageButton forecolor COL_BUTTON_CHOSEN ; \
        } \
    }

#define ITEM_TAB_NAV(itemName, itemGroup, itemText, itemRect, itemDesc, currentMenu, targetMenu, itemVisible) \
    itemDef \
    { \
        name            itemName \
        group           itemGroup \
        text            itemText \
        style           WINDOW_STYLE_EMPTY \
        type            ITEM_TYPE_BUTTON \
        rect            itemRect \
        font            HEADER_FONT \
        textscale       MENU_TAB_FONT_SIZE \
        textalignx      NAV_TEXT_X \
        textaligny      TAB_BUTTON_TEXT_Y \
        textstyle       HEADER_FONT_STYLE \
        textalign       ITEM_ALIGN_RIGHT \
        forecolor       COL_BUTTON \
        visible         itemVisible \
        descText        itemDesc \
        MAKE_BUTTON(itemRect) \
        action \
        { \
            play        "sound/interface/button1.wav" ; \
            defer       VideoSetup NEWMENU_VIDEO_WARNING ; \
            close       currentMenu ; \
            open        targetMenu ; \
        } \
    }

// hidePages is the tab's HIDE_OPTIONS_TAB_n_PAGE_BODIES helper.
#define ITEM_PAGE_BUTTON(itemName, itemGroup, itemText, itemRect, itemDesc, hidePages, targetPage) \
    itemDef { \
        name            itemName \
        group           itemGroup \
        text            itemText \
        style           WINDOW_STYLE_EMPTY \
        type            ITEM_TYPE_BUTTON \
        rect            itemRect \
        font            HEADER_FONT \
        textscale       PAGE_BUTTON_FONT_SIZE \
        textalignx      NAV_TEXT_X \
        textaligny      PAGE_BUTTON_TEXT_Y \
        textstyle       HEADER_FONT_STYLE \
        textalign       ITEM_ALIGN_RIGHT \
        forecolor       COL_BUTTON \
        visible         INVISIBLE \
        descText        itemDesc \
        MAKE_BUTTON(itemRect) \
        action { \
            play        "sound/interface/button1.wav" ; \
            hidePages \
            setitemcolor itemGroup forecolor COL_BUTTON ; \
            setitemcolor itemName forecolor COL_BUTTON_CHOSEN ; \
            show        targetPage ; \
        } \
    }

// Body control action tails.
// Pass these as the final rowAction argument to rows with controls.
// Custom action fragments are also valid as long as they do not contain commas.
#define ACT_NONE \
    ;

#define ACT_DIRTY \
    MARK_VIDEO_DIRTY

#define ACT_RESTART \
    MARK_VIDEO_RESTART

// Low-level helpers for direct action-block use. Prefer ROW_CMD for command rows; do not pass
// parameterized helpers through rowAction because nested macro parentheses are stripped.
#define ACT_CMD(commandText) \
    exec commandText ;

#define ACT_OPEN(menuName) \
    open menuName ;

#define ACT_CLOSE(menuName) \
    close menuName ;

// Body control primitives.
// ITEM_BODY_CONTROL_STYLE is the name, look and hover behaviour every body control shares.
// ITEM_BODY_CONTROL_IMPL emits a normal control. ITEM_BODY_CONTROL_EX_IMPL also splices
// itemDef-level extras such as cvarTest/showCvar/hideCvar/enableCvar/disableCvar.
// ITEM_BODY_CONTROL_CMD_IMPL execs a command string.
// controlAction is inserted inside action { ... } after play.
#define ITEM_BODY_CONTROL_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    name                controlName##_control \
    group               controlGroup \
    text                controlText ":" \
    rect                controlRect \
    textalign           ITEM_ALIGN_RIGHT \
    textalignx          BODY_NAME_END \
    textaligny          BODY_OPTION_OFFSET \
    textscale           BODY_OPTION_SCALE \
    font                BODY_OPTION_FONT \
    style               WINDOW_STYLE_EMPTY \
    forecolor           COL_ROW \
    descText            controlDesc \
    visible             INVISIBLE \
    MAKE_INTERACTIVE(controlRect)

// A row that is only a button: golden and in the middle.
#define ITEM_BODY_BUTTON_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    name                controlName##_control \
    group               controlGroup \
    text                controlText \
    rect                controlRect \
    textalign           ITEM_ALIGN_CENTER \
    textalignx          BODY_SECTION_TEXT_X \
    textaligny          BODY_OPTION_OFFSET \
    textscale           BODY_OPTION_SCALE \
    font                BODY_OPTION_FONT \
    style               WINDOW_STYLE_EMPTY \
    forecolor           COL_BUTTON \
    descText            controlDesc \
    visible             INVISIBLE \
    MAKE_INTERACTIVE(controlRect)

#define ITEM_BODY_CONTROL_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlAction) \
    ITEM_BODY_CONTROL_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    action \
    { \
        play            "sound/interface/button1" ; \
        controlAction \
    }

#define ITEM_BODY_CONTROL_EX_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlExtra, controlAction) \
    ITEM_BODY_CONTROL_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    controlExtra \
    action \
    { \
        play            "sound/interface/button1" ; \
        controlAction \
    }

#define ITEM_BODY_CONTROL_CMD_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlCommand) \
    ITEM_BODY_CONTROL_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    action \
    { \
        play            "sound/interface/button1" ; \
        exec            controlCommand ; \
    }

#define ITEM_BODY_BUTTON_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlAction) \
    ITEM_BODY_BUTTON_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    action \
    { \
        play            "sound/interface/button1" ; \
        controlAction \
    }

#define ITEM_BODY_BUTTON_EX_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlExtra, controlAction) \
    ITEM_BODY_BUTTON_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    controlExtra \
    action \
    { \
        play            "sound/interface/button1" ; \
        controlAction \
    }

#define ITEM_BODY_BUTTON_CMD_IMPL(controlName, controlGroup, controlRect, controlText, controlDesc, controlCommand) \
    ITEM_BODY_BUTTON_STYLE(controlName, controlGroup, controlRect, controlText, controlDesc) \
    action \
    { \
        play            "sound/interface/button1" ; \
        exec            controlCommand ; \
    }

// Body control item wrappers.
// Each wrapper emits one item over the whole row: its name ends at BODY_NAME_END, the value follows.
//
// Row action model:
// - Pass ACT_NONE for ordinary controls.
// - Pass ACT_DIRTY for staged ui_r_* video changes that can apply without vid_restart.
// - Pass ACT_RESTART for staged ui_r_* video changes that require vid_restart.
// - Pass a raw custom action fragment for special rows, e.g. uiScript glCustom ; ACT_RESTART
// - Use ROW_CMD for exec commands. Parameterized action helpers such as ACT_CMD(...),
//   ACT_OPEN(...), and ACT_CLOSE(...) cannot be forwarded as rowAction arguments because the
//   botlib macro parser strips nested parentheses.
//
// Conditional/extras model:
// - *_EX variants splice raw rowExtra fragments into both label and control itemDefs.
// - Do not pass ROW_COND_*(...) as rowExtra; pass cvarTest foo showCvar { 1 } directly.
// - Use ROW_COND_SHOW/HIDE/ENABLE/DISABLE only directly inside raw itemDefs.
// - OpenJK supports one cvar condition kind per item.

#define TEXT_BOX_BODY_EX(itemName, itemGroup, itemRect, itemVisible, itemText, itemDesc, itemExtra) \
    itemDef \
    { \
    ITEM_TEXT(itemName, itemGroup, itemRect, WINDOW_STYLE_EMPTY, COL_ROW, NOBORDER, itemVisible, itemText, ITEM_ALIGN_CENTER, BODY_FONT, BODY_FONT_SIZE, BODY_SECTION_TEXT_X,  0, COL_NONE, ITEM_TEXTSTYLE_NORMAL) \
    descText        itemDesc \
    itemExtra \
    MAKE_INTERACTIVE(itemRect) \
    }

#define ITEM_BODY_TEXT_BOX_EX(itemName, itemGroup, rowY, itemText, itemDesc, itemExtra) \
    TEXT_BOX_BODY_EX(itemName, itemGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, INVISIBLE, itemText, itemDesc, itemExtra)

#define ITEM_BODY_MULTI_FEEDER_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowFeeder, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        feeder              rowFeeder \
        cvarStrList         feeder \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_MULTI_FEEDER(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowFeeder, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        feeder              rowFeeder \
        cvarStrList         feeder \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_NUMERIC_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_NUMERICFIELD \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_NUMERIC(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_NUMERICFIELD \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_SLIDERFL_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_SLIDER \
        cvarFloat           rowCvar rowDefault rowMin rowMax \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_SLIDERFL(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_SLIDER \
        cvarFloat           rowCvar rowDefault rowMin rowMax \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_SLIDERINT_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_INTSLIDER \
        cvarInt             rowCvar rowDefault rowMin rowMax \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_SLIDERINT(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_INTSLIDER \
        cvarInt             rowCvar rowDefault rowMin rowMax \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_CHECKBOX_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowBitMask, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_CHECKBOX \
        cvar                rowCvar \
        bitMask             rowBitMask \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_CHECKBOX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowBitMask, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_CHECKBOX \
        cvar                rowCvar \
        bitMask             rowBitMask \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_YESNO_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_YESNO \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_YESNO(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_YESNO \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_EDITFIELD_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowMaxChars, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_EDITFIELD \
        cvar                rowCvar \
        maxChars            rowMaxChars \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_EDITFIELD(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowMaxChars, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_EDITFIELD \
        cvar                rowCvar \
        maxChars            rowMaxChars \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_BIND_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_BIND \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_BIND(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_BIND \
        cvar                rowCvar \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_ACTION_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_BUTTON \
        ITEM_BODY_BUTTON_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_ACTION(rowName, rowGroup, rowY, rowText, rowDesc, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_BUTTON \
        ITEM_BODY_BUTTON_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_CMD(rowName, rowGroup, rowY, rowText, rowDesc, rowCommand) \
    itemDef \
    { \
        type                ITEM_TYPE_BUTTON \
        ITEM_BODY_BUTTON_CMD_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowCommand) \
    }

#define ITEM_BODY_MULTI(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowChoices, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        cvarStrList         rowChoices \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_MULTI_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        cvarStrList         rowChoices \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

#define ITEM_BODY_MULTIFL(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowChoices, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        cvarFloatList       rowChoices \
        ITEM_BODY_CONTROL_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowAction) \
    }

#define ITEM_BODY_MULTIFL_EX(rowName, rowGroup, rowY, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction) \
    itemDef \
    { \
        type                ITEM_TYPE_MULTI \
        cvar                rowCvar \
        cvarFloatList       rowChoices \
        ITEM_BODY_CONTROL_EX_IMPL(rowName, rowGroup, BODY_FULL_X rowY BODY_FULL_W BODY_ROW_H, rowText, rowDesc, rowExtra, rowAction) \
    }

// Public row declaration API.
// Prefer these in tab .menu files. They keep call sites focused on page, row, text, cvar,
// and action while hiding BODY_ROW_*_Y and the label/control column plumbing.
// List values can't use commas inside a macro argument, so separate cvarStrList entries with ";"
// instead: { "Low" ; "low" ; "High" ; "high" }. Without a separator the preprocessor joins
// adjacent strings into one and the list loads empty. cvarFloatList needs none, since labels and
// numbers alternate: { "Low" 0 "High" 1 }.
// Do not pass ROW_CHOICES_N(...) through row macros: nested parentheses are stripped by the
// botlib preprocessor before the inner macro can expand.
// ROW_TEXT2/ROW_SECTION2 and their Y variants consume the current row and the next row;
// use row 23 or lower for those two-line rows.
//
// Example:
//   ROW_YESNO(PAGE, 1, "Simple Items", "Use simple item models.", "cg_simpleItems", ACT_NONE)
//   ROW_SLIDERFL(PAGE, 2, "Gamma", "Adjust gamma.", "r_gamma", 1.0, 0.5, 3.0, ACT_NONE)
//   ROW_MULTI(PAGE, 3, "Texture Filter", "Texture filtering.", "ui_r_texturemode", { "Bilinear" ; "GL_LINEAR_MIPMAP_NEAREST" ; "Trilinear" ; "GL_LINEAR_MIPMAP_LINEAR" }, ACT_DIRTY)
//   ROW_ACTION(PAGE, 4, "Apply", "Apply video settings.", uiScript updatevideosetup ;)
//
// Video settings go through the staged ui_r_* cvars that getvideosetup/updatevideosetup copy
// (see UI_UpdateVideoSetup), with ACT_DIRTY or ACT_RESTART. Settings that apply live, such as
// r_gamma, use the real cvar and ACT_NONE.
//
// Item ID is automatically generated as:   <page>_row_<row>

// Low-level choice helpers. Safe only when expanded directly beside cvarStrList/cvarFloatList,
// not when passed as a rowChoices argument to ROW_MULTI/ROW_MULTIFL.
#define ROW_CHOICES_1(text1, value1) \
    { text1 ; value1 }

#define ROW_CHOICES_2(text1, value1, text2, value2) \
    { text1 ; value1 ; text2 ; value2 }

#define ROW_CHOICES_3(text1, value1, text2, value2, text3, value3) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 }

#define ROW_CHOICES_4(text1, value1, text2, value2, text3, value3, text4, value4) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 ; text4 ; value4 }

#define ROW_CHOICES_5(text1, value1, text2, value2, text3, value3, text4, value4, text5, value5) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 ; text4 ; value4 ; text5 ; value5 }

#define ROW_CHOICES_6(text1, value1, text2, value2, text3, value3, text4, value4, text5, value5, text6, value6) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 ; text4 ; value4 ; text5 ; value5 ; text6 ; value6 }

#define ROW_CHOICES_7(text1, value1, text2, value2, text3, value3, text4, value4, text5, value5, text6, value6, text7, value7) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 ; text4 ; value4 ; text5 ; value5 ; text6 ; value6 ; text7 ; value7 }

#define ROW_CHOICES_8(text1, value1, text2, value2, text3, value3, text4, value4, text5, value5, text6, value6, text7, value7, text8, value8) \
    { text1 ; value1 ; text2 ; value2 ; text3 ; value3 ; text4 ; value4 ; text5 ; value5 ; text6 ; value6 ; text7 ; value7 ; text8 ; value8 }

#define ROW_TEXT(pageName, rowNumber, rowText, rowDesc) \
    ITEM_BODY_TEXT_BOX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc)

#define ROW_TEXT_EX(pageName, rowNumber, rowText, rowDesc, rowExtra) \
    ITEM_BODY_TEXT_BOX_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowExtra)

#define ROW_SECTION(pageName, rowNumber, rowText, rowDesc) \
    TEXT_BOX_SECTION(pageName##_row_##rowNumber, pageName, BODY_FULL_X BODY_ROW_##rowNumber##_Y BODY_FULL_W BODY_ROW_H, INVISIBLE, rowText, rowDesc)

#define ROW_SECTION_EX(pageName, rowNumber, rowText, rowDesc, rowExtra) \
    TEXT_BOX_SECTION_EX(pageName##_row_##rowNumber, pageName, BODY_FULL_X BODY_ROW_##rowNumber##_Y BODY_FULL_W BODY_ROW_H, INVISIBLE, rowText, rowDesc, rowExtra)

#define ROW_TEXT2(pageName, rowNumber, rowText, rowText2, rowDesc) \
    TEXT_BOX_BODY2(pageName##_row_##rowNumber, pageName, BODY_LABEL_X BODY_ROW_##rowNumber##_Y BODY_COLUMN_W BODY_ROW_H2, INVISIBLE, rowText, rowText2, rowDesc)

#define ROW_SECTION2(pageName, rowNumber, rowText, rowText2, rowDesc) \
    TEXT_BOX_BODY2(pageName##_row_##rowNumber, pageName, BODY_FULL_X BODY_ROW_##rowNumber##_Y BODY_FULL_W BODY_ROW_H2, INVISIBLE, rowText, rowText2, rowDesc)

#define ROW_TEXT2Y(pageName, rowNumber, rowText, rowText2, rowText2AlignY, rowDesc) \
    TEXT_BOX_BODY2Y(pageName##_row_##rowNumber, pageName, BODY_LABEL_X BODY_ROW_##rowNumber##_Y BODY_COLUMN_W BODY_ROW_H2, INVISIBLE, rowText, rowText2, rowText2AlignY, rowDesc)

#define ROW_SECTION2Y(pageName, rowNumber, rowText, rowText2, rowText2AlignY, rowDesc) \
    TEXT_BOX_BODY2Y(pageName##_row_##rowNumber, pageName, BODY_FULL_X BODY_ROW_##rowNumber##_Y BODY_FULL_W BODY_ROW_H2, INVISIBLE, rowText, rowText2, rowText2AlignY, rowDesc)

#define ROW_MULTI(pageName, rowNumber, rowText, rowDesc, rowCvar, rowChoices, rowAction) \
    ITEM_BODY_MULTI(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowChoices, rowAction)

#define ROW_MULTI_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction) \
    ITEM_BODY_MULTI_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction)

#define ROW_MULTIFL(pageName, rowNumber, rowText, rowDesc, rowCvar, rowChoices, rowAction) \
    ITEM_BODY_MULTIFL(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowChoices, rowAction)

#define ROW_MULTIFL_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction) \
    ITEM_BODY_MULTIFL_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowChoices, rowExtra, rowAction)

#define ROW_MULTI_FEEDER(pageName, rowNumber, rowText, rowDesc, rowCvar, rowFeeder, rowAction) \
    ITEM_BODY_MULTI_FEEDER(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowFeeder, rowAction)

#define ROW_MULTI_FEEDER_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowFeeder, rowExtra, rowAction) \
    ITEM_BODY_MULTI_FEEDER_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowFeeder, rowExtra, rowAction)

#define ROW_NUMERIC(pageName, rowNumber, rowText, rowDesc, rowCvar, rowAction) \
    ITEM_BODY_NUMERIC(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowAction)

#define ROW_NUMERIC_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    ITEM_BODY_NUMERIC_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowExtra, rowAction)

#define ROW_SLIDERFL(pageName, rowNumber, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction) \
    ITEM_BODY_SLIDERFL(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction)

#define ROW_SLIDERFL_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction) \
    ITEM_BODY_SLIDERFL_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction)

#define ROW_SLIDERINT(pageName, rowNumber, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction) \
    ITEM_BODY_SLIDERINT(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowAction)

#define ROW_SLIDERINT_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction) \
    ITEM_BODY_SLIDERINT_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowDefault, rowMin, rowMax, rowExtra, rowAction)

#define ROW_CHECKBOX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowBitMask, rowAction) \
    ITEM_BODY_CHECKBOX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowBitMask, rowAction)

#define ROW_CHECKBOX_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowBitMask, rowExtra, rowAction) \
    ITEM_BODY_CHECKBOX_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowBitMask, rowExtra, rowAction)

#define ROW_YESNO(pageName, rowNumber, rowText, rowDesc, rowCvar, rowAction) \
    ITEM_BODY_YESNO(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowAction)

#define ROW_YESNO_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    ITEM_BODY_YESNO_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowExtra, rowAction)

#define ROW_EDITFIELD(pageName, rowNumber, rowText, rowDesc, rowCvar, rowMaxChars, rowAction) \
    ITEM_BODY_EDITFIELD(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowMaxChars, rowAction)

#define ROW_EDITFIELD_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowMaxChars, rowExtra, rowAction) \
    ITEM_BODY_EDITFIELD_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowMaxChars, rowExtra, rowAction)

#define ROW_BIND(pageName, rowNumber, rowText, rowDesc, rowCvar, rowAction) \
    ITEM_BODY_BIND(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowAction)

#define ROW_BIND_EX(pageName, rowNumber, rowText, rowDesc, rowCvar, rowExtra, rowAction) \
    ITEM_BODY_BIND_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCvar, rowExtra, rowAction)

#define ROW_ACTION(pageName, rowNumber, rowText, rowDesc, rowAction) \
    ITEM_BODY_ACTION(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowAction)

#define ROW_ACTION_EX(pageName, rowNumber, rowText, rowDesc, rowExtra, rowAction) \
    ITEM_BODY_ACTION_EX(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowExtra, rowAction)

#define ROW_CMD(pageName, rowNumber, rowText, rowDesc, rowCommand) \
    ITEM_BODY_CMD(pageName##_row_##rowNumber, pageName, BODY_ROW_##rowNumber##_Y, rowText, rowDesc, rowCommand)

#endif
