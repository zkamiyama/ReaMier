# Appearance

**ReaMier → Settings → Appearance** から **Studio Dark**（既定）または **Studio Light** を選びます。開いている Project、Effect Controls、Viewer の操作部分にすぐ反映されます。選択中の項目とフォーカスは色だけでなく、行の左端やボタン下部、パネル上端の線でも区別できます。

- 設定は REAPER のリソースプロファイルに保存されます。RPP、Undo、ワークスペース配置には入りません。別のプロジェクトを開いても同じプロファイルのテーマを使用します。設定がない、または認識できない場合は Studio Dark です。
- 切り替わるのは Project と Effect Controls の操作部分、および Viewer のツールバー／ステータス行です。素材のラベル色・サムネイル、Effect Controls の RGB 色見本・ランプ・カーブ・ホイールの描画色、Viewer のフレーム・マット・OCIO・露出・Gamma、REAPER のドッキング枠・Arrange・標準ダイアログは変わりません。
- REAPER 標準のツールバーとプロジェクトタブ、REAPER テーマへの追従、Project 以外の表示密度・キーボードナビゲーションは対象外です。Project では、テーマとは別に [行密度と一覧のキーボード操作](project.md#キーボードと行密度) を使えます。
- キーボードフォーカスの表示には、Project と Effect Controls で [REAPER の公開 gfx ウィンドウフラグ](https://www.reaper.fm/sdk/reascript/reascripthelp.html#gfx.getchar) を使います。フォーカスを強制移動しません。

色の正本は `assets/ui/appearance.json` です。`python tools/generate_ui_theme.py` で C++ と Lua の配色を再生成できます。`--check` は生成差分と、実際に使う文字・状態線・コントロールの前景／背景ペアのコントラストを検査します。画像やフォントのレンダリングを変更するものではありません。
