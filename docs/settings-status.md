# Settings と Status

上部の **ReaMier** メニューから、変更する項目は **Settings**、確認する項目は **Status** に分けて開きます。

## Settings

- **Appearance**：Studio Dark / Studio Light。
- **Preview and Memory** ではメモリ上限、ディスクキャッシュ、LZ4、プレビュー縮小率、GPU バッファ上限を変更できます。**Video sync (ms)** で全プロジェクトの[プレビュー映像と音声のずれ](preview.md#映像と音声のずれを調整する)を調整します。**Disk GiB / Auto** で永続キャッシュの上限を GiB 単位で、**Cache parent** で保存先の親フォルダーを指定できます。[設定例](preview.md#再起動後もプレビューを再利用する)を参照してください。
- **Rendering Backend**：現在の設定にチェックが付きます。Automatic、CPU (Experimental)、GPU (Vulkan) から選びます。同じものを選んでもレンダラーを再初期化しません。設定値はリクエストであり、実際に使用されたバックエンドとは別です。

## Status

- **Overview**：スナップショットなし、対象ソースなし、準備中、要確認、準備済みを区別し、先に次の確認先を案内します。
- **Media Sources**：Ready、Preparing、Missing、Failed、Unsupported、アクティブなプレビュー用プロキシを個別に表示します。すべてのソースが Ready でも描画や書き出しの成功を意味しません。
- **Rendering**：設定した描画経路と、レンダーワーカーが記録した実績を分けて表示します。現在のプロジェクトと別のプロジェクトの Render 待機も区別します。未描画なら既定値を実績として表示しません。Viewer 専用の表示経路を計測する画面ではありません。
- **Environment**：FFmpeg / ffprobe、プレビューとメモリの現在値、利用できるランタイム情報を表示します。
- **Full Diagnostics**：従来の詳細表示です。Actions の「ReaMier: Show video preparation status」も引き続き使えます。

Status は読み取り専用で、プロジェクト、Undo、設定を書き換えません。これらは REAPER 標準のメニュー／ダイアログです。専用のドック、長いログのタブ／折りたたみ、書き出しダイアログの置き換えは行いません。Render の開始、実行、中止、および既存の準備待機フローは変更していません。
