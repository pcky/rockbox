/***************************************************************************
 * Headless keyboard keymap.
 *
 * Based on the SDL simulator keymap, with extended WPS controls so
 * terminal usage can handle play/pause and track navigation directly.
 ****************************************************************************/

#include <stdlib.h>

#include "action.h"
#include "button.h"
#include "config.h"
#include "settings.h"

static const struct button_mapping button_context_standard[] = {
    { ACTION_STD_PREV,       BUTTON_SCROLL_BACK,                BUTTON_NONE },
    { ACTION_STD_PREVREPEAT, BUTTON_SCROLL_BACK|BUTTON_REPEAT,  BUTTON_NONE },
    { ACTION_STD_NEXT,       BUTTON_SCROLL_FWD,                 BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT, BUTTON_SCROLL_FWD|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_STD_PREV,       BUTTON_UP,                         BUTTON_NONE },
    { ACTION_STD_PREVREPEAT, BUTTON_UP|BUTTON_REPEAT,           BUTTON_NONE },
    { ACTION_STD_NEXT,       BUTTON_DOWN,                       BUTTON_NONE },
    { ACTION_STD_NEXTREPEAT, BUTTON_DOWN|BUTTON_REPEAT,         BUTTON_NONE },
    { ACTION_STD_OK,         BUTTON_CENTER|BUTTON_REL,          BUTTON_CENTER },
    { ACTION_STD_OK,         BUTTON_RIGHT|BUTTON_REL,           BUTTON_RIGHT },
    { ACTION_STD_CANCEL,     BUTTON_LEFT,                       BUTTON_NONE },
    { ACTION_STD_CONTEXT,    BUTTON_MENU,                       BUTTON_NONE },
    { ACTION_TREE_WPS,       BUTTON_POWER|BUTTON_REL,           BUTTON_POWER },
    LAST_ITEM_IN_LIST
};

static const struct button_mapping button_context_wps[] = {
    { ACTION_WPS_PLAY,       BUTTON_CENTER|BUTTON_REL,          BUTTON_CENTER },
    { ACTION_WPS_STOP,       BUTTON_CENTER|BUTTON_REPEAT,       BUTTON_CENTER },
    { ACTION_WPS_SKIPPREV,   BUTTON_LEFT|BUTTON_REL,            BUTTON_LEFT },
    { ACTION_WPS_SEEKBACK,   BUTTON_LEFT|BUTTON_REPEAT,         BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,   BUTTON_LEFT|BUTTON_REL,            BUTTON_LEFT|BUTTON_REPEAT },
    { ACTION_WPS_SKIPNEXT,   BUTTON_RIGHT|BUTTON_REL,           BUTTON_RIGHT },
    { ACTION_WPS_SEEKFWD,    BUTTON_RIGHT|BUTTON_REPEAT,        BUTTON_NONE },
    { ACTION_WPS_STOPSEEK,   BUTTON_RIGHT|BUTTON_REL,           BUTTON_RIGHT|BUTTON_REPEAT },
    { ACTION_WPS_BROWSE,     BUTTON_BACK,                       BUTTON_NONE },
    { ACTION_WPS_MENU,       BUTTON_MENU|BUTTON_REL,            BUTTON_MENU },
    { ACTION_WPS_CONTEXT,    BUTTON_POWER|BUTTON_REL,           BUTTON_POWER },
    { ACTION_WPS_VOLUP,      BUTTON_SCROLL_FWD,                 BUTTON_NONE },
    { ACTION_WPS_VOLUP,      BUTTON_SCROLL_FWD|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,    BUTTON_SCROLL_BACK,                BUTTON_NONE },
    { ACTION_WPS_VOLDOWN,    BUTTON_SCROLL_BACK|BUTTON_REPEAT,  BUTTON_NONE },
    LAST_ITEM_IN_LIST
};

static const struct button_mapping button_context_list[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_tree[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST)
};

static const struct button_mapping button_context_listtree_scroll_with_combo[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_TREE),
};

static const struct button_mapping button_context_listtree_scroll_without_combo[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_TREE),
};

static const struct button_mapping button_context_settings[] = {
    { ACTION_SETTINGS_INC,        BUTTON_RIGHT,                 BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,  BUTTON_RIGHT|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_SETTINGS_DEC,        BUTTON_LEFT,                  BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,  BUTTON_LEFT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_STD_OK,              BUTTON_CENTER,                BUTTON_NONE },
    { ACTION_STD_CANCEL,          BUTTON_BACK,                  BUTTON_NONE },
    { ACTION_SETTINGS_INC,        BUTTON_SCROLL_FWD,            BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,  BUTTON_SCROLL_FWD|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_SETTINGS_DEC,        BUTTON_SCROLL_BACK,           BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,  BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_settings_right_is_inc[] = {
    { ACTION_SETTINGS_INC,        BUTTON_SCROLL_FWD,            BUTTON_NONE },
    { ACTION_SETTINGS_INCREPEAT,  BUTTON_SCROLL_FWD|BUTTON_REPEAT, BUTTON_NONE },
    { ACTION_SETTINGS_DEC,        BUTTON_SCROLL_BACK,           BUTTON_NONE },
    { ACTION_SETTINGS_DECREPEAT,  BUTTON_SCROLL_BACK|BUTTON_REPEAT, BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_yesno[] = {
    { ACTION_YESNO_ACCEPT,        BUTTON_CENTER,                BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_colorchooser[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_SETTINGS),
};

static const struct button_mapping button_context_eq[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_CUSTOM|CONTEXT_SETTINGS),
};

static const struct button_mapping button_context_bmark[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_LIST),
};

static const struct button_mapping button_context_time[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_SETTINGS),
};

static const struct button_mapping button_context_quickscreen[] = {
    { ACTION_STD_CANCEL,          BUTTON_BACK|BUTTON_REL,       BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_pitchscreen[] = {
    { ACTION_PS_INC_SMALL,        BUTTON_RIGHT,                 BUTTON_NONE },
    { ACTION_PS_INC_BIG,          BUTTON_RIGHT|BUTTON_REPEAT,   BUTTON_NONE },
    { ACTION_PS_DEC_SMALL,        BUTTON_LEFT,                  BUTTON_NONE },
    { ACTION_PS_DEC_BIG,          BUTTON_LEFT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_PS_EXIT,             BUTTON_BACK,                  BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_keyboard[] = {
    { ACTION_KBD_PAGE_FLIP,       BUTTON_MENU,                  BUTTON_NONE },
    { ACTION_KBD_CURSOR_LEFT,     BUTTON_LEFT,                  BUTTON_NONE },
    { ACTION_KBD_CURSOR_LEFT,     BUTTON_LEFT|BUTTON_REPEAT,    BUTTON_NONE },
    { ACTION_KBD_CURSOR_RIGHT,    BUTTON_RIGHT,                 BUTTON_NONE },
    { ACTION_KBD_CURSOR_RIGHT,    BUTTON_RIGHT|BUTTON_REPEAT,   BUTTON_NONE },
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_STD)
};

static const struct button_mapping button_context_radio[] = {
    LAST_ITEM_IN_LIST__NEXTLIST(CONTEXT_SETTINGS)
};

const struct button_mapping *get_context_mapping(int context)
{
    switch (context)
    {
        case CONTEXT_STD:
            return button_context_standard;
        case CONTEXT_WPS:
            return button_context_wps;
        case CONTEXT_LIST:
            return button_context_list;
        case CONTEXT_MAINMENU:
        case CONTEXT_TREE:
            if (global_settings.hold_lr_for_scroll_in_list)
                return button_context_listtree_scroll_without_combo;
            return button_context_listtree_scroll_with_combo;
        case CONTEXT_CUSTOM|CONTEXT_TREE:
            return button_context_tree;
        case CONTEXT_SETTINGS:
            return button_context_settings;
        case CONTEXT_CUSTOM|CONTEXT_SETTINGS:
        case CONTEXT_SETTINGS_RECTRIGGER:
            return button_context_settings_right_is_inc;
        case CONTEXT_SETTINGS_COLOURCHOOSER:
            return button_context_colorchooser;
        case CONTEXT_SETTINGS_EQ:
            return button_context_eq;
        case CONTEXT_SETTINGS_TIME:
            return button_context_time;
        case CONTEXT_YESNOSCREEN:
            return button_context_yesno;
        case CONTEXT_FM:
            return button_context_radio;
        case CONTEXT_BOOKMARKSCREEN:
            return button_context_bmark;
        case CONTEXT_QUICKSCREEN:
            return button_context_quickscreen;
        case CONTEXT_PITCHSCREEN:
            return button_context_pitchscreen;
        case CONTEXT_KEYBOARD:
            return button_context_keyboard;
    }
    return button_context_standard;
}
