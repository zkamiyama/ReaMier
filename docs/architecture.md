# アーキテクチャ

## 二つのBridge

Effect Controls は映像エフェクトの順序、値、キーをトラックまたはテイクの `P_EXT:ReaMier.videoStack` に保存します。Parameter Bridge は公開したパラメータごとに単一スライダーの JSFX を作成します。標準 Envelope が有効な間は外部の値を優先し、無効な場合は内部のキーまたは固定値を使います。旧版の JSFX は元の順序で内部スタックより先に評価します。Video Bridgeは合成した映像をREAPERの標準映像処理へ渡すMaster上のCLAPです。

| 部品 | 役割 | 実装 |
| --- | --- | --- |
| REAPER拡張 | native編集状態を読み、Video素材と編集の対応を管理 | `src/host` |
| Parameter Bridge | 公開した項目と旧版の Envelope を連携 | `tools/jsfx` |
| 編集モデル | 有理数の時刻、素材対応、レイヤー、遷移 | `include/reamier/model.hpp`、`src/core` |
| Renderer | MLTでデコードし、共通のSlangコードでCPUまたはVulkan向けに合成 | `src/render` |
| Video Bridge | native Sound背景と合成し、REAPERの映像コールバックへ返却 | `src/bridge` |
| 素材準備 | FFmpegによるCFR化、検査、内容ハッシュ、完了後の公開 | `tools/normalize_media.py`、`media_preparation.cpp` |

MLTは素材をデコードし、レイヤー順の評価と外部サービスの呼び出しに使います。ReaMierが決めた時刻と領域で、CPUとVulkanが同じ順序で組み込みエフェクトを処理します。

## 実装の詳細

- [編集状態と素材の管理](state.md)
- [Slang と Vulkan による合成](rendering.md)

## 公開APIの一次資料

- [REAPER ReaScript API](https://www.reaper.fm/sdk/reascript/reascripthelp.html)
- [REAPER拡張SDK](https://github.com/justinfrankel/reaper-sdk)
- [JSFXの説明](https://www.reaper.fm/sdk/js/js.php)
- [CLAP API](https://github.com/free-audio/clap)
- [MLT](https://github.com/mltframework/mlt)
- [MLT Movit module](https://github.com/mltframework/mlt/tree/master/src/modules/movit)
- [FFmpeg APIとABIの互換性](https://ffmpeg.org/doxygen/8.1/index.html)
- [Windows DLLの検索順序](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)

依存するソースのコミットは`cmake/Dependencies.cmake`とWindowsのビルドレシピに固定しています。公開APIの記述だけで動作を保証せず、[実機試験](testing.md)と区別します。
