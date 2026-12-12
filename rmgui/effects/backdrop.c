/*
 * backdrop.c — the palette, radial field, value-noise field and wrap-tile
 * painters of backdrop.h. Integer-only; each pixel is one uint32_t loaded
 * and stored with memcpy and combined lane-wise (draw_math.h), so the bytes
 * are the same on every target.
 */
#include "backdrop.h"
#include "backdrop_internal.h"

#include <string.h>

#include "draw_math.h"
#include "mask.h"
#include "mask_sampler.h"

/* Index scale of the radial field: 4096 = squared distance radius^2. */
#define RADIAL_STEPS 4096
/* radius^2, after the large-radius shift, is below this. */
#define RADIAL_R2_LIMIT ((int64_t)1 << 25)
/* Fraction bits of the reciprocal ceil(2^RADIAL_SHIFT_BITS * 4096 / r2). */
#define RADIAL_SHIFT_BITS 50

/* round(255 * sqrt(i / 4096)) with halves up, for i in [0, 4096]. */
static const uint8_t SQRT12[RADIAL_STEPS + 1] = {
    0, 4, 6, 7, 8, 9, 10, 11, 11, 12, 13, 13, 14, 14, 15,
    15, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 20, 21, 21, 21,
    22, 22, 23, 23, 23, 24, 24, 24, 25, 25, 25, 26, 26, 26, 26,
    27, 27, 27, 28, 28, 28, 28, 29, 29, 29, 30, 30, 30, 30, 31,
    31, 31, 31, 32, 32, 32, 32, 33, 33, 33, 33, 34, 34, 34, 34,
    35, 35, 35, 35, 35, 36, 36, 36, 36, 37, 37, 37, 37, 37, 38,
    38, 38, 38, 38, 39, 39, 39, 39, 39, 40, 40, 40, 40, 40, 41,
    41, 41, 41, 41, 42, 42, 42, 42, 42, 43, 43, 43, 43, 43, 43,
    44, 44, 44, 44, 44, 45, 45, 45, 45, 45, 45, 46, 46, 46, 46,
    46, 46, 47, 47, 47, 47, 47, 47, 48, 48, 48, 48, 48, 48, 49,
    49, 49, 49, 49, 49, 50, 50, 50, 50, 50, 50, 51, 51, 51, 51,
    51, 51, 51, 52, 52, 52, 52, 52, 52, 53, 53, 53, 53, 53, 53,
    53, 54, 54, 54, 54, 54, 54, 54, 55, 55, 55, 55, 55, 55, 55,
    56, 56, 56, 56, 56, 56, 56, 57, 57, 57, 57, 57, 57, 57, 58,
    58, 58, 58, 58, 58, 58, 59, 59, 59, 59, 59, 59, 59, 59, 60,
    60, 60, 60, 60, 60, 60, 61, 61, 61, 61, 61, 61, 61, 61, 62,
    62, 62, 62, 62, 62, 62, 62, 63, 63, 63, 63, 63, 63, 63, 64,
    64, 64, 64, 64, 64, 64, 64, 64, 65, 65, 65, 65, 65, 65, 65,
    65, 66, 66, 66, 66, 66, 66, 66, 66, 67, 67, 67, 67, 67, 67,
    67, 67, 67, 68, 68, 68, 68, 68, 68, 68, 68, 69, 69, 69, 69,
    69, 69, 69, 69, 69, 70, 70, 70, 70, 70, 70, 70, 70, 70, 71,
    71, 71, 71, 71, 71, 71, 71, 71, 72, 72, 72, 72, 72, 72, 72,
    72, 72, 73, 73, 73, 73, 73, 73, 73, 73, 73, 74, 74, 74, 74,
    74, 74, 74, 74, 74, 75, 75, 75, 75, 75, 75, 75, 75, 75, 75,
    76, 76, 76, 76, 76, 76, 76, 76, 76, 77, 77, 77, 77, 77, 77,
    77, 77, 77, 77, 78, 78, 78, 78, 78, 78, 78, 78, 78, 78, 79,
    79, 79, 79, 79, 79, 79, 79, 79, 79, 80, 80, 80, 80, 80, 80,
    80, 80, 80, 80, 81, 81, 81, 81, 81, 81, 81, 81, 81, 81, 82,
    82, 82, 82, 82, 82, 82, 82, 82, 82, 83, 83, 83, 83, 83, 83,
    83, 83, 83, 83, 83, 84, 84, 84, 84, 84, 84, 84, 84, 84, 84,
    85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 85, 86, 86, 86, 86,
    86, 86, 86, 86, 86, 86, 86, 87, 87, 87, 87, 87, 87, 87, 87,
    87, 87, 87, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 88, 89,
    89, 89, 89, 89, 89, 89, 89, 89, 89, 89, 90, 90, 90, 90, 90,
    90, 90, 90, 90, 90, 90, 91, 91, 91, 91, 91, 91, 91, 91, 91,
    91, 91, 91, 92, 92, 92, 92, 92, 92, 92, 92, 92, 92, 92, 93,
    93, 93, 93, 93, 93, 93, 93, 93, 93, 93, 93, 94, 94, 94, 94,
    94, 94, 94, 94, 94, 94, 94, 94, 95, 95, 95, 95, 95, 95, 95,
    95, 95, 95, 95, 95, 96, 96, 96, 96, 96, 96, 96, 96, 96, 96,
    96, 96, 97, 97, 97, 97, 97, 97, 97, 97, 97, 97, 97, 97, 98,
    98, 98, 98, 98, 98, 98, 98, 98, 98, 98, 98, 98, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 100, 100, 100, 100, 100, 100,
    100, 100, 100, 100, 100, 100, 100, 101, 101, 101, 101, 101, 101, 101, 101,
    101, 101, 101, 101, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102, 102,
    102, 102, 103, 103, 103, 103, 103, 103, 103, 103, 103, 103, 103, 103, 103,
    104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 104, 105, 105,
    105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 105, 106, 106, 106,
    106, 106, 106, 106, 106, 106, 106, 106, 106, 106, 107, 107, 107, 107, 107,
    107, 107, 107, 107, 107, 107, 107, 107, 108, 108, 108, 108, 108, 108, 108,
    108, 108, 108, 108, 108, 108, 108, 109, 109, 109, 109, 109, 109, 109, 109,
    109, 109, 109, 109, 109, 109, 110, 110, 110, 110, 110, 110, 110, 110, 110,
    110, 110, 110, 110, 110, 111, 111, 111, 111, 111, 111, 111, 111, 111, 111,
    111, 111, 111, 111, 112, 112, 112, 112, 112, 112, 112, 112, 112, 112, 112,
    112, 112, 112, 113, 113, 113, 113, 113, 113, 113, 113, 113, 113, 113, 113,
    113, 113, 114, 114, 114, 114, 114, 114, 114, 114, 114, 114, 114, 114, 114,
    114, 115, 115, 115, 115, 115, 115, 115, 115, 115, 115, 115, 115, 115, 115,
    115, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116, 116,
    117, 117, 117, 117, 117, 117, 117, 117, 117, 117, 117, 117, 117, 117, 117,
    118, 118, 118, 118, 118, 118, 118, 118, 118, 118, 118, 118, 118, 118, 118,
    119, 119, 119, 119, 119, 119, 119, 119, 119, 119, 119, 119, 119, 119, 119,
    120, 120, 120, 120, 120, 120, 120, 120, 120, 120, 120, 120, 120, 120, 120,
    121, 121, 121, 121, 121, 121, 121, 121, 121, 121, 121, 121, 121, 121, 121,
    122, 122, 122, 122, 122, 122, 122, 122, 122, 122, 122, 122, 122, 122, 122,
    122, 123, 123, 123, 123, 123, 123, 123, 123, 123, 123, 123, 123, 123, 123,
    123, 124, 124, 124, 124, 124, 124, 124, 124, 124, 124, 124, 124, 124, 124,
    124, 124, 125, 125, 125, 125, 125, 125, 125, 125, 125, 125, 125, 125, 125,
    125, 125, 125, 126, 126, 126, 126, 126, 126, 126, 126, 126, 126, 126, 126,
    126, 126, 126, 126, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127, 127,
    127, 127, 127, 127, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128, 128,
    128, 128, 128, 128, 128, 128, 129, 129, 129, 129, 129, 129, 129, 129, 129,
    129, 129, 129, 129, 129, 129, 129, 130, 130, 130, 130, 130, 130, 130, 130,
    130, 130, 130, 130, 130, 130, 130, 130, 131, 131, 131, 131, 131, 131, 131,
    131, 131, 131, 131, 131, 131, 131, 131, 131, 131, 132, 132, 132, 132, 132,
    132, 132, 132, 132, 132, 132, 132, 132, 132, 132, 132, 133, 133, 133, 133,
    133, 133, 133, 133, 133, 133, 133, 133, 133, 133, 133, 133, 133, 134, 134,
    134, 134, 134, 134, 134, 134, 134, 134, 134, 134, 134, 134, 134, 134, 134,
    135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 135, 135,
    135, 135, 136, 136, 136, 136, 136, 136, 136, 136, 136, 136, 136, 136, 136,
    136, 136, 136, 136, 137, 137, 137, 137, 137, 137, 137, 137, 137, 137, 137,
    137, 137, 137, 137, 137, 137, 138, 138, 138, 138, 138, 138, 138, 138, 138,
    138, 138, 138, 138, 138, 138, 138, 138, 138, 139, 139, 139, 139, 139, 139,
    139, 139, 139, 139, 139, 139, 139, 139, 139, 139, 139, 140, 140, 140, 140,
    140, 140, 140, 140, 140, 140, 140, 140, 140, 140, 140, 140, 140, 140, 141,
    141, 141, 141, 141, 141, 141, 141, 141, 141, 141, 141, 141, 141, 141, 141,
    141, 141, 142, 142, 142, 142, 142, 142, 142, 142, 142, 142, 142, 142, 142,
    142, 142, 142, 142, 142, 143, 143, 143, 143, 143, 143, 143, 143, 143, 143,
    143, 143, 143, 143, 143, 143, 143, 143, 144, 144, 144, 144, 144, 144, 144,
    144, 144, 144, 144, 144, 144, 144, 144, 144, 144, 144, 145, 145, 145, 145,
    145, 145, 145, 145, 145, 145, 145, 145, 145, 145, 145, 145, 145, 145, 146,
    146, 146, 146, 146, 146, 146, 146, 146, 146, 146, 146, 146, 146, 146, 146,
    146, 146, 147, 147, 147, 147, 147, 147, 147, 147, 147, 147, 147, 147, 147,
    147, 147, 147, 147, 147, 147, 148, 148, 148, 148, 148, 148, 148, 148, 148,
    148, 148, 148, 148, 148, 148, 148, 148, 148, 148, 149, 149, 149, 149, 149,
    149, 149, 149, 149, 149, 149, 149, 149, 149, 149, 149, 149, 149, 150, 150,
    150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150, 150,
    150, 150, 151, 151, 151, 151, 151, 151, 151, 151, 151, 151, 151, 151, 151,
    151, 151, 151, 151, 151, 151, 152, 152, 152, 152, 152, 152, 152, 152, 152,
    152, 152, 152, 152, 152, 152, 152, 152, 152, 152, 153, 153, 153, 153, 153,
    153, 153, 153, 153, 153, 153, 153, 153, 153, 153, 153, 153, 153, 153, 153,
    154, 154, 154, 154, 154, 154, 154, 154, 154, 154, 154, 154, 154, 154, 154,
    154, 154, 154, 154, 155, 155, 155, 155, 155, 155, 155, 155, 155, 155, 155,
    155, 155, 155, 155, 155, 155, 155, 155, 155, 156, 156, 156, 156, 156, 156,
    156, 156, 156, 156, 156, 156, 156, 156, 156, 156, 156, 156, 156, 157, 157,
    157, 157, 157, 157, 157, 157, 157, 157, 157, 157, 157, 157, 157, 157, 157,
    157, 157, 157, 158, 158, 158, 158, 158, 158, 158, 158, 158, 158, 158, 158,
    158, 158, 158, 158, 158, 158, 158, 158, 159, 159, 159, 159, 159, 159, 159,
    159, 159, 159, 159, 159, 159, 159, 159, 159, 159, 159, 159, 159, 160, 160,
    160, 160, 160, 160, 160, 160, 160, 160, 160, 160, 160, 160, 160, 160, 160,
    160, 160, 160, 161, 161, 161, 161, 161, 161, 161, 161, 161, 161, 161, 161,
    161, 161, 161, 161, 161, 161, 161, 161, 162, 162, 162, 162, 162, 162, 162,
    162, 162, 162, 162, 162, 162, 162, 162, 162, 162, 162, 162, 162, 162, 163,
    163, 163, 163, 163, 163, 163, 163, 163, 163, 163, 163, 163, 163, 163, 163,
    163, 163, 163, 163, 164, 164, 164, 164, 164, 164, 164, 164, 164, 164, 164,
    164, 164, 164, 164, 164, 164, 164, 164, 164, 164, 165, 165, 165, 165, 165,
    165, 165, 165, 165, 165, 165, 165, 165, 165, 165, 165, 165, 165, 165, 165,
    165, 166, 166, 166, 166, 166, 166, 166, 166, 166, 166, 166, 166, 166, 166,
    166, 166, 166, 166, 166, 166, 166, 167, 167, 167, 167, 167, 167, 167, 167,
    167, 167, 167, 167, 167, 167, 167, 167, 167, 167, 167, 167, 167, 168, 168,
    168, 168, 168, 168, 168, 168, 168, 168, 168, 168, 168, 168, 168, 168, 168,
    168, 168, 168, 168, 169, 169, 169, 169, 169, 169, 169, 169, 169, 169, 169,
    169, 169, 169, 169, 169, 169, 169, 169, 169, 169, 170, 170, 170, 170, 170,
    170, 170, 170, 170, 170, 170, 170, 170, 170, 170, 170, 170, 170, 170, 170,
    170, 170, 171, 171, 171, 171, 171, 171, 171, 171, 171, 171, 171, 171, 171,
    171, 171, 171, 171, 171, 171, 171, 171, 172, 172, 172, 172, 172, 172, 172,
    172, 172, 172, 172, 172, 172, 172, 172, 172, 172, 172, 172, 172, 172, 172,
    173, 173, 173, 173, 173, 173, 173, 173, 173, 173, 173, 173, 173, 173, 173,
    173, 173, 173, 173, 173, 173, 173, 174, 174, 174, 174, 174, 174, 174, 174,
    174, 174, 174, 174, 174, 174, 174, 174, 174, 174, 174, 174, 174, 174, 175,
    175, 175, 175, 175, 175, 175, 175, 175, 175, 175, 175, 175, 175, 175, 175,
    175, 175, 175, 175, 175, 175, 176, 176, 176, 176, 176, 176, 176, 176, 176,
    176, 176, 176, 176, 176, 176, 176, 176, 176, 176, 176, 176, 176, 177, 177,
    177, 177, 177, 177, 177, 177, 177, 177, 177, 177, 177, 177, 177, 177, 177,
    177, 177, 177, 177, 177, 178, 178, 178, 178, 178, 178, 178, 178, 178, 178,
    178, 178, 178, 178, 178, 178, 178, 178, 178, 178, 178, 178, 178, 179, 179,
    179, 179, 179, 179, 179, 179, 179, 179, 179, 179, 179, 179, 179, 179, 179,
    179, 179, 179, 179, 179, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180,
    180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 181, 181,
    181, 181, 181, 181, 181, 181, 181, 181, 181, 181, 181, 181, 181, 181, 181,
    181, 181, 181, 181, 181, 181, 182, 182, 182, 182, 182, 182, 182, 182, 182,
    182, 182, 182, 182, 182, 182, 182, 182, 182, 182, 182, 182, 182, 183, 183,
    183, 183, 183, 183, 183, 183, 183, 183, 183, 183, 183, 183, 183, 183, 183,
    183, 183, 183, 183, 183, 183, 183, 184, 184, 184, 184, 184, 184, 184, 184,
    184, 184, 184, 184, 184, 184, 184, 184, 184, 184, 184, 184, 184, 184, 184,
    185, 185, 185, 185, 185, 185, 185, 185, 185, 185, 185, 185, 185, 185, 185,
    185, 185, 185, 185, 185, 185, 185, 185, 186, 186, 186, 186, 186, 186, 186,
    186, 186, 186, 186, 186, 186, 186, 186, 186, 186, 186, 186, 186, 186, 186,
    186, 187, 187, 187, 187, 187, 187, 187, 187, 187, 187, 187, 187, 187, 187,
    187, 187, 187, 187, 187, 187, 187, 187, 187, 187, 188, 188, 188, 188, 188,
    188, 188, 188, 188, 188, 188, 188, 188, 188, 188, 188, 188, 188, 188, 188,
    188, 188, 188, 188, 189, 189, 189, 189, 189, 189, 189, 189, 189, 189, 189,
    189, 189, 189, 189, 189, 189, 189, 189, 189, 189, 189, 189, 189, 190, 190,
    190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190, 190,
    190, 190, 190, 190, 190, 190, 191, 191, 191, 191, 191, 191, 191, 191, 191,
    191, 191, 191, 191, 191, 191, 191, 191, 191, 191, 191, 191, 191, 191, 191,
    191, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 192,
    192, 192, 192, 192, 192, 192, 192, 192, 192, 192, 193, 193, 193, 193, 193,
    193, 193, 193, 193, 193, 193, 193, 193, 193, 193, 193, 193, 193, 193, 193,
    193, 193, 193, 193, 194, 194, 194, 194, 194, 194, 194, 194, 194, 194, 194,
    194, 194, 194, 194, 194, 194, 194, 194, 194, 194, 194, 194, 194, 195, 195,
    195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195, 195,
    195, 195, 195, 195, 195, 195, 195, 195, 196, 196, 196, 196, 196, 196, 196,
    196, 196, 196, 196, 196, 196, 196, 196, 196, 196, 196, 196, 196, 196, 196,
    196, 196, 196, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197,
    197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 197, 198, 198,
    198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198, 198,
    198, 198, 198, 198, 198, 198, 198, 199, 199, 199, 199, 199, 199, 199, 199,
    199, 199, 199, 199, 199, 199, 199, 199, 199, 199, 199, 199, 199, 199, 199,
    199, 199, 199, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200,
    200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 200, 201, 201,
    201, 201, 201, 201, 201, 201, 201, 201, 201, 201, 201, 201, 201, 201, 201,
    201, 201, 201, 201, 201, 201, 201, 201, 202, 202, 202, 202, 202, 202, 202,
    202, 202, 202, 202, 202, 202, 202, 202, 202, 202, 202, 202, 202, 202, 202,
    202, 202, 202, 202, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203,
    203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 203, 204,
    204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 204,
    204, 204, 204, 204, 204, 204, 204, 204, 204, 204, 205, 205, 205, 205, 205,
    205, 205, 205, 205, 205, 205, 205, 205, 205, 205, 205, 205, 205, 205, 205,
    205, 205, 205, 205, 205, 205, 206, 206, 206, 206, 206, 206, 206, 206, 206,
    206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206,
    206, 206, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207,
    207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 207, 208, 208,
    208, 208, 208, 208, 208, 208, 208, 208, 208, 208, 208, 208, 208, 208, 208,
    208, 208, 208, 208, 208, 208, 208, 208, 208, 209, 209, 209, 209, 209, 209,
    209, 209, 209, 209, 209, 209, 209, 209, 209, 209, 209, 209, 209, 209, 209,
    209, 209, 209, 209, 209, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210,
    210, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210, 210,
    210, 210, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211,
    211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 211, 212, 212,
    212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 212,
    212, 212, 212, 212, 212, 212, 212, 212, 212, 212, 213, 213, 213, 213, 213,
    213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 213, 213,
    213, 213, 213, 213, 213, 213, 213, 214, 214, 214, 214, 214, 214, 214, 214,
    214, 214, 214, 214, 214, 214, 214, 214, 214, 214, 214, 214, 214, 214, 214,
    214, 214, 214, 214, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215,
    215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215, 215,
    215, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216,
    216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 216, 217, 217,
    217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 217,
    217, 217, 217, 217, 217, 217, 217, 217, 217, 217, 218, 218, 218, 218, 218,
    218, 218, 218, 218, 218, 218, 218, 218, 218, 218, 218, 218, 218, 218, 218,
    218, 218, 218, 218, 218, 218, 218, 218, 219, 219, 219, 219, 219, 219, 219,
    219, 219, 219, 219, 219, 219, 219, 219, 219, 219, 219, 219, 219, 219, 219,
    219, 219, 219, 219, 219, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220,
    220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220, 220,
    220, 220, 220, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221,
    221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221, 221,
    221, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222,
    222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 222, 223,
    223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223,
    223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 223, 224, 224, 224,
    224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 224,
    224, 224, 224, 224, 224, 224, 224, 224, 224, 224, 225, 225, 225, 225, 225,
    225, 225, 225, 225, 225, 225, 225, 225, 225, 225, 225, 225, 225, 225, 225,
    225, 225, 225, 225, 225, 225, 225, 225, 225, 226, 226, 226, 226, 226, 226,
    226, 226, 226, 226, 226, 226, 226, 226, 226, 226, 226, 226, 226, 226, 226,
    226, 226, 226, 226, 226, 226, 226, 227, 227, 227, 227, 227, 227, 227, 227,
    227, 227, 227, 227, 227, 227, 227, 227, 227, 227, 227, 227, 227, 227, 227,
    227, 227, 227, 227, 227, 227, 228, 228, 228, 228, 228, 228, 228, 228, 228,
    228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228,
    228, 228, 228, 228, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229,
    229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229, 229,
    229, 229, 229, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230,
    230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230, 230,
    230, 230, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231,
    231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231, 231,
    231, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232,
    232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232, 232,
    232, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233,
    233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233, 233,
    234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234,
    234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 234, 235,
    235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235,
    235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 235, 236,
    236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236,
    236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 236, 237,
    237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237,
    237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 237, 238,
    238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238,
    238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 238, 239,
    239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239,
    239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 239, 240,
    240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240,
    240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 240, 241,
    241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241,
    241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 241, 242,
    242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242,
    242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242, 242,
    243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243,
    243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243, 243,
    244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244,
    244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244, 244,
    244, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245,
    245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245, 245,
    245, 245, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246,
    246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246, 246,
    246, 246, 246, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247,
    247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247, 247,
    247, 247, 247, 247, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248,
    248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248, 248,
    248, 248, 248, 248, 248, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249,
    249, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249, 249,
    249, 249, 249, 249, 249, 249, 249, 250, 250, 250, 250, 250, 250, 250, 250,
    250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250, 250,
    250, 250, 250, 250, 250, 250, 250, 250, 251, 251, 251, 251, 251, 251, 251,
    251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 251,
    251, 251, 251, 251, 251, 251, 251, 251, 251, 251, 252, 252, 252, 252, 252,
    252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252,
    252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 252, 253, 253, 253,
    253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253,
    253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 253, 254, 254,
    254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254,
    254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254, 254,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255,
};

/* Pixels whose palette indices a field computes before one blend pass. */
#define SPAN_PX 256

/* One palette entry prepared for OVER: the straight colour with its alpha
 * byte replaced by 255, times the coverage a, per lane, plus the rounding
 * bias; and 255 - a. */
typedef struct {
    uint32_t low;     /* lanes (r, b) * a + 128 */
    uint32_t high;    /* lanes (g, 255) * a + 128 */
    uint32_t inverse; /* 255 - a */
} over_entry_t;

/*
 * How a prepared palette paints:
 *   STORE  OVER with every entry opaque: the pixel becomes the entry.
 *   OVER   divide_255(c*a + dst*(255-a)) on every channel, which is the
 *          straight-over rule of draw.h for the colour channels and
 *          a + divide_255(dst_a*(255-a)) for alpha.
 *   ADD    the entry premultiplied by its coverage, added with saturation.
 */
typedef enum { BRUSH_STORE, BRUSH_OVER, BRUSH_ADD } brush_kind_t;

/* A palette prepared for one call. Entries [0, quiet) leave every
 * destination pixel as it is: OVER at coverage 0 is divide_255(dst * 255)
 * = dst on every channel, ADD of a zero pixel adds nothing. */
typedef struct {
    brush_kind_t kind;
    unsigned quiet;
    uint32_t pixel[256];    /* STORE: the opaque colour; ADD: premultiplied */
    over_entry_t over[256]; /* OVER */
} brush_t;

static uint32_t pixel_load(const uint8_t *px)
{
    uint32_t value;
    memcpy(&value, px, sizeof value);
    return value;
}

static void pixel_store(uint8_t *px, uint32_t value)
{
    memcpy(px, &value, sizeof value);
}

/* Fills `brush` for `mode` from `palette`. Returns 0, leaving the brush
 * unusable, when mode is not a rmgui_draw_mode_t constant. */
static int brush_prepare(brush_t *brush, const rmgui_backdrop_palette_t *palette,
                         rmgui_draw_mode_t mode)
{
    if (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD)
        return 0;
    int opaque_entries = 0;
    int quiet = 1;
    brush->quiet = 0;
    for (int i = 0; i < 256; ++i) {
        rmgui_color_t c = palette->colors[i];
        uint8_t bytes[4] = {c.r, c.g, c.b, 255};
        uint32_t opaque = pixel_load(bytes);
        opaque_entries += c.a == 255;
        if (mode == RMGUI_DRAW_MODE_ADD) {
            brush->pixel[i] = premul_scale(opaque, c.a);
            quiet = quiet && brush->pixel[i] == 0;
            brush->quiet += (unsigned)quiet;
            continue;
        }
        brush->pixel[i] = opaque;
        brush->over[i] = (over_entry_t){
            (opaque & PREMUL_LANES) * c.a + 0x00800080u,
            ((opaque >> 8) & PREMUL_LANES) * c.a + 0x00800080u,
            255u - c.a,
        };
        quiet = quiet && c.a == 0;
        brush->quiet += (unsigned)quiet;
    }
    brush->kind = mode == RMGUI_DRAW_MODE_ADD ? BRUSH_ADD
                  : opaque_entries == 256     ? BRUSH_STORE
                                              : BRUSH_OVER;
    return 1;
}

static inline uint32_t over_entry_blend(const over_entry_t *e, uint32_t dst)
{
    uint32_t low = e->low + (dst & PREMUL_LANES) * e->inverse;
    uint32_t high = e->high + ((dst >> 8) & PREMUL_LANES) * e->inverse;
    low = ((low + ((low >> 8) & PREMUL_LANES)) >> 8) & PREMUL_LANES;
    high = ((high + ((high >> 8) & PREMUL_LANES)) >> 8) & PREMUL_LANES;
    return low | (high << 8);
}

/* Paints entry index[i] on the i-th of the `count` pixels starting at px;
 * a quiet entry's pixel is left as it is. */
static void brush_span(const brush_t *brush, uint8_t *px, const uint8_t *index, int count)
{
    unsigned quiet = brush->quiet;
    if (brush->kind == BRUSH_STORE) {
        for (int i = 0; i < count; ++i, px += RMGUI_FB_BYTES_PER_PIXEL)
            pixel_store(px, brush->pixel[index[i]]);
    } else if (brush->kind == BRUSH_ADD) {
        for (int i = 0; i < count; ++i, px += RMGUI_FB_BYTES_PER_PIXEL)
            if (index[i] >= quiet)
                pixel_store(px, premul_add(pixel_load(px), brush->pixel[index[i]]));
    } else if (quiet == 0) {
        for (int i = 0; i < count; ++i, px += RMGUI_FB_BYTES_PER_PIXEL)
            pixel_store(px, over_entry_blend(&brush->over[index[i]], pixel_load(px)));
    } else {
        for (int i = 0; i < count; ++i, px += RMGUI_FB_BYTES_PER_PIXEL)
            if (index[i] >= quiet)
                pixel_store(px, over_entry_blend(&brush->over[index[i]], pixel_load(px)));
    }
}

/* Paints entry `index` on the pixels [x0, x1) of `row`. */
static void brush_run(const brush_t *brush, uint8_t *row, int x0, int x1, unsigned index)
{
    uint8_t *px = row + (size_t)x0 * RMGUI_FB_BYTES_PER_PIXEL;
    if (brush->kind == BRUSH_OVER) {
        over_entry_t over = brush->over[index];
        for (int x = x0; x < x1; ++x, px += RMGUI_FB_BYTES_PER_PIXEL)
            pixel_store(px, over_entry_blend(&over, pixel_load(px)));
        return;
    }
    uint32_t pixel = brush->pixel[index];
    if (brush->kind == BRUSH_STORE) {
        for (int x = x0; x < x1; ++x, px += RMGUI_FB_BYTES_PER_PIXEL)
            pixel_store(px, pixel);
        return;
    }
    for (int x = x0; x < x1; ++x, px += RMGUI_FB_BYTES_PER_PIXEL)
        pixel_store(px, premul_add(pixel_load(px), pixel));
}

/* Clips `rect` to fb into [*x0, *x1) x [*y0, *y1). Returns 0 when fb is
 * NULL or nothing of rect lies inside it. */
static int clip_to_fb(const rmgui_fb_t *fb, rmgui_rect_t rect, int *x0, int *x1,
                      int *y0, int *y1)
{
    return fb != NULL && fb->pixels != NULL &&
           clip_span(rect.x, (int64_t)rect.x + rect.w, fb->width, x0, x1) &&
           clip_span(rect.y, (int64_t)rect.y + rect.h, fb->height, y0, y1);
}

static uint8_t *row_at(const rmgui_fb_t *fb, int y)
{
    return fb->pixels + (size_t)y * (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
}

/* ------------------------------------------------------------- palette */

int rmgui_backdrop_palette(rmgui_backdrop_palette_t *out,
                           const rmgui_backdrop_stop_t *stops, size_t count)
{
    if (out == NULL || stops == NULL || count == 0 || count > (size_t)UINT8_MAX + 1)
        return -1;
    for (size_t s = 1; s < count; ++s) {
        if (stops[s].at <= stops[s - 1].at)
            return -1;
    }
    size_t s = 0;
    for (int i = 0; i < 256; ++i) {
        while (s + 1 < count && i >= stops[s + 1].at)
            ++s;
        if (i <= stops[0].at || s + 1 == count) {
            out->colors[i] = stops[s].color;
            continue;
        }
        rmgui_color_t c0 = stops[s].color, c1 = stops[s + 1].color;
        int num = i - stops[s].at, den = stops[s + 1].at - stops[s].at;
        out->colors[i] = (rmgui_color_t){
            (uint8_t)(c0.r + (c1.r - c0.r) * num / den),
            (uint8_t)(c0.g + (c1.g - c0.g) * num / den),
            (uint8_t)(c0.b + (c1.b - c0.b) * num / den),
            (uint8_t)(c0.a + (c1.a - c0.a) * num / den),
        };
    }
    return 0;
}

/* -------------------------------------------------------------- radial */

/*
 * floor(4096 * n / r2) as (n * k) >> 50, with k = ceil(2^62 / r2), for
 * 0 <= n <= r2 < 2^25. The product exceeds 4096 * n / r2 by less than
 * n / 2^50 < 1 / r2, and the quotient's fraction is at most 1 - 1 / r2,
 * so the floor is exact; n * k <= 2^62 + r2 does not overflow.
 */
typedef struct {
    int64_t reciprocal;
    int shift;
} radial_scale_t;

static radial_scale_t radial_scale(int64_t r2)
{
    radial_scale_t scale = {0, 0};
    while ((r2 >> scale.shift) >= RADIAL_R2_LIMIT)
        ++scale.shift;
    int64_t shifted = r2 >> scale.shift;
    int64_t numerator = (int64_t)RADIAL_STEPS << RADIAL_SHIFT_BITS;
    scale.reciprocal = (numerator + shifted - 1) / shifted;
    return scale;
}

/* The palette index of squared distance d2, 0 <= d2 < radius^2. */
static inline uint8_t radial_index(const radial_scale_t *scale, int64_t d2)
{
    return SQRT12[((d2 >> scale->shift) * scale->reciprocal) >> RADIAL_SHIFT_BITS];
}

void rmgui_backdrop_radial(rmgui_fb_t *fb, rmgui_rect_t rect, int center_x, int center_y,
                           int radius, const rmgui_backdrop_palette_t *palette,
                           rmgui_draw_mode_t mode)
{
    brush_t brush;
    int x0, x1, y0, y1;
    if (palette == NULL || radius <= 0 || !clip_to_fb(fb, rect, &x0, &x1, &y0, &y1) ||
        !brush_prepare(&brush, palette, mode))
        return;
    int64_t r2 = (int64_t)radius * radius;
    radial_scale_t scale = radial_scale(r2);
    int rim_visible = palette->colors[255].a != 0;
    for (int y = y0; y < y1; ++y) {
        uint8_t *row = row_at(fb, y);
        int64_t dy = (int64_t)y - center_y;
        int disc0 = x0, disc1 = x0;
        if (dy > -radius && dy < radius) {
            int64_t half = isqrt_bounded(r2 - 1 - dy * dy, radius);
            if (!clip_span((int64_t)center_x - half, (int64_t)center_x + half + 1, x1,
                           &disc0, &disc1) ||
                disc1 <= x0) {
                disc0 = x0;
                disc1 = x0;
            } else if (disc0 < x0) {
                disc0 = x0;
            }
        }
        if (rim_visible) {
            brush_run(&brush, row, x0, disc0, 255);
            brush_run(&brush, row, disc1, x1, 255);
        }
        if (disc0 == disc1)
            continue;
        uint8_t index[SPAN_PX];
        int64_t dx = (int64_t)disc0 - center_x;
        int64_t d2 = dx * dx + dy * dy;
        for (int x = disc0; x < disc1; x += SPAN_PX) {
            int count = disc1 - x < SPAN_PX ? disc1 - x : SPAN_PX;
            for (int i = 0; i < count; ++i) {
                index[i] = radial_index(&scale, d2);
                d2 += 2 * dx + 1;
                ++dx;
            }
            brush_span(&brush, row + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL, index, count);
        }
    }
}

/* --------------------------------------------------------------- noise */

/* The 32-bit lattice hash of cell (x, y) under `seed`; the lattice value is
 * its top byte. */
static inline unsigned lattice(int64_t x, int64_t y, uint32_t seed)
{
    uint32_t h = seed ^ ((uint32_t)x * 0x27d4eb2du) ^ ((uint32_t)y * 0x165667b1u);
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    h ^= h >> 15;
    return h >> 24;
}

/* Lattice columns a strip of the noise field hashes once per lattice row. */
#define NOISE_STRIP 128

/* One noise call's constants. */
typedef struct {
    brush_t brush;
    uint8_t smooth[256];
    int cell;
    uint32_t seed;
    int offset_x, offset_y;
} noise_t;

/*
 * Paints the pixels [x0, x1) of the rows [y0, y1), which lie in the
 * NOISE_STRIP lattice columns from ix0 on. The lattice rows iy and iy + 1
 * are hashed when iy changes, not per pixel row.
 *
 * Within one cell of a row the index is
 *   (top * (256 - sy) + bottom * sy) >> 16
 *   = (left * (256 - sx) + right * sx) >> 16,
 * top = a(256-sx) + b sx, bottom = c(256-sx) + d sx, left = a(256-sy) +
 * c sy, right = b(256-sy) + d sy: the same integer, below 2^24. Its
 * weights sum to 256, so it is at most max(left, right) >> 8: a run whose
 * bound is a quiet entry paints nothing.
 */
static void noise_strip(const noise_t *n, rmgui_fb_t *fb, int64_t ix0, int x0, int x1, int y0,
                        int y1)
{
    unsigned lattice_row[2][NOISE_STRIP + 1];
    int cell = n->cell;
    int64_t gx0 = (int64_t)x0 + n->offset_x;
    int k0 = (int)(floor_div(gx0, cell) - ix0);
    int fx0 = (int)(gx0 - floor_div(gx0, cell) * cell);
    int columns = (int)(floor_div((int64_t)x1 - 1 + n->offset_x, cell) - ix0) + 2;
    int64_t hashed_iy = 0;
    int hashed = 0;

    for (int y = y0; y < y1; ++y) {
        uint8_t index[SPAN_PX];
        uint8_t *row = row_at(fb, y);
        int64_t gy = (int64_t)y + n->offset_y, iy = floor_div(gy, cell);
        if (!hashed || iy != hashed_iy) {
            int reuse = hashed && iy == hashed_iy + 1;
            for (int k = 0; k < columns; ++k) {
                lattice_row[0][k] = reuse ? lattice_row[1][k] : lattice(ix0 + k, iy, n->seed);
                lattice_row[1][k] = lattice(ix0 + k, iy + 1, n->seed);
            }
            hashed_iy = iy;
            hashed = 1;
        }
        unsigned sy = n->smooth[gy - iy * cell];
        int k = k0, fx = fx0;
        unsigned a = lattice_row[0][k], b = lattice_row[0][k + 1];
        unsigned c = lattice_row[1][k], d = lattice_row[1][k + 1];
        int pending = x0, count = 0;
        for (int x = x0;;) {
            int run = cell - fx < x1 - x ? cell - fx : x1 - x;
            unsigned left = a * (256u - sy) + c * sy, right = b * (256u - sy) + d * sy;
            if ((left > right ? left : right) >> 8 < n->brush.quiet) {
                if (count > 0)
                    brush_span(&n->brush, row + (size_t)pending * RMGUI_FB_BYTES_PER_PIXEL, index,
                               count);
                count = 0;
                pending = x + run;
            } else {
                for (int i = 0; i < run; ++i) {
                    unsigned sx = n->smooth[fx + i];
                    if (count == SPAN_PX) {
                        brush_span(&n->brush, row + (size_t)pending * RMGUI_FB_BYTES_PER_PIXEL,
                                   index, count);
                        pending += count;
                        count = 0;
                    }
                    index[count++] = (uint8_t)((left * (256u - sx) + right * sx) >> 16);
                }
            }
            x += run;
            if (x >= x1)
                break;
            fx = 0;
            ++k;
            a = b;
            c = d;
            b = lattice_row[0][k + 1];
            d = lattice_row[1][k + 1];
        }
        brush_span(&n->brush, row + (size_t)pending * RMGUI_FB_BYTES_PER_PIXEL, index, count);
    }
}

void rmgui_backdrop_noise(rmgui_fb_t *fb, rmgui_rect_t rect, uint32_t seed, int cell_log2,
                          int offset_x, int offset_y, const rmgui_backdrop_palette_t *palette,
                          rmgui_draw_mode_t mode)
{
    noise_t n;
    int x0, x1, y0, y1;
    if (palette == NULL || cell_log2 < 1 || cell_log2 > 8 ||
        !clip_to_fb(fb, rect, &x0, &x1, &y0, &y1) || !brush_prepare(&n.brush, palette, mode))
        return;
    n.cell = 1 << cell_log2;
    n.seed = seed;
    n.offset_x = offset_x;
    n.offset_y = offset_y;
    for (int f = 0; f < n.cell; ++f) {
        unsigned t = (unsigned)f << (8 - cell_log2);
        n.smooth[f] = (uint8_t)((t * t * (768u - 2u * t)) >> 16);
    }
    int64_t ix = floor_div((int64_t)x0 + offset_x, n.cell);
    for (int x = x0; x < x1; ix += NOISE_STRIP) {
        int64_t strip_end = (ix + NOISE_STRIP) * n.cell - offset_x;
        int end = strip_end < x1 ? (int)strip_end : x1;
        noise_strip(&n, fb, ix, x, end, y0, y1);
        x = end;
    }
}

/* ---------------------------------------------------------------- tile */

/* a mod m in [0, m). Precondition: m > 0. */
static int64_t floor_mod(int64_t a, int64_t m)
{
    return a - floor_div(a, m) * m;
}

/* How a tile pixel paints: a zero pixel changes nothing in either mode, an
 * opaque pixel under OVER replaces the destination (premul_over of an
 * opaque source is the source), any other pixel blends. */
typedef enum { TILE_CLEAR, TILE_OPAQUE, TILE_BLEND } tile_kind_t;

static tile_kind_t tile_kind(uint32_t s, rmgui_draw_mode_t mode)
{
    if (s == 0)
        return TILE_CLEAR;
    return mode == RMGUI_DRAW_MODE_OVER && premul_alpha(s) == 255 ? TILE_OPAQUE : TILE_BLEND;
}

static uint64_t pair_load(const uint8_t *px)
{
    uint64_t value;
    memcpy(&value, px, sizeof value);
    return value;
}

/* The end of the run of `kind` pixels of row[begin, end); pixel begin is
 * of `kind`. */
static int tile_run_end(const uint8_t *row, int begin, int end, tile_kind_t kind,
                        rmgui_draw_mode_t mode)
{
    static const uint8_t OPAQUE_PAIR[8] = {0, 0, 0, 255, 0, 0, 0, 255};
    uint64_t alpha;
    int x = begin + 1;
    memcpy(&alpha, OPAQUE_PAIR, sizeof alpha);
    if (kind == TILE_CLEAR) {
        while (x + 2 <= end && pair_load(row + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL) == 0)
            x += 2;
    } else if (kind == TILE_OPAQUE) {
        while (x + 4 <= end &&
               (pair_load(row + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL) &
                pair_load(row + (size_t)(x + 2) * RMGUI_FB_BYTES_PER_PIXEL) & alpha) == alpha)
            x += 4;
        while (x + 2 <= end &&
               (pair_load(row + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL) & alpha) == alpha)
            x += 2;
    }
    while (x < end && tile_kind(pixel_load(row + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL), mode) == kind)
        ++x;
    return x;
}

/* Composites the `count` premultiplied pixels at src, all of `kind` (not
 * TILE_CLEAR), onto dst in `mode`. */
static void tile_paint(uint8_t *dst, const uint8_t *src, int count, tile_kind_t kind,
                       rmgui_draw_mode_t mode)
{
    if (kind == TILE_OPAQUE) {
        memmove(dst, src, (size_t)count * RMGUI_FB_BYTES_PER_PIXEL);
        return;
    }
    for (int i = 0; i < count; ++i) {
        size_t at = (size_t)i * RMGUI_FB_BYTES_PER_PIXEL;
        uint32_t s = pixel_load(src + at), d = pixel_load(dst + at);
        pixel_store(dst + at, mode == RMGUI_DRAW_MODE_ADD ? premul_add(d, s) : premul_over(d, s));
    }
}

/* Paints the tile row's columns [begin, end) onto the destination row dst
 * of `width` pixels, whose pixel i takes column (first + i) mod period:
 * column c lands on every i = c - first + k * period inside [0, width).
 * Each run of one kind is classified once for all of its repeats. */
static void tile_columns(uint8_t *dst, const uint8_t *src, int period, int first, int width,
                         int begin, int end, rmgui_draw_mode_t mode)
{
    for (int c0 = begin; c0 < end;) {
        tile_kind_t kind =
            tile_kind(pixel_load(src + (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL), mode);
        int c1 = tile_run_end(src, c0, end, kind, mode);
        for (int64_t base = -(int64_t)first; kind != TILE_CLEAR && base < width;
             base += period) {
            int64_t lo = base + c0 > 0 ? base + c0 : 0;
            int64_t hi = base + c1 < width ? base + c1 : width;
            if (lo < hi)
                tile_paint(dst + (size_t)lo * RMGUI_FB_BYTES_PER_PIXEL,
                           src + (size_t)(lo - base) * RMGUI_FB_BYTES_PER_PIXEL, (int)(hi - lo),
                           kind, mode);
        }
        c0 = c1;
    }
}

void rmgui__backdrop_tile_clipped(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    rmgui_draw_mode_t mode)
{
    int x0, x1, y0, y1;
    if (tile == NULL || tile == fb || tile->pixels == NULL || tile->width <= 0 ||
        tile->height <= 0 || (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) ||
        !clip_to_fb(fb, rmgui_rect_intersect(rect, clip), &x0, &x1, &y0, &y1))
        return;
    int period = tile->width;
    int width = x1 - x0;
    int first = (int)floor_mod((int64_t)x0 - rect.x + offset_x, period);
    for (int y = y0; y < y1; ++y) {
        int64_t ty = floor_mod((int64_t)y - rect.y + offset_y, tile->height);
        const uint8_t *src = row_at(tile, (int)ty);
        uint8_t *dst = row_at(fb, y) + (size_t)x0 * RMGUI_FB_BYTES_PER_PIXEL;
        if (width >= period) {
            tile_columns(dst, src, period, first, width, 0, period, mode);
        } else if ((int64_t)first + width <= period) {
            tile_columns(dst, src, period, first, width, first, first + width, mode);
        } else {
            tile_columns(dst, src, period, first, width, first, period, mode);
            tile_columns(dst, src, period, first, width, 0,
                         (int)((int64_t)first + width - period), mode);
        }
    }
}

void rmgui__backdrop_tile_shaped_clipped(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_t *shape, rmgui_draw_mode_t mode)
{
    int x0, x1, y0, y1;
    if (tile == NULL || tile == fb || tile->pixels == NULL || tile->width <= 0 ||
        tile->height <= 0 || shape == NULL || shape->coverage == NULL || shape->width <= 0 ||
        shape->height <= 0 || (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) ||
        !clip_to_fb(fb, rmgui_rect_intersect(rect, clip), &x0, &x1, &y0, &y1))
        return;
    int first = (int)floor_mod((int64_t)x0 - rect.x + offset_x, tile->width);
    mask_axis_t first_mask_col = mask_axis_start(shape->width, rect.w, (int64_t)x0 - rect.x);
    mask_axis_t mask_rows = mask_axis_start(shape->height, rect.h, (int64_t)y0 - rect.y);
    for (int y = y0; y < y1; ++y) {
        int64_t ty = floor_mod((int64_t)y - rect.y + offset_y, tile->height);
        const uint8_t *src = row_at(tile, (int)ty);
        uint8_t *dst = row_at(fb, y) + (size_t)x0 * RMGUI_FB_BYTES_PER_PIXEL;
        const uint8_t *mask_row = shape->coverage +
            (size_t)mask_axis_next(&mask_rows) * (size_t)shape->width;
        mask_axis_t mask_cols = first_mask_col;
        int tx = first;
        for (int x = x0; x < x1; ++x, dst += RMGUI_FB_BYTES_PER_PIXEL) {
            unsigned coverage = mask_row[mask_axis_next(&mask_cols)];
            uint32_t s = pixel_load(src + (size_t)tx * RMGUI_FB_BYTES_PER_PIXEL);
            if (++tx == tile->width)
                tx = 0;
            if (coverage == 0 || s == 0)
                continue;
            s = premul_scale(s, coverage);
            pixel_store(dst, mode == RMGUI_DRAW_MODE_ADD ? premul_add(pixel_load(dst), s)
                                                         : premul_over(pixel_load(dst), s));
        }
    }
}

void rmgui_backdrop_tile(rmgui_fb_t *fb, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y, rmgui_draw_mode_t mode)
{
    rmgui_rect_t clip = {0, 0, fb ? fb->width : 0, fb ? fb->height : 0};
    rmgui__backdrop_tile_clipped(fb, rect, clip, tile, offset_x, offset_y, mode);
}

void rmgui_backdrop_tile_shaped(rmgui_fb_t *fb, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_t *shape, rmgui_draw_mode_t mode)
{
    rmgui_rect_t clip = {0, 0, fb ? fb->width : 0, fb ? fb->height : 0};
    rmgui__backdrop_tile_shaped_clipped(fb, rect, clip, tile, offset_x,
        offset_y, shape, mode);
}

int rmgui__backdrop_nine_pieces(rmgui_rect_t rect, const rmgui_mask_nine_t *shape,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    rmgui__backdrop_piece_t out[9])
{
    int n = 0, i;
    if (shape == NULL || tile == NULL || tile->width <= 0 || tile->height <= 0 ||
        shape->left < 0 || shape->top < 0 || shape->right < 0 || shape->bottom < 0 ||
        (int64_t)shape->left + shape->right > rect.w ||
        (int64_t)shape->top + shape->bottom > rect.h)
        return 0;
    int mid_w = rect.w - shape->left - shape->right;
    int mid_h = rect.h - shape->top - shape->bottom;
    int x1 = rect.x + shape->left, x2 = x1 + mid_w;
    int y1 = rect.y + shape->top, y2 = y1 + mid_h;
    const rmgui_rect_t rects[9] = {
        {x1, y1, mid_w, mid_h},
        {rect.x, rect.y, shape->left, shape->top}, {x2, rect.y, shape->right, shape->top},
        {rect.x, y2, shape->left, shape->bottom}, {x2, y2, shape->right, shape->bottom},
        {x1, rect.y, mid_w, shape->top}, {x1, y2, mid_w, shape->bottom},
        {rect.x, y1, shape->left, mid_h}, {x2, y1, shape->right, mid_h}
    };
    for (i = 0; i < 9; ++i) {
        const rmgui_mask_t *mask = i == 0 ? NULL :
            i <= 4 ? &shape->corner[i - 1] : &shape->edge[i - 5];
        if (rects[i].w <= 0 || rects[i].h <= 0 ||
            (mask != NULL && (mask->coverage == NULL || mask->width <= 0 || mask->height <= 0)))
            continue;
        out[n].rect = rects[i];
        out[n].shape = mask;
        out[n].offset_x = (int)floor_mod((int64_t)offset_x + rects[i].x - rect.x, tile->width);
        out[n].offset_y = (int)floor_mod((int64_t)offset_y + rects[i].y - rect.y, tile->height);
        ++n;
    }
    return n;
}

void rmgui_backdrop_tile_nine(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_nine_t *shape, rmgui_draw_mode_t mode)
{
    rmgui__backdrop_piece_t pieces[9];
    int n = rmgui__backdrop_nine_pieces(rect, shape, tile, offset_x, offset_y, pieces), i;
    for (i = 0; i < n; ++i) {
        if (pieces[i].shape == NULL)
            rmgui__backdrop_tile_clipped(fb, pieces[i].rect, clip, tile,
                pieces[i].offset_x, pieces[i].offset_y, mode);
        else
            rmgui__backdrop_tile_shaped_clipped(fb, pieces[i].rect, clip, tile,
                pieces[i].offset_x, pieces[i].offset_y, pieces[i].shape, mode);
    }
}
