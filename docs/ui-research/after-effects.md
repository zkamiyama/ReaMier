# After Effects 操作観察

確認日：2026-12-22 JST。[観察ノートの読み方](README.md)。時間はAdobeプレイヤーの動画再生位置。動画内のAEプロジェクトのタイムコードと別。動画は指定箇所を再生・シークして画面を比較したもので、全編視聴や最新AEの実機再現を意味しない。

## AE-01 エフェクト検索、適用、バイパス

**映像確認**：[Adobe Learn: After Effects workflow and terminology](https://www.adobe.com/learn/after-effects/web/aftereffects-workflow-terminology)（映像内 AE CC 2017）。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 07:11 → 07:29 | 右の Effects & Presets の検索文脈を残したまま、左のドックが Project から Surf.mp4 の Effect Controls に切り替わる。下のタイムラインではそのレイヤーに Effects の開閉行が現れる。Composition の時刻 00:00:01:00 と表示対象は維持。カタログ、適用済みの値、画像結果を別の領域に置く。 |
| 08:15 → 08:25 | Look の値 `SL BIG` と展開済みの設定は変わらず、fx のバイパスで主に画像結果が変わる。選択レイヤー・時刻は維持。バイパスは効果の削除でも値のリセットでもない。 |

**公式文書**：[Effect Controls](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/effects-and-animation-presets/effects-animation-presets-overview.html) はレイヤーに適用済みの効果を表示、[Effects & Presets](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/effects-and-animation-presets/effects-animation-presets-overview.html) は追加する効果・プリセットの入口。クリック先のアクセントや中央の再生記号など、教材側のオーバーレイはAE UIではない。

**ReaMier案**：検索結果を開いていても選択中のTake・Trackを上部に表示。効果追加で新規効果を見せ、元の検索語と時刻を維持。Bypass／Reset／Remove は別の操作にする。無効・値未入力・外部Envelope駆動を色だけで表さない。

## AE-02 ワークスペース：積み重ね、ドック、フロート

**映像確認**：[Adobe Learn: Customize workspaces](https://www.adobe.com/learn/after-effects/web/customize-workspaces)（映像内 AE CC 2018）。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 01:09 → 01:23 | Preview 下の Effects & Presets が展開された状態から見出し1行へ畳まれる。下の Brushes／Libraries が見える。同じ Composition と時刻 00:00:00:14。 |
| 01:37.93 → 01:41.99 | ドラッグ先の端では半透明の細い青帯、グループ内では広い青面。前者は隣接グループ、後者はグループ内への預け先の違いを示す。確定前のヒントなので、パネルを移動した後の装飾とは別。 |
| 02:05 → 02:18.83 | タブメニューに閉じる・Undock・他パネルを閉じる・グループ設定が別々。Effects & Presets と Libraries が横タブとして並び、タブのあふれは `»`。 |
| 02:39.83 → 03:05.81 | Effects & Presets がOS枠のある独立窓へ。背面で同じCompositionとPreviewを確認できる。名前付き My Workspace が上部に出て、あふれメニューから Edit Workspaces。 |

**公式文書**：[Workspaces, panels, and viewers](https://helpx.adobe.com/after-effects/desktop/get-started/get-familiar-with-the-interface/workspaces-panels-viewers.html) はパネル端とタブ領域のドロップゾーンを区別し、保存したワークスペースをリセットできる。LockしたViewerを保ったまま別項目を開く使い方も載る。本調査の映像からはETLAT（親を見ながら子を編集）とフォーカスの詳細を検証していない。

**ReaMier案**：REAPERのAPIで許されるドック操作だけ実装。ドラッグ先の表示とドロップ済み状態を別にし、Float／Close／Reset Layout／Reset Themeを混同しない。Viewerのロック先、編集タブ、フォーカスを独立させる。映像からは折り畳みやフロートのミリ秒単位の速度、補間曲線を判断しない。

## AE-03 キー／時刻／キャンバスのつながり

**映像確認**：[Adobe Learn: Keyframe animation](https://www.adobe.com/learn/after-effects/web/keyframe-animation)（映像内 AE CC 2019）。

- 00:03 → 01:06：Projectは左、Compositionは中央、Timelineは下。選択した気球の四角いハンドルがCompositionに見え、下の選択レイヤーと対応する。上下位置の数値操作は字幕でも説明。教材の再生UIがTimelineの一部を覆っているため、クリック直後の全行や正確なキー形状は証拠にしない。
- 03:23 → 04:13：同じ作業面のまま、キャンバスに位置の軌跡が明示される。04:13のサンプルではCompositionとTimelineで現在時刻 0:00:02:26 が見える。アニメーション経路の編集は別の画面に移るのではなく、画像上のハンドルとして表れる。
- **章／文書**：位置キー 00:27、線形のプレビュー 02:46、補間変更 03:13、軌跡調整 04:01。時計ONで現在時刻に初回キー、その後は別時刻で値を変えるとキーが生まれる。イージングは時間方向、位置の軌跡ハンドルは空間方向の編集。時計OFFでキーを失う既存AE操作をReaMierへそのまま持ち込まない。

## AE-04 バー表示からグラフへ

**映像確認**：[Adobe Learn: Create dynamic movement between keyframes with the Graph Editor](https://www.adobe.com/learn/after-effects/web/adjusting-keyframes-dynamic-movement)（映像内 AE CC 2019）。

- 01:13：下部はレイヤーバーとキー記号。02:17：同じ位置にグラフの目盛り・グリッドが見え、左の Position と上の Composition は残る。
- 03:29：グラフに鋭い山、縦軸に px/sec 表示。02:17と03:29は編集画面の再生位置がどちらも 0:00:02:18。動画時間だけを進めても、モデルの時刻が自動的に進むとは限らない。
- **章／文書**：01:28 Graph Editorを開く、02:03 Speed Graph、03:26速度カーブ調整。Easy Easeの後に速度グラフを調整する教材。値グラフと速度グラフは別の量。選択点の値や時刻を変える操作と、点間の速度・影響を変える操作を分ける。
- **ReaMier案**：まず同じ編集対象・時刻・選択を保つ一覧とグラフの契約。表示されている軸の単位を明示。モデルが未対応の補間を可視化だけで使えるように見せない。Comp Lockや描画準備でオーバーレイが使えないときは、使えない理由と編集可能な代替を示す。

## AE-05 素材選択、Timeline検索、プリコンポーズ

**映像確認**：[Adobe Learn: Organize your project assets](https://www.adobe.com/learn/after-effects/web/organize-assets-projects-files) の「Organize your project assets」（[プレイヤー](https://video.tv.adobe.com/v/19368/)、AE CC 2017）。

- 03:35.8：Projectではコンポを選択し、サムネイル、寸法・長さ・fpsの領域が変わる。一方で中央の前面は別素材 UsedCanvas2.jpg のFootageで、Compositionタブも残る。Projectで選ぶこととビューアーで開くことは違う。
- 04:50.7 → 06:13.97：選択したシェイプにContents/Masks/Transformの階層。Timelineで `text` を検索すると、該当レイヤーとSource Textのプロパティが親階層を残して現れる。画とCTI 0:00:04:07 はそのまま。検索は編集対象をフィルターするもので、プロジェクトから隠れた素材を消す操作ではない。
- 08:21.7 → 08:41.9：Shiftで選んだ2～5番のレイヤーが、Pre-composeの確定後に元のタイムライン上で1本のTitle Precompになる。Projectに別コンポの項目が増え、親と現在時刻はまだ表示されている。
- 09:49.5 → 10:03.5：Project最大化で同じ選択とフォルダー構造を残しつつ列の情報量が増える。列はメニューのチェックマークで表示／非表示にできる。

**ReaMier案**：Projectの選択＝プレビュー対象という一律の連動は採用しない。素材を単独で開く、親のCompositionを表示する、子を編集する、を別の状態にする。検索解除で選択／展開／スクロールをどう復元するかを設定とテストで明示する（AEの復元挙動は未測定）。プリコンポに関しては既存RPPの同期・循環参照契約を優先。

## AE-06 効果の順序を動かす

**映像確認**：[Adobe Learn: Apply effects proficiently](https://www.adobe.com/learn/after-effects/web/organize-assets-projects-files#Applyeffectsproficientlytoyourprojectsnbsp)（[プレイヤー](https://video.tv.adobe.com/v/19423/)、AE CC 2017）。

- 08:53.71 → 08:59.53：Effect Controlsで効果の見出しをドラッグすると、細い青の挿入線で確定先を予告。同じコンポ時刻 09:27でGradient Ramp→Noiseの順だと粒が見え、Noise→Gradient Rampでは滑らか。Noiseの値は52%のまま。値と順序は別のデータで、順序だけで画が変わる。
- 09:15.86：ドラッグ途中にInfoにも挿入先の効果名が表示される。CompositionとTimelineは別の項目に切り替わらない。
- **ReaMier案**：押下／ドラッグ途中は挿入線と「どの効果の前か」を表示。ドロップでのみ順序確定、Escなら順序・画像・Undo不変、成功時は1 Undo。元の動画はUndo境界を実測していない。

## ショートカットを操作に結び付ける

既定。根拠：[Adobe AEショートカット](https://helpx.adobe.com/after-effects/desktop/get-started/keyboard-shortcuts/keyboard-shortcuts-reference.html) / [プレビュー](https://helpx.adobe.com/after-effects/desktop/view-and-preview/preview-video-and-audio/previewing.html)。映像から押下を読めないものは文書の情報。

| 作業 | Adobeのキー・ジェスチャー | ReaMierの注意 |
| --- | --- | --- |
| 目的の行だけ見る | Timelineの P/S/R/T（位置／スケール／回転／不透明度）、U（キーあり）、UU（変更あり）、Shift＋プロパティキーで表示集合に追加・除外 | これは検索やレイヤー選択とは別。「UとUU」を同じ状態にしない。文字入力では有効にしない。 |
| 微調整と粗調整 | 値のドラッグ、Shiftで10倍、Ctrl（Windows）／Cmd（macOS）で1/10 | 時刻や履歴を書き換えないドラッグ開始と、確定を区別。数値の単位・小数・軸、Ctrlがホストと衝突しないかを確認。 |
| 時刻を移動してタイミング比較 | J/Kで前後のキー・マーカーなど、Shiftを添えると選択レイヤー／プロパティの範囲に絞る。Page Up/Downは1フレーム | PremiereのJ/K/Lとは違う。プレビュー中や別パネルで横取りしない。 |
| 選んだキーを滑らかにする | F9はEasy Ease、Shift+F9はEase In | モード選択・補間の変更・見た目のアニメーションを別レイヤーとして記述する。 |
| パネルを一時最大化 | ポインター下で `（grave）。もう一度戻す | キー配列・ホスト依存。ショートカット以外にも操作入口を置く。 |
