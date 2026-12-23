/*
** textures.c - レンガのテクスチャ、その法線マップ、シェーダー用の参照表を作る
*/
#include "pixel_shader.h"

#define BRICK_WIDTH         (32)
#define BRICK_HEIGHT        (16)

jo_color                    g_albedo[TEX_SIZE * TEX_SIZE];
normal_texel                g_normal_map[TEX_SIZE * TEX_SIZE];
unsigned short              g_inv_length[INV_LENGTH_SIZE];
unsigned char               g_specular[SPECULAR_SIZE];
signed char                 g_sin8[256];
jo_color                    g_plasma_palette[256];

static unsigned char        height_map[TEX_SIZE * TEX_SIZE];

static int                  noise(void)
{
    static unsigned int     seed = 12345;

    seed = seed * 1103515245 + 12345;
    return ((seed >> 16) & 0x7FFF);
}

static int                  height_at(const int x, const int y)
{
    return (height_map[((y & TEX_MASK) << TEX_SHIFT) | (x & TEX_MASK)]);
}

static void                 make_bricks(void)
{
    static const signed char tint[8] = {0, 3, -3, 1, -2, 2, -1, 4};
    int                     x, y, row, bx, by, edge, shade, i;

    for (y = 0; y < TEX_SIZE; ++y)
        for (x = 0; x < TEX_SIZE; ++x)
        {
            i = (y << TEX_SHIFT) | x;
            row = y / BRICK_HEIGHT;
            /* 1 段ごとに半分ずらす */
            bx = (x + (row & 1) * (BRICK_WIDTH / 2)) & TEX_MASK;
            by = y % BRICK_HEIGHT;
            shade = tint[(row * 2 + bx / BRICK_WIDTH) & 7] + noise() % 3;
            bx %= BRICK_WIDTH;
            /* レンガの端からの距離 */
            edge = JO_MIN(JO_MIN(bx, BRICK_WIDTH - 1 - bx), JO_MIN(by, BRICK_HEIGHT - 1 - by));
            if (edge < 1)
            {
                g_albedo[i] = JO_COLOR_SATURN_RGB(17 + shade / 2, 17 + shade / 2, 16 + shade / 2);
                height_map[i] = 0;
            }
            else
            {
                g_albedo[i] = JO_COLOR_SATURN_RGB(23 + shade, 11 + shade, 7 + shade / 2);
                height_map[i] = JO_MIN(edge, 3) * 4 + noise() % 2;
            }
        }
}

/* 高さの差から法線を求める */
static void                 make_normal_map(void)
{
    int                     x, y, nx, ny;
    const int               nz = 48;
    jo_fixed                length;
    normal_texel            *n;

    for (y = 0; y < TEX_SIZE; ++y)
        for (x = 0; x < TEX_SIZE; ++x)
        {
            n = &g_normal_map[(y << TEX_SHIFT) | x];
            nx = (height_at(x - 1, y) - height_at(x + 1, y)) * 4;
            ny = (height_at(x, y - 1) - height_at(x, y + 1)) * 4;
            length = jo_fixed_sqrt(jo_int2fixed(nx * nx + ny * ny + nz * nz));
            n->x = (signed char)jo_fixed_div(nx * 127, length);
            n->y = (signed char)jo_fixed_div(ny * 127, length);
            n->z = (signed char)jo_fixed_div(nz * 127, length);
        }
}

static void                 make_tables(void)
{
    int                     i, k, value;
    jo_fixed                x;

    g_inv_length[0] = 0xFFFF;
    for (i = 1; i < INV_LENGTH_SIZE; ++i)
    {
        /* 4096 / sqrt(i / 256) = 65536 / sqrt(i) */
        value = jo_fixed_div(65536, jo_fixed_sqrt(jo_int2fixed(i)));
        g_inv_length[i] = JO_MIN(value, 0xFFFF);
    }
    for (i = 0; i < SPECULAR_SIZE; ++i)
    {
        x = i * (JO_FIXED_1 / SPECULAR_SIZE);
        for (k = 0; k < 5; ++k)         /* x^32 */
            x = jo_fixed_mult(x, x);
        g_specular[i] = (x * 31) >> 16;
    }
    for (i = 0; i < 256; ++i)
    {
        g_sin8[i] = (jo_sin_angle((jo_angle)(i * 256)) * 63) >> 16;
        g_plasma_palette[i] = JO_COLOR_SATURN_RGB(
            16 + ((jo_sin_angle((jo_angle)(i * 256)) * 15) >> 16),
            16 + ((jo_sin_angle((jo_angle)(i * 256 + 21845)) * 15) >> 16),
            16 + ((jo_sin_angle((jo_angle)(i * 256 + 43690)) * 15) >> 16));
    }
}

void                        textures_init(void)
{
    make_bricks();
    make_normal_map();
    make_tables();
}
