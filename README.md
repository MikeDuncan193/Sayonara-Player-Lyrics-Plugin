**简体中文** | [English](README.en.md)

# Sayonara Live Lyrics · 实时歌词

为 [Sayonara Player](https://sayonara-player.com/) 编写的实时歌词插件：跟随播放进度高亮当前歌词、平滑滚动，并从本地 `.lrc` 或 [LRCLIB](https://lrclib.net/) 获取同步歌词。

![深色主题预览](docs/preview.png)

浅色主题下会自动使用 Sayonara 的调色板：

![浅色主题预览](docs/preview-light.png)

## 功能

- **实时同步**：使用播放器的位置更新和本地单调时钟插值，每 40 ms 刷新；当前行居中高亮，并显示该句的进度条。
- **歌词来源**：优先读取歌曲旁的 `.lrc`：先匹配音频同名文件（含 `<歌曲文件名>.lrc`），再按播放器元数据匹配 `歌手-歌曲名.lrc`、`歌曲名-歌手.lrc` 或纯歌名 `歌曲名.lrc`；若标签与 `歌手 - 歌曲名` 形式的音频文件名不一致，还会用文件名中的歌名部分回退匹配纯歌名 `.lrc`。比较时大小写不敏感，忽略空格、常见连字符/破折号差异，并兼容简体/繁体字形；其次读取 30 天缓存，最后请求 LRCLIB。
- **LRCLIB 匹配**：先调用精确匹配 `/api/get`，404 时退回到 `/api/search`，按标题、艺人、专辑、时长和是否有同步时间轴评分选最佳结果。遵守 `Retry-After`，请求串行并限速。
- **跟随宿主代理**：`QNetworkAccessManager` 使用 Sayonara 设置的 `QNetworkProxy::applicationProxy()`，无需在插件里重复填写代理。
- **时间轴**：支持 `[mm:ss.xx]`、`[mm:ss.xxx]`、`[mm:ss:xx]`、`[hh:mm:ss.xxx]`、一行多个时间戳、`[offset:]`、`[ti:]`、`[ar:]` 等标签；Enhanced LRC 的 `<mm:ss.xx>` 逐词标记会被移除（当前为逐行同步，不是逐字卡拉 OK）。
- **交互**：点击已同步歌词跳转播放位置；滚轮浏览歌词，约 3.5 秒后自动回到当前行；纯文本歌词可用滚轮滚动。
- **窄窗口适配**：长歌词会按可用宽度自动换行；多行显示时整句保持高亮，后续歌词相应下移，不会互相重叠。
- **随主题自适应**：所有绘制使用宿主 `QPalette`，适配 Sayonara 的浅色/深色皮肤；提供加载动画、空状态、错误提示。
- **界面精简**：不重复显示播放器顶部已有的歌曲名、歌手和专辑信息。
- **不阻塞界面**：网络访问异步、可取消；切换歌曲会中止旧请求，过期响应不会覆盖新歌曲。
- **离线可用**：本地 `.lrc` 和已缓存的结果在断网时仍可显示。

## 为什么还需要一个宿主补丁？

Sayonara 1.12.0-stable1 的 `PlayerPlugin` 是**编译进程序的内部插件**体系（音量、均衡器、书签等），上游没有加载第三方 `.so` 的入口。因此本项目包含两部分：

1. `src/` + `sdk/`：真正的 Qt 插件 `libsayonara-live-lyrics.so`，只依赖一个极小的 `PlaybackBridge` 接口。
2. `patches/sayonara-external-player-plugins.patch`：给 Sayonara 增加约 500 行的外部插件发现器和包装器，让任何实现该 SDK 接口的歌词插件出现在 **Plugins（插件）** 菜单中。Sayonara 自身的 `PlayManager`、播放列表和界面逻辑不需要改动。

补丁基于 Sayonara Player **1.12.0-stable1**（提交 `f9cd12c227af2709801776781b60f4e603edd4d5`，2026-12）。宿主升级后如无法应用，请先核对上游 `Application::initPlugins` 和插件基类。

## 构建与安装

### 依赖

- Linux（与 Sayonara 1.12 相同；Wayland/X11 均可，仅使用 Qt Widgets）
- 已能构建的 Sayonara Player 1.12.0-stable1 源码和依赖
- CMake ≥ 3.16、C++17 编译器
- Qt **与宿主相同的版本**（Sayonara 1.12 使用 Qt 5；已验证 Qt 5.15.18 与 Qt 6.12.1）
- 仅插件需要 QtCore / QtWidgets / QtNetwork；测试还需 QtTest

### 第一步：给宿主应用插件加载器补丁

```bash
git clone https://gitlab.com/luciocarreras/sayonara-player.git
cd sayonara-player
git checkout f9cd12c227af2709801776781b60f4e603edd4d5

/path/to/sayonara-live-lyrics/scripts/integrate-host.sh "$PWD"
# 等价于：git apply /path/to/sayonara-live-lyrics/patches/sayonara-external-player-plugins.patch
```

然后按照 Sayonara 的 [INSTALL.md](https://gitlab.com/luciocarreras/sayonara-player/-/blob/master/INSTALL.md) 正常配置、编译并安装 Sayonara。补丁新增的文件会自动被上游 `src/Gui/CMakeLists.txt` 里的 `GLOB_RECURSE` 收录，不需要再改 CMake。

`integrate-host.sh` 是幂等的；若工作区已经有冲突或补丁已应用，它会给出明确提示而不会重复修改。

### 第二步：编译并安装插件

在 `sayonara-live-lyrics` 目录中：

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSAYONARA_LYRICS_QT_MAJOR=5 \
  -DBUILD_TESTING=OFF

cmake --build build

# 安装到 ~/.local/lib/sayonara/plugins（会被加载器自动发现）
cmake --install build --prefix "$HOME/.local"
```

说明：

- `SAYONARA_LYRICS_QT_MAJOR=5` 或 `6` 要与 Sayonara 使用的 Qt 主版本一致。`AUTO`（默认）会优先选 Qt5；**不要**用 Qt6 编译的插件给 Qt5 的 Sayonara 用，Qt 插件 ABI 不兼容。
- Qt 不在 CMake 的默认搜索路径时，加 `-DCMAKE_PREFIX_PATH=/path/to/Qt/5.15.x/gcc_64`。
- 系统级安装可用 `sudo cmake --install build --prefix /usr/local`（写进 `/usr/local/lib/sayonara/plugins`）。
- 开发时也可以不安装，直接：

  ```bash
  SAYONARA_PLAYER_PLUGIN_PATH="$PWD/build" sayonara
  ```

启动 Sayonara 后，在菜单 **Plugins / 插件** 中选择 **实时歌词**。下次启动会记住上次打开的插件。

### 加载器的搜索路径

按顺序扫描（同一 `pluginId` 只加载第一次出现的）：

1. `SAYONARA_PLAYER_PLUGIN_PATH`（用 `:` 分隔）
2. `$XDG_DATA_HOME/sayonara-player/plugins`（默认 `~/.local/share/sayonara-player/plugins`）
3. `$XDG_DATA_HOME/../lib/sayonara/plugins` 与 `../lib64/sayonara/plugins`（因此 `--prefix ~/.local` 可用）
4. 各 `XDG_DATA_DIRS` 下的 `sayonara-player/plugins`
5. `<Sayonara 可执行文件目录>/../lib{,64}/sayonara/plugins`
6. Qt 的 `LibrariesPath/sayonara/plugins`（Debian/Ubuntu 多架构路径）及 `/usr/local/lib{,64}/sayonara/plugins`、`/usr/lib{,64}/sayonara/plugins`

只会实例化元数据里 `IID` 为 `com.sayonara-player.plugins.LiveLyrics/1.0` 的共享库。加载失败会把原因写入 `qWarning` 日志。

## 使用

1. 播放一首歌。插件会立即查找歌曲旁的 `.lrc`：先试音频同名文件（例如 `夜曲.flac` → `夜曲.lrc` 或 `夜曲.flac.lrc`），再试 `歌手-歌曲名.lrc`、`歌曲名-歌手.lrc` 和纯歌名 `歌曲名.lrc`（例如音频 `周杰伦 - 夜曲.flac` 可匹配 `夜曲.lrc`、`周杰伦 - 夜曲.lrc` 或 `夜曲 – 周杰伦.lrc`，简体元数据也可匹配 `周杰倫 - 夜曲.lrc`）；没有则显示“正在寻找歌词…”。
2. 若本地和缓存都没有，插件会在后台查询 LRCLIB。匹配成功后显示歌词，失败时显示原因。
3. 同步歌词会随播放高亮/居中：
   - **单击某句**：`PlayManager::seekAbsoluteMs` 跳到该句（按 LRC 文件中的时间轴）。
4. 纯文本歌词（没有时间戳）居中显示，可用滚轮滚动，无法自动跟随或点击跳转。

歌词来源和“同步/纯文本”状态显示在右上角徽标中，悬停可查看完整来源。

## 歌词匹配细节

- `[offset:N]` 遵循 LRC 约定：**正值让歌词更早出现**（内部使用 `timestamp - N`）。
- 时长来自 `PlayManager::currentTrack().durationMs()`，用于精确匹配和最后一句的进度。
- 在线缓存位于 `QStandardPaths::CacheLocation/sayonara-live-lyrics/<sha1>.json`，有效期 30 天；每个缓存对应标题/艺人/专辑/时长（秒）的指纹。
- LRCLIB 的 `User-Agent` 默认为 `SayonaraLiveLyrics/1.2.0 (Sayonara Player plugin)`。打包者可通过 `SAYONARA_LYRICS_USER_AGENT` 覆盖为带项目主页或联系方式的标识（[LRCLIB 的客户端标识要求](https://lrclib.net/docs)）。
- 请求顺序严格串行；两次请求至少间隔 250 ms；15 秒超时；`429` 时解析 `Retry-After`（秒数或 HTTP 日期），冷却期内不再发出请求。
- 搜索不到时会自动尝试 `track_name` + `artist_name` 的搜索端点，并优先选择带 `syncedLyrics`、标题/艺人吻合且时长差 ≤ 2 秒的记录。

## 开发与测试

```bash
# 用 Qt 6 构建测试和独立预览（也可以用 Qt5 并省略 CMAKE_PREFIX_PATH）
cmake -S . -B build-dev -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DSAYONARA_LYRICS_QT_MAJOR=6 \
  -DBUILD_TESTING=ON -DBUILD_PREVIEW=ON
cmake --build build-dev

QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_tests
QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_view_tests
./build-dev/sayonara_live_lyrics_preview            # 交互演示
QT_QPA_PLATFORM=offscreen ./build-dev/sayonara_live_lyrics_preview \
  --width 420 --height 350 --screenshot docs/preview.png
```

- 测试覆盖：LRC 多时间戳/排序、`[offset:]` 正负语义、小时和毫秒格式、Enhanced LRC 去除、空行、纯文本/BOM/CRLF、行查找边界、URL 编码、时长/艺人过滤、搜索评分、大小写不敏感的同名 `.lrc` 与“歌手-歌曲名/歌曲名-歌手/纯歌名”文件名查找、音频文件名歌名回退（含简繁字形互配）、本地歌词同步返回，以及窄窗口下长歌词换行和右上角状态徽标位置/来源后缀的回归测试。
- `preview/Main.cpp` 是一个独立的模拟宿主，不依赖 Sayonara 内部类，用来截图/调试歌词组件。默认加载 `assets/demo-song.lrc`（演示文字为原创占位歌词）。
- 在无中文系统字体的机器上预览时，可用 `--font /path/to/CJK-font.ttf`，或设置 `SAYONARA_PREVIEW_FONT`；真实 Sayonara 使用系统/桌面字体。

### 目录

| 路径 | 作用 |
| --- | --- |
| `sdk/` | 宿主与插件共享的最小接口：`PlaybackBridge` + `PluginInterface` |
| `src/LrcParser.*`, `src/LrcDocument.*` | 纯 C++/Qt 的 LRC、Enhanced LRC、纯文本解析与时间查找 |
| `src/LyricsTypes.*` | 曲目元数据、结果/错误类型、稳定的歌曲指纹 |
| `src/LyricsRepository.*` | 本地文件 / 缓存 / LRCLIB 异步查询、评分、限流与缓存 |
| `src/LyricsView.*` | 自绘歌词画布：当前行、平滑滚动、滚轮、点击、主题、加载/错误状态 |
| `src/LyricsWidget.*` | 来源徽标、播放位置插值、信号连接 |
| `src/LiveLyricsPlugin.*` | Qt 插件入口（`Q_PLUGIN_METADATA` + `Q_INTERFACES`） |
| `data/opencc/` | 文件名匹配使用的 OpenCC 繁转简字符表及许可证 |
| `patches/sayonara-external-player-plugins.patch` | Sayonara 1.12 的加载器/桥接层/应用注册补丁 |
| `preview/`, `assets/` | 独立演示程序和演示 LRC |
| `test/` | 核心逻辑单元测试与歌词视图回归测试 |
| `scripts/integrate-host.sh` | 安全、幂等地应用宿主补丁 |

## 验证记录

- Qt 6.12.1 与 Qt 5.15.18 两种构建均编译通过，19 个核心单元测试和 2 个歌词视图回归测试全部通过。
- 已在 Sayonara Player 1.12.0-stable1 源码上应用补丁并完整编译；在隔离的无头 XDG 环境中启动后，加载器从 `$XDG_DATA_HOME/../lib/sayonara/plugins` 自动发现 `.so`，日志出现 `Loaded external Sayonara plugin "LiveLyrics"` 与 `Initialized external Sayonara plugin "LiveLyrics"`（控件已创建并显示）。
- 已对真实 LRCLIB 做在线联调：精确匹配返回同步时间轴；故意传入不匹配时长后，`/api/get` 的 404 能自动回退到 `/api/search` 并取得同步歌词。

## 已知限制

- 仅逐行同步；不显示逐词卡拉 OK 高亮（Enhanced LRC 标记仅去除）。
- 不读取音频文件内嵌歌词标签；本地来源只有音频同名 `.lrc`、纯歌名 `.lrc`、按 `歌手-歌曲名`/`歌曲名-歌手` 元数据命名的 `.lrc` 和缓存。
- 不提供按歌名/艺人手工搜索的界面，只做按当前曲目元数据的自动匹配。
- 网络功能需要访问 `https://lrclib.net`；LRCLIB 的歌词覆盖范围和内容由该服务决定。
- 补丁绑定 Sayonara 1.12.0-stable1 的源码结构；如果上游修改了 `PlayerPlugin` 或 `PlayManager` 接口，需要重新生成/调整补丁。
- 宿主加载器不提供沙箱：安装 `.so` 等于信任该插件以你的用户权限运行。

## 许可证

GPL-3.0-or-later。见 [LICENSE](LICENSE)。项目中的演示歌词为原创占位内容；LRCLIB 的歌词属于各自权利人。

本地文件名匹配内置了来自 [OpenCC](https://github.com/BYVoid/OpenCC) 的 `TSCharacters.txt` 字符表，遵循 Apache License 2.0（见 [data/opencc/LICENSE](data/opencc/LICENSE)）。
