#!/usr/bin/env bash
# Rich4 Reborn 自动化冒烟测试（M1.50）
# 用法（MSYS2 bash）：
#   bash scripts/smoke.sh [--build] [--stress N] [--game-dir=PATH]
# 默认运行回归/长跑基线与关键功能钩子；--build 先构建；--stress N 追加 8 地图 × N 种子压力测试。
# 原版存档快照导入用例需要环境变量 SAVE0 指向原版 Save0.dat，否则跳过。
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXE="$ROOT/build/rich4.exe"
OUT="$ROOT/build/smoke"
mkdir -p "$OUT"
BUILD=0
STRESS=0
GAME_DIR="${GAME_DIR:-}"
while [ $# -gt 0 ]; do
  arg="$1"; shift
  case "$arg" in
    --build) BUILD=1 ;;
    --stress) STRESS=5; if [ $# -gt 0 ] && [ -n "${1##*[!0-9]*}" ]; then STRESS="$1"; shift; fi ;;
    --stress=*) STRESS="${arg#--stress=}" ;;
    --game-dir=*) GAME_DIR="${arg#--game-dir=}" ;;
    *) echo "unknown arg: $arg" >&2; exit 2 ;;
  esac
done

if [ "$BUILD" = 1 ]; then
  (cd "$ROOT" && bash scripts/build.sh) || { echo "BUILD FAILED"; exit 1; }
fi
[ -x "$EXE" ] || { echo "missing $EXE (build first)"; exit 1; }

GAME_OPT=()
if [ -n "$GAME_DIR" ]; then GAME_OPT=(--game-dir "$GAME_DIR"); fi

PASS=0
FAIL=0
run_case() {
  local name="$1" pat="$2"; shift 2
  local out code
  # M1.80：固定初始日期，避免首日股价更新/休市判断随系统日期（星期/节日）漂移
  out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 "$@" 2>&1)"
  code=$?
  if [ $code -ne 0 ]; then
    echo "FAIL [$name] exit=$code"
    printf '%s\n' "$out" | tail -4
    FAIL=$((FAIL + 1))
    return
  fi
  if printf '%s\n' "$out" | grep -Eq "$pat"; then
    echo "PASS [$name]"
    PASS=$((PASS + 1))
  else
    echo "FAIL [$name] pattern not found: $pat"
    printf '%s\n' "$out" | tail -4
    FAIL=$((FAIL + 1))
  fi
}

SHOT="$OUT/last.png"

# 1. 回归基线（--skip-setup --auto 1 --seed 12345 --sim 2500）
run_case regression \
  '^p0 char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 .* active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0$' \
  --skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot "$OUT/reg.png"

# 2. 长跑基线（--skip-setup --auto 1 --seed 7 --sim 60000）
run_case longrun \
  '^p0 char=4 node=86 ref=4001 cash=52991 deposit=115257 loan=75000 due=20896 rej=0 stop=0 points=107 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=1 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=3 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,9,3,2 sf=0 tr=0$' \
  --skip-setup --auto 1 --seed 7 --sim 60000 --log 2 --shot "$OUT/long.png"

# 2c. M3.04 原版加载画面 Data#601
run_case loading-scene \
  '^loading scene: Data#601 640x480$' \
  --newgame --players 1 --skip-setup --seed 12345 --loading-test 1 --shot "$OUT/loading.png"

# 2c2. M3.14 原版开局动画：Jump#45/#46/#47/#59（舱门 → 跳出 → 伞降）
run_case opening-door \
  '^opening scene at 500ms: segment=-1 frame=7 localMs=500 players=4 chars=4,9,3,0,$' \
  --newgame --players 4 --skip-setup --seed 12345 --opening-test 500 --shot "$OUT/opening_door.png"
run_case opening-jump \
  '^opening scene at 1500ms: segment=10 frame=15 localMs=435 players=4 chars=4,9,3,0,$' \
  --newgame --players 4 --skip-setup --seed 12345 --opening-test 1500 --shot "$OUT/opening_jump.png"
run_case opening-parachute \
  '^opening scene at 10000ms: segment=21 frame=28 localMs=2005 players=4 chars=4,9,3,0,$' \
  --newgame --players 4 --skip-setup --seed 12345 --opening-test 10000 --shot "$OUT/opening_parachute.png"
run_case opening-skip-aborts-all \
  '^opening skip: total=[0-9]+ at=1500 segment=1 after=[0-9]+ remaining=0$' \
  --newgame --players 4 --skip-setup --seed 12345 --opening-skip-test 1500 --shot "$OUT/opening_skip.png"

# 2d. M3.07 股市公司资讯：持股饼图（当前玩家红/他人蓝）+ 1px 白色走势线
run_case stock-company-info \
  '^wrote ' \
  --newgame --players 1 --skip-setup --seed 12345 --stock-give 0:0:2500 \
  --stock-daily --stock-daily --stock-daily --stock-daily --stock-daily \
  --open-stock --stock-sel 0 --stock-view 2 --shot "$OUT/stock_info.png"

# M3.11 乞丐：停在破产者节点施舍 1000×物价指数，并把乞丐移到远处空节点（01 §7.1）
run_case beggar-alms \
  '^log: alms p0 -> beggar p1 1000$' \
  --newgame --players 3 --skip-setup --seed 12345 --stand-p 0:23 --stand-p 1:23 \
  --debug-bankrupt 1 --arrive 0 --sim 2 --log --shot "$OUT/beggar_alms.png"
run_case beggar-relocate \
  '^log: beggar p1 moved 23 -> [0-9]+ ' \
  --newgame --players 3 --skip-setup --seed 12345 --stand-p 0:23 --stand-p 1:23 \
  --debug-bankrupt 1 --arrive 0 --sim 2 --log --shot "$OUT/beggar_relocate.png"

# 2b. M2.95 原版掷骰翻滚 FLC / 点数面 / 两次 Effect#10（08 §2.4 / 12-audio §2.3）
run_case dice-anim-roll \
  '^dice anim stage=1 frame=[0-9]+$' \
  --newgame --players 2 --skip-setup --seed 12345 --drive --sim 100 --log 1 --shot "$OUT/dice_roll.png"
run_case dice-anim-face \
  '^dice anim stage=2 frame=35$' \
  --newgame --players 2 --skip-setup --seed 12345 --drive --sim 180 --log 1 --shot "$OUT/dice_face.png"
dice_sfx_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --drive --sim 180 --log 1 --shot "$SHOT" 2>&1)"
if [ "$(printf '%s\n' "$dice_sfx_out" | grep -c '^sfx 10$')" -eq 2 ]; then
  echo "PASS [dice-anim-two-sfx10]"
  PASS=$((PASS + 1))
else
  echo "FAIL [dice-anim-two-sfx10]"
  FAIL=$((FAIL + 1))
fi

# 3. 托管 AI 设置面板（Panel#77，M1.44）：点页签切换 control bit2
run_case ai-panel \
  '^ai-slot 0: player=0 control=5 flags=3 temper=1 cash=40 stock=25$' \
  --skip-setup --seed 12345 --sim 2 --ai-ui 1 --ai-click 160,100 --ai-state --shot "$SHOT"

# 4. YES/NO 确认条（M1.35/M1.49）：确认=YES、悬停 0 忽略、右键=NO
run_case options-confirm-yes \
  '^options-confirm: yes=1 hover=0 action=1 open=0 confirm=0$' \
  --options-ui --options-mode 1 --options-click 3 --options-confirm 1 --shot "$SHOT"
run_case options-confirm-hover0 \
  '^options-confirm: yes=1 hover=0 action=0 open=1 confirm=1$' \
  --options-ui --options-mode 1 --options-click 3 --options-confirm-hover 0 --options-confirm 1 --shot "$SHOT"
run_case options-rclick-no \
  '^options-rclick: confirm=0 open=1 date=0 hk=0$' \
  --options-ui --options-mode 1 --options-click 3 --options-rclick --shot "$SHOT"
run_case options-ingame-cancel \
  '^options-click: hz=7 action=0 open=0 mode=1$' \
  --options-ui --options-mode 1 --options-click 7 --shot "$SHOT"
run_case options-ingame-confirm \
  '^options-click: hz=8 action=0 open=0 mode=1$' \
  --options-ui --options-mode 1 --options-click 8 --shot "$SHOT"

# 5. 结束流程（M1.45）：单图过关、四图全通结局
run_case end-flow-map \
  '^end-test: code=2 action=2 cleared=1100$' \
  --map-cleared 0,1 --end-test 2 --shot "$SHOT"
run_case ending-four-maps \
  '^ending: stage=0 avi=END\.AVI,OVER\.AVI exit=1$' \
  --map-cleared 1,2,3 --end-test 2 --shot "$SHOT"
run_case ending-newstage-maps \
  '^ending: stage=1 avi=END01\.AVI,THANKS\.AVI exit=1$' \
  --skip-setup --gmap 4 --map-cleared 1,2,3 --end-test 2 --shot "$SHOT"

# 6. 原版 SAVE*.DAT 快照区导入（M1.47）：仅在提供 SAVE0 时运行
if [ -n "${SAVE0:-}" ] && [ -f "$SAVE0" ]; then
  run_case orig-snapshot \
    '^snapshot-restore 0 valid=1 count=2 date=2002-10-22 node0=61 cash0=0 days=294 priceIndex=5 current=0$' \
    --orig-load "$SAVE0" --snapshot-restore 0 --shot "$SHOT"
  # 原版导出回写：不注入测试日期，未改动任何字段时必须与原始 SAVE 字节一致
  orig_out="$("$EXE" "${GAME_OPT[@]}" --orig-load "$SAVE0" --orig-export "$OUT/orig_export.dat" --shot "$SHOT" 2>&1)"
  orig_hash="$(sha256sum "$SAVE0" | cut -d' ' -f1)"
  export_hash="$(sha256sum "$OUT/orig_export.dat" | cut -d' ' -f1)"
  if printf '%s\n' "$orig_out" | grep -q '^orig-export .* -> 1$' && [ "$orig_hash" = "$export_hash" ]; then
    echo "PASS [orig-export-bytes]"
    PASS=$((PASS + 1))
  else
    echo "FAIL [orig-export-bytes]"
    FAIL=$((FAIL + 1))
  fi
else
  echo "SKIP [orig-snapshot] (set SAVE0 to original Save0.dat to run)"
fi

# 7. 小地图旋转钮（M1.52）：按下不改 rot，松开才旋转 ±1；视图组 0 不响应
run_case minimap-rot-left \
  '^minimap-rot: b=1 view=2 hit=1 press=1 rot0=0 rotDown=0 rotUp=7$' \
  --skip-setup --seed 12345 --sim 2 --view 2 --map-rot-click 1 --shot "$SHOT"
run_case minimap-rot-right \
  '^minimap-rot: b=2 view=2 hit=2 press=2 rot0=0 rotDown=0 rotUp=1$' \
  --skip-setup --seed 12345 --sim 2 --view 2 --map-rot-click 2 --shot "$SHOT"
run_case minimap-rot-view0 \
  '^minimap-rot: b=1 view=0 hit=0 press=0 rot0=0 rotDown=0 rotUp=0$' \
  --skip-setup --seed 12345 --sim 2 --view 0 --map-rot-click 1 --shot "$SHOT"

# 8. 地图点选资讯框（M1.53）：对象解码（土地/设施/物件）与框朝向
run_case map-info-land \
  '^map-info: x=220 y=200 id=2017 show=1 frame=1 lines=4$' \
  --skip-setup --seed 12345 --sim 2 --own-land 17:1:2 --map-info-id 2017 --map-info 220,200 --shot "$SHOT"
run_case map-info-facility \
  '^map-info: x=220 y=200 id=4001 show=1 frame=1 lines=4$' \
  --skip-setup --seed 12345 --sim 2 --own-fac 1:1:3:1 --map-info-id 4001 --map-info 220,200 --shot "$SHOT"
run_case map-info-object \
  '^map-info: x=220 y=200 id=35072 show=1 frame=1 lines=1$' \
  --skip-setup --seed 12345 --sim 2 --obj 16:56 --map-info-id 35072 --map-info 220,200 --shot "$SHOT"
run_case map-info-frame \
  '^map-info: x=100 y=300 id=2017 show=1 frame=1 lines=4$' \
  --skip-setup --seed 12345 --sim 2 --own-land 17:1:2 --map-info-id 2017 --map-info 100,300 --shot "$SHOT"

# 8b. M1.55：目标点选边缘自动卷动（原版 fcn_00445e4d）
run_case pick-edge-up \
  '^pick-edge: tick=1 speed=12 cam=\(1152,1140\)$' \
  --shot "$SHOT" --pick-edge-test 200,40:1:0
run_case pick-edge-rot \
  '^pick-edge: tick=1 speed=12 cam=\(1143,1143\)$' \
  --shot "$SHOT" --pick-edge-test 200,40:1:1
run_case pick-edge-priority \
  '^pick-edge: at=\(0,40\) dir=2 rot=0' \
  --shot "$SHOT" --pick-edge-test 0,40:1:0
run_case pick-edge-clamp \
  '^pick-edge: tick=1 speed=12 cam=\(300,220\)$' \
  --shot "$SHOT" --pick-edge-test 200,40:1:0:300:200

# 8c. M1.56：原版软件鼠标指针（Data#0 光标帧/锚点）
run_case cursor-normal \
  '^cursor-test: shape=41 pos=\(300,200\) anchor=\(1,1\) size=\(23,23\) blit=\(299,199\)$' \
  --skip-setup --seed 12345 --sim 2 --cursor-test 300,200:41 --shot "$SHOT"
run_case cursor-invalid \
  '^cursor-test: shape=5 pos=\(300,200\) anchor=\(16,16\) size=\(32,32\) blit=\(284,184\)$' \
  --skip-setup --seed 12345 --sim 2 --cursor-test 300,200:5 --shot "$SHOT"
run_case cursor-edge-up \
  '^cursor-test: shape=34 pos=\(300,200\) anchor=\(12,2\) size=\(24,32\) blit=\(288,198\)$' \
  --skip-setup --seed 12345 --sim 2 --cursor-test 300,200:34 --shot "$SHOT"

# 8d. M1.57：点选上下文光标形状（卡/工具/傳送機阶段/不可用）
run_case cursor-pick-roadstop \
  '^cursor-pick: tool=2 card=0 stage=0 shape=0$' \
  --skip-setup --seed 12345 --sim 2 --tools 2 --usetool 2 --cursor-pick auto --shot "$SHOT"
run_case cursor-pick-card \
  '^cursor-pick: tool=0 card=2 stage=0 shape=2$' \
  --skip-setup --cards 2 --usecard 2 --cursor-pick auto --shot "$SHOT"
run_case cursor-pick-teleport \
  '^cursor-pick: tool=11 card=0 stage=1 shape=11$' \
  --skip-setup --tools 11 --usetool 11 --pick 2001 --cursor-pick auto --shot "$SHOT"
run_case cursor-pick-invalid \
  '^cursor-pick: tool=2 card=0 stage=0 shape=5$' \
  --skip-setup --seed 12345 --sim 2 --tools 2 --usetool 2 --cursor-pick 230,288 --shot "$SHOT"
# 8d. M2.39：路障/地雷/定時炸彈放置音效（原版 Effect#33/#34/#10）
run_case tool-place-sfx-roadstop \
  '^sfx 33$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --tools 2 --usetool 2 --pick 2 --shot "$SHOT"
run_case tool-place-sfx-mine \
  '^sfx 34$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --tools 3 --usetool 3 --pick 2 --shot "$SHOT"
run_case tool-place-sfx-timebomb \
  '^sfx 10$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --tools 4 --usetool 4 --pick 2 --shot "$SHOT"
# 8d. M2.40：神明離身播放原版 Effect#54（送神符触发送神/穷神離身）
run_case god-detach-sfx \
  '^sfx 54$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --give-god 5 --cards 22 --usecard 22 --shot "$SHOT"
# 8d. M2.94：機器娃娃走路只由主循环的循环槽 9 播放，不再每步额外推一次性 Effect#38
doll_sfx_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 \
  --sim 2 --log 0 --tools 1 --usetool 1 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$doll_sfx_out" | grep -q '^sfx 38$'; then
  echo "PASS [doll-walk-no-one-shot-sfx38]"
  PASS=$((PASS + 1))
else
  echo "FAIL [doll-walk-no-one-shot-sfx38]"
  FAIL=$((FAIL + 1))
fi

# 8b. M1.58 選擇嫁禍對象（Data#518 格点击/悬停）
run_case jiahuo-cell0 \
  '^jiahuo-click: x=150 y=300 cells=3 k=0 ok=1 kind_after=0$' \
  --skip-setup --seed 12345 --sim 2 --jiahuo-ask --jiahuo-click 150,300 --shot "$SHOT"
run_case jiahuo-cell2 \
  '^jiahuo-click: x=310 y=300 cells=3 k=2 ok=1 kind_after=0$' \
  --skip-setup --seed 12345 --sim 2 --jiahuo-ask --jiahuo-click 310,300 --shot "$SHOT"
run_case jiahuo-invalid \
  '^jiahuo-click: x=90 y=300 cells=3 k=-1 ok=0 kind_after=17$' \
  --skip-setup --seed 12345 --sim 2 --jiahuo-ask --jiahuo-click 90,300 --shot "$SHOT"
run_case jiahuo-hover \
  '^jiahuo-hover: x=230 y=300 cells=3 k=1$' \
  --skip-setup --seed 12345 --sim 2 --jiahuo-ask --jiahuo-hover 230,300 --shot "$SHOT"

# 8c-2. 交易公布栏挂单/购买基础流程（M0.34/M0.54 逻辑回归保护）
run_case trade-add-fail \
  '^trade-add 0:4:2:500 -> slot -1$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 0:4:2:500 --shot "$SHOT"
run_case trade-add-buy \
  '^trade-buy 1:0:0 -> 0$' \
  --skip-setup --seed 12345 --sim 2 --cards 2 --trade-add 0:4:2:500 --trade-buy 1:0:0 --shot "$SHOT"

# 8e. M1.61：小游戏光标形状（企鹅 42、气球 9..11 按 25ms 轮换、喜从天降 41）
run_case minigame-cursor-penguin \
  '^minigame-cursor: kind=6 stage=2 ms=0 shape=42$' \
  --skip-setup --seed 12345 --sim 2 --minigame 6 --minigame-skip --minigame-ticks 1 --minigame-cursor 320,200:0 --shot "$SHOT"
run_case minigame-cursor-balloon-a \
  '^minigame-cursor: kind=7 stage=2 ms=25 shape=10$' \
  --skip-setup --seed 12345 --sim 2 --minigame 7 --minigame-skip --minigame-ticks 1 --minigame-cursor 320,200:25 --shot "$SHOT"
run_case minigame-cursor-balloon-b \
  '^minigame-cursor: kind=7 stage=2 ms=50 shape=11$' \
  --skip-setup --seed 12345 --sim 2 --minigame 7 --minigame-skip --minigame-ticks 1 --minigame-cursor 320,200:50 --shot "$SHOT"
run_case minigame-cursor-gift \
  '^minigame-cursor: kind=8 stage=2 ms=25 shape=41$' \
  --skip-setup --seed 12345 --sim 2 --minigame 8 --minigame-skip --minigame-ticks 1 --minigame-cursor 320,200:25 --shot "$SHOT"

# 8f. M1.62：其余原版窗口光标（ATM 手形 27 / 停贷恢复 41；乐透选号 28）
run_case cursor-window-bank0 \
  '^cursor-window: kind=8 bankStop=0 shape=27$' \
  --skip-setup --seed 12345 --sim 2 --cursor-window-test bank:0 --shot "$SHOT"
run_case cursor-window-bank1 \
  '^cursor-window: kind=8 bankStop=1 shape=41$' \
  --skip-setup --seed 12345 --sim 2 --cursor-window-test bank:1 --shot "$SHOT"
run_case cursor-window-lottery \
  '^cursor-window: kind=7 bankStop=0 shape=28$' \
  --skip-setup --seed 12345 --sim 2 --cursor-window-test lottery --shot "$SHOT"
# M1.66：通用数量键盘窗口手形光标 27（fcn_00452c02 WM_401）
run_case cursor-window-keypad \
  '^cursor-window: kind=0 bankStop=0 shape=27$' \
  --skip-setup --seed 12345 --sim 2 --cursor-window-test keypad --shot "$SHOT"

# 8g. M1.63：红/黑卡选股动画光标（Data#0 帧 12..26，50ms/帧循环）
run_case cursor-stockcard-a \
  '^cursor-stockcard: ms=0 shape=12$' \
  --skip-setup --seed 12345 --sim 2 --cursor-stockcard-test 0 --shot "$SHOT"
run_case cursor-stockcard-b \
  '^cursor-stockcard: ms=50 shape=13$' \
  --skip-setup --seed 12345 --sim 2 --cursor-stockcard-test 50 --shot "$SHOT"
run_case cursor-stockcard-wrap \
  '^cursor-stockcard: ms=750 shape=12$' \
  --skip-setup --seed 12345 --sim 2 --cursor-stockcard-test 750 --shot "$SHOT"

# 8h. M1.64/M1.65：交易公布栏原版主面板（Panel#73）、详情子窗口（fcn_0042704e）与确认购买
run_case trade-ui-buy \
  '^trade-click 290,240 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=59200 p0tool1=2 status=成交！$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-click 276,331 --trade-move 290,240 --trade-click 290,240 --shot "$SHOT"
run_case trade-detail-open \
  '^trade-click 140,300 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=2:0 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=3 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --shot "$SHOT"
run_case trade-detail-confirm-no \
  '^trade-click 340,240 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=2:0 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=3 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-click 276,331 --trade-move 340,240 --trade-click 340,240 --shot "$SHOT"
run_case trade-detail-exit \
  '^trade-click 360,331 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=3 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-click 360,331 --shot "$SHOT"
run_case trade-detail-remove-own \
  '^trade-click 276,331 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=2 status=已下架$' \
  --skip-setup --seed 12345 --sim 2 --tools 1 --trade-add 0:3:1:800 --trade-ui 1 --trade-click 140,150 --trade-click 276,331 --shot "$SHOT"
run_case trade-ui-sell-open \
  '^trade-click 504,144 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=1 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --shot "$SHOT"
run_case trade-submenu-open \
  '^trade-move 568,183 -> press=1 sub=4$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-press 500,90 --trade-move 568,183 --shot "$SHOT"
run_case trade-ui-sell-price \
  '^keypad: open=1 .* purpose=4 t0=0/0/0/0$' \
  --skip-setup --seed 12345 --sim 2 --tools 1 --trade-ui 1 --trade-press 500,90 --trade-move 567,144 --trade-click 567,144 --trade-press 176,208 --trade-click 176,208 --keypad-codes 11 --shot "$SHOT"
run_case trade-subwin-tools \
  '^trade-click 567,144 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=3 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=2 status=$' \
  --skip-setup --seed 12345 --sim 2 --tools 1 --trade-ui 1 --trade-press 500,90 --trade-move 567,144 --trade-click 567,144 --shot "$SHOT"
run_case trade-subwin-cards \
  '^trade-click 567,183 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=4 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --cards 5 --trade-ui 1 --trade-press 500,90 --trade-move 567,183 --trade-click 567,183 --shot "$SHOT"
run_case trade-subwin-cards-pick \
  '^keypad: open=1 .* purpose=4 t0=0/0/0/0$' \
  --skip-setup --seed 12345 --sim 2 --cards 5 --trade-ui 1 --trade-press 500,90 --trade-move 567,183 --trade-click 567,183 --trade-press 176,208 --trade-click 176,208 --keypad-codes 11 --shot "$SHOT"
run_case trade-subwin-stock \
  '^trade-click 504,144 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=1 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --stock-give 0:0:5 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --shot "$SHOT"
run_case trade-subwin-stock-keypad \
  '^keypad: open=1 .* purpose=3 t0=0/0/0/0$' \
  --skip-setup --seed 12345 --sim 2 --stock-give 0:0:5 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --trade-click 200,80 --keypad-codes 11 --shot "$SHOT"
run_case trade-subwin-stock-commit \
  '^keypad: open=0 .* purpose=0 t0=1/0/12/5$' \
  --skip-setup --seed 12345 --sim 2 --stock-give 0:0:5 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --trade-click 200,80 --keypad-codes 11,3,13,14,3 --shot "$SHOT"
run_case trade-subwin-estate \
  '^trade-click 504,183 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=2 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:2 --own-fac 3:1:2:1 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --shot "$SHOT"
run_case trade-subwin-estate-commit \
  '^keypad: open=0 .* purpose=0 t0=2/2001/2/0$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:2 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --trade-click 200,112 --keypad-codes 14,3 --shot "$SHOT"
run_case trade-estate-hotkey-page-down \
  '^trade-hotkey act=26 -> subwin=2 subtab=0 subscroll=11 handled=1$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:1 --own-land 2:1:1 --own-land 3:1:1 --own-land 4:1:1 --own-land 5:1:1 --own-land 6:1:1 --own-land 7:1:1 --own-land 8:1:1 --own-land 9:1:1 --own-land 10:1:1 --own-land 11:1:1 --own-land 12:1:1 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --trade-key 26 --shot "$SHOT"
run_case trade-estate-hotkey-page-up \
  '^trade-hotkey act=25 -> subwin=2 subtab=0 subscroll=0 handled=1$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:1 --own-land 2:1:1 --own-land 3:1:1 --own-land 4:1:1 --own-land 5:1:1 --own-land 6:1:1 --own-land 7:1:1 --own-land 8:1:1 --own-land 9:1:1 --own-land 10:1:1 --own-land 11:1:1 --own-land 12:1:1 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --trade-key 26 --trade-key 25 --shot "$SHOT"
run_case trade-hotkey-ignored-main \
  '^trade-hotkey act=26 -> subwin=0 subtab=0 subscroll=0 handled=0$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-key 26 --shot "$SHOT"
run_case trade-hotkey-ignored-stock \
  '^trade-hotkey act=26 -> subwin=1 subtab=0 subscroll=0 handled=0$' \
  --skip-setup --seed 12345 --sim 2 --stock-give 0:0:5 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --trade-key 26 --shot "$SHOT"
run_case info-hotkey-scroll-down \
  '^info-key act=26 -> page=1 scroll=10 handled=1$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:1 --own-land 2:1:1 --own-land 3:1:1 --own-land 4:1:1 --own-land 5:1:1 --own-land 6:1:1 --own-land 7:1:1 --own-land 8:1:1 --own-land 9:1:1 --own-land 10:1:1 --own-land 11:1:1 --info-ui 1 --info-page 1 --info-key 26 --shot "$SHOT"
run_case info-hotkey-scroll-up \
  '^info-key act=25 -> page=1 scroll=0 handled=1$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:1 --own-land 2:1:1 --own-land 3:1:1 --own-land 4:1:1 --own-land 5:1:1 --own-land 6:1:1 --own-land 7:1:1 --own-land 8:1:1 --own-land 9:1:1 --own-land 10:1:1 --own-land 11:1:1 --info-ui 1 --info-page 1 --info-scroll 10 --info-key 25 --shot "$SHOT"
run_case info-hotkey-scroll-bound \
  '^info-key act=26 -> page=1 scroll=0 handled=1$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:1 --own-land 2:1:1 --own-land 3:1:1 --own-land 4:1:1 --own-land 5:1:1 --own-land 6:1:1 --own-land 7:1:1 --own-land 8:1:1 --own-land 9:1:1 --own-land 10:1:1 --info-ui 1 --info-page 1 --info-key 26 --shot "$SHOT"
run_case info-hotkey-ignored-page0 \
  '^info-key act=26 -> page=0 scroll=0 handled=0$' \
  --skip-setup --seed 12345 --sim 2 --info-ui 1 --info-page 0 --info-key 26 --shot "$SHOT"
run_case info-hotkey-ignored-esc-like \
  '^info-key act=9 -> page=1 scroll=0 handled=0$' \
  --skip-setup --seed 12345 --sim 2 --info-ui 1 --info-page 1 --info-key 9 --shot "$SHOT"
run_case trade-ui-exit \
  '^trade-click 560,85 -> open=0 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-click 560,85 --shot "$SHOT"
run_case trade-press-sale \
  '^trade-press 500,90 -> press=1 sub=0$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-press 500,90 --shot "$SHOT"
run_case trade-press-sub \
  '^trade-move 568,183 -> press=1 sub=4$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-press 500,90 --trade-move 568,183 --shot "$SHOT"
run_case trade-press-exit \
  '^trade-press 560,85 -> press=2 sub=0$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-press 560,85 --shot "$SHOT"
run_case trade-press-icon \
  '^trade-press 140,300 -> press=114 sub=0$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-press 140,300 --shot "$SHOT"
run_case trade-sale-full-click \
  '^trade-click 500,90 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --trade-ui 1 --trade-click 500,90 --shot "$SHOT"
run_case trade-estate-button-press \
  '^trade-sub-press 520,80 -> subwin=2 subtab=0 subscroll=0 subbtn=2 subpress=0 subhoverbtn=0$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:2 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --trade-press 520,80 --shot "$SHOT"
run_case trade-estate-tab-press \
  '^trade-sub-press 192,48 -> subwin=2 subtab=1 subscroll=0 subbtn=0 subpress=0 subhoverbtn=0$' \
  --skip-setup --seed 12345 --sim 2 --own-land 1:1:2 --trade-ui 1 --trade-press 500,90 --trade-move 504,183 --trade-click 504,183 --trade-press 192,48 --shot "$SHOT"
run_case trade-tools-cell-press \
  '^trade-sub-press 176,208 -> subwin=3 subtab=0 subscroll=0 subbtn=0 subpress=1 subhoverbtn=0$' \
  --skip-setup --seed 12345 --sim 2 --tools 1 --trade-ui 1 --trade-press 500,90 --trade-move 567,144 --trade-click 567,144 --trade-press 176,208 --shot "$SHOT"
run_case trade-tools-x-press \
  '^trade-sub-press 460,176 -> subwin=3 subtab=0 subscroll=0 subbtn=0 subpress=100 subhoverbtn=0$' \
  --skip-setup --seed 12345 --sim 2 --tools 1 --trade-ui 1 --trade-press 500,90 --trade-move 567,144 --trade-click 567,144 --trade-press 460,176 --shot "$SHOT"
run_case trade-stock-x-close \
  '^trade-click 473,48 -> open=1 sell=0 price=0 hover=-1 icon=0 detail=-1:-1 dhover=0 confirm=0 chover=0 subwin=0 sale=0 subhover=-1 subtab=0 subscroll=0 subbtn=0 subrow=-1 sellkind=0 slot20=0 cash0=60000 p0tool1=1 status=$' \
  --skip-setup --seed 12345 --sim 2 --stock-give 0:0:5 --trade-ui 1 --trade-press 500,90 --trade-move 504,144 --trade-click 504,144 --trade-press 473,48 --trade-click 473,48 --shot "$SHOT"
run_case trade-detail-press \
  '^trade-detail-press 276,331 -> detail=2:0 press=1$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331 --shot "$SHOT"
run_case trade-detail-press-release-elsewhere \
  '^trade-click 100,100 -> .* detail=2:0 .* confirm=1 chover=0 .*$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331 --trade-click 100,100 --shot "$SHOT"
run_case trade-detail-press-buy-fail \
  '^trade-click 290,240 -> .* detail=2:0 .* status=您的現金不足！$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:999999 --trade-ui 1 --trade-click 140,300 --trade-click 276,331 --trade-move 290,240 --trade-click 290,240 --shot "$SHOT"
run_case trade-detail-press-exit-release-elsewhere \
  '^trade-click 100,100 -> .* detail=-1:-1 .*$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 360,331 --trade-click 100,100 --shot "$SHOT"
# M1.80：详情购买确认条（原版 _rich4_ui_yesno）：必须先悬停到 YES/NO 再左键才算数
run_case trade-confirm-outside-keeps \
  '^trade-click 100,100 -> .* detail=2:0 .* confirm=1 chover=0 .*$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331 --trade-click 276,331 --trade-click 100,100 --shot "$SHOT"
run_case trade-confirm-move-then-outside-click \
  '^trade-click 100,100 -> .* detail=2:0 .* confirm=1 chover=0 .*$' \
  --skip-setup --seed 12345 --sim 2 --trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331 --trade-click 276,331 --trade-move 340,240 --trade-move 100,100 --trade-click 100,100 --shot "$SHOT"

# 8b. M1.67 拍卖窗口原版按钮列（Panel#26：x∈[363,450)，中心 y={133,181,229,277,325,373,421}±19）
run_case auction-bid-100 \
  '^auction-click 405,181 -> btn=1 running=1 price=2600 high=1 turn=2 result=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --auction 2002 --auction-click 405,181 --shot "$SHOT"
run_case auction-pass \
  '^auction-click 405,133 -> btn=0 running=1 price=2500 high=-1 turn=2 result=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --auction 2002 --auction-click 405,133 --shot "$SHOT"
run_case auction-pass-flag \
  '^auction-passed: 0,1,0,0$' \
  --skip-setup --humans 2 --seed 12345 --sim 3 --log 1 --auction 2002 --auction-click 405,133 --shot "$SHOT"
run_case auction-fold \
  '^auction-click 405,421 -> btn=6 running=1 price=2500 high=-1 turn=2 result=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --auction 2002 --auction-click 405,421 --shot "$SHOT"
run_case auction-miss \
  '^auction-click 100,100 -> btn=-1 running=1 price=2500 high=-1 turn=1 result=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --auction 2002 --auction-click 100,100 --shot "$SHOT"
run_case auction-state-hotel \
  '^auction kind=0 name=台北市 base=2500 price=2500 high=-1 turn=2 result=0 winner=-1 states=7,1,0,0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --give-status 1:1:2 --shot "$SHOT"
run_case auction-state-transit-jail \
  '^auction kind=0 name=台北市 base=2500 price=2500 high=-1 turn=1 result=0 winner=-1 states=7,0,2,3$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --give-status 2:2:3 --give-status 3:3:1 --shot "$SHOT"
run_case auction-state-pass \
  '^auction kind=0 name=台北市 base=2500 price=2500 high=-1 turn=2 result=0 winner=-1 states=7,1,0,0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --auction-click 405,133 --shot "$SHOT"
run_case auction-state-giveup-removed \
  '^auction kind=0 name=台北市 base=2500 price=2500 high=-1 turn=2 result=0 winner=-1 states=7,-1,0,0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"

# 8d. M1.88 拍賣結果慶祝階段（原版 60 拍 × 100ms = 6 秒；rich4.asm 76500-76800 WM_TIMER）
run_case auction-celeb-start \
  '^auction-celeb celebrating=1$' \
  --skip-setup --humans 2 --seed 12345 --sim 120 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# M1.95: celebration and result speech run in parallel; state 11 closes the auction (orig 77342-77352 KillTimer)
# 8e. M1.89 成交結果語音分段（135 成交語音 / 136+角色 恭喜語音）
run_case auction-result-speech1 \
  '^auction-result stage=1$' \
  --skip-setup --humans 2 --seed 12345 --sim 120 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
run_case auction-result-speech2 \
  '^auction-result stage=2$' \
  --skip-setup --humans 2 --seed 12345 --sim 300 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# 8c. M1.83 競拍者氣泡（Panel#26 幀 1，fcn_0043a2dd WM_TIMER loc_0043a6d5）
run_case auction-speech-bid \
  '^auction-speech sp=1 slot=1 price=2600$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --auction-click 405,181 --shot "$SHOT"
run_case auction-speech-pass \
  '^auction-speech sp=2 slot=1 price=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --auction-click 405,133 --shot "$SHOT"
run_case auction-speech-fold \
  '^auction-speech sp=3 slot=1 price=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 2 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
run_case auction-speech-expire \
  '^auction-speech sp=0 slot=-1 price=0$' \
  --skip-setup --humans 4 --seed 12345 --sim 61 --log 0 --auction 2002 --auction-click 405,181 --shot "$SHOT"
# 8f. M1.90 拍賣結果語音可被點擊/按鍵跳過（原版 fcn_004544f6 停語音即結束等待）
run_case auction-skip-speech1 \
  '^auction-skip tick=120 ok=1 open=1 stage=2$' \
  --skip-setup --humans 2 --seed 12345 --sim 121 --log 0 --auction 2002 --auction-click 405,421 --auction-skip-tick 120 --shot "$SHOT"
run_case auction-skip-speech2 \
  '^auction-skip tick=170 ok=1 open=0 stage=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 171 --log 0 --auction 2002 --auction-click 405,421 --auction-skip-tick 120 --auction-skip-tick 170 --shot "$SHOT"
run_case auction-transfer-wait \
  '^auction-transfer pending=1 winnerCash=90000$' \
  --skip-setup --humans 2 --seed 12345 --sim 200 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
run_case auction-transfer-done \
  '^p2 char=3 node=67 ref=2027 cash=87000 deposit=60000 loan=0 due=0 rej=0 stop=0 points=0 .* active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=2 .* tr=0$' \
  --skip-setup --humans 2 --seed 12345 --sim 740 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# 8g. M1.93 得標者慶祝立繪改由引擎 100ms 拍計驅動（原版 rich4.asm 76538-76665 WM_TIMER）
run_case auction-celeb-tick \
  '^auction-celeb-tick ticks=10$' \
  --skip-setup --humans 2 --seed 12345 --sim 120 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# 8h. M1.95 celebration sprite and result speech run in parallel (orig 76532 / 77188 / 77342-77352)
run_case auction-parallel-celeb-stage1 \
  '^auction-celeb celebrating=1$' \
  --skip-setup --humans 2 --seed 12345 --sim 120 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# 8i. M1.97 auctioneer speaking state [0x48c4b0]: 1 only in state 9 (result stage 1), 0 otherwise (orig 77270/77327)
run_case auction-speaking-stage1 \
  '^auction-speaking speaking=1 face=' \
  --skip-setup --humans 2 --seed 12345 --sim 120 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
run_case auction-speaking-stage2 \
  '^auction-speaking speaking=0 face=' \
  --skip-setup --humans 2 --seed 12345 --sim 300 --log 0 --auction 2002 --auction-click 405,421 --shot "$SHOT"
# 8j. M2.01 說明窗口原版幀/互動（rich4_ui_help.asm 620-1200 / 0x476254）
run_case help-ui-pages \
  '^help-ui chapter=1 sub=0 subScroll=0 page=0 pages=3$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 1 --help-sub 0 --shot "$SHOT"
run_case help-ui-chapter-click \
  '^help-click 179,185 -> hit=0 acted=0 chapter=2 sub=0 subScroll=0 page=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 6 --help-click 179,185 --shot "$SHOT"
run_case help-ui-sub-click \
  '^help-click 270,168 -> hit=1 acted=0 chapter=2 sub=1 subScroll=0 page=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 2 --help-click 270,168 --shot "$SHOT"
run_case help-ui-scroll-down \
  '^help-click 300,107 -> hit=3 acted=1 chapter=6 sub=8 subScroll=8 page=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 6 --help-click 300,107 --shot "$SHOT"
run_case help-ui-scroll-up \
  '^help-click 300,91 -> hit=2 acted=1 chapter=6 sub=0 subScroll=0 page=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 6 --help-click 300,107 --help-click 300,91 --shot "$SHOT"
run_case help-ui-page-next \
  '^help-click 470,100 -> hit=5 acted=1 chapter=1 sub=0 subScroll=0 page=1$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 1 --help-sub 0 --help-click 470,100 --shot "$SHOT"
run_case help-ui-page-prev \
  '^help-click 450,100 -> hit=4 acted=1 chapter=1 sub=0 subScroll=0 page=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --help-ui --help-chapter 1 --help-sub 0 --help-click 470,100 --help-click 450,100 --shot "$SHOT"
# M2.12 魔法屋原版状态机（fcn_004325c2）：完整开场（2s/句 + state4 10 tick）→ step7
run_case magic-timeline \
  '^magic-timeline end=12\.50 step=7 line=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --mute --debug-magic 3:-1 --magic-timeline 12.5 --shot "$SHOT"
# M2.12 跳过开场（state<3 左/右键）：无 #0039/#0040，state4 仅 1 tick，组台词后直接 step7
run_case magic-timeline-skip \
  '^magic-timeline end=5\.00 step=7 line=0$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --mute --debug-magic 3:-1 --magic-timeline 5 --magic-timeline-skip --shot "$SHOT"
# M2.12 点符号即施法（单次点击）：state8 #0041 → FLC → chooseMagic 关闭询问
run_case magic-timeline-cast \
  'magic-timeline cast-done t=12\.97 ask=0' \
  --skip-setup --seed 12345 --sim 1 --log 0 --mute --debug-magic 3:-1 --magic-timeline 15 --magic-timeline-cast 3 --shot "$SHOT"
# 8k. M2.20 銀行 ATM 交互（rich4_ui_bank.asm fcn_00436ef8）：提款/存款/滑條/禁止提款分頁
run_case atm-withdraw \
  '^atm-state: ask=9 mode=0 input=0 cash=150000 deposit=0 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:260,315;up;down:260,340;up" --shot "$SHOT"
run_case atm-deposit \
  '^atm-state: ask=9 mode=1 input=0 cash=59993 deposit=90007 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:200,130;up;down:130,290;up;down:260,340;up" --shot "$SHOT"
run_case atm-slider-drag \
  '^atm-state: ask=8 mode=0 input=90000 cash=60000 deposit=90000 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:220,220;move:118,220;move:322,220;up" --shot "$SHOT"
# M2.21：滑条拖动仅当鼠标仍位于滑条矩形（原版 WM_MOUSEMOVE 转发 WM_LBUTTONDOWN 会重新命中测试）
run_case atm-slider-outside \
  '^atm-state: ask=8 mode=0 input=47664 cash=60000 deposit=90000 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:220,220;move:200,300;up" --shot "$SHOT"
# M2.22：滑条拖动中移入其他按钮矩形，原版转发的 WM_LBUTTONDOWN 命中该按钮（松开时执行）
run_case atm-slider-into-exit \
  '^atm-state: ask=9 mode=0 input=0 cash=60000 deposit=90000 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:220,220;move:300,140;up" --shot "$SHOT"
run_case atm-slider-into-tab \
  '^atm-state: ask=8 mode=1 input=0 cash=60000 deposit=90000 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 \
  --atm-script "down:220,220;move:200,140;up" --shot "$SHOT"
run_case atm-stop-tab \
  '^atm-state: ask=8 mode=1 input=60000 cash=60000 deposit=90000 press=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --bank-at 1 --bank-stop-days 1 \
  --atm-script "down:130,140;up;down:130,290;up;down:260,315;up" --shot "$SHOT"
# M2.23 通用数量键盘滑条拖动（fcn_00452c02）：仅当当前点仍命中滑条掩码 16 才更新；
# H 键把滑条定位到窗口相对 (0x40,0x2f) 约 50% 位置
run_case keypad-slider-mask \
  '^keypad-drag: point=300,300 hit=0 value=77272 buf=77272$' \
  --skip-setup --seed 12345 --sim 2 --log 0 --bank-at 1 --bank-prompt 1 \
  --keypad-drag "320,191;300,300" --shot "$SHOT"
run_case keypad-slider-drag \
  '^keypad-drag: point=366,191 hit=1 value=140909 buf=140909$' \
  --skip-setup --seed 12345 --sim 2 --log 0 --bank-at 1 --bank-prompt 1 \
  --keypad-drag "320,191;300,300;366,191" --shot "$SHOT"
run_case keypad-slider-h \
  '^keypad-h: hit=1 value=77272 buf=77272$' \
  --skip-setup --seed 12345 --sim 2 --log 0 --bank-at 1 --bank-prompt 1 \
  --keypad-h --shot "$SHOT"
# M2.24 通用数量键盘键盘码：仅主键盘数字、C、M、Backspace；KP 数字/Delete/ESC 未映射（Enter/H 单独处理）
run_case keypad-keymap \
  '^keypad-keymap: 0=5 9=9 kp0=-1 kp9=-1 delete=-1 esc=-1 c=4 m=2 backspace=6 enter=-1 kp_enter=-1 h=-1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --keypad-keymap --shot "$SHOT"
# M2.27 ATM WM_KEYDOWN（fcn_00436ef8）：仅主键盘数字、C、M、H、Backspace、Enter；KP 数字/Delete/ESC 未映射
run_case atm-keymap \
  '^atm-keymap: 0=1 9=1 kp0=-1 kp9=-1 delete=-1 esc=-1 c=3 m=4 backspace=2 enter=6 kp_enter=6 h=5$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --atm-keymap --shot "$SHOT"
# M2.28 股市窗口右鍵（loc_0042b22f / fcn_00429d65）：view1→view0 無音效；资料页关闭無音效；
# view0 或休市画面关闭播 UI[3]（Effect#4）
run_case stock-rightclick-market \
  '^stock-rightclick: open=0 view=0 sfx=4$' \
  --skip-setup --seed 12345 --date 2026-12-15 --sim 0 --log 0 --open-stock --stock-rightclick --shot "$SHOT"
run_case stock-rightclick-view1 \
  '^stock-rightclick: open=1 view=0 sfx=0$' \
  --skip-setup --seed 12345 --date 2026-12-15 --sim 0 --log 0 --open-stock --stock-view 1 --stock-rightclick --shot "$SHOT"
run_case stock-rightclick-info \
  '^stock-rightclick: open=1 view=0 sfx=0$' \
  --skip-setup --seed 12345 --date 2026-12-15 --sim 0 --log 0 --open-stock --stock-sel 0 --stock-view 2 --stock-rightclick --shot "$SHOT"
run_case stock-rightclick-closed \
  '^stock-rightclick: open=0 view=0 sfx=0$' \
  --skip-setup --seed 12345 --date 2026-12-20 --sim 0 --log 0 --open-stock --stock-rightclick --shot "$SHOT"
# M2.29 拍賣窗口（fcn_0043a2dd）無 WM_KEYDOWN/WM_RBUTTONUP：競拍中右鍵不放弃；
# 結果語音等待阶段右鍵仍可跳過語音（fcn_004544f6，12-audio §3.1）
run_case auction-rightclick-running \
  '^auction-rightclick: running=1 handled=0 turn0=1 turn1=1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --auction 2002 --humans 2 --auction-rightclick --shot "$SHOT"
run_case auction-rightclick-result \
  '^auction-rightclick tick=140 running=0 handled=1 turn0=[0-9]+ turn1=[0-9]+ stage=2 open=1$' \
  --skip-setup --seed 12345 --sim 170 --log 0 --auction 2002 --auto 1 --auction-rightclick-tick 140 --shot "$SHOT"
# M2.36 死神召唤（_rich4_call_god_of_death_callback）：自动 #0042→#0043 台词、Data#2 头像选择、#0041、施法 FLC
# 台词阶段 2 秒/语音结束推进；选择目标后 2 秒进入 stage5；取消（右鍵）无死神附身但仍破产
run_case deathgod-intro \
  '^sd-info: ask=20 stage=1 target=-1 active=1111 god=0,0,0,0$' \
  --skip-setup --seed 12345 --sim 30 --log 0 --humans 2 --surrender --drive --sd-info --shot "$SHOT"
run_case deathgod-targets \
  '^sd-info: ask=20 stage=3 target=-1 active=1111 god=0,0,0,0$' \
  --skip-setup --seed 12345 --sim 250 --log 0 --humans 2 --surrender --drive --sd-info --shot "$SHOT"
run_case deathgod-select \
  '^sd-info: ask=20 stage=4 target=2 active=1111 god=0,0,0,0$' \
  --skip-setup --seed 12345 --sim 250 --log 0 --humans 2 --surrender --drive --sd-info --answer 2 --shot "$SHOT"
run_case deathgod-done \
  '^sd-info: ask=0 stage=0 target=-1 active=0111 god=0,0,15,0$' \
  --skip-setup --seed 12345 --sim 520 --log 0 --humans 2 --surrender --drive --sd-info --answer 2 --shot "$SHOT"
run_case deathgod-cancel \
  '^sd-info: ask=0 stage=0 target=-1 active=0111 god=0,0,0,0$' \
  --skip-setup --seed 12345 --sim 260 --log 0 --humans 2 --surrender --drive --sd-info --answer n --shot "$SHOT"
run_case deathgod-music-intro \
  '^sd-music: theme=8$' \
  --skip-setup --seed 12345 --sim 30 --log 0 --humans 2 --surrender --drive --sd-info --shot "$SHOT"
run_case deathgod-music-done \
  '^sd-music: theme=0$' \
  --skip-setup --seed 12345 --sim 520 --log 0 --humans 2 --surrender --drive --sd-info --answer 2 --shot "$SHOT"
# M2.44 遙控骰子选择窗（fcn_00446774）：WM_LBUTTONDOWN 命中骰面即返回点数并播 UI[1]；
# 未命中骰面播 Effect#3 且窗口保持打开；无 WM_LBUTTONUP 选择、无悬停音效
run_case dice-click-hit \
  '^dice-click: x=120 y=330 cell=0 chosen=1 error=0$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --dice-ui --dice-click 120,330 --shot "$SHOT"
run_case dice-click-miss \
  '^dice-click: x=100 y=330 cell=-1 chosen=0 error=1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --dice-ui --dice-click 100,330 --shot "$SHOT"
# M2.45 模态询问窗无 WM_KEYDOWN（Shop/FacilityType/Lottery/Research 不再落入全局热键）
run_case ask-key-test \
  '^ask-key-test: Shop=1 FacilityType=1 Lottery=1 Research=1 MagicHouse=1 SurrenderDeathGod=1 Bail=1 StealPick=1 PassiveJiaHuoPick=1 BirthdayCard=1 DiceSelect=1 LandBuy=0 BankAtm=0 BankCounter=0 StockAmount=0$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --ask-key-test --shot "$SHOT"
# M2.46 乐透选号窗（fcn_0042f7fc）：WM_LBUTTONDOWN 命中未售号码即购买并播 Effect#31，无悬停音效；
# 已售/界外点击无动作且窗口保持打开
run_case lottery-click-hit \
'^lottery-click: x=34 y=295 number=1 owner=1 pool=1000 asking=1 error=0$' \
--skip-setup --seed 12345 --sim 0 --log 0 --event 9 --lottery-click 34,295 --shot "$SHOT"
run_case lottery-click-sold \
  '^lottery-click: x=34 y=295 number=1 owner=1 pool=1000 asking=1 error=1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --ticket 0:1 --event 9 --lottery-click 34,295 --shot "$SHOT"
run_case lottery-click-miss \
'^lottery-click: x=20 y=260 number=0 owner=0 pool=0 asking=1 error=1$' \
--skip-setup --seed 12345 --sim 0 --log 0 --event 9 --lottery-click 20,260 --shot "$SHOT"
run_case lottery-pick-circle \
  '^lottery-pick: 1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --event 9 --lottery-click 34,295 --shot "$SHOT"
# M2.64：乐透开场三句话按时长推进（2s/2s），低现金/成交/取消保留窗口显示收尾台词
run_case lottery-intro-voice13 \
  '^voice 13$' \
  --skip-setup --seed 12345 --sim 245 --log 0 --event 9 --shot "$SHOT"
run_case lottery-lowcash-closing \
  '^voice 15$' \
  --newgame --players 2 --skip-setup --seed 12345 --set-cash 0:500 --sim 1 --log 0 --event 9 --shot "$SHOT"
run_case lottery-buy-closing-voice \
  '^voice 14$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --event 9 --lottery-click 34,295 --shot "$SHOT"
run_case lottery-cancel-closing \
  '^voice 16$' \
  --skip-setup --seed 12345 --sim 1 --log 0 --event 9 --drive --answer n --shot "$SHOT"
# M2.50 被动卡原版提示：免費卡确认、嫁禍卡单候选确认/多候选选择。
run_case passive-free-ask \
  '^passive-info: ask=15 text=阿土伯\\n\\n是否使用免費卡？ cards=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --log 0 --own-land 1:2:5 --cards 20 \
  --settle-land 1 --passive-info --shot "$SHOT"
run_case passive-jiahuo-single-ask \
  '^passive-info: ask=16 text=是否嫁禍給孫小美？ cards=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --log 0 --own-land 1:2:5 --cards 19 \
  --settle-land 1 --passive-info --shot "$SHOT"
run_case passive-jiahuo-multi-ask \
  '^passive-info: ask=17 text=請選擇嫁禍對象... cards=1$' \
  --skip-setup --seed 12345 --sim 0 --log 0 --own-land 1:2:5 --cards 19 \
  --settle-land 1 --passive-info --shot "$SHOT"
# M2.50 被动卡宣告事件与卡片消耗：免費卡/嫁禍卡回答后显示公告并清掉手牌。
run_case passive-free-announce \
  '^passive-announce card=20 text=使用免費卡$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 3 --log 0 --drive --own-land 1:2:5 --cards 20 \
  --settle-land 1 --answer y --shot "$SHOT"
run_case passive-jiahuo-announce \
  '^passive-announce card=19 text=阿土伯\|\|嫁禍卡生效！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 3 --log 0 --drive --own-land 1:2:5 --cards 19 \
  --settle-land 1 --answer y --shot "$SHOT"
# 8d. M2.51 主动卡 reaction 与查税公告（原版 player_say / fcn_00440cac 对齐）
run_case card-msg-dream-user \
  '^reaction-peek: active=1 player=0 face=3 text=有魂無體\|親像稻草人～$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 16 --usecard 16 --pick 32770 --reaction-peek --shot "$SHOT"
run_case card-msg-sleep-user \
  '^reaction-peek: active=1 player=0 face=3 text=卡早睡咧\|卡有眠～$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 15 --usecard 15 --reaction-peek --shot "$SHOT"
run_case card-msg-red-user \
  '^reaction-peek: active=1 player=0 face=0 text=阮的現金目前\|攏寄在股市～$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 24 --usecard 24 --reaction-peek --shot "$SHOT"
run_case card-msg-black-user \
  '^reaction-peek: active=1 player=0 face=0 text=股票不通意！！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 25 --usecard 25 --reaction-peek --shot "$SHOT"
run_case card-msg-steal-user \
  '^reaction-peek: active=1 player=0 face=3 text=我是賊仔賊公會\|的會長！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 13 --give-card 1:1 --usecard 13 --pick 32770 --reaction-peek --shot "$SHOT"
run_case card-msg-tax-user \
  '^reaction-peek: active=1 player=0 face=0 text=你敢有納稅？$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 26 --usecard 26 --pick 32770 --reaction-peek --shot "$SHOT"
run_case card-msg-tax-message \
  '^passive-announce card=0 text=抽取孫小美\|\|20000元稅金！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 2 --cards 26 --usecard 26 --pick 32770 --shot "$SHOT"
run_case card-msg-stock-ai \
  '^passive-announce card=0 text=對中國信託使用紅卡！$' \
  --date 2026-12-21 --newgame --players 2 --skip-setup --seed 12345 --sim 2 --ai-set 0:1:3:1:1:1:1 --cards 24 --usecard 24 --stock-pick 0 --shot "$SHOT"
run_case card-msg-songshen-fail-silent \
  '^reaction-peek: active=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 22 --usecard 22 --reaction-peek --shot "$SHOT"
run_case card-msg-monster-user \
  '^reaction-peek: active=1 player=0 face=0 text=拆掉\|重蓋卡緊啦！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 11 --own-land 1:2:5 --stand-land 1 --usecard 11 --pick 2001 --reaction-peek --shot "$SHOT"
run_case card-msg-demolish-user \
  '^reaction-peek: active=1 player=0 face=0 text=拆厝喔！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 12 --own-land 1:2:5 --stand-land 1 --usecard 12 --pick 2001 --reaction-peek --shot "$SHOT"
run_case card-msg-demolish-object-user \
  '^reaction-peek: active=1 player=0 face=0 text=拆厝喔！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --cards 12 --objects 1:77 --stand-land 1 --usecard 12 --pick 33024 --reaction-peek --shot "$SHOT"
run_case card-demolish-fx \
  '^fx res=529 sfx=97 at \(0,40\)$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 5 --cards 12 --own-land 1:2:5 --stand-land 1 --usecard 12 --pick 2001 --mute --shot "$SHOT"
run_case tool9-upgrade-fx \
  '^fx res=553 sfx=91 at \(0,40\)$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 5 --tools 9 --own-land 1:1:1 --stand-land 1 --usetool 9 --pick 2001 --mute --shot "$SHOT"
# 8e. M2.53 魔法屋施法消息：原版 fcn_00431caa 用 fcn_00440cac「玩家名\n\n法术名/得到卡！」（cardId=0 普通消息框）
run_case magic-msg-prison \
  '^passive-announce card=0 text=阿土伯\|\|立刻坐牢三天$' \
  --skip-setup --auto 1 --seed 12345 --debug-magic 0:2 --sim 5 --log 0 --shot "$SHOT"
run_case magic-msg-deposit \
  '^passive-announce card=0 text=阿土伯\|\|存入所有現金$' \
  --skip-setup --auto 1 --seed 12345 --debug-magic 0:4 --sim 3 --log 0 --shot "$SHOT"
run_case magic-msg-card \
  '^passive-announce card=0 text=阿土伯\|\|得到.+！$' \
  --skip-setup --auto 1 --seed 12345 --debug-magic 0:6 --sim 3 --log 0 --shot "$SHOT"
run_case magic-msg-sell-tools \
  '^passive-announce card=0 text=阿土伯\|\|變賣所有道具$' \
  --skip-setup --auto 1 --seed 12345 --debug-magic 0:8 --sim 3 --log 0 --shot "$SHOT"
run_case magic-msg-ai-group \
  '^passive-announce card=0 text=財產最多的人\|\|.+$' \
  --skip-setup --auto 1 --seed 12345 --debug-magic 0:-1 --sim 2 --log 0 --shot "$SHOT"
run_case magic-msg-auction \
  '^passive-announce card=0 text=阿土伯\|\|拍賣當格土地$' \
  --skip-setup --auto 1 --seed 12345 --stand-land 1 --debug-magic 0:11 --sim 2 --log 0 --shot "$SHOT"
# 8f. M2.54 商店：店主赠品普通消息框 + 按价值分档反应，购买/出售无自创气泡
run_case shop-gift-announce \
  '^passive-announce card=0 text=歡迎董事長光臨\|\|送您(路障|陷害卡)！$' \
  --newgame --players 2 --skip-setup --seed 12345 --log 1 --own-shop 1:1 --shop-at 1 --shop leave --sim 1 --shot "$SHOT"
run_case shop-gift-reaction \
  '^log: \[say p0 f0\] 歹勢啦！$' \
  --newgame --players 2 --skip-setup --seed 12345 --log 1 --own-shop 1:1 --shop-at 1 --shop leave --sim 1 --shot "$SHOT"
run_case shop-voice-order \
  '^log: \[shop-voice\] 0,1$' \
  --newgame --players 2 --skip-setup --seed 12345 --log 1 --shop-at 1 --sim 1 --shot "$SHOT"
shop_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --log 1 --drive --give-points 0:500 --shop-at 1 --shop 'card:0;tool:0;sellcard:0;selltool:1;leave' --sim 3 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$shop_out" | grep -q '^log: \[say' || ! printf '%s\n' "$shop_out" | grep -Eq '^p0 .*points='; then
  echo "FAIL [shop-buy-sell-messages]"
  FAIL=$((FAIL + 1))
else
  echo "PASS [shop-buy-sell-messages]"
  PASS=$((PASS + 1))
fi
# 8g. M2.55 股市消息：人类涨跌停显示 1s 右移消息框、停牌/无股静默，AI 买卖公告 1.5s
run_case stock-msg-limitup \
  '^stock-msg-test: dur=1000 xo=100 text=漲停無法買進！$' \
  --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 --stock-msg-test 0 --shot "$SHOT"
run_case stock-msg-ai-buy \
  '^stock-msg-test: dur=1500 xo=0 text=孫小美$' \
  --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 --stock-msg-test 2 --shot "$SHOT"
run_case stock-msg-ai-sell \
  '^stock-ui-announce: card=0 dur=1500 xo=0 text=孫小美\|\|賣出聯合報10張$' \
  --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 --stock-give 1:11:10:10 \
  --stock-set 11:100:100:0:0 --ai-stock-sell-test 1 --shot "$SHOT"
run_case stock-human-no-ai-buy \
  '^ai-stock-buy-test: pi=0 ok=0$' \
  --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 \
  --ai-stock-buy-test 0 --shot "$SHOT"
stock_buy_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 \
  --stock-set 0:110:100:1:0 --stock-ui-buy 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$stock_buy_out" | grep -q '^stock-ui-buy: slot=0 status=1 suspended=0 input=0 keypad=0 purpose=0$' && \
   printf '%s\n' "$stock_buy_out" | grep -q '^stock-ui-announce: card=0 dur=1000 xo=100 text=漲停無法買進！$'; then
  echo "PASS [stock-ui-buy-limitup]"
  PASS=$((PASS + 1))
else
  echo "FAIL [stock-ui-buy-limitup]"
  FAIL=$((FAIL + 1))
fi
stock_sell_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 \
  --stock-give 0:0:10 --stock-set 0:50:100:0:0 --stock-ui-sell 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$stock_sell_out" | grep -q '^stock-ui-sell: slot=0 status=3 suspended=0 shares=10 input=0 keypad=0 purpose=0$' && \
   printf '%s\n' "$stock_sell_out" | grep -q '^stock-ui-announce: card=0 dur=1000 xo=100 text=跌停無法賣出！$'; then
  echo "PASS [stock-ui-sell-limitdown]"
  PASS=$((PASS + 1))
else
  echo "FAIL [stock-ui-sell-limitdown]"
  FAIL=$((FAIL + 1))
fi
stock_susp_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-18 --newgame --players 2 --skip-setup --seed 12345 --sim 0 \
  --stock-set 0:100:100:0:5 --stock-ui-buy 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$stock_susp_out" | grep -q '^stock-ui-buy: slot=0 status=4 suspended=1 input=0 keypad=0 purpose=0$' && \
   ! printf '%s\n' "$stock_susp_out" | grep -q '^stock-ui-announce:'; then
  echo "PASS [stock-ui-suspended-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [stock-ui-suspended-silent]"
  FAIL=$((FAIL + 1))
fi
# 8h. M2.56 交易消息：人类显示原版 Panel#73 frame5 消息框（fcn_00424502 flag=1），AI 静默
run_case trade-msg-cash \
  '^trade-announce style=1 dur=1500 text=您的現金不足！$' \
  --skip-setup --seed 12345 --sim 0 --trade-add 1:3:1:70000 --trade-buy 0:1:0 --shot "$SHOT"
run_case trade-msg-tool-full \
  '^trade-announce style=1 dur=1500 text=道具欄已滿\|\|無法購買！$' \
  --skip-setup --seed 12345 --sim 0 --tools 9,9,9,9,9,9,9,9,9 --trade-add 1:3:9:50 --trade-buy 0:1:0 --shot "$SHOT"
run_case trade-msg-card-full \
  '^trade-announce style=1 dur=1500 text=卡片欄已滿\|\|無法購買！$' \
  --skip-setup --seed 12345 --sim 0 --give-card 0:1,0:2,0:3,0:4,0:5,0:6,0:7,0:8,0:9,0:10,0:11,0:12,0:13,0:14,0:15,1:16 \
  --trade-add 1:4:16:100 --trade-buy 0:1:0 --shot "$SHOT"
run_case trade-msg-ownership \
  '^trade-announce style=1 dur=1500 text=恭喜您獲得經營權！$' \
  --skip-setup --seed 12345 --sim 0 --stock-give 1:0:10:10 --trade-add 1:1:0:100:10 --trade-buy 0:1:0 --shot "$SHOT"
trade_ai_out="$("$EXE" "${GAME_OPT[@]}" --skip-setup --seed 12345 --sim 0 --ai-set 1:1 \
  --stock-give 0:0:10:10 --trade-add 0:1:0:90000:10 --trade-buy 1:0:0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$trade_ai_out" | grep -q '^trade-buy 1:0:0 -> 1$' && \
   ! printf '%s\n' "$trade_ai_out" | grep -q '^trade-announce '; then
  echo "PASS [trade-msg-ai-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [trade-msg-ai-silent]"
  FAIL=$((FAIL + 1))
fi
run_case trade-msg-ui \
  '^trade-msg-test: kind=3$' \
  --skip-setup --seed 12345 --sim 0 --trade-msg-test 3 --shot "$SHOT"
# 8i. M2.57 神明消息：原版 fcn_00440cac 文本（1500ms）+ 坏神反应/离身条件
run_case god-msg-gid3 \
  '^god-msg: god=3 card=0 text=小福神附身\|\|得到' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0.1 --cards 1 --god-msg-test 3 --shot "$SHOT"
run_case god-msg-gid7 \
  '^god-msg: god=7 card=0 text=小衰神附身\|\|遺失' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0.1 --cards 1,2,3 --god-msg-test 7 --shot "$SHOT"
run_case god-msg-gid8 \
  '^god-msg: god=8 card=0 text=大衰神附身\|\|遺失一半卡片！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0.1 --cards 1,2,3 --god-msg-test 8 --shot "$SHOT"
run_case god-detach-reaction \
  '^reaction-peek: active=1 player=0 face=2 text=啊！悽慘落魄～$' \
  --skip-setup --seed 12345 --sim 0 --give-god 5 --cards 22 --usecard 22 --reaction-peek --shot "$SHOT"
god15_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 0.1 --cards 1,2 --god-msg-test 15 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$god15_out" | grep -q '^god-msg-fx: player=0 god=15$' && \
   ! printf '%s\n' "$god15_out" | grep -q '^god-msg:'; then
  echo "PASS [god-msg-gid15-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [god-msg-gid15-silent]"
  FAIL=$((FAIL + 1))
fi
# 8j. M2.58 土地/设施购买升级消息：现金不足用原版消息框（无音效），成功无自创气泡
run_case land-msg-cash \
  '^passive-announce card=0 text=您的現金不足！$' \
  --newgame --players 2 --fund 5 --skip-setup --seed 12345 --sim 1 --log 1 \
  --set-cash 0:100 --own-land 1:0:5 --settle-land 1 --shot "$SHOT"
run_case land-msg-upgrade-cash \
  '^passive-announce card=0 text=您的現金不足！$' \
  --newgame --players 2 --fund 5 --skip-setup --seed 12345 --sim 1 --log 1 --drive --answer y \
  --set-cash 0:100 --own-land 1:1:1 --settle-land 1 --shot "$SHOT"
land_ok_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --fund 1 --skip-setup --seed 12345 --sim 1 \
  --log 1 --drive --answer y --own-land 1:1:1 --settle-land 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$land_ok_out" | grep -q '^landstate: L1\[o1 lv2 ' && \
   ! printf '%s\n' "$land_ok_out" | grep -q '^log: \[say'; then
  echo "PASS [land-upgrade-success-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [land-upgrade-success-silent]"
  FAIL=$((FAIL + 1))
fi
run_case facility-msg-cash \
  '^passive-announce card=0 text=您的現金不足！$' \
  --newgame --players 2 --fund 5 --skip-setup --seed 12345 --sim 1 --log 1 --drive --answer y \
  --set-cash 0:100 --own-fac 1:0:0:1 --settle-fac 1 --shot "$SHOT"
fac_ok_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --fund 1 --skip-setup --seed 12345 --sim 1 \
  --log 1 --drive --answer y --own-fac 1:1:1:1 --settle-fac 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$fac_ok_out" | grep -q '^facstate: F1\[o1 lv2 t1 ' && \
   ! printf '%s\n' "$fac_ok_out" | grep -q '^log: \[say'; then
  echo "PASS [facility-upgrade-success-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [facility-upgrade-success-silent]"
  FAIL=$((FAIL + 1))
fi
# 9. 可选压力测试：8 地图 × N 种子 × 30000 tick 无崩溃
# M2.59 銀行訊息框（rich4_ui_bank.asm / rich4_ui_bank_atm.asm）
run_case bank-msg-due0 \
  '^passive-announce card=0 text=貸款到期日\|\|強制執行！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --setloan 5000 0 --shot "$SHOT"
run_case bank-msg-due1 \
  '^passive-announce card=0 text=距貸款到期日\|\|還剩１天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --setloan 5000 1 --shot "$SHOT"
run_case bank-msg-due2 \
  '^passive-announce card=0 text=距貸款到期日\|\|還剩２天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --setloan 5000 2 --shot "$SHOT"
due3_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 \
  --sim 1 --setloan 5000 3 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$due3_out" | grep -q '^passive-announce card=0 text=距貸款到期日'; then
  echo "FAIL [bank-msg-due3-silent]"
  FAIL=$((FAIL + 1))
else
  echo "PASS [bank-msg-due3-silent]"
  PASS=$((PASS + 1))
fi
# M2.89 贷款到期前 3 天提醒（原版 fcn_0043695e：仅人类、银行大厅 + 三段心形气泡）
run_case loan-reminder-open \
  '^loan-reminder open player=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 30 --setloan 5000 3 --shot "$SHOT"
run_case loan-reminder-stage1 \
  '^loan-reminder stage=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 100 --setloan 5000 3 --shot "$SHOT"
run_case loan-reminder-stage2 \
  '^loan-reminder stage=2$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 200 --setloan 5000 3 --shot "$SHOT"
run_case loan-reminder-close \
  '^loan-reminder close$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 300 --setloan 5000 3 --shot "$SHOT"
loan_ai_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --auto 1 --skip-setup --seed 12345 \
  --sim 30 --setloan 5000 3 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$loan_ai_out" | grep -q '^loan-reminder '; then
  echo "FAIL [loan-reminder-ai-skip]"
  FAIL=$((FAIL + 1))
else
  echo "PASS [loan-reminder-ai-skip]"
  PASS=$((PASS + 1))
fi
run_case bank-msg-reject \
  '^passive-announce card=0 text=銀行拒絕往來\|\|還剩6天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --set-bank-reject 5 --bank-at 1 --shot "$SHOT"
run_case bank-msg-stop-atm \
  '^passive-announce card=0 text=銀行暫停放款\|\|還剩2天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --set-bank-stop 1 --bank-at 1 --shot "$SHOT"
stop_free_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 \
  --sim 1 --set-bank-stop 1 --bank-at 1 --drive --bank "finish" --shot "$SHOT" 2>&1)"
if [ "$(printf '%s\n' "$stop_free_out" | grep -c '^passive-announce card=0 text=銀行暫停放款||還剩2天！$')" -ge 2 ]; then
  echo "PASS [bank-msg-stop-counter]"
  PASS=$((PASS + 1))
else
  echo "FAIL [bank-msg-stop-counter]"
  FAIL=$((FAIL + 1))
fi
run_case bank-msg-ai-repay \
  '^passive-announce card=0 text=阿土伯\|\|償還銀行貸款\|\|5000元$' \
  --newgame --players 2 --auto 1 --skip-setup --seed 12345 --setloan 5000 10 --sim 1 --bank-at 1 --shot "$SHOT"
run_case bank-msg-ai-borrow \
  '^passive-announce card=0 text=阿土伯\|\|向銀行貸款\|\|5000元$' \
  --newgame --players 2 --auto 1 --skip-setup --seed 12345 --fund 5 --sim 1 --bank-at 1 --shot "$SHOT"
run_case bank-msg-finance-reserve \
  '^passive-announce card=0 text=銀行資金準備\|\|不足10000元\|\|由經營者孫小美墊付！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 2 --company-set 1:2:7:0 \
  --set-sfin 1:100000 --bank-at 1 --drive --bank "withdraw:10000;leave" --shot "$SHOT"
# 8k. M2.60 生日卡消息：原版仅播放一次 event[0|1] 角色台词，没有「生日快樂 收到N張卡」自创气泡
bday_human_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --fate 5 \
  --give-card 1:1 --drive --answer 0 --sim 2 --log 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$bday_human_out" | grep -q '^log: \[say p0 f0\]' && \
   ! printf '%s\n' "$bday_human_out" | grep -q '生日快樂'; then
  echo "PASS [birthday-msg-human-say-only]"
  PASS=$((PASS + 1))
else
  echo "FAIL [birthday-msg-human-say-only]"
  FAIL=$((FAIL + 1))
fi
bday_ai_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --auto 1 --fate 5 \
  --give-card 1:1 --sim 2 --log 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$bday_ai_out" | grep -q '^log: \[say p0 f0\]' && \
   ! printf '%s\n' "$bday_ai_out" | grep -q '生日快樂'; then
  echo "PASS [birthday-msg-ai-say-only]"
  PASS=$((PASS + 1))
else
  echo "FAIL [birthday-msg-ai-say-only]"
  FAIL=$((FAIL + 1))
fi
# 8l. M2.61 新闻窗口：Panel#66 + Data#(441+idx) + 分类标签/分类表 + 2400ms 可跳过
news_cat_ok=1
for pair in 0:0 6:1 14:2 16:3 18:4 35:5; do
  n="${pair%%:*}"; c="${pair##*:}"
  news_out="$("$EXE" "${GAME_OPT[@]}" --skip-setup --seed 12345 --sim 0 --news-ui "$n" --shot "$SHOT" 2>&1)"
  printf '%s\n' "$news_out" | grep -q "^news-ui: index=$n category=$c$" || news_cat_ok=0
done
if [ "$news_cat_ok" = 1 ]; then
  echo "PASS [news-ui-categories]"
  PASS=$((PASS + 1))
else
  echo "FAIL [news-ui-categories]"
  FAIL=$((FAIL + 1))
fi
run_case news-display-event \
  '^news-display index=27 category=5$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --news-resolve --shot "$SHOT"
run_case news-display-text \
  '^news-display-text: 台灣塑膠股票暫停交易１０天$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --news-resolve --shot "$SHOT"
run_case news-focus-camera \
  '^news-focus [0-9]+,[0-9]+$' \
  --newgame --players 2 --skip-setup --seed 12345 --own-land 1:1:2 --news 5 --sim 0 --log 0 --mute --shot "$SHOT"
run_case street-toll-flash \
  '^log: \[flash\] street lands=2$' \
  --newgame --players 2 --skip-setup --seed 12345 --own-land 1:2:3 --own-land 2:2:3 --settle-land 1 --sim 0 --log 1 --mute --shot "$SHOT"
run_case god-leave-anim \
  '^log: \[god-leave\] type=5$' \
  --newgame --players 2 --skip-setup --seed 12345 --give-god 5 --cards 22 --usecard 22 --sim 0 --log 1 --mute --shot "$SHOT"
run_case swap-card-land \
  '^log: \[swap-card\] id=4 target=2002$' \
  --newgame --players 2 --skip-setup --seed 12345 --own-land 1:1:1 --own-land 2:2:3 --stand-ref 0:2001 --cards 4 --usecard 4 --pick 2002 --sim 0 --log 1 --mute --shot "$SHOT"
run_case swap-card-facility \
  '^log: \[swap-card\] id=4 target=4002$' \
  --newgame --players 2 --skip-setup --seed 12345 --own-fac 1:1:1:1 --own-fac 2:2:3:2 --stand-ref 0:4001 --cards 4 --usecard 4 --pick 4002 --sim 0 --log 1 --mute --shot "$SHOT"
run_case fate-confiscate-flash \
  '^log: \[fate-flash\] land=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --own-land 1:1:0 --fate 1 --log 1 --mute --shot "$SHOT"
run_case sleep-ai-no-stock \
  '^log: \[ai-stock\] skip sleeping player=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --ai-set 0:1:3:1:1:1:100 --give-status 0:5:3 --sim 5 --log 1 --mute --shot "$SHOT"
run_case news-display-voice \
  '^voice 176$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --news-resolve --shot "$SHOT"
# M2.90：新闻 callback(ev,0) 立即执行、阶段 1 效果延后（无头 sim 回归在 update 后立即结算）
run_case news-stage1-prepare \
  '^news-stage1-prepare: index=11 pending=1 cash0=100000 text=所有人繳交所得稅５％$' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-19 --sim 1 --log 0 --news-stage1 11 --shot "$SHOT"
run_case news-stage1-applied \
  '^p0 .*cash=95000 deposit=100000' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-19 --sim 1 --log 0 --news-stage1 11 --shot "$SHOT"
run_case news-land-tax-applied \
  '^p0 .*cash=99825 deposit=100000' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-19 --own-land 1:1:2 --sim 1 --log 1 --news-stage1 12 --shot "$SHOT"
run_case news-stage0-immediate \
  '^news-stage1-prepare: index=27 pending=0 cash0=100000' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-19 --sim 1 --log 0 --news-stage1 27 --shot "$SHOT"
news_say_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 5 --log 2 \
  --news-resolve --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$news_say_out" | grep -q '新聞：'; then
  echo "PASS [news-msg-no-custom-say]"
  PASS=$((PASS + 1))
else
  echo "FAIL [news-msg-no-custom-say]"
  FAIL=$((FAIL + 1))
fi
# 8m. M2.62 回合开始不能行动讯息框（原版 fcn_0040c912/fcn_00440cac）
run_case turn-skip-hotel \
  '^passive-announce card=0 text=阿土伯住宿中\|\|還剩2天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-hotel 0:3 --shot "$SHOT"
run_case turn-skip-transit \
  '^passive-announce card=0 text=阿土伯消失中\|\|還剩4天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-status 0:2:4 --shot "$SHOT"
run_case turn-skip-prison \
  '^passive-announce card=0 text=阿土伯坐牢中\|\|還剩3天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --custody 0 prison 3 --shot "$SHOT"
run_case turn-skip-hospital \
  '^passive-announce card=0 text=阿土伯住院中\|\|還剩4天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-status 0:4:4 --shot "$SHOT"
run_case turn-skip-sleep \
  '^passive-announce card=0 text=阿土伯冬眠中\|\|還剩3天！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-status 0:5:3 --shot "$SHOT"
skip_stop_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 260 \
  --drive --stop-days 128 --log 1 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$skip_stop_out" | grep -q '^log: \[say p0' && \
   printf '%s\n' "$skip_stop_out" | grep -q '^dice count=1 total=1 phase=2 cur=1$'; then
  echo "PASS [turn-stop-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [turn-stop-silent]"
  FAIL=$((FAIL + 1))
fi
# 8n. M2.63 企业格收费/建设选择提示消息（原版 fcn_00440cac / fcn_0044f42d）
run_case company-msg-fee \
  '^passive-announce card=0 text=臺灣人壽\|\|幫主孫小美\|\|請付600元過路費$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --set-dice 3 \
  --company-set 1:2:12:200 --company 1 --shot "$SHOT"
run_case company-msg-airline \
  '^passive-announce card=0 text=臺灣人壽\|\|董事長孫小美\|\|請付300元旅遊費$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:2:1:100 --company 1 --shot "$SHOT"
run_case company-msg-airline-none \
  '^passive-announce card=0 text=不用出國！$' \
  --newgame --players 2 --skip-setup --seed 5 --sim 1 \
  --company-set 1:2:1:100 --company 1 --shot "$SHOT"
run_case company-msg-insurance \
  '^passive-announce card=0 text=臺灣人壽\|\|董事長孫小美\|\|請付1500元保險費$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:2:4:100 --company 1 --shot "$SHOT"
run_case company-msg-build-prompt \
  '^passive-announce card=0 text=臺灣人壽\|\|請選擇欲加蓋地點$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:2:11:0 --company 1 --shot "$SHOT"
company_build_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:2:11:0 --company 1 --pick 2001 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$company_build_out" | grep -q '^passive-announce card=0 text=臺灣人壽||請選擇欲加蓋地點$' && \
   printf '%s\n' "$company_build_out" | grep -q '^passive-announce card=0 text=臺灣人壽||董事長孫小美||請付2500元工程費$'; then
  echo "PASS [company-msg-build-fee]"
  PASS=$((PASS + 1))
else
  echo "FAIL [company-msg-build-fee]"
  FAIL=$((FAIL + 1))
fi
company_owner_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:1:11:0 --company 1 --pick 2001 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$company_owner_out" | grep -q '^passive-announce card=0 text=臺灣人壽||請選擇欲加蓋地點$' && \
   ! printf '%s\n' "$company_owner_out" | grep -q '工程費'; then
  echo "PASS [company-msg-build-owner]"
  PASS=$((PASS + 1))
else
  echo "FAIL [company-msg-build-owner]"
  FAIL=$((FAIL + 1))
fi
company_cancel_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --sim 1 \
  --company-set 1:2:11:0 --company 1 --cancel-pick --shot "$SHOT" 2>&1)"
if printf '%s\n' "$company_cancel_out" | grep -q '^passive-announce card=0 text=臺灣人壽||請選擇欲加蓋地點$' && \
   printf '%s\n' "$company_cancel_out" | grep -q '^passive-announce card=0 text=臺灣人壽||董事長孫小美||請付1000元工程費$'; then
  echo "PASS [company-msg-build-cancel]"
  PASS=$((PASS + 1))
else
  echo "FAIL [company-msg-build-cancel]"
  FAIL=$((FAIL + 1))
fi
company_react_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 --sim 2 --log 1 \
  --set-dice 20 --company-set 1:2:12:500 --company 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$company_react_out" | grep -q '^passive-announce card=0 text=臺灣人壽||幫主孫小美||請付10000元過路費$' && \
   printf '%s\n' "$company_react_out" | grep -q '^log: \[say p0 f2\] 我苦！$'; then
  echo "PASS [company-msg-reaction-9000]"
  PASS=$((PASS + 1))
else
  echo "FAIL [company-msg-reaction-9000]"
  FAIL=$((FAIL + 1))
fi
# 8o. M2.65 命运全屏卡（原版 fcn_0044db81 / Panel#66.1 / Data 插图 / 24,330 正文）
run_case fate-ui-card0 \
  '^fate-ui: index=0 illus=477 text=強制拆除房屋一棟$' \
  --skip-setup --seed 12345 --sim 0 --fate-ui 0 --shot "$SHOT"
run_case fate-ui-card14 \
  '^fate-ui: index=14 illus=491 text=行人闖越馬路罰款3000元$' \
  --skip-setup --seed 12345 --sim 0 --fate-ui 14 --shot "$SHOT"
run_case fate-ui-card33 \
  '^fate-ui: index=33 illus=505 text=酒醉大鬧警局坐牢3天$' \
  --skip-setup --seed 12345 --sim 0 --fate-ui 33 --shot "$SHOT"
run_case fate-display-event \
  '^fate-display index=0 illus=477 text=強制拆除房屋一棟$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --own-land 1:1:1 --fate 0 --shot "$SHOT"
run_case god-msg-angel \
  '^passive-announce card=0 text=天使顯靈\|\|加蓋一層房屋！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-god 9 --own-land 1:2:1 --settle-land 1 --shot "$SHOT"
run_case god-msg-demon \
  '^passive-announce card=0 text=小惡魔顯靈\|\|拆毀一層房屋！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-god 10 --own-land 1:2:2 --settle-land 1 --shot "$SHOT"
run_case god-msg-landgod \
  '^passive-announce card=0 text=土地公顯靈\|\|強佔土地！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-god 12 --own-land 1:2:1 --settle-land 1 --shot "$SHOT"
run_case god-msg-fugod \
  '^passive-announce card=0 text=小福神顯靈\|\|加蓋一層房屋！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 40 --log 0 --drive --answer y --give-god 3 --own-land 1:1:1 --settle-land 1 --shot "$SHOT"
run_case god-msg-invest-fail7 \
  '^passive-announce card=0 text=小衰神顯靈\|\|投資失敗！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-god 7 --own-land 1:0:1 --settle-land 1 --shot "$SHOT"
run_case god-msg-invest-fail8 \
  '^passive-announce card=0 text=大衰神顯靈\|\|投資失敗！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --give-god 8 --own-land 1:0:1 --settle-land 1 --shot "$SHOT"
run_case research-complete-msg \
  '^passive-announce card=0 text=時光機開發完成！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --own-fac 1:1:3:4 --research-seed 1:2:5 --research-ticks 5 --shot "$SHOT"
# 8p. M2.68 原版股市休市（Panel#75 画面、红/黑卡休市不消耗、关闭后回卡面板+错误音3）
run_case stock-holiday-card-keep \
  '^p0 char=4 .* cards=1 ' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-20 --sim 1 --log 1 --cards 24 --usecard 24 --shot "$SHOT"
run_case stock-holiday-card-close \
  '^stock-card-close: open=0 view=0 sfx=3 cardPanel=1 cards=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-20 --sim 0 --log 0 --cards 24 --usecard 24 --stock-card-close --shot "$SHOT"
run_case stock-holiday-black-close \
  '^stock-card-close: open=0 view=0 sfx=3 cardPanel=1 cards=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-20 --sim 0 --log 0 --cards 25 --usecard 25 --stock-card-close --shot "$SHOT"
# 8q. M2.69 地图物件触发消息：礼物/宝箱用原版消息框+价格反应，陷阱/狗/炸弹无自创气泡
obj_gift_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 95 --log 1 \
  --obj 13:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$obj_gift_out" | grep -q '^passive-announce card=0 text=得到.*！$' && \
   printf '%s\n' "$obj_gift_out" | grep -q '^log: \[say p0 f0\]'; then
  echo "PASS [obj-gift-msg-reaction]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-gift-msg-reaction]"
  FAIL=$((FAIL + 1))
fi
obj_gift_pass_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --obj 13:23 --stand-p 0:23 --arrive-pass 0 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$obj_gift_pass_out" | grep -q '^passive-announce card=0 text=得到'; then
  echo "PASS [obj-pass-no-trigger]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-pass-no-trigger]"
  FAIL=$((FAIL + 1))
fi
god_pass_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 0 \
  --obj 1:23 --stand-p 0:23 --arrive-pass 0 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$god_pass_out" | grep -q '^god-fx: player=0 god=1$'; then
  echo "PASS [god-pass-no-trigger]"
  PASS=$((PASS + 1))
else
  echo "FAIL [god-pass-no-trigger]"
  FAIL=$((FAIL + 1))
fi
god_stop_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 0 \
  --obj 1:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$god_stop_out" | grep -q '^god-fx: player=0 god=1$'; then
  echo "PASS [god-stop-triggers]"
  PASS=$((PASS + 1))
else
  echo "FAIL [god-stop-triggers]"
  FAIL=$((FAIL + 1))
fi
obj_treasure_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 95 --log 1 \
  --obj 14:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$obj_treasure_out" | grep -q '^passive-announce card=0 text=得到５００點券！$' && \
   printf '%s\n' "$obj_treasure_out" | grep -q '^log: \[say p0 f0\]' && \
   printf '%s\n' "$obj_treasure_out" | grep -q 'points=500 '; then
  echo "PASS [obj-treasure-msg-reaction]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-treasure-msg-reaction]"
  FAIL=$((FAIL + 1))
fi
run_case obj-roadblock-reaction \
  '^log: \[say p0 f1\] 麥凍路啦！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --obj 16:23 --stand-p 0:23 --arrive 0 --shot "$SHOT"
obj_mine_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --obj 17:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$obj_mine_out" | grep -q '^log: \[say p0 f1\] 誰人放的！！！$' && \
   printf '%s\n' "$obj_mine_out" | grep -q 'hosp=2 '; then
  echo "PASS [obj-mine-reaction]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-mine-reaction]"
  FAIL=$((FAIL + 1))
fi
obj_bomb_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --obj 18:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$obj_bomb_out" | grep -q '^log: \[say p0 f2\] 猴死囝仔！$' && \
   ! printf '%s\n' "$obj_bomb_out" | grep -q '^passive-announce'; then
  echo "PASS [obj-bomb-reaction]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-bomb-reaction]"
  FAIL=$((FAIL + 1))
fi
obj_dog_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --obj 11:23 --stand-p 0:23 --arrive 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$obj_dog_out" | grep -q 'hosp=2 ' && \
   ! printf '%s\n' "$obj_dog_out" | grep -q '^log: \[say p0 f1\]' && \
   ! printf '%s\n' "$obj_dog_out" | grep -q '惡犬'; then
  echo "PASS [obj-dog-silent]"
  PASS=$((PASS + 1))
else
  echo "FAIL [obj-dog-silent]"
  FAIL=$((FAIL + 1))
fi
# 8r. M2.70 探视保释：原版提示、YES/NO 居中、成功结束台词、AI 保释消息框
run_case bail-hospital-poor \
  '^bail-click 0: x=350 y=160 hosp=1 kind=6 pick=-1 msg=1 finishing=0 stage=0 points=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 hospital 3 --event 5 --sim 1 --points 0 \
  --bail-click 350,160 --shot "$SHOT"
run_case bail-hospital-yes \
  '^bail-click 1: x=290 y=240 hosp=1 kind=6 pick=1 msg=0 finishing=1 stage=0 points=69$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 hospital 3 --event 5 --sim 1 --points 99 \
  --bail-click 350,160 --bail-click 290,240 --shot "$SHOT"
run_case bail-hospital-close \
  '^bail-tick 240: kind=0 pick=-1 msg=0 finishing=0 stage=0 points=69$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 hospital 3 --event 5 --sim 1 --points 99 \
  --bail-click 350,160 --bail-click 290,240 --bail-tick 240 --shot "$SHOT"
run_case bail-prison-close \
  '^bail-click 1: x=290 y=240 hosp=0 kind=0 pick=-1 msg=0 finishing=0 stage=0 points=69$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 prison 3 --event 4 --sim 1 --points 99 \
  --bail-click 240,80 --bail-click 290,240 --shot "$SHOT"
bail_ai_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 4 --auto 1 --custody 1 hospital 3 \
  --points 100 --event 5 --sim 1 --log 0 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$bail_ai_out" | grep -q '^passive-announce card=0 text=保釋' && \
   ! printf '%s\n' "$bail_ai_out" | grep -q '^log: .*保釋'; then
  echo "PASS [bail-ai-announce]"
  PASS=$((PASS + 1))
else
  echo "FAIL [bail-ai-announce]"
  FAIL=$((FAIL + 1))
fi
run_case bail-ui-insufficient \
  '^bail-ui: arg=1 hosp=1 cands=1 pick=-1 msg=1 finishing=0 stage=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 hospital 3 --event 5 --sim 1 --points 0 \
  --bail-ui 1 --shot "$SHOT"
run_case bail-ui-prison-pick \
  '^bail-ui: arg=2 hosp=0 cands=1 pick=1 msg=2 finishing=0 stage=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --custody 1 prison 3 --event 4 --sim 1 --points 99 \
  --bail-ui 2 --shot "$SHOT"
# 8s. M2.71 lottery win / engineering demolish remove non-original say
lottery_no_say_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 \
  --sim 1 --log 1 --lottery-draw 6 --ticket 0:1 --ticket 0:2 --ticket 0:3 --ticket 0:4 --ticket 0:5 \
  --ticket 0:6 --ticket 0:7 --ticket 0:8 --ticket 0:9 --ticket 0:10 --ticket 0:11 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$lottery_no_say_out" | grep -q 'cash=111000' && \
   ! printf '%s\n' "$lottery_no_say_out" | grep -q '^log: '; then
  echo "PASS [lottery-no-self-say]"
  PASS=$((PASS + 1))
else
  echo "FAIL [lottery-no-self-say]"
  FAIL=$((FAIL + 1))
fi
eng_no_say_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --seed 12345 \
  --sim 0 --log 1 --own-land 1:2:5 --set-vehicle 0:3 --settle-land 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$eng_no_say_out" | grep -q '^landstate: L1\[o2 lv0 c0 tmp00\]$' && \
   printf '%s\n' "$eng_no_say_out" | grep -q '^log: \[say ' && \
   ! printf '%s\n' "$eng_no_say_out" | grep -q '^log: [^[]'; then
  echo "PASS [engineering-no-self-say]"
  PASS=$((PASS + 1))
else
  echo "FAIL [engineering-no-self-say]"
  FAIL=$((FAIL + 1))
fi
# 8t. M2.72 insurance / event / holiday message boxes
run_case event6-msg \
  '^passive-announce card=0 text=得點券[0-9]+點$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 6 --shot "$SHOT"
run_case event6-msg-ms \
  '^passive-announce-ms: 2000$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 6 --shot "$SHOT"
run_case event10-msg \
  '^passive-announce card=0 text=得點券５０點$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 10 --shot "$SHOT"
run_case event10-msg-ms \
  '^passive-announce-ms: 1000$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 10 --shot "$SHOT"
run_case event11-msg \
  '^passive-announce card=0 text=得點券３０點$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 11 --shot "$SHOT"
run_case event12-msg \
  '^passive-announce card=0 text=得點券１０點$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 12 --shot "$SHOT"
run_case event13-msg \
  '^passive-announce card=22 text=得到送神符！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 13 --shot "$SHOT"
run_case insurance-msg \
  '^passive-announce card=0 text=保險期間\|\|得到理賠金\|\|4000元$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 3 --log 0 --give-ins 0:10 \
  --own-fac 1:2:1:1 --settle-fac 1 --shot "$SHOT"
run_case holiday-christmas-msg \
  '^passive-announce card=[0-9]+ text=聖誕節\|\|阿土伯得到.*！$' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-25 --sim 3 --log 0 \
  --holiday-test --shot "$SHOT"
# M2.99 农历表扩展到 2021-2100：2026 正月初一命中新春音乐；地图 6 除夕（农历腊月最后一天）送卡
run_case holiday-cny-2026 \
  '^festival: music=14 theme=15 restday=1$' \
  --newgame --players 1 --skip-setup --seed 12345 --date 2026-02-17 --sim 1 --log 1 \
  --holiday-test --shot "$SHOT"
# 原版 rich4.asm:16195-16245 地图分支：5=恐龍蛋節，6=除夕，4=銀河系和平日
run_case holiday-eve-2026 \
  '^passive-announce card=[0-9]+ text=恐龍蛋節\|\|阿土伯得到.*！$' \
  --newgame --players 1 --skip-setup --seed 12345 --gmap 5 --date 2026-02-16 --sim 3 --log 0 \
  --holiday-test --shot "$SHOT"
run_case holiday-eve-map6-2026 \
  '^passive-announce card=[0-9]+ text=除夕\|\|阿土伯得到.*！$' \
  --newgame --players 1 --skip-setup --seed 12345 --gmap 6 --date 2026-12-25 --sim 3 --log 0 \
  --holiday-test --shot "$SHOT"
run_case holiday-galaxy-2026 \
  '^passive-announce card=[0-9]+ text=銀河系和平日\|\|阿土伯得到.*！$' \
  --newgame --players 1 --skip-setup --seed 12345 --gmap 4 --date 2026-12-25 --sim 3 --log 0 \
  --holiday-test --shot "$SHOT"
# 圣诞音乐 raw 13 -> 原版 MIDI14-1（主题 14）
run_case holiday-xmas-music \
  '^festival: music=13 theme=14 restday=1$' \
  --newgame --players 1 --skip-setup --seed 12345 --date 2026-12-25 --sim 1 --log 1 \
  --holiday-test --shot "$SHOT"
# M3.20：原版只在换日（回合绕回 0 号玩家）触发节日效果；新游戏直接开在 12/25 不触发
xmas_new_out="$("$EXE" "${GAME_OPT[@]}" --date 2026-12-25 --newgame --players 1 --skip-setup --seed 12345 \
  --sim 3 --log 1 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$xmas_new_out" | grep -q '^festival: music=0 theme=0 restday=1$' ||
   printf '%s\n' "$xmas_new_out" | grep -q '^passive-announce .*聖誕節'; then
  echo "FAIL [holiday-newgame-christmas-no-trigger]"
  FAIL=$((FAIL + 1))
else
  echo "PASS [holiday-newgame-christmas-no-trigger]"
  PASS=$((PASS + 1))
fi
# M3.19 正常回绕换日路径：12/24 -> 12/25 给每名在世玩家发卡
run_case holiday-next-day-christmas \
  '^passive-announce card=[0-9]+ text=聖誕節\|\|阿土伯得到.*！$' \
  --newgame --players 2 --skip-setup --seed 12345 --date 2026-12-24 --sim 3 --log 0 \
  --next-day-test 2 --shot "$SHOT"
# M3.27 月结悲情/冠军 FLC 按原版 flags 高字节重复次数播放（09 §7.12）；动画开 2s 后重画舞台再 1s
run_case month-report-unlucky-flc-wait \
  '^month report: n=4 unlucky=1 champion=0 .* steps=14 step=6 wait=2\.56$' \
  --newgame --players 4 --skip-setup --seed 12345 --date 2026-12-19 --anim 1 \
  --month-stats 0:1000:0:0 --month-stats 1:5000:0:0 --month-report 6 --shot "$SHOT"
run_case month-report-champion-flc-wait \
  '^month report: n=4 unlucky=1 champion=0 .* steps=14 step=11 wait=2\.84$' \
  --newgame --players 4 --skip-setup --seed 12345 --date 2026-12-19 --anim 1 \
  --month-stats 0:1000:0:0 --month-stats 1:5000:0:0 --month-report 11 --shot "$SHOT"
# M3.12 读档时按原版清掉节日音乐计数（ui_save_load.asm loc_00404104）
FEST_SAVE="${SHOT}.r4sv"
"$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 1 --skip-setup --seed 12345 \
  --sim 1 --log 0 --save-test "$FEST_SAVE" --shot "$SHOT" >/dev/null 2>&1
fest_load_out="$("$EXE" "${GAME_OPT[@]}" --date 2000-12-25 --newgame --players 1 --skip-setup --seed 12345 \
  --sim 1 --log 0 --holiday-test --load-test "$FEST_SAVE" --sim 1 --log 1 --shot "$SHOT" 2>&1)"
if printf '%s\n' "$fest_load_out" | grep -q '^festival: music=0 '; then
  echo "PASS [holiday-music-reset-on-load]"
  PASS=$((PASS + 1))
else
  echo "FAIL [holiday-music-reset-on-load]"
  FAIL=$((FAIL + 1))
fi
# 8u. M2.74 特殊格落地音效：E1 不播，E9 播43（不是48），E10..13 播48，E14..16 播43
run_case event2-sfx43 \
  '^sfx 43$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 2 --shot "$SHOT"
run_case event9-sfx43 \
  '^sfx 43$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 9 --shot "$SHOT"
run_case event10-sfx48 \
  '^sfx 48$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 10 --shot "$SHOT"
run_case event13-sfx48 \
  '^sfx 48$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 13 --shot "$SHOT"
run_case event16-sfx43 \
  '^sfx 43$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 --event 16 --shot "$SHOT"
event1_sfx_out="$("$EXE" "${GAME_OPT[@]}" --newgame --date 2026-12-19 --players 2 --skip-setup --seed 12345 \
  --sim 1 --log 0 --event 1 --shot "$SHOT" 2>&1)"
if ! printf '%s\n' "$event1_sfx_out" | grep -q '^sfx 43$' && \
   ! printf '%s\n' "$event1_sfx_out" | grep -q '^sfx 48$'; then
  echo "PASS [event1-no-landing-sfx]"
  PASS=$((PASS + 1))
else
  echo "FAIL [event1-no-landing-sfx]"
  FAIL=$((FAIL + 1))
fi
# 8v. M2.76 命运 32（卖光卡片/道具）与魔法屋 0/8 的池回收、车辆/小福神保护、点数与公告
run_case fate32-sells-cards-points \
  '^p0 char=4 .*points=765 .*cards=0 ' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --give-points 0:100 --give-card 0:1,0:2 --give-tool 0:2 --set-vehicle 0:1 \
  --fate 32 --shot "$SHOT"
run_case fate32-sells-tools-empty \
  '^  tools: vehicle=0 engTurns=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --give-points 0:100 --give-card 0:1,0:2 --give-tool 0:2 --set-vehicle 0:1 \
  --fate 32 --shot "$SHOT"
run_case fate32-good-god-protect \
  '^passive-announce card=0 text=大福神保佑\|\|逃過此劫！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 \
  --give-god 4 --fate 32 --shot "$SHOT"
run_case magic0-return-cardpool \
  '^cardpool: 1=1 2=2 ' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --log 1 \
  --set-cash 0:1000000 --give-points 0:100 --give-card 0:1,0:2 \
  --debug-magic 0:0 --shot "$SHOT"
run_case magic8-return-toolpool \
  '^toolpool: 1=9 2=9 3=9 4=9 5=11 6=10 7=10 8=9$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --log 1 \
  --set-cash 0:1000000 --give-points 0:100 --give-tool 0:2 --set-vehicle 0:1 \
  --debug-magic 0:8 --shot "$SHOT"
run_case fate10-return-vehicle-toolpool \
  '^toolpool: 1=8 2=8 3=8 4=8 5=11 6=10 7=10 8=8$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 0 --log 1 \
  --set-vehicle 0:1 --fate 10 --shot "$SHOT"
run_case fate4-card-percent   '^fate-display index=4 illus=481 text=侵入銀行電腦\|挪用其他人存款10％$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --fate 4 --shot "$SHOT"
run_case owner-hotel-exempt-box   '^passive-announce card=0 text=孫小美住宿中\|\|免收過路費！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --own-land 1:2:5 --give-status 1:1:2 --settle-land 1 --shot "$SHOT"
run_case god1-fee-half-box   '^passive-announce card=0 text=小財神顯靈\|\|過路費減免一半！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --own-land 1:2:5 --give-god 1 --settle-land 1 --shot "$SHOT"
run_case god5-fee-half-box   '^passive-announce card=0 text=小窮神顯靈\|\|過路費加付50％！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --own-land 1:2:5 --give-god 5 --settle-land 1 --shot "$SHOT"
run_case god2-luck-gain-box  '^passive-announce card=0 text=大財神保佑\|\|獎金加倍！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 2 --fate 20 --shot "$SHOT"
run_case god2-luck-fee-box   '^passive-announce card=0 text=大財神保佑\|\|免付罰金！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 2 --fate 14 --shot "$SHOT"
run_case god5-luck-gain-box  '^passive-announce card=0 text=小窮神作祟\|\|獎金作廢！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 5 --fate 20 --shot "$SHOT"
run_case god5-luck-fee-box   '^passive-announce card=0 text=小窮神作祟\|\|罰金加倍！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 5 --fate 14 --shot "$SHOT"
run_case god4-luck-fate-box  '^passive-announce card=0 text=大福神保佑\|\|逃過此劫！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 4 --fate 6 --shot "$SHOT"
run_case god7-luck-bad-box   '^passive-announce card=0 text=小衰神作祟\|\|倒霉加倍！$'   --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0   --give-god 7 --fate 6 --shot "$SHOT"
run_case god7-drop-random-card \
  '^passive-announce card=0 text=小衰神附身\|\|遺失.+！$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 \
  --give-card 0:1,0:2,0:3 --give-god-late 7 --shot "$SHOT"
run_case god8-drop-half-cards \
  '^p0 char=4 node=23 ref=8001 cash=100000 deposit=100000 loan=0 due=0 rej=0 stop=0 points=0 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=3 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=6 god=8 godDays=7 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0$' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 0 \
  --give-card 0:1,0:2,0:3,0:4,0:5,0:6 --give-god-late 8 --shot "$SHOT"
# M2.88：月结界面未打开时不得每帧 stopVoice（会打断角色/新闻/命运语音）
run_case audio-idle-month-keeps-voice \
  '^audio: idle-month-keeps-voice=1$' \
  --audio-test

# M3.18 bank lobby: paused lending blocks loan button; zero loan blocks repay; valid clicks open prompts.
run_case bank-lobby-stop-loan \
  '^bank-lobby-click: ask=9 prompt=0 loan=0 cash=100000 deposit=100000$' \
  --newgame --players 1 --skip-setup --seed 12345 --bank-at 1 --bank-stop-days 1 --bank-lobby-click 345,345 --shot "$SHOT"
run_case bank-lobby-loan-open \
  '^bank-lobby-click: ask=9 prompt=1 loan=0 cash=100000 deposit=100000$' \
  --newgame --players 1 --skip-setup --seed 12345 --bank-at 1 --bank-lobby-click 345,345 --shot "$SHOT"
run_case bank-lobby-repay-disabled \
  '^bank-lobby-click: ask=9 prompt=0 loan=0 cash=100000 deposit=100000$' \
  --newgame --players 1 --skip-setup --seed 12345 --bank-at 1 --bank-lobby-click 530,345 --shot "$SHOT"
run_case bank-lobby-repay-open \
  '^bank-lobby-click: ask=9 prompt=2 loan=5000 cash=100000 deposit=105000$' \
  --newgame --players 2 --skip-setup --seed 12345 --setloan 5000 10 --bank-at 1 --bank-lobby-click 530,345 --shot "$SHOT"
run_case bank-lobby-exit \
  '^bank-lobby-click: ask=0 prompt=0 loan=0 cash=100000 deposit=100000$' \
  --newgame --players 1 --skip-setup --seed 12345 --bank-at 1 --bank-lobby-click 590,450 --shot "$SHOT"

# M3.32 god slot: fixed original Big5 notices must not depend on game.message().
for slot_god in 1 2 5 6; do
  run_case "slot-text-god-$slot_god" \
    "^slot-text: god=$slot_god ok=1$" \
    --skip-setup --seed 12345 --slot-test "$slot_god" --shot "$SHOT"
done

# M3.33 title new-game path: START -> map0; NEW STAGE -> map4.
run_case title-start-newgame \
  '^title-newgame-test group=0 map=0 stage=0 stockGroup=0 ok=1$' \
  --title-newgame-test 0 --shot "$SHOT"
run_case title-newstage-newgame \
  '^title-newgame-test group=4 map=4 stage=1 stockGroup=4 ok=1$' \
  --title-newgame-test 1 --shot "$SHOT"

# M3.33 loading any custom save must switch map data before deserializing (map6).
MAP6_SAVE="$OUT/map6_load.sav"
"$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --newgame --players 2 --skip-setup --gmap 6 --seed 12345 --sim 1 \
  --save-test "$MAP6_SAVE" --shot "$OUT/map6_gen.png" >/dev/null 2>&1
run_case load-map6-save \
  '^load .*map6_load\.sav -> 1$' \
  --newgame --players 2 --skip-setup --seed 12345 --load-test "$MAP6_SAVE" --shot "$SHOT"

# M3.35 magic house spell 1: each target gets its own announcement and 3 fate cards.
run_case magic-house-fate-sequence \
  '^magic-fate-sequence targets=4 complete=1$' \
  --newgame --players 4 --skip-setup --seed 12345 --auto 1 --sim 80 --log 1 --mute \
  --debug-magic 0:1 --shot "$SHOT"

# M3.36 four-map endings: pre-decoded MJPEG/PCM cutscenes (original IV50 AVIs).
run_case cutscene-endings-classic \
  '^cutscene: end_classic 320x240 frames=450 fps=15\.000 duration=30\.00s audio=1 decode=ok$' \
  --cutscene-test 0:0 --mute
run_case cutscene-endings-newstage \
  '^cutscene: ending_01 640x480 frames=328 fps=10\.000 duration=32\.80s audio=1 decode=ok$' \
  --cutscene-test 1:0 --mute
run_case cutscene-endings-all \
  '^cutscene-test: clips=15 frames=9214 ok=1$' \
  --cutscene-test all --mute
# M3.37 opening flight clips: original FLYTW/FLYCHINA/FLYJP/FLYUS or AIRPLANE before the Jump sequence.
run_case cutscene-opening-all \
  '^cutscene-test: clips=5 frames=533 ok=1$' \
  --cutscene-test opening --mute
run_case opening-flight-pick-classic \
  '^cutscene: fly_tw 640x480 frames=100 fps=15\.000 duration=6\.69s audio=1 decode=ok$' \
  --cutscene-test opening:0 --mute
run_case opening-flight-pick-super \
  '^cutscene: airplane 640x480 frames=133 fps=9\.990 duration=13\.31s audio=1 decode=ok$' \
  --cutscene-test opening:4 --mute
# M3.38 用户反馈：空地神明显灵必须先结算再购买（天使先加盖，台北市 2500+500=3000）
run_case god-angel-empty-before-buy \
  '^p0 char=4 .* cash=97000 ' \
  --newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 1 \
  --give-god 9 --own-land 1:0:0 --settle-land 1 --drive --answer y --shot "$SHOT"
# M3.39 拆除卡可以拆除玩家身上的定时炸弹（对象索引 8 → 实例 0x8900）
run_case demolish-attached-bomb \
  '^p0 char=4 .* cards=0 ' \
  --newgame --players 2 --skip-setup --seed 12345 --bomb 0 --cards 12 --usecard 12 --pick 35072 --sim 2 --log 1 --mute --shot "$SHOT"
# M3.44 卡片宣告先收起卡框；卡片效果失败（被动卡 18）后恢复卡框
run_case card-announce-panel-restore \
  '^card-announce: slot=0 ok=0 panel=1$' \
  --newgame --players 2 --skip-setup --seed 12345 --cards 18 --card-announce 0 --card-announce-end --mute --shot "$SHOT"
if [ "$STRESS" != 0 ]; then
  SF=0
  SN=0
  for m in 0 1 2 3 4 5 6 7; do
    s=1
    while [ "$s" -le "$STRESS" ]; do
      "$EXE" "${GAME_OPT[@]}" --date 2026-12-19 --skip-setup --gmap "$m" --auto 1 --seed "$s" --sim 30000 --log 0 --shot "$OUT/stress.png" >/dev/null 2>&1 || { echo "STRESS FAIL map=$m seed=$s"; SF=$((SF + 1)); }
      SN=$((SN + 1))
      s=$((s + 1))
    done
  done
  if [ "$SF" = 0 ]; then
    echo "PASS [stress] $SN runs"
    PASS=$((PASS + 1))
  else
    echo "FAIL [stress] $SF/$SN"
    FAIL=$((FAIL + 1))
  fi
fi

echo "smoke: pass=$PASS fail=$FAIL"
[ "$FAIL" = 0 ]
