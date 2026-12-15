#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "xport.h"
#include "psx.h"

struct HEAP_BLOCK
{
    uint32 address, size;
    HEAP_BLOCK *next;
};

HEAP_STATE heap_state;

void heap_state_reset(uint32 begin, uint32 size)
{
    uint32 index;
    for (index = 0; index < 2; ++index)
    {
        HEAP_BLOCK *block = heap_state.pools[index].free_head;
        while (block)
        {
            HEAP_BLOCK *next = block->next;
            free(block);
            block = next;
        }
        block = heap_state.pools[index].allocated_head;
        while (block)
        {
            HEAP_BLOCK *next = block->next;
            free(block);
            block = next;
        }
    }
    memset(&heap_state, 0, sizeof(heap_state));
    heap_state.arena_begin = begin;
    heap_state.arena_size = size;
}

static uint32 heap_pool_init(uint32 arena, uint32 size, uint32 index)
{
    HEAP_POOL *pool;
    HEAP_BLOCK *block;
    uint32 end = arena + (size & 0xFFFFFFF8);
    uint32 available;
    FUNCTION_MARKER(0x8001426C, "SLUS_010.53");
    XASSERT(index < 2);

    pool = &heap_state.pools[index];
    block = pool->free_head;
    while (block)
    {
        HEAP_BLOCK *next = block->next;
        free(block);
        block = next;
    }
    block = pool->allocated_head;
    while (block)
    {
        HEAP_BLOCK *next = block->next;
        free(block);
        block = next;
    }
    pool->begin = arena;
    pool->end = end;
    available = end - pool->begin;
    block = malloc(sizeof(*block));
    XASSERT(block);

    block->address = arena;
    block->size = available;
    block->next = NULL;
    pool->free_head = block;
    pool->allocated_head = NULL;
    return available;
}

static HEAP_BLOCK *heap_pool_alloc(uint32 size, uint32 index)
{
    HEAP_POOL *pool;
    HEAP_BLOCK *previous = NULL;
    HEAP_BLOCK *block;
    uint32 requested = (size + 11) & 0xFFFFFFF8;
    FUNCTION_MARKER(0x800142B4, "SLUS_010.53");
    XASSERT(index < 2);

    XASSERT(size <= 0xFFFFFFF4u);
    if (size > 0xFFFFFFF4)
        goto allocation_failed;
    pool = &heap_state.pools[index];
    block = pool->free_head;
    while (block)
    {
        if (block->size >= requested)
        {
            HEAP_BLOCK *next;
            if (block->size == requested)
                next = block->next;
            else
            {
                next = malloc(sizeof(*next));
                XASSERT(next);

                next->address = block->address + requested;
                next->size = block->size - requested;
                next->next = block->next;
            }
            if (previous)
                previous->next = next;
            else
                pool->free_head = next;
            block->size = requested;
            block->next = pool->allocated_head;
            pool->allocated_head = block;
            return block;
        }
        previous = block;
        block = block->next;
    }
allocation_failed:
    (void)DEBUG_PRINTF("Malloc Failed trying to allocate %ld(%x) bytes\n", (long)((sint32)(uint32)(requested)), requested);
    return 0;
}

static void heap_free(HEAP_BLOCK *reservation)
{
    HEAP_POOL *pool = &heap_state.pools[0];
    HEAP_BLOCK **allocation_link = &pool->allocated_head;
    HEAP_BLOCK *block;
    HEAP_BLOCK *next;
    HEAP_BLOCK *previous = NULL;
    HEAP_BLOCK *merged;
    uint32 size;
    FUNCTION_MARKER(0x80014370, "SLUS_010.53");
    if (!reservation)
        return;
    while (*allocation_link && *allocation_link != reservation)
    {
        allocation_link = &(*allocation_link)->next;
    }
    block = *allocation_link;
    XASSERT(block);

    *allocation_link = block->next;
    size = block->size;
    heap_state.freed_bytes += size;
    next = pool->free_head;
    while (next && next->address < block->address)
    {
        previous = next;
        next = next->next;
    }
    if (previous && previous->address + previous->size == block->address)
    {
        previous->size += size;
        merged = previous;
        free(block);
    }
    else
    {
        block->next = next;
        if (previous)
            previous->next = block;
        else
            pool->free_head = block;
        merged = block;
    }
    if (next && merged->address + merged->size == next->address)
    {
        merged->size += next->size;
        merged->next = next->next;
        free(next);
    }
}

uint32 heap_init(void)
{
    FUNCTION_MARKER(0x8001444C, "SLUS_010.53");
    return heap_pool_init(heap_state.arena_begin, heap_state.arena_size, 0);
}

HEAP_BLOCK *heap_alloc(uint32 size, uint32 pool)
{
    FUNCTION_MARKER(0x8001447C, "SLUS_010.53");
    if (size && pool < 2)
        return heap_pool_alloc(size, 0);
    return 0;
}

uint32 heap_release(HEAP_BLOCK *reservation)
{
    FUNCTION_MARKER(0x800144B8, "SLUS_010.53");
    if (!reservation)
        return 0xFFFFFFFF;
    heap_free(reservation);
    return 0;
}

static uint32 random_state;

uint32 random_next(void)
{
    FUNCTION_MARKER(0x8001FC58, "SLUS_010.53");
    uint32 next_state = random_state * 1664525 + 1013904223;
    random_state = next_state;
    return next_state;
}

void random_seed(uint32 seed)
{
    FUNCTION_MARKER(0x8001FC84, "SLUS_010.53");
    random_state = seed;
}

/* Forward element staging preserves partial-overlap behavior */
void *memory_copy_bytes(void *dst, const void *src, uint32 byte_count)
{
    uint8 *output = dst;
    const uint8 *input = src;
    FUNCTION_MARKER(0x8001E08C, "SLUS_010.53");
    while (byte_count)
    {
        uint8 copied_byte = *input++;
        --byte_count;
        *output++ = copied_byte;
    }
    return dst;
}

void *memory_copy_words(void *dst, const void *src, uint32 byte_count)
{
    const uint8 *input = src;
    uint8 *output = (uint8 *)dst;

    FUNCTION_MARKER(0x8001E0B4, "SLUS_010.53");
    XASSERT((byte_count & 3u) == 0);
    XASSERT(!(byte_count & 3));

    while (byte_count)
    {
        uint32 copied_word;
        memcpy(&copied_word, input, sizeof(copied_word));
        input += 4;
        byte_count -= 4;
        memcpy(output, &copied_word, sizeof(copied_word));
        output += 4;
    }
    return dst;
}

uint32 memory_copy_halfwords(sint32 halfword_count, const void *src, void *dst)
{
    const uint8 *input = src;
    uint8 *output = (uint8 *)dst;
    uint32 last_halfword = 0;
    uint16 copied_halfword;

    FUNCTION_MARKER(0x8003FA18, "SLUS_010.53");
    while (halfword_count > 0)
    {
        --halfword_count;
        memcpy(&copied_halfword, input, sizeof(copied_halfword));
        last_halfword = copied_halfword;
        input += 2;
        memcpy(output, &copied_halfword, sizeof(copied_halfword));
        output += 2;
    }
    /* The original leaves its return value unspecified for nonpositive counts */
    return last_halfword;
}

static uint32 to_matrix_q14(sint16 output[9], const QUAT *quaternion)
{
    QUAT32 scaled_quat;
    unsigned component;
    FUNCTION_MARKER(0x800714A0, "RASHCDG.BIN");
    for (component = 0; component < 4; ++component)
    {
        scaled_quat.v[component] = quaternion->v[component] * 4;
    }
    return quaternion_to_matrix(output, &scaled_quat);
}

uint32 quaternion_normalize(QUAT *quaternion)
{
    QUAT32 values;
    uint32 squares[4], magnitude, absolute_magnitude, denominator, reciprocal, normalized_component = 0;
    unsigned component;
    int negative;
    FUNCTION_MARKER(0x80071A28, "RASHCDG.BIN");
    for (component = 0; component < 4; ++component)
    {
        values.v[component] = quaternion->v[component] * 4;
    }
    for (component = 0; component < 4; ++component)
    {
        squares[component] = (uint32)fixed_mul(values.v[component], values.v[component]);
    }
    magnitude = SquareRoot12(squares[0] + squares[1] + squares[2] + squares[3]) << 2;
    negative = (sint32)magnitude < 0;
    absolute_magnitude = magnitude;
    if (negative)
    {
        absolute_magnitude = 0 - absolute_magnitude;
    }
    denominator = ((sint32)absolute_magnitude >> 1) + ((sint32)(absolute_magnitude - 2) >> 31);
    reciprocal = denominator ? 0x80000000 / denominator : 0xFFFFFFFF;
    if (negative)
        reciprocal = 0 - reciprocal;
    for (component = 0; component < 4; ++component)
    {
        normalized_component = (uint32)fixed_mul(values.v[component], reciprocal);
        normalized_component = (sint32)normalized_component >> 2;
        quaternion->v[component] = (sint16)normalized_component;
    }
    return normalized_component;
}

uint32 quaternion_to_matrix(sint16 matrix[9], const QUAT32 *quaternion)
{
    sint32 x;
    sint32 y;
    sint32 z;
    sint32 w;
    uint32 norm;
    sint32 scale;
    sint32 sx;
    sint32 sy;
    sint32 sz;
    uint32 wx;
    uint32 yz;
    uint32 xx;
    uint32 yy;
    uint32 zz;
    uint32 wz;
    uint32 xy;
    uint32 wy;
    uint32 xz;
    FUNCTION_MARKER(0x8001005C, "SLUS_010.53");
    x = quaternion->x;
    y = quaternion->y;
    z = quaternion->z;
    w = quaternion->w;
    norm = (uint32)(((sint64)x * x) >> 16);
    norm += (uint32)(((sint64)y * y) >> 16);
    norm += (uint32)(((sint64)z * z) >> 16);
    norm += (uint32)(((sint64)w * w) >> 16);
    scale = (norm ? 0x20000 / norm : 0xFFFFFFFF) << 16 | (norm ? ((norm ? 0x20000 % norm : 0x20000) << 16) / norm : 0xFFFFFFFF) & 0xFFFF;
    sx = (uint32)(((sint64)x * scale) >> 16);
    sy = (uint32)(((sint64)y * scale) >> 16);
    sz = (uint32)(((sint64)z * scale) >> 16);
    wx = (uint32)(((sint64)w * sx) >> 16);
    yz = (uint32)(((sint64)y * sz) >> 16);
    xx = (uint32)(((sint64)x * sx) >> 16);
    matrix[7] = (uint16)((sint32)(wx + yz) >> 4);
    matrix[5] = (uint16)((sint32)(yz - wx) >> 4);
    yy = (uint32)(((sint64)y * sy) >> 16);
    zz = (uint32)(((sint64)z * sz) >> 16);
    matrix[0] = (uint16)((sint32)(65536 - (yy + zz)) >> 4);
    matrix[4] = (uint16)((sint32)(65536 - (xx + zz)) >> 4);
    matrix[8] = (uint16)((sint32)(65536 - (xx + yy)) >> 4);
    wz = (uint32)(((sint64)w * sz) >> 16);
    xy = (uint32)(((sint64)x * sy) >> 16);
    wy = (uint32)(((sint64)w * sy) >> 16);
    xz = (uint32)(((sint64)x * sz) >> 16);
    matrix[1] = (uint16)((sint32)(xy - wz) >> 4);
    matrix[3] = (uint16)((sint32)(xy + wz) >> 4);
    matrix[2] = (uint16)((sint32)(xz + wy) >> 4);
    matrix[6] = (uint16)((sint32)(xz - wy) >> 4);
    return wy;
}

uint32 quaternion_to_transposed_matrix(const QUAT *quaternion, sint16 output[9])
{
    sint16 matrix[9];
    uint32 matrix_coefficient = 0;
    unsigned element;
    FUNCTION_MARKER(0x8007198C, "RASHCDG.BIN");
    to_matrix_q14(matrix, quaternion);
    for (element = 0; element < 9; ++element)
    {
        matrix_coefficient = (uint16)matrix[element % 3 * 3 + element / 3];
        output[element] = (uint16)matrix_coefficient;
    }
    return matrix_coefficient;
}

static sint32 root_reciprocal(uint32 root)
{
    uint32 scaled_root = root << 3;
    uint32 root_magnitude = ((sint32)scaled_root) < 0 ? 0 - scaled_root : scaled_root;
    uint32 reciprocal_magnitude = 0x80000000 / ((root_magnitude >> 1) + (((sint32)(root_magnitude - 2)) >> 31));
    return ((sint32)scaled_root) < 0 ? ((sint32)(0 - reciprocal_magnitude)) : ((sint32)reciprocal_magnitude);
}

static sint16 scale_component(sint32 component, sint32 scale)
{
    return (sint16)(((sint32)((uint32)((sint64)component * scale))) >> 14);
}

void quaternion_from_matrix(const sint16 matrix[9], QUAT *output)
{
    static const uint32 axes[3] = {1, 2, 0};
    sint32 diagonal[3];
    uint32 trace;
    uint32 root;
    sint32 reciprocal;
    uint32 i;
    FUNCTION_MARKER(0x800716C0, "RASHCDG.BIN");
    for (i = 0; i < 3; ++i)
    {
        diagonal[i] = matrix[8 * i / 2];
    }
    trace = diagonal[0] + diagonal[1] + diagonal[2];
    if (((sint32)(trace << 4)) > 0)
    {
        root = fixed_sqrt12((trace << 4) + 0x10000);
        output->w = ((uint16)(root >> 1));
        reciprocal = root_reciprocal(root);
        output->x = scale_component(matrix[5] - matrix[7], reciprocal);
        output->y = scale_component(matrix[6] - matrix[2], reciprocal);
        output->z = scale_component(matrix[1] - matrix[3], reciprocal);
        return;
    }
    {
        uint32 dominant_axis = diagonal[0] < diagonal[1] ? 1 : 0;
        uint32 next_axis;
        uint32 remaining_axis;
        if (diagonal[dominant_axis] < diagonal[2])
            dominant_axis = 2;
        next_axis = axes[dominant_axis];
        remaining_axis = axes[next_axis];
        root = fixed_sqrt12(((uint32)(diagonal[dominant_axis] - diagonal[next_axis] - diagonal[remaining_axis]) << 4) + 0x10000u);
        output->v[2 * dominant_axis / 2] = ((uint16)(root >> 1));
        reciprocal = root_reciprocal(root);
        output->w = scale_component(matrix[2 * (3 * next_axis + remaining_axis) / 2] - matrix[2 * (3 * remaining_axis + next_axis) / 2], reciprocal);
        output->v[2 * next_axis / 2] = scale_component(matrix[2 * (3 * dominant_axis + next_axis) / 2] + matrix[2 * (3 * next_axis + dominant_axis) / 2], reciprocal);
        output->v[2 * remaining_axis / 2] = scale_component(matrix[2 * (3 * dominant_axis + remaining_axis) / 2] + matrix[2 * (3 * remaining_axis + dominant_axis) / 2], reciprocal);
        return;
    }
}

static uint32 vector2_length(const uint32 vector[2]);

FIXED_NORMALIZATION fixed_normalization;

static uint32 fixed_leading_sign(uint32 bits)
{
    uint32 sign_bit = bits >> 31;
    uint32 leading_bits = 0;
    while (leading_bits < 32 && bits >> 31 == sign_bit)
    {
        ++leading_bits;
        bits <<= 1;
    }
    return leading_bits;
}

uint32 fixed_normalization_init(void)
{
    HEAP_BLOCK *table;
    uint32 phase;
    FUNCTION_MARKER(0x8002E080, "SLUS_010.53");
    table = heap_alloc(2048, 0);
    XASSERT(table != 0);
    XASSERT(table);

    fixed_normalization.reservation_ref = table;
    fixed_normalization.ready = 1;
    for (phase = 0; phase < 1024; ++phase)
    {
        uint32 normalization_factor = fixed_sqrt12(0x80000000 / ((phase >> 1) + ((phase - 2) >> 31))) << 2;
        sint32 leading = normalization_factor ? fixed_leading_sign(normalization_factor) : 0;
        sint32 shift = 21 - leading;
        if (shift > 0)
            normalization_factor >>= shift;
        fixed_normalization.entries[phase] = (uint16)(normalization_factor << 5 | shift);
    }
    return 0;
}

sint64 fixed_mul(sint32 a, sint32 b)
{
    FUNCTION_MARKER(0x8001FC90, "SLUS_010.53");
    const sint64 product = (sint64)a * b;
    /* MULT, MFHI/MFLO, SRL 16, SLL 16, OR; JR delay: SRA v1,hi,16.
     * Explicit floor avoids an implementation-defined signed right shift. */
    return product / 65536 - (product < 0 && product % 65536 != 0);
}

uint32 fixed_sqrt12(uint32 radicand)
{
    FUNCTION_MARKER(0x8004CF74, "SLUS_010.53");
    if (!(radicand & 0x80000000))
        return SquareRoot12(radicand);

    /* Negative radicands still update GTE leading-count state */
    xport_gte_write_data(30, radicand);
    xport_gte_read_data(31);
    return 0;
}

static const uint16 asin_angle_samples[] = {
    0, 1307, 2635, 4009, 5461, 6231, 7041, 7906, 8845, 9352, 9892, 10474, 11112, 11460, 11831, 12233, 12676, 12918, 13177, 13459, 13769, 13939, 14121, 14319, 14537, 14657, 14785, 14925, 15079, 15163, 15254, 15352, 15461, 15521, 15585, 15655, 15731, 15774, 15819, 15868, 15923, 15952, 15984, 16019, 16058, 16079, 16101, 16126, 16153, 16168, 16184, 16201, 16221, 16231, 16242, 16255, 16268, 16284, 16302, 16326, 16384,
};

static const uint32 atan_octant_samples[] = {
    0x00000000,
    0x028A085D,
    0x05120E1A,
    0x078CD337,
    0x09FC3396,
    0x0C57CC3E,
    0x0E9FA458,
    0x10CF5246,
    0x12E5B5B8,
    0x14E21525,
    0x16C41E42,
    0x188BD22D,
    0x1A399574,
    0x1BCE284B,
    0x1D4AAEF8,
    0x1EB172C8,
    0x20000000,
};

uint32 fixed_asin_angle(uint32 input)
{
    int negative = (sint32)input < 0;
    uint32 magnitude = negative ? 0 - input : input;
    uint32 angle = 1024;
    FUNCTION_MARKER(0x8001FF3C, "SLUS_010.53");
    if (magnitude < 65536)
    {
        uint32 base = 65528;
        unsigned index = 52;
        unsigned shift = 0;
        uint32 bucket, lower;

        if (magnitude < base)
        {
            base = 32768;
            shift = 15;
            index = 0;
            while (magnitude >= base)
            {
                --shift;
                base += 1u << shift;
                index += 4;
            }
            base -= 1u << shift;
            shift -= 2;
        }
        bucket = (magnitude - base) >> shift;
        base += bucket << shift;
        index += bucket;
        lower = asin_angle_samples[index];
        angle = (lower + (((magnitude - base) * ((uint32)asin_angle_samples[index + 1] - lower)) >> shift) + 8u) >> 4;
    }
    return negative ? 0 - angle : angle;
}

uint32 fixed_atan_unit_angle(uint32 slope)
{
    if (slope >= 65536)
        return 512;

    unsigned index = slope >> 12;
    uint32 lower = atan_octant_samples[index];
    return (lower + ((uint32)(((uint64)(slope & 4095) * (((atan_octant_samples[index + 1] - lower) << 4) + 8)) >> 16))) >> 20;
}

uint32 fixed_atan2_angle(uint32 x, uint32 y)
{
    unsigned octant = 0;
    uint32 angle;
    FUNCTION_MARKER(0x80020018, "SLUS_010.53");
    if (!x && !y)
        return 0;
    if ((sint32)y < 0)
    {
        y = 0 - y;
        octant |= 2;
    }
    if ((sint32)x < 0)
    {
        x = 0 - x;
        octant |= 4;
    }
    if (y < x)
    {
        uint32 swap = x;
        x = y;
        y = swap;
        octant |= 1;
    }
    angle = fixed_atan_unit_angle(fixed_unsigned_ratio(x, y));
    switch (octant)
    {
        case 0:
            return angle;
        case 1:
            return 1024 - angle;
        case 2:
            return 2048 - angle;
        case 3:
            return angle + 1024;
        case 4:
            return 0 - angle;
        case 5:
            return angle - 1024;
        case 6:
            return angle - 2048;
        default:
            return 0xFFFFFC00 - angle;
    }
}

uint32 angle_tangent(sint32 angle)
{
    sint32 index = angle & 4095;
    sint32 numerator = (sint16)(uint16)rsin(index) * 16;
    sint32 denominator = (sint16)(uint16)rcos(index) * 16;
    uint32 numerator_magnitude = numerator > 0 ? (uint32)numerator : 0 - (uint32)numerator;
    uint32 denominator_magnitude = denominator > 0 ? (uint32)denominator : 0 - (uint32)denominator;
    uint32 tangent;

    FUNCTION_MARKER(0x8001FEB4, "SLUS_010.53");
    tangent = fixed_unsigned_ratio(numerator_magnitude, denominator_magnitude);
    if (numerator > 0 != denominator > 0)
        tangent = 0 - tangent;
    return tangent;
}

uint32 vector3_add_scaled_short(const sint16 left[3], const sint16 right[3], sint32 scale, sint32 output[3])
{
    uint32 i;
    uint32 translated_component = 0;

    FUNCTION_MARKER(0x8002EA20, "SLUS_010.53");
    for (i = 0; i < 3; ++i)
    {
        sint64 product = (sint64)(right[i] * 16) * scale;

        translated_component = (uint32)(product / 65536 - (product < 0 && product % 65536 != 0)) + (sint16)left[i] * 16;
        output[i] = translated_component;
    }
    return translated_component;
}

uint32 vector2_normalize(uint32 vector[2])
{
    uint32 magnitude;
    uint32 absolute;
    uint32 denominator;
    uint32 reciprocal;
    uint32 x;
    sint32 y;
    FUNCTION_MARKER(0x8002DF14, "SLUS_010.53");
    magnitude = vector2_length(vector);
    if (!magnitude)
        return 0;
    absolute = (sint32)magnitude < 0 ? 0 - magnitude : magnitude;
    denominator = ((sint32)absolute >> 1) + ((sint32)(absolute - 2) >> 31);
    reciprocal = denominator ? 0x80000000 / denominator : 0xFFFFFFFF;
    if ((sint32)magnitude < 0)
        reciprocal = 0 - reciprocal;
    x = (uint32)fixed_mul(reciprocal, vector[0]);
    y = vector[1];
    vector[0] = x;
    vector[1] = (uint32)fixed_mul(reciprocal, y);
    return 1;
}

static uint32 vector2_length(const uint32 vector[2])
{
    FUNCTION_MARKER(0x8002E010, "SLUS_010.53");
    sint64 x = (sint32)vector[0];
    sint64 y = (sint32)vector[1];
    return fixed_sqrt12((uint32)((x * x) >> 16) + (uint32)((y * y) >> 16)) << 2;
}

uint32 vector2_dot(const uint32 left[2], const uint32 right[2])
{
    FUNCTION_MARKER(0x8002DFC0, "SLUS_010.53");
    uint32 x_term = (uint32)fixed_mul(left[0], right[0]);
    return x_term + ((uint32)fixed_mul(left[1], right[1]));
}

uint32 vector3_length_sq(const sint32 vector[3])
{
    uint32 sum = 0;
    uint32 axis;
    FUNCTION_MARKER(0x8002F0F4, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        sint64 component = vector[axis];
        sum += (uint32)((uint64)(component * component) >> 16);
    }
    return sum;
}

uint32 vector3_length(const sint32 vector[3])
{
    FUNCTION_MARKER(0x8002E548, "SLUS_010.53");
    return fixed_sqrt12(vector3_length_sq(vector)) << 2;
}

uint32 vector3_add_scaled(const sint32 origin[3], const sint16 direction[3], sint32 scale, sint32 output[3])
{
    uint32 axis;
    uint32 translated_component = 0;

    FUNCTION_MARKER(0x8002EAD8, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        translated_component = ((uint32)((uint64)((sint64)(direction[axis] * 16) * scale) >> 16)) + origin[axis];
        output[axis] = translated_component;
    }
    return translated_component;
}

sint64 vector3_scale_short(sint32 scale, const sint16 direction[3], sint32 output[3])
{
    uint32 axis;
    sint64 scaled_component = 0;
    FUNCTION_MARKER(0x8002EE50, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        scaled_component = ((sint64)scale * (direction[axis] * 16)) >> 16;
        output[axis] = ((uint32)scaled_component);
    }
    return scaled_component;
}

sint64 vector3_combine(const sint16 left[3], const sint16 right[3], sint32 output[3], sint32 scale_left, sint32 scale_right)
{
    uint32 axis;
    sint64 scaled_right_component = 0;
    FUNCTION_MARKER(0x8002ECB8, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        uint32 scaled_left_component = (uint32)fixed_mul(scale_left, (uint32)left[axis] << 4);
        scaled_right_component = fixed_mul(scale_right, (uint32)right[axis] << 4);
        output[axis] = scaled_left_component + (uint32)scaled_right_component;
    }
    return scaled_right_component;
}

uint32 vector3_scale_to_short(sint32 scale, const sint32 vector[3], sint16 output[3])
{
    uint32 scaled_component = 0;
    uint32 axis;
    FUNCTION_MARKER(0x8002EED8, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        scaled_component = ((sint32)((uint32)fixed_mul(scale, vector[axis]))) >> 4;
        output[axis] = (uint16)scaled_component;
    }
    return scaled_component;
}

uint32 vector3_rotate_short(const sint16 vector[3], const sint16 matrix[9], sint16 output[3])
{
    uint32 column, rotated_component;
    FUNCTION_MARKER(0x8002EFF4, "SLUS_010.53");
    for (column = 0; column < 3; ++column)
    {
        rotated_component = ((vector[0] * matrix[column]) >> 12) + ((vector[1] * matrix[column + 3]) >> 12) + ((vector[2] * matrix[column + 6]) >> 12);
        output[column] = (uint16)rotated_component;
    }
    return rotated_component;
}

sint64 vector3_scale(sint32 scale, const sint32 input[3], sint32 output[3])
{
    uint32 axis;
    sint64 scaled_component = 0;
    FUNCTION_MARKER(0x8002E810, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        scaled_component = fixed_mul(scale, input[axis]);
        output[axis] = (uint32)scaled_component;
    }
    return scaled_component;
}

/* Sequential loads preserve shifted aliases. Upper return word is residual v1,
 * not a carry from the origin addition (8002E570..8002E600). */
uint64 vector3_add_scaled_wide(const sint32 origin[3], const sint32 velocity[3], sint32 scale, sint32 output[3])
{
    uint64 scaled_velocity_component = 0;
    uint32 translated_component = 0;
    uint32 axis;
    FUNCTION_MARKER(0x8002E570, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        sint64 product = (sint64)velocity[axis] * scale;
        uint32 origin_component = origin[axis];
        scaled_velocity_component = (uint64)product >> 16 | (product < 0 ? UINT64_C(0xFFFF000000000000) : 0);
        translated_component = (uint32)scaled_velocity_component + origin_component;
        output[axis] = translated_component;
    }
    return (scaled_velocity_component & UINT64_C(0xFFFFFFFF00000000)) | translated_component;
}

uint32 vector3_normalize_wide(sint32 output[3])
{
    uint32 vector[3], magnitude[3], maximum, sign, bit, shift, sum = 0;
    uint32 entry;
    uint32 expanded;
    sint32 scale;
    uint32 axis;
    sint64 product;
    FUNCTION_MARKER(0x8002E14C, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        vector[axis] = output[axis];
    }
    sign = (sint32)vector[0] >> 31;
    magnitude[0] = sign + vector[0] ^ sign;
    sign = (sint32)vector[1] >> 31;
    magnitude[1] = sign + vector[1] ^ sign;
    sign = (sint32)vector[2] >> 31;
    magnitude[2] = sign + vector[2] ^ sign;
    maximum = (sint32)magnitude[1] < (sint32)magnitude[0] ? magnitude[0] : magnitude[1];
    if ((sint32)magnitude[2] >= (sint32)maximum)
        maximum = magnitude[2];
    bit = 0;
    if (maximum)
    {
        xport_gte_write_data(30, maximum);
        bit = 31 - xport_gte_read_data(31);
    }
    if ((sint32)bit < 21)
    {
        shift = 20 - bit & 31;
        for (axis = 0; axis < 3; ++axis)
        {
            vector[axis] <<= shift;
        }
    }
    else
    {
        shift = bit - 20 & 31;
        vector[0] = (sint32)vector[0] >> shift;
        vector[1] = (sint32)vector[1] >> shift;
        vector[2] = (sint32)vector[2] >> shift;
    }
    sum += (uint32)((uint64)((sint64)(sint32)vector[0] * (sint32)vector[0]) >> 16);
    sum += (uint32)((uint64)((sint64)(sint32)vector[1] * (sint32)vector[1]) >> 16);
    sum += (uint32)((uint64)((sint64)(sint32)vector[2] * (sint32)vector[2]) >> 16);
    if ((sint32)sum <= 0)
        return sum;
    xport_gte_write_data(30, sum);
    shift = xport_gte_read_data(31);

    shift = 22 - (shift & ~1);
    if ((sint32)shift <= 0)
        shift = 0;
    uint32 normalization_index = sum >> (shift & 31);
    XASSERT(fixed_normalization.ready && normalization_index < FIXED_NORMALIZATION_COUNT);
    XASSERT(!(!fixed_normalization.ready || normalization_index >= FIXED_NORMALIZATION_COUNT));

    entry = fixed_normalization.entries[normalization_index];
    expanded = (entry >> 5) << (entry & 31);
    scale = (uint32)((sint32)expanded >> (shift >> 1 & 31));
    for (axis = 0; axis < 3; ++axis)
    {
        product = (sint64)(sint32)vector[axis] * scale;
        output[axis] = (uint32)((uint64)product >> 16);
    }
    return expanded;
}

/* 800B6AAC falls through800B6B04: each product is shifted before summation. */
uint32 vector3_dot_offset(const sint32 point[3], const sint16 normal[3], const sint32 origin[3])
{
    uint32 axis;
    uint32 offset_projection = 0;
    FUNCTION_MARKER(0x800B6AAC, "RASHCDG.BIN");
    for (axis = 0; axis < 3; ++axis)
    {
        offset_projection += (uint32)((uint64)(((sint32)((uint32)normal[axis] << 4)) * (sint64)((sint32)(point[axis] - (uint32)origin[axis]))) >> 16);
    }
    return offset_projection;
}

uint32 plane_intersection_scale(const sint32 ray_origin[3], const sint16 ray_direction[3], const sint16 plane_normal[3], const sint32 plane_origin[3])
{
    uint32 direction_projection;
    sint32 normal_q16[3];
    uint32 origin_projection, plane_projection, projection_delta, denominator;
    FUNCTION_MARKER(0x800B6BD0, "RASHCDG.BIN");
    direction_projection = vector3_dot(plane_normal, ray_direction);
    if ((sint32)direction_projection > -64 && (sint32)direction_projection < 64)
        return 0x7FFF0000;
    normal_q16[0] = plane_normal[0] * 16;
    origin_projection = (uint32)fixed_mul(ray_origin[0], normal_q16[0]);
    normal_q16[1] = plane_normal[1] * 16;
    origin_projection += (uint32)fixed_mul(ray_origin[1], normal_q16[1]);
    normal_q16[2] = plane_normal[2] * 16;
    origin_projection += (uint32)fixed_mul(ray_origin[2], normal_q16[2]);
    plane_projection = (uint32)fixed_mul(plane_origin[0], normal_q16[0]);
    plane_projection += (uint32)fixed_mul(plane_origin[1], normal_q16[1]);
    plane_projection += (uint32)fixed_mul(plane_origin[2], normal_q16[2]);
    projection_delta = origin_projection - plane_projection;
    denominator = 0 - direction_projection;
    if ((sint32)projection_delta > 0)
    {
        if ((sint32)denominator > 0)
            return fixed_unsigned_ratio(projection_delta, denominator);
        return 0 - fixed_unsigned_ratio(projection_delta, direction_projection);
    }
    projection_delta = 0 - projection_delta;
    if ((sint32)denominator > 0)
        return 0 - fixed_unsigned_ratio(projection_delta, denominator);
    return fixed_unsigned_ratio(projection_delta, direction_projection);
}

uint32 vector3_dot_offset_xz(const sint32 point[3], const sint16 normal[3], const sint32 origin[3])
{
    FUNCTION_MARKER(0x800B6B58, "RASHCDG.BIN");
    return (uint32)((uint64)((sint64)(sint32)((uint32)normal[0] << 4) * (sint32)(point[0] - (uint32)origin[0])) >> 16) + (uint32)((uint64)((sint64)(sint32)((uint32)normal[2] << 4) * (sint32)(point[2] - (uint32)origin[2])) >> 16);
}

uint32 vector3_dot_wide(const sint32 left[3], const sint32 right[3])
{
    uint32 dot_product = 0;
    uint32 axis;

    FUNCTION_MARKER(0x8002E604, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        dot_product += (uint32)(((sint64)left[axis] * right[axis]) >> 16);
    }
    return dot_product;
}

uint32 vector3_combine_wide(const sint32 left[3], const sint32 right[3], sint32 output[3], sint32 left_weight, sint32 right_weight)
{
    uint32 axis;
    uint32 combined_component = 0;

    FUNCTION_MARKER(0x8002E6F8, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        combined_component = (uint32)((uint64)((sint64)left_weight * left[axis]) >> 16) + (uint32)((uint64)((sint64)right_weight * right[axis]) >> 16);
        output[axis] = combined_component;
    }
    return combined_component;
}

/* Local first result, then in-place second, then ordered halfword copies */
uint32 vector3_rotate_pair_short(sint16 left[3], sint16 right[3], uint32 angle)
{
    sint32 angle_idx = angle & 4095;
    uint32 cosine, sine;
    sint16 saved[3];

    FUNCTION_MARKER(0x8002ED94, "SLUS_010.53");
    cosine = (uint32)((sint16)rcos(angle_idx)) << 4;
    sine = (uint32)((sint16)rsin(angle_idx)) << 4;
    vector3_combine_short(left, right, saved, cosine, 0 - sine);
    vector3_combine_short(left, right, right, sine, cosine);
    left[0] = saved[0];
    left[1] = saved[1];
    left[2] = saved[2];
    return (uint16)saved[2];
}

uint32 fixed_asr(uint32 value, uint32 shift)
{
    if (!shift)
        return value;
    return value >> shift | (0 - (value >> 31)) << (32 - shift);
}

void vector3_rotate_matrix_saturated(const sint16 matrix[3][3], const sint16 input[3], sint32 output[3])
{
    uint32 row;

    for (row = 0; row != 3; ++row)
    {
        sint64 rotated_component = 0;
        uint32 column;

        for (column = 0; column != 3; ++column)
        {
            rotated_component += matrix[row][column] * input[column];
        }
        rotated_component >>= 12;
        if (rotated_component < -32768)
            rotated_component = -32768;
        else if (rotated_component > 32767)
            rotated_component = 32767;
        output[row] = (sint32)rotated_component;
    }
}

void vector3_rotate_basis_saturated(const sint16 matrix_values[9], const sint16 input[3], sint32 output[3])
{
    sint16 matrix[3][3];
    uint32 row;
    uint32 column;

    for (row = 0; row != 3; ++row)
    {
        for (column = 0; column != 3; ++column)
        {
            matrix[row][column] = matrix_values[3 * row + column];
        }
    }
    vector3_rotate_matrix_saturated(matrix, input, output);
}

uint32 fixed_unsigned_ratio(uint32 numerator, uint32 denominator)
{
    FUNCTION_MARKER_ARGS(0x80010028u, "SLUS_010.53", 1u, 2u, XPORT_CALL_SCALAR(numerator), XPORT_CALL_SCALAR(denominator));
    uint32 divisor = denominator >> 1, reciprocal = divisor ? 0x80000000 / divisor : 0xFFFFFFFF;
    return (uint32)(((uint64)numerator * reciprocal) >> 16);
}

uint64 vector3_combine_short(const sint16 input_a[3], const sint16 input_b[3], sint16 output[3], uint32 scale_a, uint32 scale_b)
{
    uint32 scaled_a[3], scaled_b[3];
    uint64 scaled_b_wide = 0;
    uint32 combined_component = 0;
    uint32 axis;
    FUNCTION_MARKER(0x8002EB78u, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        sint64 product = (sint64)((sint32)scale_a) * (input_a[axis] * 16);
        sint32 right_q16 = input_b[axis] * 16;
        scaled_a[axis] = (uint32)((uint64)product >> 16);
        product = (sint64)((sint32)scale_b) * right_q16;
        scaled_b_wide = (uint64)product >> 16 | (product < 0 ? UINT64_C(0xFFFF000000000000) : 0);
        scaled_b[axis] = (uint32)scaled_b_wide;
    }
    for (axis = 0; axis < 3; ++axis)
    {
        combined_component = ((sint32)(scaled_a[axis] + scaled_b[axis])) >> 4;
        output[axis] = (uint16)combined_component;
    }
    return (scaled_b_wide & UINT64_C(0xFFFFFFFF00000000)) | combined_component;
}

uint32 vector3_dot(const sint16 left[3], const sint16 right[3])
{
    sint32 left_y, left_z, right_z;
    FUNCTION_MARKER(0x8002E698, "SLUS_010.53");
    left_y = left[1];
    left_z = left[2];
    xport_gte_write_data(9, left[0]);
    xport_gte_write_data(10, left_y);
    xport_gte_write_data(11, left_z);
    right_z = right[2];
    xport_gte_write_control(16, (uint16)right[0] | (uint32)right[1] << 16);
    xport_gte_write_control(17, right_z);
    xport_gte_execute(0x45E012);
    return ((sint32)xport_gte_read_data(25)) >> 8;
}

uint32 vector3_normalize(sint16 output[3])
{
    sint32 vector[3];
    uint32 sum;
    uint32 shift;
    uint32 entry;
    sint32 scale;
    uint32 axis;
    uint64 squared = 0;
    FUNCTION_MARKER(0x8002E468, "SLUS_010.53");
    for (axis = 0; axis < 3; ++axis)
    {
        vector[axis] = output[axis];
        xport_gte_write_data(9 + axis, vector[axis]);
    }
    xport_gte_execute(0xA00428);
    for (axis = 0; axis < 3; ++axis)
    {
        squared += xport_gte_read_data(25 + axis);
    }
    /* Preserve the original signed ADD overflow boundary */
    XASSERT(!(squared > 0x7FFFFFFF));

    sum = (uint32)squared;
    xport_gte_write_data(30, sum);
    shift = 22 - (xport_gte_read_data(31) & ~1);
    if ((sint32)shift <= 0)
        shift = 0;
    uint32 normalization_index = sum >> shift;
    XASSERT(fixed_normalization.ready && normalization_index < FIXED_NORMALIZATION_COUNT);
    XASSERT(!(!fixed_normalization.ready || normalization_index >= FIXED_NORMALIZATION_COUNT));

    entry = fixed_normalization.entries[normalization_index];
    scale = (sint32)((entry >> 5) << (entry & 31)) >> (shift >> 1);
    for (axis = 0; axis < 3; ++axis)
    {
        sint32 product = vector[axis] * (uint32)scale;
        output[axis] = (uint16)(product >> 12);
    }
    return sum;
}

sint16 *matrix_multiply_gte(const sint16 left[9], const sint16 right[9], sint16 output[9])
{
    uint32 packed_rotation_pair, column, source_y, source_z, rotated_x, rotated_y, rotated_z;
    sint32 rotation_zz;
    FUNCTION_MARKER(0x8003FA40, "SLUS_010.53");
    packed_rotation_pair = (uint16)left[2] | (uint32)left[3] << 16;
    xport_gte_write_control(0, (uint16)left[0] | (uint32)left[1] << 16);
    xport_gte_write_control(1, packed_rotation_pair);
    packed_rotation_pair = (uint16)left[6] | (uint32)left[7] << 16;
    /* Control4 consumes only the signed final halfword */
    rotation_zz = left[8];
    xport_gte_write_control(2, (uint16)left[4] | (uint32)left[5] << 16);
    xport_gte_write_control(3, packed_rotation_pair);
    xport_gte_write_control(4, rotation_zz);
    for (column = 0; column < 3; ++column)
    {
        source_y = (uint16)right[column + 3];
        source_z = (uint16)right[column + 6];
        xport_gte_write_data(9, (uint16)right[column]);
        xport_gte_write_data(10, source_y);
        xport_gte_write_data(11, source_z);
        xport_gte_execute(0x49E012);
        rotated_x = xport_gte_read_data(9);
        rotated_y = xport_gte_read_data(10);
        rotated_z = xport_gte_read_data(11);
        output[column] = (uint16)rotated_x;
        output[column + 3] = (uint16)rotated_y;
        output[column + 6] = (uint16)rotated_z;
    }
    return output + 1;
}

uint32 matrix_from_axis_angle(const sint16 axis[3], uint32 angle, sint16 output[9])
{
    FUNCTION_MARKER(0x8003FB34, "SLUS_010.53");
    uint32 axis_components[3], axis_sq_q16[3], axis_s_q16[3], offdiag_q16[3], diag_q16[3], rotation_q16[9];
    uint32 c_q16;
    sint32 s_q16;
    uint32 axis_product;
    uint32 i;
    c_q16 = (uint32)(sint16)rcos(angle & 4095) << 4;
    s_q16 = (uint32)(sint16)rsin(angle & 4095) << 4;
    for (i = 0; i < 3; ++i)
    {
        axis_components[i] = axis[i];
    }
    for (i = 0; i < 3; ++i)
    {
        axis_sq_q16[i] = (uint32)fixed_mul(axis_components[i] << 4, axis_components[i] << 4);
        axis_s_q16[i] = (uint32)fixed_mul(axis_components[i] << 4, s_q16);
        axis_product = axis_components[((i + 1) % 3)] * axis_components[((i + 2) % 3)];
        offdiag_q16[i] = (uint32)fixed_mul((uint32)((sint32)(axis_product << 4) >> 16) << 4, 65536 - c_q16);
        diag_q16[i] = axis_sq_q16[i] + (uint32)fixed_mul(c_q16, 65536 - axis_sq_q16[i]);
    }
    rotation_q16[0] = diag_q16[0];
    rotation_q16[1] = offdiag_q16[2] + axis_s_q16[2];
    rotation_q16[2] = offdiag_q16[1] - axis_s_q16[1];
    rotation_q16[3] = offdiag_q16[2] - axis_s_q16[2];
    rotation_q16[4] = diag_q16[1];
    rotation_q16[5] = offdiag_q16[0] + axis_s_q16[0];
    rotation_q16[6] = offdiag_q16[1] + axis_s_q16[1];
    rotation_q16[7] = offdiag_q16[0] - axis_s_q16[0];
    rotation_q16[8] = diag_q16[2];
    for (i = 0; i < 9; ++i)
    {
        output[i] = (uint16)((sint32)rotation_q16[i] >> 4);
    }
    return (sint32)rotation_q16[8] >> 4;
}

uint32 curve_hermite_weights(sint32 phase, HERMITE_WEIGHTS *weights)
{
    FUNCTION_MARKER(0x8002FA28, "SLUS_010.53");
    sint32 phase_squared = (sint32)fixed_mul(phase, phase);
    sint32 end_tangent = (sint32)(fixed_mul(phase_squared, phase) - phase_squared);
    weights->end_tangent = end_tangent;
    sint32 start_tangent_base = (sint32)((sint64)end_tangent - phase_squared);
    weights->start_tangent = start_tangent_base;
    sint32 end_position = (sint32)(-(sint64)start_tangent_base - weights->end_tangent);
    weights->end_position = end_position;
    weights->start_position = (sint32)(65536 - (sint64)end_position);
    sint32 start_tangent = (sint32)((sint64)weights->start_tangent + phase);
    weights->start_tangent = start_tangent;
    return start_tangent;
}

uint32 curve_hermite_derivatives(sint32 phase, HERMITE_WEIGHTS *weights)
{
    FUNCTION_MARKER(0x8002F994, "SLUS_010.53");
    sint32 twice_phase = (uint32)phase << 1;
    sint32 end_tangent = (sint32)(3 * fixed_mul(phase, phase) - twice_phase);
    weights->end_tangent = end_tangent;
    weights->start_tangent = (sint32)((sint64)end_tangent - twice_phase + 65536);
    sint32 start_position = (sint32)(2 * (sint64)weights->end_tangent - twice_phase);
    weights->start_position = start_position;
    sint32 end_position = (sint32) - (sint64)start_position;
    weights->end_position = end_position;
    return end_position;
}

uint32 angle_smooth(uint32 *value_io, sint32 target, sint32 delta, sint32 smoothing)
{
    sint32 current = (*value_io);
    sint32 difference = target - current;
    sint32 adjustment = difference < -2048 ? -4096 : 0;
    sint32 rate;
    sint32 candidate;
    uint32 correction = 0;

    FUNCTION_MARKER(0x80086C00, "RASHCDG.BIN");
    if (difference >= 2049)
        adjustment += 4096;
    current += adjustment;
    *value_io = current;
    difference = target - current;
    if (smoothing)
        rate = (sint32)fixed_mul((sint32)fixed_mul(smoothing, (uint32)difference << 16), delta) >> 16;
    else
        rate = 0;
    if ((rate < 0 ? -rate : rate) < 3)
        candidate = current + (difference > 0 ? 2 : difference < 0 ? -2 : 0);
    else
        candidate = current + rate;
    if (candidate < target && current >= target || target >= current && target < candidate)
        correction = target - candidate;
    *value_io = candidate + correction;
    return correction;
}

sint16 fixed_cross_component(sint64 cross_product)
{
    sint64 component = cross_product >= 0 ? cross_product / 4096 : -((-cross_product + 4095) / 4096);

    if (component > 32767)
        component = 32767;
    if (component < -32768)
        component = -32768;
    return (sint16)component;
}

void vector3_cross_short_saturated(const sint16 left[3], const sint16 right[3], sint16 output[3])
{
    sint16 left_snapshot[3];
    sint16 right_snapshot[3];
    sint16 cross[3];
    uint32 i;

    for (i = 0; i < 3; ++i)
    {
        left_snapshot[i] = left[i];
        right_snapshot[i] = right[i];
    }
    cross[0] = fixed_cross_component(left_snapshot[1] * right_snapshot[2] - left_snapshot[2] * right_snapshot[1]);
    cross[1] = fixed_cross_component(left_snapshot[2] * right_snapshot[0] - left_snapshot[0] * right_snapshot[2]);
    cross[2] = fixed_cross_component(left_snapshot[0] * right_snapshot[1] - left_snapshot[1] * right_snapshot[0]);
    for (i = 0; i < 3; ++i)
    {
        output[i] = cross[i];
    }
}

sint32 fixed_mul_low_asr(sint32 multiplicand, sint32 multiplier, uint32 shift)
{
    sint32 product = (uint32)((sint64)multiplicand * multiplier);

    if (!shift)
        return product;
    return product >> shift;
}

sint32 fixed_signed_ratio(sint32 numerator, sint32 denominator)
{
    uint32 quotient = fixed_unsigned_ratio((numerator < 0 ? (0 - ((uint32)numerator)) : (uint32)numerator), (denominator < 0 ? (0 - ((uint32)denominator)) : (uint32)denominator));
    return numerator < 0 != denominator < 0 ? ((sint32)(0 - quotient)) : ((sint32)quotient);
}

sint32 basis_vector_angle(const sint16 vector[3], const sint16 basis_u[3], const sint16 basis_v[3])
{
    sint32 u_projection = vector3_dot(basis_u, vector);
    sint32 v_projection = vector3_dot(basis_v, vector);
    sint32 angle;
    FUNCTION_MARKER(0x80093BE0, "RASHCDG.BIN");
    if (((uint32)((sint32)(u_projection < 0 ? (0 - ((uint32)u_projection)) : (uint32)u_projection))) < ((uint32)((sint32)(v_projection < 0 ? (0 - ((uint32)v_projection)) : (uint32)v_projection))))
    {
        angle = 1024 - (sint32)fixed_asin_angle(u_projection);
        return v_projection < 0 ? -angle : angle;
    }
    angle = 1024 - (sint32)fixed_asin_angle(v_projection);
    if (u_projection > 0)
        return 1024 - angle;
    return angle < 1024 ? angle + 1024 : angle - 3072;
}

uint32 vector3_adjust_vertical_direction(sint16 *vector, sint32 speed, sint32 min_vertical_component, sint32 vertical_speed_limit)
{
    FUNCTION_MARKER(0x8007E868, "RASHCDG.BIN");
    uint32 target_y = min_vertical_component;
    sint32 x;
    sint32 y;
    sint32 z;
    uint32 horizontal_len_sq;
    sint32 horizontal_target_len_sq;
    uint32 horizontal_len_sq_magnitude;
    uint32 vertical_ratio;
    uint32 horizontal_scale_sq;
    sint32 horizontal_scale;
    if (vertical_speed_limit < speed)
    {
        if (vertical_speed_limit > 0)
        {
            if (speed > 0)
                vertical_ratio = 0 - fixed_unsigned_ratio(vertical_speed_limit, speed);
            else
                vertical_ratio = fixed_unsigned_ratio(vertical_speed_limit, 0u - speed);
        }
        else
        {
            if (speed > 0)
                vertical_ratio = fixed_unsigned_ratio(0u - vertical_speed_limit, speed);
            else
                vertical_ratio = 0 - fixed_unsigned_ratio(0u - vertical_speed_limit, 0u - speed);
        }
        target_y = vertical_ratio >> 4;
        if ((sint16)target_y < (sint16)min_vertical_component)
            target_y = min_vertical_component;
    }
    if (vector[1] == (sint16)target_y)
        return 0;
    x = (uint32)(sint32)((sint16)(*vector)) << 4;
    z = vector[2] * 16;
    y = ((sint16)target_y) * 16;
    vector[1] = ((uint16)target_y);
    horizontal_len_sq = (uint32)fixed_mul(x, x);
    horizontal_len_sq += (uint32)fixed_mul(z, z);
    if ((sint32)horizontal_len_sq < 6)
    {
        x = 0;
        z = 655;
        horizontal_len_sq = 6;
    }
    horizontal_target_len_sq = 65536 - (uint32)fixed_mul(y, y);
    if (horizontal_target_len_sq > 0)
    {
        horizontal_len_sq_magnitude = 65536 - (uint32)fixed_mul(y, y);
        if ((sint32)horizontal_len_sq > 0)
            horizontal_scale_sq = fixed_unsigned_ratio(horizontal_len_sq_magnitude, horizontal_len_sq);
        else
            horizontal_scale_sq = 0 - fixed_unsigned_ratio(horizontal_len_sq_magnitude, 0 - horizontal_len_sq);
    }
    else
    {
        horizontal_len_sq_magnitude = (uint32)fixed_mul(y, y) - 65536;
        if ((sint32)horizontal_len_sq > 0)
            horizontal_scale_sq = 0 - fixed_unsigned_ratio(horizontal_len_sq_magnitude, horizontal_len_sq);
        else
            horizontal_scale_sq = fixed_unsigned_ratio(horizontal_len_sq_magnitude, 0 - horizontal_len_sq);
    }
    horizontal_scale = fixed_sqrt12(horizontal_scale_sq) << 2;
    uint32 scaled_x = (sint32)fixed_mul(horizontal_scale, x) >> 4;
    (*vector) = ((uint16)scaled_x);
    uint32 scaled_z = (sint32)fixed_mul(horizontal_scale, z) >> 4;
    vector[2] = ((uint16)scaled_z);
    return scaled_z;
}

uint32 vector3_distance_estimate(uint32 x, uint32 y, uint32 z)
{
    FUNCTION_MARKER(0x8001FCB0, "SLUS_010.53");
    uint32 component_sign_mask, magnitude_swap, minor_magnitude_sum;
    component_sign_mask = ((!31) ? x : (x >> ((uint32)31) | ((x & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
    x = component_sign_mask + x ^ component_sign_mask;
    component_sign_mask = ((!31) ? y : (y >> ((uint32)31) | ((y & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
    y = component_sign_mask + y ^ component_sign_mask;
    component_sign_mask = ((!31) ? z : (z >> ((uint32)31) | ((z & 0x80000000) ? (0xFFFFFFFF << 1) : 0)));
    z = component_sign_mask + z ^ component_sign_mask;
    if (((sint32)x) < ((sint32)y))
    {
        magnitude_swap = x;
        x = y;
        y = magnitude_swap;
    }
    if (((sint32)x) < ((sint32)z))
    {
        magnitude_swap = x;
        x = z;
        z = magnitude_swap;
    }
    minor_magnitude_sum = y + z;
    return x - ((!4) ? x : (x >> ((uint32)4) | ((x & 0x80000000) ? (0xFFFFFFFF << 28) : 0))) + ((!2) ? minor_magnitude_sum : (minor_magnitude_sum >> ((uint32)2) | ((minor_magnitude_sum & 0x80000000) ? (0xFFFFFFFF << 30) : 0))) + ((!3) ? minor_magnitude_sum : (minor_magnitude_sum >> ((uint32)3) | ((minor_magnitude_sum & 0x80000000) ? (0xFFFFFFFF << 29) : 0)));
}
