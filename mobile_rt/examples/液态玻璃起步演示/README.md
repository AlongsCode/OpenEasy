# 液态玻璃起步演示（Android & HarmonyOS 原生示例）

本例程展示易镜 `e26` 移动原生界面设计器的完整 Pulsr 液态玻璃组件组合，单份源码可同时编译生成 Android（Jetpack Compose `.kt`）与 HarmonyOS NEXT（ArkUI `.ets`）代码。

## 包含组件

- `横向布局` + `文本` + `胶囊标签`（顶部标题与明暗切换）
- `呼吸光晕评分`（发光评分环 + 双子指标卡）
- `香槟洞察卡`（暖金洞察提示卡 + 操作按钮）
- `液态玻璃卡片` + `进度条`
- `主操作按钮`（响应式计数与副标题眉标）
- `底部悬浮玻璃导航栏`

## 使用方式

1. 在易镜 IDE 中打开 `液态玻璃起步演示.eproj`，即可进入手机可视化设计器实时预览、点选修改属性或查看 `.ui.ez` 双向同步。
2. 命令行编译验证：

```powershell
.\bin\tools\openeasy-mobilec.exe compile mobile_rt\examples\液态玻璃起步演示\液态玻璃起步演示.eproj --target android -o out\android
.\bin\tools\openeasy-mobilec.exe compile mobile_rt\examples\液态玻璃起步演示\液态玻璃起步演示.eproj --target harmony -o out\harmony
```
