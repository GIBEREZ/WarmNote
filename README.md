<p align="center">
  <img src="FrontEnd/ui/warmnote.png" width="76" height="76" alt="">
</p>

<h1 align="center">WarmNote</h1>

<p align="center">在《无限暖暖》里演奏琴谱，或用 MIDI 制作自己的琴谱。</p>

<p align="center">
  <a href="https://github.com/GIBEREZ/WarmNote/releases">查看发布版本</a> ·
  <a href="FrontEnd/README.md">使用手册</a>
</p>

## 第一次演奏

1. 在 Windows 10 或 11 上解压 **WarmNote.zip**，打开 **WarmNote** 文件夹，双击 **WarmNoteOverlay.exe**。确认来源可信后，允许管理员权限。
2. 在游戏中打开竖琴的手动演奏界面。
3. 点击播放器右侧的列表按钮，在“我的琴谱”中选择“修炼爱情 - 林俊杰 - 竖琴”。
4. 点击中间的播放按钮，再次点击即可暂停。

演奏时请让游戏保持在前台。WarmNote 会向游戏发送按键，请遵守游戏的使用规定。

[添加琴谱](FrontEnd/README.md#添加琴谱) · [用 MIDI 制谱](FrontEnd/README.md#用-midi-制谱) · [常见问题](FrontEnd/README.md#常见问题)

<details>
<summary><strong>不会制谱？让大模型帮您制作琴谱</strong></summary>

如果您不会制谱，可以把下面的规则发给 DeepSeek、GPT、Claude、Kimi、豆包等网络大模型，让它们帮您制谱。

1. 复制下方整段文字，填好曲名、乐器和键数，附上简谱、五线谱或模型能读取的 MIDI 文件。
2. 将模型回复中从 `name` 开始的琴谱正文复制到记事本，点击“另存为”。
3. 选择“所有文件”和 UTF-8 编码，保存为 `曲名.param`，放入 `score` 文件夹，重新打开 WarmNote 即可选歌。

```text
请把我提供的乐谱编排成一份可由 WarmNote 加载的 .param 琴谱。

曲名        [请填写]
乐器与键数  [例如 竖琴 21 键]
范围和要求  [例如 全曲，保留原速，主旋律清楚，伴奏简洁]

先核对乐器、键数和原谱。如果无法读取附件、只有歌名或缺少必要信息，请先问我。
资料齐全后，只输出一份完整的纯文本琴谱。第一行从 name 开始，不加 Markdown、
解释、行号或省略号。重复段落也要写全。每份琴谱只用一种乐器和一种布局。

一、文件格式

前五行必须连续，按以下顺序填写。把尖括号内的占位项连同尖括号替换成实际内容。
name <曲名>
duration_ms <总时长毫秒>
instrument <乐器编号>
1464750897
1 <段落数> <全曲记录总数>
meta <每分钟拍数> <每条记录的拍数> <拍号分母> <默认按键毫秒数>
layout <完整键位>
section <段落名> <本段记录数>
<动作块数> <记录名> : <动作名> <拍数> <第1拍> <第2拍> ...

meta 和 layout 全曲各写一次。每段以 section 开头，后面紧跟该段的全部记录。
段落名和记录名分别全曲唯一，不含空格，例如 intro 和 intro_001。
每条记录占一行。每个动作块的拍数和实际填写的拍位数均须等于 meta 的第二个数。
meta 120 4 4 80 表示每分钟 120 拍、每条 4 拍、拍号分母 4、默认按键 80 毫秒。
每拍时长 = 60000 ÷ 每分钟拍数。总时长 = 全曲记录总数 × 每条拍数 × 每拍时长，
最后四舍五入到整数毫秒。休止也占拍，并行动作不增加总时长。
速度、拍数和拍号分母填正整数。需要半拍休止时，可将速度和每条拍数同时加倍，
用两格表示原来的一拍，整曲统一使用同一套时间格。

二、乐器编号与键位

layout 必须完整照写以下一种，按游戏界面从上到下排列。
21 键    layout QWERTYU ASDFGHJ ZXCVBNM
14 键    layout QWERTYU ASDFGHJ
风翎鼓   layout -

每排按自然音排列。谱面里只写键盘字母。下排的 C 键对应音名 E。
音名     C   D   E   F   G   A   B
C调简谱  1   2   3   4   5   6   7
上排键   Q   W   E   R   T   Y   U
中排键   A   S   D   F   G   H   J
下排键   Z   X   C   V   B   N   M
下表列出每排第一个键的音高，C4 是中央 C。14 键没有下排。
编号   乐器        键数   上排Q  中排A  下排Z  建议同时按键数
10001  竖琴         21     C5     C4     C3       2
10002  电吉他       21     C5     C4     C3       2
10002  电吉他       14     C5     C4     —        2
10003  琵琶         21     C5     C4     C3       3
10003  琵琶         14     C5     C4     —        3
10004  小提琴       21     C6     C5     C4       2
10004  小提琴       14     C5     C4     —        2
10005  横笛         14     C6     C5     —        1
10006  里拉琴       21     C5     C4     C3       4
10006  里拉琴       14     C5     C4     —        4
10007  大喵唢呐     14     C5     C4     —        1
10009  口琴         14     C5     C4     —        1
10010  风翎鼓使用鼓位，不按旋律音高映射，见特殊动作。
10008  魂埙、10011 铃鼓目前没有可用的演奏动作。请提示我换乐器，不要编造键位。

例如竖琴的 A S D 是 C4 D4 E4，横笛的 A S D 是 C5 D5 E5。
先按原谱调号还原音高。键位没有独立升降音，优先整体移调或把完整乐句移高、移低
一个八度，保留旋律起伏与节奏。伴奏太密时先精简伴奏，长按中的音也计入复音。

三、每拍怎么写

使用英文半角符号，动作名区分大小写。拍与拍之间用空格，同一拍内部不留空格。
A 表示按一个键。A+D 表示同时按两个键。A,S,D 表示一拍内等分时间依次按三个键。
A+D,S 表示前半拍按和弦，后半拍按 S。- 单独占一拍，表示没有新按键，已有长音继续。
不能写 A,- 或 A++D。同一时刻不可重复按同一个键，按住的键应在再次弹奏前松开。
多个动作块用英文分号分隔，并行演奏。行首数字是动作块数量，不是音符数量。
例如电吉他同时演奏长音和伴奏可写成下面这一整行。
2 riff_001 : Hold 4 Z@1200 - - -; PowerChord 4 1 - 4 5

四、动作与特殊键

KeyCodeInput 适用于上表有旋律键的乐器。可写单键、和弦和拍内连弹，不加 @。
1 a1 : KeyCodeInput 4 A A+D S,D -

Hold 仅用于电吉他、小提琴、横笛、大喵唢呐和口琴。每次长按必须写 @正整数毫秒。
组合键共用一个时长，例如 A+D@600。长音可以跨拍。
1 a2 : Hold 4 A@900 - D@400 -

Tremolo 仅用于横笛。每次写一个音符键，可加时长。程序自动按 Shift，不要手写 Shift。
1 a3 : Tremolo 4 Q@350 - W -

PowerChord 仅用于电吉他。主键盘数字 1 2 3 4 5 6 7 分别触发以 C D E F G A B
为根音的强力和弦。每次写一个数字，可加时长。
1 a4 : PowerChord 4 1@700 - 4 5

AutoPlay 仅用于竖琴，发送一次 Tab，触发游戏自带的自动演奏。普通制谱时不要添加。
1 a5 : AutoPlay 4 Tab - - -

Drum 仅用于风翎鼓。手动模式左手 A S D F，右手 H J K L，可同时击打或拍内连击。
四键模式的 A S D F 会触发循环节奏。写逐拍鼓谱时请使用手动八键模式。
1 a6 : Drum 4 A+K D S,J L

SwitchMode 仅用于风翎鼓，发送一次 Tab 切换模式。只有我明确要求切换时才写。
1 a7 : SwitchMode 4 Tab - - -

Tremolo、AutoPlay、SwitchMode 执行时避免叠加其他按键。
只有 Hold、Tremolo、PowerChord 可写 @时长。不可直接写 Shift、F9 或其他功能键。
不要使用尚未启用的 Distortion、PitchBend、Tap、Shake，也不要把不同乐器的示例混用。

五、完整示例（竖琴练习，两条记录共 4 秒）

name 晨光
duration_ms 4000
instrument 10001
1464750897
1 1 2
meta 120 4 4 80
layout QWERTYU ASDFGHJ ZXCVBNM
section intro 2
1 intro_001 : KeyCodeInput 4 Z+A S,D G H,G
1 intro_002 : KeyCodeInput 4 C+D S Z+A -

输出前请逐行核对乐器编号、布局、合法动作与按键、各段记录数、每行动作块数、
每块拍数和总时长。只返回我指定歌曲的琴谱正文。
```

</details>

---

[GPL-3.0 许可](LICENSE) · [第三方许可](FrontEnd/README.md#许可)
