/*
** mesh.c - 三角形・立方体・球のメッシュをプログラムで作る
*/
#include "pixel_shader.h"

#define SPHERE_SLICES       (12)
#define SPHERE_STACKS       (8)
#define SPHERE_VERTICES     ((SPHERE_SLICES + 1) * (SPHERE_STACKS + 1))
#define SPHERE_TRIANGLES    (SPHERE_SLICES * (SPHERE_STACKS - 1) * 2)

static mesh_vertex          triangle_vertices[3];
static unsigned char        triangle_triangles[1][3];
static mesh_vertex          cube_vertices[24];
static unsigned char        cube_triangles[12][3];
static mesh_vertex          sphere_vertices[SPHERE_VERTICES];
static unsigned char        sphere_triangles[SPHERE_TRIANGLES][3];

mesh                        g_meshes[MESH_COUNT] =
{
    {"TRIANGLE", triangle_vertices, 0, triangle_triangles, 0},
    {"CUBE", cube_vertices, 0, cube_triangles, 0},
    {"SPHERE", sphere_vertices, 0, sphere_triangles, 0}
};

static void                 set3(jo_fixed * const v, const jo_fixed x, const jo_fixed y, const jo_fixed z)
{
    v[0] = x;
    v[1] = y;
    v[2] = z;
}

/* 三角形を追加する。表が法線の側を向くように頂点の順番を直す */
static void                 add_triangle(mesh * const m, const int a, int b, int c)
{
    const mesh_vertex       *v = m->vertices;
    jo_fixed                e1[3], e2[3], n[3];
    unsigned char           *t;
    int                     i;

    for (i = 0; i < 3; ++i)
    {
        e1[i] = v[b].pos[i] - v[a].pos[i];
        e2[i] = v[c].pos[i] - v[a].pos[i];
    }
    n[0] = jo_fixed_mult(e1[1], e2[2]) - jo_fixed_mult(e1[2], e2[1]);
    n[1] = jo_fixed_mult(e1[2], e2[0]) - jo_fixed_mult(e1[0], e2[2]);
    n[2] = jo_fixed_mult(e1[0], e2[1]) - jo_fixed_mult(e1[1], e2[0]);
    if (jo_fixed_dot(n, v[a].normal) + jo_fixed_dot(n, v[b].normal) + jo_fixed_dot(n, v[c].normal) < 0)
    {
        i = b;
        b = c;
        c = i;
    }
    t = m->triangles[m->triangle_count++];
    t[0] = a;
    t[1] = b;
    t[2] = c;
}

/* 1 枚の三角形。法線を外側へ傾け、曲面のように見せる (内側にだけハイライトが出ることを確認できる) */
static void                 make_triangle(mesh * const m)
{
    static const jo_fixed   xy[3][2] = {{0, -65536}, {56756, 32768}, {-56756, 32768}};
    mesh_vertex             *v;
    jo_fixed                length;
    int                     i;

    /* |(1.2 x, 1.2 y, -1)| = sqrt(2.44) */
    length = jo_fixed_sqrt(JO_FLOAT_TO_FIXED(2.44));
    for (i = 0; i < 3; ++i)
    {
        v = &m->vertices[m->vertex_count++];
        set3(v->pos, xy[i][0], xy[i][1], 0);
        set3(v->normal,
             jo_fixed_div(jo_fixed_mult(xy[i][0], JO_FLOAT_TO_FIXED(1.2)), length),
             jo_fixed_div(jo_fixed_mult(xy[i][1], JO_FLOAT_TO_FIXED(1.2)), length),
             -jo_fixed_div(JO_FIXED_1, length));
        set3(v->tangent, JO_FIXED_1, 0, 0);
        set3(v->bitangent, 0, JO_FIXED_1, 0);
        v->u = (xy[i][0] + JO_FIXED_1) * 3 / 4;
        v->v = (xy[i][1] + JO_FIXED_1) * 3 / 4;
        set3(v->color, i == 0 ? JO_FIXED_1 : 0, i == 1 ? JO_FIXED_1 : 0, i == 2 ? JO_FIXED_1 : 0);
    }
    add_triangle(m, 0, 1, 2);
}

static void                 make_cube(mesh * const m)
{
    mesh_vertex             *v;
    int                     axis, axis_v, side, corner, i, su, sv, first;

    for (axis = 0; axis < 3; ++axis)
        for (side = -1; side <= 1; side += 2)
        {
            first = m->vertex_count;
            for (corner = 0; corner < 4; ++corner)
            {
                v = &m->vertices[m->vertex_count++];
                su = (corner & 1) ? 1 : -1;
                sv = (corner & 2) ? 1 : -1;
                set3(v->normal, 0, 0, 0);
                set3(v->tangent, 0, 0, 0);
                set3(v->bitangent, 0, 0, 0);
                v->normal[axis] = side * JO_FIXED_1;
                /* 側面では V を縦 (Y 軸) に合わせ、レンガが横に並ぶようにする */
                axis_v = axis == 1 ? 2 : 1;
                v->bitangent[axis_v] = JO_FIXED_1;
                v->tangent[3 - axis - axis_v] = JO_FIXED_1;
                for (i = 0; i < 3; ++i)
                {
                    v->pos[i] = (v->normal[i] + su * v->tangent[i] + sv * v->bitangent[i]) / 2;
                    v->color[i] = v->pos[i] + JO_FIXED_1 / 2;
                }
                v->u = su > 0 ? JO_FIXED_1 : 0;
                v->v = sv > 0 ? JO_FIXED_1 : 0;
            }
            add_triangle(m, first, first + 1, first + 3);
            add_triangle(m, first, first + 3, first + 2);
        }
}

static void                 make_sphere(mesh * const m)
{
    mesh_vertex             *v;
    jo_fixed                sin_t, cos_t, sin_p, cos_p;
    int                     stack, slice, i, first;

    for (stack = 0; stack <= SPHERE_STACKS; ++stack)
        for (slice = 0; slice <= SPHERE_SLICES; ++slice)
        {
            jo_sincos_angle((jo_angle)(stack * 32768 / SPHERE_STACKS), &sin_t, &cos_t);
            jo_sincos_angle((jo_angle)(slice * 65536 / SPHERE_SLICES), &sin_p, &cos_p);
            v = &m->vertices[m->vertex_count++];
            set3(v->pos, jo_fixed_mult(sin_t, cos_p), -cos_t, jo_fixed_mult(sin_t, sin_p));
            set3(v->normal, v->pos[0], v->pos[1], v->pos[2]);
            set3(v->tangent, -sin_p, 0, cos_p);
            set3(v->bitangent, jo_fixed_mult(cos_t, cos_p), sin_t, jo_fixed_mult(cos_t, sin_p));
            v->u = slice * 4 * JO_FIXED_1 / SPHERE_SLICES;
            v->v = stack * 2 * JO_FIXED_1 / SPHERE_STACKS;
            for (i = 0; i < 3; ++i)
                v->color[i] = (v->pos[i] + JO_FIXED_1) / 2;
        }
    for (stack = 0; stack < SPHERE_STACKS; ++stack)
        for (slice = 0; slice < SPHERE_SLICES; ++slice)
        {
            first = stack * (SPHERE_SLICES + 1) + slice;
            /* 極では四角形の片側が 1 点につぶれるので、三角形 1 枚だけにする */
            if (stack > 0)
                add_triangle(m, first, first + 1, first + SPHERE_SLICES + 2);
            if (stack < SPHERE_STACKS - 1)
                add_triangle(m, first, first + SPHERE_SLICES + 2, first + SPHERE_SLICES + 1);
        }
}

void                        meshes_init(void)
{
    make_triangle(&g_meshes[MESH_TRIANGLE]);
    make_cube(&g_meshes[MESH_CUBE]);
    make_sphere(&g_meshes[MESH_SPHERE]);
}
