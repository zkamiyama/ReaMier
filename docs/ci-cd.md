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

ランタイムにはJSFX、拡張、Bridge、素材準備ツール、依存ライセンスを含めます。WindowsではMLTのcore／avformatとFFmpegも同梱します。診断に使うGPLの`melt`実行ファイルは配布しません。

Windowsの依存バイナリをキャッシュから取得した場合も、元ソース、固定vcpkg portsとpatch、構成記録を取得し、従来どおりSHA-512とマニフェストを検査します。試験用フォルダーからソースを分離し、同じReleaseにOS別の `ReaMier-*-x64-dependency-sources.zip` を添付します。配布用ZIPとセットアップにはライセンス、実行時に必要なスクリプト、ビルドに対応した `DISTRIBUTION-SOURCES.md` を残します。ソース不足、ハッシュ不一致、対応するタグ／コミット／ランタイムの構成記録の不一致があれば配布を失敗させます。

## Release

CMakeの版番号と一致する `vX.Y.Z` タグ（または同じ版番号に `-rc.1` などを付けたタグ）のpushでは同じビルド・試験を実行し、全ジョブが成功した場合にReleaseのドラフトを作ります。接尾辞があるタグはプレリリースとして扱います。公開用ZIPはその実行で試験したパッケージから作ります。Windows用セットアップはそのWindowsパッケージから作り、同じWindowsジョブで標準フォルダーとポータブルフォルダーへの導入・更新、REAPER実行中の拒否、設定の維持、全ファイルの一致を検査します。試験したタグと同じ ReaMier 本体ソース、OS別の対応依存ソース、全配布物のSHA-256一覧を添付し、Release本文に版別の直リンクを掲載します。ドラフトの確認後に公開できます。

`main` への push では、コミットメッセージの先頭が [ci.yml](https://github.com/zkamiyama/ReaMier/blob/main/.github/workflows/ci.yml) の Release ジョブに指定した文字列と一致し、依存ジョブがすべて成功すると自動公開します。リリース時は条件、タグ、タイトル、[リリースノート](release-notes.md)のバージョンをそろえます。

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
