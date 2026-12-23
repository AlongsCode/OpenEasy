# OPenGL 支持库

兼容易语言 5.9 的 Windows OpenGL 支持库（GUID `F05D3E4CE9E84d0f82332D62BAF6447F`），保留 126 个命令槽、166 个常量及 40 字节像素格式表，基于 WGL、OpenGL 与 GLU。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build out/win64 --target edk_dynamic edk_static verify_opengl
ctest --test-dir out/win64 --output-on-failure
```
