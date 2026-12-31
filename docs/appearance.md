# Appearance

既定の **Follow REAPER Theme** では、REAPER のテーマを変えると、Project、Effect Controls、Command Log と、Viewer のツールバーやステータス行の色も変わります。再生・録音中やドラッグ中に変えたテーマは、操作が終わってから反映されます。

各パネルはコンポジションタブと同じ Docker の背景色、未選択と選択の面色、各状態の文字色を使います。文字が読みにくいときは背景色を保ったまま文字の明暗を調整します。テーマの色を取得できないときは Studio Dark の配色を使います。

色を固定するには **ReaMier → Settings → Appearance** で Studio Dark または Studio Light を選びます。旧版でどちらかを選んでいた場合は、その設定を引き継ぎます。REAPER のテーマに合わせるには同じメニューで Follow REAPER Theme を選びます。

設定は REAPER のリソースプロファイルに保存され、同じプロファイルで開くすべてのプロジェクトに適用されます。設定がない場合や読み取れない場合は Follow REAPER Theme が選ばれます。配色を変えても RPP、Undo 履歴、ワークスペースの配置は変わりません。

## 配色を変えても維持される色と設定

- Project の素材ラベルの色とサムネイル
- Effect Controls の RGB 色見本、ランプ、カーブ、ホイールの描画色
- Viewer の映像、マット、OCIO、露出、Gamma
- REAPER 標準のツールバー、プロジェクトタブ、ドッキング枠、Arrange、ダイアログ

## 選択とキーボードフォーカス

選択中の項目やフォーカスの位置は、行の左端、ボタン下部、パネル上端の線でも区別できます。Project の一覧操作については[キーボードと行密度](project.md#キーボードと行密度)を参照してください。

Project と Effect Controls では、[REAPER の公開 gfx ウィンドウフラグ](https://www.reaper.fm/sdk/reascript/reascripthelp.html#gfx.getchar)でフォーカスの位置を確認します。フォーカスを強制移動しません。

## 配色を再生成する

開発時は `python tools/generate_ui_theme.py` で `assets/ui/appearance.json` から C++ と Lua の配色を再生成できます。`--check` を付けると、生成結果の差分と、文字・状態線・コントロールの背景に対するコントラストを検査します。画像やフォントの描画方法は変わりません。
