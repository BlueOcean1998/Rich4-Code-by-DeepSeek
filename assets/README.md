# 项目内置资源（自包含）

本目录是从用户自有《大富翁4》稳定版安装中提取、整理并重命名的完整运行资源。
自 M3.34 起，`rich4.exe` 默认只读取本目录，不再需要安装或指向原版游戏目录；
`--game-dir <目录>` 仍可用于指定另一份提取后的资源树或旧版 MKF 目录。

提取范围是主游戏 `Rich4`（7 个 MKF 中的全部 2673 个资源、全部 MIDI、图标、投影表）
以及其配套的真实媒体目录 `dfw4cskzl_136622\\Media`（高质量 AVI 与 25 首 OGG 音乐）。
原版安装中的可执行文件、安装/卸载器、存档与重复的旧版安装目录不放进资源树。

## 目录结构

```
assets/
  archives/                 原版 MKF 解压后的原始字节，运行时直接读取
    data/                   602 个资源（SPR/SMP/FLC/RAW555 等）
    map/                    298 个资源（GND 地面、地图数据、SPR/SMP 等）
    panel/                  113 个资源（UI 面板、按钮、骰子、FLC 等）
    effect/                 115 个资源（WAV 音效）
    jump/                    71 个资源（开场/过关/跳跃 FLC 等）
    speaking/              1374 个资源（WAV 语音）
    help/                   100 个资源（Help.mkf 面板图、Big5 正文等）
  readable/                 可直接浏览的预览（无损 PNG/UTF-8 文本）
    data/ map/ panel/ effect/ jump/ speaking/ help/
  audio/
    midi/                    背景曲 bg_01..bg_08 与场景曲 theme_01..theme_17
    ogg/                     原版 Music 目录的 25 首 OGG
    ui/                      InstOK.wav / InstSel.wav
    midi/original_order.txt  原版 MIDI 文件顺序
  video/
    high_quality/            Media 目录的真实 AVI（IV50，本机缺解码器）
    stubs/                   原版 Rich4 目录下的 5112 字节 AVI 占位
    video_manifest.tsv       视频清单
  icons/                    rich4.ico / earth.ico
  tables/
    projection_tables.bin    投影/地面顺序查表（运行时直接读取）
    projection_tables.txt    同一份表的文字说明
  archives/<name>/index.tsv  资源序号 → 提取文件名
  manifest.tsv               全量清单：档案/序号/类型/帧数/尺寸/字节/CRC32/预览/语义名
```

## 命名与格式

- `archives/<archive>/<4 位序号>_<语义名>.<扩展名>`：原始解压字节，保持与 MKF 资源
  一一对应；`index.tsv` 提供原序号到文件名的映射，因此运行时仍用原版“档案+序号”访问。
  不知道官方用途的资源使用 `NNNN_<类型>.<扩展名>` 命名，不臆造语义。
- `archives/...` 的扩展名：`spr`（SPR 精灵集）、`smp`（SMP 精灵表）、`flc`（FLI/FLC
  动画）、`wav`（WAV）、`gnd`（地面）、`raw555`（16bpp RGB555 原始图）、`big5`（帮助
  原始 Big5 文本）、`bin`（其他原始资源）。
- `readable/...`：便于直接查看的派生预览，不参与运行时读取。图像为无损 PNG，
  帮助文本转为 UTF-8 `.txt`；带 `@` 的换页按原版帮助窗口一行处理。
- `audio/midi`：原版 `RICH08/RICH16..22.MID` 重命名为 `bg_01_rich08.mid` 等；
  `MIDI01..16` 按用途重命名为 `theme_01_title.mid`、`theme_02_new_game_setup.mid`
  等（具体见文件名）。原音序与用途对应关系保存在 `original_order.txt`。
- `video/high_quality` 为原版随盘的高质量过场，插值与内容保持原样；这些 AVI 使用
  Indeo 5（IV50），Windows 10/11 默认无解码器，播放时会提示需要解码器；游戏内过场
  仍保持原版“无解码器则跳过”的行为。

## 运行时如何读取

- `src/core/assets.cpp`：`Assets::open(dir)` 先探测 `<dir>/archives/data/index.tsv`，
  命中即按目录资源树打开；否则回退旧版 MKF 文件打开方式。
- 默认资源根目录由 `src/app/main.cpp` 的 `defaultAssetRoot()` 查找：`<exe>/assets`、
  `<exe>/../assets`、`<exe>/../../assets`、当前目录的 `assets`，按顺序取第一个存在
  `archives/data/index.tsv` 的目录。
- 投影表读取 `tables/projection_tables.bin`；MIDI 使用 `audio/midi` 下语义文件名；
  窗口图标读取 `icons/rich4.ico`。旧版 MKF 目录与 `Rich4.exe`/`Rich4.ico` 仅作为
  显式 `--game-dir` 的兼容路径保留。
- 运行产生的存档与配置仍写入当前工作目录的 `rich4_saves\\`。

## 重新生成

```powershell
.\build\r4extract.exe `
  --game-dir 'D:\MyGames\大富翁4超时空之旅\Rich4' `
  --media-dir 'D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Media' `
  --out 'assets'
```

`r4extract` 由 `scripts/build.sh` 构建；`manifest.tsv` 是提取结果的权威清单。
