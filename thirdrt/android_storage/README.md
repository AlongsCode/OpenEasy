# android_storage（安卓文档存储支持库）

提供 SAF 系统文档/目录选择（`content://` 读写、新建/重命名/删除、持久化授权保留）及 MediaStore 导出到下载/相册目录（Android 10+ 后台发布，Android 9 回退系统另存，无需共享存储权限）。`文档.读取字节集` 默认上限 16 MiB。

- 构建：由 `scripts/sync-bin.ps1` / `edk/java/build-library.ps1` 打包为 AAR。
