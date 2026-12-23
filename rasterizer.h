/*
** rasterizer.h - 三角形ラスタライザ
**
** 三角形の内側の各ピクセル(中心で判定)について属性を補間し、ピクセルシェーダーを呼ぶ。
** シェーダーと使用属性を定数で渡して強制インライン展開するので、シェーダーごとに専用の
** 内側ループが生成される (C++ のテンプレートと同じ考え方)。
**
**  - UV はピクセルごとに 1/w で割って透視補正する (除算器を次のピクセル用に先行起動)
**  - その他の属性は画面上で線形補間 (GLSL の noperspective 相当)
**  - 2 つの SH-2 が偶数行と奇数行を分担する (field = 0 / 1)
**  - Z バッファはない。裏面を捨てれば重ならない凸形状だけを描く前提
*/
#ifndef RASTERIZER_H
# define RASTERIZER_H

# include "pixel_shader.h"

/* (a * b - c * d) / area */
static __jo_force_inline int    gradient(const int a, const jo_fixed b, const int c, const jo_fixed d, const jo_fixed area)
{
    const long long             n = (long long)a * b - (long long)c * d;

    JO_SH2_DVSR = area;
    JO_SH2_DVDNTH = (int)(n >> 32);
    JO_SH2_DVDNTL = (int)n;
    return (JO_SH2_DVDNTL);
}

/* w = 1 / q の計算開始 (39 サイクル。その間 CPU は別の計算ができる)。結果は Q16 */
static __jo_force_inline void   reciprocal_start(const int q)
{
    JO_SH2_DVSR = q;
    JO_SH2_DVDNTH = 1 << (36 - 32);
    JO_SH2_DVDNTL = 0;
}

static __jo_force_inline int    reciprocal_result(void)
{
    return (JO_SH2_DVDNTL);
}

/* 中心が x 以上にある最初のピクセル */
static __jo_force_inline int    first_pixel(const jo_fixed x)
{
    return ((x + 0x7FFF) >> 16);
}

static __jo_force_inline void   rasterize_triangle(const vs_output *v0, const vs_output *v1, const vs_output *v2,
                                                   jo_color * const target, const int field,
                                                   const ps_uniforms * const uniforms,
                                                   const unsigned int use, const pixel_shader shader)
{
    const vs_output             *swap;
    jo_fixed                    dx1, dy1, dx2, dy2, area;
    jo_fixed                    slope_long, slope_top, slope_bottom;
    int                         y, y_end;

    /* 裏面カリング (画面上の符号付き面積 x 2) */
    dx1 = v1->x - v0->x;
    dy1 = v1->y - v0->y;
    dx2 = v2->x - v0->x;
    dy2 = v2->y - v0->y;
    if ((long long)dx1 * dy2 - (long long)dx2 * dy1 >= 0)
        return;

    /* 頂点を上から v0, v1, v2 の順に並べる */
    if (v1->y < v0->y) { swap = v0; v0 = v1; v1 = swap; }
    if (v2->y < v1->y) { swap = v1; v1 = v2; v2 = swap; }
    if (v1->y < v0->y) { swap = v0; v0 = v1; v1 = swap; }

    y = first_pixel(v0->y);
    y_end = first_pixel(v2->y);
    if (y < 0)
        y = 0;
    if (y_end > RT_HEIGHT)
        y_end = RT_HEIGHT;
    if ((y & 1) != field)
        ++y;
    if (y >= y_end)
        return;

    dx1 = v1->x - v0->x;
    dy1 = v1->y - v0->y;
    dx2 = v2->x - v0->x;
    dy2 = v2->y - v0->y;
    area = (jo_fixed)(((long long)dx1 * dy2 - (long long)dx2 * dy1) >> 16);

    /* 各属性の画面上の勾配 (1 ピクセル右 / 下へ進んだときの変化量)。
    ** 1/2 ピクセル未満の三角形は勾配が桁あふれするので単色とする */
    const bool                  flat = JO_ABS(area) < JO_FIXED_1;
# define SETUP(FLAG, NAME) \
    int NAME##_dx = 0, NAME##_dy = 0; \
    if ((use & (FLAG)) && !flat) \
    { \
        NAME##_dx = gradient(v1->NAME - v0->NAME, dy2, v2->NAME - v0->NAME, dy1, area); \
        NAME##_dy = gradient(v2->NAME - v0->NAME, dx1, v1->NAME - v0->NAME, dx2, area); \
    }
    SETUP(USE_UV, q)
    SETUP(USE_UV, uq)
    SETUP(USE_UV, vq)
    FOR_EACH_VARYING(SETUP)
# undef SETUP

    /* 辺の傾き。隣の三角形と同じ頂点順で計算するので、共有する辺に隙間ができない */
    slope_long = jo_fixed_div(dx2, dy2);
    slope_top = dy1 > 0 ? jo_fixed_div(dx1, dy1) : 0;
    slope_bottom = v2->y > v1->y ? jo_fixed_div(v2->x - v1->x, v2->y - v1->y) : 0;

    for (; y < y_end; y += 2)
    {
        const jo_fixed          yc = jo_int2fixed(y) + JO_FIXED_1 / 2;
        const jo_fixed          x_long = v0->x + jo_fixed_mult(slope_long, yc - v0->y);
        const jo_fixed          x_short = yc < v1->y ? v0->x + jo_fixed_mult(slope_top, yc - v0->y)
                                                    : v1->x + jo_fixed_mult(slope_bottom, yc - v1->y);
        int                     x = first_pixel(area > 0 ? x_long : x_short);
        int                     x_end = first_pixel(area > 0 ? x_short : x_long);

        if (x < 0)
            x = 0;
        if (x_end > RT_WIDTH)
            x_end = RT_WIDTH;
        if (x >= x_end)
            continue;

        /* 行の先頭ピクセルの属性 */
        const jo_fixed          px = jo_int2fixed(x) + JO_FIXED_1 / 2 - v0->x;
        const jo_fixed          py = yc - v0->y;
# define ROW_START(FLAG, NAME) \
        int NAME = 0; \
        if (use & (FLAG)) \
            NAME = v0->NAME + jo_fixed_mult(NAME##_dx, px) + jo_fixed_mult(NAME##_dy, py);
        ROW_START(USE_UV, q)
        ROW_START(USE_UV, uq)
        ROW_START(USE_UV, vq)
        FOR_EACH_VARYING(ROW_START)
# undef ROW_START

        jo_color                *out = target + y * RT_WIDTH + x;
        jo_color * const        out_end = out + (x_end - x);

        if (use & USE_UV)
            reciprocal_start(q);
        do
        {
            ps_input            in;

            if (use & USE_UV)
            {
                const int       w = reciprocal_result();

                q += q_dx;
                reciprocal_start(q);
                in.u = jo_fixed_mult(uq, w);
                in.v = jo_fixed_mult(vq, w);
                uq += uq_dx;
                vq += vq_dx;
            }
# define INTERPOLATE(FLAG, NAME) \
            if (use & (FLAG)) \
            { \
                in.NAME = NAME >> (VARYING_SHIFT - PS_SHIFT); \
                NAME += NAME##_dx; \
            }
            FOR_EACH_VARYING(INTERPOLATE)
# undef INTERPOLATE

            *out = shader(&in, uniforms);
        }
        while (++out < out_end);
    }
}

#endif /* !RASTERIZER_H */
