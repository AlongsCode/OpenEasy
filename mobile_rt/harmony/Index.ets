/**
 * @openeasy/mobile-rt — OpenEasy HarmonyOS NEXT (API 12+) Core, Stdlib & Frosted Glass UI Runtime
 *
 * Barrel entry exporting all Core modules (`EMath`, `EText`, `EBytes`, `EDateTime`,
 * `ECollections`, `EAsync`, `EStorage`, `ESystem`, `MiniErtNapi`), OS-Native Support Libraries
 * (`EPermission`, `EMedia`, `EBluetooth`, `EDialogs`), and Frosted Glass
 * ArkUI components (`ETheme`, `E毛玻璃卡片`, `EPulsrScoreHero`, `EBiometricScoreRing`,
 * `EClinicalRangeBar`, `EElasticPullToRefresh`, `EQuickWidgets`, `EFormControls`) with 1:1 API isomorphism
 * to OpenEasy Android `:core` + `:stdlib` + `:ui`.
 */

// ==================== Core Runtime ====================

export {
  EMath,
  取绝对值,
  四舍五入,
  求次方,
  求平方根,
  取随机数,
  取整,
  绝对取整,
  夹紧,
  位与,
  位或,
  位异或,
  位取反,
  取十六进制文本,
  数值到金额
} from './src/main/ets/core/EMath';

export {
  EText,
  取文本长度,
  取文本左边,
  取文本右边,
  取文本中间,
  寻找文本,
  倒找文本,
  分割文本,
  合并文本,
  子文本替换,
  删首空,
  删尾空,
  删首尾空,
  删全部空,
  到大写,
  到小写,
  取重复文本,
  是否包含,
  是否前缀,
  是否后缀,
  正则匹配,
  正则提取全部
} from './src/main/ets/core/EText';

export {
  EBytes,
  到字节集,
  整数到字节集,
  字节集到文本,
  取字节集长度,
  取字节集左边,
  取字节集右边,
  取字节集中间,
  寻找字节集,
  子字节集替换,
  拼接字节集,
  Base64编码,
  Base64解码,
  Hex编码,
  Hex解码,
  取SHA256字节集,
  取SHA256
} from './src/main/ets/core/EBytes';

export {
  EDateTime,
  取现行时间戳,
  取现行毫秒时间戳,
  时间到文本,
  文本到时间,
  文本到时间或空,
  增减天数,
  增减小时,
  取时间间隔秒,
  取星期几,
  是否同一天
} from './src/main/ets/core/EDateTime';

export {
  E列表,
  E字典,
  EJson,
  EJson值
} from './src/main/ets/core/ECollections';

export {
  EAsync,
  启动异步,
  启动IO异步,
  切回主线程,
  延时,
  E事件频道,
  E事件总线
} from './src/main/ets/core/EAsync';

export {
  E本地配置,
  E文件
} from './src/main/ets/core/EStorage';

export {
  ESystem,
  E屏幕尺寸,
  E倾角结果,
  E水平仪读数,
  E水平仪传感器
} from './src/main/ets/core/ESystem';

export {
  MiniErtNapi,
  MiniErtNative,
  EMiniErtNapiModule
} from './src/main/ets/core/MiniErtNapi';

// ==================== Frosted Glass ArkUI ====================

export {
  E主题色板,
  ELabPalette,
  E浅瓷白主题,
  LightPorcelainPalette,
  E暖炭黑主题,
  DarkCarbonPalette,
  E主题存储键,
  E主题控制器,
  取全局主题控制器,
  取当前主题色板,
  eScoreAccentColor,
  颜色到CanvasRGBA,
  取画布渐变色停
} from './src/main/ets/ui/ETheme';

export {
  E毛玻璃卡片,
  EFrostedCard,
  E香槟洞察卡,
  EChampagneInsightCard,
  E主操作按钮,
  EPrimaryActionButton,
  E胶囊标签,
  EPillBadge,
  // 兼容外部旧导入名称（统一指向 E毛玻璃卡片）
  E毛玻璃卡片 as E液态玻璃卡片, E毛玻璃卡片 as ELiquidGlassCard
} from './src/main/ets/ui/EFrostedCard';

export {
  EPulsrScoreHero,
  E呼吸光晕评分
} from './src/main/ets/ui/EPulsrScoreHero';

export {
  EBiometricScoreRing,
  E评分环
} from './src/main/ets/ui/EBiometricScoreRing';

export {
  EClinicalRangeBar,
  E临床三色条
} from './src/main/ets/ui/EClinicalRangeBar';

export {
  EElasticPullToRefresh,
  E弹性下拉刷新
} from './src/main/ets/ui/EElasticPullToRefresh';

export {
  EDockItem,
  E导航项,
  EQuickFabItem,
  E快捷菜单项,
  EFloatingGlassDock,
  E底部悬浮玻璃导航栏,
  EStaggeredQuickFab,
  E逐层上浮悬浮菜单,
  EHoldToConfirmDial,
  E长按确认表盘
} from './src/main/ets/ui/EQuickWidgets';

export {
  E输入框,
  EGlassTextField,
  E开关,
  EGlassSwitch,
  E滑块,
  EGlassSlider
} from './src/main/ets/ui/EFormControls';

// ==================== Standard Support Libraries (stdlib) ====================

export {
  E权限类型,
  E权限检查适配器,
  E权限
} from './src/main/ets/stdlib/EPermission';

export {
  E图片信息,
  E图片工具
} from './src/main/ets/stdlib/EMedia';

export {
  E蓝牙设备,
  E蓝牙适配器,
  E蓝牙
} from './src/main/ets/stdlib/EBluetooth';

export {
  E确认弹窗,
  E底部玻璃弹窗,
  E顶部轻提示,
  E进度条,
  E加载等待遮罩
} from './src/main/ets/stdlib/EDialogs';
