# セガサターン ソフトウェア・ピクセルシェーダー

シェーダーを持たないセガサターンで、ピクセルシェーダーの仕組みを SH-2 のソフトウェア処理で再現するサンプルです (Jo Engine 使用)。

## ビルドと実行

`C:\joengine` に Jo Engine がある前提です。

1. `compile.bat` を実行すると `game.iso` / `game.cue` ができます。
2. `run_with_yabause.bat` で Yabause が起動します。

## 処理の流れ

| 段階 | 場所 | 内容 |
|---|---|---|
| 頂点シェーダー | `main.c` の `run_vertex_shader()` | 座標変換、頂点ごとの属性の出力 |
| ラスタライザ | `rasterizer.h` | 三角形の内側のピクセルを求め、属性を補間 |
| ピクセルシェーダー | `shaders.h` | 補間された属性・テクスチャ・光源から色を計算 |
| 表示 | `main.c` の `frame()` | 128x96 の画像を VDP1 のスプライトとして 2 倍に拡大 |

2 つの SH-2 が偶数行と奇数行を分担します。

## 操作

| ボタン | 動作 |
|---|---|
| A / C | シェーダーの切り替え |
| B | 形状の切り替え (三角形 / 立方体 / 球) |
| 十字キー | 光源の向き |
| X | 回転の停止 / 再開 |
| Y | 使用 CPU 数の切り替え |

何も押さなければ 5 秒ごとに自動で切り替わります。

## シェーダーの追加

1. `shaders.h` に関数を書く。

   ```c
   SHADER  ps_uv(const ps_input * const in, const ps_uniforms * const u)
   {
       JO_UNUSED_ARG(u);
       return (JO_COLOR_SATURN_RGB((in->u >> 15) & 31, (in->v >> 15) & 31, 0));
   }
   ```

2. `main.c` に `DEFINE_PASS(ps_uv, USE_UV)` を追加する。第 2 引数は使う属性 (`USE_UV`, `USE_NORMAL`, `USE_COLOR`, `USE_TANGENT_LIGHT`)。
3. `g_passes[]` に `{"UV", USE_UV, false, draw_ps_uv}` を追加する。

シェーダー内では割り算を使わないでください。SH-2 の除算器はラスタライザが透視補正に使っています。

## 制限

- Z バッファがないため、描けるのは凸形状 1 個だけです。
- 透視補正するのは UV だけで、法線などは画面上で線形補間します。
- 三角形のクリッピングは画面端のみで、カメラに近すぎる面は扱いません。
