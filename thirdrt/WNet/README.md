# WNet 局域网操作支持库

Windows 专用网络共享与驱动器映射支持库，保留 GUID `1F356293DD5846469639B8145EBEC9FE` 与 12 个成员命令（失败时 `取连接速度` 保持原版 32 位全 1 扩展为 `4294967295`）。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DWNET_BUILD_TESTS=ON
cmake --build out/win64 --target edk_dynamic edk_static wnet_test
ctest --test-dir out/win64 --output-on-failure
```
