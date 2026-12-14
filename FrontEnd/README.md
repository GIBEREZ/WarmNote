# WarmNote 悬浮窗口

前端基于 RmlUi、FreeType、Win32 和 Direct3D 11。迷你播放器和制谱工坊使用同一套 [后端](../BackEnd/CMakeLists.txt)。通过本地源码包构建 RmlUi 和 FreeType。

## 独立构建

在仓库根目录打开 Visual Studio Developer PowerShell，使用 MSVC、Windows SDK、CMake 3.24+ 和 Ninja。此方式无需安装 OpenCV。

```powershell
cmake -S FrontEnd -B cmake-build-frontend -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build cmake-build-frontend --target WarmNoteOverlay
.\cmake-build-frontend\WarmNoteOverlay.exe
```

也可从根工程构建 `WarmNoteOverlay`。根工程中 `WarmNote` 为命令行演奏程序，`-DWARMNOTE_BUILD_FRONTEND=OFF` 可关闭前端构建。详见[根目录说明](../README.md)。

## 代码组织

- [main.cpp](main.cpp) 是图形界面入口。
- [OverlayWindow.cpp](OverlayWindow.cpp) 管理播放器和工坊的界面事件，调用 [Player](../BackEnd/Player.h) 与 [Studio](../BackEnd/Studio.h)。
- [StudioView.cpp](StudioView.cpp) 负责 MIDI 导入、WAV 和 MP3 后台分析、声部选择、乐器布局、编曲设置和三种钢琴卷帘视图。音频导入可取消，成功后才替换当前曲目。保存时由 [OverlayWindow.cpp](OverlayWindow.cpp) 调用工坊导出并选中新谱。详见[制谱工坊](../README.md#制谱工坊)。
- [Desktop.cpp](Desktop.cpp) 和 [WindowFrame.cpp](WindowFrame.cpp) 负责原生窗口、输入和渲染。
- [ui/](ui/) 保存界面和样式。[compact.rcss](ui/compact.rcss) 让横向小窗复用播放器控件。重新构建 `WarmNoteOverlay` 会复制资源。
- [PlaybackOrder.h](../BackEnd/PlaybackOrder.h) 决定自动续播和手动切歌时的目标曲目。详见[播放模式及小窗操作](../README.md#悬浮播放器)。
- [third_party/](third_party/) 保存固定版本的依赖源码包。

## 运行与验证

分发时将 `ui/`、`RmlUi-LICENSE.txt` 和 `FreeType-LICENSE.txt` 保留在程序旁边，并附带 WarmNote 许可证。将 `.param` 放到 `score/` 目录，播放器会从可执行文件所在目录向上查找曲库。

可以单独运行离线测试，无需启动游戏。

```powershell
cmake --build cmake-build-frontend --target WarmNoteTests
ctest --test-dir cmake-build-frontend --output-on-failure
```
