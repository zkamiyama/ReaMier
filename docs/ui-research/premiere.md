# Premiere 操作観察

確認日：2026-12-22 JST。[観察ノートの読み方](README.md)。Adobe Learn動画を再生・シークして前後の実画面を確認した箇所と、動画解説・公式仕様で補った箇所を分ける。以下の mm:ss は動画プレイヤーの位置で、シーケンスや素材固有の時間ではない。動画内ビルド番号は未確定。Premiere実機での再現、全編視聴、UIの遷移速度の測定は行っていない。

## PR-01 Project から Source、Program と比較

**映像確認**：[Adobe Learn: Get to know Premiere](https://www.adobe.com/learn/premiere-pro/web/get-started-premiere-pro)。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 00:35 / 00:45 | Project が青いフォーカス枠。中央の Program はシーケンスのフレームを表示。素材一覧・タイムライン・再生結果は役割が異なる。 |
| 00:59 | 素材を選んだ行が見え、中央グループは Source タブに切り替わる。Program は隣の非アクティブタブとして残る。Source は 04;28;21;00、シーケンスは 00;00;00;03。素材をプレビューしても既存のクリップ配置を変えない。教材のオレンジ枠は手順を指す編集上の強調で、Premiereのフォーカス枠ではない。 |

**公式文書**：[Source / Program Monitor](https://helpx.adobe.com/premiere/desktop/get-started/source-and-program-monitor-adjustments/about-source-monitor-and-program-monitor.html)。Sourceは素材の選択範囲、Programはシーケンスの結果。SourceのInsert/Overwrite と ProgramのLift/Extract は意味も対象も違う。同じ場所へのタブ配置は動画のワークスペースであり、両モニターが常に同じ位置とは限らない。

**ReaMier案**：素材を「見る」とArrangeに「置く」を別操作にする。もしSource相当を作るなら素材名・時刻の種類・編集先を別表示し、Compositionモードを壊さない。初手ではProjectから素材の確認／配置を分離するだけでも効果がある。

## PR-02 3点編集とドラッグ中の予告

**映像確認**：[Adobe Learn: Add clips to a sequence](https://www.adobe.com/learn/premiere-pro/web/add-clips-to-sequence)。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 01:29–01:30 | Sourceタブがアクティブで素材範囲を表示。Timelineに半透明の濃紫の配置候補。ステータスに通常ドラッグはOverwrite、Cmd修飾でInsertという説明（映像例）。まだ確定したクリップとは見分けられる。 |
| 02:04 | Insert完了。差し込まれた区間の後に `making_espresso_03.mp4` などのクリップが右へずれて残る。Timelineがアクティブになり、Sourceタブと選んだ素材範囲も残っている。 |

**動画解説／公式文書**：00:57以降に素材を開きI/Oで範囲、01:35付近に通常ドラッグとCtrl（Windows）／Cmd（macOS）修飾の違い。3点編集の典型は素材In/Outとシーケンス側の配置点。[Source Patching](https://helpx.adobe.com/ph_en/premiere/desktop/edit-projects/intro-to-editing/add-media-to-the-timeline-using-source-patching.html) は素材の映像・音声のどれをどこに送るか。[Track Targeting](https://helpx.adobe.com/ca/premiere/desktop/edit-projects/intro-to-editing/work-with-clips-on-the-timeline-using-track-targeting.html) はタイムライン上のコマンド対象を決める別設定。[Sync Lock](https://helpx.adobe.com/uk/premiere/desktop/edit-projects/change-clip-sequence/sync-lock-to-prevent-changes.html) はInsertやリップルの影響を受けるトラックを制御する。どれも通常のトラックロックと同義でない。これらの珍しい組み合わせの実測は次回。

**ReaMier案**：配置ガイドに対象トラック、Insert/Overwrite、波及範囲を出せるか先に検証。REAPER標準Arrange上で、新しい独自タイムラインや一律のキー上書きを前提にしない。リンクしたA/V・ロック・既存アイテム・Undoを含む場合だけ別試験にする。

## PR-03 Properties と Effect Controls

**映像確認**：[Adobe Learn: Streamline your workflow with the Properties panel](https://www.adobe.com/learn/premiere-pro/web/properties-panel-streamline-workflow)。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 01:33 | 選択したテキストにはProgram上の枠がある。PropertiesのAlign and Transformに青い100%と空の菱形。画面上の選択と行が関連する。 |
| 01:39 | 不透明度0%、現時刻の菱形は塗りつぶし。テキストは消えるが選択枠は残る。「見えない素材」と「未選択」は別状態。 |
| 01:42 / 01:45 | シーケンスの再生ヘッドを移しても対象と操作行は残る。キーのない現在時刻の菱形は空。色だけでなく形の中の塗りが違う。 |
| 02:08 | Advanced Effect ControlsがPropertiesと同じ右側グループの別タブでアクティブ。右側にクリップ相対のミニタイムライン、キー、ヘッドが出る。別パネルを必ず横に開くわけではない。 |

**動画解説**：00:18付近では選択に応じてTransform/Crop/Audioなどが変わり、Moreから専門パネルへ。00:52付近のText操作は上のグラフィッククリップとProgramの文字入力、02:10以降はEffect Controlsで展開・キー移動。文字を入力しているときに編集ショートカットを受け取らないことはReaMier側の設計条件で、映像から計測した Premiere の入力ルールではない。

**ReaMier案**：常用のTransform・Opacityと、時間軸を伴う精密編集の二つの入口。ただしまずAE型の縦展開を実装し、Propertiesの独立パネルを重複して作る必要はない。菱形（その時刻にキーがあるか）と時計（アニメーション状態）を同じトグルにしない。

## PR-04 カットのトランジションと素材端

**映像確認**：[Adobe Learn: Add cinematic transitions](https://www.adobe.com/learn/premiere-pro/web/premiere-pro-add-transitions-cc)。

- 02:22：編集点を選んだ処理に、素材の余りが足りずフレームを反復する旨のモーダルが出る。
- 02:26：タイムラインでCross Dissolveの帯が2クリップの境界をまたぐ。Programはブレンドしたフレーム、Sourceは独立したまま。
- **動画解説**：01:28付近のMatch Frame（F）で元クリップを開くとトリム外に使えるフレームを判断できる。端の小さな三角は素材端。02:46付近の例ではEffectsからWipeを編集点へドロップし、選択したトランジションをEffect Controlsで調整する。帯をリサイズ／移動する操作と、Blendが再生画像を変えることは別。
- **ReaMier案**：境界の両側に何フレーム使えるか、左右のクリップと尺、反復／短縮／拒否のどれかを確定前に見せる。既存の編集点を勝手に動かさない。余長十分／片側不足／両側不足、奇数長、A/Vの別操作をテスト。

## PR-05 通常ProgramからTrimモードへ

**映像確認**：[Adobe: Top and tail clips](https://helpx.adobe.com/ph_fil/premiere-pro/how-to/dynamic-trimming.html)（[プレイヤー](https://video.tv.adobe.com/v/25867/)、Premiere Pro CC 2019のWindows録画）。

| 動画位置 | 画面と操作の結果 |
| --- | --- |
| 00:00 | SourceとProgramは1面ずつ、それぞれ独立した時計。 |
| 03:03 / 03:08 | Programの同じ領域が編集点の左右を確認する2面表示に変わる。左に出側ロケットの最終フレームと大きな素材時刻、右は実際の隙間なので黒。±1／±5とトリム差分の表示。タイムライン下側で選択中の出側エッジが赤い。Sourceの表示は変わらない。 |
| 03:51 | 反対の入り側エッジを選択。今度は左が隙間の黒、右は入り側の映像と時刻。差分カウンターはゼロ。黒をデコード失敗と誤認しない。 |

**公式文書**：編集点をダブルクリックするとProgramのTrim表示。選択したカットをJ/K/Lで前後から試聴し、停止時点に合わせる動的トリム。背景クリックまたはTrimモードを切り替えて通常表示へ戻る。別資料では [ドックの端／中央](https://helpx.adobe.com/premiere/desktop/get-started/tour-the-workspace/dock-group-undock-panels.html) で分割／グループ、[Effect Controlsのミニタイムライン](https://helpx.adobe.com/premiere/desktop/add-video-effects/apply-video-effects/about-effect-controls-panel.html) で表示の開閉とPin to Clipを区別している。これらを動画で確認したという意味ではない。

**ReaMier案**：モードに入るときは試聴と確定の違い、編集対象（左／両側／右）、終了方法を画面で示す。左が素材端か隙間か待ち状態かをテスト。REAPER上で同一の編集操作を安全に実現できるとはまだ確認していない。比較画像の切替えにかかった時間・UIアニメーションは未測定。

## キー駆動の編集を観察する観点

根拠：[Adobe Premiere既定ショートカット](https://helpx.adobe.com/premiere/desktop/get-started/keyboard-shortcuts/default-keyboard-shortcuts.html) / [Dynamic trimming教材](https://helpx.adobe.com/lt/premiere-pro/how-to/dynamic-trimming.html) / [J-K-L dynamic trimming](https://helpx.adobe.com/premiere/desktop/edit-projects/trim-clips/perform-j-k-l-dynamic-trimming-in-trim-mode.html)。ここは公式文書と動画解説の範囲。動的トリムの画面比較はPR-05。個別キー押下とフレームの厳密な同期は未計測。

| 作業 | Adobe既定／操作 | 速さが出る理由・ReaMierで検証する点 |
| --- | --- | --- |
| 素材を見ながら区間を決める | J/K/L（逆再生・停止・順再生）、I/O（In/Out） | モニターから手を離さず、素材側とシーケンス側で時刻・マークの受け先が違う。ターゲット表示が先。 |
| 区間を差し込み／置換 | `,` Insert、`.` Overwrite | 似た見た目で結果が違う。対象の既存区間と後続の位置を可視化する。 |
| 見えているフレームの素材を開く | F（Match Frame）、複数対象では上位の対象トラック | 検索のやり直しを省く。複数素材が合成されるReaMierでは「見えている」の選択規則を先に仕様化。 |
| カット位置を整理 | Ctrl+K（macOS Cmd+K）、Q/Wで前／次の編集点を再生ヘッドまでリップルトリム | マウスで分割→削除→隙間を閉じる反復を減らす。リンクA/Vと同期維持・トラックの対象・キャンセルが前提。 |
| 選択した編集点で試聴して詰める | TrimモードでJ/K/L、K＋J/Lの組合せ | 通常の再生と、停止位置によって編集点を詰めるモードを見分ける。入力を横取りする前にモード表示。 |
| 素材を切らずに中身や境界を変える | Rippleは尺と後続位置、Rollは隣接カット位置、Slipは素材内区間、Slideはクリップの位置と両隣の尺を変える | 4操作は「何が固定されるか」が本質。専用カーソル／差分プレビューとUndoが必要。 |
| よく使う境界処理を呼ぶ | Shift+D（既定トランジション）、Ctrl+D（映像）、Ctrl+Shift+D（音声）；macOSではCtrlの箇所をCmd | 既定と対象の区別。REAPER/AEとのキー衝突はバインドを増やす前に検証。 |
