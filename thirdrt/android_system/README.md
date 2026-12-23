# android_system（安卓系统支持库）

提供应用/设备/显示信息、短提示与振动、剪贴板、网络与电量监听、活动生命周期、应用/系统广播、运行时权限申请及文件分享/打开。事件投递至 AlGUI 界面线程；默认声明网络状态与振动权限。接收外部应用分享需通过 `--manifest-overlay` 注册 `SEND` / `SEND_MULTIPLE` intent-filter。

- 构建：`.\edk\java\build-library.ps1 -Source .\thirdrt\android_system -Name android_system`。
