# 第三方支持库清单

本目录存放仓库内维护的支持库，构建清单见 [scripts/thirdrt.json](../scripts/thirdrt.json)，开发均直接引用 [仓库内的 EDK](../edk/README.md)。

## 构建与校验

- Windows（在对应位宽的 VS 开发者命令行中执行）：
  ```powershell
  .\scripts\build-thirdrt.ps1 -Platform win64 -Libraries BmpOperate,mvision
  ```
- Linux x64（需准备 glibc 2.28 sysroot 与 WSL 环境）：
  ```powershell
  .\scripts\build-thirdrt.ps1 -Platform linux-x64-glibc -Libraries EThread,EDataStructure,eCalc
  .\scripts\sync-bin.ps1
  python -X utf8 .\scripts\test_matrix.py --bin .\bin --full
  ```
- 原版 `xplib` 与 `mysql`、`twain` 与 `EVectorAFrame` 分别共用 GUID；新版为 `xplib` 和 `twain` 分配了独立 GUID，旧工程由 [library_identity.hpp](../eobjparse/include/eobjparse/library_identity.hpp) 按文件名和历史 GUID 配对。

## 源码与标识

| 库 | 实现 | GUID |
| --- | --- | --- |
| [BmpOperate](BmpOperate/README.md) | Rust | `42305932-06E6-47a5-AC79-8BDCDC58DF61` |
| [CnCalendar](CnCalendar/README.md) | C++ | `{18C0788E-59AE-4112-B452-6BF0C1B727FB}` |
| [cncnv](cncnv/README.md) | C++ | `63AA4BEA120C4DABAD567115556DE054` |
| [CodeStyleEdit](CodeStyleEdit/README.md) | C++ | `{E5E6A8E356A843bd94609DDD678BD6D8}` |
| [commobj](commobj/README.md) | C++ | `{A068799B-7551-46b9-8CA8-EEF8357AFEA4}` |
| [console](console/README.md) | C++ | `1E86AA0150514527BB567CD22F3733C8` |
| [DeelxRegEx](DeelxRegEx/README.md) | C++ | `6CE139EAF3484af3AE10E402BB263AB8` |
| [downlib](downlib/README.md) | Rust | `80CF4A6B3E09425bA57935A3A0E4C473` |
| [dp1](dp1/README.md) | C++ | `4BB4003860154917BC7D8230BF4FA58A` |
| [eAPI](eAPI/README.md) | C++ | `F7FC1AE45C5C4758AF03EF19F18A395D` |
| [eCalc](eCalc/README.md) | C++ | `306AA9E31B5940399723021A0D782077` |
| [EChartBar](EChartBar/README.md) | C++ | `9A3F84D7FDEB4a0486F2711D5104B7F7` |
| [eCompress](eCompress/README.md) | Rust | `7B68736E818E41c5A28B0AE4D43C128C` |
| [EDataStructure](EDataStructure/README.md) | C++ | `0AFF5F28B2CB42ce906AA27D6E485457` |
| [eDB](eDB/README.md) | C++ | `46E94341933A462383A4DE26B146322C` |
| [EdirectX](EdirectX/README.md) | C++ | `81690053A86045bf9E362F5DE0BC4095` |
| [edroptarget](edroptarget/README.md) | C++ | `{9DA96BF9CEBD45c5BFCF94CBE61671F5}` |
| [eGrid](eGrid/README.md) | C++ | `0B4337DA651B4b619ACF61334A7E8B47` |
| [eImgConverter](eImgConverter/README.md) | Rust | `8FA3AA46276847db8F28E57E7FB97B7F` |
| [EInterProcess](EInterProcess/README.md) | Rust | `FC8D8B0C3B5A44e78572B3FED401E9CA` |
| [ELogoPanel](ELogoPanel/README.md) | C++ | `{23A4E57BA5304de090D70C8962302C3B}` |
| [eMMedia](eMMedia/README.md) | C++ | `824F144B108A4bcbB966F45670D42A00` |
| [emq](emq/README.md) | Rust | `95c6b8147d0e4a62b3e94f7a2c8d1e06` |
| [eobs](eobs/README.md) | Rust | `b4d7c2905f3a4e189a6c8e2d1b7f4a04` |
| [eproto](eproto/Cargo.toml) | Rust | `e7f4a2198c3d4b6ea10592f834c6d701` |
| [es3](es3/README.md) | Rust | `a8e1f4536b2c4d978c4a1d5e9f3b2c05` |
| [ESpeechEngine](ESpeechEngine/README.md) | C++ | `4AA6F3ADE9264fbe8B618A1FCD60364F` |
| [esql](esql/README.md) | Rust | `c9a3f7624e1b4d85a7291f0b63e8c403` |
| [ESSLayer](ESSLayer/README.md) | Rust | `931A3D5BC194493f97A2830FE4D7A32D` |
| [EThread](EThread/README.md) | C++ | `5F99C1642A2F4e03850721B4F5D7C3F8` |
| [EVectorAFrame](EVectorAFrame/README.md) | C++ | `730FA7B73AAB409a8554F9553CF2DD87` |
| [ewizard](ewizard/README.md) | Rust | `F4252F5EB88342579B4E216FC410E5D7` |
| [EXMLParser](EXMLParser/README.md) | C++ | `BE2297B7415349c8A55BC9DFEB6DD11A` |
| [Exmlrpc](Exmlrpc/README.md) | Rust | `A36CFD538657479eBD7C0D287BBB3D95` |
| [ExtMenu](ExtMenu/README.md) | C++ | `9909FBB013704cfa8FE7E739DB7172DE` |
| [Figures](Figures/README.md) | C++ | `{A00037C3-C1F8-4ae7-A724-475B2314045E}` |
| [HtmlView](HtmlView/README.md) | C++ | `5014D8FA6DCA40b68FA626D8183666EB` |
| [iconv](iconv/README.md) | C++ / C | `{A0005538-9391-4dd9-B4D6-8EB7B9360F08}` |
| [iext](iext/README.md) | C++ | `27bb20fdd3e145e4bee3db39ddd6e64c` |
| [iext2](iext2/README.md) | C++ | `AF6AD80AA4244A59AFB3D83ECF5173CC` |
| [iext3](iext3/README.md) | C++ | `{B6F7542F-B8FE-46a8-9605-98856A687097}` |
| [iext5](iext5/README.md) | C++ | `{E5000198-4471-40e2-92BC-D0BA075BDBB2}` |
| [iext6](iext6/README.md) | C++ | `{E60056EA-07A8-4bf5-B6F0-DF05DE6FAE1F}` |
| [internet](internet/README.md) | Rust | `707ca37322474f6ca841f0e224f4b620` |
| [jedi](jedi/README.md) | C++ | `{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}` |
| [mvision](mvision/CMakeLists.txt) | C++ | `a4c9e71b30f248d59e612026mvisionw` |
| [mysql](mysql/README.md) | Rust | `7F54B9CE8887428dBA9CEEB94CEF4C72` |
| [OPenGL](OPenGL/README.md) | C++ | `F05D3E4CE9E84d0f82332D62BAF6447F` |
| [pop3](pop3/README.md) | Rust | `6639134E82344637A71AB1D6B70C2051` |
| [redis](redis/README.md) | Rust | `d2b8e5417a9c40f3b6182c9e50a4f302` |
| [RegEx](RegEx/README.md) | C++ | `684944CB04624eb7BD5412A519421D34` |
| [script](script/README.md) | C++ | `EDF19861DC454d15BA0B9E3FF9CA4F57` |
| [shell](shell/README.md) | Rust | `52F260023059454187AF826A3C07AF2A` |
| [shellEx](shellEx/README.md) | C++ | `DA19AC3ADD2F4121AAD84AC5FBCAFC71` |
| [sock](sock/README.md) | C++ | `A6B983789F624b2cBDFD7D671249C097` |
| [spec](spec/README.md) | C++ | `A512548E76954B6E92C21055517615B0` |
| [sqlite3](sqlite3/README.md) | C++ | `{E5D631FE-E3C9-4eb3-A687-C89598FE6691}` |
| [twain](twain/README.md) | C++ | `064F904F7E3042C7AB1F506C05BA5A11` |
| [vclbase](vclbase/README.md) | C++ | `{6793B367-79D9-43F3-88B7-5EB6CF04B618}` |
| [webview2](webview2/README.md) | C++ | `7A3C5E1B2D4F4A6E9B8C0D1E2F3A4B5C` |
| [WNet](WNet/README.md) | C++ | `1F356293DD5846469639B8145EBEC9FE` |
| [xplib](xplib/README.md) | Rust | `C8DC5E2D48DB4967B7FDDB6E6816E454` |
