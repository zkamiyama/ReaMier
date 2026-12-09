# 試験と確認範囲

この文書は2026年12月9日の実装・試験記録です。REAPERを使わない自動試験、REAPERを実際に起動する試験、GUI操作を区別しています。

## CTest

| 対象 | 確認すること |
| --- | --- |
| core | 有理数時刻、素材対応、ループ、逆再生、Split、Fade、ディゾルブ、レイヤー順 |
| render | MLTの実デコード、RGBA、Alpha、合成順、CFR／NTSCの境界、デコーダーのLRU、所有するフレームの寿命 |
| normalize | 原本の内容不変、VFRの保持規則、量子化されたNTSC時刻、先頭PTS、論理尺、失敗した一時データ、内容ハッシュ |
| bridge | CLAP descriptor、32／64bit音声、64ch gate、ネイティブ映像API、RGBA/BGRA、フレーム解放 |
| runtime | 取得した同じスナップショットからの描画、編集世代の切替、プロジェクトを閉じた後の取得済みデータの寿命 |
| video_source | silent source、native sourceの複製・保存・復元、未知バージョン、SOURCE境界、Undo時の短いヘッダー |
| edit_state | native編集との照合、分割時の位相、丸め誤差、複製時のID、通常コピーとSplitの区別 |
| take_fx_state | 保存したnativeカーブの継承、既存FXの保護、失敗時のロールバック |
| project_audit | Master Bridgeの配置、Video FX Container、Soundの親Videoフォルダー、書き出し時の内部FX構成 |
| media_preparation | 実際の準備プロセス、変更検出、明示retry、終了時の取消 |
| Windows専用runtime試験 | private pathのDLL読込、delay-load、同名の別DLLとの衝突拒否 |

LinuxではMLT 7.30とFFmpeg 7.1.6を使うローカル試験に加え、Ubuntu 24.04のパッケージを使うGitHub Actionsも実行しています。WindowsはMSVCで依存ライブラリからビルドします。CIの実行記録は[Actions](https://github.com/zkamiyama/ReaMier/actions)に残ります。

静止画では、実際のPNGとJPEGを60fpsの派生素材にしても1枚だけを保存すること、PNGの256段階のアルファが変わらないことを確認しています。描画試験ではプロジェクト時刻の2秒・3.99秒、Item終端の4秒、Fadeを検査します。同じく1フレームでも、MKVは有限の動画として扱う対照試験を含みます。

## REAPER実機

確認した環境はREAPER 7.86 / Linux x86_64です。専用のリソースフォルダーを再利用し、CLIからLuaを起動して結果を書き出します。各実行には異なるrun IDを使い、前回の成功ファイルを今回の成功として読まないようにしています。

| 試験 | 実測結果 |
| --- | --- |
| FXとEnvelopeの識別 | 67項目を確認。並べ替え、削除、新規追加、Undo／Redo、Takeの分割・複製、固定パラメータの識別を含みます。 |
| 音声停止中の値の保存 | 音声デバイスを閉じ、ソースのないTakeで1.75を設定。直後の読出しと保存・再読込が1.75、正規化値が0.4375でした。 |
| native MP4出力 | 9ケース、各30フレームの中心RGBを比較。H.264の復号後の各チャンネルの誤差は最大2でした。 |
| native Sound背景の維持 | native-onlyの初回、再レンダー、透明Video Bridge追加後の最初のフレームを比較。RGBの全2,764,800バイトが一致しました。 |
| Soundの音声維持 | 音声入りA/V原本を使用。48kHz、stereo、24bit WAVの全96,000サンプルが4ケースで一致し、差の最大値は0でした。 |
| Videoへの移動と保存 | Soundから移動したアイテムの音声状態の退避、独立した映像描画、一回のUndo／Redo、Split、RPP再読込、Soundへの復帰を試験しています。 |
| Bezierの分割 | Take FXの複製ON／OFFの両方で、左右の描画、標準40012操作、Undo／Redo、意図的なFX削除を確認しました。 |
| 大きなEnvelopeの保存 | 2,049点、154,738バイトの保存状態をRPPへ保存し、再読込とSplitを確認しました。 |
| 抽出済み音声から元映像を参照 | 元映像の1秒から抽出したWAVに、Take offset 0.25・再生速度1.5を設定。124項目で画素、保存・再読込、Soundへの復帰、原本の内容不変を確認しました。 |
| 映像と音声の開始・終了の差 | 音声は0秒、映像は0.5秒開始のPCM／FFV1 Matroskaを使用。素材長1.5秒の45フレームと、音声だけ2秒まで続く60フレームでnativeと同じ素材フレームを表示しました。 |

MP4の9ケースはVideoのみ、透明背景、半透明の重ね合わせ、背景OFF、複数Sound＋native Video Processor、native-onlyの対照レンダー、小さい背景の拡大配置を含みます。全30フレームの確認は中心画素について行い、全画素比較は最初のフレームについて行っています。

音声試験はSoundのみの非無音出力を基準に、同じA/V原本のVideo追加、Videoへの受信とFX前のSend、音声gateの無効化・offline・ピン変更・後置FXからの修復、独立Video Soloを比較しています。64chは受信とgateの設定を検査しており、比較したMaster WAVはstereoです。

Take Envelopeの時間は別のJSFXから実際に音声を出力して検証しました。分割前の速度1、2、0.5と素材オフセット0、0.5の組み合わせでは、`(project_time - item_start) * take_rate`が実測と一致しました。素材オフセットは加えません。

拡張なしのREAPERで行った独立した音声試験では、Split後のPCMと`Envelope_Evaluate`の評価値に差が残っています。`run_take_envelope_time.py`は分割前の時間式の検証とこの結果を分け、`native_split_pcm_verified`を記録します。`--require-native-split-pcm`はその差を失敗として扱う診断用の指定です。VideoのSplit前後のRGBA一致試験とは別の結果として扱います。

開始・終了の差を調べる試験では、native Soundを初回と再レンダーの二回、その同じItemをVideoへ移動した状態を一回書き出します。45フレームと60フレームの両ケースで、時刻と素材フレームの識別結果が一致し、H.264復号後の色の誤差は各チャンネル最大3以内でした。別の正規化試験では、全PTSを2秒ずらしても素材終端の座標と派生フレーム列が変わらないことを確認しています。

## 実装中に見つけた不具合

| 発見 | 修正・対応 |
| --- | --- |
| inactive TakeのCLAPパラメータが直後の保存へ反映されない | Parameter Bridgeをnative JSFXへ変更しました。 |
| SplitでTake FX GUIDが複製される | Take／Trackの所有者GUIDを効果のIDに含めました。 |
| Undo時のsourceヘッダーが`<SOURCE`だけになる | wrapperの読込を対応させ、子SOURCEから外へ読み進めないようにしました。 |
| NTSCのCFR素材をVFRとして処理するとフレームが欠落する | CFRの時刻精度を検証し、同じFPSでは元のフレーム番号を保つ処理を追加しました。 |
| Master Bridge挿入後に24bit PCMの1LSB差が出る | CLAPに64bit処理の優先を宣言し、全サンプル一致を再確認しました。 |
| 自動キャンバスでnative-onlyの初回と次回に差が出る | プロジェクトの映像サイズを固定して比較し、native-onlyと透明Bridgeの一致を確認しました。 |

## 再実行

ビルド後、使用できるREAPERの実行ファイルを指定します。

```bash
python3 tests/host/run_host_tests.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_video_bridge_render.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --sink ffmpeg --timeout 600
python3 tests/host/run_audio_isolation.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_renderer_pipeline.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --copy-mode off
python3 tests/host/run_video_reference.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests
python3 tests/host/run_video_time_origin.py --reaper /path/to/reaper --bridge build/src/bridge/ReaMier.clap --extension build/src/host/reaper_reamier.so --work-dir build/host-tests --audio-tail
```

Windowsではextensionを`.dll`へ変え、`--runtime`に依存ビルドのprefixを指定します。`REAMIER_RUNTIME_PREFIX`でも指定できます。fixture生成用のFFmpegと、REAPER内のレンダー用コーデックは別に記録します。

## 未確認の範囲

Windows上のREAPER実機、macOS、対話GUIのフォーカス・IME・DPI、非正方画素、HDR、特殊なエンコーダーがYV12／YUY2のフレームを強制要求する合成経路、再生中の動的DLLアンロードは確認していません。通常のLinux H.264書き出しで動作したことから、これらも対応しているとは扱いません。

また、PCM／FFV1 Matroska以外のすべての編集リストや、REAPER native decoderの時刻解釈との組み合わせを検証したものではありません。AACなどのcodec固有のprimingやdiscard paddingに基づく終端調整も、この実装では一般化していません。
