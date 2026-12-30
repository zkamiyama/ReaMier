# CI/CDと配布

## GitHub Actions

`main`へのpush、Pull Request、手動実行でビルドと試験を実行します。GitHub Actionsのホスト環境ではREAPER本体を起動せず、編集モデル、デコード、正規化、Bridgeのmock、ソース保存と復元、スナップショットの寿命を検査します。

| ジョブ | 実行する内容 |
| --- | --- |
| formal | Lean の証明と C++ の差分テスト |
| Linux / MLT / host / software Vulkan | Ubuntu 24.04 で MLT フォークをビルドし、CTest と Mesa のソフトウェア Vulkan で検証 |
| Windows / MSVC / bridge | 編集モデルとCLAPのMSVCビルド、CTest |
| Windows / MSVC / MLT runtime | 固定コミットのMLT、vcpkg経由のFFmpeg、拡張全体、CTest、専用ランタイムと対応ソースの梱包 |

Windowsの依存ビルドにはソースアーカイブとバイナリのキャッシュを使います。キャッシュキーにはビルドレシピとvcpkg manifestを含めます。OSのrunner名だけを依存関係の固定とは扱いません。

通常のLinuxジョブではMesaのソフトウェアVulkanでSlangから生成したSPIR-Vを実行し、CPU用の生成コードと画素を比較します。GPUの無い環境でCPU fallbackしただけの結果を、シェーダー試験の成功として扱いません。Vulkanのベンダー／デバイス名／バージョン、実行経路、比較結果は診断JSONとしてartifactへ保存します。

## 物理GPUの試験

`gpu-hardware.yml`は手動実行専用です。`main`のみを対象にし、LinuxまたはWindowsを選択します。runnerには`self-hosted`、OS名、`X64`、`reamier-gpu`のラベルを付けます。REAPER本体は不要です。

| 環境 | 必要なもの |
| --- | --- |
| Linux | C++17、CMake、Ninja、Python、MLT 7の開発環境、FFmpeg、Vulkan開発環境と物理GPU用ドライバー |
| Windows | Visual Studio 2022のx64環境、PowerShell 7、CMake、Ninja、Python、`REAMIER_RUNTIME_PREFIX`で指定したMLT runtime、Vulkan SDKと物理GPU用ドライバー |

CUDAが利用できることだけでは、この試験の要件を満たしたことにはなりません。`--device hardware`はsoftware rendererやCPU fallbackを検出すると失敗します。通常CIのMesaの結果とは別のartifactに保存します。

GitHubが提供するGPU付きlarger runnerを使う選択肢もあります。公式の一覧にはLinux／WindowsのTesla T4が掲載されています。利用には対象となる組織プランとrunner設定が必要で、公開リポジトリでも通常runnerと同じ無償扱いにはなりません。現在のworkflowはself-hosted向けで、有料runnerの作成や割当ては行いません。条件と料金は[larger runnerの仕様](https://docs.github.com/en/actions/reference/runners/larger-runners)と[料金表](https://docs.github.com/en/billing/reference/actions-runner-pricing)を確認してください。

この実装時点では、物理GPUの実行記録はありません。software試験の成功は実GPUのドライバー互換性や処理速度の保証を含みません。

## パッケージ

Windows のセットアップと手動インストール用 ZIP は、同じビルドの拡張、Bridge、JSFX、素材準備ツール、専用ランタイム、ライセンス文書を使います。セットアップは `DependencySources/` だけを除外し、同じリリースの ZIP と本体ソースへのリンクを記した `docs/release-notes.md` をインストールします。

ZIP の `DependencySources/` には MLT、FFmpeg、Mesa などのソースと、固定した vcpkg のポート、パッチ、ビルド手順を収録します。ビルドでキャッシュを使った場合も、依存ソースの一覧とランタイム側の記録を照合します。必要なファイルの欠落やハッシュの不一致があれば配布を停止します。診断用の `melt` は配布しません。

## Release

`v*`タグのpushでは同じビルド・試験を実行し、全ジョブが成功した場合にReleaseのドラフトを作ります。公開用ZIPはその実行で試験したパッケージから作ります。Windows用セットアップはそのWindowsパッケージから作り、同じWindowsジョブで標準フォルダーとポータブルフォルダーへの導入・更新、REAPER実行中の拒否、設定の維持、インストール対象ファイルの一致を検査します。新規インストールでは依存ソースを展開しないこと、更新時には以前のソースを残すことも確認します。ソースアーカイブと、セットアップを含む配布物のSHA-256一覧を添付します。ドラフトの確認後に公開できます。

`main` への push では、コミットメッセージの先頭が [ci.yml](https://github.com/zkamiyama/ReaMier/blob/main/.github/workflows/ci.yml) の Release ジョブに指定した文字列と一致し、依存ジョブがすべて成功すると自動公開します。リリース時は条件、タグ、タイトル、[リリースノート](release-notes.md)のバージョンをそろえます。 対応する `release/vX.Y.Z` ブランチからの Pull Request では先に同じ配布用ファイルを作って検証しますが、公開やタグ作成は行いません。公開時は GitHub にアップロードされたドラフトの全ファイル名、サイズ、SHA-256 を照合し、本体と依存ライブラリのソースへのリンクが同じタグを指していることも確認します。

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
