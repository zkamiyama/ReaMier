# 試験と確認範囲

過去の実測記録と現在の試験項目を掲載します。REAPERを使わない自動試験、REAPERを実際に起動する試験、GUI操作を区別しています。

## v0.1.1で追加した回帰試験

- CTestで、再生中の素材消失と書き出し時のエラー、異なるFPS、診断フレームの寸法不一致、キャッシュの復旧、色変換後の透過を確認します。
- REAPER上で、壊れた元映像の関連付けと解除、書き込みに失敗するパス、映像Soloの一括解除、背景の切り替え、Soundアイテムを選択した状態でのVideoトラックへのFX追加を確認します。

## CTest

| 対象 | 確認すること |
| --- | --- |
| core | 有理数時刻、素材対応、ループ、逆再生、Split、Fade、ディゾルブ、レイヤー順 |
| render | MLTの実デコード、RGBA、Alpha、合成順、CFR／NTSCの境界、デコーダーのLRU、所有するフレームの寿命 |
| gpu | CPUとのRGBA比較、TransformとAlpha、ディゾルブ、エフェクト順、同じフレームのCPU fallback、software／hardwareの区別 |
| normalize | 原本の内容不変、VFRの保持規則、量子化されたNTSC時刻、先頭PTS、論理尺、失敗した一時データ、内容ハッシュ |
| bridge | CLAP descriptor、32／64bit音声、64ch gate、ネイティブ映像API、RGBA/BGRA、フレーム解放 |
| runtime | 取得した同じスナップショットからの描画、編集世代の切替、プロジェクトを閉じた後の取得済みデータの寿命 |
| video_source | silent source、native sourceの複製・保存・復元、未知バージョン、SOURCE境界、Undo時の短いヘッダー |
| edit_state | native編集との照合、分割時の位相、丸め誤差、複製時のID、通常コピーとSplitの区別 |
| take_fx_state | 保存したnativeカーブの継承、既存FXの保護、失敗時のロールバック |
| project_audit | Master Bridgeの配置、Video FX Container、Soundの親Videoフォルダー、書き出し時の内部FX構成 |
| media_preparation | 実際の準備プロセス、変更検出、明示retry、終了時の取消 |
| ffmpeg_tools | CLI探索順、FFmpeg 6以降であること、二つのCLIの一致、不正な明示指定、DLL-only候補の除外 |
| native_media_probe | 独立したsourceの所有権、mainスレッドの制限、native情報の取得、projectの非変更 |
| Windows専用runtime試験 | private pathのDLL読込、互換FFmpegの既存読込／REAPERディレクトリからの共有、実デコード、非互換DLLと別MLTの拒否 |

LinuxではMLT 7.30とFFmpeg 7.1.6を使うローカル試験に加え、Ubuntu 24.04のパッケージを使うGitHub Actionsも実行しています。WindowsはMSVCで依存ライブラリからビルドします。CIの実行記録は[Actions](https://github.com/zkamiyama/ReaMier/actions)に残ります。

静止画では、実際のPNGとJPEGを60fpsの派生素材にしても1枚だけを保存すること、PNGの256段階のアルファが変わらないことを確認しています。描画試験ではプロジェクト時刻の2秒・3.99秒、Item終端の4秒、Fadeを検査します。同じく1フレームでも、MKVは有限の動画として扱う対照試験を含みます。

## GPU合成の確認範囲

CPUとVulkanの両方に共通する誤りを検出するため、既知の画素値や段ごとの丸めを別途計算して照合します。Transform、明るさ、不透明度、背景合成をまとめた場合のDispatch数も検査します。専用パイプラインの生成前後、係数の変更後、処理順の変更後にそれぞれ画素を比較します。同期試験では融合後もコマンドバッファが3回以上必要になる長さのエフェクト列を使います。

LinuxのCIではCPU専用ビルドと、MesaのソフトウェアVulkanによる合成を検査します。合成の比較は空のキャッシュから始めます。ソフトウェアVulkanでは初回のシェーダーコンパイルに備え、最初の完了待ちに限り上限を10秒とします。2回目以降と実機GPUの上限は2秒です。GPU処理の途中に障害を注入し、同じ時刻のCPU出力へ戻ることと、その後のフレームでGPUの再初期化を繰り返さないことも確認します。物理GPUでの測定は[専用workflow](ci-cd.md#物理gpuの試験)で別途行います。

```bash
GALLIUM_DRIVER=llvmpipe MLT_VULKAN_VENDOR_ID=0x10005 MLT_VULKAN_DEVICE_ID=0 REAMIER_REQUIRE_MLT_VULKAN=1 python3 tests/render/run_gpu_tests.py build/reamier_gpu_tests --device software --diagnostics build/gpu-software-diagnostics.json
python3 tests/render/run_gpu_tests.py build/reamier_gpu_tests --device hardware --diagnostics build/gpu-hardware-diagnostics.json
```

## REAPER 実機

[旧版の試験記録](test-history.md)には OpenGL 時代の測定を含みます。現行の Vulkan 経路の結果とは区別してください。

### Windows でツールバーとコンポジションタブを確認する

REAPER を終了し、展開した配布物のフォルダーと REAPER の実行ファイルを指定します。試験は専用の一時プロファイルを作り、そこに拡張とアイコンをコピーします。

```powershell
python tests/host/native_tabs_reaper.py build/package "C:\Program Files\REAPER (x64)\reaper.exe"
```

コンポジションを開いても REAPER のプロジェクトタブが増えないことを検査します。Root とコンポジションを行き来したときのトラック表示、編集カーソル、時間選択、Arrange の横位置とズーム、選択したトラックとアイテムを比較します。Undo の直後にタブを切り替えて Redo ができるかも確認します。

別の RPP を開いたときに Viewer の固定先が混ざらないこと、固定先のタブを閉じると固定が解除されることを検査します。保存した RPP は開き直してコンポジション名、編集内容、編集中のタブと固定先を確認します。ツールバーは既存の設定を残して空き枠に追加できるかを確認します。

RPP を 2 つ開き、コンポジションタブの高さが標準タブと揃うことを確認してください。REAPER のテーマを変更し、背景、文字、選択中のタブの色を見比べます。表示倍率を変えて、文字、鍵、閉じるボタンの表示とクリック位置を確認します。

コンポジションの名前を左右にドラッグし、Root の位置、編集先、Viewer の固定先、Undo と Redo の履歴が変わらないことを確認します。RPP を保存して開き直し、並び順を確認します。タブが収まらないときは、ツールバーの `Compositions and Viewer target` からも編集先と Viewer の固定先を選べます。

### 共有コンポジションの映像と音声を確認する

`run_audio_isolation.py` は音声だけの状態、Videoの追加、送信経路の修復、Videoのソロ、コンポジションの編集、Viewerの固定でステレオ出力を比較します。Windowsの新規プロファイルでは同じMKVの初回読み出しと2回目で音声が1サンプルずれる場合があります。初回のWAVを別に保存し、音声だけの基準出力を2回、残りの5条件を各1回書き出します。7本すべてのPCMが一致すれば合格です。

下の `run_video_reference.py` はコンポジションを複数の箇所から参照し、編集後や Undo・Redo 後の画素を比較します。Viewer を固定したまま Root の書き出しに両方の参照が反映されるか、別のコンポジションの Video トラックや Sound トラックへの素材のドロップを拒否するかも検査します。編集していない Sound アイテムは波形ファイルのパス、音量、フェード、再生速度などを元の値と比較します。

## 再実行

ビルド後、使用できるREAPERの実行ファイルを指定します。

```bash
python3 tests/host/run_host_tests.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_video_bridge_render.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --sink ffmpeg --timeout 600
python3 tests/host/run_audio_isolation.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_renderer_pipeline.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --copy-mode off
python3 tests/host/run_renderer_pipeline.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --copy-mode off --gpu-software
python3 tests/host/run_decoder_capabilities.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_video_reference.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_video_time_origin.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --audio-tail
```

Windowsではextensionを`.dll`へ変え、`--runtime`に依存ビルドのprefixを指定します。`REAMIER_RUNTIME_PREFIX`でも指定できます。fixture生成用のFFmpegと、REAPER内のレンダー用コーデックは別に記録します。

## 未確認の範囲

Windows 上での上記レンダー試験一式、macOS、対話GUIのフォーカス・IME・DPI、HDR出力、特殊なエンコーダーがYV12／YUY2のフレームを強制要求する合成経路、再生中の動的DLLアンロードは確認していません。通常のLinux H.264書き出しで動作したことから、これらも対応しているとは扱いません。

また、PCM／FFV1 Matroska以外のすべての編集リストや、REAPER native decoderの時刻解釈との組み合わせを検証したものではありません。AACなどのcodec固有のprimingやdiscard paddingに基づく終端調整も、この実装では一般化していません。
