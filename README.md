# ReaMier

ReaMier は REAPER の Arrange で映像を編集する拡張です。Video トラックで映像を合成し、Sound トラックで音声を再生します。映像のキーフレームは Effect Controls で編集し、必要な項目だけ REAPER の Envelope に公開できます。

## 最初の動画を書き出す

1. [Windows セットアップ](https://github.com/zkamiyama/ReaMier/releases/latest/download/ReaMier-windows-x64-setup.exe) または [各 OS 向けの ZIP](https://github.com/zkamiyama/ReaMier/releases/latest) を入手し、[インストール手順](docs/install.md)に従って REAPER を再起動します。
2. **ReaMier → Workspace → Video** を選びます。**ReaMier → Create → Video Track** でトラックを作り、動画を配置します。音声も必要な場合は [Sound への配置](docs/project.md)を確認してください。
3. アイテムを選択して `Show Effect Controls` で調整し、`Prepare video and open Render` で書き出します。

## 使い方

- [映像と音声の設定、素材の準備](docs/editing.md)
- [ツールバー、ワークスペースと Viewer](docs/workspace.md)
- [キーフレーム、Envelope、Time Remap](docs/effects.md) · [エフェクト一覧](docs/slang-effects.md)
- [テキスト、シェイプ、Cloner とイージング](docs/motion.md)
- [調整レイヤー、フォルダー、親子付け](docs/layers.md)
- [Project パネル、プロキシ、コンポジション](docs/project.md)
- [描画設定とキャッシュ](docs/preview.md) · [書き出しと制約](docs/export.md)

## 開発と配布

[ビルド](docs/build.md) · [設計](docs/architecture.md) · [試験](docs/testing.md) · [CI と配布](docs/ci-cd.md) · [変更点](docs/release-notes.md)

ReaMier は [GPL-3.0-or-later](LICENSE) で提供します。依存ライブラリの条件は[第三者ライセンス](THIRD_PARTY_NOTICES.md)を参照してください。
