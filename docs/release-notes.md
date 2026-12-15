# ReaMier v0.1.1

再生中に一部の動画が読めなくなっても、ほかの映像をプレビューできます。書き出しの準備では欠損をエラーとして知らせます。レンダー開始後のデコード失敗ではREAPERがファイルを残すことがあります。エラーが出た場合は素材を復旧し、再度書き出してください。

## 編集と書き出し

- プロジェクトと異なるFPSの書き出しやフレーム間のスクラブに対応しました。Envelope値は線形補間します。
- Soundアイテムが選択されていても、選択中のVideoトラックに映像FXを追加できます。
- 入れ子のSection Sourceの開始位置と逆再生を反映します。
- 色変換時に透過を保持します。出力は引き続き8bit SDRです。
- キャッシュの破損を検出すると、退避して再生成します。退避分はディスクに残ります。

## REAPERのAction Listに追加した操作

- `ReaMier: Clear original video association for selected items` で元映像の指定を解除できます。
- `ReaMier: Clear all Video solos` で映像Soloを一括解除できます。
- `ReaMier: Toggle Sound video background` でSound側の映像の表示を切り替えられます。

WindowsまたはLinux用のZIPを選び、同梱のREADMEに従って拡張本体・CLAP・JSFX・素材変換ツールを一緒に更新してください。
