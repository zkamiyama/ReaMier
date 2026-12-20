# ReaMier v0.16.0

Windows x64 版は専用の Khronos Vulkan Loader と Lavapipe を同梱します。システムに Vulkan がない環境でも拡張を読み込めます。UserPlugins 以下のディレクトリ構造を保って更新してください。

Auto はハードウェア Vulkan、Lavapipe、Slang CPU（Experimental）の順に描画を試みます。専用ローダーが欠落している場合や必要な関数がそろわない場合は CPU 描画に切り替えます。
