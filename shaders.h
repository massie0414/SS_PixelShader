/*
** shaders.h - ピクセルシェーダー集
**
** 1 関数 = 1 シェーダー。補間済みの属性(in)とユニフォーム(u)から、そのピクセルの色を返す。
** ラスタライザの内側ループにインライン展開されるので、関数呼び出しのコストはない。
**
** 注意: SH-2 の除算器はラスタライザが透視補正に使用中なので、この中で割り算をしないこと
**       (参照表かシフトを使う)。
*/
#ifndef SHADERS_H
# define SHADERS_H

# include "pixel_shader.h"

# define SHADER             static __jo_force_inline jo_color

/* ---- 組み込み関数に相当するもの -------------------------------------------------- */

static __jo_force_inline int    clamp_int(const int x, const int low, const int high)
{
    return (x < low ? low : (x > high ? high : x));
}

/* 1 / |v| (Q12)。v は Q11 */
static __jo_force_inline int    inverse_length(const int x, const int y, const int z)
{
    const int                   i = (x * x + y * y + z * z) >> (2 * PS_SHIFT - 8);

    return (g_inv_length[i < INV_LENGTH_SIZE ? i : INV_LENGTH_SIZE - 1]);
}

/* cos (Q10) から鏡面反射の強さ (0..31) */
static __jo_force_inline int    specular_power(const int n_dot_h)
{
    return (n_dot_h <= 0 ? 0 : g_specular[n_dot_h < SPECULAR_SIZE ? n_dot_h : SPECULAR_SIZE - 1]);
}

/* 環境光 + 拡散光 (Q8)。n_dot_l は Q8 */
static __jo_force_inline int    ambient_diffuse(const int n_dot_l)
{
    return (n_dot_l <= 0 ? 48 : 48 + ((n_dot_l * 208) >> 8));
}

/* テクセル x 拡散光 (Q8) + 鏡面反射 (0..31) */
static __jo_force_inline jo_color   combine(const jo_color texel, const int diffuse, const int specular)
{
    int                             r = ((JO_COLOR_SATURN_GET_R(texel) * diffuse) >> 8) + specular;
    int                             g = ((JO_COLOR_SATURN_GET_G(texel) * diffuse) >> 8) + specular;
    int                             b = ((JO_COLOR_SATURN_GET_B(texel) * diffuse) >> 8) + specular;

    if (r > 31) r = 31;
    if (g > 31) g = 31;
    if (b > 31) b = 31;
    return (JO_COLOR_SATURN_RGB(r, g, b));
}

/* ---- ピクセルシェーダー ---------------------------------------------------------- */

/* 1. 頂点カラーの補間結果をそのまま出力する */
SHADER  ps_vertex_color(const ps_input * const in, const ps_uniforms * const u)
{
    JO_UNUSED_ARG(u);
    return (JO_COLOR_SATURN_RGB(clamp_int((in->r * 31) >> PS_SHIFT, 0, 31),
                                clamp_int((in->g * 31) >> PS_SHIFT, 0, 31),
                                clamp_int((in->b * 31) >> PS_SHIFT, 0, 31)));
}

/* 2. テクスチャのみ */
SHADER  ps_texture(const ps_input * const in, const ps_uniforms * const u)
{
    return (u->albedo[TEX_INDEX(in->u, in->v)]);
}

/* 3. グーロー: 頂点で計算済みの光 (r = 拡散光, g = 鏡面反射) を補間して使う。4 との比較用 */
SHADER  ps_gouraud(const ps_input * const in, const ps_uniforms * const u)
{
    return (combine(u->albedo[TEX_INDEX(in->u, in->v)],
                    clamp_int(in->r >> (PS_SHIFT - 8), 0, 256),
                    clamp_int((in->g * 31) >> PS_SHIFT, 0, 31)));
}

/* 4. フォン: 補間した法線を正規化し、ピクセルごとに光を計算する (Blinn-Phong) */
SHADER  ps_phong(const ps_input * const in, const ps_uniforms * const u)
{
    const int   inv = inverse_length(in->nx, in->ny, in->nz);
    const int   l = in->nx * u->lx + in->ny * u->ly + in->nz * u->lz;   /* Q25 */
    const int   h = in->nx * u->hx + in->ny * u->hy + in->nz * u->hz;   /* Q25 */
    const int   n_dot_l = ((l >> 12) * inv) >> 17;                      /* Q8 */
    const int   n_dot_h = ((h >> 12) * inv) >> 15;                      /* Q10 */

    return (combine(u->albedo[TEX_INDEX(in->u, in->v)],
                    ambient_diffuse(n_dot_l),
                    n_dot_l > 0 ? specular_power(n_dot_h) : 0));
}

/* 5. 法線マップ: 法線をテクスチャから読み、接空間の光源方向との内積を取る */
SHADER  ps_normal_map(const ps_input * const in, const ps_uniforms * const u)
{
    const int           i = TEX_INDEX(in->u, in->v);
    const normal_texel  *n = &u->normal_map[i];
    const int           inv = inverse_length(in->hx, in->hy, in->hz);
    const int           n_dot_l = (n->x * in->lx + n->y * in->ly + n->z * in->lz) >> 10;    /* Q18 -> Q8 */
    const int           h = n->x * in->hx + n->y * in->hy + n->z * in->hz;                  /* Q18 */
    const int           n_dot_h = ((h >> 6) * inv) >> 14;                                   /* Q10 */

    return (combine(u->albedo[i],
                    ambient_diffuse(n_dot_l),
                    n_dot_l > 0 ? specular_power(n_dot_h) : 0));
}

/* 6. トゥーン: 光を 3 段階に区切り、輪郭(法線が横を向く場所)を暗くする */
SHADER  ps_toon(const ps_input * const in, const ps_uniforms * const u)
{
    const int   inv = inverse_length(in->nx, in->ny, in->nz);
    const int   l = in->nx * u->lx + in->ny * u->ly + in->nz * u->lz;
    const int   h = in->nx * u->hx + in->ny * u->hy + in->nz * u->hz;
    const int   n_dot_l = ((l >> 12) * inv) >> 17;                      /* Q8 */
    const int   n_dot_h = ((h >> 12) * inv) >> 15;                      /* Q10 */
    const int   facing = (-in->nz * inv) >> 15;                         /* Q8: 視点は -Z 側 */

    if (facing < 90)
        return (JO_COLOR_SATURN_RGB(3, 1, 4));
    if (n_dot_h > 1000)
        return (JO_COLOR_SATURN_RGB(31, 31, 28));
    if (n_dot_l > 160)
        return (JO_COLOR_SATURN_RGB(31, 18, 5));
    if (n_dot_l > 60)
        return (JO_COLOR_SATURN_RGB(23, 10, 4));
    return (JO_COLOR_SATURN_RGB(12, 4, 6));
}

/* 7. プラズマ: テクスチャを使わず、UV と時間だけから模様を作る */
SHADER  ps_plasma(const ps_input * const in, const ps_uniforms * const u)
{
    const int   x = in->u >> (UV_SHIFT - 8);
    const int   y = in->v >> (UV_SHIFT - 8);
    const int   t = u->time;
    const int   wave = g_sin8[(x + t * 2) & 255]
                     + g_sin8[(y * 2 - t * 3) & 255]
                     + g_sin8[(x + y + t) & 255];

    return (g_plasma_palette[(wave + t) & 255]);
}

#endif /* !SHADERS_H */
