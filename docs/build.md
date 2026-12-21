# ソースからビルドする

C++17、CMake 3.24 以降、Ninja、Git を使います。リポジトリ直下で作業し、変更後は `bash formal/check.sh` も実行します。Lean のバージョンは `formal/lean-toolchain` に合わせます。

## Linux

CI と同じ構成では [MLT フォーク](https://github.com/zkamiyama/mlt) の `mlt/fork.sha` 指定コミットを使います。先に CI の Install build dependencies と Build MLT fork with avformat and placebo の手順で依存パッケージと MLT を導入し、`melt -query filters` で `placebo.render` を確認します。

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake --install build --prefix build/package
```

## Windows

PowerShell 7 と Visual Studio 2022 の x64 開発環境を使います。[CI 設定](https://github.com/zkamiyama/ReaMier/blob/main/.github/workflows/ci.yml) の Windows ランタイムジョブに沿って次の順で作業します。

1. `tools/build_loader.ps1` で専用ローダーを作成し、下記の環境変数を設定します。
2. `tools/build_mlt_windows.ps1` で MLT と依存ライブラリをビルドします。
3. Configure ステップの vcpkg、色管理、MLT の各パスを手元の出力先に合わせて CMake に渡し、ビルドと CTest を実行します。

## ビルドオプション

MLT・FFmpegを使わず、編集モデルとCLAPだけをビルドする場合は`-DREAMIER_BUILD_RENDERER=OFF -DREAMIER_BUILD_HOST=OFF`を指定できます。

レンダラーのビルドにはPython 3.9以降とSlang 2026.24.2が必要です。WindowsとLinuxのx64環境では、初回のCMake構成時にSlang SDKを取得し、SHA-256を照合します。手元のSDKを使う場合は `-DREAMIER_SLANG_ROOT=展開先` を指定します。利用時にSlang SDKをインストールする必要はありません。

GPU合成は既定でビルドします。CPUだけの構成にする場合は`-DREAMIER_BUILD_GPU=OFF`を指定します。GPU対応ビルドにはVulkan開発用ヘッダーとローダーが必要です。Windowsでは `./tools/build_loader.ps1 -Root C:\\build\\vk` を実行し、`VULKAN_SDK` に生成した `sdk`、`REAMIER_VK_PRIVATE` に `private` の絶対パスを指定します。
