/*
** pixel_shader.h - 「GPU」側の型定義
**
** セガサターンにはシェーダーがないため、SH-2 で次のパイプラインを再現する。
**
**   頂点シェーダー(main.c) -> ラスタライザ(rasterizer.h) -> ピクセルシェーダー(shaders.h)
**      頂点ごと               三角形の内側で属性を補間         ピクセルごとに色を計算
**
** 固定小数点の表記: Qn は 1.0 = 2^n を表す。
*/
#ifndef PIXEL_SHADER_H
# define PIXEL_SHADER_H

# include <jo/jo.h>

/* 描画先(VDP1 が 2 倍に拡大して表示する) */
# define RT_WIDTH           (128)
# define RT_HEIGHT          (96)

/* テクスチャは 64 x 64 */
# define TEX_SHIFT          (6)
# define TEX_SIZE           (1 << TEX_SHIFT)
# define TEX_MASK           (TEX_SIZE - 1)

/* UV は Q20 (1.0 = テクスチャ 1 枚分) */
# define UV_SHIFT           (20)
# define TEX_INDEX(U, V)    (((((V) >> (UV_SHIFT - TEX_SHIFT)) & TEX_MASK) << TEX_SHIFT) \
                            | (((U) >> (UV_SHIFT - TEX_SHIFT)) & TEX_MASK))

/* 補間中の属性は Q27、ピクセルシェーダーに渡すときは Q11 */
# define VARYING_SHIFT      (27)
# define PS_SHIFT           (11)

/* シェーダーが使う属性の宣言。使わない属性の補間コードはコンパイル時に消える */
# define USE_UV             (1 << 0)
# define USE_NORMAL         (1 << 1)
# define USE_COLOR          (1 << 2)
# define USE_TANGENT_LIGHT  (1 << 3)

/* 補間される属性の一覧 (使用フラグ, 名前)。UV だけは透視補正するので別扱い */
# define FOR_EACH_VARYING(X) \
    X(USE_NORMAL, nx) X(USE_NORMAL, ny) X(USE_NORMAL, nz) \
    X(USE_COLOR,  r)  X(USE_COLOR,  g)  X(USE_COLOR,  b) \
    X(USE_TANGENT_LIGHT, lx) X(USE_TANGENT_LIGHT, ly) X(USE_TANGENT_LIGHT, lz) \
    X(USE_TANGENT_LIGHT, hx) X(USE_TANGENT_LIGHT, hy) X(USE_TANGENT_LIGHT, hz)

/* 頂点シェーダーの出力 */
typedef struct
{
    jo_fixed        x, y;           /* 画面座標 (Q16 ピクセル) */
    int             q;              /* 1 / w (Q20) */
    int             uq, vq;         /* u / w, v / w (Q20) */
# define X(FLAG, NAME) int NAME;    /* Q27 */
    FOR_EACH_VARYING(X)
# undef X
}                   vs_output;

/* ピクセルシェーダーの入力 (補間済みの属性) */
typedef struct
{
    int             u, v;           /* テクスチャ座標 (Q20) */
    int             nx, ny, nz;     /* 視点空間の法線 (Q11、長さは 1 とは限らない) */
    int             r, g, b;        /* 頂点カラー (Q11) */
    int             lx, ly, lz;     /* 接空間の光源方向 (Q11) */
    int             hx, hy, hz;     /* 接空間のハーフベクトル (Q11) */
}                   ps_input;

/* 法線マップの 1 テクセル (接空間、Q7) */
typedef struct
{
    signed char     x, y, z, unused;
}                   normal_texel;

/* 全ピクセル共通の定数 (ユニフォーム) */
typedef struct
{
    int                     lx, ly, lz;     /* 光源への方向 (視点空間、Q14) */
    int                     hx, hy, hz;     /* ハーフベクトル (視点空間、Q14) */
    int                     time;           /* フレーム番号 */
    const jo_color          *albedo;        /* カラーテクスチャ */
    const normal_texel      *normal_map;    /* 法線マップ */
}                           ps_uniforms;

/* ピクセルシェーダー本体の型 */
typedef jo_color            (*pixel_shader)(const ps_input * const in, const ps_uniforms * const u);

/* メッシュ (法線・接線・従法線は Q16 の単位ベクトル) */
typedef struct
{
    jo_fixed        pos[3];
    jo_fixed        normal[3];
    jo_fixed        tangent[3];     /* U が増える向き */
    jo_fixed        bitangent[3];   /* V が増える向き */
    jo_fixed        u, v;           /* Q16 */
    jo_fixed        color[3];       /* Q16、0..1 */
}                   mesh_vertex;

typedef struct
{
    const char      *name;
    mesh_vertex     *vertices;
    int             vertex_count;
    unsigned char   (*triangles)[3];
    int             triangle_count;
}                   mesh;

enum { MESH_TRIANGLE, MESH_CUBE, MESH_SPHERE, MESH_COUNT };

# define MAX_VERTICES       (128)

extern mesh                 g_meshes[MESH_COUNT];
extern jo_color             g_albedo[TEX_SIZE * TEX_SIZE];
extern normal_texel         g_normal_map[TEX_SIZE * TEX_SIZE];

/* シェーダー用の参照表 */
# define SPECULAR_SIZE      (1024)
# define INV_LENGTH_SIZE    (512)
extern unsigned short       g_inv_length[INV_LENGTH_SIZE];  /* 1 / sqrt(i / 256) (Q12) */
extern unsigned char        g_specular[SPECULAR_SIZE];      /* (i / 1024)^32 (0..31) */
extern signed char          g_sin8[256];                    /* sin (-63..63) */
extern jo_color             g_plasma_palette[256];

void                        meshes_init(void);
void                        textures_init(void);

#endif /* !PIXEL_SHADER_H */
