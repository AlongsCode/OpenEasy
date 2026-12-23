//! 数据类型 1「PPT文稿」 (PPTPresentations)

use edk::abi::*;

static CMDS_INDEX: [i32; 28] = [5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32];

static PROPERTIES: [UnitProperty; 73] = edk::edk_host_public_props![
    edk::edk_unit_prop!("幻灯片数量", "SlideCount", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前文稿(Presentation)中幻灯片的数量"),
    edk::edk_unit_prop!("幻灯片索引", "SlideIndex", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前指向的幻灯片的索引"),
    edk::edk_unit_prop!("隐藏幻灯片", "SlideHidden", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前\"幻灯片索引\"所指向的幻灯片是否隐藏"),
    edk::edk_unit_prop!("幻灯片版式", "Layout", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前\"幻灯片索引\"所指向的幻灯片的幻灯片版式，使用枚举常量\"幻灯版式\""),
    edk::edk_unit_prop!("图形索引", "ShapeIndex", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "当前指向的图形(Shape)的索引。该方法为运行时只写属性，读取的值无意义。"),
    edk::edk_unit_prop!("黑白视图", "BWView", PropertyKind::BOOL, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文档窗口是否为为黑白显示模式"),
    edk::edk_unit_prop!("视图类型", "ViewType", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "使用枚举常量\"视图类型\""),
    edk::edk_unit_prop!("对齐方式", "Alignment", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文字的对齐方式,使用枚举常量\"PPT对齐方式\""),
    edk::edk_unit_prop!("基准线对齐方式", "BaseLineAlignment", PropertyKind::INT, PropertyState(PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文字基准线对齐方式，使用枚举常量\"基准线对齐\""),
    edk::edk_unit_prop!("字体", "Font", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("侧面压缩", "AutoRotateNumbers", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否侧面压缩"),
    edk::edk_unit_prop!("基准线偏移", "BaselineOffset", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的上标或下标字符的基准线偏移。可为 -1 到 1 之间的浮点数。-1 代表 - 100 % 的偏移，1 代表 100 %的偏移"),
    edk::edk_unit_prop!("字体加粗", "FontBold", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否加粗"),
    edk::edk_unit_prop!("字体颜色", "FontColor", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的RGB颜色"),
    edk::edk_unit_prop!("字体可否嵌入", "Embeddable", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否可以嵌入到演示文稿中"),
    edk::edk_unit_prop!("字体已嵌入", "Embedded", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否已经嵌入到文稿中"),
    edk::edk_unit_prop!("阳文", "Emboss", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否使用阳文"),
    edk::edk_unit_prop!("字体倾斜", "FontItalic", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否倾斜。"),
    edk::edk_unit_prop!("字体名", "FontName", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的名称，例如：\"宋体\""),
    edk::edk_unit_prop!("远东字体名", "NameFarEast", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "远东字体的名称"),
    edk::edk_unit_prop!("字体大小", "FontSize", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体的大小"),
    edk::edk_unit_prop!("下标", "Subscript", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否使用下标"),
    edk::edk_unit_prop!("上标", "Superscript", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否使用上标"),
    edk::edk_unit_prop!("下划线", "Underline", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "字体是否使用下划线"),
    edk::edk_unit_prop!("页面设置", "PageSetup", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("首幻灯片索引", "FirstSlideNumber", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "文稿中第一张幻灯片的编号"),
    edk::edk_unit_prop!("备注打印方向", "NotesOrientation", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "备注的打印方向，使用枚举常量\"打印方向\""),
    edk::edk_unit_prop!("幻灯片打印方向", "SlideOrientation", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片的打印方向，使用枚举常量\"打印方向\""),
    edk::edk_unit_prop!("幻灯片宽度", "SlideWidth", PropertyKind::DOUBLE, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片的宽度，磅为单位"),
    edk::edk_unit_prop!("幻灯片高度", "SlideHeight", PropertyKind::DOUBLE, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片的高度，磅为单位"),
    edk::edk_unit_prop!("幻灯片大小", "SlideSize", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片的大小，为以下常量之一：1、#屏幕大小；2、#Letter纸张(8.5 x 11)英寸；3、#A4纸张；4、#35毫米；5、#投影仪幻灯片；6、#横幅；7、#自定义；"),
    edk::edk_unit_prop!("切换方式", "SlideShowTransition", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("单击切换", "AdvanceOnClick", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片是否被单击时换片"),
    edk::edk_unit_prop!("定时切换", "AdvanceOnTime", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片是否在指定时间后自动换片"),
    edk::edk_unit_prop!("切换间隔", "AdvanceTime", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的幻灯片切换在多长时间后发生，以秒计"),
    edk::edk_unit_prop!("切换效果", "EntryEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片转换的特殊效果，PpEntryEffect常数之一(参见PowerPoint2000开发文档)，为以下常数之一：-2、#ppEffectMixed；0、#ppEffectNone；257、#ppEffectCut；258、#ppEffectCutThroughBlack；513、#ppEffectRandom；769、#ppEffectBlindsHorizontal；770、#ppEffectBlindsVertical；1025、#ppEffectCheckerboardAcross；1026、#ppEffectCheckerboardDown；1281、#ppEffectCoverLeft；1282、#ppEffectCoverUp；1283、#ppEffectCoverRight；1284、#ppEffectCoverDown；1285、#ppEffectCoverLeftUp；1286、#ppEffectCoverRightUp；1287、#ppEffectCoverLeftDown；1288、#ppEffectCoverRightDown；1537、#ppEffectDissolve；1793、#ppEffectFade；2049、#ppEffectUncoverLeft；2050、#ppEffectUncoverUp；2051、#ppEffectUncoverRight；2052、#ppEffectUncoverDown；2053、#ppEffectUncoverLeftUp；2054、#ppEffectUncoverRightUp；2055、#ppEffectUncoverLeftDown；2056、#ppEffectUncoverRightDown；2305、#ppEffectRandomBarsHorizontal；2306、#ppEffectRandomBarsVertical；2561、#ppEffectStripsUpLeft；2562、#ppEffectStripsUpRight；2563、#ppEffectStripsDownLeft；2564、#ppEffectStripsDownRight；2565、#ppEffectStripsLeftUp；2566、#ppEffectStripsRightUp；2567、#ppEffectStripsLeftDown；2568、#ppEffectStripsRightDown；2817、#ppEffectWipeLeft；2818、#ppEffectWipeUp；2819、#ppEffectWipeRight；2820、#ppEffectWipeDown；3073、#ppEffectBoxOut；3074、#ppEffectBoxIn；3329、#ppEffectFlyFromLeft；3330、#ppEffectFlyFromTop；3331、#ppEffectFlyFromRight；3332、#ppEffectFlyFromBottom；3333、#ppEffectFlyFromTopLeft；3334、#ppEffectFlyFromTopRight；3335、#ppEffectFlyFromBottomLeft；3336、#ppEffectFlyFromBottomRight；3337、#ppEffectPeekFromLeft；3338、#ppEffectPeekFromDown；3339、#ppEffectPeekFromRight；3340、#ppEffectPeekFromUp；3341、#ppEffectCrawlFromLeft；3342、#ppEffectCrawlFromUp；3343、#ppEffectCrawlFromRight；3344、#ppEffectCrawlFromDown；3345、#ppEffectZoomIn；3346、#ppEffectZoomInSlightly；3347、#ppEffectZoomOut；3348、#ppEffectZoomOutSlightly；3349、#ppEffectZoomCenter；3350、#ppEffectZoomBottom；3351、#ppEffectStretchAcross；3352、#ppEffectStretchLeft；3353、#ppEffectStretchUp；3354、#ppEffectStretchRight；3355、#ppEffectStretchDown；3356、#ppEffectSwivel；3357、#ppEffectSpiral；3585、#ppEffectSplitHorizontalOut；3586、#ppEffectSplitHorizontalIn；3587、#ppEffectSplitVerticalOut；3588、#ppEffectSplitVerticalIn；3841、#ppEffectFlashOnceFast；3842、#ppEffectFlashOnceMedium；3843、#ppEffectFlashOnceSlow；3844、#ppEffectAppear；"),
    edk::edk_unit_prop!("切换隐藏", "Hidden", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映中\"幻灯片索引\"指向的幻灯片是否隐藏"),
    edk::edk_unit_prop!("切换速度", "Speed", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "切换到指定幻灯片的速度，为以下常量之一：-2、#默认；1、#慢速；2、#中速；3、#快速；"),
    edk::edk_unit_prop!("循环播放声音", "LoopSoundUntilNext", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的换片声音是否为循环播放直到下一声音开始"),
    edk::edk_unit_prop!("切换音效", "SoundEffectType", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "切换的音效，使用枚举常量\"音效\""),
    edk::edk_unit_prop!("切换音效名", "SoundEffectName", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "出现在“幻灯片切换”对话框（位于“幻灯片放映”菜单）的“声音”框中的演示文稿的可用名称集"),
    edk::edk_unit_prop!("切换声音文件名", "SoundEffectFilename", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "设置切换时声音文件名，*.wav格式"),
    edk::edk_unit_prop!("动画效果", "Animation", PropertyKind::INT, PropertyState(PropertyState::GROUP_LINE.raw() | PropertyState::READ_ONLY.raw() | PropertyState::OS_WINDOWS.raw()), "注意：该属性不可读写"),
    edk::edk_unit_prop!("动画高级模式", "AniAdvanceMode", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的形状动画是仅当被单击时播放还是在一段指定时间后自动播放，使用枚举常量\"动画高级模式\""),
    edk::edk_unit_prop!("动画延迟时间", "AniAdvanceTime", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定形状自动播放动画的延迟时间，以秒计"),
    edk::edk_unit_prop!("动画播放后效果", "AniAfterEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定形状在创建后是显示为变暗、隐藏、还是保持不变，使用枚举常量\"播放后效果\""),
    edk::edk_unit_prop!("动画是否放映", "AnimateAvailable", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定形状在幻灯片放映中是否显示动画"),
    edk::edk_unit_prop!("动画影响背景", "AnimateBackground", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "如果指定对象是自选图形，则图形与其所含的文本分别动画时该属性值为\"真\"；如果指定形状是图表对象，则指定图表对象的背景（坐标轴和网格线）动画时该属性值为\"真\"。仅应用于包含可多步创建的文本的自选图形或者图表对象"),
    edk::edk_unit_prop!("动画逆序创建", "AnimateTextInReverse", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定形状是否按逆序创建"),
    edk::edk_unit_prop!("动画顺序", "AnimationOrder", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定形状在设为动画的形状集合中的位置"),
    edk::edk_unit_prop!("形状组动画方式", "ChartUnitEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "该形状组动画是按序列、按类别、还是按元素激活，使用枚举常量\"动画方式\""),
    edk::edk_unit_prop!("渐变目的颜色", "ColorFormat", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "形状创建后的颜色，为RGB格式"),
    edk::edk_unit_prop!("形状动画效果", "EntryEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "形状播放动画时的效果，为以下常量之一：-2、#ppEffectMixed；0、#ppEffectNone；257、#ppEffectCut；258、#ppEffectCutThroughBlack；513、#ppEffectRandom；769、#ppEffectBlindsHorizontal；770、#ppEffectBlindsVertical；1025、#ppEffectCheckerboardAcross；1026、#ppEffectCheckerboardDown；1281、#ppEffectCoverLeft；1282、#ppEffectCoverUp；1283、#ppEffectCoverRight；1284、#ppEffectCoverDown；1285、#ppEffectCoverLeftUp；1286、#ppEffectCoverRightUp；1287、#ppEffectCoverLeftDown；1288、#ppEffectCoverRightDown；1537、#ppEffectDissolve；1793、#ppEffectFade；2049、#ppEffectUncoverLeft；2050、#ppEffectUncoverUp；2051、#ppEffectUncoverRight；2052、#ppEffectUncoverDown；2053、#ppEffectUncoverLeftUp；2054、#ppEffectUncoverRightUp；2055、#ppEffectUncoverLeftDown；2056、#ppEffectUncoverRightDown；2305、#ppEffectRandomBarsHorizontal；2306、#ppEffectRandomBarsVertical；2561、#ppEffectStripsUpLeft；2562、#ppEffectStripsUpRight；2563、#ppEffectStripsDownLeft；2564、#ppEffectStripsDownRight；2565、#ppEffectStripsLeftUp；2566、#ppEffectStripsRightUp；2567、#ppEffectStripsLeftDown；2568、#ppEffectStripsRightDown；2817、#ppEffectWipeLeft；2818、#ppEffectWipeUp；2819、#ppEffectWipeRight；2820、#ppEffectWipeDown；3073、#ppEffectBoxOut；3074、#ppEffectBoxIn；3329、#ppEffectFlyFromLeft；3330、#ppEffectFlyFromTop；3331、#ppEffectFlyFromRight；3332、#ppEffectFlyFromBottom；3333、#ppEffectFlyFromTopLeft；3334、#ppEffectFlyFromTopRight；3335、#ppEffectFlyFromBottomLeft；3336、#ppEffectFlyFromBottomRight；3337、#ppEffectPeekFromLeft；3338、#ppEffectPeekFromDown；3339、#ppEffectPeekFromRight；3340、#ppEffectPeekFromUp；3341、#ppEffectCrawlFromLeft；3342、#ppEffectCrawlFromUp；3343、#ppEffectCrawlFromRight；3344、#ppEffectCrawlFromDown；3345、#ppEffectZoomIn；3346、#ppEffectZoomInSlightly；3347、#ppEffectZoomOut；3348、#ppEffectZoomOutSlightly；3349、#ppEffectZoomCenter；3350、#ppEffectZoomBottom；3351、#ppEffectStretchAcross；3352、#ppEffectStretchLeft；3353、#ppEffectStretchUp；3354、#ppEffectStretchRight；3355、#ppEffectStretchDown；3356、#ppEffectSwivel；3357、#ppEffectSpiral；3585、#ppEffectSplitHorizontalOut；3586、#ppEffectSplitHorizontalIn；3587、#ppEffectSplitVerticalOut；3588、#ppEffectSplitVerticalIn；3841、#ppEffectFlashOnceFast；3842、#ppEffectFlashOnceMedium；3843、#ppEffectFlashOnceSlow；3844、#ppEffectAppear；"),
    edk::edk_unit_prop!("剪辑隐藏", "HideWhileNotPlaying", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "幻灯片放映中指定的媒体剪辑在不播放时是否隐藏"),
    edk::edk_unit_prop!("剪辑循环", "PlayLoopUntilStopped", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的影片或声音循环播放是否直到下一个影片或声音开始、用户单击鼠标，或发生幻灯片切换"),
    edk::edk_unit_prop!("剪辑暂停", "PauseAnimation", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "如果幻灯片放映在指定媒体播放时暂停，则该属性值为\"真\"。如果媒体播放时幻灯片在背景上继续放映，则该属性值为\"假\""),
    edk::edk_unit_prop!("激活播放", "PlayOnEntry", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定的影片或声音是否在激活后自动播放"),
    edk::edk_unit_prop!("剪辑重新显示", "RewindMovie", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "指定影片的第一帧在影片播放完毕后是否重新显示"),
    edk::edk_unit_prop!("剪辑幻灯片数", "StopAfterSlides", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "媒体剪辑播放完毕前要放映的幻灯片数目"),
    edk::edk_unit_prop!("循环动画声音", "AniLoopSoundUntilNext", PropertyKind::BOOL, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::HIDDEN.raw() | PropertyState::OS_WINDOWS.raw()), "该属性保留不可用"),
    edk::edk_unit_prop!("动画音效类型", "AniSoundEffectType", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "动画播放的音效类型，使用枚举常量\"音效\""),
    edk::edk_unit_prop!("动画音效名", "AniSoundEffectName", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "出现在“幻灯片切换”对话框（位于“幻灯片放映”菜单）的“声音”框中的演示文稿的可用名称集"),
    edk::edk_unit_prop!("动画声音文件名", "AniSoundEffectFilename", PropertyKind::TEXT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "动画声音文件名，*wav格式"),
    edk::edk_unit_prop!("文字动画级别", "TextLevelEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "该值指示指定形状中的文本动画是由第一级段落，第二级段落，还是其他级（最多到第五级）段落激活,使用枚举常量\"文字动画级别\""),
    edk::edk_unit_prop!("文字组效果", "TextUnitEffect", PropertyKind::INT, PropertyState(PropertyState::HAS_INDENT.raw() | PropertyState::CANNOT_INIT.raw() | PropertyState::OS_WINDOWS.raw()), "该值指示指定形状中的文本是逐段、逐字、还是逐字符地显示动画，使用枚举常量\"文字组效果\""),
];

unsafe extern "system" fn create_unit(
    _all_data: *mut Byte,
    _all_data_size: i32,
    style: Dword,
    parent_wnd: Handle,
    id: u32,
    _menu: Handle,
    x: i32,
    y: i32,
    cx: i32,
    cy: i32,
    win_form_id: Dword,
    unit_id: Dword,
    _design_wnd: Handle,
    in_design_mode: Bool,
) -> HUnit {
    crate::runtime::create_unit_window(
        crate::runtime::UnitKind::PptPresentations,
        style,
        parent_wnd,
        id,
        x,
        y,
        cx,
        cy,
        win_form_id,
        unit_id,
        in_design_mode,
    )
}

unsafe extern "system" fn get_all_property_data(_h_unit: HUnit) -> Handle {
    core::ptr::null_mut()
}

unsafe extern "system" fn notify_property_changed(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
    tip_text: *mut *mut core::ffi::c_char,
) -> Bool {
    if !tip_text.is_null() {
        *tip_text = core::ptr::null_mut();
    }
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &mut *state {
        crate::runtime::UnitState::PptPresentations(pre) => {
            pre.set_property(property_index, property_value)
        }
        _ => 0,
    }
}

unsafe extern "system" fn get_property_data(
    h_unit: HUnit,
    property_index: i32,
    property_value: *mut UnitPropertyValue,
) -> Bool {
    let state = crate::runtime::find_state_by_hunit(h_unit);
    if state.is_null() {
        return 0;
    }
    match &mut *state {
        crate::runtime::UnitState::PptPresentations(pre) => {
            pre.get_property(property_index, property_value)
        }
        _ => 0,
    }
}

edk::edk_unit_interface! {
    pub fn get_interface,
    stem = eppt2000,
    eg = PPTPresentations,
    |id| {
        match id {
            InterfaceId::CREATE_UNIT => Some(core::mem::transmute::<PfnCreateUnit, PfnInterface>(create_unit)),
            InterfaceId::NOTIFY_PROPERTY_CHANGED => Some(core::mem::transmute::<PfnNotifyPropertyChanged, PfnInterface>(notify_property_changed)),
            InterfaceId::GET_ALL_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetAllPropertyData, PfnInterface>(get_all_property_data)),
            InterfaceId::GET_PROPERTY_DATA => Some(core::mem::transmute::<PfnGetPropertyData, PfnInterface>(get_property_data)),
            _ => None,
        }
    }
}

pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {
    name: edk::cstr!("PPT文稿"),
    eg_name: edk::cstr!("PPTPresentations"),
    explain: edk::cstr!("本对象用来操作PowerPoint常用对象：Presentations、Presentation、Slides、Slide、Shapes、Shape"),
    cmd_count: 28,
    cmds_index: CMDS_INDEX.as_ptr(),
    state: DataTypeState(DataTypeState::WINDOW_UNIT.raw() | DataTypeState::FUNCTION_PROVIDER.raw() | DataTypeState::OS_WIN.raw()),
    unit_bmp_id: 4001,
    event_count: 0,
    event_begin: core::ptr::null(),
    property_count: 73,
    property_begin: PROPERTIES.as_ptr(),
    get_interface: Some(get_interface),
    element_count: 0,
    element_begin: core::ptr::null(),
};
