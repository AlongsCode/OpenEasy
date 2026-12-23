# android_service（安卓后台服务支持库）

提供 DownloadManager 下载、通知与渠道、JobScheduler 定时通知（间隔 >= 900s，编号 1–65535）及前台数据同步。回调经 ERT 投递至 AlGUI 界面线程，仅使用应用专属外部存储（无需共享存储权限）；AAR 已声明网络、通知及前台服务权限。

- 构建：`.\edk\java\build-library.ps1 -Source .\thirdrt\android_service -Name android_service`（JDK 17 + Android SDK 35+，发行构建由 `scripts/sync-bin.ps1` 自动执行）。
