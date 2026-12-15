#include <stdlib.h>
#include <string.h>

#include "resource_decoder.h"
#include "xport.h"
#include "psx.h"
#include "common.h"

RESOURCE_VLC_STATE resource_vlc_state;

uint32 resource_vlc_init(void)
{
    FUNCTION_MARKER(0x800201C0, "SLUS_010.53");
    uint32 enabled = resource_vlc_state.enabled;
    HEAP_BLOCK *long_reservation, *short_reservation;
    if (enabled)
        return enabled;
    XASSERT(!resource_vlc_state.long_table && !resource_vlc_state.short_table);

    long_reservation = heap_alloc(0x6000, 0);
    resource_vlc_state.long_reservation = long_reservation;
    if (long_reservation)
    {
        resource_vlc_state.long_table = malloc(sizeof(*resource_vlc_state.long_table));
        XASSERT(resource_vlc_state.long_table);
    }
    short_reservation = heap_alloc(0x600, 0);
    long_reservation = resource_vlc_state.long_reservation;
    resource_vlc_state.short_reservation = short_reservation;
    if (short_reservation)
    {
        resource_vlc_state.short_table = malloc(sizeof(*resource_vlc_state.short_table));
        XASSERT(resource_vlc_state.short_table);
    }
    if (!long_reservation || !short_reservation)
        return resource_vlc_close();
    resource_vlc_state.enabled = 1;
    return 1;
}

uint32 resource_vlc_close(void)
{
    HEAP_BLOCK *reservation;
    FUNCTION_MARKER(0x80020228, "SLUS_010.53");
    reservation = resource_vlc_state.long_reservation;
    if (reservation)
        heap_release(reservation);
    resource_vlc_state.long_reservation = 0;
    reservation = resource_vlc_state.short_reservation;
    if (reservation)
        heap_release(reservation);
    resource_vlc_state.short_reservation = 0;
    free(resource_vlc_state.long_table);
    free(resource_vlc_state.short_table);
    resource_vlc_state.long_table = NULL;
    resource_vlc_state.short_table = NULL;
    resource_vlc_state.active_long = NULL;
    resource_vlc_state.active_short = NULL;
    resource_vlc_state.enabled = 0;
    return 0;
}

static uint32 build_tables(RESOURCE_VLC_LONG_TABLE *long_table, RESOURCE_VLC_SHORT_TABLE *short_table, const uint8 *values)
{
    uint32 code_idx, decoded_symbol, code_length, prefix, suffix_count, suffix, lookup_idx;
    uint16 encoded_symbol, encoded_prefix;
    FUNCTION_MARKER(0x800202B8, "SLUS_010.53");
    resource_vlc_state.active_long = long_table;
    resource_vlc_state.active_short = short_table;
    if (!long_table || !short_table)
        return UINT32_MAX;
    if (!values)
        values = ea_vlc_default_values;
    for (code_idx = 0; code_idx < 96; ++code_idx)
    {
        memcpy(&encoded_symbol, values, sizeof(encoded_symbol));
        decoded_symbol = encoded_symbol;
        values += 2;
        code_length = ea_vlc_codes[code_idx * 4];
        memcpy(&encoded_prefix, ea_vlc_codes + 2 + code_idx * 4, sizeof(encoded_prefix));
        prefix = encoded_prefix >> 3;
        suffix_count = 1u << (13 - code_length & 31);
        if ((sint32)suffix_count <= 0)
            continue;
        for (suffix = 0; suffix < suffix_count; ++suffix)
        {
            lookup_idx = prefix | suffix;
            long_table->lengths[lookup_idx] = (uint8)code_length;
            long_table->values[lookup_idx] = (uint16)decoded_symbol;
        }
    }
    for (code_idx = 0; code_idx < 128; ++code_idx)
    {
        memcpy(&encoded_symbol, values, sizeof(encoded_symbol));
        decoded_symbol = encoded_symbol;
        values += 2;
        code_length = ea_vlc_codes[384 + code_idx * 4];
        memcpy(&encoded_prefix, ea_vlc_codes + 386 + code_idx * 4, sizeof(encoded_prefix));
        prefix = encoded_prefix >> 7;
        suffix_count = 1u << (9 - code_length & 31);
        if ((sint32)suffix_count <= 0)
            continue;
        for (suffix = 0; suffix < suffix_count; ++suffix)
        {
            lookup_idx = prefix | suffix;
            short_table->lengths[lookup_idx] = (uint8)code_length;
            short_table->values[lookup_idx] = (uint16)decoded_symbol;
        }
    }
    return 0;
}

void resource_vlc_configure(const uint8 *values)
{
    FUNCTION_MARKER(0x8002026C, "SLUS_010.53");
    if (!resource_vlc_state.long_reservation)
        return;
    if (!resource_vlc_state.short_reservation || !resource_vlc_state.enabled)
        return;
    build_tables(resource_vlc_state.long_table, resource_vlc_state.short_table, values);
}

static uint16 read_half(const uint8 *input, uint32 remaining)
{
    uint16 value;
    XASSERT(remaining >= 2u);

    memcpy(&value, input, sizeof(value));
    return value;
}

static uint8 *output_span(uint8 *output, uint32 capacity, uint32 offset, uint32 bytes)
{
    XASSERT(offset <= capacity && bytes <= capacity - offset);

    return output + offset;
}

uint32 resource_vlc_decode(const uint8 *input, uint32 input_bytes, uint8 *output, uint32 output_bytes)
{
    uint16 halfword;
    uint32 output_word;
    uint8 *write_span;
    uint32 bit_count = 0;
    uint32 output_offset = 0;
    const RESOURCE_VLC_LONG_TABLE *long_table = resource_vlc_state.active_long;
    const RESOURCE_VLC_SHORT_TABLE *short_table = resource_vlc_state.active_short;
    uint32 prefix;
    uint32 bits;

    FUNCTION_MARKER(0x80020400, "SLUS_010.53");
    XASSERT(input && output && input_bytes >= 12u);

    write_span = output_span(output, output_bytes, output_offset, 2);
    halfword = read_half(input, input_bytes);
    memcpy(write_span, &halfword, sizeof(halfword));
    output_offset += 2;
    write_span = output_span(output, output_bytes, output_offset, 2);
    memcpy(&halfword, input + 2, sizeof(halfword));
    memcpy(write_span, &halfword, sizeof(halfword));
    output_offset += 2;
    memcpy(&halfword, input + 4, sizeof(halfword));
    prefix = (uint32)halfword << 10;
    memcpy(&halfword, input + 8, sizeof(halfword));
    bits = (uint32)halfword << 16;
    memcpy(&halfword, input + 10, sizeof(halfword));
    bits |= halfword;
    input += 12;
    input_bytes -= 12;
    for (;;)
    {
        uint32 code = bits >> 22;

        bit_count += 10;
        if (code == 511)
            break;
        bits <<= 10;
        if (bit_count & 16)
        {
            bit_count &= 15;
            bits |= (uint32)read_half(input, input_bytes) << bit_count;
            input += 2;
            input_bytes -= 2;
        }
        bit_count &= 15;
        write_span = output_span(output, output_bytes, output_offset, 2);
        halfword = code | prefix;
        memcpy(write_span, &halfword, sizeof(halfword));
        output_offset += 2;
        for (;;)
        {
            uint32 index = bits >> 19;
            uint32 code_length;
            uint16 decoded_symbol;

            if (index >= 32)
            {
                XASSERT(long_table);

                decoded_symbol = long_table->values[index];
                code_length = long_table->lengths[index];
            }
            else
            {
                bit_count += 8;
                bits <<= 8;
                if (bit_count & 16)
                {
                    bit_count &= 15;
                    bits |= (uint32)read_half(input, input_bytes) << bit_count;
                    input += 2;
                    input_bytes -= 2;
                }
                bit_count &= 15;
                index = bits >> 23;
                XASSERT(short_table && index >= 32u);

                decoded_symbol = short_table->values[index];
                code_length = short_table->lengths[index];
            }
            bits <<= code_length & 31;
            bit_count += code_length;
            if (bit_count & 16)
            {
                bit_count &= 15;
                bits |= (uint32)read_half(input, input_bytes) << bit_count;
                input += 2;
                input_bytes -= 2;
            }
            bit_count &= 15;
            if (decoded_symbol == 0x7c1f)
            {
                write_span = output_span(output, output_bytes, output_offset, 2);
                halfword = bits >> 16;
                memcpy(write_span, &halfword, sizeof(halfword));
                output_offset += 2;
                bits = bits << 16 | (uint32)read_half(input, input_bytes) << bit_count;
                input += 2;
                input_bytes -= 2;
                continue;
            }
            write_span = output_span(output, output_bytes, output_offset, 2);
            halfword = decoded_symbol;
            memcpy(write_span, &halfword, sizeof(halfword));
            output_offset += 2;
            if (decoded_symbol == 0xfe00)
                break;
        }
    }
    {
        uint32 used = output_offset;
        uint32 padded = used - 4;

        if (padded & 0x7f)
        {
            if (output_offset & 2)
            {
                write_span = output_span(output, output_bytes, output_offset, 2);
                halfword = 0xfe00;
                memcpy(write_span, &halfword, sizeof(halfword));
                output_offset += 2;
                padded = used - 2;
            }
            while (padded & 0x7f)
            {
                write_span = output_span(output, output_bytes, output_offset, 4);
                output_word = 0xfe00fe00;
                memcpy(write_span, &output_word, sizeof(output_word));
                output_offset += 4;
                padded += 4;
            }
        }
    }
    return 0;
}

/* VLC constants from SLUS_010.53:800528A0 and 80052C20 */
const uint8 ea_vlc_codes[896] = {
    2,  0, 0,  128, 3,  0, 0,  192, 3,  0, 0,   224, 4,  0, 0,   96,  4,  0, 0,  112, 5,  0, 0,  64,  5,  0, 0, 72,  5,  0, 0,  80,  5,  0, 0,   88,  6,  0, 0,   40,  6,  0, 0,   44,  6,  0, 0,   56,  6,  0, 0,  60,  6,  0, 0,  48,  6,  0, 0, 52,  7,  0, 0, 24,  7,  0, 0,   26,  7,  0, 0,   28,  7,  0, 0,  30,  7,  0, 0,  20,  7,  0, 0,   22,  7,  0, 0,   16,  7,  0, 0,  18,  6,  0, 0,  4,   8,  0, 0,   12,  8,  0, 0,   13,  8,  0, 0,  8,   8,  0, 0,   9,   8,  0, 0,  14,  8,  0, 0,   15,  8,  0, 0,   10, 8,  0, 0,   11, 9,  0, 0,   38, 9,  0, 128, 38, 9,  0, 0,   33, 9,  0, 128, 33, 9,  0, 0,   37, 9,  0, 128, 37, 9,  0, 0,  36, 9,  0, 128, 36, 9, 0, 0, 39,  9, 0, 128, 39,  9, 0, 0, 35,  9, 0, 128, 35,  9, 0, 0, 34,  9, 0, 128, 34,  9, 0, 0, 32,  9, 0, 128, 32,  11, 0, 128, 2,   11, 0, 160, 2,   11, 0, 0, 3,   11, 0, 32,  3,   11, 0, 192, 2,   11, 0, 224, 2,   11, 0, 192, 3,   11, 0, 224, 3,
    11, 0, 64, 2,   11, 0, 96, 2,   11, 0, 128, 3,   11, 0, 160, 3,   11, 0, 64, 3,   11, 0, 96, 3,   11, 0, 0, 2,   11, 0, 32, 2,   13, 0, 208, 1,   13, 0, 216, 1,   13, 0, 128, 1,   13, 0, 136, 1,   13, 0, 48, 1,   13, 0, 56, 1,   13, 0, 0, 1,   13, 0, 8, 1,   13, 0, 176, 1,   13, 0, 184, 1,   13, 0, 64, 1,   13, 0, 72, 1,   13, 0, 192, 1,   13, 0, 200, 1,   13, 0, 32, 1,   13, 0, 40, 1,   13, 0, 224, 1,   13, 0, 232, 1,   13, 0, 80, 1,   13, 0, 88,  1,   13, 0, 16, 1,   13, 0, 24,  1,   13, 0, 240, 1,  13, 0, 248, 1,  13, 0, 160, 1,  13, 0, 168, 1,  13, 0, 144, 1,  13, 0, 152, 1,  13, 0, 112, 1,  13, 0, 120, 1,  13, 0, 96, 1,  13, 0, 104, 1,  6, 0, 0, 208, 6, 0, 0,   212, 6, 0, 0, 200, 6, 0, 0,   204, 6, 0, 0, 192, 6, 0, 0,   196, 6, 0, 0, 184, 6, 0, 0,   188, 6,  0, 0,   176, 6,  0, 0,   180, 6,  0, 0, 168, 6,  0, 0,   172, 6,  0, 0,   160, 6,  0, 0,   164, 6,  0, 0,   152, 6,  0, 0,   156,
    6,  0, 0,  144, 6,  0, 0,  148, 6,  0, 0,   136, 6,  0, 0,   140, 6,  0, 0,  128, 6,  0, 0,  132, 6,  0, 0, 248, 6,  0, 0,  252, 6,  0, 0,   240, 6,  0, 0,   244, 6,  0, 0,   232, 6,  0, 0,   236, 6,  0, 0,  224, 6,  0, 0,  228, 6,  0, 0, 216, 6,  0, 0, 220, 7,  0, 0,   124, 7,  0, 0,   126, 7,  0, 0,  120, 7,  0, 0,  122, 7,  0, 0,   116, 7,  0, 0,   118, 7,  0, 0,  112, 7,  0, 0,  114, 7,  0, 0,   108, 7,  0, 0,   110, 7,  0, 0,  104, 7,  0, 0,   106, 7,  0, 0,  100, 7,  0, 0,   102, 7,  0, 0,   96, 7,  0, 0,   98, 7,  0, 0,   92, 7,  0, 0,   94, 7,  0, 0,   88, 7,  0, 0,   90, 7,  0, 0,   84, 7,  0, 0,   86, 7,  0, 0,  80, 7,  0, 0,   82, 7, 0, 0, 76,  7, 0, 0,   78,  7, 0, 0, 72,  7, 0, 0,   74,  7, 0, 0, 68,  7, 0, 0,   70,  7, 0, 0, 64,  7, 0, 0,   66,  8,  0, 0,   48,  8,  0, 0,   49,  8,  0, 0, 46,  8,  0, 0,   47,  8,  0, 0,   44,  8,  0, 0,   45,  8,  0, 0,   42,  8,  0, 0,   43,
    8,  0, 0,  40,  8,  0, 0,  41,  8,  0, 0,   38,  8,  0, 0,   39,  8,  0, 0,  36,  8,  0, 0,  37,  8,  0, 0, 34,  8,  0, 0,  35,  8,  0, 0,   32,  8,  0, 0,   33,  8,  0, 0,   62,  8,  0, 0,   63,  8,  0, 0,  60,  8,  0, 0,  61,  8,  0, 0, 58,  8,  0, 0, 59,  8,  0, 0,   56,  8,  0, 0,   57,  8,  0, 0,  54,  8,  0, 0,  55,  8,  0, 0,   52,  8,  0, 0,   53,  8,  0, 0,  50,  8,  0, 0,  51,  9,  0, 0,   19,  9,  0, 128, 19,  9,  0, 0,  18,  9,  0, 128, 18,  9,  0, 0,  17,  9,  0, 128, 17,  9,  0, 0,   16, 9,  0, 128, 16, 9,  0, 0,   20, 9,  0, 128, 20, 9,  0, 0,   26, 9,  0, 128, 26, 9,  0, 0,   25, 9,  0, 128, 25, 9,  0, 0,  24, 9,  0, 128, 24, 9, 0, 0, 23,  9, 0, 128, 23,  9, 0, 0, 22,  9, 0, 128, 22,  9, 0, 0, 21,  9, 0, 128, 21,  9, 0, 0, 31,  9, 0, 128, 31,  9,  0, 0,   30,  9,  0, 128, 30,  9,  0, 0, 29,  9,  0, 128, 29,  9,  0, 0,   28,  9,  0, 128, 28,  9,  0, 0,   27,  9,  0, 128, 27,
};
const uint8 ea_vlc_default_values[448] = {
    0, 254, 1,   0,  255, 3,  1,   4,  255, 7,  2,   0,  254, 3,  1,   8,  255, 11, 3,   0,  253, 3,  1,   12, 255, 15,  1,   16,  255, 19,  2,   4,   254, 7, 1,   20, 255, 23, 1,   24, 255, 27, 1,   28, 255, 31, 31,  124, 4,  0, 252, 3, 2,  8, 254, 11, 1,  32, 255, 35, 1,  36, 255, 39, 5,  0, 251, 3, 6,  0, 250, 3, 3,  4, 253, 7, 2,  12, 254, 15, 1,  40, 255, 43, 1,  44, 255, 47, 1,  48, 255, 51, 1,  52, 255, 55, 7,  0, 249, 3, 4,  4, 252, 7, 3,  8, 253, 11, 2,  16, 254, 19, 2,  20, 254, 23, 1,  56, 255, 59, 1,  60, 255, 63, 1,  64, 255, 67, 8,  0, 248, 3, 9, 0, 247, 3, 10, 0, 246, 3, 11, 0, 245, 3, 5,  4, 251, 7, 4,  8, 252, 11, 3,  12, 253, 15, 3,  16, 253, 19, 2,  24, 254, 27, 2,  28, 254, 31, 2,  32, 254, 35, 1,  68, 255, 71, 1, 72, 255, 75, 1, 76, 255, 79, 1, 80, 255, 83, 1, 84, 255, 87, 12, 0,  244, 3,  13, 0,  243, 3,  14, 0,  242, 3,  15, 0,   241, 3,   6, 4,   250, 7,   7, 4,   249, 7,   5, 8,   251, 11,  4, 12,  252, 15,
    3, 20,  253, 23, 2,   36, 254, 39, 2,   40, 254, 43, 1,   88, 255, 91, 1,   92, 255, 95, 1,   96, 255, 99, 1,   100, 255, 103, 1,   104, 255, 107, 16,  0, 240, 3,  17,  0,  239, 3,  18,  0,  238, 3,  19,  0,  237, 3,   20, 0, 236, 3, 21, 0, 235, 3,  22, 0,  234, 3,  23, 0,  233, 3,  24, 0, 232, 3, 25, 0, 231, 3, 26, 0, 230, 3, 27, 0,  229, 3,  28, 0,  228, 3,  29, 0,  227, 3,  30, 0,  226, 3,  31, 0,  225, 3,  32, 0, 224, 3, 33, 0, 223, 3, 34, 0, 222, 3,  35, 0,  221, 3,  36, 0,  220, 3,  37, 0,  219, 3,  38, 0,  218, 3,  39, 0,  217, 3,  40, 0, 216, 3, 8, 4, 248, 7, 9,  4, 247, 7, 10, 4, 246, 7, 11, 4, 245, 7, 12, 4, 244, 7,  13, 4,  243, 7,  14, 4,  242, 7,  15, 4,  241, 7,  16, 4,  240, 7,  17, 4,  239, 7,  18, 4,  238, 7,  3, 24, 253, 27, 2, 44, 254, 47, 2, 48, 254, 51, 2, 52, 254, 55, 2,  56, 254, 59, 2,  60, 254, 63, 2,  64, 254, 67, 1,  108, 255, 111, 1, 112, 255, 115, 1, 116, 255, 119, 1, 120, 255, 123, 1, 124, 255, 127,
};

/* Host adaptation of SLUS_010.53:800202B8 */
int ea_vlc_build(EA_VLC_TABLE *table, const uint8 *values, uint32 bytes)
{
    uint32 code_idx, suffix, code_length, prefix, suffix_count;
    if (!table || values && bytes < 448)
        return 0;
    if (!values)
        values = ea_vlc_default_values;
    memset(table, 0, sizeof(*table));
    for (code_idx = 0; code_idx < 224; ++code_idx)
    {
        const uint8 *code = ea_vlc_codes + 4 * code_idx;
        uint16 decoded_symbol, encoded_prefix;
        memcpy(&decoded_symbol, values + 2 * code_idx, sizeof(decoded_symbol));
        code_length = code[0];
        memcpy(&encoded_prefix, code + 2, sizeof(encoded_prefix));
        prefix = encoded_prefix >> (code_idx < 96 ? 3 : 7);
        if (!code_length || code_length > (code_idx < 96 ? 13 : 9u))
            return 0;
        suffix_count = 1 << ((code_idx < 96 ? 13 : 9) - code_length);
        for (suffix = 0; suffix < suffix_count; ++suffix)
        {
            uint32 lookup_idx = prefix | suffix;
            if (code_idx < 96)
            {
                if (lookup_idx >= 8192)
                    return 0;
                table->long_lengths[lookup_idx] = (uint8)code_length;
                table->long_values[lookup_idx] = decoded_symbol;
            }
            else
            {
                if (lookup_idx >= 512)
                    return 0;
                table->short_lengths[lookup_idx] = (uint8)code_length;
                table->short_values[lookup_idx] = decoded_symbol;
            }
        }
    }
    return 1;
}

typedef struct EA_VLC_BITS
{
    const uint8 *cursor, *end;
    uint32 bits, count;
} EA_VLC_BITS;

static int ea_shift(EA_VLC_BITS *stream, uint32 length)
{
    uint16 halfword;
    stream->bits <<= length;
    stream->count += length;
    if (stream->count & 16)
    {
        stream->count &= 15;
        if (stream->end - stream->cursor < 2)
            return 0;
        memcpy(&halfword, stream->cursor, sizeof(halfword));
        stream->bits |= (uint32)halfword << stream->count;
        stream->cursor += 2;
    }
    stream->count &= 15;
    return 1;
}

/* Host adaptation of SLUS_010.53:80020400 with bounded input and output */
int ea_vlc_decode(const EA_VLC_TABLE *table, const uint8 *input, uint32 bytes, uint32 *output, uint32 capacity)
{
    EA_VLC_BITS stream;
    uint32 prefix, written_halfwords = 2, output_word_count;
    uint8 *decoded = (uint8 *)output;
    uint16 halfword, adjacent;
    if (!table || !input || !output || bytes < 12 || !capacity)
        return 0;
    memcpy(&halfword, input, sizeof(halfword));
    output_word_count = halfword + 1;
    if (output_word_count > capacity || output_word_count < 2)
        return 0;
    memcpy(&halfword, input, sizeof(halfword));
    memcpy(&adjacent, input + 2, sizeof(adjacent));
    output[0] = halfword | (uint32)adjacent << 16;
    memcpy(&halfword, input + 4, sizeof(halfword));
    prefix = (uint32)halfword << 10;
    memcpy(&halfword, input + 8, sizeof(halfword));
    memcpy(&adjacent, input + 10, sizeof(adjacent));
    stream.bits = (uint32)halfword << 16 | adjacent;
    stream.count = 0;
    stream.cursor = input + 12;
    stream.end = input + bytes;
    for (;;)
    {
        uint32 code = stream.bits >> 22;
        if (code == 511)
            break;
        if (written_halfwords >= output_word_count * 2 || !ea_shift(&stream, 10))
            return 0;
        halfword = (uint16)(code | prefix);
        memcpy(decoded + 2 * written_halfwords, &halfword, sizeof(halfword));
        ++written_halfwords;
        for (;;)
        {
            uint32 index = stream.bits >> 19, code_length;
            uint16 decoded_symbol;
            if (index >= 32)
            {
                code_length = table->long_lengths[index];
                decoded_symbol = table->long_values[index];
            }
            else
            {
                if (!ea_shift(&stream, 8))
                    return 0;
                index = stream.bits >> 23;
                code_length = table->short_lengths[index];
                decoded_symbol = table->short_values[index];
            }
            if (!code_length || !ea_shift(&stream, code_length) || written_halfwords >= output_word_count * 2)
                return 0;
            if (decoded_symbol == 0x7C1F)
            {
                halfword = (uint16)(stream.bits >> 16);
                memcpy(decoded + 2 * written_halfwords, &halfword, sizeof(halfword));
                ++written_halfwords;
                if (stream.end - stream.cursor < 2)
                    return 0;
                memcpy(&halfword, stream.cursor, sizeof(halfword));
                stream.bits = stream.bits << 16 | (uint32)halfword << stream.count;
                stream.cursor += 2;
            }
            else
            {
                halfword = decoded_symbol;
                memcpy(decoded + 2 * written_halfwords, &halfword, sizeof(halfword));
                ++written_halfwords;
                if (decoded_symbol == 0xFE00)
                    break;
            }
        }
    }
    while (written_halfwords < output_word_count * 2)
    {
        halfword = 0xFE00;
        memcpy(decoded + 2 * written_halfwords, &halfword, sizeof(halfword));
        ++written_halfwords;
    }
    return output_word_count;
}
