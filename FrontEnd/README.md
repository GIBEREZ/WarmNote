# WarmNote 使用手册

[第一次演奏](../README.md#第一次演奏) · [用 MIDI 制谱](#用-midi-制谱) · [常见问题](#常见问题)

## 添加琴谱

将 **.param** 文件放进 **WarmNote → score** 文件夹，重新打开 WarmNote，在“我的琴谱”中选歌。

## 控制播放

- **跳到副歌**　点击进度条上的相应位置。
- **只播一遍**　点击“上一首”左侧的模式按钮，切换到“单曲终止”。
- **使用小窗**　点击右上角的双箭头。拖动封面可移动小窗，再点双箭头恢复。

## 用 MIDI 制谱

1. 点击“制谱”→“导入 MIDI”，选择 **.mid** 或 **.midi** 文件。
2. 勾选要保留的声部。点击声部旁的角色标签，可将它设为“主旋律”。
3. 点击“乐器适配”，比较推荐结果。选好乐器和量化精度，点击“应用方案”。
4. 在“成谱”中查看将要演奏的音符，点击“生成琴谱”，保存到 **score** 文件夹。

量化精度可以先用 **1/16**。如果几个快音合在了一起，试试 **1/32**。

## 常见问题

**播放后没有声音？** 在游戏中手动按一个琴键，确认能听到声音，再检查当前乐器是否与琴谱一致。

**切换窗口后停了？** 游戏离开前台时会自动暂停。回到演奏界面，点击播放即可继续。

**找不到“制谱”？** 点击小窗右侧的双箭头，恢复完整播放器。

---

<details>
<summary>手写琴谱示例</summary>

可从[琴谱模板](../score/谱面模板.param)开始。以下示例依次演示竖琴和弦、横笛颤音和电吉他长音。

```param
name 竖琴练习
duration_ms 2000
instrument 10001
1464750897
1 1 1
meta 120 4 4 80
layout QWERTYU ASDFGHJ ZXCVBNM
section intro 1
1 intro_001 : KeyCodeInput 4 A A+D F -
```

```param
name 横笛练习
duration_ms 2000
instrument 10005
1464750897
1 1 1
meta 120 4 4 80
layout QWERTYU ASDFGHJ
section intro 1
1 intro_001 : Tremolo 4 Q@350 - A S
```

```param
name 电吉他练习
duration_ms 2000
instrument 10002
1464750897
1 1 1
meta 120 4 4 80
layout QWERTYU ASDFGHJ ZXCVBNM
section riff 1
2 riff_001 : Hold 4 Z@1200 - - -; PowerChord 4 1 - 4 5
```

</details>

<details>
<summary>项目结构与播放控制</summary>

- [FrontEnd](./) 提供悬浮播放器和制谱工坊。
- [Studio](../BackEnd/Studio.cpp) 负责 MIDI 导入、编曲预览和琴谱导出。
- [Player](../BackEnd/Player.cpp) 控制播放、暂停和进度。[PlaybackOrder](../BackEnd/PlaybackOrder.h) 决定下一首曲目。
- [instruments](../instruments/) 存放乐器配置，[score](../score/) 存放琴谱。

</details>

## 许可

WarmNote 采用 [GPL-3.0](../LICENSE)。界面使用 RmlUi（MIT），字体渲染部分基于 FreeType 团队的工作（FTL）。歌曲和游戏素材的权利归各自权利人所有。
