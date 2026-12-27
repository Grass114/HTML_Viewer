# HTML-Viewer

一个不依赖浏览器、基于 Qt WebEngine (Chromium) 的 HTML 文件查看器（Linux 平台）。

## 功能

- 打开本地 HTML / HTM / XHTML 文件
- 多标签页浏览，标签栏最右侧 `"+"` 新建标签页
- 拖放多文件全部打开（首个在当前标签，其余各开标签）
- 打开文件夹（递归扫描所有 HTML 文件，每个一个标签）
- 命令行多文件打开（`./HTML-Viewer a.html b.html ...`）
- 自动重载外部修改（文件变更时自动刷新）
- 缩放 (Ctrl+0 / Ctrl+- / Ctrl+=)
- 全屏 (F11)
- 前进 / 后退 / 刷新
- 书签管理（添加、查看、导出/导入 JSON）
- 历史记录
- 右键标签页菜单（关闭当前/其他/全部、重命名、固定/取消固定、刷新）
- 新标签页欢迎页
- 状态栏常驻显示当前文件路径 + 大小/修改时间
- 三种运行模式：compat（默认）、gpu、lowmem

## 快捷键

| 快捷键 | 功能 |
|--------|------|
| Ctrl+T | 新标签页 |
| Ctrl+W | 关闭标签页 |
| Ctrl+O | 打开文件 |
| Ctrl+Shift+O | 打开文件夹 |
| Ctrl+Tab | 下一个标签页 |
| Ctrl+Shift+Tab | 上一个标签页 |
| Ctrl+1~9 | 跳转到对应标签页 |
| Ctrl+D | 添加书签 |
| Ctrl+B | 书签管理 |
| Ctrl+H | 历史记录 |
| Ctrl+0 | 实际大小 |
| Ctrl+- | 缩小 |
| Ctrl+= | 放大 |
| F11 | 全屏 |
| F12 | 开发者工具 |
| Ctrl+Shift+S | 截图 |

## 编译

```bash
chmod +x build.sh
./build.sh
```

编译后的可执行文件位于 `build/HTML-Viewer`。

## 运行

```bash
./build/HTML-Viewer [file.html ...] [--mode=compat|gpu|lowmem]
```

也可通过环境变量 `HTML_VIEWER_MODE` 指定模式。

## 依赖

- Qt5 (>= 5.15)：Qt5Core, Qt5Gui, Qt5Widgets, Qt5WebEngine, Qt5WebEngineCore, Qt5WebEngineWidgets
- g++ (支持 C++17)
- Qt5 开发包（qtbase5-dev, qtwebengine5-dev）

## 许可证

MIT License