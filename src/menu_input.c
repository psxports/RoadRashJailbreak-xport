#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "audio.h"
#include "xport.h"
#include "render.h"
#include "input.h"
#include "session.h"
#include "menu_entries.h"
#include "menu.h"
#include "online.h"
#include "save.h"
#include "actors.h"
#include "menu_input.h"
#include "audio_stream.h"
#include "psx.h"
#include "resource_io.h"
#include "video.h"
#include "menu_assets.h"
#include "common.h"
#include "camera.h"
#include "effects.h"
#include "resource_stream.h"
#include "scene_resources.h"
#include "runtime.h"

/* IDA drafts reconciled with F overlay MIPS; controller is still WIP
 * until its frame caller and music replay dependency are integrated. */

static uint32 pad_range(MENU_HEADER *menu, uint32 first, uint32 end);

MENU_VOLUME_STATE menu_volume_state;
const MENU_SLIDER menu_volume_defaults[7] = {
    {0, 9, 1, 2, 7},
    {0, 9, 1, 3, 7},
    {0, 9, 1, 4, 7},
    {0, 9, 1, 1, 7},
    {0, 9, 1, 5, 7},
    {0, 9, 1, 0, 7},
    {0, 9, 1, 0, 7},
};

MENU_KEYBOARD_STATE menu_keyboard_state;
const char menu_keyboard_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789<>SPCDELEND";
static const char *const keyboard_codes[8] = {"KLFSDA", "BDK", "CMB", "DIEOF", "EQWJD", "FDMFG", "GPOWOP", "HAMZNX"};

MENU_OPTIONS_STATE menu_options_state;

/* The two back-button blocks have identical data/control effects. */
static uint32 resource_range(MENU_HEADER *menu, RESOURCE_ROOT *resource, sint32 first_player, sint32 end_player)
{
    MENU_HEADER *const *menu_slot;
    MENU_HEADER *const *menu_table;
    const uint32 *route;
    uint32 handled = 0;
    PAD_INPUT *pad;
    uint32 next_menu;
    uint32 focus_selector;
    uint32 saved_menu;
    uint32 return_entry;
    MENU_ENTRY *entry;
    uint32 selector;
    uint32 sound_id;
    sint32 player;
    sint32 kind;
    FUNCTION_MARKER(0x8006B800, "RASHCDF.BIN");
    if (!resource)
        return 0;
    if (!((sint8)menu_options_state.choice_only))
    {
        for (player = 0; player < 2 && !handled; ++player)
        {
            pad = &pad_latched[((uint32)player)];
            if (((sint8)pad->buttons[6].event) <= 0)
                continue;
            handled = 2;
            route = menu_routes.back + ((uint32)((sint16)menu_selection_state.cur_id));
            if ((*route) == 0xFFFFFFFF)
                frontend_audio_play_effect(4);
            else if (!(menu->flags & 0x400) || !((sint8)game_options.changed))
            {
                menu_selection_state.next_id = (uint16)((uint16)(*route));
                frontend_audio_play_effect(3);
                handled = 1;
                menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 4);
            }
            else
            {
                next_menu = (cur_session->race_mode == 4) ? 55 : 54;
                menu_selection_state.next_id = (uint16)next_menu;
                menu_navigation_state.return_id = (uint8)((uint8)(*route));
                menu_table = menu_headers;
                menu_table[next_menu]->parent = menu_selection_state.cur_id;
                menu_table[next_menu]->first_player = menu->first_player;
                menu_headers[next_menu]->player_count = menu->player_count;
                handled = 1;
                menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 4);
                frontend_audio_play_effect(3);
            }
        }
    }
    for (player = first_player; player < end_player && !handled; ++player)
    {
        pad = &pad_latched[((uint32)player)];
        if (pad->buttons[0].event)
        {
            resource_choice_select_prev(resource);
            handled = 2;
            menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 64);
        }
        else if (pad->buttons[1].event)
        {
            resource_choice_select_next(resource);
            handled = 2;
            menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 128);
        }
        else if (!((sint8)menu_options_state.choice_only))
        {
            if (((sint8)pad->buttons[7].event) > 0)
            {
                menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 1);
                entry = menu->entries + ((sint32)((uint32)((sint16)menu->selected)));
                kind = (sint16)entry->kind;
                handled = 2;
                sound_id = 4;
                if (kind >= 12 && kind < 14)
                {
                    selector = entry->choice_label->selector;
                    route = menu_routes.entry_forward + selector;
                    if ((*route) != 0xFFFFFFFF)
                    {
                        menu_selection_state.next_id = (uint16)((uint16)(*route));
                        handled = 1;
                        sound_id = 2;
                    }
                    else
                    {
                        route = menu_routes.entry_focus + selector;
                        if ((*route) != 0xFFFFFFFF)
                        {
                            menu->selected = (uint16)menu_find_choice_entry(menu, (uint32)((sint32)((sint16)(*route))));
                            sound_id = 2;
                        }
                        else
                        {
                            focus_selector = 0;
                            switch (selector)
                            {
                                case 35:
                                    focus_selector = 37;
                                    break;

                                case 37:
                                    focus_selector = 34;
                                    break;

                                case 41:
                                    focus_selector = 43;
                                    break;

                                case 43:
                                    if (((sint8)player_profiles[0].rider) < 18 == ((sint8)player_profiles[1].rider) < 18)
                                    {
                                        focus_selector = 41;
                                        sound_id = 4;
                                    }
                                    else
                                        focus_selector = 40;
                                    break;

                                case 50:
                                    focus_selector = 53;
                                    break;

                                case 53:
                                    focus_selector = 49;
                                    break;

                                default:
                                    break;
                            }

                            if (focus_selector)
                            {
                                menu->selected = (uint16)menu_find_choice_entry(menu, focus_selector);
                                if (selector != 43 || focus_selector != 41)
                                    sound_id = 2;
                            }
                        }
                    }
                }
                else if (kind == 17)
                {
                    route = menu_routes.object_focus + entry->slider_panel->focus_selector;
                    if ((*route) != 0xFFFFFFFF)
                    {
                        menu->selected = (uint16)menu_find_choice_entry(menu, (uint32)((sint32)((sint16)(*route))));
                        sound_id = 2;
                    }
                }
                frontend_audio_play_effect(sound_id);
            }
            else if (((sint8)pad->buttons[6].event) > 0)
            {
                handled = 2;
                route = menu_routes.back + ((uint32)((sint16)menu_selection_state.cur_id));
                if ((*route) == 0xFFFFFFFF)
                    frontend_audio_play_effect(4);
                else
                {
                    menu_selection_state.next_id = (uint16)((uint16)(*route));
                    frontend_audio_play_effect(3);
                    handled = 1;
                    menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 4);
                }
            }
            else if (((sint8)pad->buttons[4].event) > 0)
            {
                handled = 2;
                if (menu->flags & 0x100)
                {
                    if (!((sint8)menu_music_state.preview_enabled))
                        frontend_audio_play_effect(4);
                    else if (menu_music_state.resource_active)
                    {
                        frontend_audio_play(menu_music_state.selected_track);
                        menu_music_state.play_issued = (uint8)1;
                    }
                }
                else
                {
                    saved_menu = (uint8)menu_selection_state.cur_id;
                    game_options.saved_menu = (uint8)saved_menu;
                    menu_slot = menu_headers + ((uint32)((sint32)((sint8)saved_menu)));
                    return_entry = (uint8)(*menu_slot)->selected;
                    menu_selection_state.next_id = (uint16)42;
                    game_options.return_entry = (uint8)return_entry;
                    frontend_audio_play_effect(2);
                    handled = 1;
                    menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 8);
                }
            }
            else if (((sint8)pad->buttons[5].event) > 0)
            {
                handled = 2;
                if (menu->flags & 0x200)
                    frontend_audio_play_effect(4);
                else
                {
                    frontend_audio_play_effect(2);
                    menu_selection_state.next_id = (uint16)53;
                    menu_table = menu_headers;
                    menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 2);
                    menu_table[53]->parent = menu->kind;
                    menu_table[53]->first_player = menu->first_player;
                    menu_headers[53]->player_count = menu->player_count;
                }
            }
        }
    }

    return handled;
}

uint32 menu_input_resource(MENU_HEADER *menu)
{
    sint32 first_player;
    uint32 handled;
    FUNCTION_MARKER(0x8006B7BC, "RASHCDF.BIN");
    menu_options_state.choice_only = (uint8)1;
    first_player = (sint8)menu->first_player;
    handled = resource_range(menu, resource_selection_state.current_root, first_player, first_player + ((sint8)menu->player_count));
    menu_options_state.choice_only = (uint8)0;
    return handled;
}

uint32 menu_race_options(MENU_HEADER *menu)
{
    uint32 input_status;
    FUNCTION_MARKER(0x80069440, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_options_state.saved_opponents = game_options.opponents;
        menu_options_state.saved_traffic = game_options.traffic;
        menu_options_state.saved_police = game_options.police;
    }
    input_status = menu_input_default(menu);
    if (menu_navigation_state.actions == 4 && input_status == 1)
    {
        game_options.opponents = menu_options_state.saved_opponents;
        resource_choice_select_value(resource_directory[11], ((sint8)menu_options_state.saved_opponents));
        game_options.traffic = menu_options_state.saved_traffic;
        resource_choice_select_value(resource_directory[12], ((sint8)menu_options_state.saved_traffic));
        game_options.police = menu_options_state.saved_police;
        resource_choice_select_value(resource_directory[13], ((sint8)menu_options_state.saved_police));
    }
    return input_status ? input_status : 2;
}

uint32 menu_leaderboard_options(MENU_HEADER *menu)
{
    sint32 first_player;
    uint32 handled;
    FUNCTION_MARKER(0x80069560, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_options_state.leaderboard_course = game_options.course_id;
        resource_choice_select_value(resource_directory[10], ((sint8)game_options.course_id));
    }
    first_player = (sint8)menu->first_player;
    handled = pad_range(menu, first_player, (uint32)(first_player + ((sint8)menu->player_count)));
    if (handled == 1)
    {
        menu_selection_state.next_id = menu_selection_state.return_id;
        if (menu_selection_state.time_trial_complete)
            menu_reset_time_trial_setup(((sint8)game_options.turn_complete) ? 24 : 38);
    }
    return handled;
}

uint32 menu_advance_after_movie(MENU_HEADER *menu)
{
    uint32 can_advance = 0;
    FUNCTION_MARKER(0x8006AAF8, "RASHCDF.BIN");
    menu_frame_state.idle_ticks = 0;
    if (!((sint16)menu->phase))
        can_advance = !(menu_video_state.flags & 1);
    if (can_advance)
        menu_selection_state.next_id = (uint16)((uint16) * (menu_routes.forward + ((uint32)((sint16)menu_selection_state.cur_id))));
    return can_advance;
}

uint32 menu_advance_after_delay(MENU_HEADER *menu)
{
    uint32 can_advance;
    FUNCTION_MARKER(0x8006AC80, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
        return 0;
    else
    {
        read_jobs_wait(2);
        menu_frame_state.idle_ticks = 0;
        can_advance = 1;
    }
    if (can_advance)
        menu_selection_state.next_id = (uint16)((uint16) * (menu_routes.forward + ((uint32)((sint16)menu_selection_state.cur_id))));
    return can_advance;
}

uint32 menu_input_scrolling_panel(MENU_HEADER *menu)
{
    uint32 input_status;
    FUNCTION_MARKER(0x8006A838, "RASHCDF.BIN");
    menu_frame_state.idle_ticks = 0;
    if (((sint16)menu->phase) == 0x7FFF)
        menu_video_state.flags = (uint16)(menu_video_state.flags & 0xFFF7);
    input_status = menu_input_default(menu);
    if (!input_status && menu_video_state.flags & 8)
    {
        input_status = 1;
        menu_selection_state.next_id = (uint16)((uint16) * (menu_routes.forward + ((uint32)((sint16)menu_selection_state.cur_id))));
    }
    return input_status;
}

uint32 menu_input_confirmation(MENU_HEADER *menu)
{
    sint32 player;
    PAD_INPUT *pad;
    uint32 next;
    uint32 sound;
    FUNCTION_MARKER(0x8006AB58, "RASHCDF.BIN");
    if (menu->phase)
    {
        menu_navigation_state.confirm_choice = (uint8)0;
        resource_choice_select_value(resource_directory[36], 0);
    }
    for (player = (sint8)menu->first_player; player < ((sint8)menu->first_player) + ((sint8)menu->player_count); ++player)
    {
        pad = &pad_latched[((uint32)player)];
        if (((sint8)pad->buttons[7].event) > 0)
        {
            sound = 2;
            next = ((sint8)menu_navigation_state.confirm_choice) ? ((uint32)((sint8)menu_navigation_state.return_id)) : ((uint16)menu->parent);
        }
        else if (((sint8)pad->buttons[6].event) > 0)
        {
            sound = 3;
            next = menu->parent;
        }
        else
            continue;
        menu_selection_state.next_id = (uint16)next;
        frontend_audio_play_effect(sound);
        return 1;
    }

    return 2;
}

uint32 menu_input_dismiss(MENU_HEADER *menu)
{
    sint32 player;
    PAD_INPUT *pad;
    FUNCTION_MARKER(0x8006AD20, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
        menu_frame_state.idle_ticks = 0;
    for (player = ((sint8)menu->first_player); player < ((sint8)menu->first_player) + ((sint8)menu->player_count); ++player)
    {
        pad = &pad_latched[((uint32)player)];
        if (((sint8)pad->buttons[7].event) || ((sint8)pad->buttons[5].event) || ((sint8)pad->buttons[6].event) || ((sint8)pad->buttons[12].event))
        {
            frontend_audio_play_effect(3);
            menu_selection_state.next_id = menu->parent;
            return 1;
        }
    }
    if (((sint32)menu_frame_state.idle_ticks) >= 901)
    {
        menu_frame_state.idle_ticks = 0;
        frontend_audio_play_effect(3);
        menu_selection_state.next_id = menu->parent;
        return 1;
    }
    return 2;
}

uint32 menu_input_submenu(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006AE6C, "RASHCDF.BIN");
    MENU_ENTRY *item = menu->entries;
    MENU_ENTRY *selected;
    uint32 index;
    sint32 end;
    uint32 done = 0;
    if (item)
    {
        selected = item + (sint16)menu->selected;
        if (((sint32)pad_latched[0].buttons[8].held) > 0 && ((sint32)pad_latched[0].buttons[10].held) > 0 && ((sint32)pad_latched[0].buttons[11].held) > 0 && ((sint32)pad_latched[0].buttons[0].held) > 0 && ((sint32)((uint32)(sint8)pad_latched[0].buttons[7].event)) > 0 && ((uint32)selected->kind) == 12 && ((uint32)selected->choice_label->selector) == 71)
        {
            menu_selection_state.next_id = (uint16)56;
            done = 1;
        }
        index = ((sint8)menu->first_player);
        end = index + ((sint8)menu->player_count);
        while (((sint32)index) < end && !done)
        {
            if (((sint32)((uint32)(sint8)pad_latched[index].buttons[6].event)) > 0 && (*(menu_routes.back + ((uint32)(sint16)menu_selection_state.cur_id))) != 0xffffffff)
            {
                frontend_audio_play_effect(3);
                done = 1;
                menu_selection_state.next_id = ((sint8)game_options.saved_menu);
            }
            end = ((sint8)menu->first_player) + ((sint8)menu->player_count);
            ++index;
        }
    }
    if (done)
        return done;
    index = ((sint8)menu->first_player);
    return pad_range(menu, index, index + ((sint8)menu->player_count));
}

static uint32 back(MENU_HEADER *menu)
{
    MENU_HEADER *const *menu_table;
    const uint32 *route;
    uint32 current = menu_selection_state.cur_id;
    route = menu_routes.back + ((uint32)((sint32)((sint16)current)));
    if ((*route) == 0xffffffff)
    {
        frontend_audio_play_effect(4);
        return 2;
    }
    if (menu->flags & 0x400 && game_options.changed)
    {
        uint32 target = (uint32)cur_session->race_mode == 4 ? 55 : 54;
        menu_selection_state.next_id = (uint16)target;
        menu_table = menu_headers;
        menu_navigation_state.return_id = (uint8)((uint8)((uint8)*route));
        menu_table[target]->parent = (uint16)current;
        menu_table[target]->first_player = menu->first_player;
        menu_headers[target]->player_count = menu->player_count;
        menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 4));
        frontend_audio_play_effect(3);
        return 1;
    }
    route = menu_routes.back + ((uint32)((sint32)((sint16)menu_selection_state.cur_id)));
    menu_selection_state.next_id = (uint16)((uint32)((uint16)*route));
    frontend_audio_play_effect(3);
    menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 4));
    return 1;
}

static uint32 pad_range(MENU_HEADER *menu, uint32 first_player, uint32 end_player)
{
    MENU_HEADER *const *menu_slot;
    MENU_HEADER *const *menu_table;
    const uint32 *route;
    uint32 *volume_destination;
    FUNCTION_MARKER(0x8006B03C, "RASHCDF.BIN");
    uint32 player;
    if (!menu->entries)
        return 0;
    /* Back from either physical pad has priority over the configured pad range. */
    for (player = 0; player < 2; ++player)
    {
        if (((sint8)pad_latched[player].buttons[6].event) > 0)
            return back(menu);
    }
    for (player = first_player; ((sint32)player) < ((sint32)end_player); ++player)
    {
        PAD_INPUT *pad = &pad_latched[player];
        uint32 slider_limit;
        MENU_ENTRY *entry;
        uint32 slider_level;
        MENU_SLIDER *slider;
        sint32 entry_kind;
        if (pad->buttons[2].event)
        {
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 16));
            menu_select_prev_entry(menu);
            return 2;
        }
        if (pad->buttons[3].event)
        {
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 32));
            menu_select_next_entry(menu);
            return 2;
        }
        if (pad->buttons[0].event || pad->buttons[1].event)
        {
            int left = (uint32)pad->buttons[0].event != 0;
            slider = menu_volume_state.active;
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | (left ? 64 : 128)));
            if (slider)
            {
                slider_level = slider->level;
                slider_level = left ? slider_level - (uint32)slider->step : slider_level + (uint32)slider->step;
                slider->level = slider_level;
                slider = menu_volume_state.active;
                slider_limit = (left ? slider->min : slider->max);
                if (left ? ((sint32)slider->level) < ((sint32)slider_limit) : ((sint32)slider_limit) < ((sint32)slider->level))
                    slider->level = slider_limit;
                volume_destination = menu_volume_state.level;
                if (volume_destination)
                    *volume_destination = menu_volume_state.active->level;
            }
            return 2;
        }
        if (((sint8)pad->buttons[7].event) > 0)
        {
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 1));
            route = menu_routes.forward + ((uint32)((sint32)((sint16)menu_selection_state.cur_id)));
            if ((*route) != 0xffffffff)
            {
                menu_selection_state.next_id = (uint16)((uint32)((uint16)*route));
                frontend_audio_play_effect(2);
                return 1;
            }
            entry = menu->entries + ((sint32)((uint32)((sint32)((sint16)menu->selected))));
            entry_kind = ((sint16)entry->kind);
            if (entry_kind >= 12 && entry_kind < 14)
            {
                uint32 selector_offset = entry->choice_label->selector * 4;
                route = menu_routes.entry_forward + selector_offset / 4;
                if ((*route) != 0xffffffff)
                {
                    if (menu_save_action(((uint16)*route)))
                        return 2;
                    menu_selection_state.next_id = (uint16)((uint32)((uint16)*route));
                    frontend_audio_play_effect(2);
                    return 1;
                }
                route = menu_routes.entry_focus + selector_offset / 4;
            }
            else if (entry_kind == 17)
                route = menu_routes.object_focus + ((uint32)entry->slider_panel->focus_selector);
            else
            {
                frontend_audio_play_effect(4);
                return 2;
            }
            if ((*route) == 0xffffffff)
            {
                frontend_audio_play_effect(4);
                return 2;
            }
            menu->selected = (uint16)menu_find_choice_entry(menu, (uint32)((sint32)(sint16)*route));
            frontend_audio_play_effect(2);
            return 2;
        }
        if (((sint8)pad->buttons[6].event) > 0)
            return back(menu);
        if (((sint8)pad->buttons[4].event) > 0)
        {
            if (menu->flags & 0x100)
            {
                if (!menu_music_state.preview_enabled)
                    frontend_audio_play_effect(4);
                else if (menu_music_state.resource_active)
                {
                    frontend_audio_play(menu_music_state.selected_track);
                    menu_music_state.play_issued = ((uint8)1);
                }
                return 2;
            }
            uint32 saved_menu = ((uint8)menu_selection_state.cur_id);
            game_options.saved_menu = ((uint8)saved_menu);
            menu_slot = menu_headers + ((uint32)((sint32)((sint8)saved_menu)));
            uint32 return_entry = ((uint8)(*menu_slot)->selected);
            menu_selection_state.next_id = (uint16)42;
            game_options.return_entry = ((uint8)return_entry);
            frontend_audio_play_effect(2);
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 8));
            return 1;
        }
        if (((sint8)pad->buttons[5].event) > 0)
        {
            if (menu->flags & 0x200)
            {
                frontend_audio_play_effect(4);
                return 2;
            }
            frontend_audio_play_effect(2);
            menu_selection_state.next_id = (uint16)53;
            menu_table = menu_headers;
            menu_navigation_state.actions = ((uint8)(menu_navigation_state.actions | 2));
            menu_table[53]->parent = menu->kind;
            menu_table[53]->first_player = menu->first_player;
            menu_headers[53]->player_count = menu->player_count;
            return 2; /* Original deliberately returns handled, not transition. */
        }
    }
    return 0;
}

uint32 menu_input_default(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x80069418, "RASHCDF.BIN");
    sint32 first_player = ((sint8)menu->first_player);
    return pad_range(menu, first_player, first_player + ((sint8)menu->player_count));
}

static uint32 track_input(RESOURCE_ROOT *track_choices, sint32 player, sint32 end_player)
{
    uint32 handled = 0;
    PAD_INPUT *pad;
    FUNCTION_MARKER(0x8006BF18, "RASHCDF.BIN");
    if (!track_choices || player >= end_player)
        return 0;
    pad = &pad_latched[((uint32)player)];
    do
    {
        if (pad->buttons[3].event)
        {
            resource_choice_select_next(track_choices);
            handled = 2;
            menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 0x20);
        }
        else if (pad->buttons[2].event)
        {
            resource_choice_select_prev(track_choices);
            handled = 2;
            menu_navigation_state.actions = (uint8)(menu_navigation_state.actions | 0x10);
        }
        ++player;
        ++pad;
    } while (player < end_player && !handled);
    return handled;
}

uint32 menu_audio_selector(MENU_HEADER *menu)
{
    sint32 first_player = (sint8)menu->first_player;
    uint32 handled;
    FUNCTION_MARKER(0x8006BE84, "RASHCDF.BIN");
    handled = track_input(resource_directory[31], first_player, first_player + ((sint8)menu->player_count));
    if (menu_navigation_state.actions & 0x30)
    {
        resource_choice_apply(resource_directory[31]);
        resource_choice_select_value(resource_directory[32], ((sint8)audio_preferences.music_enabled[menu_music_state.selected_track]));
    }
    return handled;
}

uint32 menu_player_options(MENU_HEADER *menu)
{
    uint32 profile_idx;
    uint32 input_status;
    FUNCTION_MARKER(0x8006A390, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
        for (profile_idx = 0; profile_idx < 6; ++profile_idx)
        {
            menu_options_state.player_values[profile_idx][0] = player_profiles[profile_idx].pad_mode;
            menu_options_state.player_values[profile_idx][1] = player_profiles[profile_idx].player_option;
        }

    input_status = menu_input_default(menu);
    if (menu_navigation_state.actions == 4 && input_status == 1)
    {
        for (profile_idx = 0; profile_idx < 6; ++profile_idx)
        {
            player_profiles[profile_idx].pad_mode = menu_options_state.player_values[profile_idx][0];
            player_profiles[profile_idx].player_option = menu_options_state.player_values[profile_idx][1];
        }

        resource_choice_select_value(resource_directory[34], ((sint8)player_profiles[(uint32)((sint8)menu_navigation_state.player)].pad_mode));
        resource_choice_select_value(resource_directory[35], ((sint8)player_profiles[(uint32)((sint8)menu_navigation_state.player)].player_option));
    }
    return input_status;
}

uint32 menu_mode_options(MENU_HEADER *menu)
{
    uint32 input_status;
    FUNCTION_MARKER(0x8006A518, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_options_state.mode_values[0] = game_options.session_setting;
        menu_options_state.mode_values[1] = game_options.viewport_mode;
    }
    input_status = menu_input_default(menu);
    if (menu_navigation_state.actions == 4 && input_status == 1)
    {
        uint32 session_setting = menu_options_state.mode_values[0];
        game_options.session_setting = (uint8)session_setting;
        resource_choice_select_value(resource_directory[30], ((sint8)session_setting));
        uint32 viewport_mode = menu_options_state.mode_values[1];
        game_options.viewport_mode = (uint8)viewport_mode;
        resource_choice_select_value(resource_directory[29], ((sint8)viewport_mode));
    }
    return input_status;
}

uint32 menu_music_options(MENU_HEADER *menu)
{
    uint32 track_idx;
    uint32 handled;
    uint32 track_enabled;
    sint32 first_player;
    FUNCTION_MARKER(0x8006A610, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_options_state.track_scroll = 2;
        resource_choice_select_value(resource_directory[31], menu_music_state.selected_track);
        resource_choice_select_value(resource_directory[32], ((sint8)audio_preferences.music_enabled[menu_music_state.selected_track]));
        for (track_idx = 0; track_idx < 18; ++track_idx)
        {
            menu_options_state.track_enabled[track_idx] = audio_preferences.music_enabled[track_idx];
        }
    }
    handled = menu_audio_selector(menu);
    if (!handled)
    {
        menu_options_state.choice_only = (uint8)1;
        first_player = (sint8)menu->first_player;
        handled = resource_range(menu, resource_directory[32], first_player, first_player + ((sint8)menu->player_count));
        menu_options_state.choice_only = (uint8)0;
        resource_choice_apply(resource_directory[32]);
        if (!handled)
        {
            menu_music_state.preview_enabled = (uint8)1;
            handled = menu_input_default(menu);
            menu_music_state.preview_enabled = (uint8)0;
        }
    }
    if ((uint32)menu_navigation_state.actions == 0x20)
    {
        menu_options_state.track_scroll = (uint8)(menu_options_state.track_scroll + 1);
        if (((sint8)menu_options_state.track_scroll) >= 5)
            menu_options_state.track_scroll = 4;
    }
    else if ((uint32)menu_navigation_state.actions == 0x10)
    {
        menu_options_state.track_scroll = (uint8)(menu_options_state.track_scroll - 1);
        if (menu_options_state.track_scroll & 0x80)
            menu_options_state.track_scroll = 0;
    }
    else if ((uint32)menu_navigation_state.actions == 4 && handled == 1)
        for (track_idx = 0; track_idx < 18; ++track_idx)
        {
            track_enabled = menu_options_state.track_enabled[track_idx];
            audio_preferences.music_enabled[track_idx] = (uint8)track_enabled;
            music_track_enable(track_idx, ((sint8)track_enabled));
        }

    return handled;
}

uint32 menu_code_input(MENU_HEADER *menu)
{
    uint32 input_status = 0, column, unlock_code_idx;
    PAD_INPUT *pad;
    sint32 player;
    FUNCTION_MARKER(0x80069618, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_frame_state.idle_ticks = 0;
        menu_keyboard_state.column = 0;
        menu_keyboard_state.row = 0;
        menu_keyboard_state.cursor = 0;
        memcpy(menu_keyboard_state.text, "________", 9);
    }
    player = ((sint8)menu->first_player);
    while (player < ((sint8)menu->first_player) + ((sint8)menu->player_count) && !input_status)
    {
        pad = &pad_latched[((uint32)player)];
        if (((sint8)pad->buttons[6].event) > 0)
        {
            frontend_audio_play_effect(3);
            menu_selection_state.next_id = ((uint16) * (menu_routes.back + ((uint32)((sint32)((sint16)menu->kind)))));
            input_status = 1;
        }
        else if (((sint8)pad->buttons[7].event) > 0)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if (menu_keyboard_state.row == 4)
            {
                if (column < 9)
                    switch (column)
                    {
                        case 0:
                        case 1:
                            if ((sint32)menu_keyboard_state.cursor > 0)
                                --menu_keyboard_state.cursor;
                            break;
                        case 2:
                            if ((sint32)menu_keyboard_state.cursor < 7)
                                ++menu_keyboard_state.cursor;
                            break;
                        case 3:
                        case 4:
                            if (menu_keyboard_state.cursor < 8)
                            {
                                menu_keyboard_state.text[menu_keyboard_state.cursor] = ' ';
                                if ((sint32)menu_keyboard_state.cursor < 7)
                                    ++menu_keyboard_state.cursor;
                            }
                            break;
                        case 5:
                        case 6:
                            menu_keyboard_state.text[menu_keyboard_state.cursor] = '_';
                            if ((sint32)menu_keyboard_state.cursor > 0)
                                --menu_keyboard_state.cursor;
                            break;
                        case 7:
                        case 8:
                        {
                            if (menu_keyboard_state.text[menu_keyboard_state.cursor] == '_')
                                menu_keyboard_state.text[menu_keyboard_state.cursor] = 0;
                            else
                                menu_keyboard_state.text[menu_keyboard_state.cursor + 1] = 0;
                            strcpy(menu_keyboard_state.accepted, menu_keyboard_state.text);
                            for (unlock_code_idx = 0; unlock_code_idx < 8; ++unlock_code_idx)
                            {
                                if (!strcmp(menu_keyboard_state.accepted, keyboard_codes[unlock_code_idx]))
                                {
                                    menu_keyboard_state.unlock_flags |= 1u << unlock_code_idx;
                                    break;
                                }
                            }
                            menu_selection_state.next_id = ((uint16) * (menu_routes.forward + ((uint32)((sint32)((sint16)menu->kind)))));
                            input_status = 1;
                            break;
                        }
                    }
            }
            else
            {
                menu_keyboard_state.text[menu_keyboard_state.cursor] = menu_keyboard_keys[9 * menu_keyboard_state.row + column];
                if ((sint32)menu_keyboard_state.cursor < 7)
                    ++menu_keyboard_state.cursor;
            }
        }
        else if (pad->buttons[1].event)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if ((column == 0 || (sint32)column >= 3 && (sint32)column < 8) && menu_keyboard_state.row == 4)
                column += 2;
            else
                ++column;
            menu_keyboard_state.column = (sint32)column >= 9 ? 0 : column;
        }
        else if (pad->buttons[0].event)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if ((column == 1 || (sint32)column >= 4 && (sint32)column < 9) && menu_keyboard_state.row == 4)
                column -= 2;
            else
                --column;
            menu_keyboard_state.column = (sint32)column < 0 ? 8 : column;
        }
        else if (pad->buttons[3].event)
        {
            input_status = 2;
            ++menu_keyboard_state.row;
            if ((sint32)menu_keyboard_state.row >= 5)
                menu_keyboard_state.row = 0;
        }
        else if (pad->buttons[2].event)
        {
            input_status = 2;
            --menu_keyboard_state.row;
            if ((sint32)menu_keyboard_state.row < 0)
                menu_keyboard_state.row = 4;
        }
        ++player;
    }
    return input_status ? input_status : 2;
}

uint32 menu_record_name(MENU_HEADER *menu)
{
    uint32 input_status = 0, column, i;
    PAD_INPUT *pad;
    sint32 player;
    FUNCTION_MARKER(0x80069A8C, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_frame_state.idle_ticks = 0;
        menu_keyboard_state.column = 0;
        menu_keyboard_state.row = 0;
        menu_keyboard_state.cursor = 0;
    }
    player = ((sint8)menu->first_player);
    while (player < ((sint8)menu->first_player) + ((sint8)menu->player_count) && !input_status)
    {
        pad = &pad_latched[((uint32)player)];
        if (((sint8)pad->buttons[6].event) > 0)
        {
            frontend_audio_play_effect(3);
            menu_selection_state.next_id = 26;
            input_status = 1;
        }
        else if (((sint8)pad->buttons[7].event) > 0)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if (menu_keyboard_state.row == 4)
            {
                if (column < 9)
                    switch (column)
                    {
                        case 0:
                        case 1:
                            if ((sint32)menu_keyboard_state.cursor > 0)
                                --menu_keyboard_state.cursor;
                            break;
                        case 2:
                            if ((sint32)menu_keyboard_state.cursor < 7)
                                ++menu_keyboard_state.cursor;
                            break;
                        case 3:
                        case 4:
                            if (menu_keyboard_state.cursor < 8)
                            {
                                menu_keyboard_state.text[menu_keyboard_state.cursor] = ' ';
                                if ((sint32)menu_keyboard_state.cursor < 7)
                                    ++menu_keyboard_state.cursor;
                            }
                            break;
                        case 5:
                        case 6:
                            menu_keyboard_state.text[menu_keyboard_state.cursor] = '_';
                            if ((sint32)menu_keyboard_state.cursor > 0)
                                --menu_keyboard_state.cursor;
                            break;
                        case 7:
                        case 8:
                        {
                            uint32 position = 0, selected;
                            LEADERBOARD *board;
                            LEADERBOARD_ENTRY *entry, *prev, *next;
                            sint32 rank;
                            menu_keyboard_state.text[8] = 0;
                            selected = game_options.active_player;
                            board = &leaderboards[(uint32)((sint8)game_options.course_id) - 56];
                            for (rank = 7; rank >= 0; --rank)
                            {
                                if ((sint32)board->entries[rank].ticks >= ((sint32)player_profiles[selected].result_ticks))
                                    position = rank;
                            }
                            for (rank = 7; (sint32)position < rank; --rank)
                            {
                                prev = &board->entries[rank - 1];
                                next = &board->entries[rank];
                                next->options[2] = prev->options[2];
                                next->options[0] = prev->options[0];
                                next->options[1] = prev->options[1];
                                next->ticks = prev->ticks;
                                next->rider = prev->rider;
                                strcpy(next->name, prev->name);
                            }
                            entry = &board->entries[position];
                            entry->rider = player_profiles[selected].rider;
                            entry->ticks = player_profiles[selected].result_ticks;
                            entry->options[2] = game_options.police;
                            entry->options[0] = game_options.opponents;
                            entry->options[1] = game_options.traffic;
                            for (i = 0; i < 8; ++i)
                            {
                                if (menu_keyboard_state.text[i] == '_')
                                    menu_keyboard_state.text[i] = ' ';
                            }
                            strcpy(entry->name, menu_keyboard_state.text);
                            if (!position)
                                for (i = 0; i < 4; ++i)
                                {
                                    board->split_ticks[i] = session_state.race_timing.split_ticks[i];
                                }
                            menu_selection_state.next_id = 26;
                            input_status = 1;
                            break;
                        }
                    }
            }
            else
            {
                menu_keyboard_state.text[menu_keyboard_state.cursor] = menu_keyboard_keys[9 * menu_keyboard_state.row + column];
                if ((sint32)menu_keyboard_state.cursor < 7)
                    ++menu_keyboard_state.cursor;
            }
        }
        else if (pad->buttons[1].event)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if ((column == 0 || (sint32)column >= 3 && (sint32)column < 8) && menu_keyboard_state.row == 4)
                column += 2;
            else
                ++column;
            menu_keyboard_state.column = (sint32)column >= 9 ? 0 : column;
        }
        else if (pad->buttons[0].event)
        {
            input_status = 2;
            column = menu_keyboard_state.column;
            if ((column == 1 || (sint32)column >= 4 && (sint32)column < 9) && menu_keyboard_state.row == 4)
                column -= 2;
            else
                --column;
            menu_keyboard_state.column = (sint32)column < 0 ? 8 : column;
        }
        else if (pad->buttons[3].event)
        {
            input_status = 2;
            ++menu_keyboard_state.row;
            if ((sint32)menu_keyboard_state.row >= 5)
                menu_keyboard_state.row = 0;
        }
        else if (pad->buttons[2].event)
        {
            input_status = 2;
            --menu_keyboard_state.row;
            if ((sint32)menu_keyboard_state.row < 0)
                menu_keyboard_state.row = 4;
        }
        ++player;
    }
    return input_status ? input_status : 2;
}

void menu_slider_bind(MENU_ENTRY *entry)
{
    uint32 slot, level;
    FUNCTION_MARKER(0x80064B30, "RASHCDF.BIN");
    menu_volume_state.active = NULL;
    menu_volume_state.level = NULL;
    if (!entry || entry->kind != 17 || entry->slider_panel->focus_selector >= 6)
        return;
    slot = entry->slider_panel->slot;
    menu_volume_state.active = &menu_volume_state.sliders[slot];
    slot = entry->slider_panel->slot;
    menu_volume_state.level = &audio_preferences.levels[slot];
    level = *menu_volume_state.level;
    menu_volume_state.active->level = level;
}

MENU_SLIDER *menu_slider_find(const MENU_SLIDER_PANEL *panel)
{
    FUNCTION_MARKER(0x80064BB0, "RASHCDF.BIN");
    return panel->focus_selector < 6 ? &menu_volume_state.sliders[panel->slot] : NULL;
}

uint32 menu_volume_options(MENU_HEADER *menu)
{
    uint32 level_idx;
    uint32 level;
    uint32 input_status;
    FUNCTION_MARKER(0x80069FF0, "RASHCDF.BIN");
    if (((sint16)menu->phase) == 0x7FFF)
    {
        menu_volume_state.saved_mode = audio_preferences.sound_mode;
        for (level_idx = 0; level_idx < 7; ++level_idx)
        {
            menu_volume_state.saved[level_idx].level = audio_preferences.levels[level_idx];
            menu_volume_state.sliders[level_idx] = menu_volume_state.saved[level_idx];
            audio_levels_set(level_idx, audio_preferences.levels[level_idx]);
        }

        menu_volume_state.preview_pending = 1;
    }
    if (menu_volume_state.preview_pending)
    {
        menu_volume_state.preview_pending = 0;
        if (menu_volume_state.active)
            frontend_audio_preview(menu_volume_state.active->preview_category, (sint32)(*menu_volume_state.level));
    }
    input_status = menu_input_default(menu);
    if ((uint32)menu_navigation_state.actions == 16 || (uint32)menu_navigation_state.actions == 32)
    {
        if (menu_volume_state.active)
            frontend_audio_preview_stop();
        menu_volume_state.preview_pending = 1;
    }
    else if ((uint32)menu_navigation_state.actions == 64 || (uint32)menu_navigation_state.actions == 128)
    {
        switch ((sint32)menu_volume_state.active->preview_category)
        {
            case 0:
                audio_levels_set(5, (sint32)(*menu_volume_state.level));
                break;

            case 1:
                audio_levels_set(3, (sint32)(*menu_volume_state.level));
                break;

            case 2:
                audio_levels_set(0, (sint32)(*menu_volume_state.level));
                break;

            case 3:
                audio_levels_set(1, (sint32)(*menu_volume_state.level));
                break;

            case 4:
                audio_levels_set(2, (sint32)(*menu_volume_state.level));
                break;

            case 5:
                audio_levels_set(4, (sint32)(*menu_volume_state.level));
                break;

            default:
                break;
        }

        if (menu_volume_state.active)
            frontend_audio_preview(menu_volume_state.active->preview_category, (sint32)(*menu_volume_state.level));
    }
    else if ((uint32)menu_navigation_state.actions == 1 && input_status == 1)
    {
        frontend_audio_preview_stop();
        for (level_idx = 0; level_idx < 7; ++level_idx)
        {
            level = menu_volume_state.sliders[level_idx].level;
            menu_volume_state.saved[level_idx].level = level;
            audio_preferences.levels[level_idx] = level;
            audio_levels_set(level_idx, level);
        }
    }
    else if ((uint32)menu_navigation_state.actions == 4 && input_status == 1)
    {
        frontend_audio_preview_stop();
        audio_preferences.sound_mode = menu_volume_state.saved_mode;
        resource_choice_select_value(resource_directory[28], ((sint8)menu_volume_state.saved_mode));
        for (level_idx = 0; level_idx < 7; ++level_idx)
        {
            level = menu_volume_state.saved[level_idx].level;
            audio_preferences.levels[level_idx] = level;
            audio_levels_set(level_idx, level);
        }
    }
    return input_status;
}

uint32 menu_input_attract(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006A8FC, "RASHCDF.BIN");
    static const uint8 offsets[] = {7, 6, 4, 5, 3, 2, 0, 1, 12, 13, 8, 9, 10, 11};
    sint32 index, end;
    PAD_INPUT *pad;
    uint32 i, current;
    uint32 phase = menu->phase;
    menu_frame_state.idle_ticks = 0;
    if (phase)
        return 0;
    if (!(menu_video_state.flags & 1))
    {
        current = menu_selection_state.cur_id;
        if (current & 0x8000)
            current |= 0xffff0000;
        menu_selection_state.next_id = (uint16)((uint16) * (menu_routes.forward + current));
        return 1;
    }
    index = ((sint8)menu->first_player);
    end = index + ((sint8)menu->player_count);
    pad = &pad_latched[((uint32)index)];
    while (index < end)
    {
        for (i = 0; i < sizeof offsets; ++i)
        {
            if (((sint8)pad->buttons[offsets[i]].event) > 0)
            {
                frontend_audio_play_effect(2);
                menu_video_state.flags = ((uint16)(menu_video_state.flags | 4));
                break;
            }
        }
        end = ((sint8)menu->first_player) + ((sint8)menu->player_count);
        ++index;
        ++pad;
    }
    return 0;
}

static sint32 find_available_option(const RESOURCE_ROOT *resource);

/* Shared traversal verified separately against both 128-byte MIPS functions.
 * 64154 compares record+2 to an input halfword; 641D4 compares record+0 to 4. */

static const RESOURCE_RECORD resource_records[880] = {
    {16, 11, &menu_info_texts[0],   0,                      0               },
    {16, 12, &menu_info_texts[1],   0,                      0               },
    {8,  48, 0,                     &resource_sprites[0],   0               },
    {16, 22, &menu_info_texts[2],   0,                      0               },
    {16, 23, &menu_info_texts[3],   0,                      0               },
    {16, 24, &menu_info_texts[4],   0,                      0               },
    {16, 25, &menu_info_texts[5],   0,                      0               },
    {16, 11, &menu_info_texts[6],   0,                      0               },
    {16, 12, &menu_info_texts[7],   0,                      0               },
    {8,  48, 0,                     &resource_sprites[1],   0               },
    {16, 22, &menu_info_texts[8],   0,                      0               },
    {16, 23, &menu_info_texts[9],   0,                      0               },
    {16, 24, &menu_info_texts[10],  0,                      0               },
    {16, 25, &menu_info_texts[11],  0,                      0               },
    {16, 11, &menu_info_texts[12],  0,                      0               },
    {16, 12, &menu_info_texts[13],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[2],   0               },
    {16, 22, &menu_info_texts[14],  0,                      0               },
    {16, 23, &menu_info_texts[15],  0,                      0               },
    {16, 24, &menu_info_texts[16],  0,                      0               },
    {16, 25, &menu_info_texts[17],  0,                      0               },
    {16, 11, &menu_info_texts[18],  0,                      0               },
    {16, 12, &menu_info_texts[19],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[3],   0               },
    {16, 22, &menu_info_texts[20],  0,                      0               },
    {16, 23, &menu_info_texts[21],  0,                      0               },
    {16, 24, &menu_info_texts[22],  0,                      0               },
    {16, 25, &menu_info_texts[23],  0,                      0               },
    {16, 11, &menu_info_texts[24],  0,                      0               },
    {16, 12, &menu_info_texts[25],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[4],   0               },
    {16, 22, &menu_info_texts[26],  0,                      0               },
    {16, 23, &menu_info_texts[27],  0,                      0               },
    {16, 24, &menu_info_texts[28],  0,                      0               },
    {16, 25, &menu_info_texts[29],  0,                      0               },
    {16, 11, &menu_info_texts[30],  0,                      0               },
    {16, 12, &menu_info_texts[31],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[5],   0               },
    {16, 22, &menu_info_texts[32],  0,                      0               },
    {16, 23, &menu_info_texts[33],  0,                      0               },
    {16, 24, &menu_info_texts[34],  0,                      0               },
    {16, 25, &menu_info_texts[35],  0,                      0               },
    {16, 11, &menu_info_texts[36],  0,                      0               },
    {16, 12, &menu_info_texts[37],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[6],   0               },
    {16, 22, &menu_info_texts[38],  0,                      0               },
    {16, 23, &menu_info_texts[39],  0,                      0               },
    {16, 24, &menu_info_texts[40],  0,                      0               },
    {16, 25, &menu_info_texts[41],  0,                      0               },
    {16, 11, &menu_info_texts[42],  0,                      0               },
    {16, 12, &menu_info_texts[43],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[7],   0               },
    {16, 22, &menu_info_texts[44],  0,                      0               },
    {16, 23, &menu_info_texts[45],  0,                      0               },
    {16, 24, &menu_info_texts[46],  0,                      0               },
    {16, 25, &menu_info_texts[47],  0,                      0               },
    {16, 11, &menu_info_texts[48],  0,                      0               },
    {16, 12, &menu_info_texts[49],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[8],   0               },
    {16, 22, &menu_info_texts[50],  0,                      0               },
    {16, 23, &menu_info_texts[51],  0,                      0               },
    {16, 24, &menu_info_texts[52],  0,                      0               },
    {16, 25, &menu_info_texts[53],  0,                      0               },
    {16, 11, &menu_info_texts[54],  0,                      0               },
    {16, 12, &menu_info_texts[55],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[9],   0               },
    {16, 22, &menu_info_texts[56],  0,                      0               },
    {16, 23, &menu_info_texts[57],  0,                      0               },
    {16, 24, &menu_info_texts[58],  0,                      0               },
    {16, 25, &menu_info_texts[59],  0,                      0               },
    {16, 11, &menu_info_texts[60],  0,                      0               },
    {16, 12, &menu_info_texts[61],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[10],  0               },
    {16, 22, &menu_info_texts[62],  0,                      0               },
    {16, 23, &menu_info_texts[63],  0,                      0               },
    {16, 24, &menu_info_texts[64],  0,                      0               },
    {16, 25, &menu_info_texts[65],  0,                      0               },
    {16, 11, &menu_info_texts[66],  0,                      0               },
    {16, 12, &menu_info_texts[67],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[11],  0               },
    {16, 22, &menu_info_texts[68],  0,                      0               },
    {16, 23, &menu_info_texts[69],  0,                      0               },
    {16, 24, &menu_info_texts[70],  0,                      0               },
    {16, 25, &menu_info_texts[71],  0,                      0               },
    {16, 11, &menu_info_texts[72],  0,                      0               },
    {16, 12, &menu_info_texts[73],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[12],  0               },
    {16, 22, &menu_info_texts[74],  0,                      0               },
    {16, 23, &menu_info_texts[75],  0,                      0               },
    {16, 24, &menu_info_texts[76],  0,                      0               },
    {16, 25, &menu_info_texts[77],  0,                      0               },
    {16, 11, &menu_info_texts[78],  0,                      0               },
    {16, 12, &menu_info_texts[79],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[13],  0               },
    {16, 22, &menu_info_texts[80],  0,                      0               },
    {16, 23, &menu_info_texts[81],  0,                      0               },
    {16, 24, &menu_info_texts[82],  0,                      0               },
    {16, 25, &menu_info_texts[83],  0,                      0               },
    {16, 11, &menu_info_texts[84],  0,                      0               },
    {16, 12, &menu_info_texts[85],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[14],  0               },
    {16, 22, &menu_info_texts[86],  0,                      0               },
    {16, 23, &menu_info_texts[87],  0,                      0               },
    {16, 24, &menu_info_texts[88],  0,                      0               },
    {16, 25, &menu_info_texts[89],  0,                      0               },
    {16, 11, &menu_info_texts[90],  0,                      0               },
    {16, 12, &menu_info_texts[91],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[15],  0               },
    {16, 22, &menu_info_texts[92],  0,                      0               },
    {16, 23, &menu_info_texts[93],  0,                      0               },
    {16, 24, &menu_info_texts[94],  0,                      0               },
    {16, 25, &menu_info_texts[95],  0,                      0               },
    {16, 11, &menu_info_texts[96],  0,                      0               },
    {16, 12, &menu_info_texts[97],  0,                      0               },
    {8,  48, 0,                     &resource_sprites[16],  0               },
    {16, 22, &menu_info_texts[98],  0,                      0               },
    {16, 23, &menu_info_texts[99],  0,                      0               },
    {16, 24, &menu_info_texts[100], 0,                      0               },
    {16, 25, &menu_info_texts[101], 0,                      0               },
    {16, 11, &menu_info_texts[102], 0,                      0               },
    {16, 12, &menu_info_texts[103], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[17],  0               },
    {16, 22, &menu_info_texts[104], 0,                      0               },
    {16, 23, &menu_info_texts[105], 0,                      0               },
    {16, 24, &menu_info_texts[106], 0,                      0               },
    {16, 25, &menu_info_texts[107], 0,                      0               },
    {16, 11, &menu_info_texts[108], 0,                      0               },
    {16, 12, &menu_info_texts[109], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[18],  0               },
    {16, 22, &menu_info_texts[110], 0,                      0               },
    {16, 23, &menu_info_texts[111], 0,                      0               },
    {16, 24, &menu_info_texts[112], 0,                      0               },
    {16, 25, &menu_info_texts[113], 0,                      0               },
    {16, 11, &menu_info_texts[114], 0,                      0               },
    {16, 12, &menu_info_texts[115], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[19],  0               },
    {16, 22, &menu_info_texts[116], 0,                      0               },
    {16, 23, &menu_info_texts[117], 0,                      0               },
    {16, 24, &menu_info_texts[118], 0,                      0               },
    {16, 25, &menu_info_texts[119], 0,                      0               },
    {16, 11, &menu_info_texts[120], 0,                      0               },
    {16, 12, &menu_info_texts[121], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[20],  0               },
    {16, 22, &menu_info_texts[122], 0,                      0               },
    {16, 23, &menu_info_texts[123], 0,                      0               },
    {16, 24, &menu_info_texts[124], 0,                      0               },
    {16, 25, &menu_info_texts[125], 0,                      0               },
    {16, 11, &menu_info_texts[126], 0,                      0               },
    {16, 12, &menu_info_texts[127], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[21],  0               },
    {16, 22, &menu_info_texts[128], 0,                      0               },
    {16, 23, &menu_info_texts[129], 0,                      0               },
    {16, 24, &menu_info_texts[130], 0,                      0               },
    {16, 25, &menu_info_texts[131], 0,                      0               },
    {16, 11, &menu_info_texts[132], 0,                      0               },
    {16, 12, &menu_info_texts[133], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[22],  0               },
    {16, 22, &menu_info_texts[134], 0,                      0               },
    {16, 23, &menu_info_texts[135], 0,                      0               },
    {16, 24, &menu_info_texts[136], 0,                      0               },
    {16, 25, &menu_info_texts[137], 0,                      0               },
    {16, 11, &menu_info_texts[138], 0,                      0               },
    {16, 12, &menu_info_texts[139], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[23],  0               },
    {16, 22, &menu_info_texts[140], 0,                      0               },
    {16, 23, &menu_info_texts[141], 0,                      0               },
    {16, 24, &menu_info_texts[142], 0,                      0               },
    {16, 25, &menu_info_texts[143], 0,                      0               },
    {16, 11, &menu_info_texts[144], 0,                      0               },
    {16, 12, &menu_info_texts[145], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[24],  0               },
    {16, 22, &menu_info_texts[146], 0,                      0               },
    {16, 23, &menu_info_texts[147], 0,                      0               },
    {16, 24, &menu_info_texts[148], 0,                      0               },
    {16, 25, &menu_info_texts[149], 0,                      0               },
    {16, 11, &menu_info_texts[150], 0,                      0               },
    {16, 12, &menu_info_texts[151], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[25],  0               },
    {16, 22, &menu_info_texts[152], 0,                      0               },
    {16, 23, &menu_info_texts[153], 0,                      0               },
    {16, 24, &menu_info_texts[154], 0,                      0               },
    {16, 25, &menu_info_texts[155], 0,                      0               },
    {16, 11, &menu_info_texts[156], 0,                      0               },
    {16, 12, &menu_info_texts[157], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[26],  0               },
    {16, 22, &menu_info_texts[158], 0,                      0               },
    {16, 23, &menu_info_texts[159], 0,                      0               },
    {16, 24, &menu_info_texts[160], 0,                      0               },
    {16, 25, &menu_info_texts[161], 0,                      0               },
    {16, 11, &menu_info_texts[162], 0,                      0               },
    {16, 12, &menu_info_texts[163], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[27],  0               },
    {16, 22, &menu_info_texts[164], 0,                      0               },
    {16, 23, &menu_info_texts[165], 0,                      0               },
    {16, 24, &menu_info_texts[166], 0,                      0               },
    {16, 25, &menu_info_texts[167], 0,                      0               },
    {16, 11, &menu_info_texts[168], 0,                      0               },
    {16, 12, &menu_info_texts[169], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[28],  0               },
    {16, 22, &menu_info_texts[170], 0,                      0               },
    {16, 23, &menu_info_texts[171], 0,                      0               },
    {16, 24, &menu_info_texts[172], 0,                      0               },
    {16, 25, &menu_info_texts[173], 0,                      0               },
    {16, 11, &menu_info_texts[174], 0,                      0               },
    {16, 12, &menu_info_texts[175], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[29],  0               },
    {16, 22, &menu_info_texts[176], 0,                      0               },
    {16, 23, &menu_info_texts[177], 0,                      0               },
    {16, 24, &menu_info_texts[178], 0,                      0               },
    {16, 25, &menu_info_texts[179], 0,                      0               },
    {16, 11, &menu_info_texts[180], 0,                      0               },
    {16, 12, &menu_info_texts[181], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[30],  0               },
    {16, 22, &menu_info_texts[182], 0,                      0               },
    {16, 23, &menu_info_texts[183], 0,                      0               },
    {16, 24, &menu_info_texts[184], 0,                      0               },
    {16, 25, &menu_info_texts[185], 0,                      0               },
    {16, 11, &menu_info_texts[186], 0,                      0               },
    {16, 12, &menu_info_texts[187], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[31],  0               },
    {16, 22, &menu_info_texts[188], 0,                      0               },
    {16, 23, &menu_info_texts[189], 0,                      0               },
    {16, 24, &menu_info_texts[190], 0,                      0               },
    {16, 25, &menu_info_texts[191], 0,                      0               },
    {16, 11, &menu_info_texts[192], 0,                      0               },
    {16, 12, &menu_info_texts[193], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[32],  0               },
    {16, 22, &menu_info_texts[194], 0,                      0               },
    {16, 23, &menu_info_texts[195], 0,                      0               },
    {16, 24, &menu_info_texts[196], 0,                      0               },
    {16, 25, &menu_info_texts[197], 0,                      0               },
    {16, 11, &menu_info_texts[198], 0,                      0               },
    {16, 12, &menu_info_texts[199], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[33],  0               },
    {16, 22, &menu_info_texts[200], 0,                      0               },
    {16, 23, &menu_info_texts[201], 0,                      0               },
    {16, 24, &menu_info_texts[202], 0,                      0               },
    {16, 25, &menu_info_texts[203], 0,                      0               },
    {16, 11, &menu_info_texts[204], 0,                      0               },
    {16, 12, &menu_info_texts[205], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[34],  0               },
    {16, 22, &menu_info_texts[206], 0,                      0               },
    {16, 23, &menu_info_texts[207], 0,                      0               },
    {16, 24, &menu_info_texts[208], 0,                      0               },
    {16, 25, &menu_info_texts[209], 0,                      0               },
    {16, 11, &menu_info_texts[210], 0,                      0               },
    {16, 12, &menu_info_texts[211], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[35],  0               },
    {16, 22, &menu_info_texts[212], 0,                      0               },
    {16, 23, &menu_info_texts[213], 0,                      0               },
    {16, 24, &menu_info_texts[214], 0,                      0               },
    {16, 25, &menu_info_texts[215], 0,                      0               },
    {16, 11, &menu_info_texts[216], 0,                      0               },
    {16, 12, &menu_info_texts[217], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[36],  0               },
    {16, 22, &menu_info_texts[218], 0,                      0               },
    {16, 23, &menu_info_texts[219], 0,                      0               },
    {16, 24, &menu_info_texts[220], 0,                      0               },
    {16, 25, &menu_info_texts[221], 0,                      0               },
    {16, 11, &menu_info_texts[222], 0,                      0               },
    {16, 12, &menu_info_texts[223], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[37],  0               },
    {16, 22, &menu_info_texts[224], 0,                      0               },
    {16, 23, &menu_info_texts[225], 0,                      0               },
    {16, 24, &menu_info_texts[226], 0,                      0               },
    {16, 25, &menu_info_texts[227], 0,                      0               },
    {16, 11, &menu_info_texts[228], 0,                      0               },
    {16, 12, &menu_info_texts[229], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[38],  0               },
    {16, 22, &menu_info_texts[230], 0,                      0               },
    {16, 23, &menu_info_texts[231], 0,                      0               },
    {16, 24, &menu_info_texts[232], 0,                      0               },
    {16, 25, &menu_info_texts[233], 0,                      0               },
    {16, 11, &menu_info_texts[234], 0,                      0               },
    {16, 12, &menu_info_texts[235], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[39],  0               },
    {16, 22, &menu_info_texts[236], 0,                      0               },
    {16, 23, &menu_info_texts[237], 0,                      0               },
    {16, 24, &menu_info_texts[238], 0,                      0               },
    {16, 25, &menu_info_texts[239], 0,                      0               },
    {16, 11, &menu_info_texts[240], 0,                      0               },
    {16, 12, &menu_info_texts[241], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[40],  0               },
    {16, 22, &menu_info_texts[242], 0,                      0               },
    {16, 23, &menu_info_texts[243], 0,                      0               },
    {16, 24, &menu_info_texts[244], 0,                      0               },
    {16, 25, &menu_info_texts[245], 0,                      0               },
    {16, 11, &menu_info_texts[246], 0,                      0               },
    {16, 12, &menu_info_texts[247], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[41],  0               },
    {16, 22, &menu_info_texts[248], 0,                      0               },
    {16, 23, &menu_info_texts[249], 0,                      0               },
    {16, 24, &menu_info_texts[250], 0,                      0               },
    {16, 25, &menu_info_texts[251], 0,                      0               },
    {16, 11, &menu_info_texts[252], 0,                      0               },
    {16, 12, &menu_info_texts[253], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[42],  0               },
    {16, 22, &menu_info_texts[254], 0,                      0               },
    {16, 23, &menu_info_texts[255], 0,                      0               },
    {16, 24, &menu_info_texts[256], 0,                      0               },
    {16, 25, &menu_info_texts[257], 0,                      0               },
    {16, 11, &menu_info_texts[258], 0,                      0               },
    {16, 12, &menu_info_texts[259], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[43],  0               },
    {16, 22, &menu_info_texts[260], 0,                      0               },
    {16, 23, &menu_info_texts[261], 0,                      0               },
    {16, 24, &menu_info_texts[262], 0,                      0               },
    {16, 25, &menu_info_texts[263], 0,                      0               },
    {16, 11, &menu_info_texts[264], 0,                      0               },
    {16, 12, &menu_info_texts[265], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[44],  0               },
    {16, 22, &menu_info_texts[266], 0,                      0               },
    {16, 23, &menu_info_texts[267], 0,                      0               },
    {16, 24, &menu_info_texts[268], 0,                      0               },
    {16, 25, &menu_info_texts[269], 0,                      0               },
    {16, 11, &menu_info_texts[270], 0,                      0               },
    {16, 12, &menu_info_texts[271], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[45],  0               },
    {16, 22, &menu_info_texts[272], 0,                      0               },
    {16, 23, &menu_info_texts[273], 0,                      0               },
    {16, 24, &menu_info_texts[274], 0,                      0               },
    {16, 25, &menu_info_texts[275], 0,                      0               },
    {16, 11, &menu_info_texts[276], 0,                      0               },
    {16, 12, &menu_info_texts[277], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[46],  0               },
    {16, 22, &menu_info_texts[278], 0,                      0               },
    {16, 23, &menu_info_texts[279], 0,                      0               },
    {16, 24, &menu_info_texts[280], 0,                      0               },
    {16, 25, &menu_info_texts[281], 0,                      0               },
    {16, 11, &menu_info_texts[282], 0,                      0               },
    {16, 12, &menu_info_texts[283], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[47],  0               },
    {16, 22, &menu_info_texts[284], 0,                      0               },
    {16, 23, &menu_info_texts[285], 0,                      0               },
    {16, 24, &menu_info_texts[286], 0,                      0               },
    {16, 25, &menu_info_texts[287], 0,                      0               },
    {16, 11, &menu_info_texts[288], 0,                      0               },
    {16, 12, &menu_info_texts[289], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[48],  0               },
    {16, 22, &menu_info_texts[290], 0,                      0               },
    {16, 23, &menu_info_texts[291], 0,                      0               },
    {16, 24, &menu_info_texts[292], 0,                      0               },
    {16, 25, &menu_info_texts[293], 0,                      0               },
    {16, 11, &menu_info_texts[294], 0,                      0               },
    {16, 12, &menu_info_texts[295], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[49],  0               },
    {16, 22, &menu_info_texts[296], 0,                      0               },
    {16, 23, &menu_info_texts[297], 0,                      0               },
    {16, 24, &menu_info_texts[298], 0,                      0               },
    {16, 25, &menu_info_texts[299], 0,                      0               },
    {16, 11, &menu_info_texts[300], 0,                      0               },
    {16, 12, &menu_info_texts[301], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[50],  0               },
    {16, 22, &menu_info_texts[302], 0,                      0               },
    {16, 23, &menu_info_texts[303], 0,                      0               },
    {16, 24, &menu_info_texts[304], 0,                      0               },
    {16, 25, &menu_info_texts[305], 0,                      0               },
    {16, 11, &menu_info_texts[306], 0,                      0               },
    {16, 12, &menu_info_texts[307], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[51],  0               },
    {16, 22, &menu_info_texts[308], 0,                      0               },
    {16, 23, &menu_info_texts[309], 0,                      0               },
    {16, 24, &menu_info_texts[310], 0,                      0               },
    {16, 25, &menu_info_texts[311], 0,                      0               },
    {16, 11, &menu_info_texts[312], 0,                      0               },
    {16, 12, &menu_info_texts[313], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[52],  0               },
    {16, 22, &menu_info_texts[314], 0,                      0               },
    {16, 23, &menu_info_texts[315], 0,                      0               },
    {16, 24, &menu_info_texts[316], 0,                      0               },
    {16, 25, &menu_info_texts[317], 0,                      0               },
    {16, 11, &menu_info_texts[318], 0,                      0               },
    {16, 12, &menu_info_texts[319], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[53],  0               },
    {16, 22, &menu_info_texts[320], 0,                      0               },
    {16, 23, &menu_info_texts[321], 0,                      0               },
    {16, 24, &menu_info_texts[322], 0,                      0               },
    {16, 25, &menu_info_texts[323], 0,                      0               },
    {16, 11, &menu_info_texts[324], 0,                      0               },
    {16, 12, &menu_info_texts[325], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[54],  0               },
    {16, 22, &menu_info_texts[326], 0,                      0               },
    {16, 23, &menu_info_texts[327], 0,                      0               },
    {16, 24, &menu_info_texts[328], 0,                      0               },
    {16, 25, &menu_info_texts[329], 0,                      0               },
    {16, 11, &menu_info_texts[330], 0,                      0               },
    {16, 12, &menu_info_texts[331], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[55],  0               },
    {16, 22, &menu_info_texts[332], 0,                      0               },
    {16, 23, &menu_info_texts[333], 0,                      0               },
    {16, 24, &menu_info_texts[334], 0,                      0               },
    {16, 25, &menu_info_texts[335], 0,                      0               },
    {16, 11, &menu_info_texts[336], 0,                      0               },
    {16, 12, &menu_info_texts[337], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[56],  0               },
    {16, 22, &menu_info_texts[338], 0,                      0               },
    {16, 23, &menu_info_texts[339], 0,                      0               },
    {16, 24, &menu_info_texts[340], 0,                      0               },
    {16, 25, &menu_info_texts[341], 0,                      0               },
    {16, 11, &menu_info_texts[342], 0,                      0               },
    {16, 12, &menu_info_texts[343], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[57],  0               },
    {16, 22, &menu_info_texts[344], 0,                      0               },
    {16, 23, &menu_info_texts[345], 0,                      0               },
    {16, 24, &menu_info_texts[346], 0,                      0               },
    {16, 25, &menu_info_texts[347], 0,                      0               },
    {16, 11, &menu_info_texts[348], 0,                      0               },
    {16, 12, &menu_info_texts[349], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[58],  0               },
    {16, 22, &menu_info_texts[350], 0,                      0               },
    {16, 23, &menu_info_texts[351], 0,                      0               },
    {16, 24, &menu_info_texts[352], 0,                      0               },
    {16, 25, &menu_info_texts[353], 0,                      0               },
    {16, 11, &menu_info_texts[354], 0,                      0               },
    {16, 12, &menu_info_texts[355], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[59],  0               },
    {16, 22, &menu_info_texts[356], 0,                      0               },
    {16, 23, &menu_info_texts[357], 0,                      0               },
    {16, 24, &menu_info_texts[358], 0,                      0               },
    {16, 25, &menu_info_texts[359], 0,                      0               },
    {16, 11, &menu_info_texts[360], 0,                      0               },
    {16, 12, &menu_info_texts[361], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[60],  0               },
    {16, 22, &menu_info_texts[362], 0,                      0               },
    {16, 23, &menu_info_texts[363], 0,                      0               },
    {16, 24, &menu_info_texts[364], 0,                      0               },
    {16, 25, &menu_info_texts[365], 0,                      0               },
    {16, 11, &menu_info_texts[366], 0,                      0               },
    {16, 12, &menu_info_texts[367], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[61],  0               },
    {16, 22, &menu_info_texts[368], 0,                      0               },
    {16, 23, &menu_info_texts[369], 0,                      0               },
    {16, 24, &menu_info_texts[370], 0,                      0               },
    {16, 25, &menu_info_texts[371], 0,                      0               },
    {16, 11, &menu_info_texts[372], 0,                      0               },
    {16, 12, &menu_info_texts[373], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[62],  0               },
    {16, 22, &menu_info_texts[374], 0,                      0               },
    {16, 23, &menu_info_texts[375], 0,                      0               },
    {16, 24, &menu_info_texts[376], 0,                      0               },
    {16, 25, &menu_info_texts[377], 0,                      0               },
    {16, 11, &menu_info_texts[378], 0,                      0               },
    {16, 12, &menu_info_texts[379], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[63],  0               },
    {16, 22, &menu_info_texts[380], 0,                      0               },
    {16, 23, &menu_info_texts[381], 0,                      0               },
    {16, 24, &menu_info_texts[382], 0,                      0               },
    {16, 25, &menu_info_texts[383], 0,                      0               },
    {16, 11, &menu_info_texts[384], 0,                      0               },
    {16, 12, &menu_info_texts[385], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[64],  0               },
    {16, 22, &menu_info_texts[386], 0,                      0               },
    {16, 23, &menu_info_texts[387], 0,                      0               },
    {16, 24, &menu_info_texts[388], 0,                      0               },
    {16, 25, &menu_info_texts[389], 0,                      0               },
    {16, 11, &menu_info_texts[390], 0,                      0               },
    {16, 12, &menu_info_texts[391], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[65],  0               },
    {16, 22, &menu_info_texts[392], 0,                      0               },
    {16, 23, &menu_info_texts[393], 0,                      0               },
    {16, 24, &menu_info_texts[394], 0,                      0               },
    {16, 25, &menu_info_texts[395], 0,                      0               },
    {16, 11, &menu_info_texts[396], 0,                      0               },
    {16, 12, &menu_info_texts[397], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[66],  0               },
    {16, 22, &menu_info_texts[398], 0,                      0               },
    {16, 23, &menu_info_texts[399], 0,                      0               },
    {16, 24, &menu_info_texts[400], 0,                      0               },
    {16, 25, &menu_info_texts[401], 0,                      0               },
    {16, 11, &menu_info_texts[402], 0,                      0               },
    {16, 12, &menu_info_texts[403], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[67],  0               },
    {16, 22, &menu_info_texts[404], 0,                      0               },
    {16, 23, &menu_info_texts[405], 0,                      0               },
    {16, 24, &menu_info_texts[406], 0,                      0               },
    {16, 25, &menu_info_texts[407], 0,                      0               },
    {16, 11, &menu_info_texts[408], 0,                      0               },
    {16, 12, &menu_info_texts[409], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[68],  0               },
    {16, 22, &menu_info_texts[410], 0,                      0               },
    {16, 23, &menu_info_texts[411], 0,                      0               },
    {16, 24, &menu_info_texts[412], 0,                      0               },
    {16, 25, &menu_info_texts[413], 0,                      0               },
    {16, 11, &menu_info_texts[414], 0,                      0               },
    {16, 12, &menu_info_texts[415], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[69],  0               },
    {16, 22, &menu_info_texts[416], 0,                      0               },
    {16, 23, &menu_info_texts[417], 0,                      0               },
    {16, 24, &menu_info_texts[418], 0,                      0               },
    {16, 25, &menu_info_texts[419], 0,                      0               },
    {16, 11, &menu_info_texts[420], 0,                      0               },
    {16, 12, &menu_info_texts[421], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[70],  0               },
    {16, 22, &menu_info_texts[422], 0,                      0               },
    {16, 23, &menu_info_texts[423], 0,                      0               },
    {16, 24, &menu_info_texts[424], 0,                      0               },
    {16, 25, &menu_info_texts[425], 0,                      0               },
    {16, 11, &menu_info_texts[426], 0,                      0               },
    {16, 12, &menu_info_texts[427], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[71],  0               },
    {16, 22, &menu_info_texts[428], 0,                      0               },
    {16, 23, &menu_info_texts[429], 0,                      0               },
    {16, 24, &menu_info_texts[430], 0,                      0               },
    {16, 25, &menu_info_texts[431], 0,                      0               },
    {16, 11, &menu_info_texts[432], 0,                      0               },
    {16, 12, &menu_info_texts[433], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[72],  0               },
    {16, 22, &menu_info_texts[434], 0,                      0               },
    {16, 23, &menu_info_texts[435], 0,                      0               },
    {16, 24, &menu_info_texts[436], 0,                      0               },
    {16, 25, &menu_info_texts[437], 0,                      0               },
    {16, 11, &menu_info_texts[438], 0,                      0               },
    {16, 12, &menu_info_texts[439], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[73],  0               },
    {16, 22, &menu_info_texts[440], 0,                      0               },
    {16, 23, &menu_info_texts[441], 0,                      0               },
    {16, 24, &menu_info_texts[442], 0,                      0               },
    {16, 25, &menu_info_texts[443], 0,                      0               },
    {16, 11, &menu_info_texts[444], 0,                      0               },
    {16, 12, &menu_info_texts[445], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[74],  0               },
    {16, 22, &menu_info_texts[446], 0,                      0               },
    {16, 23, &menu_info_texts[447], 0,                      0               },
    {16, 24, &menu_info_texts[448], 0,                      0               },
    {16, 25, &menu_info_texts[449], 0,                      0               },
    {16, 11, &menu_info_texts[450], 0,                      0               },
    {16, 12, &menu_info_texts[451], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[75],  0               },
    {16, 22, &menu_info_texts[452], 0,                      0               },
    {16, 23, &menu_info_texts[453], 0,                      0               },
    {16, 24, &menu_info_texts[454], 0,                      0               },
    {16, 25, &menu_info_texts[455], 0,                      0               },
    {16, 11, &menu_info_texts[456], 0,                      0               },
    {16, 12, &menu_info_texts[457], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[76],  0               },
    {16, 22, &menu_info_texts[458], 0,                      0               },
    {16, 23, &menu_info_texts[459], 0,                      0               },
    {16, 24, &menu_info_texts[460], 0,                      0               },
    {16, 25, &menu_info_texts[461], 0,                      0               },
    {16, 11, &menu_info_texts[462], 0,                      0               },
    {16, 12, &menu_info_texts[463], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[77],  0               },
    {16, 22, &menu_info_texts[464], 0,                      0               },
    {16, 23, &menu_info_texts[465], 0,                      0               },
    {16, 24, &menu_info_texts[466], 0,                      0               },
    {16, 25, &menu_info_texts[467], 0,                      0               },
    {16, 11, &menu_info_texts[468], 0,                      0               },
    {16, 12, &menu_info_texts[469], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[78],  0               },
    {16, 22, &menu_info_texts[470], 0,                      0               },
    {16, 23, &menu_info_texts[471], 0,                      0               },
    {16, 24, &menu_info_texts[472], 0,                      0               },
    {16, 25, &menu_info_texts[473], 0,                      0               },
    {16, 11, &menu_info_texts[474], 0,                      0               },
    {16, 12, &menu_info_texts[475], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[79],  0               },
    {16, 22, &menu_info_texts[476], 0,                      0               },
    {16, 23, &menu_info_texts[477], 0,                      0               },
    {16, 24, &menu_info_texts[478], 0,                      0               },
    {16, 25, &menu_info_texts[479], 0,                      0               },
    {16, 11, &menu_info_texts[480], 0,                      0               },
    {16, 12, &menu_info_texts[481], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[80],  0               },
    {16, 22, &menu_info_texts[482], 0,                      0               },
    {16, 23, &menu_info_texts[483], 0,                      0               },
    {16, 24, &menu_info_texts[484], 0,                      0               },
    {16, 25, &menu_info_texts[485], 0,                      0               },
    {16, 11, &menu_info_texts[486], 0,                      0               },
    {16, 12, &menu_info_texts[487], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[81],  0               },
    {16, 22, &menu_info_texts[488], 0,                      0               },
    {16, 23, &menu_info_texts[489], 0,                      0               },
    {16, 24, &menu_info_texts[490], 0,                      0               },
    {16, 25, &menu_info_texts[491], 0,                      0               },
    {16, 11, &menu_info_texts[492], 0,                      0               },
    {16, 12, &menu_info_texts[493], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[82],  0               },
    {16, 22, &menu_info_texts[494], 0,                      0               },
    {16, 23, &menu_info_texts[495], 0,                      0               },
    {16, 24, &menu_info_texts[496], 0,                      0               },
    {16, 25, &menu_info_texts[497], 0,                      0               },
    {16, 11, &menu_info_texts[498], 0,                      0               },
    {16, 12, &menu_info_texts[499], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[32]},
    {8,  48, 0,                     &resource_sprites[83],  0               },
    {16, 60, &menu_info_texts[500], 0,                      0               },
    {16, 11, &menu_info_texts[501], 0,                      0               },
    {16, 12, &menu_info_texts[502], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[33]},
    {8,  48, 0,                     &resource_sprites[84],  0               },
    {16, 60, &menu_info_texts[503], 0,                      0               },
    {16, 11, &menu_info_texts[504], 0,                      0               },
    {16, 12, &menu_info_texts[505], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[34]},
    {8,  48, 0,                     &resource_sprites[85],  0               },
    {16, 60, &menu_info_texts[506], 0,                      0               },
    {16, 11, &menu_info_texts[507], 0,                      0               },
    {16, 12, &menu_info_texts[508], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[35]},
    {8,  48, 0,                     &resource_sprites[86],  0               },
    {16, 60, &menu_info_texts[509], 0,                      0               },
    {16, 11, &menu_info_texts[510], 0,                      0               },
    {16, 12, &menu_info_texts[511], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[36]},
    {8,  48, 0,                     &resource_sprites[87],  0               },
    {16, 60, &menu_info_texts[512], 0,                      0               },
    {16, 11, &menu_info_texts[513], 0,                      0               },
    {16, 12, &menu_info_texts[514], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[37]},
    {8,  48, 0,                     &resource_sprites[88],  0               },
    {16, 60, &menu_info_texts[515], 0,                      0               },
    {16, 11, &menu_info_texts[516], 0,                      0               },
    {16, 12, &menu_info_texts[517], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[38]},
    {8,  48, 0,                     &resource_sprites[89],  0               },
    {16, 60, &menu_info_texts[518], 0,                      0               },
    {16, 11, &menu_info_texts[519], 0,                      0               },
    {16, 12, &menu_info_texts[520], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[39]},
    {8,  48, 0,                     &resource_sprites[90],  0               },
    {16, 60, &menu_info_texts[521], 0,                      0               },
    {16, 11, &menu_info_texts[522], 0,                      0               },
    {16, 12, &menu_info_texts[523], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[40]},
    {8,  48, 0,                     &resource_sprites[91],  0               },
    {16, 60, &menu_info_texts[524], 0,                      0               },
    {16, 11, &menu_info_texts[525], 0,                      0               },
    {16, 12, &menu_info_texts[526], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[41]},
    {8,  48, 0,                     &resource_sprites[92],  0               },
    {16, 60, &menu_info_texts[527], 0,                      0               },
    {16, 11, &menu_info_texts[528], 0,                      0               },
    {16, 12, &menu_info_texts[529], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[42]},
    {8,  48, 0,                     &resource_sprites[93],  0               },
    {16, 60, &menu_info_texts[530], 0,                      0               },
    {16, 11, &menu_info_texts[531], 0,                      0               },
    {16, 12, &menu_info_texts[532], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[43]},
    {8,  48, 0,                     &resource_sprites[94],  0               },
    {16, 60, &menu_info_texts[533], 0,                      0               },
    {16, 11, &menu_info_texts[534], 0,                      0               },
    {16, 12, &menu_info_texts[535], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[44]},
    {8,  48, 0,                     &resource_sprites[95],  0               },
    {16, 60, &menu_info_texts[536], 0,                      0               },
    {16, 11, &menu_info_texts[537], 0,                      0               },
    {16, 12, &menu_info_texts[538], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[45]},
    {8,  48, 0,                     &resource_sprites[96],  0               },
    {16, 60, &menu_info_texts[539], 0,                      0               },
    {16, 11, &menu_info_texts[540], 0,                      0               },
    {16, 12, &menu_info_texts[541], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[46]},
    {8,  48, 0,                     &resource_sprites[97],  0               },
    {16, 60, &menu_info_texts[542], 0,                      0               },
    {16, 11, &menu_info_texts[543], 0,                      0               },
    {16, 12, &menu_info_texts[544], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[47]},
    {8,  48, 0,                     &resource_sprites[98],  0               },
    {16, 60, &menu_info_texts[545], 0,                      0               },
    {16, 11, &menu_info_texts[546], 0,                      0               },
    {16, 12, &menu_info_texts[547], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[48]},
    {8,  48, 0,                     &resource_sprites[99],  0               },
    {16, 60, &menu_info_texts[548], 0,                      0               },
    {16, 11, &menu_info_texts[549], 0,                      0               },
    {16, 12, &menu_info_texts[550], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[49]},
    {8,  48, 0,                     &resource_sprites[100], 0               },
    {16, 60, &menu_info_texts[551], 0,                      0               },
    {16, 11, &menu_info_texts[552], 0,                      0               },
    {16, 12, &menu_info_texts[553], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[50]},
    {8,  48, 0,                     &resource_sprites[101], 0               },
    {16, 60, &menu_info_texts[554], 0,                      0               },
    {16, 11, &menu_info_texts[555], 0,                      0               },
    {16, 12, &menu_info_texts[556], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[51]},
    {8,  48, 0,                     &resource_sprites[102], 0               },
    {16, 60, &menu_info_texts[557], 0,                      0               },
    {16, 11, &menu_info_texts[558], 0,                      0               },
    {16, 12, &menu_info_texts[559], 0,                      0               },
    {4,  0,  0,                     0,                      &menu_movies[52]},
    {8,  48, 0,                     &resource_sprites[103], 0               },
    {16, 60, &menu_info_texts[560], 0,                      0               },
    {16, 11, &menu_info_texts[561], 0,                      0               },
    {16, 11, &menu_info_texts[562], 0,                      0               },
    {16, 11, &menu_info_texts[563], 0,                      0               },
    {16, 11, &menu_info_texts[564], 0,                      0               },
    {16, 11, &menu_info_texts[565], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[104], 0               },
    {16, 11, &menu_info_texts[566], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[105], 0               },
    {16, 11, &menu_info_texts[567], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[106], 0               },
    {16, 11, &menu_info_texts[568], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[107], 0               },
    {16, 11, &menu_info_texts[569], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[108], 0               },
    {16, 11, &menu_info_texts[570], 0,                      0               },
    {16, 12, &menu_info_texts[571], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[109], 0               },
    {16, 22, &menu_info_texts[572], 0,                      0               },
    {16, 23, &menu_info_texts[573], 0,                      0               },
    {16, 24, &menu_info_texts[574], 0,                      0               },
    {16, 25, &menu_info_texts[575], 0,                      0               },
    {16, 11, &menu_info_texts[576], 0,                      0               },
    {16, 12, &menu_info_texts[577], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[110], 0               },
    {16, 22, &menu_info_texts[578], 0,                      0               },
    {16, 23, &menu_info_texts[579], 0,                      0               },
    {16, 24, &menu_info_texts[580], 0,                      0               },
    {16, 25, &menu_info_texts[581], 0,                      0               },
    {16, 11, &menu_info_texts[582], 0,                      0               },
    {16, 12, &menu_info_texts[583], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[111], 0               },
    {16, 22, &menu_info_texts[584], 0,                      0               },
    {16, 23, &menu_info_texts[585], 0,                      0               },
    {16, 24, &menu_info_texts[586], 0,                      0               },
    {16, 25, &menu_info_texts[587], 0,                      0               },
    {16, 11, &menu_info_texts[588], 0,                      0               },
    {16, 12, &menu_info_texts[589], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[112], 0               },
    {16, 22, &menu_info_texts[590], 0,                      0               },
    {16, 23, &menu_info_texts[591], 0,                      0               },
    {16, 24, &menu_info_texts[592], 0,                      0               },
    {16, 25, &menu_info_texts[593], 0,                      0               },
    {16, 11, &menu_info_texts[594], 0,                      0               },
    {16, 12, &menu_info_texts[595], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[113], 0               },
    {16, 22, &menu_info_texts[596], 0,                      0               },
    {16, 23, &menu_info_texts[597], 0,                      0               },
    {16, 24, &menu_info_texts[598], 0,                      0               },
    {16, 25, &menu_info_texts[599], 0,                      0               },
    {16, 11, &menu_info_texts[600], 0,                      0               },
    {16, 12, &menu_info_texts[601], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[114], 0               },
    {16, 22, &menu_info_texts[602], 0,                      0               },
    {16, 23, &menu_info_texts[603], 0,                      0               },
    {16, 24, &menu_info_texts[604], 0,                      0               },
    {16, 25, &menu_info_texts[605], 0,                      0               },
    {16, 11, &menu_info_texts[606], 0,                      0               },
    {16, 12, &menu_info_texts[607], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[115], 0               },
    {16, 22, &menu_info_texts[608], 0,                      0               },
    {16, 23, &menu_info_texts[609], 0,                      0               },
    {16, 24, &menu_info_texts[610], 0,                      0               },
    {16, 25, &menu_info_texts[611], 0,                      0               },
    {16, 11, &menu_info_texts[612], 0,                      0               },
    {16, 12, &menu_info_texts[613], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[116], 0               },
    {16, 22, &menu_info_texts[614], 0,                      0               },
    {16, 23, &menu_info_texts[615], 0,                      0               },
    {16, 24, &menu_info_texts[616], 0,                      0               },
    {16, 25, &menu_info_texts[617], 0,                      0               },
    {16, 11, &menu_info_texts[618], 0,                      0               },
    {16, 12, &menu_info_texts[619], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[117], 0               },
    {16, 22, &menu_info_texts[620], 0,                      0               },
    {16, 23, &menu_info_texts[621], 0,                      0               },
    {16, 24, &menu_info_texts[622], 0,                      0               },
    {16, 25, &menu_info_texts[623], 0,                      0               },
    {16, 11, &menu_info_texts[624], 0,                      0               },
    {16, 12, &menu_info_texts[625], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[118], 0               },
    {16, 22, &menu_info_texts[626], 0,                      0               },
    {16, 23, &menu_info_texts[627], 0,                      0               },
    {16, 24, &menu_info_texts[628], 0,                      0               },
    {16, 25, &menu_info_texts[629], 0,                      0               },
    {16, 11, &menu_info_texts[630], 0,                      0               },
    {16, 12, &menu_info_texts[631], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[119], 0               },
    {16, 22, &menu_info_texts[632], 0,                      0               },
    {16, 23, &menu_info_texts[633], 0,                      0               },
    {16, 24, &menu_info_texts[634], 0,                      0               },
    {16, 25, &menu_info_texts[635], 0,                      0               },
    {16, 11, &menu_info_texts[636], 0,                      0               },
    {16, 12, &menu_info_texts[637], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[120], 0               },
    {16, 22, &menu_info_texts[638], 0,                      0               },
    {16, 23, &menu_info_texts[639], 0,                      0               },
    {16, 24, &menu_info_texts[640], 0,                      0               },
    {16, 25, &menu_info_texts[641], 0,                      0               },
    {16, 11, &menu_info_texts[642], 0,                      0               },
    {16, 12, &menu_info_texts[643], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[121], 0               },
    {16, 22, &menu_info_texts[644], 0,                      0               },
    {16, 23, &menu_info_texts[645], 0,                      0               },
    {16, 24, &menu_info_texts[646], 0,                      0               },
    {16, 25, &menu_info_texts[647], 0,                      0               },
    {16, 11, &menu_info_texts[648], 0,                      0               },
    {16, 12, &menu_info_texts[649], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[122], 0               },
    {16, 22, &menu_info_texts[650], 0,                      0               },
    {16, 23, &menu_info_texts[651], 0,                      0               },
    {16, 24, &menu_info_texts[652], 0,                      0               },
    {16, 25, &menu_info_texts[653], 0,                      0               },
    {16, 11, &menu_info_texts[654], 0,                      0               },
    {16, 12, &menu_info_texts[655], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[123], 0               },
    {16, 22, &menu_info_texts[656], 0,                      0               },
    {16, 23, &menu_info_texts[657], 0,                      0               },
    {16, 24, &menu_info_texts[658], 0,                      0               },
    {16, 25, &menu_info_texts[659], 0,                      0               },
    {16, 11, &menu_info_texts[660], 0,                      0               },
    {16, 12, &menu_info_texts[661], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[124], 0               },
    {16, 22, &menu_info_texts[662], 0,                      0               },
    {16, 23, &menu_info_texts[663], 0,                      0               },
    {16, 24, &menu_info_texts[664], 0,                      0               },
    {16, 25, &menu_info_texts[665], 0,                      0               },
    {16, 11, &menu_info_texts[666], 0,                      0               },
    {16, 12, &menu_info_texts[667], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[125], 0               },
    {16, 22, &menu_info_texts[668], 0,                      0               },
    {16, 23, &menu_info_texts[669], 0,                      0               },
    {16, 24, &menu_info_texts[670], 0,                      0               },
    {16, 25, &menu_info_texts[671], 0,                      0               },
    {16, 11, &menu_info_texts[672], 0,                      0               },
    {16, 12, &menu_info_texts[673], 0,                      0               },
    {8,  48, 0,                     &resource_sprites[126], 0               },
    {16, 22, &menu_info_texts[674], 0,                      0               },
    {16, 23, &menu_info_texts[675], 0,                      0               },
    {16, 24, &menu_info_texts[676], 0,                      0               },
    {16, 25, &menu_info_texts[677], 0,                      0               },
    {16, 57, &menu_info_texts[678], 0,                      0               },
    {16, 58, &menu_info_texts[679], 0,                      0               },
    {16, 59, &menu_info_texts[680], 0,                      0               },
    {16, 57, &menu_info_texts[681], 0,                      0               },
    {16, 58, &menu_info_texts[682], 0,                      0               },
    {16, 59, &menu_info_texts[683], 0,                      0               },
    {16, 57, &menu_info_texts[684], 0,                      0               },
    {16, 58, &menu_info_texts[685], 0,                      0               },
    {16, 59, &menu_info_texts[686], 0,                      0               },
    {16, 57, &menu_info_texts[687], 0,                      0               },
    {16, 58, &menu_info_texts[688], 0,                      0               },
    {16, 59, &menu_info_texts[689], 0,                      0               },
    {16, 57, &menu_info_texts[690], 0,                      0               },
    {16, 58, &menu_info_texts[691], 0,                      0               },
    {16, 59, &menu_info_texts[692], 0,                      0               },
    {16, 57, &menu_info_texts[693], 0,                      0               },
    {16, 58, &menu_info_texts[694], 0,                      0               },
    {16, 59, &menu_info_texts[695], 0,                      0               },
    {16, 57, &menu_info_texts[696], 0,                      0               },
    {16, 58, &menu_info_texts[697], 0,                      0               },
    {16, 59, &menu_info_texts[698], 0,                      0               },
    {16, 57, &menu_info_texts[699], 0,                      0               },
    {16, 58, &menu_info_texts[700], 0,                      0               },
    {16, 59, &menu_info_texts[701], 0,                      0               },
    {16, 57, &menu_info_texts[702], 0,                      0               },
    {16, 58, &menu_info_texts[703], 0,                      0               },
    {16, 59, &menu_info_texts[704], 0,                      0               },
    {16, 57, &menu_info_texts[705], 0,                      0               },
    {16, 58, &menu_info_texts[706], 0,                      0               },
    {16, 59, &menu_info_texts[707], 0,                      0               },
    {16, 57, &menu_info_texts[708], 0,                      0               },
    {16, 58, &menu_info_texts[709], 0,                      0               },
    {16, 59, &menu_info_texts[710], 0,                      0               },
    {16, 57, &menu_info_texts[711], 0,                      0               },
    {16, 58, &menu_info_texts[712], 0,                      0               },
    {16, 59, &menu_info_texts[713], 0,                      0               },
    {16, 57, &menu_info_texts[714], 0,                      0               },
    {16, 58, &menu_info_texts[715], 0,                      0               },
    {16, 59, &menu_info_texts[716], 0,                      0               },
    {16, 57, &menu_info_texts[717], 0,                      0               },
    {16, 58, &menu_info_texts[718], 0,                      0               },
    {16, 59, &menu_info_texts[719], 0,                      0               },
    {16, 57, &menu_info_texts[720], 0,                      0               },
    {16, 58, &menu_info_texts[721], 0,                      0               },
    {16, 59, &menu_info_texts[722], 0,                      0               },
    {16, 57, &menu_info_texts[723], 0,                      0               },
    {16, 58, &menu_info_texts[724], 0,                      0               },
    {16, 59, &menu_info_texts[725], 0,                      0               },
    {16, 57, &menu_info_texts[726], 0,                      0               },
    {16, 58, &menu_info_texts[727], 0,                      0               },
    {16, 59, &menu_info_texts[728], 0,                      0               },
    {16, 57, &menu_info_texts[729], 0,                      0               },
    {16, 58, &menu_info_texts[730], 0,                      0               },
    {16, 59, &menu_info_texts[731], 0,                      0               },
};

static const RESOURCE_OPTION resource_options[244] = {
    {1,  0,  16,  63, 1, 7, resource_records + 0  },
    {1,  1,  0,   63, 1, 7, resource_records + 7  },
    {2,  0,  16,  63, 1, 7, resource_records + 14 },
    {2,  1,  0,   63, 1, 7, resource_records + 21 },
    {2,  2,  0,   63, 1, 7, resource_records + 28 },
    {2,  0,  16,  63, 1, 7, resource_records + 35 },
    {2,  1,  0,   63, 1, 7, resource_records + 42 },
    {2,  2,  0,   63, 1, 7, resource_records + 49 },
    {4,  1,  0,   1,  1, 7, resource_records + 56 },
    {4,  2,  0,   1,  1, 7, resource_records + 63 },
    {4,  3,  0,   1,  1, 7, resource_records + 70 },
    {4,  4,  16,  1,  1, 7, resource_records + 77 },
    {4,  5,  0,   1,  1, 7, resource_records + 84 },
    {4,  6,  0,   1,  1, 7, resource_records + 91 },
    {4,  7,  0,   1,  1, 7, resource_records + 98 },
    {4,  8,  0,   1,  1, 7, resource_records + 105},
    {4,  9,  0,   1,  1, 7, resource_records + 112},
    {4,  10, 0,   4,  1, 7, resource_records + 119},
    {4,  11, 0,   4,  1, 7, resource_records + 126},
    {4,  12, 0,   4,  1, 7, resource_records + 133},
    {4,  13, 0,   4,  1, 7, resource_records + 140},
    {4,  14, 0,   4,  1, 7, resource_records + 147},
    {4,  15, 0,   4,  1, 7, resource_records + 154},
    {4,  16, 0,   4,  1, 7, resource_records + 161},
    {4,  17, 0,   4,  1, 7, resource_records + 168},
    {4,  18, 0,   4,  1, 7, resource_records + 175},
    {4,  19, 0,   16, 1, 7, resource_records + 182},
    {4,  20, 0,   16, 1, 7, resource_records + 189},
    {4,  21, 0,   16, 1, 7, resource_records + 196},
    {4,  22, 0,   16, 1, 7, resource_records + 203},
    {4,  23, 0,   16, 1, 7, resource_records + 210},
    {4,  24, 0,   16, 1, 7, resource_records + 217},
    {4,  25, 0,   16, 1, 7, resource_records + 224},
    {4,  26, 0,   16, 1, 7, resource_records + 231},
    {4,  27, 0,   16, 1, 7, resource_records + 238},
    {4,  28, 0,   2,  1, 7, resource_records + 245},
    {4,  29, 0,   8,  1, 7, resource_records + 252},
    {4,  30, 0,   32, 1, 7, resource_records + 259},
    {3,  0,  16,  3,  1, 5, resource_records + 581},
    {3,  1,  16,  12, 1, 5, resource_records + 586},
    {3,  2,  16,  16, 1, 5, resource_records + 591},
    {3,  3,  0,   3,  1, 5, resource_records + 596},
    {3,  4,  0,   12, 1, 5, resource_records + 601},
    {3,  5,  0,   16, 1, 5, resource_records + 606},
    {3,  8,  0,   32, 1, 5, resource_records + 666},
    {3,  9,  16,  3,  1, 5, resource_records + 611},
    {3,  10, 16,  12, 1, 5, resource_records + 616},
    {3,  11, 16,  16, 1, 5, resource_records + 621},
    {3,  12, 0,   3,  1, 5, resource_records + 626},
    {3,  13, 0,   12, 1, 5, resource_records + 631},
    {3,  14, 0,   16, 1, 5, resource_records + 636},
    {3,  17, 0,   32, 1, 5, resource_records + 681},
    {3,  0,  16,  3,  1, 5, resource_records + 581},
    {3,  1,  16,  12, 1, 5, resource_records + 586},
    {3,  2,  16,  48, 1, 5, resource_records + 591},
    {3,  3,  0,   3,  1, 5, resource_records + 596},
    {3,  4,  0,   12, 1, 5, resource_records + 601},
    {3,  5,  0,   48, 1, 5, resource_records + 606},
    {3,  9,  16,  3,  1, 5, resource_records + 611},
    {3,  10, 16,  12, 1, 5, resource_records + 616},
    {3,  11, 16,  48, 1, 5, resource_records + 621},
    {3,  12, 0,   3,  1, 5, resource_records + 626},
    {3,  13, 0,   12, 1, 5, resource_records + 631},
    {3,  14, 0,   48, 1, 5, resource_records + 636},
    {11, 1,  16,  63, 1, 0, 0                     },
    {11, 2,  0,   63, 1, 0, 0                     },
    {11, 3,  0,   63, 1, 0, 0                     },
    {11, 4,  0,   63, 1, 0, 0                     },
    {11, 5,  0,   63, 1, 0, 0                     },
    {11, 6,  0,   63, 1, 0, 0                     },
    {12, 0,  16,  63, 1, 1, resource_records + 686},
    {12, 1,  0,   63, 1, 1, resource_records + 687},
    {12, 2,  128, 63, 1, 1, resource_records + 688},
    {12, 3,  128, 63, 1, 1, resource_records + 689},
    {12, 0,  48,  63, 1, 2, resource_records + 690},
    {12, 1,  32,  63, 1, 2, resource_records + 692},
    {12, 2,  32,  63, 1, 2, resource_records + 694},
    {12, 3,  64,  63, 1, 2, resource_records + 696},
    {12, 4,  64,  63, 1, 2, resource_records + 698},
    {4,  56, 16,  1,  1, 7, resource_records + 266},
    {4,  57, 0,   1,  1, 7, resource_records + 273},
    {4,  58, 0,   1,  1, 7, resource_records + 280},
    {4,  59, 0,   4,  1, 7, resource_records + 287},
    {4,  60, 0,   4,  1, 7, resource_records + 294},
    {4,  61, 0,   4,  1, 7, resource_records + 301},
    {4,  62, 0,   48, 1, 7, resource_records + 308},
    {4,  63, 0,   48, 1, 7, resource_records + 315},
    {4,  64, 0,   48, 1, 7, resource_records + 322},
    {5,  56, 16,  63, 1, 7, resource_records + 266},
    {5,  57, 0,   63, 1, 7, resource_records + 273},
    {5,  58, 0,   63, 1, 7, resource_records + 280},
    {5,  59, 0,   63, 1, 7, resource_records + 287},
    {5,  60, 0,   63, 1, 7, resource_records + 294},
    {5,  61, 0,   63, 1, 7, resource_records + 301},
    {5,  62, 0,   63, 1, 7, resource_records + 308},
    {5,  63, 0,   63, 1, 7, resource_records + 315},
    {5,  64, 0,   63, 1, 7, resource_records + 322},
    {6,  0,  16,  63, 1, 0, 0                     },
    {6,  2,  0,   63, 1, 0, 0                     },
    {6,  4,  0,   63, 1, 0, 0                     },
    {8,  0,  16,  3,  1, 7, resource_records + 700},
    {8,  1,  0,   3,  1, 7, resource_records + 707},
    {8,  2,  0,   3,  1, 7, resource_records + 714},
    {8,  3,  0,   3,  1, 7, resource_records + 721},
    {8,  4,  0,   3,  1, 7, resource_records + 728},
    {8,  5,  0,   3,  1, 7, resource_records + 735},
    {8,  6,  0,   12, 1, 7, resource_records + 742},
    {8,  7,  0,   12, 1, 7, resource_records + 749},
    {8,  8,  0,   12, 1, 7, resource_records + 756},
    {8,  9,  0,   12, 1, 7, resource_records + 763},
    {8,  10, 0,   12, 1, 7, resource_records + 770},
    {8,  11, 0,   12, 1, 7, resource_records + 777},
    {8,  12, 0,   48, 1, 7, resource_records + 784},
    {8,  13, 0,   48, 1, 7, resource_records + 791},
    {8,  14, 0,   48, 1, 7, resource_records + 798},
    {8,  15, 0,   48, 1, 7, resource_records + 805},
    {8,  16, 0,   48, 1, 7, resource_records + 812},
    {8,  17, 0,   48, 1, 7, resource_records + 819},
    {4,  1,  16,  1,  1, 7, resource_records + 329},
    {4,  2,  0,   1,  1, 7, resource_records + 336},
    {4,  3,  0,   1,  1, 7, resource_records + 343},
    {4,  4,  0,   1,  1, 7, resource_records + 350},
    {4,  5,  0,   1,  1, 7, resource_records + 357},
    {4,  6,  0,   1,  1, 7, resource_records + 364},
    {4,  7,  0,   4,  1, 7, resource_records + 371},
    {4,  8,  0,   4,  1, 7, resource_records + 378},
    {4,  9,  0,   4,  1, 7, resource_records + 385},
    {4,  10, 0,   4,  1, 7, resource_records + 392},
    {4,  11, 0,   4,  1, 7, resource_records + 399},
    {4,  12, 0,   4,  1, 7, resource_records + 406},
    {4,  13, 0,   48, 1, 7, resource_records + 413},
    {4,  14, 0,   48, 1, 7, resource_records + 420},
    {4,  15, 0,   48, 1, 7, resource_records + 427},
    {4,  16, 0,   48, 1, 7, resource_records + 434},
    {4,  17, 0,   48, 1, 7, resource_records + 441},
    {4,  18, 0,   48, 1, 7, resource_records + 448},
    {3,  0,  16,  3,  1, 5, resource_records + 581},
    {3,  1,  16,  12, 1, 5, resource_records + 586},
    {3,  2,  16,  48, 1, 5, resource_records + 591},
    {3,  3,  0,   3,  1, 5, resource_records + 596},
    {3,  4,  0,   12, 1, 5, resource_records + 601},
    {3,  5,  0,   48, 1, 5, resource_records + 606},
    {3,  9,  16,  3,  1, 5, resource_records + 611},
    {3,  10, 16,  12, 1, 5, resource_records + 616},
    {3,  11, 16,  48, 1, 5, resource_records + 621},
    {3,  12, 0,   3,  1, 5, resource_records + 626},
    {3,  13, 0,   12, 1, 5, resource_records + 631},
    {3,  14, 0,   48, 1, 5, resource_records + 636},
    {4,  38, 16,  1,  1, 7, resource_records + 455},
    {4,  39, 0,   1,  1, 7, resource_records + 462},
    {4,  40, 0,   1,  1, 7, resource_records + 469},
    {4,  41, 0,   1,  1, 7, resource_records + 476},
    {4,  42, 0,   1,  1, 7, resource_records + 483},
    {4,  43, 0,   1,  1, 7, resource_records + 490},
    {4,  44, 0,   4,  1, 7, resource_records + 497},
    {4,  45, 0,   4,  1, 7, resource_records + 504},
    {4,  46, 0,   4,  1, 7, resource_records + 511},
    {4,  47, 0,   4,  1, 7, resource_records + 518},
    {4,  48, 0,   4,  1, 7, resource_records + 525},
    {4,  49, 0,   4,  1, 7, resource_records + 532},
    {4,  50, 0,   48, 1, 7, resource_records + 539},
    {4,  51, 0,   48, 1, 7, resource_records + 546},
    {4,  52, 0,   48, 1, 7, resource_records + 553},
    {4,  53, 0,   48, 1, 7, resource_records + 560},
    {4,  54, 0,   48, 1, 7, resource_records + 567},
    {4,  55, 0,   48, 1, 7, resource_records + 574},
    {3,  0,  0,   3,  1, 5, resource_records + 581},
    {3,  1,  0,   12, 1, 5, resource_records + 586},
    {3,  2,  0,   48, 1, 5, resource_records + 591},
    {3,  3,  0,   3,  1, 5, resource_records + 596},
    {3,  4,  0,   12, 1, 5, resource_records + 601},
    {3,  5,  0,   48, 1, 5, resource_records + 606},
    {3,  9,  0,   3,  1, 5, resource_records + 611},
    {3,  10, 0,   12, 1, 5, resource_records + 616},
    {3,  11, 0,   48, 1, 5, resource_records + 621},
    {3,  12, 0,   3,  1, 5, resource_records + 626},
    {3,  13, 0,   12, 1, 5, resource_records + 631},
    {3,  14, 0,   48, 1, 5, resource_records + 636},
    {3,  18, 16,  3,  1, 5, resource_records + 641},
    {3,  19, 0,   12, 1, 5, resource_records + 646},
    {3,  20, 0,   48, 1, 5, resource_records + 651},
    {3,  18, 16,  3,  1, 5, resource_records + 641},
    {3,  19, 0,   12, 1, 5, resource_records + 646},
    {3,  20, 0,   48, 1, 5, resource_records + 651},
    {3,  0,  16,  3,  1, 5, resource_records + 581},
    {3,  1,  0,   12, 1, 5, resource_records + 586},
    {3,  2,  0,   48, 1, 5, resource_records + 591},
    {3,  3,  0,   3,  1, 5, resource_records + 596},
    {3,  4,  0,   12, 1, 5, resource_records + 601},
    {3,  5,  0,   48, 1, 5, resource_records + 606},
    {3,  9,  0,   3,  1, 5, resource_records + 611},
    {3,  10, 0,   12, 1, 5, resource_records + 616},
    {3,  11, 0,   48, 1, 5, resource_records + 621},
    {3,  12, 0,   3,  1, 5, resource_records + 626},
    {3,  13, 0,   12, 1, 5, resource_records + 631},
    {3,  14, 0,   48, 1, 5, resource_records + 636},
    {3,  6,  16,  3,  1, 5, resource_records + 656},
    {3,  7,  0,   12, 1, 5, resource_records + 661},
    {3,  8,  0,   48, 1, 5, resource_records + 666},
    {3,  15, 0,   3,  1, 5, resource_records + 671},
    {3,  16, 0,   12, 1, 5, resource_records + 676},
    {3,  17, 0,   48, 1, 5, resource_records + 681},
    {4,  1,  16,  1,  1, 7, resource_records + 56 },
    {4,  2,  0,   1,  1, 7, resource_records + 63 },
    {4,  3,  0,   1,  1, 7, resource_records + 70 },
    {4,  4,  0,   1,  1, 7, resource_records + 77 },
    {4,  5,  0,   1,  1, 7, resource_records + 84 },
    {4,  6,  0,   1,  1, 7, resource_records + 91 },
    {4,  10, 0,   4,  1, 7, resource_records + 119},
    {4,  11, 0,   4,  1, 7, resource_records + 126},
    {4,  12, 0,   4,  1, 7, resource_records + 133},
    {4,  13, 0,   4,  1, 7, resource_records + 140},
    {4,  14, 0,   4,  1, 7, resource_records + 147},
    {4,  15, 0,   4,  1, 7, resource_records + 154},
    {4,  19, 0,   48, 1, 7, resource_records + 182},
    {4,  20, 0,   48, 1, 7, resource_records + 189},
    {4,  21, 0,   48, 1, 7, resource_records + 196},
    {4,  22, 0,   48, 1, 7, resource_records + 203},
    {4,  23, 0,   48, 1, 7, resource_records + 210},
    {4,  24, 0,   48, 1, 7, resource_records + 217},
    {10, 2,  16,  63, 1, 0, 0                     },
    {10, 1,  0,   63, 1, 0, 0                     },
    {7,  1,  16,  63, 1, 0, 0                     },
    {7,  0,  0,   63, 1, 0, 0                     },
    {13, 0,  16,  63, 1, 0, 0                     },
    {13, 2,  0,   63, 1, 0, 0                     },
    {9,  0,  16,  63, 1, 3, resource_records + 826},
    {9,  1,  0,   63, 1, 3, resource_records + 829},
    {9,  2,  0,   63, 1, 3, resource_records + 832},
    {9,  3,  0,   63, 1, 3, resource_records + 835},
    {9,  4,  0,   63, 1, 3, resource_records + 838},
    {9,  5,  0,   63, 1, 3, resource_records + 841},
    {9,  6,  0,   63, 1, 3, resource_records + 844},
    {9,  7,  0,   63, 1, 3, resource_records + 847},
    {9,  8,  0,   63, 1, 3, resource_records + 850},
    {9,  9,  0,   63, 1, 3, resource_records + 853},
    {9,  10, 0,   63, 1, 3, resource_records + 856},
    {9,  11, 0,   63, 1, 3, resource_records + 859},
    {9,  12, 0,   63, 1, 3, resource_records + 862},
    {9,  13, 0,   63, 1, 3, resource_records + 865},
    {9,  14, 0,   63, 1, 3, resource_records + 868},
    {9,  15, 0,   63, 1, 3, resource_records + 871},
    {9,  16, 0,   63, 1, 3, resource_records + 874},
    {9,  17, 0,   63, 1, 3, resource_records + 877},
};

RESOURCE_ROOT resource_roots[37] = {
    {2,  1,  0,  0, resource_options + 0  },
    {3,  2,  1,  0, resource_options + 2  },
    {3,  2,  2,  0, resource_options + 5  },
    {30, 4,  3,  0, resource_options + 8  },
    {7,  3,  4,  0, resource_options + 38 },
    {7,  3,  5,  0, resource_options + 45 },
    {3,  6,  6,  0, resource_options + 97 },
    {12, 3,  7,  0, resource_options + 52 },
    {9,  4,  8,  0, resource_options + 79 },
    {6,  11, 9,  0, resource_options + 64 },
    {9,  5,  10, 0, resource_options + 88 },
    {2,  7,  11, 0, resource_options + 222},
    {2,  7,  12, 0, resource_options + 222},
    {2,  7,  13, 0, resource_options + 222},
    {18, 8,  14, 0, resource_options + 100},
    {18, 4,  15, 0, resource_options + 118},
    {12, 3,  16, 0, resource_options + 136},
    {12, 3,  17, 0, resource_options + 136},
    {18, 4,  18, 0, resource_options + 148},
    {15, 3,  19, 0, resource_options + 166},
    {3,  3,  20, 0, resource_options + 181},
    {12, 3,  21, 0, resource_options + 184},
    {18, 4,  22, 0, resource_options + 202},
    {6,  3,  23, 0, resource_options + 196},
    {6,  3,  24, 0, resource_options + 196},
    {6,  3,  25, 0, resource_options + 196},
    {2,  10, 26, 0, resource_options + 220},
    {2,  10, 27, 0, resource_options + 220},
    {2,  7,  28, 0, resource_options + 222},
    {2,  13, 29, 0, resource_options + 224},
    {2,  7,  30, 0, resource_options + 222},
    {18, 9,  31, 0, resource_options + 226},
    {2,  7,  32, 0, resource_options + 222},
    {4,  12, 33, 0, resource_options + 70 },
    {5,  12, 34, 0, resource_options + 74 },
    {2,  7,  35, 0, resource_options + 222},
    {2,  7,  36, 0, resource_options + 222},
};

RESOURCE_ROOT *resource_directory[37];
RESOURCE_SELECTION_STATE resource_selection_state;

uint32 resource_choices_sync_from_settings(void)
{
    uint32 index;
    RESOURCE_ROOT *resource;
    uint32 subtype;
    sint32 option_value;
    FUNCTION_MARKER(0x80063908, "RASHCDF.BIN");
    for (index = 0; index < 37; ++index)
    {
        resource = *((&resource_directory[0]) + ((sint32)index));
        if (!resource || !resource->options)
            continue;
        switch (resource->value_group)
        {
            case 1:
                option_value = (sint8)player_profiles[0].vehicle_type;
                break;

            case 2:
                option_value = (sint8)player_profiles[0].vehicle_variant;
                break;

            case 3:
                subtype = resource->kind;
                switch (subtype)
                {
                    case 7:
                        option_value = (sint8)player_profiles[game_options.active_player].rider;
                        break;

                    case 17:

                    case 25:
                        option_value = (sint8)player_profiles[1].rider;
                        break;

                    case 20:
                        option_value = (sint8)player_profiles[1].rider;
                        if (option_value < 18)
                            continue;
                        break;

                    case 21:
                        option_value = (sint8)player_profiles[1].rider;
                        if (option_value >= 18)
                            continue;
                        break;

                    default:
                        option_value = (sint8)player_profiles[0].rider;
                        break;
                }

                break;

            case 4:
                option_value = (sint8)game_options.course_id;
                break;

            case 5:
                menu_options_state.leaderboard_course = (uint8)56;
                continue;

            case 6:
                option_value = (sint8)game_options.difficulty;
                break;

            case 7:
                switch (resource->kind)
                {
                    case 11:
                        option_value = (sint8)game_options.opponents;
                        break;

                    case 12:
                        option_value = (sint8)game_options.traffic;
                        break;

                    case 13:
                        option_value = (sint8)game_options.police;
                        break;

                    case 28:
                        option_value = (sint8)audio_preferences.sound_mode;
                        break;

                    case 29:
                        option_value = (sint8)game_options.viewport_mode;
                        break;

                    case 30:
                        option_value = (sint8)game_options.session_setting;
                        break;

                    case 32:
                        option_value = (sint8)audio_preferences.music_enabled[menu_music_state.selected_track];
                        break;

                    case 35:
                        option_value = (sint8)player_profiles[0].player_option;
                        break;

                    case 36:
                        option_value = (sint8)menu_navigation_state.confirm_choice;
                        break;

                    default:
                        continue;
                }

                break;

            case 8:
                option_value = (sint8)game_options.track_index;
                break;

            case 9:
                option_value = menu_music_state.selected_track;
                break;

            case 10:
                subtype = ((sint8)resource->kind);
                if (subtype == 26)
                    option_value = (sint8)player_profiles[0].team_setting;
                else if (subtype == 27)
                    option_value = (sint8)player_profiles[1].team_setting;
                else
                    continue;
                break;

            case 12:
                subtype = ((sint8)resource->kind);
                if (subtype == 33)
                {
                    menu_navigation_state.player = (uint8)0;
                    option_value = 0;
                }
                else if (subtype == 34)
                    option_value = (sint8)player_profiles[0].pad_mode;
                else
                    continue;
                break;

            default:
                continue;
        }

        resource_choice_select_value(resource, option_value);
    }

    return 0;
}

uint32 resource_choices_apply_available(void)
{
    uint32 root_idx;
    RESOURCE_ROOT **root_slot;
    RESOURCE_ROOT *root;
    sint32 option_idx;
    FUNCTION_MARKER(0x80063BFC, "RASHCDF.BIN");
    for (root_idx = 0; root_idx < 37; ++root_idx)
    {
        root_slot = (&resource_directory[0]) + ((sint32)root_idx);
        root = *root_slot;
        if (root && root->options)
        {
            option_idx = find_available_option(root);
            if (option_idx == -1)
                continue;
            root = *root_slot;
            root->selected = (uint8)option_idx;
            resource_choice_apply(*root_slot);
        }
    }

    return 0;
}

uint32 resource_choice_select_prev(RESOURCE_ROOT *choices)
{
    sint32 prev_idx = (sint8)choices->selected;
    sint32 selected_idx = prev_idx - 1;
    uint32 voice_handle;
    FUNCTION_MARKER(0x8006460C, "RASHCDF.BIN");
    XASSERT((sint8)choices->count > 0 && prev_idx >= 0 && prev_idx < (sint8)choices->count);
    if (selected_idx < 0)
        selected_idx = ((sint8)choices->count) - 1;
    if (selected_idx != prev_idx)
    {
        do
        {
            const RESOURCE_OPTION *option = choices->options + ((sint32)((uint32)selected_idx));
            uint32 progress_bit;
            sint32 option_kind;
            if (!(option->mask & menu_navigation_state.entry_mask))
                goto next_option;
            option_kind = (sint8)option->kind;
            if (option_kind == 4 || option_kind == 8)
            {
                progress_bit = option->value;
                if (((option_kind == 4) ? game_progress.course_flags : game_progress.tour_flags)[(uint32)(((sint8)option->value) >> 3)] >> (progress_bit & 7) & 1)
                    goto next_option;
            }
            if (option->flags & 64 && !pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (option->flags & 32 && pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (option->flags & 128 && pad_ports[0].type >> 4 != 8)
                goto next_option;
            break;
        next_option:
            selected_idx -= 1;

            if (selected_idx < 0)
                selected_idx = ((sint8)choices->count) - 1;
        } while (selected_idx != prev_idx);
    }
    voice_handle = frontend_audio_play_effect((selected_idx == ((sint8)choices->selected)) ? 4 : 1);
    choices->selected = (uint8)selected_idx;
    return voice_handle;
}

uint32 resource_choice_select_next(RESOURCE_ROOT *choices)
{
    sint32 prev_idx = (sint8)choices->selected;
    sint32 selected_idx = prev_idx + 1;
    uint32 voice_handle;
    FUNCTION_MARKER(0x800647E4, "RASHCDF.BIN");
    XASSERT((sint8)choices->count > 0 && prev_idx >= 0 && prev_idx < (sint8)choices->count);
    if (selected_idx >= ((sint8)choices->count))
        selected_idx = 0;
    if (selected_idx != prev_idx)
    {
        do
        {
            const RESOURCE_OPTION *option = choices->options + ((sint32)((uint32)selected_idx));
            uint32 progress_bit;
            sint32 option_kind;
            if (!(option->mask & menu_navigation_state.entry_mask))
                goto next_option;
            option_kind = (sint8)option->kind;
            if (option_kind == 4 || option_kind == 8)
            {
                progress_bit = option->value;
                if (((option_kind == 4) ? game_progress.course_flags : game_progress.tour_flags)[(uint32)(((sint8)option->value) >> 3)] >> (progress_bit & 7) & 1)
                    goto next_option;
            }
            if (option->flags & 64 && !pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (option->flags & 32 && pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (option->flags & 128 && pad_ports[0].type >> 4 != 8)
                goto next_option;
            break;
        next_option:
            selected_idx += 1;

            if (selected_idx >= ((sint8)choices->count))
                selected_idx = 0;
        } while (selected_idx != prev_idx);
    }
    voice_handle = frontend_audio_play_effect((selected_idx == ((sint8)choices->selected)) ? 4 : 1);
    choices->selected = (uint8)selected_idx;
    return voice_handle;
}

uint32 resource_choices_bind_roots(void)
{
    uint32 index;
    FUNCTION_MARKER(0x80063720, "RASHCDF.BIN");
    for (index = 37; index != 0; --index)
    {
        *((&resource_directory[0]) + ((sint32)(index - 1))) = 0;
    }

    resource_directory[0] = &resource_roots[0];
    resource_directory[1] = &resource_roots[1];
    resource_directory[2] = &resource_roots[2];
    resource_directory[3] = &resource_roots[3];
    resource_directory[4] = &resource_roots[4];
    resource_directory[5] = &resource_roots[5];
    resource_directory[6] = &resource_roots[6];
    resource_directory[9] = &resource_roots[9];
    resource_directory[11] = &resource_roots[11];
    resource_directory[12] = &resource_roots[12];
    resource_directory[13] = &resource_roots[13];
    resource_directory[36] = &resource_roots[36];
    resource_directory[8] = &resource_roots[8];
    resource_directory[10] = &resource_roots[10];
    resource_directory[7] = &resource_roots[7];
    resource_directory[14] = &resource_roots[14];
    resource_directory[15] = &resource_roots[15];
    resource_directory[16] = &resource_roots[16];
    resource_directory[17] = &resource_roots[17];
    resource_directory[18] = &resource_roots[18];
    resource_directory[19] = &resource_roots[19];
    resource_directory[20] = &resource_roots[20];
    resource_directory[21] = &resource_roots[21];
    resource_directory[22] = &resource_roots[22];
    resource_directory[23] = &resource_roots[23];
    resource_directory[24] = &resource_roots[24];
    resource_directory[25] = &resource_roots[25];
    resource_directory[26] = &resource_roots[26];
    resource_directory[27] = &resource_roots[27];
    resource_directory[28] = &resource_roots[28];
    resource_directory[29] = &resource_roots[29];
    resource_directory[30] = &resource_roots[30];
    resource_directory[32] = &resource_roots[32];
    resource_directory[31] = &resource_roots[31];
    resource_directory[33] = &resource_roots[33];
    resource_directory[34] = &resource_roots[34];
    resource_directory[35] = &resource_roots[35];
    return 0x800884A8;
}

void resource_choice_set_game_mode(MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x800685BC, "RASHCDF.BIN");
    uint32 mode;
    if (!entry)
        return;
    if ((uint32)entry->kind != 12 && (uint32)entry->kind != 13)
        return;
    switch (entry->choice_label->selector)
    {
        case 2:
        case 3:
        case 5:
            mode = 32;
            break;
        case 6:
            mode = 1;
            break;
        case 7:
        case 31:
            mode = 4;
            break;
        case 27:
            mode = 16;
            break;
        case 28:
            mode = 17;
            break;
        case 29:
            mode = 8;
            break;
        case 30:
            mode = 24;
            break;
        default:
            return;
    }
    game_options.mode = mode;
}

void resource_choices_reset(void)
{
    uint32 i;
    for (i = 0; i < 37; ++i)
    {
        resource_roots[i].selected = 0;
        resource_directory[i] = 0;
    }
    resource_selection_state = (RESOURCE_SELECTION_STATE){0};
}

static const RESOURCE_RECORD *find_selected_record(uint32 record_field, uint32 match_value)
{
    RESOURCE_ROOT *root = resource_selection_state.current_root;
    const RESOURCE_OPTION *options;
    const RESOURCE_RECORD *record;
    uint32 selected_idx, record_count, record_idx;
    if (!root)
        return 0;
    options = root->options;
    if (!options)
        return 0;
    selected_idx = root->selected;
    if (selected_idx >= 128)
        selected_idx |= 0xffffff00;
    const RESOURCE_OPTION *selected_option = options + (sint32)selected_idx;
    record_count = selected_option->record_count;
    record = selected_option->records;
    if (record_count == 0 || record_count >= 32768)
        return 0;
    for (record_idx = 0; record_idx < record_count; ++record_idx, ++record)
    {
        if ((record_field == 2 ? record->subtype : record->kind) == match_value)
            return record;
    }
    return 0;
}

const RESOURCE_RECORD *resource_record_find_subtype(uint32 subtype)
{
    FUNCTION_MARKER(0x80064154, "RASHCDF.BIN");
    return find_selected_record(2, subtype & 65535);
}

MENU_MOVIE *resource_record_find_movie(void)
{
    const RESOURCE_RECORD *record;
    FUNCTION_MARKER(0x800641D4, "RASHCDF.BIN");
    record = find_selected_record(0, 4);
    return record ? record->movie : 0;
}

/* Select first signed-byte value in a resource directory. */

uint32 resource_choice_select_value(RESOURCE_ROOT *resource, uint32 option_value)
{
    FUNCTION_MARKER(0x800630C0, "RASHCDF.BIN");
    uint32 count = ((sint8)resource->count);
    const RESOURCE_OPTION *table;
    uint32 index;
    if (((sint32)count) <= 0)
        return count;
    table = resource->options;
    for (index = 0; index < count; ++index, table += 1)
    {
        uint32 candidate_value = ((sint8)table->value);
        if (candidate_value == option_value)
        {
            resource->selected = ((uint8)index);
            return candidate_value;
        }
    }

    return 0;
}

/* Resource -> game settings, F8006310C. Void ABI: v0 is scratch. */

static uint32 selected_value(RESOURCE_ROOT *root)
{
    return (root->options + ((sint32)((uint32)(sint8)root->selected)))->value;
}

void resource_choice_apply(RESOURCE_ROOT *root)
{
    FUNCTION_MARKER(0x8006310C, "RASHCDF.BIN");
    uint32 vehicle_type, sound_mode, player_choice;
    uint32 actions, track_idx;
    RESOURCE_ROOT *variant_choice, *pad_choice;
    uint32 sound_mode_changed;
    uint8 *setting_out = NULL;
    if (!root || !root->options)
        return;
    switch ((uint32)root->kind)
    {
        case 0:
            vehicle_type = selected_value(root);
            actions = menu_navigation_state.actions;
            player_profiles[0].vehicle_type = ((uint8)vehicle_type);
            if (actions & 192)
            {
                variant_choice = *((vehicle_type == 1) ? (&resource_directory[2]) : (&resource_directory[1]));
                player_profiles[0].vehicle_variant = ((uint8)0);
                resource_choice_select_value(variant_choice, 0);
            }
            return;

        case 1:

        case 2:
            setting_out = &player_profiles[0].vehicle_variant;
            break;

        case 3:

        case 8:

        case 15:

        case 18:

        case 22:
            setting_out = &game_options.course_id;
            break;

        case 4:

        case 5:

        case 16:

        case 19:

        case 23:

        case 24:
            setting_out = &player_profiles[0].rider;
            break;

        case 6:
            setting_out = &game_options.difficulty;
            break;

        case 7:

        case 62:
            setting_out = &player_profiles[game_options.active_player].rider;
            break;

        case 9:
            setting_out = &game_options.player_count;
            break;

        case 10:
            setting_out = &menu_options_state.leaderboard_course;
            break;

        case 11:
            setting_out = &game_options.opponents;
            break;

        case 12:
            setting_out = &game_options.traffic;
            break;

        case 13:
            setting_out = &game_options.police;
            break;

        case 14:
            game_options.track_index = ((uint8)selected_value(root));
            game_options.course_id = ((uint8)(selected_value(root) + 38));
            return;

        case 17:

        case 20:

        case 21:

        case 25:
            setting_out = &player_profiles[1].rider;
            break;

        case 26:
            setting_out = &player_profiles[0].team_setting;
            break;

        case 27:
            setting_out = &player_profiles[1].team_setting;
            break;

        case 28:
            sound_mode = selected_value(root);
            sound_mode_changed = ((uint32)audio_preferences.sound_mode) != sound_mode;
            audio_preferences.sound_mode = ((uint8)sound_mode);
            audio_voices_set_mono(sound_mode == 0);
            if (sound_mode_changed)
                frontend_audio_play_toggle(((sint8)audio_preferences.sound_mode));
            return;

        case 29:
            setting_out = &game_options.viewport_mode;
            break;

        case 30:
            setting_out = &game_options.session_setting;
            break;

        case 31:
            setting_out = &menu_music_state.selected_track;
            break;

        case 32:
            track_idx = menu_music_state.selected_track;
            audio_preferences.music_enabled[track_idx] = ((uint8)selected_value(root));
            track_idx = menu_music_state.selected_track;
            music_track_enable(track_idx, ((sint8)audio_preferences.music_enabled[track_idx]));
            return;

        case 33:
            pad_choice = resource_directory[34];
            player_choice = selected_value(root);
            menu_navigation_state.player = ((uint8)player_choice);
            resource_choice_select_value(pad_choice, ((sint8)player_profiles[((player_choice < 128) ? player_choice : (player_choice | 0xffffff00))].pad_mode));
            resource_choice_select_value(resource_directory[35], ((sint8)player_profiles[(uint32)((sint8)menu_navigation_state.player)].player_option));
            return;

        case 34:
            setting_out = &player_profiles[((uint32)(sint8)menu_navigation_state.player)].pad_mode;
            break;

        case 35:
            setting_out = &player_profiles[((uint32)(sint8)menu_navigation_state.player)].player_option;
            break;

        case 36:
            menu_navigation_state.confirm_choice = (uint8)selected_value(root);
            return;

        default:
            return;
    }

    if (setting_out)
        *setting_out = (uint8)selected_value(root);
}

/* Resource-group selection and mask, actual F-overlay MIPS. */

uint32 resource_choices_set_mode_mask(uint32 mode)
{
    FUNCTION_MARKER(0x80064254, "RASHCDF.BIN");
    uint32 mask = mode < 6 ? 1u << mode : 1;
    menu_navigation_state.entry_mask = ((uint8)mask);
    return mask; /* v1=800A0000 is a scratch register, not a 64-bit result. */
}

static void resource_groups_select(void)
{
    FUNCTION_MARKER(0x80068448, "RASHCDF.BIN");
    uint32 mode = game_options.mode;
    RESOURCE_ROOT *course_choices;
    RESOURCE_ROOT *rider_choices;
    RESOURCE_ROOT *peer_rider_choices;
    uint32 vehicle_type;
    uint32 rider_id;
    switch (mode)
    {
        case 32:
            vehicle_type = player_profiles[0].vehicle_type;
            resource_selection_state.groups[0] = resource_directory[3];
            if (vehicle_type > 1)
            {
                resource_selection_state.groups[1] = 0;
                resource_selection_state.groups[2] = 0;
                return;
            }
            rider_choices = *((&resource_directory[4]) + ((sint32)vehicle_type));
            resource_selection_state.groups[2] = 0;
            resource_selection_state.groups[1] = rider_choices;
            return;

        case 4:

        case 8:
            course_choices = *((mode == 4) ? (&resource_directory[8]) : (&resource_directory[22]));
            rider_choices = *((mode == 4) ? (&resource_directory[7]) : (&resource_directory[23]));
            resource_selection_state.groups[2] = 0;
            resource_selection_state.groups[0] = course_choices;
            resource_selection_state.groups[1] = rider_choices;
            return;

        case 16:

        case 24:
            course_choices = resource_directory[15];
            rider_choices = *((mode == 16) ? (&resource_directory[16]) : (&resource_directory[24]));
            peer_rider_choices = *((mode == 16) ? (&resource_directory[17]) : (&resource_directory[25]));
            resource_selection_state.groups[0] = course_choices;
            resource_selection_state.groups[1] = rider_choices;
            resource_selection_state.groups[2] = peer_rider_choices;
            return;

        case 17:
            rider_id = player_profiles[0].rider;
            rider_choices = resource_directory[19];
            resource_selection_state.groups[0] = resource_directory[18];
            resource_selection_state.groups[1] = rider_choices;
            peer_rider_choices = *((rider_id < 18 || rider_id >= 128) ? (&resource_directory[20]) : (&resource_directory[21]));
            resource_selection_state.groups[2] = peer_rider_choices;
            return;

        default:
            resource_selection_state.groups[0] = 0;
            resource_selection_state.groups[1] = 0;
            resource_selection_state.groups[2] = 0;
            return;
    }
}

/* Two-pass circular resource choice, F80062D6C actual MIPS. */

static uint32 progress_blocked(const RESOURCE_OPTION *option, uint32 option_kind)
{
    uint32 progress_bit = option->value;
    uint32 progress_byte_idx = ((progress_bit < 128) ? progress_bit : (progress_bit | 0xffffff00));
    progress_byte_idx = progress_byte_idx >> 3 | ((progress_byte_idx & 0x80000000) ? 0xe0000000 : 0);
    return ((uint32)((option_kind == 4) ? game_progress.course_flags : game_progress.tour_flags)[progress_byte_idx]) >> (progress_bit & 7) & 1;
}

static uint32 option_eligible(const RESOURCE_OPTION *option, uint32 use_option_flags, uint32 device_flags)
{
    uint32 option_kind;
    if (!(option->mask & menu_navigation_state.entry_mask))
        return 0;
    option_kind = option->kind;
    if ((option_kind == 4 || option_kind == 8) && progress_blocked(option, option_kind))
        return 0;
    if (use_option_flags)
        device_flags = option->flags;
    if (device_flags & 64 && !pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog || device_flags & 32 && pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog || device_flags & 128 && ((uint32)pad_ports[0].type) >> 4 != 8)
        return 0;
    return 1;
}

static sint32 find_available_option(const RESOURCE_ROOT *resource)
{
    FUNCTION_MARKER(0x80062D6C, "RASHCDF.BIN");
    uint32 search_pass;
    uint32 search_started = 0;
    for (search_pass = 0; search_pass < 2; ++search_pass)
    {
        sint32 option_count;
        sint32 option_idx = (sint8)resource->selected;
        sint32 visited_count = 0;
        if (((sint8)resource->count) <= 0)
            continue;
        do
        {
            const RESOURCE_OPTION *option = resource->options + option_idx;
            uint32 flags = search_pass ? 0 : ((uint32)option->flags);
            if (search_pass || flags & 16 || search_started)
            {
                if (option_eligible(option, search_pass, flags))
                    return option_idx;
                search_started = 1;
            }
            option_count = (sint8)resource->count;
            ++option_idx;
            if (option_idx >= option_count)
                option_idx = 0;
            ++visited_count;
        } while (visited_count < option_count);
    }

    return -1;
}

/* IDA draft refined against MIPS; table evidence in resource-select-table.json. */

static uint32 count_available(const RESOURCE_ROOT *choices)
{
    FUNCTION_MARKER(0x800649BC, "RASHCDF.BIN");
    sint32 option_count = ((sint8)choices->count);
    uint32 available_count = 0;
    uint32 option_idx;
    for (option_idx = 0; ((sint32)option_idx) < option_count; ++option_idx)
    {
        const RESOURCE_OPTION *option = choices->options + ((sint32)option_idx);
        uint32 option_kind;
        uint32 progress_bit;
        uint32 progress_byte_idx;
        if (!(option->mask & menu_navigation_state.entry_mask))
            continue;
        option_kind = option->kind;
        if (option_kind == 4 || option_kind == 8)
        {
            progress_bit = option->value;
            progress_byte_idx = ((progress_bit < 128) ? progress_bit : (progress_bit | 0xffffff00));
            progress_byte_idx = progress_byte_idx >> 3 | ((progress_byte_idx & 0x80000000) ? 0xe0000000 : 0);
            if (((uint32)((option_kind == 4) ? game_progress.course_flags : game_progress.tour_flags)[progress_byte_idx]) >> (progress_bit & 7) & 1)
                continue;
        }
        if (option->flags & 64 && !pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog)
            continue;
        if (option->flags & 32 && pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog)
            continue;
        if (option->flags & 128 && ((uint32)pad_ports[0].type) >> 4 != 8)
            continue;
        ++available_count;
    }

    return available_count;
}

void resource_select_entry(MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x800680E8, "RASHCDF.BIN");
    static RESOURCE_ROOT **const root_routes[72] = {
        &resource_directory[0], 0, 0, &resource_directory[3], 0, 0, 0, &resource_directory[6], &resource_directory[7], &resource_directory[8], 0, 0, &resource_directory[11], &resource_directory[12], &resource_directory[13], &resource_directory[10], 0, &resource_directory[14], 0, 0, 0, 0, 0, 0, &resource_directory[6], &resource_directory[15], &resource_directory[16], 0, &resource_directory[17], 0, &resource_directory[6], &resource_directory[18], &resource_directory[19], 0, 0, 0, &resource_directory[22], &resource_directory[23], 0, &resource_directory[6], &resource_directory[15], &resource_directory[24], &resource_directory[26], 0, &resource_directory[25], &resource_directory[27], 0, &resource_directory[6], &resource_directory[8], &resource_directory[9], 0, 0, 0, &resource_directory[7], 0, 0, 0, 0, 0, 0, 0, 0, 0, &resource_directory[29], &resource_directory[30], &resource_directory[31], &resource_directory[28], 0, &resource_directory[33], &resource_directory[34], &resource_directory[35],
        &resource_directory[36]};
    uint32 available_count;
    RESOURCE_ROOT **root_slot = 0;
    uint32 selector;
    RESOURCE_ROOT *resource;
    const RESOURCE_OPTION *options;
    const RESOURCE_OPTION *prev_option;
    resource_selection_state.current_root = 0;
    resource_selection_state.available_count = (uint8)0;
    if (!entry)
        return;
    if (((uint32)entry->kind) == 13)
    {
        selector = entry->choice_label->selector;
        if (selector >= 9 && selector <= 80)
            root_slot = root_routes[selector - 9];
        if (selector == 10 || selector == 13)
        {
            uint32 mode = player_profiles[0].vehicle_type;
            if (mode <= 1)
                root_slot = ((selector == 10) ? (&resource_directory[1]) : (&resource_directory[4])) + ((sint32)mode);
        }
        if (selector == 43)
            root_slot = (((sint32)((uint32)(sint8)player_profiles[0].rider)) < 18) ? (&resource_directory[20]) : (&resource_directory[21]);
        if (root_slot)
            resource_selection_state.current_root = *root_slot;
#if USE_NET
        if (online_ui_picker() && (selector == 34 || selector == 35))
            resource_selection_state.current_root = online_ui_resource(selector);
#endif
    }
    prev_option = resource_selection_state.current_option;
    resource = resource_selection_state.current_root;
    resource_selection_state.previous_option = prev_option;
    if (!resource)
        return;
    options = resource->options;
    if (!options)
        return;
    resource_selection_state.current_option = options + ((sint32)((uint32)(sint8)resource->selected));
    available_count = count_available(resource);
    resource_selection_state.available_count = ((uint8)available_count);
    return;
}

/* Resource refresh pass, derived from IDA and F8006738C MIPS. */

static uint32 choice_unavailable(RESOURCE_ROOT *choices)
{
    const RESOURCE_OPTION *option = choices->options + ((sint32)((uint32)(sint8)choices->selected));
    uint32 option_kind;
    uint32 progress_bit;
    uint32 progress_byte_idx;
    uint32 device_flags;
    if (!(option->mask & menu_navigation_state.entry_mask))
        return 1;
    option_kind = option->kind;
    if (option_kind == 4 || option_kind == 8)
    {
        progress_bit = option->value;
        progress_byte_idx = ((progress_bit < 128) ? progress_bit : (progress_bit | 0xffffff00));
        progress_byte_idx = progress_byte_idx >> 3 | ((progress_byte_idx & 0x80000000) ? 0xe0000000 : 0);
        if (((uint32)((option_kind == 4) ? game_progress.course_flags : game_progress.tour_flags)[progress_byte_idx]) >> (progress_bit & 7) & 1)
            return 1;
    }
    device_flags = option->flags;
    if (device_flags & 64 && !pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog || device_flags & 32 && pad_latched[((uint32)(sint8)menu_navigation_state.player)].analog)
        return 1;
    return device_flags & 128 && ((uint32)pad_ports[0].type) >> 4 != 8;
}

static void refresh_choice(RESOURCE_ROOT **root_slot, uint32 apply_setting)
{
    RESOURCE_ROOT *root = *root_slot;
    sint32 option_idx;
    if (!root || !root->options)
        return;
    if (choice_unavailable(root))
    {
        option_idx = find_available_option(*root_slot);
        if (option_idx == -1)
            return;
        root->selected = ((uint8)option_idx);
    }
    if (apply_setting)
        resource_choice_apply(root);
}

static uint32 menu_ineligible(MENU_ENTRY *entry)
{
    uint32 type = entry->kind, flags;
    if (type != 12 && type != 13 && type != 17)
        return 1;
    flags = entry->navigation_flags;
    if (flags & 0x40000000 && (uint32)pad_ports[0].type >> 4 != 8 || flags & 0x02000000 && pad_actuators[((uint32)(sint8)menu_navigation_state.player)].phase != 1 || flags & 0x10000000 && !game_options.option_latch || flags & 0x08000000 && game_options.mode != 4)
        return 1;
    return flags & 0x04000000 && game_options.mode == 4;
}

void resource_refresh_menu(void)
{
    FUNCTION_MARKER(0x8006738C, "RASHCDF.BIN");
    MENU_HEADER *menu;
    uint32 group_idx;
    RESOURCE_ROOT *root;
    sint32 choice_idx;
    if (!(game_options.mode & 32) && (uint32)game_options.difficulty != 0 && (uint32)game_options.difficulty != 2 && (uint32)game_options.difficulty != 4)
        game_options.difficulty = ((uint8)0);
    resource_choices_set_mode_mask(((sint8)game_options.difficulty));
    resource_groups_select();
    for (group_idx = 0; group_idx < 3; ++group_idx)
    {
        refresh_choice((&resource_selection_state.groups[0]) + ((sint32)group_idx), 1);
    }

    if (game_options.mode == 1)
        refresh_choice(&resource_directory[14], 1);
    refresh_choice(&resource_selection_state.current_root, 0);
    if (((uint32)pad_ports[0].type) >> 4 != 8)
    {
        if (game_options.mode == 8)
            player_profiles[0].team_setting = ((uint8)1);
        else
        {
            if (((uint32)player_profiles[0].team_setting) == 1)
            {
                player_profiles[0].team_setting = ((uint8)2);
                resource_choice_select_value(resource_directory[26], 2);
            }
            if (((uint32)player_profiles[1].team_setting) == 1)
            {
                player_profiles[1].team_setting = ((uint8)2);
                resource_choice_select_value(resource_directory[27], 2);
            }
        }
    }
    menu = menu_headers[((uint32)(sint16)menu_selection_state.cur_id)];
    menu_selection_state.current_menu = menu;
    if (menu->entries)
    {
        if (menu_ineligible((menu->entries + ((sint32)((uint32)(sint16)menu->selected)))))
        {
            uint32 first_entry_idx = menu_find_first_entry(menu_selection_state.current_menu);
            menu_selection_state.current_menu->selected = ((uint16)first_entry_idx);
        }
    }
    for (uint32 pad_idx = 0; pad_idx < 4; ++pad_idx)
    {
        uint32 pad_mode = player_profiles[pad_idx].pad_mode;
        if (pad_latched[pad_idx].analog)
        {
            if (pad_mode - 3 >= 2)
                player_profiles[pad_idx].pad_mode = 3;
        }
        else if (pad_mode - 3 < 2)
            player_profiles[pad_idx].pad_mode = 0;
    }

    root = resource_directory[33];
    if (root && root->options && choice_unavailable(root))
    {
        choice_idx = find_available_option(resource_directory[33]);
        if (choice_idx != -1)
            root->selected = ((uint8)choice_idx);
        resource_choice_select_value(root, ((sint8)menu_navigation_state.player));
    }
    root = resource_directory[34];
    if (root && root->options && choice_unavailable(root))
    {
        choice_idx = find_available_option(resource_directory[34]);
        if (choice_idx != -1)
            root->selected = ((uint8)choice_idx);
        resource_choice_select_value(root, ((sint8)player_profiles[(uint32)((sint8)menu_navigation_state.player)].pad_mode));
    }
}

uint32 resource_choice_prev_index(const RESOURCE_ROOT *root)
{
    sint32 initial_idx = (sint8)root->selected;
    sint32 idx = initial_idx + -1;
    sint32 type;
    const RESOURCE_OPTION *entry;
    uint32 id;
    FUNCTION_MARKER(0x800642DC, "RASHCDF.BIN");
    if (idx < 0)
        idx = ((sint8)root->count) - 1;
    while (idx != initial_idx)
    {
        entry = root->options + ((sint32)((uint32)idx));
        if (entry->mask & menu_navigation_state.entry_mask)
        {
            type = (sint8)entry->kind;
            if (type == 4 || type == 8)
            {
                id = entry->value;
                if (((type == 4) ? game_progress.course_flags : game_progress.tour_flags)[(uint32)(((sint32)(id << 24)) >> 27)] >> (id & 7) & 1)
                    goto next_option;
            }
            if (entry->flags & 64 && !pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (entry->flags & 32 && pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (!(entry->flags & 128) || pad_ports[0].type >> 4 == 8)
                break;
        }
    next_option:
        idx += -1;

        if (idx < 0)
            idx = ((sint8)root->count) - 1;
    }

    return idx;
}

uint32 resource_choice_next_index(const RESOURCE_ROOT *root)
{
    sint32 initial_idx = (sint8)root->selected;
    sint32 idx = initial_idx + 1;
    sint32 type;
    const RESOURCE_OPTION *entry;
    uint32 id;
    FUNCTION_MARKER(0x80064474, "RASHCDF.BIN");
    if (idx >= ((sint8)root->count))
        idx = 0;
    while (idx != initial_idx)
    {
        entry = root->options + ((sint32)((uint32)idx));
        if (entry->mask & menu_navigation_state.entry_mask)
        {
            type = (sint8)entry->kind;
            if (type == 4 || type == 8)
            {
                id = entry->value;
                if (((type == 4) ? game_progress.course_flags : game_progress.tour_flags)[(uint32)(((sint32)(id << 24)) >> 27)] >> (id & 7) & 1)
                    goto next_option;
            }
            if (entry->flags & 64 && !pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (entry->flags & 32 && pad_latched[((uint32)((sint8)menu_navigation_state.player))].analog)
                goto next_option;
            if (!(entry->flags & 128) || pad_ports[0].type >> 4 == 8)
                break;
        }
    next_option:
        idx += 1;

        if (idx >= ((sint8)root->count))
            idx = 0;
    }

    return idx;
}
