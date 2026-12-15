#ifndef COMMON_H
#define COMMON_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "xport.h"
#include "xport_trace.h"

typedef union VEC3
{
    sint32 values[3];

    struct
    {
        sint32 x, y, z;
    };
} VEC3;

typedef char VEC3_LAYOUT_CHECK[(sizeof(VEC3) == 3 * sizeof(sint32) && offsetof(VEC3, x) == 0 && offsetof(VEC3, y) == sizeof(sint32) && offsetof(VEC3, z) == 2 * sizeof(sint32)) ? 1 : -1];

typedef struct HEAP_BLOCK HEAP_BLOCK;

typedef struct HEAP_POOL
{
    HEAP_BLOCK *free_head, *allocated_head;
    uint32 begin;
    uint32 end;
} HEAP_POOL;

typedef struct HEAP_STATE
{
    HEAP_POOL pools[2];
    uint32 arena_begin;
    uint32 arena_size;
    uint32 freed_bytes;
} HEAP_STATE;

/* Native reservations account for original heap capacity; payloads have typed owners */
extern HEAP_STATE heap_state;
void heap_state_reset(uint32 begin, uint32 size);

uint32 heap_init(void);
HEAP_BLOCK *heap_alloc(uint32 size, uint32 pool);
uint32 heap_release(HEAP_BLOCK *reservation);

uint32 random_next(void);
void random_seed(uint32 seed);

void *memory_copy_bytes(void *dst, const void *src, uint32 byte_count);
void *memory_copy_words(void *dst, const void *src, uint32 byte_count);
uint32 memory_copy_halfwords(sint32 halfword_count, const void *src, void *dst);

/* Signed Q14 components */
typedef union QUAT
{
    struct
    {
        sint16 x, y, z, w;
    };

    sint16 v[4];
} QUAT;

/* Expanded signed Q16 components */
typedef union QUAT32
{
    struct
    {
        sint32 x, y, z, w;
    };

    sint32 v[4];
} QUAT32;

uint32 quaternion_normalize(QUAT *quaternion);

uint32 quaternion_to_matrix(sint16 matrix[9], const QUAT32 *quaternion);

uint32 quaternion_to_transposed_matrix(const QUAT *quaternion, sint16 output[9]);

void quaternion_from_matrix(const sint16 matrix[9], QUAT *output);

/* SLUS_010.53. NFS4 aliases are hypotheses, not original RRJ symbols.
 * Native arrays retain numeric widths and permitted same-word input/output overlap
 * No restrict: inputs are reloaded after each output store
 */
enum
{
    FIXED_NORMALIZATION_COUNT = 1024
};

typedef struct FIXED_NORMALIZATION
{
    uint16 entries[FIXED_NORMALIZATION_COUNT];
    uint8 ready;
    /* Original heap reservation retains allocation order */
    HEAP_BLOCK *reservation_ref;
} FIXED_NORMALIZATION;

extern FIXED_NORMALIZATION fixed_normalization;
uint32 fixed_normalization_init(void);

uint32 fixed_asr(uint32 value, uint32 shift);
sint64 fixed_mul(sint32 a, sint32 b); /* fixed multiply, floor(product / 65536) */
uint32 fixed_sqrt12(uint32 radicand);
/* Arcsine and unit slope take Q16 inputs and a full turn is 4096 angle units */
uint32 fixed_asin_angle(uint32 input);
uint32 fixed_atan_unit_angle(uint32 slope);
uint32 fixed_atan2_angle(uint32 x, uint32 y);
uint32 vector2_normalize(uint32 vector[2]);
uint32 vector2_dot(const uint32 left[2], const uint32 right[2]);

uint32 angle_tangent(sint32 angle);
uint32 vector3_add_scaled_short(const sint16 left[3], const sint16 right[3], sint32 scale, sint32 output[3]);
uint32 vector3_add_scaled(const sint32 origin[3], const sint16 direction[3], sint32 scale, sint32 output[3]);
sint64 vector3_scale_short(sint32 scale, const sint16 direction[3], sint32 output[3]);
sint64 vector3_combine(const sint16 left[3], const sint16 right[3], sint32 output[3], sint32 scale_left, sint32 scale_right);
uint32 vector3_scale_to_short(sint32 scale, const sint32 vector[3], sint16 output[3]);
uint32 vector3_rotate_short(const sint16 vector[3], const sint16 matrix[9], sint16 output[3]);
uint32 vector3_length(const sint32 vector[3]);
uint32 vector3_length_sq(const sint32 vector[3]);
sint64 vector3_scale(sint32 scale, const sint32 input[3], sint32 output[3]);
uint64 vector3_add_scaled_wide(const sint32 origin[3], const sint32 velocity[3], sint32 scale, sint32 output[3]);
uint32 vector3_normalize_wide(sint32 output[3]);
uint32 vector3_dot_offset(const sint32 point[3], const sint16 normal[3], const sint32 origin[3]);
uint32 plane_intersection_scale(const sint32 ray_origin[3], const sint16 ray_direction[3], const sint16 plane_normal[3], const sint32 plane_origin[3]);
uint32 vector3_dot_offset_xz(const sint32 point[3], const sint16 normal[3], const sint32 origin[3]);
uint32 vector3_dot_wide(const sint32 left[3], const sint32 right[3]);
uint32 vector3_combine_wide(const sint32 left[3], const sint32 right[3], sint32 output[3], sint32 left_weight, sint32 right_weight);
uint32 vector3_rotate_pair_short(sint16 left[3], sint16 right[3], uint32 angle);
void vector3_rotate_matrix_saturated(const sint16 matrix[3][3], const sint16 input[3], sint32 output[3]);
void vector3_rotate_basis_saturated(const sint16 matrix_values[9], const sint16 input[3], sint32 output[3]);

uint32 fixed_unsigned_ratio(uint32 numerator, uint32 denominator);

uint64 vector3_combine_short(const sint16 input_a[3], const sint16 input_b[3], sint16 output[3], uint32 scale_a, uint32 scale_b);
uint32 vector3_dot(const sint16 left[3], const sint16 right[3]);
uint32 vector3_normalize(sint16 output[3]);
sint16 *matrix_multiply_gte(const sint16 left[9], const sint16 right[9], sint16 output[9]);
uint32 matrix_from_axis_angle(const sint16 axis[3], uint32 angle, sint16 output[9]);

/* Q16 coefficients for the endpoint positions and tangents */
typedef struct HERMITE_WEIGHTS
{
    sint32 start_position, end_position;
    sint32 start_tangent, end_tangent;
} HERMITE_WEIGHTS;

uint32 curve_hermite_weights(sint32 phase, HERMITE_WEIGHTS *weights);
uint32 curve_hermite_derivatives(sint32 phase, HERMITE_WEIGHTS *weights);
uint32 angle_smooth(uint32 *value_io, sint32 target, sint32 delta, sint32 smoothing);

sint16 fixed_cross_component(sint64 cross_product);
void vector3_cross_short_saturated(const sint16 left[3], const sint16 right[3], sint16 output[3]);

sint32 fixed_mul_low_asr(sint32 multiplicand, sint32 multiplier, uint32 shift);

sint32 fixed_signed_ratio(sint32 numerator, sint32 denominator);

sint32 basis_vector_angle(const sint16 vector[3], const sint16 basis_u[3], const sint16 basis_v[3]);

uint32 vector3_adjust_vertical_direction(sint16 *vector, sint32 speed, sint32 min_vertical_component, sint32 vertical_speed_limit);
uint32 vector3_distance_estimate(uint32 x, uint32 y, uint32 z);

#ifndef NDEBUG
    #define DEBUG_PRINTF printf
    #define DEBUG_FPRINTF fprintf
#else
    #define DEBUG_PRINTF(...) ((void)0, 0)
    #define DEBUG_FPRINTF(...) ((void)0, 0)
#endif

uint32 _SpuInit(uint32 mode);

#endif
