#include "hd.h"
#include <string.h>
#include <stdlib.h>

#include "video.h"
#include "resource_decoder.h"
#include "xport.h"
#include "psx_mdec.h"
#include "menu_entries.h"
#include "render.h"
#include "psx.h"
#include "psx_gpu.h"
#include "menu_input.h"
#include "session.h"
#include "menu.h"
#include "menu_assets.h"
#include "runtime.h"
#include "resource_io.h"
#include "audio.h"
#include "psx_spu.h"
#include "actors.h"
#include "common.h"
#include "audio_stream.h"
#include "camera.h"
#include "effects.h"
#include "resource_stream.h"
#include "scene_resources.h"

#if !defined(AP_WEB)

typedef struct EA_MOVIE
{
    FILE *video, *audio;
    EA_FRAME_DECODER decoder;
    uint8 body[65536], sound[65536];
    uint32 sound_bytes, sound_block, sound_blocks, sound_sample;
    sint16 history1[2], history2[2], samples[2][28];
    uint32 ordinal, has_audio, audio_done, audio_failed, paused;
    uint64 start_field, pause_field, consumed;
} EA_MOVIE;

static EA_MOVIE *movie;

static uint32 video_read_be32(const uint8 *input_bytes)
{
    return (uint32)input_bytes[0] << 24 | (uint32)input_bytes[1] << 16 | (uint32)input_bytes[2] << 8 | input_bytes[3];
}

static int chunk(FILE *file, uint8 *body, uint32 *tag, uint32 *bytes, int audio)
{
    uint8 header[8];
    for (;;)
    {
        uintptr count = xport_fread(header, 1, 8, file);
        uint32 length;
        if (!count)
            return 0;
        if (count != 8)
            return -1;
        *tag = video_read_be32(header);
        length = video_read_be32(header + 4);
        if (length < 8 || length > 65536)
            return -1;
        *bytes = length - 8;
        if (audio ? (*tag == 0x61753030 || *tag == 0x61753031) : (*tag == 0x4d444543 || *tag == 0x564c4330))
            return xport_fread(body, 1, *bytes, file) == *bytes ? 1 : -1;
        if (fseek(file, *bytes, SEEK_CUR))
            return -1;
    }
}

static void close_movie(void *context)
{
    if (movie)
    {
        if (movie->video)
            fclose(movie->video);
        if (movie->audio)
            fclose(movie->audio);
        free(movie);
        movie = NULL;
    }
}

static sint32 open_movie(void *context, const char *path)
{
    uint32 tag, bytes = 0;
    int found;
    movie = (EA_MOVIE *)calloc(1, sizeof(*movie));
    if (!movie)
        return -1;
    movie->video = xport_fopen(path, "rb");
    movie->audio = xport_fopen(path, "rb");
    if (!movie->video || !movie->audio || !ea_frame_init(&movie->decoder))
    {
        close_movie(NULL);
        return -1;
    }
    found = chunk(movie->audio, movie->sound, &tag, &bytes, 1);
    if (found < 0)
    {
        close_movie(NULL);
        return -1;
    }
    movie->has_audio = found > 0;
    movie->audio_done = !found;
    movie->sound_bytes = bytes;
    movie->sound_blocks = found && bytes >= 8 ? (bytes - 8) / 30 : 0;
    movie->sound_sample = 56;
    movie->start_field = xport_frame();
    return 1;
}

static uint32 audio_movie(void *context, sint16 *out, uint32 frames)
{
    uint32 produced = 0, channel, index, tag, bytes;
    if (!movie || movie->paused || !movie->has_audio)
        return 0;
    while (produced < frames)
    {
        if (movie->sound_sample >= 56)
        {
            uint8 block[16];
            if (movie->sound_block >= movie->sound_blocks)
            {
                int found = chunk(movie->audio, movie->sound, &tag, &bytes, 1);
                if (found <= 0)
                {
                    movie->audio_done = 1;
                    movie->audio_failed = found < 0;
                    break;
                }
                movie->sound_bytes = bytes;
                movie->sound_blocks = bytes >= 8 ? (bytes - 8) / 30 : 0;
                movie->sound_block = 0;
                if (!movie->sound_blocks)
                    continue;
            }
            for (channel = 0; channel < 2; ++channel)
            {
                const uint8 *packed = movie->sound + 8 + 15 * (channel * movie->sound_blocks + movie->sound_block);
                block[0] = packed[0];
                block[1] = 0;
                memcpy(block + 2, packed + 1, 14);
                spu_decode_adpcm_block(block, movie->history1 + channel, movie->history2 + channel, movie->samples[channel]);
            }
            movie->sound_block++;
            movie->sound_sample = 0;
        }
        index = movie->sound_sample++ / 2;
        out[produced * 2] = movie->samples[0][index];
        out[produced * 2 + 1] = movie->samples[1][index];
        produced++;
    }
    movie->consumed += produced;
    return produced;
}

static sint32 next_movie(void *context, uint8 *rgb, uint32 capacity, XportFmvFrame *frame)
{
    uint32 tag, bytes, audio_done;
    uint64 elapsed_fields, audio_frames;
    int playback_state;
    if (!movie)
        return -1;
    xport_audio_lock();
    elapsed_fields = xport_frame() - movie->start_field;
    audio_frames = movie->consumed;
    audio_done = movie->audio_done;
    playback_state = movie->audio_failed ? -1 : movie->paused != 0;
    xport_audio_unlock();
    if (playback_state < 0)
        return -1;
    uint32 waiting = movie->has_audio ? !audio_done && audio_frames * 15 < (uint64)movie->ordinal * 44100 : elapsed_fields * 15 * FIELD_RATE_DENOMINATOR < (uint64)movie->ordinal * FIELD_RATE_NUMERATOR;
    if (playback_state || waiting)
        return 0;
    for (;;)
    {
        int chunk_status = chunk(movie->video, movie->body, &tag, &bytes, 0);
        if (chunk_status <= 0)
            return chunk_status < 0 ? -1 : audio_done ? 2 : 0;
        if (tag == 0x564c4330)
        {
            if (!ea_vlc_build(&movie->decoder.vlc, movie->body, bytes))
                return -1;
            continue;
        }
        if (!ea_frame_decode(&movie->decoder, movie->body, bytes, rgb, capacity, &frame->width, &frame->height))
            return -1;
        frame->number = movie->has_audio ? video_read_be32(movie->body + 4) : movie->ordinal;
        movie->ordinal++;
        return 1;
    }
}

static void pause_movie(void *context, sint32 paused)
{
    if (!movie)
        return;
    xport_audio_lock();
    if (paused && !movie->paused)
        movie->pause_field = xport_frame();
    else if (!paused && movie->paused)
        movie->start_field += xport_frame() - movie->pause_field;
    movie->paused = paused != 0;
    xport_audio_unlock();
}

static sint32 has_audio_movie(void *context)
{
    return movie && movie->has_audio;
}

int fmv_install(void)
{
    static const XportFmvBackend backend = {open_movie, next_movie, pause_movie, close_movie, audio_movie, has_audio_movie};
    return xport_fmv_set_backend(&backend, NULL);
}
#else
int fmv_install(void)
{
    return xport_fmv_set_backend(NULL, NULL);
}
#endif

int ea_frame_init(EA_FRAME_DECODER *decoder)
{
    if (!decoder)
        return 0;
    decoder->environment = mdec_default_environment;
    return ea_vlc_build(&decoder->vlc, NULL, 0);
}

int ea_frame_decode(EA_FRAME_DECODER *decoder, const uint8 *body, uint32 bytes, uint8 *rgb, uint32 capacity, uint32 *width, uint32 *height)
{
    uint32 w, h, coefficient_word_count, available_halfwords, consumed_halfwords, x, y, block, row, column;
    const uint16 *input;
    sint16 blocks[384];
    uint32 pixels[256];
    if (!decoder || !body || !rgb || !width || !height || bytes < 20 || bytes - 8 > sizeof(decoder->encoded) - 8)
        return 0;
    w = (uint32)body[0] << 8 | body[1];
    h = (uint32)body[2] << 8 | body[3];
    if (!w || w > 640 || w & 15 || !h || h > 256 || capacity < w * h * 3)
        return 0;
    memcpy(decoder->encoded, body + 8, bytes - 8);
    memset(decoder->encoded + bytes - 8, 0, 8);
    coefficient_word_count = ea_vlc_decode(&decoder->vlc, decoder->encoded, bytes, decoder->coefficients, 65536);
    if (!coefficient_word_count)
        return 0;
    input = (const uint16 *)(decoder->coefficients + 1);
    available_halfwords = (coefficient_word_count - 1) * 2;
    for (x = 0; x < w; x += 16)
    {
        for (y = 0; y < h; y += 16)
        {
            for (block = 0; block < 6; ++block)
            {
                MdecRleBlock rle;
                mdec_rle_begin(&rle);
                if (mdec_rle_decode(&rle, input, available_halfwords, &consumed_halfwords, block < 2 ? decoder->environment.iq_c : decoder->environment.iq_y) != 1)
                    return 0;
                input += consumed_halfwords;
                available_halfwords -= consumed_halfwords;
                memcpy(blocks + block * 64, rle.coefficients, sizeof(rle.coefficients));
                if (mdec_idct(blocks + block * 64, decoder->environment.dct))
                    return 0;
            }
            if (mdec_color(pixels, blocks, 0))
                return 0;
            for (row = 0; row < 16 && y + row < h; ++row)
            {
                for (column = 0; column < 16; ++column)
                {
                    uint32 pixel = pixels[row * 16 + column];
                    uint8 *out = rgb + ((y + row) * w + x + column) * 3;
                    out[0] = (uint8)pixel;
                    out[1] = (uint8)(pixel >> 8);
                    out[2] = (uint8)(pixel >> 16);
                }
            }
        }
    }
    *width = w;
    *height = h;
    return 1;
}

static const char *const movie_names[42] = {"ea_logo.wve", "intro.wve", "spazpunt.wve", "gangs.wve", "gauntlet.wve", "movingup.wve", "busted.wve", "got_oink.wve", "thesetup.wve", "jailbrak.wve", "credits.wve", "rr_logo.str", "modejb.str", "modefivo.str", "modett.str", "modeh2h.str", "modecnr.str", "modescar.str", "modeh2hs.str", "trophy.str", "options.str", "cruisea1.str", "cruisea2.str", "cruisea3.str", "cruiseb1.str", "cruiseb2.str", "cruiseb3.str", "cruises1.str", "cruises2.str", "cruises3.str", "sporta1.str", "sporta2.str", "sporta3.str", "sportb1.str", "sportb2.str", "sportb3.str", "sports1.str", "sports2.str", "sports3.str", "cop1.str", "cop2.str", "cop3.str"};

static struct
{
    uint8 *rgb;
    uint16 *pixels;
    XportFmvFrame frame;
    sint32 x, y;
    uint32 mode, ready, session;
    const MENU_MOVIE *descriptor;
} preview;

int fmv_path(const MENU_MOVIE *descriptor, char *path, uint32 capacity)
{
    const char *name = movie_names[descriptor->clip_id];
    int length = snprintf(path, capacity, "DATA/FE/%s", name);
    return length > 0 && (uint32)length < capacity;
}

int menu_fmv_active(void)
{
    return preview.rgb != NULL;
}

void menu_fmv_close(void)
{
    if (preview.session)
        xport_fmv_close();
    free(preview.rgb);
    free(preview.pixels);
    preview.rgb = NULL;
    preview.pixels = NULL;
    preview.ready = 0;
    preview.session = 0;
}

int menu_fmv_open(const MENU_MOVIE *descriptor)
{
    char path[128];
    if (preview.session || !preview.rgb || preview.descriptor != descriptor)
        menu_fmv_close();
    if (!fmv_path(descriptor, path, sizeof(path)) || !fmv_install())
        return 0;
    if (!preview.rgb)
    {
        preview.rgb = (uint8 *)malloc(491520);
        preview.pixels = (uint16 *)malloc(327680);
    }
    if (!preview.rgb || !preview.pixels || xport_fmv_open(path) <= 0)
    {
        menu_fmv_close();
        return 0;
    }
    preview.x = (sint16)descriptor->x;
    preview.y = (sint16)descriptor->y;
    preview.mode = descriptor->display_mode;
    preview.descriptor = descriptor;
    preview.session = 1;
    return 1;
}

uint32 menu_fmv_next(sint32 x, sint32 y, uint32 mode)
{
    int frame_status = xport_fmv_next(preview.rgb, 491520, &preview.frame);
    if (frame_status < 0)
    {
        menu_fmv_close();
        XASSERT(0);
    }
    if (frame_status == 2)
    {
        xport_fmv_close();
        preview.session = 0;
        return 0;
    }
    preview.x = x;
    preview.y = y;
    preview.mode = mode;
    if (frame_status == 1)
    {
        uint32 index;
        for (index = 0; index < preview.frame.width * preview.frame.height; ++index)
        {
            const uint8 *pixel = preview.rgb + index * 3;
            preview.pixels[index] = (uint16)(pixel[0] >> 3 | (pixel[1] >> 3) << 5 | (pixel[2] >> 3) << 10);
        }
        preview.ready = 1;
    }
    return 1;
}

void menu_fmv_present(void)
{
    RENDER_CONTEXT *context;
    RENDER_ENV *disp_env;
    PSX_RECT rectangle;
    if (!preview.ready)
        return;
    context = cur_render_context;
    disp_env = &context->env[context->disp_idx];
    rectangle.x = (sint16)(preview.x + disp_env->draw.ofs[0]);
    rectangle.y = (sint16)(preview.y + disp_env->draw.ofs[1]);
    rectangle.w = (sint16)preview.frame.width;
    rectangle.h = (sint16)preview.frame.height;
    if (preview.mode)
        LoadImagePSX(&rectangle, (uint32 *)preview.pixels);
    else
    {
        rectangle.x = (sint16)(rectangle.x * 3 / 2);
        rectangle.w = (sint16)(rectangle.w * 3 / 2);
        LoadImagePSX(&rectangle, (uint32 *)preview.rgb);
    }
    hd_ui_image_rgb(preview.rgb, 491520, preview.frame.width, preview.frame.height, preview.x, preview.y);
}

MENU_VIDEO_STATE menu_video_state;

static uint32 selected_label_kind(MENU_HEADER *menu)
{
    uint32 index = menu->selected;
    if (index >= 32768)
        index |= 0xffff0000;
    return menu_choice_label_kind(menu->entries + ((sint32)index));
}

static uint32 update_preview(MENU_HEADER *menu, MENU_MOVIE *descriptor)
{
    FUNCTION_MARKER(0x8006E6F4, "RASHCDF.BIN");
    if (!descriptor)
        return 1;
    if (!(menu->flags & 2) || ((sint32)menu_frame_state.idle_ticks) < 151)
        return menu_video_stop();
    if (menu_video_state.flags & 1)
        menu_preview_tick(descriptor);
    else if ((uint32)menu->kind == (uint32)menu_selection_state.cur_id)
        menu_preview_start(descriptor);
    return 1;
}

uint32 menu_video_draw_entry(MENU_HEADER *menu, MENU_ENTRY *entry)
{
    FUNCTION_MARKER(0x8006E4D8, "RASHCDF.BIN");
    MENU_MOVIE *local = entry->movie, *desc = 0;
    uint32 kind, type = entry->kind, fallback = 0;
    switch (type)
    {
        case 2:
            desc = local;
            break;
        case 3:
            desc = local;
            desc->clip_id = (selected_label_kind(menu) == 3 ? 20 : 11);
            break;
        case 4:
        case 6:
            desc = resource_record_find_movie();
            if (desc)
            {
                desc->x = local->x;
                desc->y = local->y;
            }
            else if (type == 6)
            {
                kind = selected_label_kind(menu);
                fallback = kind != 6 && kind != 4 && kind != 5 && kind != 7;
            }
            break;
        case 5:
            fallback = 1;
            break;
        default:
            break;
    }
    if (fallback)
    {
        desc = local;
        if (selected_label_kind(menu) == 2)
            desc->clip_id = 19;
        else
            switch (game_options.mode)
            {
                case 1:
                case 17:
                    desc->clip_id = 13;
                    break;
                case 4:
                    desc->clip_id = 14;
                    break;
                case 8:
                case 24:
                    desc->clip_id = 17;
                    break;
                case 16:
                    desc->clip_id = 15;
                    break;
                case 32:
                    desc->clip_id = 12;
                    break;
                default:
                    desc = 0;
                    break;
            }
    }
    return desc ? update_preview(menu, desc) : 1;
}

void menu_video_set_fullscreen(uint32 video)
{
    screen_clear();
    render_set_viewport(0, video ? 8 : 0, video ? 320 : 512, video ? 224 : 240);
    render_set_background(1, 0, 0, 0);
    render_clear_ready();
    render_wait_ready();
    cur_render_context->env[0].disp.isrgb24 = ((uint8)video);
    cur_render_context->env[1].disp.isrgb24 = ((uint8)video);
}

/* Replace the standalone fullscreen codec loop with the shared player */
uint32 menu_fullscreen_play(MENU_HEADER *menu)
{
    MENU_ENTRY *item;
    MENU_MOVIE *descriptor;
    char path[128];
    sint32 playback_status;
    XportFmvPresentation presentation = {0};
    FUNCTION_MARKER(0x8006DB5C, "RASHCDF.BIN");
    item = menu->entries;
    if (!item)
        return 0;
    if (!(menu->flags & 2))
    {
        menu_video_stop();
        menu->phase = (uint16)0;
        menu_video_state.transition_delay = (uint8)1;
        return 0;
    }
    if ((uint32)menu->phase != 0x7fff)
    {
        menu->phase = ((uint16)(menu->phase - 1));
        return 0;
    }
    if (read_jobs_wait(0) || menu_video_state.flags & 1)
        return 0;
    descriptor = item->movie;
    const sint32 playback_ready = fmv_path(descriptor, path, sizeof(path)) && fmv_install();
    XASSERT(playback_ready);
    (void)playback_ready;

    menu_video_set_fullscreen(1);
    presentation.width = 320;
    presentation.height = 224;
    presentation.video_x = (sint16)descriptor->x;
    presentation.video_y = (sint16)descriptor->y;
    presentation.controllers = 1;
    presentation.skip_buttons = PADstart | PADRdown;
    runtime_movie_begin();
    playback_status = xport_fmv_play_presented(path, 0, descriptor->repeat, &presentation);
    runtime_movie_end();
    menu_video_set_fullscreen(0);
    menu_video_state.flags = ((uint16)(menu_video_state.flags & 0xfff8));
    menu_video_state.transition_delay = (uint8)1;
    menu->phase = (uint16)3;
    XASSERT(!(playback_status < 0));

    return 0;
}

uint32 menu_preview_start(MENU_MOVIE *desc)
{
    FUNCTION_MARKER(0x8006FEF4, "RASHCDF.BIN");
    if (read_jobs_wait(0) || menu_video_state.flags & 1)
        return 0;
    const uint32 preview_opened = menu_fmv_open(desc);
    XASSERT(preview_opened);
    (void)preview_opened;

    desc->frame_count = 1;
    menu_video_state.flags = ((uint16)(menu_video_state.flags | 1));
    return 1;
}

uint32 menu_preview_tick(MENU_MOVIE *desc)
{
    FUNCTION_MARKER(0x80070018, "RASHCDF.BIN");
    uint32 playback_active = 1;
    if (menu_video_state.flags & 4)
        return menu_video_stop();
    if (!(menu_video_state.flags & 1))
    {
        if (menu_video_state.flags & 2)
            return menu_preview_start(desc);
        menu_video_state.flags = ((uint16)(menu_video_state.flags | 2));
        return 0;
    }
    if (!menu_fmv_next((sint16)desc->x, (sint16)desc->y, desc->display_mode))
    {
        menu_video_state.flags = ((uint16)(menu_video_state.flags & 0xfffe | 2));
        playback_active = 0;
    }
    ++desc->frame_count;
    return playback_active;
}

uint32 menu_video_stop(void)
{
    FUNCTION_MARKER(0x8006FE6C, "RASHCDF.BIN");
    if (menu_fmv_active() || menu_video_state.flags & 1)
    {
        menu_fmv_close();
        menu_video_state.flags = ((uint16)(menu_video_state.flags & 0xfff8));
    }
    return 1;
}

uint32 menu_video_apply_stop_request(void)
{
    FUNCTION_MARKER(0x8006FED4, "RASHCDF.BIN");
    return menu_video_stop();
}

/* F8006DE5C: original video frame/end bookkeeping, codec/display boundaries. */

static void close_video(void)
{
    menu_fmv_close();
    menu_video_state.flags = ((uint16)(menu_video_state.flags & 0xfffe));
    menu_video_set_fullscreen(0);
}

uint32 menu_fullscreen_tick(MENU_HEADER *menu)
{
    FUNCTION_MARKER(0x8006DE5C, "RASHCDF.BIN");
    MENU_ENTRY *item;
    MENU_MOVIE *desc;
    uint32 playback_active = 1;
    if (!(menu_video_state.flags & 1))
        return 1;
    item = menu->entries;
    if (!item)
        return 1;
    desc = item->movie;
    if (menu_video_state.flags & 4)
    {
        menu_video_state.flags = ((uint16)(menu_video_state.flags & 0xfff8));
        menu_fmv_close();
        menu_video_set_fullscreen(0);
        return 0;
    }
    if (!menu_fmv_next((sint16)desc->x, (sint16)desc->y, desc->display_mode))
    {
        close_video();
        menu_video_state.transition_delay = ((uint8)1);
        playback_active = 0;
    }
    desc->frame_count += 1;
    return playback_active;
}
