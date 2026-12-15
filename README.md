# WarmNote

WarmNote 是为《无限暖暖》PC 版制作的悬浮播放器和 MIDI 制谱工坊。你可以直接演奏已有的 `.param` 琴谱，也可以从多轨 MIDI 中选出旋律和伴奏，比较不同乐器与量化精度，再导出适合游戏键位的琴谱。

[快速开始](#快速开始) · [从 MIDI 制谱](#从-midi-制谱) · [乐器支持](#乐器支持) · [谱面格式](FrontEnd/README.md#谱面格式) · [项目结构](#项目结构) · [使用手册](FrontEnd/README.md)

## 快速开始

### 构建播放器

准备 Windows 10 或 11、支持 C++20 的 MSVC 工具链、Windows SDK、CMake 3.24 或更高版本和 Ninja。克隆仓库后，在 **Visual Studio Developer PowerShell** 中进入仓库根目录，运行以下命令。

```powershell
cmake -S FrontEnd -B cmake-build-frontend -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release
cmake --build cmake-build-frontend --target WarmNoteOverlay
.\cmake-build-frontend\WarmNoteOverlay.exe
```

独立构建使用仓库随附的 RmlUi 和 FreeType 源码包。播放、MIDI 制谱和规则评分都可以离线运行，无需安装 OpenCV、Python 或 CUDA。启动播放器时，Windows 会请求管理员权限。

### 试奏第一首曲子

1. 在游戏里打开竖琴，切换到 **21 键手动演奏**。初次试奏建议关闭风语、灵弦、节拍和和鸣。
2. 在播放器中选择 [《修炼爱情》](score/修炼爱情%20-%20林俊杰%20-%20竖琴.param)，确认游戏键位与琴谱一致后点击播放。
3. 点击进度条可跳转。切换到小窗后会保留当前曲目、进度和播放模式。想在曲终停下，可选择「单曲终止」。

还可以试奏 [《兰亭序》](score/兰亭序%20-%20周杰伦.param) 和 [《稻香》](score/稻香%20-%20周杰伦.param)。将自己的琴谱放在 [`score/`](score/) 顶层，重新启动播放器即可加载。手写琴谱可以从 [带注释的模板](score/谱面模板.param) 开始。

> 播放时，WarmNote 会向游戏窗口发送键盘输入。切换乐器或键位前请先暂停。制谱和离线试听不会向游戏发送按键。请遵守游戏服务条款，使用前了解自动化操作可能带来的账号风险。

## 从 MIDI 制谱

在完整播放器中点击「制谱」，打开制谱工坊。工坊接受 `.mid` 和 `.midi` 文件，不支持将 WAV 或 MP3 伴奏转成琴谱。

1. **选声部。** 拖入 MIDI，勾选需要的声部。点击声部右侧的角色标签，指定主旋律、低音或伴奏。主旋律与伴奏争用按键时，编曲器会优先保留主旋律。
2. **比较乐器。** 点击「乐器适配」，一次计算 1/4、1/8、1/16、1/32 和 1/64 五档量化。选中一件乐器即可对比各档得分，切换时无需重新计算。快音被合并时，可先从默认的 1/16 试到 1/32。
3. **应用并检查。** 点击「应用方案」回到工坊。钢琴卷帘的「原曲」显示 MIDI 输入，「量化」显示节奏对齐结果，「成谱」显示最终按键的音高、起音和时长。需要微调时，在右上角展开「高级设置」，可修改移调、八度、复音、半音、越界和长音处理。
4. **保存琴谱。** 点击「生成琴谱」另存为 `.param`。导出时会回读校验琴谱。想保留现有编曲时，请选择新的文件名。

**试听需要本地采样。** 仓库不附带游戏音色。没有采样时仍可比较旋律保留率、音程、节奏与和声，并正常导出。有匹配的 [本地音色库](FrontEnd/README.md#本地音色库) 时，可在应用前试听全曲。模拟结果与游戏内的混响和发音表现可能有差异。

## 乐器支持

项目收录了 [11 份乐器配置](instruments/)。工坊会根据已核实的键位和演奏方式决定可用功能。

| 制谱能力 | 乐器 | 使用提示 |
| --- | --- | --- |
| 旋律谱 | 竖琴、电吉他、琵琶、小提琴、横笛、里拉琴、大喵唢呐、口琴 | 选择与游戏一致的布局。支持多种布局的乐器可切换 14 键或 21 键。 |
| 鼓谱 | 风翎鼓 | 读取 MIDI 第 10 通道。在游戏中按 Tab 切到左右手八键 `ASDF / HJKL`，再在工坊确认启用。四键界面对应循环节奏。 |
| 暂不导出 | 魂埙、铃鼓 | PC 键位待核实，可查看原曲和量化结果。 |

详见 [乐器与合法键位](FrontEnd/README.md#乐器与合法键位)、[手动鼓谱](FrontEnd/README.md#手动鼓谱) 和 [乐器实测记录](FrontEnd/README.md#乐器实测和录屏观测)。

## 项目结构

| 目录 | 职责 |
| --- | --- |
| [FrontEnd](FrontEnd/) | 悬浮播放器、小窗、制谱工坊、钢琴卷帘和试听界面 |
| [BackEnd/Midi](BackEnd/Midi/) | MIDI 文件读写、速度表、音轨和音符解析 |
| [BackEnd/Arranger](BackEnd/Arranger/) | 音乐量化、乐器编曲策略、自动试编与适配评分 |
| [BackEnd/Audio](BackEnd/Audio/) | 读取本地乐器采样，分析音色并混音试听 |
| [BackEnd/Instrument](BackEnd/Instrument/) · [BackEnd/Converter](BackEnd/Converter/) | 查询乐器与键位，生成并校验琴谱 |
| [BackEnd/ActionLayer](BackEnd/ActionLayer/) | 单键、组合键、长按、颤音及乐器专用动作 |
| [instruments](instruments/) | 定义乐器布局、音域、建议复音和允许的动作 |
| [score](score/) | 存放可直接演奏的琴谱与手写模板 |

需要截图模块时，请按 [根工程构建说明](FrontEnd/README.md#根工程构建) 配置 OpenCV 5。界面资源、第三方许可和分发目录见 [独立构建说明](FrontEnd/README.md#独立构建)。

## 许可

WarmNote 源码使用 [GNU GPL v3.0](LICENSE) 许可。随附的第三方库遵循[各自的许可](FrontEnd/README.md#前端第三方源码)。曲谱用于格式测试与学习，歌曲及游戏素材的权利归各自权利人所有。
