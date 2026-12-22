# ReaMier UI Design

状態：v0.1 / 実装前のレビュー案。ここで決めるのは ReaMier が描画する UI。
Adobe の画像・SVG・ロゴ・配色データは取り込まない。

操作仕様の変更前に、[編集UI観察ノート](docs/ui-research/README.md) を参照する。Adobe の映像・公式文書で確認した挙動と ReaMier の設計案は別に記録する。パネルの開閉、選択／ロック、描画フォーカスとキーボード入力、確定・取り消しを、操作の前後で比較してから採用する。

## 目標

**After Effects と同じ順番で目と手が動くこと。** 左で素材を探し、中央で画を確認し、Effect Controls で値を直接触り、下の REAPER Arrange で時間を編集する。パネルの見栄えは、画を見せることと、いま何を編集しているかがすぐ分かることに従う。

- AE から採るのはドッキング・タブ、縦に展開するパラメーター、検索可能な素材リスト、画を最大化するビューアーの構造。REAPER に既にある再生、タイムライン、Undo、保存、ショートカットを別の実装で置き換えない。
- [Viewer #40]のアイコンと操作グループを見た目の出発点にする。AE が全体の手本。A/B、Wipe、Diff、ROI、OCIO は ReaMier Viewer のレビュー機能として残す。
- 暗いニュートラルグレー、薄い区切り、角丸は控えめ。彩色は選択・フォーカス・状態・素材ラベルのため。カードを並べない、グラデーションや影でパネルを区切らない。数値が変わるたびに周囲が動くレイアウトにしない。

## ワークスペース

~~~text
┌─ Project / Effect Controls ─────┬─ Viewer / Composition ──────────┐
│ 検索・素材リスト                 │                 映像             │
│ 選択中のレイヤーとエフェクト      │ フレーム・表示設定・必要な診断   │
├─ Composition tabs ────────────┴───────────────────────────────┤
│ REAPER Arrange / トラック・再生ヘッド・タイムライン                │
└───────────────────────────────────────────────────────────────┘
~~~

初期構成は左に Project / Effect Controls のタブ、右に Viewer、下に Arrange。幅に余裕があれば Project と Effect Controls を並べられるようにする。これは配置の意図で、REAPER の公式ドック API が許す範囲で実現する。未保証の位置は既存ドックへの配置と手動移動で代替し、REAPER のテーマファイルや他のプラグインを変更しない。REAPER がタブを描く面で ReaMier の同じ見出しを重ねない。パネル内タイトルは編集対象・ロック・状態が必要なときだけ表示する。

**REAPER 標準領域との境界：** トラックパネル、Arrange、REAPER メニューバー、OS のウィンドウ枠はホスト側。ReaMier は自分のタブ帯、専用パネル、Viewer とオーバーレイのみを描画する。開閉・再配置・ワークスペース切替で他のプロジェクトの UI を書き換えない。レイアウトのリセットとテーマのリセットは別操作にする。

## パネル別仕様

### 1. Effect Controls（最初の実装）

~~~text
Effect Controls       Layer 04 / 爆発素材  [ロック] [⋯]
[ エフェクト・パラメーターを検索             ] [+ 追加]
▾ [fx] Gaussian Blur     [バイパス]   Reset   [⋯]
    [時計] Blur Radius                     24.0 px [◇]
    [時計] Mix                             100.0 %  [◇]
▸ [fx] Levels
~~~

- エフェクトを縦に積み、見出しを開くと同じ面の中で値が見える。常時表示は開閉、名称、バイパス、Reset、メニュー。再配置のドラッグは見出しのみ。Reset はそのエフェクト自身に作用し、既存キーや公開 Envelope を黙って消さない。既存の挙動を変える場合は別仕様・別テストにする。
- 行は「アニメーション → ラベル → 編集値と単位 → キー操作」。ラベルは左、数値は右揃え・桁幅固定。単一クリックでその場で入力、ドラッグで増減、Enter で確定、Esc で復元。ドラッグとクリックをしきい値で分け、キー入力中だけ文字操作を捕捉する。値の変更は確定時に 1 操作・1 Undo。リアルタイム反映を後から導入する場合も、確定データや Undo を増やさない。
- 時計は「アニメーションの状態」、菱形は「現在時刻のキー」。現在の ReaMier のキー追加/削除と Envelope の意味は変えない。存在しない AE の機能をアイコンだけで作ったように見せない。外部編集に委ねた項目は `External Envelope` と表示し、内蔵キーと混同させない。
- Inspector の編集対象（Take / Track）を明示。未選択なら選択方法を一文で示す。検索は名前・カテゴリ・パラメーターを対象にし、適用済み効果の並びと内容は変えない。細い幅では見出しの低頻度コマンドを `…` へ移し、行の単位・値・アニメーション状態を残す。パラメーター宣言に UI の個別配色やフォントを許さない。

### 2. Project と Effects & Presets

- **Project：** 名前・種別アイコンを主役に、ラベル色は左端の小さなスウォッチだけ。広ければ長さ・使用回数などの列を追加、狭ければ詳細に移す。素材・コンポ・フォルダーの識別を色だけに頼らない。検索結果にフォルダーの場所を添え、検索解除で元の位置と選択に戻す。素材の順序がコンポの重なり順に見えないようにする。リンク切れ・プロキシは文字と印で表し、ドロップ先は枠か挿入線で示す（ファイル自体は移動しない）。
- **Effects & Presets：** 既存のエフェクト追加を、検索欄＋カテゴリ＋1 行 1 エフェクトのリストとして整理する。最初は Effect Controls の追加パネルとして共有し、独立ドック化は操作を検証してから。検索ゼロ・効果が適用できない選択の理由を表示。日本語 IME の変換確定 Enter で効果を適用しない。
- 高頻度操作は常時表示、削除・複製・並べ替えなどは行のコンテキストメニューにも置く。ドロップだけでしかできない操作を作らない。

### 3. Viewer とコンポジションタブ

- 上部はレビュー操作（A/B・比較）と表示操作（Fit / 100%、RGB、ROI、採色、Lock、OCIO）を小グループ化。下部は時間・表示倍率・描画経路・素材準備の状態。画像領域にボタンを常駐させない。幅不足は既存 #40 のページ切替または `…` で解決し、バーを二段にして映像面を削らない。
- 黒フレームは正常な画像になり得る。「未選択」「Video トラックなし」「素材の準備待ち」「処理中」「失敗」と混同させない。[診断案 #37](https://github.com/zkamiyama/ReaMier/pull/37) の状態を使い、詳細は任意に開く。GPU 経路表示は診断値であって、動画の準備完了を示す印ではない。
- Viewer の背景・UI テーマと、素材の画素・OCIO / EV / Gamma・書き出しは独立。明テーマでもマットは暗色のまま。ツールバーのホバー・テーマ切替だけで CPU リードバックやメディア再変換を始めない。
- アクティブな Composition タブは文字＋下線。Viewer Lock は別概念なので、固定中は錠と固定先のコンポ名を出す。ルートへ戻る操作と閉じる操作を分け、タブ幅が縮んでも名前全体はツールチップで確認できる。Arrange のフォーカスと既存保存セマンティクスを守る。

### 4. Settings / Status / Render

設定は左に区分、右にラベル／入力／短い補足。Status は素材、レンダー、環境の順に分け、「次に何をすればよいか」を先に出して長いログは折りたたむ。Render は REAPER の既存入口を使い、進行中／完了／失敗／中止を区別する。ログの緑だけで成功を表さない。 現段階では [REAPER 標準の Settings／Status メニューと短い区分別ダイアログ](docs/settings-status.md) でこの構造を提供する。独自ペインや Render 窓の置き換えは行わない。

## 配色・テーマ

値は ReaMier 独自の sRGB UI トークンであり、画像の色空間とは別。Project、Effect Controls、Viewer のクロームでは [Appearance](docs/appearance.md) から Dark / Light を切り替えられる。生成元は `assets/ui/appearance.json`。他のパネルや Follow REAPER はこの段階では未実装。

| トークン | Studio Dark（既定） | Studio Light | 用途 |
| --- | --- | --- | --- |
| `surface.app` | `#181A1D` | `#E8EBF0` | 作業領域の地 |
| `surface.panel` | `#202327` | `#F3F5F8` | パネルの地 |
| `surface.raised` | `#262A2F` | `#FFFFFF` | ヘッダー・メニュー |
| `surface.input` | `#171A1E` | `#FFFFFF` | 入力欄 |
| `line.divider` | `#363C45` | `#CED4DE` | 装飾用の境界線 |
| `line.control` | `#949EAC` | `#6B7585` | 操作の識別に必要な輪郭 |
| `text.primary` | `#E7EBF0` | `#222833` | 名称・編集値 |
| `text.secondary` | `#B2BAC6` | `#4C5869` | 単位・補足 |
| `text.disabled` | `#868D98` | `#667183` | 操作不能（理由は別に表示） |
| `accent.action` | `#82B8FF` | `#174E9E` | 編集可能・現在位置 |
| `state.hover` | `#2D333C` | `#E3E9F3` | ポインター下の面 |
| `state.selected` | `#304966` | `#D4E4FC` | 選択面 |
| `state.focus` | `#9CC8FF` | `#2059A6` | キーボードフォーカス |
| `status.warning` | `#F0C36D` | `#714802` | 警告 |
| `status.error` | `#FF9D9A` | `#962B29` | エラー |
| `status.success` | `#8ED8AF` | `#206144` | 完了 |
| `viewer.matte` | `#111214` | `#111214` | 画像の外側（固定） |

- `ReaMier > Settings > Appearance` を入口の案とする。Theme は `Studio Dark` / `Studio Light` / `Follow REAPER`。Follow REAPER は文書化されたホスト値で明暗分類ができる場合に既定2種を切り替えるだけ。REAPER テーマの RGB 値をパネルへ無条件にコピーしない。判定できない場合は Studio Dark。OS の高コントラスト配色との連携は未検証で、初版の保証に含めない。
- `Comfortable`（既定）と `Compact` を別軸とし、テーマで密度を変えない。設定は REAPER リソースプロファイルの永続 ExtState（提案：`ReaMier.Appearance`、スキーマ version 1）へ保存。RPP には入れない。未知・欠落値は既定へ戻す。見た目の変更でプロジェクトの dirty、Undo、メディア準備が発生しないこと。
- 文字 4.5:1、操作を識別する輪郭・アイコン・フォーカス 3:1 を設計下限にする。対象の実背景（通常・ホバー・選択）で測る。[WCAG 文字](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum)・[非文字](https://www.w3.org/WAI/WCAG22/Understanding/non-text-contrast) の基準を設計に借りるもので、デスクトップアプリ全体の適合表明ではない。装飾線は低コントラストでもよいが入力境界には使わない。選択は線や形も併用し、エラーはアイコン＋語、無効理由は補足または tooltip に出す。映像上のハンドルは明暗の二重線を基本にする。

## 寸法と文字

以下は 96 DPI 基準の論理 px。Win32/X11/REAPER 各経路で拡大を一度だけ適用し、描画とヒット判定は同じ座標から計算する。物理ピクセルへの丸めは境界でのみ行う。

| 項目 | Comfortable | Compact |
| --- | ---: | ---: |
| パネル内側の左右余白 | 12 | 8 |
| 機能グループ間 | 12 | 8 |
| 同グループ内 | 4 | 4 |
| 見出し行 | 32 | 28 |
| データ行 | 28 | 24 |
| アイコンの描画サイズ | 16 | 16 |
| アイコンボタンの有効領域 | 32×28 | 26×24 |
| 子グループの字下げ | 12 | 12 |
| 本文／補足／見出しの文字サイズ | 13 / 12 / 14 | 13 / 12 / 14 |
| 通常の角丸／境界／フォーカス線 | 3 / 1 / 2 | 3 / 1 / 2 |

4 px を基本に 4 / 8 / 12 / 16 / 24 の余白を使う。OS/ホストが使う UI サンセリフを使用し、日本語フォールバックを活かす。数値欄とタイムコードは等幅数字（未対応時は数値のみシステム等幅）を使う。文字列の幅は実際のフォントで測る。狭い幅では長いラベルを省略して全名を参照可能にするが、数値・単位・入力キャレットは欠けさせない。Effect Controls / Project は 280 px で操作を削除せず簡略化、480 px で補助操作・列を表示。文字拡大で収まらないならブレークポイントより実測幅を優先。

## SVG アイコン

**標準は [Lucide の公式カタログ](https://lucide.dev/icons/)。** 実装時に [lucide-icons/lucide](https://github.com/lucide-icons/lucide) のコミットを固定し、その時点の SVG を必要な分だけベンダリングする。上流は ISC が基本で、Feather 由来アイコンには MIT 表記があるため、[上流のライセンスと対象アイコン一覧](https://lucide.dev/license) を固定リビジョンで確認する。必要な著作権表示・ライセンス文をソースと配布物に残し、[第三者ライセンス](THIRD_PARTY_NOTICES.md)に追加。デザイン文書だけの段階では SVG は取り込まない。

| ReaMier の意味ID（案） | 候補（Lucide 名） |
| --- | --- |
| `expand`, `collapse`, `more`, `close` | chevron-right, chevron-down, ellipsis, x |
| `search`, `add`, `reset`, `import` | search, plus, rotate-ccw, upload |
| `folder`, `footage`, `lock`, `unlock` | folder, film, lock, lock-open |
| `animate`, `keyframe`, `pickColor`, `fit` | timer, diamond, pipette, maximize |
| `warning`, `error`, `success` | triangle-alert, circle-x, circle-check |

- 素材種別・標準操作は Lucide に統一。Viewer #40 の自作図形のうち A/B、Wipe、Difference、ROI、コンポなど、映像の意味が既製品で伝わりにくいものは ReaMier 固有セットへ。凡例を 1 つにし、同じ意味に別の図形を割り当てない。RGB、A/B、EV、OCIO、100% は文字を残す。
- 24×24 viewBox、原則 2 単位ストローク、角と端はラウンド、単色。16 px 表示で潰れる図形は簡略化する。アクティブは色だけでなく背景・輪郭・オン/オフの区別を持たせる。絵文字や記号フォントをボタンに使わない。アイコン単独ボタンは文字の tooltip、フォーカス・キー操作、実装基盤が対応する場合はアクセシブル名を付ける。
- 管理案：`assets/ui/icons/` に SVG 原本と来歴（意味ID、上流パス、固定 SHA、ライセンス、変更有無）。Lucide と自作のどちらも同じ描画工程を通す。CDN、ユーザー入力の SVG、外部参照・スクリプトは取り扱わない。

### SVG の描画と文字は別に直す

**先にアイコンを SVG＋アンチエイリアスにする。** [#40 の描画コード](https://github.com/zkamiyama/ReaMier/blob/7d77ee1e4afa2fab758dafe788e75c1d1d521499/src/host/viewer_window.cpp) は Win32 で GDI の `LineTo`、X11 で `XDrawLine` を使い、別ルートで文字を描く。直接描く線が階段状になるので、アイコンの出典やフォントを変えるだけでは解消しない。[Microsoft の GDI / Direct2D 解説](https://learn.microsoft.com/en-us/windows/win32/learnwin32/overview-of-the-windows-graphics-architecture)も、GDI の図形とテキストのアンチエイリアスを区別している。

1. **初版は SVG → ビルド時にアンチエイリアス済みの8-bitアルファマスク。** 例として [resvg](https://github.com/linebender/resvg) を固定した生成ツールの候補とし、同じ入力・同じサイズから同じピクセルを得る。16 論理 px のアイコンなら 100/125/150/175/200% で 16/20/24/28/32 物理 px をそれぞれ SVG 原本から生成する。サポート範囲で必要になり得る中間の整数サイズも生成対象にし、16 px のビットマップの拡大を通常経路にしない。生成物のサイズを計測し、作れるサイズと範囲外の挙動を実装PRで明記する。アンチエイリアスは輪郭の画素被覆率を保持し、鋭い角まで全体をぼかすフィルタでは代替しない。
2. **表示は同じマスクにテーマ色を付けてツールバーだけに合成。** Win32/X11/Lua の表示側は同じ元データから描く。アイコンIDと物理サイズでマスクを再利用し、必要なら配色後の画像を状態別にキャッシュする。DPI・テーマ変更で対応分だけ更新し、毎フレームSVGをパースしない。SVG レンダラーや WebView を配布物の実行時依存にしない。斜線や曲線をピクセルに丸めてから描かず、水平・垂直の軸線は小サイズで必要な箇所だけ描画を調整する。Viewer の映像側には触れず、フレームの読み戻しも増やさない。
3. **文字は別件。** ラベルまで荒い、文字幅や日本語のフォールバックが問題という場合に測り直す。Windows の候補は [DirectWrite](https://learn.microsoft.com/en-us/windows/win32/directwrite/direct-write-portal)、Linux は UTF-8 と日本語フォールバックを扱える描画系を別に評価。文字サイズ・ベースライン・日本語混植・IME を検証する。アイコンフォント化や SVG 化した文字で回避しない。

**アイコンの受け入れ基準：** Chevron（斜線）、錠（曲線）、ROI（水平・垂直）、採色（細部）の4種を、Windows / Linux 各実画面で 100/125/150/175/200%・Dark / Light を比較。原寸と最近傍で拡大したPNGを付ける。斜線・曲線には輪郭の中間アルファがあり、水平線の中心がにじまないこと、色・選択状態・押せる範囲が変わらないことを確認する。ドックと独立窓の間、および異なる DPI のモニター間で変形・二重スケールしないこと、UI だけの更新前後で Viewer の画素と描画経路が同じであることも確認する。

## 実装順と受け入れ

1. **Effect Controls 1 パネルで縦切り。** SVG アイコンはまず Viewer の4種で小さく比較してから共通部品へ移す。仮の共通トークンと基本部品を入れ、Expand・Bypass・入力・キー操作を実画面で確認。次に Project でも使えることを検証してから共通化を確定する。既存の [メニュー・数値編集 #36](https://github.com/zkamiyama/ReaMier/pull/36) と[Viewer #40]の置き換えではなく継承から始める。
2. **Project / Effects & Presets。** 日本語、長い名前、カテゴリ、検索ゼロ、オフライン素材、ドラッグとキーボードを確認。次に Viewer とタブの状態、最後に Settings / Status。
3. **PR で見るもの。** 同一の合成素材と設定で変更前後のスクリーンショットを添える。狭幅 280 / 広幅 480 px 以上、100/125/150/200% DPI、Windows REAPER x64 実機、Linux REAPER、ドックと独立窓、Dark / Light（実装済みの範囲）、日本語長文と IME。手元で試していない環境は明記する。
4. **TDD / Lean 4。** 狭幅でも操作に到達する、ヒット領域が重ならない、Esc で変更しない、1 操作 1 Undo、対象が途中で変われば別項目への書き込みをしない、テーマが出力フレームと設定値を変えない。幾何・状態遷移は単体／必要な境界は Lean と差分テスト、実際の描画・フォーカス・DPI・REAPER Undo はネイティブ実機試験。`bash formal/check.sh` と既存 CI を通し、形式検証をスクリーンショットの代わりにしない。

## 参照

- Adobe: [Workspaces, panels, and viewers](https://helpx.adobe.com/after-effects/desktop/get-started/get-familiar-with-the-interface/workspaces-panels-viewers.html) / [Effect Controls](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/effects-and-animation-presets/effects-animation-presets-overview.html) / [Project の素材管理](https://helpx.adobe.com/after-effects/desktop/work-with-footage-items/manage-footage-items/footage-items.html)。
- ReaMier 現行操作：[Workspace](docs/workspace.md) / [Effect Controls](docs/effects.md) / [Project](docs/project.md) / [描画経路](docs/preview.md)。

[Viewer #40]: https://github.com/zkamiyama/ReaMier/pull/40
