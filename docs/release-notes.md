# ReaMier v0.26.0

映像編集用のパネルを見直し、素材準備や黒画面の切り分けに使える Command Log を追加しました。

- **Effect Controls**: 幅の狭いドックでも値・キー・選択肢を操作しやすくなりました。検索付きのエフェクト追加、Houdini 風の中ボタンドラッグ、カラーラベル、HDR 対応のカラーピッカー、Gradient Ramp 編集を追加・改善しました。対応するスカラーや固定長ベクトルは、最初の明示的なキー操作で REAPER のエンベロープにつながります。専用ウィジェットには内部キーのものもあります。
- **Project／Viewer／Settings**: Dark／Light テーマ、Project の行間とキーボード操作、Viewer のツールバー、設定の分類と状態表示を改善しました。
- **Command Log**: Video／Compositing に追加されます。閉じたときは **ReaMier → Panels → Show Command Log** で開けます。素材の有効判定、準備、デコード、Viewer への表示までを追跡できます。**Windows で一部の環境の MP4 が黒くなる問題を修正したリリースではありません。** 素材は Video トラックに置き、クリップ内にカーソルを合わせてから、ログで止まった段階を確認してください。

**既存プロジェクトを開く前に RPP をコピーしてください。** この版で保存した Gradient Ramp、対応ベクトルのエンベロープなどの編集データは、旧版で読み込めない場合があります。旧版へ戻すときは、更新前のコピーを使ってください。

Windows は **ReaMier → Check for Updates...** から更新できます。手動で更新する場合は、プロジェクトを保存し、REAPER を終了してから `ReaMier-windows-x64-setup.exe`（未署名）を実行してください。ポータブル版は `reaper.ini` のあるリソースフォルダーを選びます。Windows／Linux の ZIP、対応するソースと SHA-256 一覧も添付します。
