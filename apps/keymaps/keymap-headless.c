/***************************************************************************
 * Headless keypad shim for targets that reuse keymap-sdl.
 ****************************************************************************/

#include "action.h"

const struct button_mapping *target_get_context_mapping(int context);

const struct button_mapping *get_context_mapping(int context)
{
    return target_get_context_mapping(context);
}
