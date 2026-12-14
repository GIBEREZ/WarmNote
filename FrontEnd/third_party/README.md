# 前端第三方源码

前端使用此目录中的两个源码包离线构建。[前端构建脚本](../CMakeLists.txt) 校验源码包的 SHA-256 摘要，并将许可证复制到 `WarmNoteOverlay.exe` 旁边。

| 源码包 | 用途 | 构建时复制的许可证 |
| --- | --- | --- |
| `RmlUi-6.3.tar.gz` | 界面布局、Win32 输入和 Direct3D 11 渲染 | `RmlUi-LICENSE.txt`（MIT 许可证） |
| `freetype-2.14.1.tar.gz` | 字体渲染 | `FreeType-LICENSE.txt`（FreeType 项目许可证） |
