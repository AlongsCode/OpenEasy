# iconv 编码转换支持库

基于 GNU libiconv 1.19.1（[vendor/libiconv](vendor/libiconv/)，LGPL 2.1+）的编码转换支持库，保留 GUID `{A0005538-9391-4dd9-B4D6-8EB7B9360F08}`、4 个命令槽及 116 个编码常量，支持 Windows x86/x64 与 Linux x64。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```

示例见 [iconv_demo.e](tests/iconv_demo.e)，ABI 回归测试见 [verify.cpp](tests/verify.cpp)。分发静态链接产物时需遵守 LGPL 2.1+ 第 6 节重链接条款。
