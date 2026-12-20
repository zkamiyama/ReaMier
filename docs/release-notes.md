# ReaMier v0.15.0

Windows x64 版に Mesa Lavapipe 26.3.2 を同梱しました。Auto はハードウェア Vulkan、ソフトウェア Vulkan、Slang CPU（Experimental）の順に同じフレームを描画します。

Windows では VK_LUNARG_direct_driver_loading 対応の Vulkan ローダーが必要です。ドライバーをシステムに登録する必要はありません。Linux のソフトウェア描画にはシステムの Vulkan ドライバーを使います。CPU を明示的に選ぶ既存の設定は維持されます。
