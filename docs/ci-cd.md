# CI/CDと配布

## GitHub Actions

`main`へのpush、Pull Request、手動実行でビルドと試験を実行します。GitHub Actionsのホスト環境ではREAPER本体を起動せず、編集モデル、デコード、正規化、Bridgeのmock、ソース保存と復元、スナップショットの寿命を検査します。

| ジョブ | 実行する内容 |
| --- | --- |
| Linux / MLT / host extension | Ubuntu 24.04のMLT・FFmpegを使った全体ビルド、CTest、パッケージ作成 |
| Windows / MSVC / bridge | 編集モデルとCLAPのMSVCビルド、CTest |
| Windows / MSVC / MLT runtime | 固定コミットのMLT、vcpkg経由のFFmpeg、拡張全体、CTest、専用ランタイムと対応ソースの梱包 |

Windowsの依存ビルドにはソースアーカイブとバイナリのキャッシュを使います。キャッシュキーにはビルドレシピとvcpkg manifestを含めます。OSのrunner名だけを依存関係の固定とは扱いません。

パッケージにはJSFX、拡張、Bridge、素材準備ツール、依存ライセンスを含めます。WindowsではMLTのcore／avformatとFFmpegを同梱し、元ソースのアーカイブ、固定vcpkg portsとpatch、構成の記録も含めます。依存バイナリをキャッシュから取得した場合も、六つの依存ライブラリの元ソースを別に確保します。元ソースのSHA512と、配布一覧のSHA256を検査し、不足や不一致があればパッケージ作成を失敗させます。診断に使うGPLの`melt`実行ファイルは配布用ランタイムに入れません。

## Release

`v*`タグのpushでは同じビルド・試験を実行し、全ジョブが成功した場合にReleaseのドラフトを作ります。公開用ZIPはその実行で試験したパッケージから作り、ソースのアーカイブとSHA-256一覧を添付します。ドラフトの確認後に公開できます。

workflowを追加したことと、Releaseを実際に発行したことは別です。タグを作成していない段階ではReleaseは発行されません。

## REAPERを起動する試験

`host-tests.yml`は手動実行専用です。`self-hosted, Windows, X64, reamier-reaper`のラベルを付けた専用runnerと、正当に利用できるREAPERのインストールを用意します。Pull Requestからは実行しません。

runnerに次の環境変数を設定します。

| 変数 | 指定するもの |
| --- | --- |
| `REAMIER_REAPER` | REAPERの実行ファイル |
| `REAMIER_RUNTIME_PREFIX` | ビルドレシピで生成したMLT・FFmpegのSDK／ランタイムprefix |
| `REAMIER_HOST_TEST_ROOT` | 試験専用の永続フォルダー |

Python、CMake、Ninja、Git、PowerShell 7、Visual Studio 2022のC++開発環境も必要です。workflowは`main`をビルドし、その成果物でnative試験を実行します。REAPERの認証・評価状態を初期化する処理はありません。

FXとEnvelopeの識別、MP4の映像、SoundのPCM、BezierのSplitとUndo、抽出したWAVと元映像の対応を試験します。素材はrunner上で生成します。

試験は通常の作業用リソースフォルダーを使わず、指定した試験フォルダーを再利用します。REAPERのライセンスファイルや資格情報をリポジトリへ保存する必要はありません。
