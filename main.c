/*
** セガサターン用 ソフトウェア・ピクセルシェーダーのサンプル (Jo Engine)
**
** VDP1 はテクスチャ付き四角形しか描けないので、SH-2 で 128 x 96 の画像を描き、
** それを 1 枚のスプライトとして VDP1 で 2 倍に拡大して表示する。
**
**   A / C       シェーダーの切り替え
**   B           形状の切り替え
**   十字キー    光源の向き
**   X           回転の停止 / 再開
**   Y           使用 CPU 数の切り替え (1 / 2)
**
** 何も押さなければ、シェーダーが数秒ごとに自動で切り替わる。
*/
#include "pixel_shader.h"
#include "rasterizer.h"
#include "shaders.h"

#define CAMERA_DISTANCE     (JO_FLOAT_TO_FIXED(3.2))
#define FOCAL_LENGTH        (134)       /* ピクセル */
#define AUTO_DEMO_TICKS     (5000)      /* ミリ秒 */

/* ---- 1 フレーム分の描画状態 (マスターが書き、両方の CPU が読む) -------------------- */

static vs_output            g_vs_out[MAX_VERTICES];
static ps_uniforms          g_uniforms;
static const mesh           *g_mesh;
static jo_color             *g_target;

/* ---- シェーダーの登録 --------------------------------------------------------- */

/* シェーダーごとに専用のラスタライザを生成する。field: 0 = 偶数行, 1 = 奇数行 */
#define DEFINE_PASS(SHADER_NAME, USE) \
static void                 draw_##SHADER_NAME(const int field) \
{ \
    const mesh * const      m = g_mesh; \
    int                     i; \
\
    for (i = 0; i < m->triangle_count; ++i) \
        rasterize_triangle(&g_vs_out[m->triangles[i][0]], &g_vs_out[m->triangles[i][1]], \
                           &g_vs_out[m->triangles[i][2]], g_target, field, &g_uniforms, (USE), SHADER_NAME); \
}

#define USE_vertex_color    (USE_COLOR)
#define USE_texture         (USE_UV)
#define USE_gouraud         (USE_UV | USE_COLOR)
#define USE_phong           (USE_UV | USE_NORMAL)
#define USE_normal_map      (USE_UV | USE_TANGENT_LIGHT)
#define USE_toon            (USE_NORMAL)
#define USE_plasma          (USE_UV)

DEFINE_PASS(ps_vertex_color, USE_vertex_color)
DEFINE_PASS(ps_texture, USE_texture)
DEFINE_PASS(ps_gouraud, USE_gouraud)
DEFINE_PASS(ps_phong, USE_phong)
DEFINE_PASS(ps_normal_map, USE_normal_map)
DEFINE_PASS(ps_toon, USE_toon)
DEFINE_PASS(ps_plasma, USE_plasma)

typedef struct
{
    const char              *name;
    unsigned int            use;                /* 頂点シェーダーが出力する属性 */
    bool                    vertex_lighting;    /* 頂点カラーの代わりに光を計算する */
    void                    (*draw)(const int field);
}                           shader_pass;

static const shader_pass    g_passes[] =
{
    {"VERTEX COLOR", USE_vertex_color, false, draw_ps_vertex_color},
    {"TEXTURE", USE_texture, false, draw_ps_texture},
    {"GOURAUD (PER VERTEX)", USE_gouraud, true, draw_ps_gouraud},
    {"PHONG (PER PIXEL)", USE_phong, false, draw_ps_phong},
    {"NORMAL MAP", USE_normal_map, false, draw_ps_normal_map},
    {"TOON", USE_toon, false, draw_ps_toon},
    {"PLASMA", USE_plasma, false, draw_ps_plasma}
};
#define PASS_COUNT          ((int)(sizeof(g_passes) / sizeof(g_passes[0])))

/* ---- アプリケーションの状態 ----------------------------------------------------- */

/* 表示中の画像を書き換えないように 2 枚を交互に使う */
static jo_software_renderer_gfx *g_surfaces[2];
static int                  g_back = 0;

static int                  g_pass_index = 0;
static int                  g_mesh_index = MESH_SPHERE;
static bool                 g_rotate = true;
static bool                 g_dual_cpu = true;
static bool                 g_auto_demo = true;
static int                  g_light_yaw = -40;      /* 度 */
static int                  g_light_pitch = 35;
static int                  g_time = 0;
static int                  g_angle = 0;
static unsigned int         g_demo_start = 0;

/* ---- 頂点シェーダー ------------------------------------------------------------ */

static void                 rotate_to_view(const jo_fixed m[3][3], const jo_fixed in[3], jo_fixed out[3])
{
    out[0] = jo_fixed_dot(m[0], in);
    out[1] = jo_fixed_dot(m[1], in);
    out[2] = jo_fixed_dot(m[2], in);
}

/* 転置行列 (= 逆回転) を掛ける */
static void                 rotate_to_object(const jo_fixed m[3][3], const jo_fixed in[3], jo_fixed out[3])
{
    int                     i;

    for (i = 0; i < 3; ++i)
        out[i] = jo_fixed_mult(m[0][i], in[0]) + jo_fixed_mult(m[1][i], in[1]) + jo_fixed_mult(m[2][i], in[2]);
}

static void                 make_rotation(jo_fixed m[3][3])
{
    jo_fixed                sy, cy, sp, cp;

    if (g_mesh_index == MESH_TRIANGLE)
    {
        /* 三角形は裏返らないように左右へ揺らす */
        jo_sincos_angle((jo_angle)(jo_sin_angle((jo_angle)g_angle) / 9), &sy, &cy);
        jo_sincos_angle((jo_angle)(jo_cos_angle((jo_angle)g_angle) / 18), &sp, &cp);
    }
    else
    {
        jo_sincos_angle((jo_angle)g_angle, &sy, &cy);
        jo_sincos_angle(JO_DEG_TO_ANGLE(25), &sp, &cp);
    }
    /* X 軸回転 x Y 軸回転 */
    m[0][0] = cy;
    m[0][1] = 0;
    m[0][2] = sy;
    m[1][0] = jo_fixed_mult(sp, sy);
    m[1][1] = cp;
    m[1][2] = -jo_fixed_mult(sp, cy);
    m[2][0] = -jo_fixed_mult(cp, sy);
    m[2][1] = sp;
    m[2][2] = jo_fixed_mult(cp, cy);
}

static __jo_force_inline int    to_varying(const jo_fixed x)
{
    return (x * (1 << (VARYING_SHIFT - 16)));
}

static void                 run_vertex_shader(const shader_pass * const pass)
{
    jo_fixed                matrix[3][3];
    jo_fixed                light[3], half[3], light_obj[3], half_obj[3], p[3], n[3];
    jo_fixed                sin_yaw, cos_yaw, sin_pitch, cos_pitch, length, scale;
    const mesh_vertex       *v;
    vs_output               *o;
    int                     i;

    make_rotation(matrix);

    /* 平行光源。座標系は X: 右, Y: 下, Z: 奥 なので、手前は -Z */
    jo_sincos_angle(JO_DEG_TO_ANGLE(g_light_yaw), &sin_yaw, &cos_yaw);
    jo_sincos_angle(JO_DEG_TO_ANGLE(g_light_pitch), &sin_pitch, &cos_pitch);
    light[0] = jo_fixed_mult(sin_yaw, cos_pitch);
    light[1] = -sin_pitch;
    light[2] = -jo_fixed_mult(cos_yaw, cos_pitch);
    /* ハーフベクトル = normalize(光源方向 + 視点方向)。視点方向は (0, 0, -1) で一定とみなす */
    half[0] = light[0];
    half[1] = light[1];
    half[2] = light[2] - JO_FIXED_1;
    length = jo_fixed_sqrt(jo_fixed_dot(half, half));
    for (i = 0; i < 3; ++i)
        half[i] = jo_fixed_div(half[i], length);
    rotate_to_object(matrix, light, light_obj);
    rotate_to_object(matrix, half, half_obj);

    g_uniforms.lx = light[0] >> 2;
    g_uniforms.ly = light[1] >> 2;
    g_uniforms.lz = light[2] >> 2;
    g_uniforms.hx = half[0] >> 2;
    g_uniforms.hy = half[1] >> 2;
    g_uniforms.hz = half[2] >> 2;
    g_uniforms.time = g_time;
    g_uniforms.albedo = g_albedo;
    g_uniforms.normal_map = g_normal_map;

    for (i = 0; i < g_mesh->vertex_count; ++i)
    {
        v = &g_mesh->vertices[i];
        o = &g_vs_out[i];

        /* 座標変換と透視投影 */
        rotate_to_view(matrix, v->pos, p);
        scale = jo_fixed_div(JO_FIXED_1, p[2] + CAMERA_DISTANCE);       /* 1 / w (Q16) */
        o->x = jo_int2fixed(RT_WIDTH / 2) + jo_fixed_mult(p[0], scale * FOCAL_LENGTH);
        o->y = jo_int2fixed(RT_HEIGHT / 2) + jo_fixed_mult(p[1], scale * FOCAL_LENGTH);

        if (pass->use & USE_UV)
        {
            o->q = scale << (UV_SHIFT - 16);
            o->uq = jo_fixed_mult(v->u, o->q);
            o->vq = jo_fixed_mult(v->v, o->q);
        }
        if (pass->use & USE_NORMAL)
        {
            rotate_to_view(matrix, v->normal, n);
            o->nx = to_varying(n[0]);
            o->ny = to_varying(n[1]);
            o->nz = to_varying(n[2]);
        }
        if (pass->use & USE_TANGENT_LIGHT)
        {
            /* 光源の向きを、面に張り付いた座標系 (U 方向, V 方向, 法線) で表す */
            o->lx = to_varying(jo_fixed_dot(light_obj, v->tangent));
            o->ly = to_varying(jo_fixed_dot(light_obj, v->bitangent));
            o->lz = to_varying(jo_fixed_dot(light_obj, v->normal));
            o->hx = to_varying(jo_fixed_dot(half_obj, v->tangent));
            o->hy = to_varying(jo_fixed_dot(half_obj, v->bitangent));
            o->hz = to_varying(jo_fixed_dot(half_obj, v->normal));
        }
        if (pass->vertex_lighting)
        {
            /* グーロー用: ps_phong() と同じ式を頂点で計算する */
            const int       n_dot_l = jo_fixed_dot(light_obj, v->normal) >> 8;
            const int       n_dot_h = jo_fixed_dot(half_obj, v->normal) >> 6;

            o->r = ambient_diffuse(n_dot_l) << (VARYING_SHIFT - 8);
            o->g = (n_dot_l > 0 ? specular_power(n_dot_h) : 0) * ((1 << VARYING_SHIFT) / 31);
            o->b = 0;
        }
        else if (pass->use & USE_COLOR)
        {
            o->r = to_varying(v->color[0]);
            o->g = to_varying(v->color[1]);
            o->b = to_varying(v->color[2]);
        }
    }
}

/* ---- 描画 ------------------------------------------------------------------- */

/* 担当する行を消去してから描く。0 は VDP1 の透明色 */
static void                 draw_field(const int field)
{
    __jo_uint32_alias       *p;
    int                     x, y;

    for (y = field; y < RT_HEIGHT; y += 2)
    {
        p = (__jo_uint32_alias *)(g_target + y * RT_WIDTH);
        for (x = 0; x < RT_WIDTH / 2; ++x)
            p[x] = 0;
    }
    g_passes[g_pass_index].draw(field);
}

static void                 draw_odd_field_on_slave(void)
{
    draw_field(1);
}

static void                 print_status(const unsigned int render_ms)
{
    static unsigned int     last = 0;
    static int              frames = 0;
    static int              fps = 0;
    const unsigned int      now = jo_get_ticks();

    ++frames;
    if (now - last >= 1000)
    {
        fps = frames * 1000 / (int)(now - last);
        frames = 0;
        last = now;
    }
    jo_printf(1, 1, "PIXEL SHADER %d/%d: %-20s", g_pass_index + 1, PASS_COUNT, g_passes[g_pass_index].name);
    jo_printf(1, 2, "MESH: %-8s  LIGHT: %3d,%3d ", g_mesh->name, g_light_yaw, g_light_pitch);
    jo_printf(1, 25, "CPU:%d  DRAW:%3dms  FPS:%2d ", g_dual_cpu ? 2 : 1, (int)render_ms, fps);
    jo_printf(1, 26, "A/C:SHADER B:MESH X:STOP Y:CPU +:LIGHT");
}

static void                 update(void)
{
    if (jo_is_pad1_available())
    {
        const int           pass = g_pass_index;
        const int           mesh_index = g_mesh_index;
        bool                used = false;

        if (jo_is_pad1_key_down(JO_KEY_A))
            g_pass_index = (g_pass_index + 1) % PASS_COUNT;
        if (jo_is_pad1_key_down(JO_KEY_C))
            g_pass_index = (g_pass_index + PASS_COUNT - 1) % PASS_COUNT;
        if (jo_is_pad1_key_down(JO_KEY_B))
            g_mesh_index = (g_mesh_index + 1) % MESH_COUNT;
        if (jo_is_pad1_key_down(JO_KEY_X))
            { g_rotate = !g_rotate; used = true; }
        if (jo_is_pad1_key_down(JO_KEY_Y))
            { g_dual_cpu = !g_dual_cpu; used = true; }
        if (jo_is_pad1_key_pressed(JO_KEY_LEFT))
            { g_light_yaw = JO_MAX(g_light_yaw - 3, -80); used = true; }
        if (jo_is_pad1_key_pressed(JO_KEY_RIGHT))
            { g_light_yaw = JO_MIN(g_light_yaw + 3, 80); used = true; }
        if (jo_is_pad1_key_pressed(JO_KEY_UP))
            { g_light_pitch = JO_MIN(g_light_pitch + 3, 80); used = true; }
        if (jo_is_pad1_key_pressed(JO_KEY_DOWN))
            { g_light_pitch = JO_MAX(g_light_pitch - 3, -80); used = true; }
        if (used || pass != g_pass_index || mesh_index != g_mesh_index)
            g_auto_demo = false;
    }
    if (g_auto_demo && jo_get_ticks() - g_demo_start >= AUTO_DEMO_TICKS)
    {
        g_demo_start = jo_get_ticks();
        if (++g_pass_index == PASS_COUNT)
        {
            g_pass_index = 0;
            g_mesh_index = (g_mesh_index + 1) % MESH_COUNT;
        }
    }
    ++g_time;
    if (g_rotate)
        g_angle += 400;
}

static void                 frame(void)
{
    jo_software_renderer_gfx *surface = g_surfaces[g_back];
    unsigned int            start;

    update();
    g_mesh = &g_meshes[g_mesh_index];
    g_target = surface->color_buffer;

    start = jo_get_ticks();
    run_vertex_shader(&g_passes[g_pass_index]);
    if (g_dual_cpu)
    {
        /* スレーブは開始時にキャッシュを消去するので、上で書いた頂点データを正しく読める */
        jo_core_exec_on_slave(draw_odd_field_on_slave);
        draw_field(0);
        jo_core_wait_for_slave();
    }
    else
    {
        draw_field(0);
        draw_field(1);
    }
    print_status(jo_get_ticks() - start);

    /* 完成した画像を VRAM へ DMA 転送し、2 倍のスプライトとして表示する */
    jo_software_renderer_flush(surface);
    jo_sprite_change_sprite_scale_fixed(2 * JO_FIXED_1);
    jo_sprite_draw3D(surface->sprite_id, 0, 0, 500);
    jo_sprite_restore_sprite_scale();
    g_back ^= 1;
}

void                        jo_main(void)
{
    jo_core_init(JO_COLOR_SATURN_RGB(6, 9, 15));
    textures_init();
    meshes_init();
    g_surfaces[0] = jo_software_renderer_create_ex(RT_WIDTH, RT_HEIGHT, JO_SPRITE_SCREEN, false);
    g_surfaces[1] = jo_software_renderer_create_ex(RT_WIDTH, RT_HEIGHT, JO_SPRITE_SCREEN, false);
    if (g_surfaces[0] == JO_NULL || g_surfaces[1] == JO_NULL)
        return;
    jo_core_add_callback(frame);
    jo_core_run();
}
