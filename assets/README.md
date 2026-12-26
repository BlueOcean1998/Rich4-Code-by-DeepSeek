# 项目内置资源（自包含）

本目录是从用户自有《大富翁4》2023 稳定版安装中提取、整理并重命名的完整运行资源。
自 M3.34 起，`rich4.exe` 默认只读取本目录，不再需要安装或指向原版游戏目录；
`--game-dir <目录>` 仍可用于指定另一份完整提取后的资源树或旧版 MKF 目录。

主资源（`archives/`、`readable/`）取自 2023 Steam 稳定版 `dfw4cskzl_136622\MultiverseJourney`
的 7 个 MKF（全部 2673 个资源），媒体取自 `dfw4cskzl_136622\Media`（高质量 AVI、25 首 OGG）。
Steam 版目录不带 MIDI，MIDI、UI WAV、AVI 占位、`Rich4.ico`/`earth.ico` 与 `Midi.txt`
取自同目录的 `Rich4` 安装（其 MKF 与 `Rich4add` 字节相同，差异资源作为变体保留）。
其中 `jump/0008_stage_complete_banner` 为贴合经典版地图名，改用 2001 CD 版 `Rich4\JUMP.mkf` 的
`Jump#8`（TAIWAN / CHINA / JAPAN / U.S.A. / STAR / ANCIENT / DINOSAUR / ISLAND），以
`r4extract --classic-jump` 显式提取并覆盖 2023 版的“關卡一..四”布局。

## 版本来源与变体

原版安装根目录下实际有三套不同时期的资源，本目录全部按内容去重保存：

| 位置 | 来源 | 内容 |
|---|---|---|
| 主资源 `archives/` | `dfw4cskzl_136622\MultiverseJourney`（2023 Steam 稳定版） | 7 个 MKF 共 2673 个资源，运行时使用 |
| `variants/legacy_cd/` | `Rich4`（2001 CD 版，`Rich4add` 的 MKF 与此相同） | 保留 10 个差异资源：`data/0584_card_art_14`（Data#584 卡片图）、`map` 的 0000/0002/0004/0006 四张地面、`jump` 的 0000–0003 与 0008；其中 `jump/0008` 现亦作为主资源的经典地图名覆盖 |
| `variants/classic_game/` | `dfw4cskzl_136622\Game`（更早的 4 地图版本） | 保存与主资源不同的 737 个资源（data 475、map 146、panel 2、jump 63、speaking 1、help 46、mapdat 4）；其余与主资源字节相同的资源不重复保存 |

变体目录只收录“与主资源不同”的资源，不能单独作为 `--game-dir` 运行；它们的
`manifest.tsv` 记录每个差异资源的类型、尺寸、CRC32、原序号与预览路径。
安装根目录里的可执行文件、安装/卸载器（`Rich4add.exe` 等）、存档 `SAVE*.DAT`/`Save0.dat`、
`RICH4.CFG`、`dxwnd.log`、`steam_autocloud.vdf`、`使用说明.txt` 等非游戏素材未放进资源树。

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
  variants/                 其他原版版本中与主资源不同的资源（仅差异集）
    legacy_cd/              2001 CD 版差异的 10 个资源（data/map/jump）
    classic_game/           4 地图旧版差异的 737 个资源（含 mapdat/ 4 个资源）
    <name>/manifest.tsv     差异资源清单；archives/、readable/ 与主资源同结构
  readable/                 可直接浏览的预览（无损 PNG/UTF-8 文本）
    data/ map/ panel/ effect/ jump/ speaking/ help/
  audio/
    midi/                    背景曲 bg_01..bg_08 与场景曲 theme_01..theme_17
    ogg/                     原版 Music 目录的 25 首 OGG
    ui/                      InstOK.wav / InstSel.wav
    midi/original_order.txt  原版 MIDI 文件顺序
  video/
    ending_01.r4v/.wav       预解码结局过场（MJPEG 帧容器 + PCM 音轨）
    ...                      ending_02..ending_12、end_classic、over、thanks
    fly_tw.r4v/.wav          预解码开局飞行过场（M3.37）
    ...                      fly_china、fly_jp、fly_us、airplane
    high_quality/            Media 目录的真实 AVI（IV50，仅作为来源归档）
    stubs/                   原版 Rich4 目录下的 5112 字节 AVI 占位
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
  Indeo 5（IV50），只作为提取来源归档。四图全通结局使用的 15 个过场
  （`ending_01..12`、`end_classic`、`over`、`thanks`）和开局飞行使用的 5 个过场
  （`fly_tw`、`fly_china`、`fly_jp`、`fly_us`、`airplane`，共 533 帧）已由
  `tools/extract_cutscenes.py` 转为 `video/*.r4v` 与同名 `.wav`：
  `.r4v` 是 `R4CUTV1` 容器（32 字节头 + 每帧 4 字节长度表 + 连续 JPEG 数据，
  头内记录尺寸、帧数、帧率毫秒数与总时长）；游戏运行时用 Windows Imaging
  Component（WIC）解码，不再需要 IV50 解码器。

## 运行时如何读取

- `src/core/assets.cpp`：`Assets::open(dir)` 先探测 `<dir>/archives/data/index.tsv`，
  命中即按目录资源树打开；否则回退旧版 MKF 文件打开方式。
- 默认资源根目录由 `src/app/main.cpp` 的 `defaultAssetRoot()` 查找：`<exe>/assets`、
  `<exe>/../assets`、`<exe>/../../assets`、当前目录的 `assets`，按顺序取第一个存在
  `archives/data/index.tsv` 的目录。
- 投影表读取 `tables/projection_tables.bin`；MIDI 使用 `audio/midi` 下语义文件名；
  窗口图标读取 `icons/rich4.ico`。旧版 MKF 目录与 `Rich4.exe`/`Rich4.ico` 仅作为
  显式 `--game-dir` 的兼容路径保留。
- 四图全通结局由 `src/core/cutscene.cpp` 播放 `video/<stem>.r4v` 与 `<stem>.wav`
  （`ending_01..12`、`end_classic`、`over`、`thanks`）；过场不可跳过，与原版一致。
- 开局飞行同样由 `cutscene.cpp` 播放：经典四图按地图号依次为
  `fly_tw` / `fly_china` / `fly_jp` / `fly_us`，超时空四图统一为 `airplane`；
  飞行可按键或鼠标松开跳过，跳过即结束整个开场，否则播完后续接 `Jump#46/47/59`
  的舱门/跳出/伞降时间线（`main.cpp` 的 `openingFlightStem` 与开局状态机）。
- 运行产生的存档与配置仍写入当前工作目录的 `rich4_saves\\`。
- `variants/` 只是归档保留的其他版本差异资源，运行时不会读取。

## 重新生成

```powershell
.\build\r4extract.exe `
  --game-dir 'D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\MultiverseJourney' `
  --loose-dir 'D:\MyGames\大富翁4超时空之旅\Rich4' `
  --media-dir 'D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Media' `
  --classic-jump 'D:\MyGames\大富翁4超时空之旅\Rich4\JUMP.mkf' `
  --out 'assets'

# 差异变体（以已生成的主 manifest.tsv 为基线）
.\build\r4extract.exe --variant legacy_cd `
  --game-dir 'D:\MyGames\大富翁4超时空之旅\Rich4' `
  --baseline 'assets\manifest.tsv' --out 'assets'

.\build\r4extract.exe --variant classic_game `
  --game-dir 'D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Game' `
  --extra 'mapdat=D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Game\MapDat.MKF' `
  --baseline 'assets\manifest.tsv' --out 'assets'

# 全部过场（15 个结局 + 5 个开局飞行；需要原版 Media 目录与 FFmpeg；Python 需带 Pillow）
python tools\extract_cutscenes.py `
  --media-dir 'D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Media' `
  --ffmpeg 'C:\Users\BLUEOCEAN\.dsh\tools\ffmpeg\bin\ffmpeg.exe' `
  --out 'assets\video'
```

`r4extract` 由 `scripts/build.sh` 构建；`manifest.tsv` 是提取结果的权威清单。
