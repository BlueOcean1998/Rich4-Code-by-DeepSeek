# 进度与设计笔记

## 里程碑

### M0.0 素材档案可读（完成）
- MKF 解压（移植自 rich4-asm `mkf_decompress.c`）与档案解析；Data.mkf 602 项、map.mkf 298 项、Panel.mkf 113 项等均可打开。
- SPR/SMP 精灵解析；GND 地面解码（2304×2304，72×72 块，每块 32×32 调色板索引，RGB555 调色板于偏移 0x10）。
- `r4tool`：`info / res / png / pngall / raw`，可导出任意资源/帧为 PNG。
- FS 中文路径：统一 `wmain` + UTF-8 内部字符串。

### M0.1 台湾棋盘渲染（完成）
- 斜投影地面采样（连续仿射近似，原版查表法误差 ≤4px）；建筑/地块/设施/企业/景观/事件图标按 `(屏幕y<<4)|层` 排序绘制；缩放绘制。
- 截图：`build/shot_overview.png`、`build/shot_original_scale.png`。

### M0.2 角色 / 掷骰 / 移动 / 相机（完成）
- 4 名玩家、出生点、换回合、AI 自动掷骰、骰子动画、按节点逐段行走（每 tick 120ms，步速 8px/帧）、剩余步数显示。
- 角色精灵 `Data#128+角色*21+槽位`，8 方向 × fpd 帧；屏幕方向 `(dir-rot)&7`；当前行动者层 0xD。
- 镜头每帧跟随当前行动者。

### M0.3 地产与设施规则（完成，规则依据 `docs/rules/02`）
- `src/game/board.h|.cpp`：买地/升级、过路费、连锁店（同名同主非连锁地块合计）、设施买地/建设/升级/收费（旅馆天数转盘、购物中心倍数转盘、加油站按车辆、研究所不收费）、转让/破产、每日结算（物价指数、到期归公、月初存款 ×1.1）、日期推进。
- 人类买地/升级/设施时弹出 YES/NO 或设施类型菜单（`Phase::Ask` + `AskKind`），AI 按保留金规则决策并在建设时随机选类型。
- 消息框 Data#517.5 (220,140)、YES/NO Data#440 (172,296)、设施类别 Data#517.4 (43,279)：左键松开决定、右键取消/NO、Y/N 热键；通知可被鼠标/按键松开提前结束。

### M0.4 真实 HUD（完成）
- `src/core/text.h|.cpp`：GDI 文字渲染（白色字形 → alpha 蒙版，2px 边距，同参数缓存），`formatNumber`、BIG5→UTF-8 转换。
- `src/app/main.cpp`：工具列、玩家面板（头像/名字/资金/存款/总资产/色条/分页）、物價指數、日历（年月日/星期/季节背景）、GO 按钮（500ms 闪烁，可点击）、消息框/提问框、设施菜单、剩余步数数字、设施类型图标。
- 截图：`build/shot_hud0.png`、`shot_msg.png`、`shot_ask.png`、`shot_menu.png`。

### M0.5 事件格：命运 / 点券 / 住院坐牢（完成，规则依据 `docs/rules/01`、`06`）
- `Game::resolveLanding()` 先看节点 `state` 低字节事件 id（E≠0 走事件，E=0 才结算地产/设施）。
- **命运**（E=3）：37 张牌（0..36，33..36 为地图专属）开局用共享 LCG 洗牌一次后循环抽取，不满足前置的牌跳过消耗；实现全部 0..32、33..36 通用/坐牢分支（金额×物价指数，神明 luck 恒 0，无免罪/嫁祸卡）；车辆前置会把 10↔11、12↔13、14/15/16 改写成对应载具的牌；`resolveFate()` 内 `fatePrecondition()` 负责筛选。
- **点券格**（E=10/11/12）：+50/+30/+10 点券；**小游戏格**（E=6/7/8）：AI 或关闭动画时按原版直接 `rand()%20+50` 点券（消息 2s），人类且开启动画时进入真小游戏（见 M0.27）。
- **住院/坐牢/出国**（`PlayerState::hospitalDays/prisonDays/transitDays`）：`addDaysHospital/Prison/Transit` 把角色传到地图 8001/8002 节点并隐藏精灵，已有同类天数则叠加；`update()` 的 Idle 阶段用 `skipAbsentTurn()` 每回合递减并跳过回合（消息约 1s 后 endTurn）；`main.cpp` 渲染时跳过在院/在狱/出国玩家。
- 测试钩子：`--event <n>` 对玩家 0 触发事件 n；`--seed` 可复现命运牌序（seed 12 → 掉進水溝就醫 3 天，验证住院跳过回合）。

### M0.6 新闻事件（完成，规则依据 `docs/rules/06` §4、`rich4-master/csrc/news.c`）
- `Game::m_newsDeck`（0..35，Fisher–Yates 洗一次，`m_newsPtr` 循环抽取），`resolveNews()` 跳过不满足 `newsPrecondition()` 的牌；`applyNews()` 实现全部 36 条：
  - 0/1/2/3 全体在狱者释放 / 刑期 +3 / 全体住院者出院 / 住院 +3；
  - 4 外星人攻打地球：以随机有建筑物业为中心 ±100 窗口清除地/设施，窗口内未住院坐牢出国的玩家丢车并住院 3 天；
  - 5 摧毀建筑一栋（清 1 处）；6/14 同街道地价 ×1.3 / ×0.7（设施仅改 landPrice）；8/9 地最多者 +10000×PI、最少者 +5000×PI；11 所得税（现金 5% 给系统）；12 地价税（(地价+建筑投入+设施价+level×fee[0])/20×PI）；15/21 随机地/设施降 1 级；16/17 行人/有车者 `stopDays=1`；18 强烈地震（随机地同街各降 1 级，或设施降 1）；19 山洪清除 1 处；20 超级台风 ±100 窗口内全部降级；22 仅消息；23 无贷且存款>0 者存款 +10%。
  - 股票/企业相关（10、13、24..35、29）前置恒 false 直接跳过；消息为 1.8s 繁体“新聞：…”。
- `update()` Idle 阶段新增 `stopDays` 消耗：`本回合停止行動`，约 1s 后 endTurn。
- 验证：`--event 2` 显示“新聞：超級颱風”；`--sim 60000 --auto 1 --seed 12345` 正常结束（约 0.3s）；`--sim 100000 --auto 1 --seed 7` 日志出现“新聞：外星人攻打地球”。

### M0.7 探监 / 探病保释（完成，规则依据 `docs/rules/06` §9.5）
- `Game::resolveVisit(bool hospital)`：E=4 监狱探监 / E=5 医院探病格不再入狱住院；列出在押（`prisonDays>0` / `hospitalDays>0`）的其它玩家为候选。
- AI：`rand()&1==0` 直接放弃；否则随机选候选，点券 >30 时扣 30 点券释放（原版“保释需点券大于 30”，与 ≤300 的特殊角色规则无关，本作无特殊角色）。
- 人类：`AskKind::Bail` 弹窗（Data#517.5 标题“醫院探病/監獄探監 保釋30點券”、候选行“角色 (剩 N)”）；左键点候选行释放此人、YES 释放第一候选、NO/右键/Y 键释放第一候选或 N 拒绝；点券不足提示“點數不足”。`chooseBail()` 结算后回到 Settle。
- `releaseFromPlace()` 直接将天数清零（原版置 0x80 后下回合走到门口格再判定，属于已知简化）。
- 测试钩子：`--custody <玩家> h|p <天数>`（置于医院/监狱）、`--points <n>`（设置玩家 0 点券）；验证：`--custody 1 h 5 --event 5 --sim 30` 弹出“醫院探病 保釋30點券 / 孫小美 (剩 5)”；`--points 100 --custody 1 h 5 --event 5 --drive --answer y --sim 300 --log` 后 p0 points=70、p1 hosp=0。
- 截图：`build/shot_bail.png`。

### M0.8 乐透（完成，规则依据 `docs/rules/06` §8）
- 号码 01..36，每号唯一归属；每张固定 1000 元（不乘物价指数）进奖池；人类现金 ≥1000 时可买 1 张或右键放弃，电脑现金 >1000 时随机买一个空号。
- 每月 15 日日推进后开奖：有人持票 ≥11 张时从已售号中随机抽取，否则在 1..36 均匀抽取；中奖者独得奖池并清空奖池与所有号码，无人中奖则号码与奖池保留。系统收款（罚款、税金等 `transfer` 的 `to == -1` 分支）进入奖池；玩家破产释放其号码。
- 界面：`Panel#12.0` 酒吧背景、售出格压暗、女郎 `12.1`@(210,-5)、对话框 `12.8`@(360,20)、奖金条 `12.9`@(28,27) 与白色粗体奖池金额、红圈 `12.7` 悬停、说明文字；左键点号码、右键放弃；`--event 9` / `--day <n>` / `--drive --answer <号码|n>` 可测试。
- 验证：`--event 9 --sim 30 --shot build/shot_lotto.png`；`--event 9 --drive --answer 7 --sim 100 --log` 后 p0 cash=59000、日志“拜拜！祝您中獎！”；`--day 14 --event 9 --drive --answer 7 --sim 9000 --seed 124` 日志“阿土伯 中了樂透！奖金 1000元”（seed 142 奖金 15850 元），200 个种子中 4 次中奖。
- 截图：`build/shot_lotto.png`。

### M0.9 银行（完成，规则依据 `docs/rules/02` §8、`09` §7.7）
- `PlayerState` 新增 `loanDue / bankRejectDays / bankStopDays`；`AskKind` 新增 `BankAtm / BankCounter`。玩家回合开始（`update()` Idle 顶部）调用 `applyBankTurnStart`：按原版 0x80 语义递减拒绝往来/暂停放款天数；贷款到期日 `d<=0` 用 `forceLoanRepay` 先存款后现金强制扣款（不足破产），人类 `d<=3` 提示剩余天数。
- `resolveBank()`（E=14）：拒绝往来者直接提示并返回；暂停放款时人类只能存款；人类流程 ATM → 柜台，AI 连续完成 `aiBankAtm()`（按角色现金比例 kCashPercent，月初×1.5/月末×0.5，限 0.1..0.9，偏差<0.25 不动）与 `aiBankCounter()`（还款条件 2×loan<deposit 或 d<=6 且现金+存款>=1.1×loan；借款倾向表、1/10 随机拒绝、现金+存款>=30000 门槛、暂停放款不借）。
- 人类操作：ATM 存/提无手续费，键盘 0-9/Backspace/C/M/Enter/ESC 与鼠标键区/EXIT/模式页签；柜台贷款额度 `max(0, 财富-贷款)` 进存款、首笔到期日 今天+90 天（已存在则不改）、无利息；还款先存款后现金，现金+存款不足提示“现金不足”不破产，还清清到期日；右键离开 ATM→柜台、柜台右键/EXIT 离开结束。
- 规则联动：新闻 22 全体存活者 `bankStopDays=15`；命运 2 加贷 10000×物价指数（到期日 0 时设今天+90）；命运 3 `bankRejectDays=30`；月月初利息仅 `loan==0` 时存款×1.1。贷款额度未计手续费（原版亦无）。
- UI：`Panel#24` ATM 机身 (60,71)，模式选中帧、18×32 大数字、进度条 `blitPart`、底部提示；`Panel#23.0` 柜台大厅 + 百叶窗 + 账户卡 (440,0)（姓名/现金/存款/贷款）+ 申請貸款/償還貸款 按钮区 + 输入弹框（Data#517.5）。`--bank "<动作;…>"` 测试脚本（withdraw/deposit/finish/loan/repay/leave/stop）。截图：`build/shot_atm.png`、`build/shot_counter.png`。
- 验证：`--event 14 --sim 30 --shot` 打开 ATM；`--event 14 --drive --bank "deposit:5000;withdraw:10000;finish;loan:30000;leave"` 后 p0 cash=65000 deposit=115000 loan=30000 due=今天+90；`finish;loan:30000;repay:10000;leave` 后 loan=20000 deposit=110000；`--setloan 50000 1 --auto 1 --sim 4000 --log` 到期强制扣款后 loan=0、存款精确减少 50000。未测：拒绝往来/暂停放款/破产的专场景（逻辑已写，可用新闻 22/命运 3 等间接触发）。

### M0.10 卡片系统（部分完成，规则依据 `docs/rules/04-cards.md` §1–§4、`09` 工具列/卡片面板）
- 数据层：`PlayerState` 新增 `cards[15]`、`sleepDays / sleepwalkDays / turtleDays`；`Game` 新增 `m_cardPool[31]`、`m_cardPanel`。`kCardNames[31]`、`kCardPrices[31]`、`kCardSupply[31]`、`cardPrice(id)`。`receiveCard`（先空槽，满 15 张则仅当新卡严格比手牌最低价贵时替换并归还库存）、`consumeCard`（删首个同 ID 槽、前移、库存 +1）、`giveRandomCard`（按库存加权、上限 128 池）、破产时手牌全部归还库存。
- 回合开始：`tickTurnCounters` 按 0x80 语义递减冬眠/梦游/乌龟（在院/牢/消失者不递减）。冬眠非零或 0x80：本回合提示并结束（`Phase::EndWait`）；乌龟非零：`requestRoll` 不掷骰直接 `Phase::Move` 剩余步数 1。冬眠/梦游中的地主不收过路费（地产与设施均判断）。
- E=13：`resolveEvent(13)` 抽随机卡并提示“×× 得到××卡！”；库存空提示“卡片已经送完了”。
- 人类 UI：卡片面板 `Panel#11.0` 画在 (14,130)，15 格中心 (59+80col,163+56row) 写 20px 白色粗体卡名（阴影 0x101010）；工具栏卡片按钮（i=8，x 320..359，y 0..39）左键松开打开（仅人类 Idle）；左键点格 `useCardSlot(slot)`（Ctrl 等修饰键暂未做），右键关闭；面板打开时不响应 GO/平移/滚轮/键盘平移/空格掷骰，`requestRoll`、`endTurn` 自动关闭。
- 已实现效果：卡 1 均富卡（所有 active 玩家现金取平均）；卡 15 冬眠卡（其他 active、在图上且不在院/牢/消失者 `sleepDays=5`，先清梦游）。其余卡 `applyCardEffect` 返回 false，提示“××卡：暂未实现”，不消耗、面板保持打开（卡 2..30 待做，需目标选择/地产/神明等子系统）。
- 测试参数（`rich4.exe`）：`--cards <ids>`（逗号分隔给 p0 发卡）、`--open-cards`（打开面板截图）、`--usecard <id>`（使用 p0 手中首个该 ID 卡）。`--log` 增加 cards/sleep/turtle 输出。
- 验证：`--event 13 --sim 0 --log` → “阿土伯 得到拆除卡！”且 p0 cards=1；`--cards 1,15,30,6,26 --open-cards --shot build/shot_cardpanel.png` 显示 5 张卡名；`--cards 1 --usecard 1 --log` → 全员 cash=75000、p0 cards=0；`--cards 15 --usecard 15 --sim 300 --auto 1 --seed 1 --log` → p1/p2/p3 sleep=4/5/5，日志“孙小美 冬眠中，本回合不行动”。

### M0.11 道具系统（部分完成，规则依据 `docs/rules/05-tools-and-shop.md` §3）
- 数据层：`PlayerState` 新增 `framesPerDir[21]`、`tools[14]`、`origVehicle / origDice / engTurns`；`Game` 新增 `m_toolPool[9]`、`m_toolPanel`、机器娃娃状态（`m_dollX/Y/X0/Y0/X1/Y1/Timer/Node/Last/Dir/Steps/SegTick/SegTicks/Anim`）。`kToolNames[14]`、`toolPrice(id)`、`toolSupply(id)`（1..8 各 10，9..13 无限）。开局每人发放 1/2/3/4/8/9 各 1。`receiveTool/consumeTool/useToolId/useToolSlot/getOffVehicle/destroyVehicle`。
- 车辆与骰子：`vehicleDiceMax(p)` 步行/工程车 1、机车 2、汽车 3；`beginSegment` 速度 8/12/16/8 px/tick、角色动画槽 `slot = vehicle*3+{0静止,1移动,2掷骰}`、`fpd = framesPerDir[slot]`；`requestRoll`、`endTurn`、`update` 中维护 `m_diceCount`；`engineDemolish` 停在他人地块/设施时降级（住宅 level=0 且非连锁；设施 level=0、type=0）。`tickEngineering` 回合开始递减 `engTurns`，到 0 恢复原车（若库存有）否则步行。
- 已实现道具：1 机器娃娃（克隆玩家节点、9 步、`Phase::ToolMove` 逐段插值，镜头跟随机器娃娃，每格清路障/地雷/炸弹；完成后回到 Idle）；5/6 机车/汽车（换车时旧车回库存；同类再用不消耗）；8 遥控骰子（`AskKind::DiceSelect`，选 1..6 后本次掷骰步数固定为 n 并消耗）；12 工程车（7 回合，保存原车，到期恢复；已乘工程车时再次使用无效）。2/3/4/7/9/10/11/13 返回“暂未实现”。
- UI：工具栏道具按钮（i=7，x 280..319）打开道具面板 `Panel#11.1`@(14,130)，按 ID 升序紧凑排列，图标 `Panel#11.2..14` 锚点 `(43+80col,163+56row)`，数量 `×N` 20px 白字黑边右对齐 x=93+80col、顶 y=153+56row；有车（1/2）时左下角显示 `Panel#11.15`“下车”格 (339..419,247..303)。左键点格使用、右键关闭；`requestRoll`/`endTurn` 自动关闭面板。
- 测试参数：`--tools <ids>`、`--open-tools`、`--usetool <id>`、`--dice <1..6>`、`--follow 1`；`--log` 输出 `tools: … vehicle= engTurns=`、`dice count= total= phase= cur=`、`doll active= x= y=`。
- 验证：`--open-tools --shot build/shot_toolpanel.png`（6 种初始道具图标/数量正确）；`--tools 5 --usetool 5 --drive --sim 40 --log` → `dice count=2 total=6 phase=2`；`--tools 12 --usetool 12 --drive --sim 40 --log` → `dice count=1 total=1`；`--tools 8 --usetool 8 --drive --dice 4 --sim 100` → 消耗 8、走 4 步；`--tools 1 --usetool 1 --follow 1 --sim 60 --log --shot build/shot_doll.png`（`phase=3`、doll active 移动、镜头跟随）；`--tools 1 --usetool 1 --drive --sim 3000` → doll active=0、回合正常继续。截图：`build/shot_toolpanel.png`。

### M0.12 道具商店（完成，规则依据 `docs/rules/05-tools-and-shop.md` §8、`09-ui-layout.md` §7.4）
- `AskKind` 新增 `Shop`；`Game` 新增 `shopOpen/shopPage/shopSetPage/shopCardRows/shopCardId/shopCardSold/shopToolRows/shopToolId/shopToolSold/shopBuyCard/shopBuyTool/shopSellCard/shopSellTool/shopHeldToolId/shopLeave` 与 `m_shopOpen/m_shopPage/m_shopCards/m_shopCardSold/m_shopTools/m_shopToolSold`。
- `resolveShop()`（E=15）：AI 直接返回跳过；人类卡片货架 `N = nextRandom()%10 + 6`，复制 `m_cardPool` 后按余量加权不放回抽取，购买才扣池；道具货架列出供应池非零的 ID 1..8，每种一格，每格限购一次变灰。买卡：点券不足提示“您的點券不夠！”，手牌 15 格满提示“您的卡片欄已滿！”，库存耗尽提示“卡片已經送完了”；买道具：持有 9 个满提示“道具欄已滿！”，先 `receiveTool` 再扣点券；出售手持卡/道具得 `floor(0.9×价格)`，道具 1..8 卖回供应池、9..13 消失。右键松开立即离开，点 EXIT 离开后 `Phase::Settle`；无确认框。
- UI：`Panel#10` 卡片页（base 0）/道具页（base 16）：背景 `@(0,0)`、店主 `base+2` 锚点 `(320,240)`、清单 `base+1 @(5,10)`、持有格 `Panel#11.0/11.1 @(227,293)`（卡名中心 `(272+80c,326+56r)`，道具图标锚点 `(256+80c,326+56r)` + `×N` 右对齐 `(306+80c,316+56r)`）、页签 `base+13/14 @(542,13)`、EXIT `35/36 @(556,246)`、点券框 `37 @(230,246)` 与点券数右对齐 `(310,257)`（20px 白字黑影无逗号）、气泡 `15 @(120,10)` 与消息 20px 黑色多行居中 `(235,119)`（仅在有消息时绘制）。清单：卡名中心 `(95,93+24i)`、价格右对齐 x=199 顶 `85+24i`；道具名中心 `(95,102+48i)`、价格右对齐 x=199 顶 `94+48i`；售出灰 `0xa0a0a0`。悬停：`yesNoHover` 1000+行（卡）/1100+行（道具）/1200+格（持有）/1300（页签）/1301（EXIT），高亮 `fillRectBlend 0x60FFE060`。
- 交互：左键松开按页签→EXIT→持有区（`cell=floor((y-298)/56)*5+floor((x-232)/80)`，卡页 `shopSellCard(cell)`，道具页 `shopHeldToolId(cell)→shopSellTool`）→买卡行 `floor((y-81)/24)`→买道具行 `floor((y-80)/48)` 顺序判定；右键松开立即离开；弹出询问时鼠标瞬移排除 `Shop`。
- 测试参数：`--shop <script>`（配合 `--drive`：`card:row;tool:row;sellcard:slot;selltool:id;page:n;leave`）。验证：`--event 15 --points 500 --sim 30 --shot build/shot_shop.png`（卡片页）；`--event 15 --points 500 --drive --shop "card:0;page:1;tool:0" --sim 100 --log` → p0 points=425 cards=1，机器娃娃 x2；`--event 15 --points 0 --cards 1 --drive --shop "sellcard:0;selltool:1"` → 日志“賣出 均富卡 得 180 點券”“賣出 机器娃娃 得 13點券”、points=193；`--event 15 --points 5 --drive --shop "card:0"` → 日志“您的點券不夠！”。截图：`build/shot_shop.png`、`build/shot_shop2.png`。

### M0.13 地图放置物与目标/状态道具（完成，规则依据 `docs/rules/05-tools-and-shop.md` §3.2–3.4、3.6、3.8–3.12、§4）
- `Game` 新增 `struct MapObject { int type; int node; int dir; int host; int timer; }`、`m_objects`、`m_pickTool`、`m_viewRot/m_viewZoom/m_viewCamX/m_viewCamY` 与 `objects()/pickActive()/pickTool()/cancelPick()/setView()/debugPlaceObject()/objectAtNode()/hasBomb()/removeObjectAt()/handleArrival()/handleDollArrival()/applyMissile()`；`Phase` 新增 `PickTarget`。
- 放置物：2 路障（空道路节点；停下即触发：回供应池、剩余步数清零、消息“撞到路障，停了下来”）；3 地雷（回池、若未停下移动则毁车+住院 3 天）；4 定时炸弹（地面 38 步倒计时，踩到后附身 host 并计时；每走一格 -1，走过他人节点转移给同节点编号最小且无炸弹的存活者；归零爆炸：回池、脚下用地/设施降级、毁车、住院 5 天）；16/17/18 = 对象类型（路障/地雷/炸弹）。机器娃娃经过节点清空地面对象并回池。
- 目标类：7 飞弹（屏幕拾取方块以目标为中心、半边长 100 像素；范围内用地/设施降级、玩家毁车+住院 3 天、对象移除回池）；13 核子飞弹（半边长 220）；9 机器工人（用地无连锁 level<5 +1、连锁 level<1 +1；设施空地 level=1、否则低于类型上限 +1；不收费；消耗后生效）。2/3/4 放置消耗道具不还池；7/9/13 消耗即还池（1..8）。
- UI：`Data#395+type` 精灵（8 方向帧），地面物按 `(dir-rot)&7` 画在节点；附身炸弹按宿主方向偏移表 `kBombOff[8][2]` 画在玩家坐标上（帧 `(sdir+4)&7`），分层 0xD。`--obj <type:node>` 预置对象（逗号分隔多条）；`--pick <instance>` 直接执行目标选择（实例编码：用地 2001..、设施 4001..；对象 `0x8000|((oi+1)<<8)`，解码 `((inst&0x7fff)>>8)-1`；玩家 `0x8000|(1<<k)`）。
- 验证：`--obj 16:31 --drive --sim 100 --log` 撞路障停下；`--tools 2 --usetool 2 --pick 31` 放置并消耗；`--obj 17:31` 踩雷住院 3 天；`--obj 18:31` 附身 `18@31(host0,t38)`；`--drive --auto 1 --sim 20000` 后爆炸住院 5 天；`--obj 16:75 --tools 7 --usetool 7 --pick 33024 --sim 40` 飞弹清空对象；`--tools 9 --usetool 9 --pick 2001` → 台北市 1 等。截图：`build/shot_obj2.png`、`build/shot_objz.png`。
- 传送机 11：`PickTarget` 两阶段（`m_pickStage=0` 选源，`1` 选目的地）；源可为用地/设施/节点/人物/对象（附身对象折算为宿主）；目的地：用地无主且 level==0、设施无主且 level==0、节点为普通道路且无对象无存活玩家；搬迁拷贝主人/等级/连锁/到期日等字段并清空源；人物传送按出口方向最接近旧朝向选择朝向与 lastNode，附身对象跟随；传送自己先存快照、步数清零并立即触发落地结算；选址成功才消耗并回池。`--pick <源> --pick2 <目的地>` 串联两次选择（实例编码同前）。
- 时光机 10：`Snapshot` 保存全部全局状态（玩家/用地/设施/对象/卡片道具池/号码/牌堆与指针/物价/资金/日期/骰子/阶段/rng）；每个人类玩家一槽 `m_snapshots`，在人类 `requestRoll`、`skipAbsentTurn` 与自我传送时 `saveSnapshot()`；无快照提示“沒有可回到的過去”不消耗；使用时 `restoreSnapshot(current)` 后扣除恢复出的该道具并回到 Idle，提示“時光倒流！”。`--snapshot` 为测试参数强制保存快照。
- 验证：`--tools 10 --usetool 10` → “沒有可回到的過去”，道具保留；`--tools 10 --snapshot --usetool 10` → “時光倒流！”，恢复后库存扣掉 10；`--tools 11 --usetool 11 --pick 2001 --pick2 2002` → “傳送機：搬遷地產”；设施 4001→4002 → “傳送機：搬遷設施”；`--pick 32769 --pick2 2` → “傳送機：阿土伯 傳送到目的地”并落地结算。截图：`build/shot_tp1.png`、`build/shot_tm2.png`。

### M0.14 卡片效果补全（完成，规则依据 `docs/rules/04-cards.md` §3）
- 已实现卡片：1 均富（在场玩家现金平均）、2 均贫（目标与自己现金平均，双方私产不取整误差）、3 购地（脚下他人地块/设施按价买下，钱进原主存款）、4 换地（与目标同类地产交换地主）、5 换屋（交换建筑/设施等级类型）、6 转向（目标方向 +4）、7 改建（脚下地产切换连锁/设施改类型）、9 天使、10 恶魔、11 怪兽（同名/单体升降级）、12 拆除（对象回收池；土地/设施降级，连锁拆掉）、13 抢夺（先抢目标卡，无卡抢一件道具，≤8 回池）、14 停留（目标下回合停一次；自己 0x80 语义）、15 冬眠（他人 5 回合）、16 梦游（目标 5 回合只走不结算，坐骑回道具栏）、17 陷害（住院/坐牢 5 天）、22 送神符（移除自身炸弹）、26 查税（目标现金 20% 转给自己）、27 涨价、28 查封（同名地产/单体设施，tmpState 高/低半字节）、29 同盟（双向 ally 7 回合）、30 乌龟（目标移动步数 1，3 回合）。
- 状态与交互：`PlayerState.ally/allyDays`；`Game::pickCard()/cardNeedsTarget/cardTargetList/cardTargetValid/applyCardTarget`；目标选择复用 `Phase::PickTarget`（`m_pickCard` 优先于 `m_pickTool`，右键取消返还卡牌）；`settleLand/settleFacility` 增加梦游不买不建、同盟免租、地主住院/坐牢/消失/冬眠免租、查封免收、涨价×2；`tickTurnCounters` 处理 allyDays；`resolveLanding` 梦游跳过事件；`endTurn` 清 `m_pickCard`。
- 测试钩子：`--stand <node>`（0 号玩家瞬移节点）、`--own-land L:O[:lv]`（可重复）、`--own-fac F:O:lv:T`、`--give-card P:id`、`--give-tool P:id`、`--bomb P`；`--log` 追加 `landstate/facstate/landnodes/facnodes`。
- 验证：`--cards 2 --usecard 2 --pick 32770` → 双方 67500；`--cards 6 --usecard 6 --pick 32770` → 目标 dir+4；`--cards 14 --usecard 14 --pick 32770 --drive --sim 500` → 日志“孙小美 本回合停止行動”；`--cards 30 --usecard 30 --pick 32770 --drive --sim 700` → 孙小美 turtle=2 且只走 1 步；`--cards 27/28 --usecard --pick 2001` → L1.. tmp50/51；`--stand 5 --cards 9/10 --usecard --pick 2001` → 同名土地 1 级/清零；`--own-land 1:2 --own-land 2:1 --stand 39 --cards 4 --usecard 4 --pick 2002` → 地主互换；`--own-land 1:2:2 --own-land 2:1:0 ... --cards 5 --pick 2002` → 等级交换；`--own-land 2:2:2 --stand 39 --cards 12 --pick 2002` → L2 lv1；`--obj 16:40 ... --pick 33024` → 对象移除；`--bomb 0 --cards 22 --usecard 22` → 炸弹移除；`--own-land 1:2 --stand 39 --cards 3 --usecard 3` → “阿土伯 購得 台北市”，p0 cash 57500、p1 deposit 77500；`--give-card 1:5 --cards 13 --pick 32770` → 抢到换屋卡；`--stand 35 --own-fac 3:2:... --cards 9/10/11/28/27` → 设施升降级/查封 0x51/涨价 0x50。
- 未实现：8 拍卖、18 复仇、19 嫁祸、20 免费、21 免罪、23 请神符、24 红卡、25 黑卡（均提示“暂未实现”，需股票/神明/保险/破产等子系统）。

### M0.15 股票市场（完成，规则依据 `docs/rules/03-stocks.md` §1–§9、`09-ui-layout.md` §7.6）
- 数据：每局 12 支股票（`Stock`：name/companyId/suspendDays/forced/floatPool/turnQuota/price/prevClose/volatility/momentum…）；`playerStocks[4][12]`（shares/avgCost）；关联 `Commercial` 的 raw24 估值/raw28 本月盈余/raw2c 累计盈余/raw30 一级剩余；`history[12][144]`、marketIndex、marketClosedDays、monthCount、dayCount。
- 规则：`initStocks(group)` 取 12 支名称、初始价、波动系数与关联企业；回合开始 `updateStockQuotas()` 按总市值给本回合交易量，`aiStockBuy/aiStockSell`（角色现金比例、借款到期、交易日间隔、月度/holding 等条件）；`updateStocksDaily()` 每日更新（marketIndex、个股 momentum/volatility、涨跌停 ±10%、forced 高/低 4 位、停牌 suspendDays、历史序列）；`stockMarketClosed()` = 市场休市天数或星期日（用 1998-01-01 为基准的序列推算）；每月 15 日 `stockDividends()` 按持股比例瓜分企业 raw28（负数可从存款/现金扣至破产），显示“上市公司分紅”表（Panel#76.0）；`resolveCompany()` 企业格一级市场认购（raw30 剩余、每股 = trunc(raw24/10000)，AI 按 30% 现金保留与物价指数计算，人类弹“是否認購股份” YES/NO）；`buyStock/sellStock`（投入存款、先存款后现金、费用、卖出模式 0→奖池 / 1→流通池、跌停/涨停/停牌限制）；`updateCommercialOwner()` 由最大股东决定经营者；`bankrupt()` 卖出股票并回流通池/奖池；`wealth()` 计入持股市值；快照可保存/恢复全部股票状态。
- UI：`--open-stock` 打开；股价表（Panel#75.0：表头“股票名稱/成交價/漲跌/交易量/持有股數/平均成本”，价格按价位 %.2f/%.1f/%.0f，涨红/跌绿/平白，涨停红底白字、跌停绿底黑字，停牌显示“暫停交易”，有总部企业名青色 `0x00F0F0`）；持股表（Panel#75.1：玩家列、经营者蓝底黄字、保留股份、累積盈餘列实际显示 raw28）；公司资讯（Panel#75.2：大号公司名、本月盈余、平均盈余=raw2c/monthCount、经营者、成交价/涨跌/周均价(6 日)/月均价(24 日)/历史高低(144 点)/交易量/涨跌幅、半年走势线、持股饼图）；本日休市黑屏 72px 字；分红表（Panel#76.0，标题/玩家/本月盈餘/合计行）；买进/卖出数量输入框（0-9、Backspace、C、Enter、右键取消；上限 = min(交易量, deposit/price) 或持股）；按钮矩形、选中行白框、Tab 切换页、右键返回/离开、Esc 退出；工具列图标 i=10（x 400..439）打开股市。
- 验证：`--open-stock --shot build/shot_stock0.png`（股价表）、`--open-stock --stock-sel 3 --stock-view 1 --stock-give 0:3:100 --shot build/shot_stock1.png`（持股表 台积电 阿土伯 100）、`--open-stock --stock-sel 0 --stock-view 2 --stock-give 0:0:100 --shot build/shot_stock2.png`（公司资讯 中國信託 经营者 阿土伯、饼图 100%）、`--stock-give 0:1:500 --stock-div --shot build/shot_div.png`（分红表）。`--stock-buy 4:100`/`--stock-sell 4:50:0` 数值验证见 M0.15 前次记录（deposit 90000→82800、hold=50、pool 加 3600）。未测：真实交互中的数量输入弹框与按钮点击流程（逻辑代码已写，无自动化点击）、AI 市场上日常买卖、分红非零场景（raw28 初始为 0，需企业收费/新闻）。

### M0.16 企业停留收费（完成基础版，规则依据 `docs/rules/02` §5）
- 按 02 §5：企业无控制者不收费。控制者本人：类别 4（保险）免费加保 `wheelResult(3)` 天；类别 11 免费加盖暂未实现。他人停留按类别：1 航空 `wheelResult(0)` 天（0 → “不用出國！”，≥1 扣 `price×n×PI` 并 `transitDays += n`）；3 电脑 `price×已过天数`（不乘 PI）；4 保险 `wheelResult(3)` 天（先加保险天数再收费）；5/6 修车/加油 `price×2^(vehicle−1)×骰子点数×PI`（无车为 0）；11 工程建设费 `1000×PI`（简化：不选地）；12 门派 `price×骰子点数×PI`；其余类别 0。费用经 `transfer(current, 100+ci, amount, 0)` 进企业资金：`transfer()` 新增 `to > 100` 分支，`c.raw28 += amount; c.raw2c += amount`（不进控制者口袋）。
- 停留收费后仍走一级市场认股：`raw30 == 0` 提示“認購股份已經賣完，想買請到股市”；AI 按保留 30% 现金计算可买张数，人类 `AskKind::StockSubscribe`。
- 测试钩子：`--company <ci>`（直接触发企业停留）、`--company-set ci:C:cat:fee`（设控制者 0..4、类别、基础费）；`--log` 新增 `commercials:` 行输出 `ctrl/cat/fee/raw24/raw28/raw2c/raw30`。
- 验证：`--company-set 1:2:4:750 --company 1 --log --sim 5 --shot build/shot_company.png` → 日志“保險費 3750 元”，p0 cash 60000→56250，企业 `raw28=raw2c=3750`；加 `--drive --answer y` 后日志“阿土伯 认购台湾人寿1000張”，持股 1000、`raw30 5000→4000`，控制者变为 1。
- 已知简化：类别 11 的控制者免费加盖与停留选地加盖未实现；神明/免费卡/嫁祸卡/同盟分账未接入企业收费；保险理赔仍由个人现金回补；企业收费与认股前的消息框只保留最后一条。

### M0.17 魔法屋（完成，规则依据 `06-events-gods-places.md` §6）
- `resolveEvent(16)` → `resolveMagicHouse(-1,-1)`：随机目标组 `rand()%12` 直到名单非空；组含义 0 资产最多（`wealth`）、1 土地最多（地块+设施块数）、2 有房块数最多、3 现金最多、4 存款最多、5 点券最多、6 步行、7 机车、8 汽车、9 有神（无神明时为 空，重抽）、10 男性、11 女性；0..5 取最大值并列全选，只算存活玩家。
- 魔法选择：人类弹 `AskKind::MagicHouse` 菜单（12 项两列，左键选择，右键不可跳过）；电脑若自己在名单固定选 6（得卡片），否则 `rand()%11` 且 6→7。`chooseMagic(e)` 执行后进入 `Settle`。
- 12 魔法效果（`applyMagic`）：0 变卖所有卡片（15 槽逐张按 `cardPrice` 折点券）；1 连续抽 3 张命运牌；2 立刻坐牢三天（解除与造访者同盟）；3 原地停留一回合 `stopDays=(stopDays+1)&0x7f`；4 存入所有现金；5 空闲且站在地块/设施旁就地加盖（地块连锁 0→1 否则 <5 +1；设施 level0 先定类型（自有 rng%4+1，否则 0）后加层，上限 {1,5,5,1,5}）；6 得一张卡片（`giveRandomCard`）；7 空闲向後轉 `dir+4`；8 变卖所有道具（车辆按车型折回并全额折点券，全部 `tools` 按 `toolPrice` 折点券）；9 空闲就地拆除（地块连锁清空否则 -1 层；设施 -1 层，0 时 type=0）；10 住院检查三天；11 拍卖当格土地（`startAuction(t, ref)` 打开拍卖）。
- 测试钩子：`--debug-magic g:m`（g<0 随机组；m<0 走正常 AI/人类流程；在卡片/道具/股票等参数之后、`setView` 之前执行）、`--magic <e>`（`--drive` 时自动回答魔法菜单）、`--event 16` 等价魔法屋落地。
- 界面：`src/app/main.cpp` 魔法菜单（半透明深色面板、12 项编号列表、悬停高亮 0x60FFE060、鼠标点击；不触发光标回中）。
- 验证：`--event 16 --sim 20 --shot build/shot_magic.png`；`--debug-magic 3:4`（现金最多=钱夫人）→“钱夫人 存入所有現金”，cash 0/deposit 150000；`--cards 4 --debug-magic 0:0` →“阿土伯 變賣所有卡片 得點券 25”；`--tools 5 --debug-magic 2:8` →“阿土伯 變賣所有道具 得點券 235”；`--debug-magic 3:7` →钱夫人 dir 0→4；`--debug-magic 3:2` → 钱夫人 prison=3；`--debug-magic 3:10` → hosp=3；`--debug-magic 4:1` → 连续 3 条命运日志；`--debug-magic 4:6` →“阿土伯 得到陷害卡！”，cards+1。
- `--stand 39 --own-land 1:1:1 --debug-magic 5:5` →“阿土伯 就地加蓋房屋”，lands `1:o1:l2`；`--own-land 1:1:2 --debug-magic 5:9` →“阿土伯 就地拆除房屋”，lands `1:o1:l1`（节点 39 = 地块 1，节点 40.. = 地块 2..）。`--log` 玩家行新增 `ref`（节点 typeAndIdx），并新增 `lands:` / `facs:` 拥有的地块/设施摘要。
- 说明：组 9（神明）暂无对象，抽到会重抽；魔法 11 拍卖未实现；`applyMagic` 在 `Settle` 阶段被调用时不会改变 phase。

### M0.18 被动卡（复仇/嫁祸/免费/免罪）与费用链（完成，规则依据 `04-cards.md` §2.6、§3.18–3.21）
- `src/game/board.h` 新增声明、`src/game/board.cpp` 在 `hasCard` 之后实现：
  - `bool tryUseMianZui(int pi)`（免罪 21：持有即消耗并提示“使用了免罪卡”，取消本次处罚）；
  - `bool tryMianFei(int pi, int payee, int fee)`（免费 20：`fee > 现金` 或 `(rand%3000+3000)×PI < fee` 时消耗并免付）；
  - `int tryJiaHuo(int pi, int mode, int amount)`（嫁祸 19：mode0 惩罚类必用；mode1 过路费/设施费 `fee > 现金` 或 `(rand%4000+4000)×PI < fee`；mode2 查税 `现金×0.2 > 4000×PI`；成功时随机选一名其他存活玩家作为新承受者，返回其索引，否则 -1）；
  - `int penaltyBearer(int target, int mode)`（免罪→-1；嫁祸→新承受者；否则原目标）。
- 接线：魔法屋魔法 2（坐牢三天）与 10（住院检查三天）改走 `penaltyBearer`；卡片 16 梦游卡 / 17 陷害卡：先免罪，再嫁祸换目标；原目标未被嫁祸且持复仇卡 18 时自动反击（对使用者施加同一惩罚，不连锁）；卡片 26 查税卡：先免费卡，`tax > 2000`（绝对值）时 mode2 嫁祸，若最终付款人不是使用者则按付款人现金重算 20% 转给使用者进存款；小地块过路费与大型设施费用在 `transfer` 前按“免费卡（设施类型 1 旅馆跳过）→ 嫁祸卡”改写付款人，触发门槛 `fee >= 2000×PI || fee > 现金+存款`。
- 测试钩子：`--settle-land <L>` / `--settle-fac <F>` 直接对玩家 0 结算地块/设施（在卡片/道具/股票等调试参数之后、`setView` 之前执行）。
- 验证：
  - `--cards 17 --give-card 1:21 --usecard 17 --pick 32770 --log` →“孙小美 使用了免罪卡 / 孙小美 的免罪卡擋下了陷害卡”，p1 prison=0、cards=0。
  - `--cards 26 --give-card 1:19 --usecard 26 --pick 32770 --seed 3` →“孙小美 對约翰乔使用了嫁禍卡 / 阿土伯 抽取约翰乔稅金 15000元”，p3 cash 60000、p0 deposit 105000、p1 cash 不变。
  - `--cards 26 --give-card 1:20 --usecard 26 --pick 32770` →“孙小美 使用了免費卡，免繳稅金”，p1 cash 不变。
  - `--cards 17 --give-card 1:18 --usecard 17 --pick 32770` →“孙小美 使用復仇卡反擊”，p1 与 p0 均 prison=5。
  - `--give-card 0:20 --own-land 1:2:5 --settle-land 1` →“阿土伯 使用了免費卡”，p0 cash 60000 不变、cards=0。
  - `--give-card 0:20 --own-fac 1:2:1:1 --settle-fac 1` → 旅馆跳过免费卡，p0 cash 59600、cards=1。
  - `--give-card 0:19 --own-land 1:2:5 --settle-land 1 --seed 1` →“阿土伯 對约翰乔使用了嫁禍卡”，p3 cash 45000、p1 deposit 105000、p0 cash 60000。
- 已知简化：人类免费卡/嫁祸卡不弹选择框，按与电脑相同的阈值自动判定；嫁祸目标随机（无敌意表）；命运/新闻的坐牢/住院暂不接被动卡。

### M0.19 红卡/黑卡（完成，规则依据 `04-cards.md` §3.24–3.25）
- `Game::useCardSlot`：卡片 24/25 不走地图目标流程，改调用 `openStockForCard(id)` 打开股市选股界面（`m_stockCard` 记录 24/25；本日休市时提示并拒绝使用、不消耗卡）；右键/取消调用 `stockCardCancel()` 不消耗。
- `Game::stockCardPick(slot)`：红卡 24 → `forced = (forced & 0x0F) | 0x20`、`momentum = +10`、`price = stockAdjustPrice(prevClose, +10)`；黑卡 25 → 记录旧价、`forced = (forced & 0xF0) | 0x02`、`momentum = -10`、`price = stockAdjustPrice(prevClose, -10)`；确认后 `consumeCard(m_current, id)` 并 `closeStockMarket()`。
- 简化：黑卡对持股对手的敌意 `shares×drop/200` 未实现（本作无敌意表）；红/黑卡人类选股复用 `Panel#75` 股价表界面（行点击即确认），AI 不会主动使用卡片。
- `main.cpp`：股市界面左键点击在 `stockCardMode()` 下只处理行选择（`stockCardPick(row)`），右键优先 `stockCardCancel()`；测试参数 `--stock-pick <slot>`（在 `--usecard` 之后执行）。
- 验证：`--cards 24 --usecard 24 --stock-pick 0 --log` → stock0 price 110.00/prev 100.00/forced 32；`--cards 25 --usecard 25 --stock-pick 0 --log` → price 90.00/forced 2；`--cards 24 --usecard 24 --sim 10 --shot build/shot_redcard.png` 显示股价表选股界面。

### M0.20 新闻×股市/企业联动（完成，规则依据 `06-events-gods-places.md` §4.3）
- `src/game/board.cpp` `applyNews` 补齐缺失的 10/13/24..35：
  - 10 表揚股市大戶：持股数最多的存活玩家得 10000×物价指数；
  - 13 證交稅：每名存活玩家 `trunc(持股市值×5%)×物价指数` 付给系统（进奖池）；
  - 24 股市崩盤：12 支 forced=1 并立即 −10%（改写当日历史）；25 股市全面上漲：12 支 forced=0x10 并立即 +10%；
  - 26 股市暫停交易：`m_marketClosedDays=10`；27 个股停牌：随机一支 `suspendDays=15`、现价重置为昨收并改写当日历史；
  - 28 个股恢復上市：随机一支停牌股 `suspendDays=0`；
  - 29 企業違法超貸：随机有经营者的企业，经 `penaltyBearer(op,0)`（免罪/嫁祸）后坐牢 5 天；
  - 30/33 排污/違規開發：随机企业 raw28、raw2c 各 −10000，对应股票 forced=3；
  - 31 海外投资获利：各 +20000，forced=0x30；32 亏损：各 −20000，forced=4；34 噪音：各 −5000，forced=3；
  - 35 企業獲利倍增：从 raw28>10000 的企业中随机选，raw28 翻倍、raw2c 加 2p，forced=(p/10000)<<4 & 0xFF。
- 新增私有辅助 `stockSlotOfCompany(int ci)`、`applyNewsForced(int slot, int forced)`（设 forced 后按昨收 ±10% 立即重算并改写当日历史）；`newsPrecondition` 补齐 10/13（有在局玩家持股）、28（有停牌股）、29（有在局经营者且 stop/transit/prison/hospital 均为 0）、35（有企业 raw28>10000）；24-27、30-34 恢复为无条件可抽。
- 测试钩子：`Game::debugNews(t)`、`main.cpp --news <n>`（直接执行一条新闻）。
- 验证：`--news 24` → 12 支 price=prev×0.9 forced=1（stock0 90.00/prev 100.00、stock2 22.60/25.00、stock11 252.00/280.00）；`--news 25` → price=prev×1.1 forced=16；`--news 27` → stock8 统一超商 price=prev=310.00 susp=15；`--news 30` → stock0 price=90.00/prev=100.00 forced=3；`--stock-give 0:3:100 --news 13` 正常执行（税额由持股市值 18000 计 900 进奖池）；`--news 26 --open-stock --shot build/shot_closed.png` 打开休市界面。
- 说明：`--news 35` 因无 raw28>10000 的企业测试参数（`--company-set` 只设 controller/cat/fee）未验证翻转；`--company-set ci:C:cat:fee` 不变。

### M0.21 神明系统（完成，规则依据 `06-events-gods-places.md` §5、§2–§3）
- `PlayerState::godId/godDays` 接入；`attachGod(pi, id)`（先送旧神；1/2 财神拉霸向每家收钱、3/4 福神给 1/2 张卡、5/6 穷神拉霸付每家钱、7/8 衰神丢 1 张/一半卡、15 死神没收所有卡片道具、9/10/12 无瞬间效果；时效 7 天，死神 13 天），`detachGod(pi, quiet)`（移除附身对象，1↔2 / 3↔4 / 5↔6 / 7↔8 / 9↔10 / 11↔12 在远处 300px 外放出配对神，死神不轮换）。
- `spawnInitialObjects()` 开局放置 1/3/5/7/9/11/13/14 各一个；`resetMonthlyObjects()` 每月 1 日移除地图上的未附身神明并重新放置；`tickGods()` 每日递减 `godDays`，归零送走；`handleGodArrival()` 每格触发：附身型直接附身，11 恶犬（步行者毁车+住院 3 天）轮换为 12 土地公，13 礼物给随机道具，14 宝箱 +500 点券；`applyLandingGod()` 在土地/设施结算后：9 天使免费加盖一层、10 恶魔拆一层、12 土地公强占土地/设施（保留建筑）；人类确认购买/升级的路径在 `answer()`/`chooseFacility()` 结算后再触发。
- 幸运：`luckRoll(kind)` 用 `kGodLuckMoney/kGodLuckFate`（>100 必定有利；>50 掷硬币；0..50 无修正；<0 必定不利）；过路费按附身神修正：1 小财神半价、2 大财神免收、5 小穷神 ×1.5、6 大穷神 ×2、7/8/15 免收；投资失败（7/8/15 停在无主/自有土地设施不买不盖）。
- 卡片联动：22 送神符先移除身上定时炸弹（回 4 号道具池），否则送走坏神（5/6/7/8/10/15），都没有返回 false 不消耗；23 请神符自动取画面内（440×440、使用者为画面中心）最近的可附身对象（1..10、12、15，不含 11 恶犬/13 礼物/14 宝箱），找不到返回 false 不消耗；魔法 11 拍卖土地已可用。
- 渲染与测试：`main.cpp` 把类型 1..18 的放置物都按 `Data#395+type`、`(dir-rot)&7` 渲染；附身神明画在宿主旁边（层 0xB、偏移 +14/-12）；`--give-god <1..15>` 测试参数；`--obj` 接受 1..18；日志新增 `god=N godDays=M`。
- 验证：`--give-god 2 --sim 30 --log` → 大财神拉霸 2881、每家付 2881、HUD 资产变化；`--give-god 6 --own-land 4:2:1 --settle-land 4` → 过路费 1200→2400（×2）；`--give-god 1 --settle-land 4` → 600（半价）；`--give-god 5` → 1800（×1.5）；`--give-god 2` → 0；`--cards 22 --give-god 5 --usecard 22` → 小穷神被送走并在远处生成大穷神（objects 出现 6@98）；`--cards 23 --stand 1 --obj 1:1 --usecard 23` → god=1 godDays=7；`--auto 1 --sim 30000 --seed 7 --log` 出现“小福神 離開了 孙小美”“天使 附身 钱夫人”；构建通过。
- 已知简化：不产生/记录“仇恨”值；恶犬仅咬步行者（车辆直接安全）；礼物只从 1..8 道具池中随机；被动卡（免罪/嫁祸）暂不介入神明/新闻的坐牢住院。

### M0.22 存档 / 读档（完成）
- 采用自定义二进制格式 `R4SV0001`（不兼容原版 `SAVE*.DAT`，因为原版是 Delphi 32 位结构且差异大）：`Game::serializeState/deserializeState` 写入日期/物价/rng/奖池/命运与新闻牌堆与指针/卡片与道具池与历史/快照/全部玩家字段/地块、设施、企业 POD/地图放置物/股票与持股；反序列化校验魔数、计数与大小，并重置瞬态界面状态（面板、提问、拾取、拍卖等）。
- 存档路径：交互模式运行目录下 `rich4_saves\`，手动槽位 `SAVE1.DAT..SAVE5.DAT`；每日切换（`updateDay` 末尾置自动存档标志）自动写 `SAVE0.DAT`（`--shot`/自动演示模式不触发）。
- 存读档面板（原版资源 `Data#520`）：LOAD：`Data#520.0 @(40,15)`，行 y=24+72s（s=0..5），日期栏 `Data#520.10 @(129,y)`、年 y+36、月/日 y+57、AUTO 标签（行 0）、缩略图 `Data#520.(2+组*4+stage) @(209,y+36)`、4 个头像 `Map#(27+角色).0 @(300+72i,y+36)`；SAVE：`Data#520.1 @(40,48)`，行 y=57+72(n-1)（n=1..5）；悬停黄色边框；点击行读档/存档，右键或 Esc 关闭；面板打开时暂停游戏推进。工具栏图标 3（x120..160）打开读档、图标 4（x160..200）打开存档（仅人类回合 Idle）。
- 测试参数：`--save-test <file>`、`--load-test <file>`、`--save-ui <1|2>`、`--save-ui-slot <n>`。
- 验证：`--sim 2500 --auto --seed 12345 --save-test` 后新进程 `--load-test --log` 全部状态行一致；`--sim 3500 --save-test` 与（读 2500 存档 + 再 sim 1000）逐行一致，证明 rng 与全部规则状态完整恢复；`--save-ui` 截图 LOAD/SAVE 面板正常。
- 说明：存档仅含规则状态，不含镜头位置/缩放/旋转与窗口状态；原版存档无逐字段兼容计划。

### M0.23 新游戏规则参数与胜负判定（完成，规则依据 `docs/rules/01` §2、§8）
- `src/game/board.h`：新增 `GameSettings { numPlayers, characters[4], isAi[4], fundIndex, traffic, landDeadline, timeIndex, winIndex, stockGroup, seed }` 与 `Game::init(const MapData*, const GameSettings&)`；表 `kFundTable[6]={300000,200000,100000,50000,30000,10000}`、`kTimeLimitTable[6]={0,730,365,182,91,30}`、`kWinMultiplierTable[6]={0,100,50,10,5,3}`；访问器 `maxDays()/targetAsset()/landDeadlineIndex()/trafficMode()/winner()/daysElapsed()`。
- 资金：人类现金=存款=总资金/2；电脑现金=trunc(比例×总资金/100)、存款=其余（`kCashPercent[12]`）；起始载具按交通选项 0 步行/1 机车/2 汽车/3 工程车，自动设 `vehicle/origVehicle/origDice/spriteSlot` 并从工具供应池扣 1。
- 日期/胜利：开局日期沿用系统日（`--newgame` 不影响默认 `--sim` 测试的资金默认值 150000）；`--win` 显示胜利倍数档；每日 `updateDay()` 末尾 `checkVictory()`：天数达到 `maxDays` 或最高资产达到 `targetAsset = 倍数 × 总资金` 时 `winner` 为最富者、其余玩家出局并 `gameOver()`。
- 土地/设施期限：选项 1/2/3/6/12 个月对应打包日期增量 `{0x100,0x300,0x600,0x10000,0x20000}`（不修正日，按原版行为）；`answer()` 购买、AI 结算购买、土地公强占、拍卖无主成交时写入 `expire`（**注意保留完整 32 位年份，曾误 `& 0x00FFFFFF` 已修**）；`updateDay()` 在 `expire == packDate()` 时释放该块（清零 owner/level/建筑）。
- `src/app/main.cpp`：新增参数 `--newgame/--players <2..4>/--fund/--traffic/--land-deadline/--time-limit/--win`；`--log` 新增 `settings maxDays=.. target=.. landDeadline=.. traffic=.. winner=.. dayCount=.. gameOver=..`，地块摘要 `:e<expire>`；`gameOver()` 时绘制“遊戲結束”面板并列出最富者与 4 名玩家总资产排名。
- 存档兼容：`serializeState()` 末尾追加 `"SET1"` 设置块（`m_maxDays int32 / m_targetAsset int64 / m_landDeadline / m_traffic / m_winner`），旧存档无该块时回落默认值。
- 验证：`--newgame --players 2 --chars 4,11 --fund 3 --traffic 2` → fund 50000，p0 25000/25000，p1(金贝贝 80%) 40000/10000，vehicle=2；`--newgame --land-deadline 2 --auto 1 --settle-land 1` → `1:o1:l0:e132844562`（2027-12-18）；`--newgame --time-limit 5 --auto 1 --sim 60000 --seed 7` → `winner=3 dayCount=30 gameOver=1`，其他玩家 active=0；新设置存读档（`rich4_saves\ngtest.dat`）输出 0 diff；旧档 `rich4_saves\SAVE1.DAT` 仍可读；默认 `--sim 2500 --auto 1 --seed 12345` 回归正常。
- 说明：新游戏设置尚无图形界面，仅命令行参数；`--newgame` 时 `--auto 1` 将所有玩家设为 AI，否则仅 p0 人类；期限按原版打包日期直接相加、不修正月溢出（12 月加 1 个月得月份 13，不会触发到期）。

### M0.24 新游戏设置图形界面（完成，规则依据 `docs/rules/01` §2）
- `src/app/main.cpp` 新增 `NewGameUIState`（人数 2/3/4 默认 4、总资金默认 200000、行进方式 步行/机车/汽车、土地权限 無限期/二年/一年/六個月/三個月/一個月、游戏时间 無限/730/365/182/91/30 天、胜利条件 無限/×100/×50/×10/×5/×3、地图 0..3、`chosen[4]`/`numChosen`、悬停字段）、`renderSetupScreen()` 与 `buildSettingsFromUI()`。
- 界面：底图 `Panel#25.0`（原版 640x480 标题花纹）；标题“新遊戲”；左侧 6 行选项以 `< 值 >` 循环切换（点击左半/右半箭头区域反向/正向，点击值区正向）；右上 2×2 地图按钮（缩略图 `Data#520.(2+mapIdx)` + “地圖 N”，黄色高亮选中）；下方 12 角色头像网格（`Map#(27+char).0`，按原版编号 0=約翰喬 … 4=阿土伯 … 9=孫小美 … 11=金貝貝，显示简体名，选中按选择顺序标 1..N，再点取消；超过人数上限不再接受）；右下“開始遊戲”按钮（至少选 1 名人类才可点）。确认：`buildSettingsFromUI()` 将已选角色放入前部人类槽，其余槽用 LCG 从未选角色中随机补满为 AI（可复现，`gs.seed` 输出用到的状态）；`gs.stockGroup = mapIdx`（股市组 = 地图组）。选择地图后重新读取 GND/MapData 并重设 21 张角色行走帧数、镜头定位到玩家 0。
- 交互：无参数启动默认进入设置界面；`F2` 随时重开设置界面（停表 `game.update` 暂停）；设置界面 `Esc`：启动时直接退出、游戏中打开时返回；右键 = 取消最后一个已选角色；设置下方提示。工具栏/暂停全屏面板的绘制与输入互斥（设置界面优先），显示设置时不更新游戏逻辑。
- 参数：`--setup-ui <1|2>`（截图：1 默认状态，2 演示状态：3 人/10 万/汽车/一年/730 天/×10/地图 2/已选阿土伯与孙小美/悬停行+悬停角色）、`--skip-setup`（交互模式跳过设置直接开始）、`--setup-test <spec>`（无资源校验确认逻辑：`players=3;chars=4,9;fund=2;traffic=1;land=2;time=1;win=3;map=1;seed=777`）。注意：命令行 `--setup-test` 实际使用 `seed=777` 时 `gs.seed` 为 LCG 末态。
- 验证：`--setup-test "players=3;chars=4,9;fund=2;traffic=1;land=2;time=1;win=3;map=1;seed=777"` → `setup ok players=3 chars=4,9,6,0 ai=0,0,1,1 fund=2 traffic=1 land=2 time=1 win=3 group=1`；`players=4;chars=4,9,3,0;seed=1` → `ai=0,0,0,0`；`players=3;chars=4,4` 与 `players=2;chars=4,9,3` 与空选择 → `setup invalid`；同 seed 结果可复现（`chars=4` seed=12345 → `4,7,5,1`，两次一致）；`--shot --setup-ui 1/2` 截图 `build/shot_setup0.png`/`shot_setup1.png` 布局正确；`--shot --sim 600 --auto 1 --seed 12345` 回归正常（截图不出现设置界面）。
- 说明：当前选择角色未显示角色名称文字以外的属性，也无人物图鉴；设置界面不持久化（每次启动默认）；`--newgame` 命令行路径保持不变用于回归测试。未做原版 Setup 大图（`Data#523..601` 等为未知原始格式，已放弃直接解码）。

### M0.25 AI 行为：敌意、性格档、主动用卡/道具、AI 购物（完成，规则依据 `07` 行为表、`04` §5、`05` §10）
- `PlayerState` 新增 `int aiTemper`（0/1/2，按角色 `kCharTemper[12]={2,1,2,2,1,1,1,0,0,0,1,2}`）、`bool aiUseCard/aiUseTool`（默认 true）、`int hostility[4]`；`Game` 新增 `hostility(victim,actor)`、`mostHostile()`、`updateHostility()`、`ai*` 私有方法与 `debugSetPointsTo/debugAiShop` 测试钩子。
- 敌意：缴纳土地过路费 `toll/100`、旅馆住宿 `20×天数×PI`、黑卡打压 `shares×drop/200`、均富/均贫/冬眠/梦游/陷害/恶魔/怪兽/拆除/查税的对手记账；下限 0，正敌意遇同盟立即解除双方同盟；AI 每日回合开始对同盟对象 -20×PI；`--log` 输出 `temper=/cb=/ct=/host=a,b,c,d`。
- 主动用卡/道具：AI 回合 Idle 掷骰前执行一次 `aiPreRoll()`（`rand()&1` 奇用卡偶用道具，受 aiUseCard/aiUseTool 开关）；`aiCardGate`/`aiToolGate` 按 `f7(卡/道具)-aiTemper`：≥2 禁用、=1 有 1/3 概率、≤0 必用；手牌 ≤8 从槽 0 起；>8 随机起点最多判定 8 张（道具 >4 张随机起点、最多 4 个、跳过 10 时光机）；卡目标与道具目标按 `04 §5`/`05 §10.1` 表实现（含红卡/黑卡走 `openStockForCard+stockCardPick`、飞弹/核弹/机器工人/传送机/遥控骰子等）；使用后由原 Phase::PickTarget 的 AI 自动选候选或显式 `pickAt`。
- AI 商店（`resolveShop()` 对 AI 调 `aiShop()`，不生成货架不用随机数）：A=0 卖光手牌（原版槽位下标 bug）与 f7=2 道具；P<100 卖最便宜卡、每种道具留 1、骑机车卖 5/开汽车卖 6；预算 Bc=P/2、Bt=P-Bc；买卡按价降序、每种最多一张、手牌≤15；机车 `Bt>80`、汽车 `Bt>150`；其余道具固定顺序 `8,2,7,1,4,3` 每种最多 1 个。
- 存档：`serializeState()` 在 `SET1` 后追加 `AI01` 块（4×aiTemper、4×开关位、4×4 hostility），旧档缺失回落默认（`kCharTemper[character]`、true）；实测 `--save-test`/`--load-test` 输出 0 diff（含敌意）。
- 测试：新增参数 `--give-card P:ID`、`--give-tool P:ID`、`--give-points P:N`、`--ai-shop P`；`--give-card 1:11/17/...`+`--sim 12000 --auto 1` 后 p1 手牌用尽、`host=` 出现非零；`--give-points 1:500 --ai-shop 1`（性格 0）卖牌后购物、`--give-points 2:500 --ai-shop 2`（性格 2）买机车/汽车/飞弹并剩 5 点券；默认 `--sim 2500 --auto 1 --seed 12345` 回归正常；全卡 1..30 给 AI 模拟 15000 步无卡死。

### M0.26 音频：音效/语音 WAV 与 MIDI 背景音乐（完成，规则依据 `12-audio.md`）
- 新增 `src/core/audio.h`、`src/core/audio.cpp`（`class Audio`）：从 `Effect.mkf`（音效）与 `Speaking.mkf`（语音）解码 WAV 进内存（PCM 8/16 位、单/双声道，统一混音到设备格式），用 SDL2 音频队列实现软件混音：`playSfx(id)`、`setLoopSfx(id,on)`（行走/机器娃娃循环音）、`stopAllSfx()`、`playVoice(id)`/`stopVoice()`、`probeEffect(id)`/`probeVoice(id)`。MCI（`mciSendStringW`，别名 `r4music`）播放原版 MIDI：8 首背景曲目 `Rich08.mid`、`Rich16..22.mid`（`playBackground(0)` 保持/启动，曲终自动切下一首），16 首主题曲 `midi01..13.mid`、`midi14-1.mid`、`midi15.mid`、`midi16.mid`（`setTheme(id)` 循环，换主题后恢复背景；MIDI 打开失败会短时跳过避免每帧重试）。
- 事件埋点（`board.h` 新增 `pushSfx(id)` / `takeSfxEvents()`）：掷骰 10；买地 49、盖房/升级 50、过路费/设施费 55；事件格 `resolveLanding`（9..13 为 48，其余 43）；用卡 62；认股 40。
- 交互模式（`main.cpp`）：渲染器创建后初始化音频（`--mute` 关闭）；每帧在 `game.update` 后播放队列音效、按阶段切换循环音（步行 44/机车 45/汽车 46/工程车 53、机器娃娃 38）、按界面切换主题（设置界面 2、商店 7、魔法屋 8、乐透 9、银行 5、探监/探病 15/16、拍卖 6、结束 7，否则恢复背景曲目）；左键按下播 UI 点击音 1；退出时释放。
- 参数：`--audio-test`（解码全部 WAV 并试播音效/语音/MIDI 后退出）、`--mute`。
- 验证：`--audio-test` → `audio: device=1 effect=99/115 voice=1374/1374`，`music: bg=1 theme=2`，主题关闭后 `bg=1 theme=0`；`--sim 2500 --auto 1 --seed 12345 --shot` 回归正常；交互冒烟（`--setup-ui 1` 与 `--skip-setup`）各存活 4 秒无崩溃。
- 说明：语音仅在 `--audio-test` 验证可解码，文本前缀 `#NNNN` 的自动语音播放尚未接入；悬停/NO/错误等部分音效未 hook；Effect 中 16 个非 WAV/空资源被跳过。

### M0.27 小游戏：企鹅挖宝 / 射气球 / 喜从天降（完成，规则依据 `13-mini-games.md`）
- 新增 `src/game/minigame.h`、`src/game/minigame.cpp`（`class MiniGame`）：`start(kind,character,seed,mouseX)`、`stop()`、`update(dt)`、`onClick(x,y)`、`render(fb,assets,mouseX,mouseY)`、`takeSfx()`、`theme()`、`loopSfx()`、`finished()`，阶段 `StIntro/StReady/StPlay/StEndAnim/StResult/StDone`；READY GO 播 Panel#78 FLC（20 帧 114ms，时钟 100ms），主题 MIDI13/12/11，槽音效 11..18 / 19..21 / 22..24+15；无退出键；最终大分数 2 秒（企鹅可点击跳过），`finished()` 后由 `Game::finishMiniGame(score)` 把分数加到点券（16 位回绕）。
- 企鹅挖宝（E=6）：9×9 场地，格心 `x=48(col+row)−64, y=24(row−col)+225`，冰屋 (4,4) 不可走，隐藏格 (3,3)(3,4)(3,5)(4,5)(5,5)；埋宝 28 个（炸弹/金币/红宝石/蓝宝石/钻石），点击 Panel#81（像素=行×9+列）相邻格挖掘，炸弹 15 tick 失败结束，走路/挖掘各 4 tick，最高理论 188 + 大分数贴图；M0.55 起走路改为原版固定点 aim/step 寻路与原始行走帧序列。
- 射气球（E=7）：8 列 x=40+80n、16 槽，按原版概率表生成（普通气球速度 15/18/24 与特殊 9/10/11 帧），命中框按种类区分 ±18/±22，得分 kind+1 上限 999，×2 无上限；`?` 气球六种随机效果（时间、冻结 20 tick、×2、÷2、清零、×2）；时间到后仍可射；背景 Panel#91.0、气球帧与 HUD `Panel#79` 数字。
- 喜从天降（E=8）：背景 Panel#92 RAW16 640×480 缓存 → RGB；财神状态帧表、每 6 tick 随机丢宝（宝箱/钱袋/元宝/铜钱/炸弹），透视缩放、漂移、8 帧环；小鬼 12 帧在另半场掉落；玩家角色 Panel#(100+char) 跟鼠标（死区 8，10px/tick），接物框=当前帧矩形且方向≠0 才接（动过后站着可接）；炸弹 Data#526 FLC 爆炸 8 帧每 tick 一帧 → 结果；结束姿势按分数 <40→1、<50→2、<60→0、否则 3；三款结束 `Debug log`：`minigame: kind= stage= score= ticks= remaining= items= pstate= col= row=`。
- 接入：`GameSettings.animation=true`，`Game::update()` 在小游戏挂起时直接返回；`resolveEvent` E=6/7/8 人类且 `m_animation` 为真时设 `m_miniPending/m_miniRequest`，由 `main.cpp` 接管启动 `MiniGame`（`--anim 0` 或 `--setup-ui` 无交互默认关闭动画；`--shot` 模式默认关闭，独立 `--minigame` 测试除外）；小游戏进行中屏蔽棋盘输入与键盘平移（原版无退出键），并在 `renderFrame` 后整屏覆盖渲染；`main.cpp` 管理触发、每帧 `update(1/60)`、`setMouseX`、音频主题/槽音效/循环音与结束后 `finishMiniGame`；存档反序列化重置挂起字段。`scripts/build.sh` 加入 `src/game/minigame.cpp`。
- 参数：`--minigame 6|7|8`（无头直接进入并截图，`minigame:` 输出状态）、`--minigame-skip`（跳过 READY 直接游玩）、`--minigame-ticks N`、`--mouse-x N`、`--anim 0|1`。
- 验证：`--minigame 6/7/8 --minigame-skip --minigame-ticks 60 --shot build/mg_shotN.png` 三图正常；`--minigame 8 --minigame-skip --minigame-ticks 150 --mouse-x 200` → `kind=8 stage=5 score=3 ticks=103`（接物得分并因炸弹爆炸进入结果）；`--minigame 8 --mouse-x 320` 站位不动不接物；构建通过；`--sim 2500 --auto 1 --seed 12345` 回归正常。
- 已知简化：M0.55 已补完企鹅走路与礼物接物框；M0.56 礼物财神/小鬼/掉落/爆炸已改为原版状态机；原始 TS 参考中的多人联机/捣乱通信与本作无关；待后续验证交互模式下完整真小游戏事件触发（E=6/7/8 人类落点）。

### M0.28 财神/穷神拉霸（完成，规则依据 `06-events-gods-places.md` §5.7）
- 新增 `src/game/slotmachine.h`、`src/game/slotmachine.cpp`：`SlotRun runSlotMachine(rand, big, pull)` 逐帧重放原版拉霸（状态 1 每 10 帧对 4 个转轮重新取随机数 `(rand()%10)*2+1`、每帧 +1 模 20；拉杆帧与 +4 帧弹回；停止阶段从右到左逐轮每帧 −7 停在偶数位置；金额 `(pos[2]/2)*10+(pos[3]/2)+(pos[1]/2)*100+(big?pos[0]/2*1000:0)`；结果帧后停 40 帧结束；随机调用次数与 `pull` 相关：4×(⌊pull/10⌋+1)）。
- `board.h/.cpp`：`attachGod` 对 1/2/5/6 号神明改为挂起拉霸（`m_slotPending/m_slotGod/m_slotPlayer/m_slotHuman`），`Game::update` 挂起时直接返回；无动画（headless）按拉杆帧 39 立即重放并结算；`applySlotResult`：小/大财神由所有对手付给附身者现金（flags 1），小穷神由附身者付给各对手存款（flags 0），大穷神进乐透奖池；金额不再乘物价指数。`finishSlotMachine(amount)` 结算并清挂起与消息；`init`/`deserializeState` 重置挂起字段。新增公开 `slotPending/slotGod/slotPlayer/slotHuman/finishSlotMachine/gameRandom`。
- `main.cpp`：`SlotUiState` + `renderSlotUi()` 绘制 `Data#517.5` 讯息框（附身提示/结果“N元”）、`Panel#67` 机身（大财神/大穷神四轮 `#67.0`，小财神/小穷神三轮 `#67.1`）、转轮条 `#67.4..23` 与拉杆 `#67.2/#67.3`；交互循环在 `game.update` 之外驱动（30ms/帧），人类点击拉杆（pull=max(1,显示帧)）、电脑 39 帧后自动拉杆；拉霸期间拦截所有输入、暂停棋盘平移与更新，音频循环 Effect#51、拉杆播 UI[1]。旧式 `init` 路径也应用 `--anim`/无头默认关闭动画。
- 参数：`--slot-test <1..6>`（无头生成拉霸截图 `--shot`）、`--slot-frame <n>`（显示帧，默认 10）。
- 验证：`--slot-test 1/2/5/6 --shot` 四图正常（小财神三轮 375、大财神四轮 6375、小穷神 375、大穷神 6375，`--slot-frame 173` 显示“375元”且拉杆弹起）；`--give-god 1/2/5/6 --log --shot` 下 headless 立即结算：1：p0 +3×375、对手各 −375；2：p0 +3×6375；5：p0 −3×375、对手存款各 +375；6：p0 −6375；`--sim 2500 --auto 1 --seed 12345` 回归正常；交互冒烟（`--skip-setup --anim 1 --give-god 1`）存活 4 秒无崩溃。
- 已知简化：人类可用任意键松开/点击触发拉杆（原版任意键）；拉杆帧未加随机提前量；附身提示文案为自撰文本；拉霸播放中若挂起状态遇到存档/读档不会保存该瞬态。

### M0.29 企业类别 11「建設」选地加盖（完成，规则依据 `02-events-tiles.md` §5 类别 11）
- `board.h/.cpp`：新增私有 `companySubscribe(ci, slot)`（从 `resolveCompany` 抽取股票认购段）、`aiBestBuildPlot()`、`freeBuildAt(instance, capped)` 与 `m_pickCompany`。
- 控制者本人（`cat == 11` 且 `controller == m_current+1`）：人类进入 `Phase::PickTarget` 提示“請選擇要免費加蓋的地產（右鍵取消）”，选中任意土地/设施后免费加盖（若未封顶再免费加盖第二次）；电脑选 `aiBestBuildPlot()` 价值最高的自有土地（非连锁、等级<5，按当前等级过路费）或自有设施（等级<上限含空地，空地按 `landPrice`），免费加盖一次、未封顶再盖一次；不会产生工程费。
- 非控制者：人类同样选地（任意住宅用地/商业设施），免费加盖一次，并按所选土地 `price×PI` 或设施 `landPrice×PI` 向企业支付工程费（`transfer(..., 100+ci, fee, 0)`）；电脑自动选地并付费；无可选/取消时按 `1000×PI` 收工程费。完成后都会继续 `companySubscribe()` 询问认股（人类进入 `AskKind::StockSubscribe`）。
- 细节：土地 `level<5` 升级、`capped=已达5`；设施 `level==0` 建 level1（类型随机 `nextRandom()%4+1`），`type 0/3` 上限 1、其余上限 5；`pickCandidates()` 在建设选地时返回全部 `2000+i` / `4000+i`；`cancelPick()` / `pickAt()` 完成建设后按需调用 `applyLandingGod`；`resolveLanding` 神明守卫改为 `m_phase != Ask && m_pickCompany == 0`；`init` 与 `deserializeState` 重置 `m_pickCompany`。
- 参数：新增 `--cancel-pick`（测试右键取消选地）。
- 验证：`--company-set 1:1:11:0 --company 1 --pick 2001 --log` → L1 lv2、`phase=5`（认购询问）；`1:2:11:0 --pick 2001` → L1 lv1、p0 60000→57500（工程費2500）、企业 raw28/r2c；`--pick 4001` → F1 lv1 t1、p0→56000（工程費4000）企业入账；`--company 1` 无 pick → PickTarget 等待（phase=7）；`--cancel-pick` 非控制者 p0 -1000→59000 并进入认购询问、控制者取消不收费仍进入认购询问；截图 `build/tmp_c11pick.png` 显示提示文本与选地模式；构建通过。
- 简化：人类选择空地设施时类型随机（原版弹设施类型菜单）；无封顶烟火特效；AI 选地按价值粗略模拟。

### 仍为占位（仅提示“暂未实现”）
- 商店营业额与店主赠品未实现（无商业归属）；AI 商店已按 05 §10.2 实现买卖。新闻 35 缺测试参数（未翻转验证）。

### M0.30 全屏小地图（工具列「地圖」，完成，规则依据 `09-ui-layout.md` §7.9、§3.5）
- `src/app/main.cpp`：新增 `drawFullMap(fb, assets, map, game, gmap)`——`map#(16+gmap).1`（400×400）不透明画在 (20,60)，工具列与右侧面板保持不动；地产/设施/企业标记用 `Data#517.26..29`（方块/菱形，奇偶由朝向 `angle & 1` 决定），按主人颜色（`kCharacterColors[owner-1]`）填充，缩放 `11392/65536`；每名上场玩家头像 `Map#(27+char)` 第 5 帧（30×27，锚点 (15,13)）画在 `(20+⌊x·11392/65536⌋, 60+⌊y·11392/65536⌋)`。`renderFrame(...)` 末尾追加 `bool mapUiOpen=false` 并在 `drawUI` 末尾调用。
- 交互：工具列第 6 格（x 200..240，人类、Phase::Idle、非 AI、未结束）左键松开打开；左键点击无效；右键松开关闭（另有 Esc 关闭）；打开期间暂停 `game.update`、禁用拖动平移/键盘平移/滚轮缩放/GO 点击，其他弹窗互斥；打开新游戏时重置关闭。
- 测试参数：新增 `--map-ui`（无头截图时打开全屏地图）。
- 验证：`--shot build/shot_mapui.png --map-ui --sim 600 --auto 1 --seed 12345` 与 `--sim 20000` 截图正常（地图、地主颜色方块/菱形标记、玩家头像、右侧面板保留）；`--sim 2500` 回归正常；交互冒烟（`--skip-setup --mute`）存活 3 秒无崩溃；构建通过。
- 简化：只实现了工具列「地圖」对应的 400×400 全屏小地图；右侧小地图视图组（视窗组 1/2）与工具列悬停高亮/图标音效未实现；地图为静态原版图像（未把标记烘焙进地图底图）。

### M0.31 查询（玩家资料）界面（工具列「查詢」，完成，规则依据 `09-ui-layout.md` §7.10）
- `src/app/main.cpp`：新增 `InfoUiState`（open/player/page/filter/scroll）、`infoText()`、`buildInfoRows()`、`kGodInfoFrame[16]` 与 `renderInfoUi()`。
- 底图 `Panel#9.0/1/2`（资产/地产/股票，640×480）；顶部玩家页签 `Panel#9.3/4`（选中/未选，x=16+88i）与角色名；头像 `Map#(27+char).0` 于 (60,100)；附身神明按原版表 `0x475464` 映射 `Panel#9` 帧 13..24（恶犬/礼物/宝箱无像，土地公 23、死神 24）并显示剩余天数；EXIT `Panel#9.5` 锚点 (547,23)。
- 资产页：左侧分类按钮（x 13..103，y 286/350/414）；8 条标签（现金/存款/贷款/总资产、股票/点券/保险/企业，16px 粗体）+ 数值 22px 右对齐；计数 土地（土地+设施）、连锁店（isChain）、房屋（非连锁且 level>0）、设施（已建 level>0）；道具网格 5 列×行距 72/32 从 (300,281) 起，图标 `Panel#74` 按锚点绘于 (x−16,y) + ×N；卡片名从 (300,385) 起同一网格，16px。
- 地产页：5 个筛选页签（全部/住宅区/商业区/房屋/连锁店）与 `Panel#9.11` 选中高亮（未选「全部」时复制第 2 格纹理覆盖底图自带高亮）；表头 地名/開發狀況/價格/收費/租期；10 行/页，行中心 y=144+32r；土地显示 連鎖店 或 空地/平房/店舖/商場/商業大樓/摩天大樓，价格 `(price+level×buildCost)×PI`，收费连锁 `连锁数×2000×PI`、否则 `toll[level]×PI`，租期 `YY/M/D` 或 無限期；设施行蓝色字，名称=类型名 + 等级（level 0 = 空地），价格 `landPrice×PI`，收费 `fee[level]×PI`；筛选：全部=土地+设施、住宅区/房屋/连锁店仅土地、商业区=仅设施。
- 股票页：12 行 名称/张数/市值（逐股截断），持股为 0 的行灰字。
- 交互：工具列第 7 格（x 240..280，人类/Phase::Idle/非 AI/未结束）打开；点击顶部玩家页签切换玩家、左侧分类按钮切页、筛选页签与右侧上下箭头翻页（整页滚动 10 行，键盘 Up/Down/PageUp/PageDown/左右/1..3 亦可）；右键/Esc 或 EXIT 关闭；打开期间暂停 `game.update`、拖动平移、键盘平移、滚轮缩放、GO 点击，并与地图/存档/设置等弹窗互斥；新游戏时重置。
- 参数：`--info-ui <玩家序号1..4>`、`--info-page <0|1|2>`、`--info-filter <0..4>`（无头截图测试）。
- 验证：`--shot build/shot_info0.png --info-ui 1 --sim 400 --auto 1 --seed 12345 --give-god 1 --stock-give "0:0:120" --points 2500`、`--info-ui 1 --info-page 1 --own-land "1:1:2" --own-fac "1:1:2:1" --own-fac "2:1:0:3" --info-ui 1 --info-filter 2`、`--info-page 2`、`--info-ui 2` 截图正常；`--sim 2500 --auto 1 --seed 12345` 回归正常；交互冒烟（`--skip-setup --mute`）存活 3 秒；构建通过。
- 简化（已部分更新）：标签/数值字号最初取 16px/22px，M0.80 已按资产页 20px 标签 / 28px 数值对齐；地产页整页翻滚 10 行（原版即无逐行滚动，见 09 §7.10）；附身天数显示 `godDays & 0x7F`（不区分 0x80 标记）；资产页计数按当前实现字段直接读取。

## M0.32 每月银行结算报告（月初）

- 规则依据：`09-ui-layout.md` §7.12、`02` §8.5（利息与悲情/冠军判定）、参考重制 `game/src/ui/screens/month-report.ts`（对话换行与脚本流程）。
- 规则层 `src/game/board.{h,cpp}`：
  - `PlayerState` 新增 `monthLoss` / `monthGain` / `monthBadDays`：`transfer()` 累计个人间转移（支出/收入），`addDaysHospital` / `addDaysPrison` / `addDaysTransit` 累计失能天数，使用冬眠卡 / 梦游卡各 +5 天；`updateDay()` 月初（`monthChanged`）调用 `buildMonthReport()` 计算存款利息（原 `deposit>0 && loan==0` → `deposit*=1.1` 逻辑并入，`loan>0` 不结算并显示「貸款中」），清空月统计并生成 `MonthReport` 快照（存活玩家列表、`depositBefore[]`、`after[]`、`unlucky`、`champion`、`animation` 取 `GameSettings.animation`，`duration=720` 或动画关闭 `180`、`timer=0`、`open=true`）。
  - 悲情指数 `score = monthLoss − monthGain + monthBadDays×2500×priceIndex`（向下截断）；最高分 >0、第二高分 >0 且 `(top−second)/top > 0.4` → `unlucky`；否则 −1；冠军=当前财富最高存活玩家；`unlucky == champion` 时取消悲情人物。
  - 公共 API：`MonthReport` 结构体、`monthReportOpen()`、`monthReport()`、`advanceMonthReport()`、`debugMonthReport()`；`update()` 在 `m_monthReport.open` 时推进计时并阻塞其他逻辑，动画关闭时到时自动关闭，动画开启时由界面调用 `advanceMonthReport()` 关闭；`init()` 与 `deserializeState()` 清理 `m_monthReport`（月结报告不写入存档，读档后按当月已结算状态继续）。
- 界面 `src/app/main.cpp`：
  - `MonthUiState`（active/report/n/character[4]/steps/step/wait）与脚本 `MonthStep`（phase/pose/balloon/spot/stats/away/plaques/laugh/text/wait）；按人数表 `kMonthRowY/kMonthStageX/kMonthSpotX/kMonthSpotFrame`（n=2:[120,360]/[407,490]/[334,414]/16,17；n=3:[100,240,380]/[324,407,490]/[259,334,414]/15,16,17；n=4:[60,180,300,420]/[324,407,490,573]/[259,334,414,494]/15,16,17,18）。
  - 背景 `Panel#25.0` 全屏；小姐帧：hello 19 @(24,70)、interest 24 @(28,70)、失意 32/37、冠军 38/42、心形 45；舞台小角色 `Panel#25.(47/48/49+3c)`（正常/失意/大笑）@ `(stageX, 330−h+anchor)` 与右侧存款栏 `(600, Y)`；聚光灯 `Panel#25.(15..18)` 不透明 @ `(shotX,0)`；存款牌 `Panel#25.(11+i)` @ `(360, Y−36)` 两条 18px 0x101010 文本（存款 `$` 千分位右对齐 154、利息 `trunc(deposit×0.1)` 右对齐 154 或红字「貸款中」）；获奖板 `Panel#25.2` 锚点 (440,405)，16px 0x101010 标签 x=320 y=370+18k、数值右对齐 560（獲獎原因/本月意外損失/本月意外之財/本月倒楣天數；現金/存款/總資產）。
  - 对话气泡 `Panel#25.1` 锚点 (310,110)、`Panel#25.3` 锚点 (190,10)（文本居中于锚点 + (0,−30)，20px 深红 0x800000）、`Panel#25.4` 锚点 (240,50)（蓝字 0x0000D0，居中 + (0,20)）；使用参考多行文本换行（hello 3 行、interest 3 行、cheer 2 行、others 2 行）。
  - 流程（动画开）：hello(#0092,2s) → interest(#0093,2s) → 存款牌 3s → 存款牌 2s → 舞台 1s → 悲情（若有且≠冠军）：说句 2s → 聚光灯+失意小角色+pose37+姓名 2s → pose32+原因板+空位 1.6s → pose38+蓝圆框 cheer 2s → 舞台重置 1s → 冠军：说句 2s → 聚光灯+pose42+姓名 2s → pose42+原因板+空位 1.6s → pose45+心形框 others 2s → 保持 1s；任意左/右键将当前等待清零（跳过当前步骤）；动画关闭：interest 2s → 存款牌 3s 结束。打开时音乐主题 10（MIDI10）。
  - 接入：游戏处于月结时（`monthReportOpen()`）启动界面并暂停 `game.update` 与其它弹窗交互；完成时 `advanceMonthReport()` 关闭报告，`--month-report` 起始步；`renderFrame` 追加 `monthUi` 覆盖层。
  - 参数：`--month-report <step>`（截图前执行 `debugMonthReport()` 并跳到脚本步）、`--month-stats P:L:G:D`（可多次，写入月统计供测试）、`--anim 1`（开启动画脚本，配合 `--month-report`）。
- 验证：构建通过；`--month-report 5/7/10/12/13 --month-stats 1:50000:1000:3 --month-stats 2:10000:0:0 --sim 100 --auto 1 --seed 12345 --anim 1` → `n=4 unlucky=1 champion=0 after=99000,82500,66000,82500`；2 人：`--newgame --players 2 --chars 4,11 --month-stats 0:5000:0:0 --month-stats 1:50000:0:5 --month-report 7` → `n=2 unlucky=1 champion=0 after=132000,44000`；截图 `shot_month_s0/s1/s5/s7/s10/s12/s13/n2/n2u` 目检正常；`--sim 2500`、`--sim 40000 --seed 7` 回归正常；交互冒烟存活 3 秒。
- 简化：不使用原版语音 #0092..#0122 与角色 FLC 动画（用原版静态角色帧与时间停顿代替）；屏幕切换无整屏渐隐。

## M0.33 托管 AI 设置面板与工具列悬停高亮

- 规则依据：`07-ai-behavior.md` §1.1（角色默认 AI 设置与行为字段）、§3.1（AI 设置界面说明）、`09-ui-layout.md` §7.11；参考重制 `game/src/ui/screens/ai-settings.ts`；资源 `Panel#77`（0 底图 435×355、1..? 控件、3 红圆点选中、5/6 勾选框空/选中、7/8 上/下箭头、9/10/11/12 行为按钮 normal/selected/pressed/disabled、13 人物框、14/15/16 资金比例条、17 绿条；`Panel#74` 图标）。
- 规则层 `src/game/board.{h,cpp}`：
  - `PlayerState` 新增 `autopilot`（托管开关）、`aiCashPct`（现金/存款比例，默认取 `kCashPercent[char]`）、`aiStockPct`（股票比例，默认取 `kStockAiRatio[char]`）；`aiStockBuy` 改用 `aiStockPct`、`aiBankAtm` 改用 `aiCashPct`（原硬编码 30 / 50）；`aiTemper`/`aiUseCard`/`aiUseTool` 原已存在并作用于投骰前用卡/用道具与卡片敌意判定。
  - 新 API：`isHumanPlayer(pi)`（`!ai || autopilot`）、`setAutopilot(pi,on)`（人类可开关托管，托管时 `ai=true` 交由 AI 操作；电脑玩家不可切换）、`setAiConfig(pi,temper,useCard,useTool,cashPct,stockPct)`（性格 0..2、比例 0..100 步进 10）。
  - 存档 `R4SV0001` 玩家块末尾追加 `AI02` 块（autopilot / aiTemper / aiUseCard / aiUseTool / aiCashPct / aiStockPct）；旧档缺块时按角色默认值与既有 `aiTemper` 填充。
- 界面 `src/app/main.cpp`：
  - 新 `AiUiState`（open/player/tab/autopilot/temper/useCard/useTool/cashPct/stockPct/hover/msg）与 `renderAiSetup`：`Panel#77.0` 居中底图（435×355，左上约 (102,55)）；左栏玩家头像 `Map#(27+char).0` 与角色名、上下玩家切换（Panel#77.7/8 箭头）；右侧标签页与控件按原版布局重排（托管开/关、个性 乖宝宝/普通人/大老奸、使用卡片/使用道具勾选框、现金/股票比例 ±10、确定/取消按钮、面板说明文字），鼠标点击由 `aiHitTest(lx,ly,hover)` 统一计算热区。
  - 交互：工具列第 10 格（x=360..400「托管」图标）在人类玩家回合打开（条件同查询/小地图：`drawUI && ly 0..40 && phase==Idle && !ai...`，此处用 `!ai || autopilot`）；打开期间冻结 `game.update` 与拖动/键盘平移/缩放；暂停其它弹窗；右键或 Esc 关闭；点击确定按当前选中玩家调用 `setAutopilot` + `setAiConfig`；点击取消/切换玩家不保存。
  - 工具列悬停高亮：鼠标位于工具列任一图标（x/40）时，在原图标下按 1.15 倍绘制 `Panel#1.(12+i)`（选中态）并带锚点 `(20+40i,20)`；与底层按钮互斥逻辑并存。
  - 参数：`--ai-ui <1..4>`（截图时显示 AI 设置面板）、`--ai-set <P:托管:个性:用卡:用道具:现金%:股票%>`（测试用）。
- 验证：构建通过；`--shot build/shot_aiui.png --ai-ui 1 --sim 100 --seed 12345` 面板正常（阿土伯：托管关、普通人、用卡/用道具勾选、现金 40%、股票 25%）；`--ai-ui 4 --ai-set 2:1:2:1:1:60:40` 切换玩家/修改设置后渲染正常；`--ai-set 0:1:2:1:1:50:30 --sim 3000 --log` p0 由 AI 代打（节点 23→25、点券 103、temper=2）；`--ai-set 0:1:2:1:1:50:30 --save-test aittest.dat` 后 `--load aittest.dat` 存档回读正常；`--sim 2500 --auto 1 --seed 12345` 回归正常；交互冒烟存活 3 秒。
- 简化：面板文字字号按可读性取 14/16px（原版 20px）；托管开启后的「谁托管」对话框（Panel#77 无线电/确定取消）未实现；取消托管后的默认 AI 比率重置为角色默认值；工具列悬停高亮不做音效。

## M0.34 交易公布栏（Panel#73，玩家间买卖）

- 规则依据：`02-property-bank-bankruptcy.md` §11（`rich4_ui_sale.asm`）；资源 `Panel#73.0`（公佈欄底图 596×348，SALE/EXIT 烫在图上）、`Panel#74`（图标）、`Map#(27+char).5` 头像页签。
- 规则层 `src/game/board.{h,cpp}`：
  - `struct TradeSlot { int kind; int item; int shares; int price; int ageDays; int snapChain; int snapLevel; }`、`m_trade[4][7]`（每人 7 个挂牌位）；`tradeAdd(pi,kind,item,price,shares)`（kind 1 股票/2 土地/3 设施/4 道具/5 卡片，`item` 对 2=土地索引、3=设施索引、1=股票序号、4/5=道具/卡片号；校验归属与数量，挂到空槽或第 7 位已满返回 -1）、`tradeRemove(pi,slot)`、`tradeBuy(buyer,seller,slot)`（返回 0 成交 / 1 现金不足 / 2 道具栏满 / 3 卡片栏满 / 4 不可购买；股票按 (原股数×原均价+售价)/新股数 计算买方均价、卖方清零时均价清 0、并更新企业控制者、买入后成为最大股东提示「恭喜您獲得經營權！」；地产 owner 改为买家，等级/连锁/期限不变；道具/卡片转移；`transfer(buyer,seller,price,0)` 卖家收到存款）、`tradeRefreshBoard()`（按 §11.2 自动下架：持股不足/地产 owner·连锁·等级与快照不符/道具为 0/无该卡）、`aiTradeTick(pi)`（§11.5 电脑行为：自己回合 rand%15==0 挂牌重复卡或数量≥3 的道具、第 7 位满先撤第 1 位；rand%3==0 刷新道具/卡片售价；rand%4==0 最多买一件他人生牌：股票单价<现价则买、地产 3×市价>售价且 2×售价<现金则买，不买道具/卡片）。
  - `updateDay()` 对全部挂牌 `ageDays++`；`aiPreRoll()` 开头调用 `aiTradeTick(current)`（仅电脑玩家、人类回合不触发）；存档 `R4SV0001` 末尾追加 `TRD1` 块（kind/item/shares/price/ageDays/snapChain/snapLevel；旧档缺块时置空）。
- 界面 `src/app/main.cpp`：
  - 新 `TradeUiState`（open/viewer/tab/scroll/hoverTab/hoverRow/hoverBtn/status/statusUntil）与 `rrenderTradeUi`：`Panel#73.0` @(22,66)；左侧存活玩家头像页签（`Map#(27+char).5`，选中黄框，最多 4 个），页签顺序 = 存活玩家；顶部提示；列表 6 行（每行 36px，y=150+36r）：先列该玩家已上架挂牌（显示「[掛牌]」与挂牌价），若查看自己的页签再列出未上架资产（股票×现价、土地 (price+level×buildCost)×PI、设施 (price+level×fee[0])×PI、道具 toolPrice×100×PI、卡片 cardPrice×100×PI）；^/v 翻页（每页 6 条）；页码；EXIT 悬停；底部状态行（成交/现金不足/栏位满，显示 2 秒）。
  - 交互：工具列第 11 图标（x=360..400「交易」）在人类玩家回合打开；右键/Esc 关闭；数字键 1–4 切换页签；鼠标点击页签、^/v、EXIT、列表行（自己的未上架→上架；自己已上架→下架；他人的已上架→购买）；打开期间冻结 `game.update`、拖动/缩放/键盘平移、月报/小游戏/拉霸启动与 UI 音效（同其他面板）。
  - 参数：`--trade-ui <1..4>`、`--trade-tab <1..4>`、`--trade-add P:K:I:PRICE[:SHARES]`、`--trade-buy B:S:SLOT`（均为测试用，截图/日志可见）。
- 简化：面板文字为 13px，页签头像为小图；不弹原版“請輸入欲拍賣的價格（市價：%d元）”数字输入框，直接按 §11.3 市价挂牌（`--trade-add` 可指定价格）；挂牌时无价格上下限；电脑挂牌道具的 +23 字节条件未实现（仅数量≥3）；无公告栏切换时的广播音效（§11.5 的「誰託管」等对话框未做）。

## M0.35 月结报告语音/音效与角色 FLC 动画

- 规则依据：`09-ui-layout.md` §7.12（月结报告语音号/音效号、FLC 偏移表 0x475a03/07/0b、flags 高字节为播放次数）、`12-audio.md` §3.1（`#NNNN` 语音机制与播放规则）。
- 语音/音效 `src/core/audio.{h,cpp}`：新增 `Audio::voiceBusy()`（key<0 的语音是否仍在播），月结报告用「开启音效时等语音播完才自动前进、点击/按键立即停止语音并前进」。
- 月结脚本 `src/app/main.cpp`：
  - `MonthStep` 增 `voice`（Speaking.mkf 号）与 `sfx`（Effect.mkf 号）；`MonthUiState` 增 `stepTime`（FLC 帧计时）与 `playedStep`（本步已播语音/音效）。
  - 语音号：开场 #92、利息 #93、悲情人物 #95（Effect#27）→ 名字 #96+角色号（Effect#60）→ 「別灰心」#108；冠军 #109（Effect#27）→ 名字 #110+角色号（Effect#28）→ 「其他人還要更努力喔！」#122。
  - 新增 `monthUiAudio()`：切步时播 sfx/voice，进入无声步骤停止上一句语音；`monthUiUpdate(..., r4::Audio&)` 在 `wait<=0` 时若 `voiceBusy()` 保持等待；键盘/左键点击跳过时先 `audio.stopVoice()`。
  - 角色 FLC：在悲情/冠军获奖板步骤（`away>=0 && stats!=0`）按 `Data#(416+2·char)`（冠军）/ `Data#(417+2·char)`（悲情）用 `Assets::flc(Archive::Data,res)` 解码，按 `stepTime*1000/delayMs` 循环取帧，左上加偏移表 `kMonthFlcChamp/kMonthFlcUnlucky` 画在 `(舞台X+dx, 330+dy)`。
- 验证：构建通过；`--shot shot_month_f7.png --month-report 7 --sim 2000 --auto 1 --anim 1 --seed 7`（冠军孙小美 FLC 64×64 8 帧）与 `--month-stats 1:5000:0:0 --month-stats 2:90000:0:5 --month-report 7`（悲情钱夫人 FLC）渲染正常；`--sim 2500 --auto 1 --seed 12345` 回归 exit=0；交互冒烟 6 秒存活。
- 简化：月结语音仅在交互模式播放（无头截图不播）；“眼睛/嘴巴补丁动画”未做；语音号仅月结报告接入（其余 `#NNNN` 文本机制未通用化）。

## M0.36 系統選項面板（音效/音樂音量、動畫、自動存檔與 RICH4.CFG）

- 规则依据：`09-ui-layout.md` §7.11（系统选项面板资源 `Data#3.0/3.1/3.2` 与热区）、`07-ai-behavior.md` §6（`RICH4.CFG` 72 字节字段：+0 速度 0..2、+1 动画、+2 音乐音量 0..4、+3 音效音量 0..4、+4 自动存档、+5 视窗组）。
- `src/core/audio.{h,cpp}`：新增 `setMusicVolume(int level)` / `setSfxVolume(int level)` / `musicVolume()` / `sfxVolume()`；音乐经 MCI `setaudio r4music volume to <level*250>` 即时生效，音效在 `mix()` 中乘 `m_sfxGain`（level/4，0 为静音）。
- `src/app/main.cpp`：
  - 新增 `OptionsUiState`（speed/animation/music/sfx/autosave/view/hover/preview/notice），`optionsLoadConfig/optionsSaveConfig` 读写 72 字节 `rich4_saves\RICH4.CFG`（`--cfg-file` 可改路径），`optionsDefaults` 为 1/1/4/4/1/0。
  - `renderOptionsUi`：Panel `Data#3.0` @(147,59) 原版底图；速度 慢/中/快、动画 开/关、音乐 1..4/0、音效 1..4/0、存档 开/关、8 行曲目试听列表（hz6）、视窗组 日曆/小地图/组合（hz13..15）、日期格显示当前日期、快捷鍵/說明 提示格、確定/取消；悬停热区高亮 `0x60FFE060`。
  - `optionsUiClick`：hz0 速度、hz1 音乐、hz2 音效、hz9 动画开关、hz10/11 音乐/音效静音切换（0↔4）、hz12 自动存档、hz13..15 视窗组、hz6 曲目试听（`audio.setTheme(preview+1)`）、hz7 确定写配置并 `game.setAnimationEnabled`、hz8/右鍵/Esc 取消（重载配置并还原音量）。
  - 工具栏第 1/2 個圖示（x 0..80）開啟面板（仅 Idle/人类/非 gameOver）；打开时暂停 `game.update`、月结/小游戏/拉霸/自动存档触发与音效循环，背景音乐按试听曲目切换；`--options-ui` 可截图，`--options-save-test "S:A:M:X:F:V"` 写配置并回读验证。
- 验证：构建通过；`--options-save-test "2,0,2,3,0,1" --cfg-file build/test_opt.cfg` 回读 `speed=2 anim=0 music=2 sfx=3 autosave=0 view=1`，配置文件 72 字节且前 6 字节一致；`--shot build/shot_options.png --options-ui 1 --mute --sim 100 --auto 1 --seed 12345` 渲染正常；`--sim 2500 --auto 1 --seed 12345` 截图与 M0.34 回归截图 hash 完全相同。
- 简化：「快捷鍵」/「說明」格仅显示提示文字（完整熱鍵表說明窗未展開）；日期設定、視窗組對畫面的實際影響（日曆/小地圖顯示切換）未實現，仅保存配置；速度档不改变游戏节奏；背景音乐在面板内试听，关闭面板后回到场景主题。

## M0.37 商店店主赠品/营业额与命运被动卡（完成，规则依据 `05-tools-and-shop.md` §8.5/8.6、`06-events-gods-places.md` §2.2/§3.1、`04-cards.md` §2.6）

- `src/game/board.{h,cpp}`：
  - 实现既有声明的 `giveRandomTool(pi)`：ID 1..8 按供应池余量展开、`nextRandom()%总数` 抽取后 `receiveTool`；池空返回 0 不取随机数；道具满 9 时仍返回抽中 ID 但未领到（05 §2.3）。
  - `resolveShop()`：由当前节点引用 6001..7999 得 `m_shopCi`（0 = 非企业商店）；当 `commercials[ci].controller == m_current+1`（店主＝当前玩家）时在 AI 分支/货架生成前 `nextRandom()&1` 决定赠随机道具或随机卡（人类与电脑均适用），满栏/池空有对应提示；`shopLeave()` 清 `m_shopCi=0`。
  - 营业额：`shopBuyCard`/`shopBuyTool` 每笔 `+price*10`，`shopSellCard`/`shopSellTool` 每笔 `+原价`（cardPrice/toolPrice），累加到 `commercials[m_shopCi].raw28/raw2c`，不进店主现金（05 §8.6）。
  - `resolveFate()`：case 6/7（出国/外星人）、12/13（掉水沟/机车摔伤）、33..36（入狱）在幸运判定后接 `tryUseMianZui(cur)`（自动消耗免罪卡取消）→ 否则 `tryJiaHuo(cur,0,0)`（转移承受者）；12/13 对承受者 `destroyVehicle` 后 `addDaysHospital`（修掉旧实现仅清机车不还池）。
  - 测试钩子：`debugShopAt(ci)`（站到企业节点并执行 resolveShop，参数 `--shop-at`）、`debugFate(t)`（强制下一张命运牌类型 t 并结算，参数 `--fate`）；usage 已补充。
- 验证：构建通过；`--company-set 1:1:2:400 --give-points 0:6000 --give-card 0:2 --give-tool 0:9 --shop-at 1 --drive --shop "card:0;tool:0;sellcard:0;selltool:9;leave" --sim 100 --seed 5 --log 1` → log `阿土伯 獲得店主的贈品：机器娃娃`，购买拆除卡 15/机器娃娃 15、卖出均贫卡 180/机器工人 27，`commercials: C1[... r28=530 r2c=530]`（150+150+200+30），点券 6177 ✓；`--fate 33` 配免罪卡→消耗且 prison=0、配嫁祸→约翰乔「入獄 3 天」、无卡→阿土伯入狱；`--fate 13`/`--fate 6` 同样验证免罪/嫁祸/自身；默认 `--sim 2500 --auto 1 --seed 12345 --log 1` 回归与改动前一致。
- 说明：`debugFate` 直接写入牌堆当前位置并调用 resolveFate（33..36 的 stage==0 条件测试在 stage 0 下进行）；新闻 #29 的坐牢此前已由 `penaltyBearer` 接被动卡，本次未改动。

## M0.38 医院/监狱出院出狱门口格流程（完成，规则依据 `06-events-gods-places.md` §9.3/§9.3.1）

- `src/game/board.{h,cpp}`：
  - 天数按原版 0x80 语义：`tickTurnCounters` 改为返回 bool（本回合是否出院/出狱）；`hospitalDays/prisonDays == 0x80` 表示本回合先走门口格，`>0` 在回合开始递减、减到 0 置 0x80 且本回合仍跳过；在押期间不处理冬眠/梦游/乌龟/盟友倒计时。
  - `admitToPlace`：入院/入狱时 `p.node` 为 8001/8002 门口格，精灵坐标取离门口格最近的景观（建筑）坐标（map1：医院 (319,990)、监狱 (1817,1960)）。
  - `releaseFromPlace`（保释/自动释放）：置 0x80 并 `admitToPlace`，保持建筑坐标。
  - 新增 `startDoorExit`：出院/出狱回合不掷骰、剩 1 步，从建筑坐标走到门口格；不调用 `resolveLanding`，门口格的路障/地雷/定时炸弹/恶犬/礼物/宝箱/神明等由 `handleArrival` 按「最后一步」判定。
  - 走出门口格：清 0x80、保持 `m_turnStarted=true`，同一玩家继续照常行动（不再执行回合开始计数）；若被门口格重新送回（如门口地雷），保留新天数并结束本回合；`endTurn`/读档重置 `m_doorExit`。
  - 保释候选显示天数做 `&0x7f` 掩码。
- 验证：构建通过；`--custody 0 h 2 --auto 1 --sim 3600 --seed 12345 --log 1` → `node=26 hosp=0`（两次跳过→走出门口继续行动）；`--custody 0 h 2 --obj 17:23 --sim 3000` → `node=23 hosp=3`（门口地雷送回、本回合结束），sim 7000 → `node=24 hosp=0`；`--custody 0 p 2 --sim 3600` → `node=33 prison=0`；默认 `--sim 2500 --auto 1 --seed 12345 --log 1` 回归 `p0 node=102 points=68` 与改动前一致。
- 简化：建筑坐标用最近景观近似；本作无 NPC 4..7；门口格判定复用现有 `handleArrival`。

## M0.39 視窗組切换（右侧日曆 / 小地圖 / 組合）

- 规则依据：`09-ui-layout.md` §1.2/§3.5/§4.4（三种右侧布局、小地圖 200×200 与旋转钮、精簡玩家面板）、`07-ai-behavior.md` §6（`RICH4.CFG` +5 視窗組默认 1；热键栏默认 Tab = 切换视窗组）。
- `src/app/main.cpp`：
  - `OptionsUiState.view` 默认改为 1（与原版默认一致）；`--options-save-test` 仍可写入/回读 6 项。
  - `renderFrame` 末尾新增 `int viewGroup = 0` 形参；HUD 按视窗组分支：
    - 0：大玩家面板 + 日曆（原布局）。
    - 1：大玩家面板 + 小地圖（top=280）。
    - 2：精簡面板（Panel#0.4 @(440,0)、颜色条 106×4、锚点头像 (482,40)、20px 名字居中 (582,16)、现金/存款 12px 右对齐 x=634 且不带 `$`）+ 小地圖（top=80）+ 日曆（280）。
  - 小地圖：`Map#(16+gmap).0` 画在 (440,top)；旋转钮 `Data#517.20` @(443,top+3)、`517.21` @(468,top+3)；左钮视角 −1、右钮 +1；玩家迷你头 `Map#(27+char).6` 画在 `(440+⌊x·5696/65536⌋, top+⌊y·5696/65536⌋)`（锚点居中）；当前行动者 30×30 白框；地产/设施/企业标记取 `Data#517.22..25` 不透明像素按主人角色色填充；不随视角旋转。
  - wmain：新增 `--view 0|1|2`（`-1` 时取配置）；截图/交互渲染调用传入 `viewGroup`；交互中 `Tab` 循环 0→1→2→0 并立即写配置；选项面板確認后应用新视窗组（取消则恢复旧配置）；mousedown 增加小地圖左右旋转钮点击（带音效）。
- 验证：构建通过；`--sim 2500 --auto 1 --seed 12345 --view 0|1|2 --shot` 三张截图正常（`shot_view0.png`/`shot_view1.png`/`shot_view2.png`）；无 `--view` 且无配置文件时默认即 view=1；`--view 1 --own-land "1:1:2" --own-fac "1:1:1:2"` 放大核对地产色标、迷你头与白框；`--options-ui 1` 截图显示視窗組选中「小地圖」。
- 简化：小地圖点选看别处（粉红/红框）、日曆子頁(+12)、快捷键重新映射未实现；速度档仍未影响游戏节奏；工具列「說明」完整熱鍵窗仍未做（选项面板提示格）。

## M0.40 遊戲速度档接入（RICH4.CFG +0 速度 0..2）

- 规则依据：`08-sprites-and-board-rendering.md` §1（基础定时器 20ms，速度 0/1/2 时每 {6,4,2} 次出一个 tick，即 120/80/40ms，步行/掷骰/工程车拆除每 tick 一帧）、`07-characters-ai-savefile.md` §6（+0 游戏速度）、`01-turn-and-movement.md` §（骰子动画帧延时表 {5,3,2}）。
- `src/game/board.{h,cpp}`：新增私有 `m_tickSeconds`（默认 0.120）与 `setSpeedIndex(idx)`（0→0.120s、1→0.080s、2→0.040s）、`tickSeconds()`；`Game::update` 的骰子动画、行走分段（`m_segTimer`）、机器娃娃（`m_dollTimer`）改为使用 `m_tickSeconds` 而非固定 `kTickSeconds`；AI 投骰前等待由固定 0.45s 改为 `0.45 × (m_tickSeconds / 0.120)`（速度 1→0.30s、速度 2→0.15s）。
- `src/app/main.cpp`：选项面板「確定」调用 `game->setSpeedIndex(o.speed)`（取消不变）；交互模式按 `--speed` 或读入的 `RICH4.CFG` 速度档初始化并在每次新游戏（设置界面确认/重开）后重新应用；新增测试参数 `--speed 0|1|2` 与 usage 行；无头/截图模式且未给 `--speed` 时强制速度档 0（0.12s），保持既有回归基准不变。
- 验证：构建通过；`--sim 2500 --auto 1 --seed 12345 --speed 0|1|2 --log 1`：速度 0 与默认（慢档）p0 `node=102 cash=60000 deposit=90000 points=68` 完全一致；速度 2 时同一 2500 帧内推进更多（`node=103 cash=62787 deposit=90517 god=1 godDays=7`）；速度 1 因消息等待（1.2s）占主导结果与速度 0 相同（符合只缩放 tick 的规则）。
- 简化：仅缩放动画/行走/机器娃娃 tick 与 AI 投骰等待；讯息停留时间、月报节奏、小游戏计时、FLC 播放帧延时（`{5,3,2}` 表）未随速度档变化；选项面板速度档高亮位置与 0/1/2 档位读数已可点击保存。

## M0.41 小地圖「看別處」觀察模式（09 §3.5）

- 规则依据：`09-ui-layout.md` §3.5（小地图 top 280/80、`map#(16+gmap).0` 200×200 不旋转；旋转钮 `Data#517.20/21`；玩家迷你头 `map#(27+char).6` 锚点居中；当前行动者白框 30×30 0xffffff；「看別處」模式且觀察點不在當前行動者位置時，觀察點縮放座標爲中心畫 30×30 紅框 0xff0000；按下/拖動小地圖其餘位置：觀察點 = 相對座標 × 761856/65536，x/y 夹 220..2084，地圖視圖以觀察點爲中心；再點同位置或右鍵（小地圖內）退出並回到行動者）。
- `src/app/main.cpp`：`renderFrame` 末尾追加 `bool mapLook=false, double mapLookX=0, double mapLookY=0`，小地圖白框後按「觀察點 ≠ 當前行動者位置（>0.5 像素）」畫紅色 30×30 框；交互模式新增 `mapLookActive/mapLookX/mapLookY` 状态：左键按下小地圖（旋转钮区域除外，门控 `drawUI && viewGroup!=0 && phase==Idle && !ai && !gameOver`）计算观察点，同点再点退出，拖動（MOUSEMOTION 且 mouseDown）在小地圖内持续更新观察点且不平移画面，右键在小地圖内退出，退出时镜头回到当前行动者；`follow` 相机块在看别处时直接使用观察点坐标；新游戏确认时重置；无头测试参数 `--map-look <x> <y>`（`--view 1/2` 配合，配合 `--cam x y` 观察地圖以观察点为中心）与 usage 行。
- 验证：构建通过；`--shot --view 1 --map-look 1200 1200 --cam 1200 1200 --sim 100 --auto 1 --seed 12345` 截图 [shot_maplook.png](build/shot_maplook.png) 小地圖中同时显示当前行动者白框与观察点红框（[shot_maplook_zoom.png](build/shot_maplook_zoom.png)）；默认回归 `--sim 2500 --auto 1 --seed 12345 --log 1` 输出 p0 `node=102 cash=60000 deposit=90000 points=68` 与既有基准一致；交互模式 `--skip-setup --mute` 运行 4 秒无异常（alive=True）。
- 简化：看别处期间键盘/拖动平移仍被禁用（跟随块每帧覆盖镜头）；旋转钮按下高亮帧与原版 25/26 像素位移未做（按下直接旋转）；观察点与非行动者位置比较用 0.5 世界像素阈值。

## M0.42 說明（熱鍵說明）视窗

- 规则依据：`09-ui-layout.md` §7.11（工具列「說明」）、Help.mkf 原始文本（Big5）。Help.mkf 资源 0 为 400×400 12 帧面板（帧 0 框架、1..11 主题按钮/三角箭头），资源 1..99 为 Big5 文本：章节目录 `h1`..`h8`（操作說明、遊戲畫面、遊戲指令、房 地 產、特殊地點、特殊人物、卡 片、道 具），各章子题名与正文原文（按行偏移）直接解码而来。
- `src/app/main.cpp` / `src/app/helpdata.h`：新增 `HelpUiState`、`helpUiOpen/SelectChapter/SelectSub/EnsureVisible/PageCount/Click/Wheel` 与 `renderHelpUi`（Help.mkf 资源 0 帧 0 面板 400×400 绘制于 (120,40)：左栏 8 章按钮、中栏子题列表与滚动箭头（同资源帧 6/7 三角）、右栏正文 12 全角字自动换行、底部页码）；交互中工具列第 1 个图标（x 0..40）打开（第 2 个图标仍为系统选项）；键盘 Esc 关闭、←/→ 切章、↑/↓ 切子题、PageUp/PageDown/空格 翻页，点击章节/子题/箭头，右键关闭，滚轮滚动正文；`--help-ui`、`--help-chapter <0..7>`、`--help-sub <n>`、`--help-page <n>` 无头测试参数；`!helpUi.open` 已加入平移/更新/月报/小游戏/拉霸/循环音效等守卫。
- 验证：构建通过；`--shot --help-ui` 等截图 `shot_help0.png`（操作說明/遊戲操作）、`shot_help1.png`（遊戲指令/交易）、`shot_help2.png`（特殊人物）绘制正常；`--sim 2500 --auto 1 --seed 12345` 回归输出 p0 `node=102 cash=60000 deposit=90000 points=68` 一致。
- 简化：正文按 12 全角字固定换行（原版按行偏移）；原版热键重设（Data#3.1 表）与说明窗内的其他交互未实现。

## M0.43 日曆子頁：日視圖 / 月視圖（09 §3.1–3.4，`RICH4.CFG` +12）

- 规则：視窗組 0/2 繪日曆；`RICH4.CFG` +12 = 0 日視圖、≠0 月視圖。日視圖：季節背景 `Panel#2` 幀 `kSeason[月−1]`（{3,0,0,0,1,1,1,2,2,2,3,3}），太陽 `Panel#2.8` (462,300)、月亮 `.11` (492,301)，星期竖排 16px 粗體居中 (454,352) 每字行距 17，日 60px 粗體中心 (500,376)，年 24px 左对齐 (580,288)，月 28px 中心 (500,328)；星期日或節日（flag≠0）紅字 0xFF0000。月視圖：背景 `Panel#2` 幀 `4+季節[月−1]`，日期 12px 中心於 x=470+23·星期、y=378+14·週序，休息日紅、今日 1px 紅框 (x−10,y−6,20,14)，最後繪年/月。切換（09 §3.4）：視窗組≠1、左鍵 x>440、288≤y<314，x 448–474 太陽（月→日，+12=0）、478–504 月亮（日→月，+12=1），保存 `RICH4.CFG`。
- 節日/農曆數據：原版 `rich4.exe` 節日表 file offset 0x7E54A（8 張 map 表×24 條×12 字節：flag/type 0 公曆 1 農曆 2 某月第 N 個星期/月/日/星期/效果/資源/參數/音樂），農曆表 0x7499C（8399 個 dword，低 16 位=(月<<8)|日，覆蓋 1998-01-01..2020-12-29；1998-01-28=0x0101、2020-12-31 索引超界返回 0）；新增 `src/game/holidays.h`（`kFestivalRaw`/`kLunar`/`isLeapYear/daysInMonth/weekdayOf/lunarLookup/findFestival/isRestDay`，`findFestival` 按原版順序並重現農曆分支覆寫比較值副作用）。
- `src/app/main.cpp`：`OptionsUiState.calendar`（+12，`optionsLoadConfig`/`optionsSaveConfig`/`optionsDefaults`），`renderFrame` 末尾形參 `int calSub = 0`；日曆繪製分日/月視圖；新增 `--calendar <0|1>`；交互 `calendarSub`（`--calendar` 或配置）、左鍵日/月切換（保存配置並播 `audio.playSfx(0)`）、選項確認同步 `calendarSub`；截圖/交互 renderFrame 調用同步。
- 未做：節日 200×200 RAW16 背景圖（Data#）、紅字描邊、節日送卡/音樂/休市聯動；2021+ 農曆表按原版缺失（返回 0）。
- 验证：构建通过；`--view 0 --calendar 0/1` 截图 `shot_cal_day.png`/`shot_cal_month.png`、`--view 2 --calendar 1` `shot_cal_v2m.png` 正常；holidays 自检 `weekdayOf(2026,12,18)=5`、`12/25` 匹配 flag=1（res=554,par=114,mus=13）、農曆 1998-01-28 type=1 mo=1 d=1；`--sim 2500 --auto 1 --seed 12345` 回归与基准一致（p0 node=102 cash=60000 deposit=90000 points=68）。

## M0.44 日曆節日畫面（RAW16 背景）、紅字描邊與節日送卡

- 日視圖（`src/app/main.cpp`，09 §3.2）：若當日命中節日表（`rich4holiday::findFestivalIndex`，不限 flag），讀取 `Data#(kFestPicBase[gmap]+k)`（base = {4,28,47,67,87,108,95,118}，索引為表內條目號；資源為 200×200 RAW16 RGB555，80000 字節）解碼為 `Image` 畫在 (440,280)，讀取失敗回退 `Panel#2` 季節幀；同一張圖有 static 快取。新增 `rich4holiday::findFestivalIndex` 返回條目號（`findFestival` 改為其包裝）。
- 紅字：日視圖命中節日或星期日 → 字 0xFF0000 描邊 0x101010，否則字 0x101010 描邊 0xFFFFFF；新增 `drawTextCenteredOutlined`（8 方向 1px 描邊，套用於 16px 星期與 60px 日期）。月視圖維持 `isRestDay`（星期日或 flag≠0）。
- 節日送卡（`src/game/board.h/.cpp` `Game::holidayEffects()`，01 §4.4 效果位 8）：在 `endTurn` 日切換 `advanceDate()` 後呼叫；`giveRandomCard` 對每名在世玩家發 1 張並 `say`「節日送卡：…」。
- 驗證：構建通過；`--view 0 --calendar 0 --day 25` 截圖 `shot_fest_25.png` 顯示聖誕節 RAW16 圖（Data#19）＋紅字描邊；`--day 27` 星期日 `shot_fest_27.png` 紅字描邊；`--day 24 --sim 8000 --auto 1 --seed 12345` 玩家 cards=1（送卡觸發）；回歸 `--sim 2500 --auto 1 --seed 12345` 輸出 `node=102 cash=60000 deposit=90000 points=68` 不變。
- 未做：節日效果位 1 的全屏 FLC 動畫（Data#523/554 + Effect#90/114）、節日音樂（+10）與股市休市聯動。

## M0.45 節日音樂（+10）與股市休市聯動

- 規則：節日表（8 張 map 表×24 條）每條 12 字節：flag/type/月/日/…/+10 音樂/+11 參數；+10 非 0 時音樂欄 +11≠0 表示可續接下一條（春節農曆 1/1、1/2、1/3 音樂均為 14，共 3 天），否則單日 1 天；音樂 13/14 對應 `midi13.mid` / `midi14-1.mid`（`audio.cpp` themeFile）；股票市場在節日 flag≠0 的休息日休市（01 §4.3 / 03 §4.2）。
- `src/game/board.h/.cpp`：新增 `festivalMusic()`（`m_festMusicDays>0 ? m_festMusicTheme : 0`）與 `m_festMusicTheme/m_festMusicDays`（`init` 清零）；`holidayEffects()` 改用 `rich4holiday::findFestivalIndex(gmap,y,m,d,e)`：音樂欄非 0 且計數為 0 時依下一條 +10/+11 決定 `m_festMusicDays = 3 或 1` 並記錄主題，效果位 8 送卡保留；`endTurn` 日切換順序改為 `++m_day; advanceDate(); updateDay(); holidayEffects();`；`updateDay()` 開頭遞減 `m_festMusicDays`（到 0 清主題）；`stockMarketClosed()` 增加 `rich4holiday::isRestDay(m_stockGroup&7, y, m, d)` 條件；新增 `debugSetDate(y,m,d)`。
- `src/app/main.cpp`：交互主題鏈在 `optUi/aiUi/tradeUi` 之後、月結報告之前插入 `else if (game.festivalMusic()!=0) wantTheme = game.festivalMusic();`；`--log` 新增輸出 `festival: music=%d restday=%d`；新增測試參數 `--date <yyyy-mm-dd>`（`sscanf` 解析 → `game.debugSetDate`）與 usage 行。
- 驗證：構建通過（首次編譯 `findFestivalIndex` 參數不足已修正）；`--date 2000-02-04` 掃描：sim 3000→2000-02-05 music=14 restday=1，4000→02-06 14，5500/6000→02-07 14，7000→02-08 music=0（春節三日鏈）；`--day 24`：3000→12/25 music=13 restday=1，4000→12/26 music=0，5000/6000→12/27 restday=1，7000→12/28 0；`--day 25` restday=1；回歸 `--sim 2500 --auto 1 --seed 12345 --log 1` p0 `char=4 node=102 cash=60000 deposit=90000 points=68`，date 2026-12-19；交互 `--skip-setup --mute` 4 秒 alive=True。
- 未做/簡化：節日效果位 1 的全屏 FLC 動畫（Data#523/554 + Effect#90/114）仍未做；節日音樂計數不隨自定義存檔保存（讀檔同日不恢復音樂）；節日顯示/音樂/休市依 `m_stockGroup` 與當前日期，跨地圖切換未處理。

## M0.46 節日畫面 FLC 動畫（效果位 1，Data#523/554）

- 規則（01 §4.4 / 12-audio §1.3）：節日表效果位 1 = 播放畫面，+6 為資源號（Data#FLC，440×440）、+8 為音效號（Effect# WAV，於畫面開始時播一次）；原版 `fcn_0045144f(res, 0, 40, 1, +8)` 畫在 (0,40)，期間暫時關閉合併視圖設定，播完自動繼續。
- `src/game/board.h/.cpp`：`holidayEffects()` 命中節日且 `effect & 1` 時設置待播狀態（`m_festAnimPending/m_festAnimRes/m_festAnimSfx`）；新增公開 `takeFestivalAnim(res,sfx)` 供 UI 消費；`init` 清零。
- `src/app/main.cpp`：交互模式在 `game.update` 後取走待播請求——只有 `game.animationEnabled()` 為真（交互默認開、截圖/無頭默認關）才啟動 `festAnimActive`，播放時音效 `audio.playSfx(sfx)`，按 FLC `delayMs` 與幀數計時，畫在 (0,40)；播放期間阻斷 `game.update`、鍵盤/滑鼠平移、月報/小遊戲/拉霸啟動；任意鍵、左鍵或右鍵可跳過；`--fest-flc <res>`、`--fest-flc-frame N` 為截圖測試參數（覆蓋層）。
- 驗證：構建通過；`--shot --fest-flc 523 --fest-flc-frame 10 --view 1 --sim 50` 截圖 `shot_fest_flc.png` 顯示 440×440 煙火覆蓋層 (0,40)；無頭 `--date 1999-12-31` 掃描 3000→2000-01-01（休市）、4000→01-02（節日音樂/休市聯動不變）；交互 `--skip-setup --mute --auto 1 --speed 2 --date 1999-12-31 --seed 12345` 跨越元旦時輸出 `festival flc res=523 sfx=90`（alive=True，觸發後播放）；回歸 `--sim 2500 --auto 1 --seed 12345 --log 1` p0 `node=102 cash=60000 deposit=90000 points=68`；`--day 24 --sim 8000` 送卡/音樂鏈正常。
- 未做/簡化：播放期間未真正暫時切換視窗組（只以 (0,40) 440×440 覆蓋層呈現，右側 200px 面板仍顯示）；節日畫面待播狀態不隨存檔保存（讀取節日當天的存檔不會重播）；音效固定於開始播放一次（未按原版「第 1 幀畫完後」）；小遊戲/拉霸等原版的臨時視窗行為未聯動。

## M0.47 系統面板日期設定對話框（Data#3.2）

- 規則依據：`09-ui-layout.md` §7.11（選項面板；日期設定框 Data#3.2 199×220 於 (221,130)）、`07-characters-ai-savefile.md` §6（RICH4.CFG +8 日、+9 月、+10..11 u16 年；選項「日期更改」直接改寫遊戲日期）。
- `src/app/main.cpp`：
  - `OptionsUiState` 新增 `dateOpen/dateYear/dateMonth/dateDay`；`optionsLoadConfig`/`optionsSaveConfig` 讀寫 `RICH4.CFG` 日/月/年字節（有效範圍 1998..2100）；打開選項面板時以遊戲當前日期初始化。
  - 選項面板「日期」熱區（3）改為打開 Data#3.2 對話框（221,130）：年/月數值框＋上下箭頭（年 ±1、月 1..12 循環，並夾住日期不超過當月天數）、7 列日曆格（星期日起排，星期日紅字、選中日紅框）、底部「確定／取消／今天」三按鈕；確定直接 `game->debugSetDate(y,m,d)`，今天取系統日期。
  - 對話框開啟時：Esc/右鍵先關對話框（不關整個選項面板）；點擊封閉在對話框內；選項面板渲染末尾疊加繪製對話框；新增 `--options-date` 截圖測試參數（配合 `--options-ui`）。
- 驗證：構建通過；`--shot --options-ui 1 --options-date --mute` 截圖 `shot_optdate.png`（2026 年 12 月、1 日週二起排、18 日紅框、按鈕文字）正常；`--options-save-test` 配置 72 字節寫入且日期字節 2010-01-01 正確；回歸 `--sim 2500 --auto 1 --seed 12345 --log 1` 與基準一致。
- 簡化：對話框按鈕文字「確定/取消/今天」及行為為重製推測（原版文字/行為未逐一核對）；年份可選 1998..2100（原版無上限，但農曆表僅到 2020）；未做鍵盤方向鍵操作日期框。

## M0.48 保險體系補全（理賠由保險公司出錢、保險天數計數器）

- 規則依據：`06-events-gods-places.md` §2.3（理賠條件：保險天數 +62 ≠ 0，0x80 到期日仍有效；理賠方 = 地圖上第一家類別 4（保險）上市企業，金額由企業 +0x28/+0x2c 扣除（可為負），玩家現金 +金額；住院/坐牢/出國 = 天數×2000×物價指數；命運付系統罰款 = 全額；命運冒貸 = 冒貸金額），`01-turn-and-movement.md` §3.2 第 6/10 步（保險 +62 每回合：0x80 清零；否則減 1，到 0 置 0x80），`02-property-bank-bankruptcy.md` §9.1（transfer from>100 企業付款可為負）。
- `src/game/board.cpp`：
  - 新增 `Game::insuranceClaim(pi, amount)`：保險天數為 0 直接返回（0x80 非 0 仍理賠）；找第一家 `category == 4` 企業，`transfer(100+ci, pi, amount, 1)` 進玩家現金並提示「保險期間 得到理賠金 %d 元」；找不到保險企業時保守跳過（原版會數組越界）。
  - `Game::transfer` 新增 `from > 100` 企業付款分支：+0x28/+0x2c 各減 amount（可為負）。
  - 替換 4 處直接加錢：`loseMoneyToSystem`（命運罰款：付完且未破產後全額理賠）、`addDaysHospital/addDaysPrison/addDaysTransit`（天數×2000×PI）、命運 2 冒貸（理賠 amount）。
  - `tickTurnCounters` 開頭新增保險計數：0x80 清零；>0 減 1，到 0 置 0x80（在院/獄/出國中也照常遞減，位於提前返回之前）。
- `src/game/board.h`：public 測試鉤子 `debugGiveInsurance(pi, days)`（`(現值 + days) & 0x7f`，清除 0x80）。
- `src/app/main.cpp`：新增 `--give-ins P:DAYS`（測試）與 usage 行；`--log` 玩家行新增 `ins=%d`。
- 驗證：構建通過；`--company-set 1:0:4:500 --give-ins 0:5 --debug-magic 0:10`（住院 3 天）→ p0 `cash=66000`、C1 `r28=-6000 r2c=-6000`、log 理賠 6000；`--give-ins 0:5 --fate 2`（冒貸 10000）→ `cash=70000 loan=10000`；`--fate 14`（罰款 3000）→ p0 付款後全額理賠、`cash=60000`（淨不變）；`--give-ins 0:2` 模擬計數：sim 3000→`ins=128`（0x80 到期標記）、sim 6000→`ins=0`；`--give-ins 0:5 --debug-magic 0:10` 不設 `--company-set` 也理賠（地圖 1 原有類別 4 企業）；回歸 `--sim 2500 --auto 1 --seed 12345 --log 1` p0 `node=102 cash=60000 deposit=90000 points=68`（與基準一致）。
- 未做/簡化：0x80 到期日當天理賠未用模擬跨回合驗證（依規則與代碼條件 `insuranceDays != 0`）；原版無保險企業時的越界行為改為保守跳過；旅館住宿理賠（02 §4.4，旅館未實作）未接；保險天數來源為類別 4 企業停留（已有）與測試參數。

## M0.49 旅館住宿（住宿收費、跳過回合、退房與理賠）

- 規則依據：`02-property-bank-bankruptcy.md` §3.4/§4.3（旅館收費 = `fee[level]×PI×住宿天數`（擲骰子 1 種，1..4 天，`tmp_state` 翻倍）；旅館不觸發免費/嫁禍卡；付款後付款人仍存活且遊戲未結束時：敵意 `+20×天數×PI` 記向地主、清住宿/坐牢/住院、住宿天數 = 天數−1（0 寫 0x80）、累計缺席天數、保險理賠 `2000×天數×PI`、角色移進旅館）、`01-turn-and-movement.md` §3.2（旅館計數器每回合遞減，到 0 置 0x80，0x80 下回合清零並走出）、`06-events-gods-places.md` §2.4（入院/入獄/出國清舊狀態）、`02` §3.7（過路費敵意參數為 `updateHostility(payer, owner, ...)`）。
- `src/game/board.h`：`PlayerState` 新增 `int hotelDays = 0;`（0 無、>0 剩餘回合、0x80 = 本回合從旅館走出）；新增測試鉤子 `void debugHotelStay(int pi, int days);`。
- `src/game/board.cpp`：
  - `tickTurnCounters`：任何住院/坐牢/住宿為 0x80 時返回 true（`doorReady`）；保險計數後加入住宿計數（`if (p.hotelDays > 0) { --p.hotelDays; if (p.hotelDays == 0) p.hotelDays = 0x80; }`）；任一住院/坐牢/住宿/出國 >0 返回 false（跳過本回合）。
  - `update()` Idle（L1054）：`hotelDays > 0` 玩家若 `doorReady` 且 `hotelDays == 0x80` 則 `startDoorExit(p)`，否則 `skipAbsentTurn(p)`（訊息「在旅館休息（剩 N 回合）」N=(hotelDays&0x7f)+1）；`m_doorExit` 走出醫院/監獄/旅館門口格後若 `hotelDays == 0x80` 清零並於同一回合繼續 Idle；`sentBack` 判定的失能包含 `hotelDays > 0 && hotelDays != 0x80`。
  - `settleFacility`：他人旅館（type 1）住宿天數由 `wheelResult(1)` 決定，費用 `fee[level]×PI×天數`（`tmpState & 0xF0` 仍 ×2）；`f.type != 1` 才走 `tryMianFei`/`tryJiaHuo`；付款（`transfer(payer, owner, fee, 0)`）後若付款人 `active && !m_gameOver`：`updateHostility(payer, owner, 20×天數×PI)`、清 `hotelDays/hospitalDays/prisonDays/transitDays`、`hotelDays = 天數-1`（0 記 0x80）、`monthBadDays += 天數`、`insuranceClaim(payer, 2000×天數×PI)`、`p.x=f.x, p.y=f.y` 並重置行走幀，提示「<地名>\n休息 N 天，费用 F 元」。
  - `settleLand` 過路費敵意方向改為 `updateHostility(payer, owner, toll/100)`（原 `(owner, payer)` 寫反）。
  - 其他失能判定（睡眠/夢遊/交換、定時炸彈轉移、新聞與外星車輛過濾、魔法屋空閒、地主免收過路費兩處、AI 放道具、AI 擲骰前、`requestRoll`）補 `hotelDays > 0`；`addDaysHospital/addDaysPrison/addDaysTransit` 的 else 分支清 `hotelDays = 0`。
  - `debugHotelStay(pi, days)`：找第一家 `type==1 && level>=1` 設施（沒有就把設施 1 改成 1 級旅館），找其路節點（`typeAndIdx == 4000+fi`），設 `node/x/y/hotelDays`（days−1 或 0x80）並清住院/坐牢/出國。
  - 存檔 `R4SV0001` 的 TRD1 塊後追加可選 `HOT1` 塊（4×int32 `hotelDays`）；讀檔解析 TRD1 後可選解析 `HOT1`（舊檔缺省 0）。
- `src/app/main.cpp`：新增 `--give-hotel P:DAYS`（測試）與 usage 行；`--log` 玩家行新增 `hotel=%d`。
- 驗證：構建通過；`--skip-setup --auto 1 --seed 12345 --sim N --give-hotel 0:3 --shot build/shot_hotel_t.png --log`：sim 30 出現「阿土伯 在旅館休息（剩 2 回合）」且 p0 `hotel=1`；sim 1200 出現「剩 1 回合」且 `hotel=128`(0x80)；sim 4000 p0 `hotel=0`、node 85→90 並繼續行動（日誌「天使 附身 阿土伯」）；`--skip-setup --sim 0 --seed 12345 --own-fac 1:2:1:1 --give-ins 0:5 --settle-fac 1 --log`：p0 `cash=61600`（60000−400 費用+2000 理賠）、`hotel=128`、`ins=5`、`host=0,20,0,0`、日誌「保險期間 得到理賠金 2000 元」「花蓮市」「休息 1 天，费用 400 元」；`--give-hotel 0:3 --save-test build/hotel.sav` 後 `--load-test build/hotel.sav` 回讀 `hotel=2`；`--load-test build/ai.sav`（舊檔無 HOT1）成功且 `hotel=0`；回歸 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log` p0 `node=102 cash=60000 deposit=90000 points=68` 與基準一致。
- 未做/簡化：`--settle-fac` 直接呼叫 `settleFacility` 不改變角色路節點（僅測試產物）；旅館退房沿用 M0.38 的醫院/監獄門口格 `startDoorExit` 流程；住宿期間玩家在旅館座標顯示（同 M0.38 醫院/監獄處理）。

## M0.50 界面音效规范化（悬停/点击/确定/取消/错误）

- 规则依据：`12-audio.md` §2.2 界面表（UI[0..4] = Effect 0 悬停 / 1 点击 / 2 YES·确定 / 4 NO·取消 / 3 错误）与 §2.5 画面音效表。
- `src/app/main.cpp`：
  - 新增 `uiSfx(id)` lambda（`--mute` 时不发声）与 `askBtnHover` 状态；键盘 `Space/Enter`（掷骰/GO）播 1，回答框 `y/n` 播 2/4 并保留 `noDismissUntil` 150ms。
  - 鼠标左键全局点击改为 `uiSfx(1)`（工具列各图标、存档/读档/地图/查询/交易/AI/道具/卡片/股市、小地图旋转钮、日历日月切换、帮助窗口点击均由此获得点击音）；帮助窗口点击不再沉默。
  - 通用是/否回答框（含保释）点击 YES/NO 分别播 2/4；右键关闭存档/帮助/地图/AI/交易/查询面板、取消选点与 NO 回答播 4；选项面板日期对话框右键关闭播 4，其余取消走 `optionsUiCancel` 内部音效。
  - AI 设置面板（M0.33）：鼠标悬停命中变化播 0、各按钮点击播 1、确定 2、取消 4（原实现误用 0）。
  - 存读档：槽位读取/保存成功播 2、失败播 3；股市买入涨停/当日额度为 0、卖出跌停/无持股提示播 3（错误）。
  - 悬停：工具列换格播 0（原有）；新增选项面板/AI 设置面板命中变化播 0；通用是/否按钮悬停由 `askBtnHover` 播 0。
  - 移除日历切换、小地图旋转钮、工具列「說明/系統/托管」打开处误用的悬停音 0（这些点击已由全局 `uiSfx(1)` 覆盖）。
- 验证：构建通过；`--audio-test` → `audio: device=1 effect=99/115 voice=1374/1374`、`music: bg=1 theme=2`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --mute --log` p0 `node=102 cash=60000 deposit=90000 points=68`（与基准一致）；交互冒烟 `--skip-setup --mute` 与 `--skip-setup`（音频开启）4 秒存活均 alive。
- 未做/简化：交易/查询/股市/商店/ATM/乐透/拍卖等面板内按钮的命中悬停音（0）与确定/取消分类音尚未逐一接入（这些面板点击已有全局 1）；月结报告与 `#NNNN` 自动语音保持原状。

## M0.51 人类免费卡/嫁祸卡询问（04-cards.md §2.6）

- 规则依据：`04-cards.md` §2.6（免费卡 20 人类是/否询问，电脑 `fee>cash || (rand%3000+3000)*PI<fee`；嫁祸卡 19 人类候选=所有仍在游戏其他玩家（含施害者本人），单候选是/否、多候选列表选择，电脑 mode0/1/2 判定；电脑目标=敌意严格最高且 >0（平手取编号小者），全为 0 时从仍在游戏且不在饭店/消失/牢/院的玩家里随机）；设施类型 1（旅馆）按 §4.3 不触发免费/嫁祸卡；触发条件 `fee >= 2000*PI || fee > 现金+存款`。
- `src/game/board.h`：`AskKind` 增 `PassiveFree, PassiveJiaHuo, PassiveJiaHuoPick`；新增 `chooseJiaHuoTarget(int k)` 与 `jiaHuoCandidates()`；私有声明 `beginPassiveFree/beginJiaHuoPrompt/answerPassiveFree/finishPassivePrompt/passivePaySite/payLandToll/payFacilityFee`；挂起字段 `m_pendActive/m_pendSite(1 土地/2 设施)/m_pendIdx/m_pendOwner/m_pendFee/m_pendStayDays/m_pendMode/m_pendCandidates`。
- `src/game/board.cpp`：`answer()` 顶部接入 PassiveFree（`answerPassiveFree(yes)`：用卡→扣卡免付；不用→若持嫁祸卡且候选非空则进入嫁祸询问，否则照付）、PassiveJiaHuo（是/否→`chooseJiaHuoTarget`）、PassiveJiaHuoPick（仅否有效）；`tryJiaHuo` 电脑选人改为敌意严格最高/随机池（排除留宿/住院/坐牢/出国）；`settleLand` 过路费段：人类先免费卡询问→再嫁祸卡询问，电脑保留原同步判定，最后 `payLandToll`；`settleFacility` 他主收费段：`f.type != 1 && bigFee` 时人类先免费卡询问→再嫁祸卡询问，电脑保留原判定，最后 `payFacilityFee`（旅馆住宿后续逻辑迁入该函数复用）；`payLandToll/payFacilityFee` 负责 `transfer/updateHostility/费用记录/音效/讯息/旅馆入住`。
- `src/app/main.cpp`：多候选嫁祸列表（自绘深色金边面板，候选行 `1. 角色名`，y=146+30k，位置命中 `(146±15)/30` 对应鼠标/悬停 700+k）；键盘数字 1..9 选择、右键/Esc/NO 取消；`--drive` 的 `--answer` 支持用 `;` 串联多步（如 `n;2` = 免费卡否→嫁祸列表选第 2 个），PassiveFree/PassiveJiaHuo 用 `y/n`。
- 验证：构建通过。`--skip-setup --sim 40 --seed 12345 --own-land 1:2:5 --cards 19,20 --settle-land 1 --drive --answer y|n|n;2|n;n --log --shot ...`：y→「使用了免費卡」、p0 `cards=1` 未扣款；n;n→扣 30000 给地主、`cards=2` 保留；n;2→「對钱夫人使用了嫁禍卡」、钱夫人付 30000、p0 `cards=1`；`--own-fac 1:2:3:2 --cards 19 --settle-fac 1 --answer 2`→嫁祸成立、p0 不付、地主入账；`--own-fac 1:2:3:1 --cards 20 --settle-fac 1 --answer y`→旅馆不询问、正常扣费入住、卡保留；单候选分支：`--players 2 --cards 19 --settle-land 1 --drive --answer y` → 「阿土伯 對孙小美使用了嫁禍卡」、孙小美付 30000（现金 45000/存款 105000）、p0 `cards=0` 未扣款；`--players 2` 可正常无头运行（此前看似卡死是因为缺少 `--shot` 时进入交互窗口）。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --mute --log`：p0 `node=102 cash=60000 deposit=90000 points=68` 与基准一致。
- 未做/简化：现金/存款不足时的 bankrupt 与嫁祸组合路径无专门测试；多候选列表为自绘近似面板（原版列表窗口未还原）；`--answer` 串联仅用于 `--drive` 测试。

## M0.52 神明落地效果补全（06-map.md §5.5）

- 规则依据：`06-map.md` 第 447–469 行。天使：设施空地（level=0）不生效并提示；设施已建时免费加盖（不检查是谁的）。恶魔：拆除一层；对已建土地/设施原地主附加 `30 × 物价指数` 敌意。土地公：无条件改地主为自己；若原已有主，对原地主附加 `地价 × 物价指数 × (等级+2) / 5` 敌意。原版在停留他人旅馆期间不触发土地公（前提不成立）；礼物/恶犬/大富豪跑马灯仍为简化。
- `src/game/board.h`：新增 `bool freeUpgradeAtNode(int pi);`、`void damageOneLevelAtNode(uint32_t ref);`；`debugSettleLand/debugSettleFacility` 改为 `debugStandOnRef()` 站到节点后走 `resolveLanding()`（经由完整落地流程含 `applyLandingGod`）；新增内联 `debugStandOnRef(uint32_t ref)`。
- `src/game/board.cpp`：重写 `applyLandingGod`（跳过 `!active` 与住宿/住院/坐牢/出国中的玩家；仅处理 godId 9/10/12）：天使调 `freeUpgradeAtNode`（失败→「天使显灵\n\n空地无法加盖！」）；恶魔按已建判定、`updateHostility(owner-1, pi, 30LL*PI)` 后 `damageOneLevelAtNode(ref)`；土地公先 `updateHostility(owner-1, pi, price*PI*(level+2)/5)` 后夺地。新增 `freeUpgradeAtNode`（土地 level 上限 5，设施类型上限 `{1,5,5,1,5}`，不改设施类型）与 `damageOneLevelAtNode`（连锁清零 level/isChain，普通减 1，设施减 1 且归零时 type=0；使住在该设施且 hotelDays>0 的玩家 `hotelDays=0x80` 赶客）；`magicDemolishAtNode` 设施分支改调 `damageOneLevelAtNode`；`settleLand/settleFacility` 无主分支顶部 `if (p.godId == 12) return;`（土地公无主直接拿走，不弹购买询问）。
- 验证：`--skip-setup --seed 12345 --mute --shot build/t_*.png --log` 全通过：天使他人土地 l1→l2 且付过路费 1200；天使设施 l0 不变且提示；设施 l2→l3；设施上限/土地 l5 不变；恶魔土地 l2→l1 且地主 host=30；恶魔设施 l2→l1 host[0]=30；土地公他人土地 l2→owner p0 host[0]=2000（2500×4/5）；土地公设施 l2→owner p0 host[0]=3200（4000×4/5）；无主土地土地公直接拿走（不弹购买框）；土地公在他人旅馆住宿 p0 `hotel=128`（0x80）且设施未被夺。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --mute --shot build/t_reg.png --log`：p0 `node=102 cash=60000 deposit=90000 points=68 god=0`、2026-12-19，与基准一致。
- 未做/简化：`applyLandingGod` 只在 settled 时调用一次且不回放原版落地动画/音效；`--settle-land/--settle-fac` 测试现在会站到节点并执行真实落地流程，若该节点是事件格/卡片格等不会触发事件，仅结算＋神明落地。

## M0.53 神明地图物件规则修正（06-events-gods-places.md §5.2/§5.6）

- 规则依据：`06-events-gods-places.md` 第 380–500 行。开局放置 1,3,5,7,9,11,13,14 各一个；1..12 被移除时在远处随机节点放出同对的另一个（1↔2、3↔4、5↔6、7↔8、9↔10、11↔12），每对「地图上或附身」恰有一个；13/14 被移除不轮换，改为每月 1 日整体重放到随机节点（无论是否已被拾取）；离开时只有类型 5/6/7/8/15 说台词，玩家在旅馆/消失/坐牢/住院时静默移除；恶犬（11）先自行移除并在远处放出土地公（12），步行者住院 3 天，骑车/开车只播放动画不受伤；礼物（13）给随机道具，道具池为空时不拾取；机器娃娃（1）可清除沿途任意对象（含神明，不轮换），因此对象列表缺某神明属正常。
- `src/game/board.cpp`：`resetMonthlyObjects()` 只移除未附身的 13/14 并各自 `spawnGodObject(13,0)`/`spawnGodObject(14,0)`，不再每月重放 1..12；`tickGods()` 调 `detachGod` 的静默条件加入 `p.hotelDays > 0`；`detachGod()` 仅 `gid==5||6||7||8||15` 才 say 离开台词；`handleGodArrival` 恶犬分支对车辆不再 `continue`，一律 `removeObjectAt(i,false)` + `spawnGodObject(12,p.node)`，仅步行时 `destroyVehicle` + `addDaysHospital(pi,3)` + say；礼物分支先按 `m_toolPool` 建立道具池，`if (pool.empty()) continue;`（不移除不提示），非空才移除并 `receiveTool`。
- 验证（`--skip-setup --seed 12345 --mute --shot build/t_*.png --log`）：月度重放 `--auto 1 --sim 6000 --date 2026-12-31` → 日期 2027-01-03，objects 含 1/3/5/9/11/14 各一次、13 在 26、14 在 70，无重复；带附身 `--auto 1 --sim 2200 --date 2026-12-31 --give-god 1` → 2027-01-01，p0 `god=1 godDays=6`，附身的 1 不重置，13@67、14@44 重放；步行恶犬 `--sim 200 --stand 2 --obj 11:34 --drive` → 「被惡犬咬傷！阿土伯 住院 3 天」、`node=99 hosp=3`、12 在 47 且 11@34 移除；车辆过恶犬 `--sim 240 --stand 2 --obj 11:34 --tools 5 --usetool 5 --drive` → `hosp=0`，11@34 移除、12@102（被驱赶），礼物非空池正常拾取（「禮物：獲得汽车」）；回归 `--auto 1 --sim 2500`：p0 `node=102 cash=60000 deposit=90000 points=68`、2026-12-19，与基准一致。
- 未做/简化：空道具池礼物分支尚无自动化覆盖（验证方式：存档中 `m_toolPool` 全 0 后踩 13 节点）；恶犬动画（Data#532/552）M0.79 已接入；机器娃娃清除对象不轮换已符合规则。

## M0.54 人类交易挂牌价输入（02-property-bank-bankruptcy.md §11.3）

- 规则依据：`02-property-bank-bankruptcy.md` §11.3（人类挂牌价自行输入「請輸入欲拍賣的價格（市價：%d元）」，无上下限检查）。
- `src/app/main.cpp`：`TradeUiState` 新增 `priceOpen/priceKind/priceItem/priceShares/priceMarket/priceBuf`；人类点击自己未上架的挂牌条目不再按市价直接挂牌，而是弹出价格输入对话框（默认填入市价）；数字键输入、Backspace 退格、`c`/Delete 清零、Enter 确认（`priceBuf>0` 时调用 `tradeAdd`；为 0 时只播放错误音）、Esc/右键取消；`rrenderTradeUi` 用 Data#517.5 消息框绘制「請輸入欲拍賣的價格」「（市價：%d元）」、输入值与「Enter 確定  右鍵取消」；价格输入期间忽略列表点击；新增 `--trade-price <n>` 仅用于 shot 截图驱动该对话框。
- 验证：构建通过（r4tool.exe + rich4.exe）；截图 `build/shot_trade_price.png` 显示对话框正确；`--trade-add 0:3:1:4567:0 --trade-buy 1:0:0` 成交，p0 deposit 90000→94567、p1 cash 75000→70433（任意高于市价的挂牌价生效）；`--trade-add 0:3:1:4567:0 --trade-add 0:4:1:99:0`（未持有卡片）分别返回 slot 0/-1、exit 0；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500`：p0 `node=102 cash=60000 deposit=90000 points=68`。
- 简化/未做：人类挂牌价输入仅限自己页签（符合规则）；购买仍按卖家挂牌价结算；价格输入时的原版行内光标动画未还原。

## M0.55 小游戏补完：企鹅原版算法与礼物接物框（13-mini-games.md）

- 规则/参考：`13-mini-games.md` 与只读参考 `rich4-renew-app-main/game/src/ui/screens/mini-logic.ts`（`penguinAim`/`penguinStep`/`penguinUpdate`/`penguinTimeUp`、`giftPlayerBox`）。
- `src/game/minigame.h`/`minigame.cpp`：
  - 企鹅新增 `enum PMode { PIdle=0, PBomb=1, PWalk=2, PDig=3, PHappy=4, PSad=5, PFlat=6 }` 与 16.16 固定点字段 `m_pPx/m_pPy/m_pNx/m_pNy/m_pSx/m_pSy/m_pTx/m_pTy/m_pDetour`、动画 `m_pAnim`（低 4 位帧、4..7 朝向、8..11 升起物品帧）、`m_pEnd/m_pFound/m_pPopKind/m_pPopX/m_pPopY/m_pScoreShown`，以及绘制缓存 `m_pDrawRes/Frame/X/Y/Col/Row`、`m_pRiseRes/Frame/X/Y`。
  - 新函数 `penguinAim(c,r)`（`fcn_0041211c`）、`penguinStep()`（`fcn_00412287`：主轴整格侧移绕行 + 最近可走邻格兜底）、`penguinUpdate()`（`fcn_004124c8`：行走 Panel#82 帧 `dir*4+k` 每 4 tick 完成一格，`dir = dc>0 ? 3-dr : dc==0 ? (dr>0?1:5) : (dr+7)&7`；挖掘 Panel#83 帧 `朝向*4+k`、k==2 落洞、k==3 判宝物；宝物升起 Panel#(85+kind) 帧 0..5；炸弹模式 Panel#80 帧 1/2 15 tick；开心 Panel#84 8 帧×4、难过 Panel#85 6 帧×4、平淡 15 tick）、`penguinTimeUp()`（按分数 <40 难过 / >55 开心 / 其余平淡）；点击改为 aim→step→PWalk；删除旧 BFS/`m_path`/`m_pState`/`m_endKind` 等。
  - 礼物：`giftPlayerBox(int&,int&,int&,int&)` 去掉 Assets 参数，改用缓存的 `m_bodyFrames`/`m_bodyRes` 帧矩形（`BodyBox{ax,ay,w,h}`），`start()` 重置；`tickGift()` 在下落前用当前朝向/帧计算接物框并判定；接住炸弹（type 4）只设 `m_exploding=true`，爆炸 8 tick 后进入结果；普通接住直接累加分数与 `m_giftCount++`。
  - `tick()` 删除原 `StEndAnim` 分支；企鹅先 `--m_remaining` 到 0 调 `penguinTimeUp()` 再 update，`m_pEnd==1` → `StResult(m_resultTicks=20)`；`loopSfx()` 企鹅：PWalk→11、PHappy→13、PSad→14；`render()` 大分数显示条件为 `m_stage==StResult || (m_stage==StPlay && kind==6 && m_pScoreShown)`。
- `src/app/main.cpp`：新增 `--minigame-click "tick,x,y;tick,x,y"` 参数与 headless 小游戏循环内每 tick 前的点击派发（`mgDoClicks`），usage 行同步。
- 验证（构建通过：r4tool.exe、rich4.exe、copied SDL2.dll SDL3.dll libiconv-2.dll）：
  - `--skip-setup --sim 0 --minigame 6 --minigame-skip --minigame-ticks 10 --shot build/mg6_new10.png` → `stage=2 score=0 ticks=10 remaining=140 pstate=0 col=2 row=6`。
  - `--minigame-ticks 160` → `stage=2 score=0 remaining=0 pstate=5`（时间到难过动画）。
  - `--minigame-click "0,416,273"`（格 (4,6)）`--minigame-ticks 9` → `pstate=3 col=4 row=6`（8 tick 走到后开始挖）；`--minigame-ticks 15` → `pstate=0 col=4 row=6`。
  - 多点点击 `0,320,273;20,368,249;40,272,297;60,272,249;80,224,273;100,368,297;120,464,249;140,464,297` `--minigame-ticks 160` → `stage=4 score=18 remaining=3 pstate=1 col=5 row=6`（挖到宝物并进入炸弹模式）。
  - `--minigame 8 --minigame-skip --mouse-x 500 --minigame-ticks 120 --shot build/mg8_new120.png` → `stage=2 score=1 remaining=240 items=5`（接物判定不再依赖 `render` 缓存帧）。
  - 截图 `build/mg6_new10.png`、`build/mg6_walk9.png`、`build/mg6_dig15.png`、`build/mg8_new120.png` 确认无渲染回归；全量回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` 待本轮最终确认。
- 未做/简化：礼物财神状态机仍为简化 6 步；交互模式下 E=6/7/8 人类落点触发真小游戏的完整流程未截图验证；联机/捣乱通信不在本作范围。

## M0.56 礼物小游戏原版状态机（13-mini-games.md §4，完成）
- `src/game/minigame.h`/`minigame.cpp`：重写喜从天降（E=8）逻辑——掉落物 `Drop{w:kind|帧<<4|漂移<<8}`（5 种：宝箱 10%/24/10、钱袋 15%/18/5、元宝 30%/15/3、铜钱 45%/12/1、炸弹 15 分结束；y=100/v=-16，y<130 时 v+2 上限 16，y>380 移除；透视 `f=(y-130)/250`、漂移、缩放 `0.5+f/2`、8 帧）；财神 Panel#93（`(x,126)`，每 tick 12px，状态 0 右/4 左，2/3 转身 5 tick，每 6 tick 一轮在 `rnd(5)` 步丢物，过中线 1/4 概率掉头、110/530 必掉头，结束固定面朝前第 9 帧）；小鬼 Panel#94 `(x,125)` 12 帧（远离半场巡逻时 30% 概率出现在另半场，第 8 帧丢炸弹播 #22、循环音 #24）；玩家 `m_playerX=320` 跟 `mouseX`（|Δ|>8 走 10px/tick，帧 `(dir-1)*N+5+pf`），接物框取当前帧矩形；炸弹停 #24、播 #15、Data#526 爆炸 8 帧画 `(x-55,295)`、姿势 4、8 帧播完才结算；时间 360 tick 到 0 后掉落继续落地，清空且无爆炸时 `m_giftEnd=2` → 姿势 <40→1/<50→2/<60→0/否则 3 → 结算 40 tick；HUD 时钟 `(t>>1)` 数字帧画在 49/69/94 + 固定 `#79.0` @114（企鹅/气球共用 `drawClock`）。
- 验证：无移动 `--mouse-x 320`：t=30 rem=330 items=6 → t=360 rem=0 items=6 → t=370 items=5 → t=380 items=2 → t=400 stage=4 → t=429 stage=5；`--mouse-x 500`：t=100 stage=2 score=4 → t=110 stage=4（约 t=101 接炸弹，8 帧爆炸后结算）→ t=149 stage=5；截图 `build/mg8_x120.png`、`build/mg8_x370.png`、`build/mg8_t30.png` 确认小鬼/财神/掉落/时钟显示正常。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 node=102 cash=60000 deposit=90000 points=68 正常。构建通过。
- 未做/简化：交互模式下 E=6/7/8 人类落点触发真小游戏的完整流程仍未截图验证；联机/捣乱通信不在本作范围。

## M0.57 快捷鍵表与按键重映射（Data#3.1，07 §6）
- 规则依据：`07-characters-ai-savefile.md` §6（RICH4.CFG 72 字节，+16..+71 为 28 项 {vk, mod(0x11=Ctrl)}；默认表见原版 `default_hotkeys`）与 `09-ui-layout.md` §7.11（系统面板「快捷鍵」格 Data#3.1 @(156,72)）。
- `src/app/main.cpp`：
  - `kHotkeyCount=28`、`kHotkeyDefault[28][2]`（↑→↓← Enter Esc Tab Tab Y N Space D W X C E F M , . A V S L H PgUp PgDn Ctrl+Q）与 `kHotkeyNames[28]`；`OptionsUiState` 增 `hotkeys[28][2]`、`hkBackup[28][2]`、`hkOpen/hkListen/hkSel`；`optionsDefaults` 重置默认，`optionsLoadConfig`/`optionsSaveConfig` 读写 RICH4.CFG +16..+71。
  - 按键名与派发：`hotkeySymToVk`（字母/数字/F1..F12/方向/Enter/Esc/Tab/Space/PgUp/PgDn/,/.）→ `hotkeyAction(vk+Ctrl)`；`hotkeyKeyName`、`hotkeyVkToScancode`、`hotkeyHeld`（相机平移轮询）。
  - `renderHotkeyDialog`：Data#3.1 @(156,72) 底图，左侧 15 行（动作 0..14）、右侧 13 行（15..27），行 y=24+16r，选中/监听高亮，底部 確定/取消/預設 三键与监听提示；`renderOptionsUi` 末尾绘制；`optionsUiClick` 接入表格点击/监听、確定保存、取消恢复备份、預設恢复默认。
  - 键盘：`hotkeyAction` 统一派发——0..3 游标（平移相机/帮助/查询）、4/10 確定/前進→掷骰、8/9 YES/NO 回答、6/7 切换视窗组、11 骰子数、12 股市、13 交易、14 卡片、15 道具、16 查询、17 地图、18/19 旋转、20 托管(AI)、21 系统、22/23 读/存档、24 说明、27 退出；帮助/查询/系统面板内也用重映射键；`hkListen` 时捕获新键（Esc 取消监听，忽略纯修饰键，Ctrl+键 记录 mod=0x11）。
  - 选项面板「快捷鍵」格（原提示文字）改为打开 Data#3.1 表格。
  - 测试参数：`--options-hotkeys`、`--hotkey-sel N`（配合截图显示选中/监听状态）、`--hotkey-save-test I:VK[:MOD]`、`--hotkey-lookup VK[:MOD]`（`%i` 支持 0x 十六进制）。
- 验证：构建通过（r4tool.exe + rich4.exe）；`--options-ui --options-hotkeys --hotkey-sel 4 --shot build/shot_hotkeys.png` 截图正常，`options: speed=1 anim=1 music=4 sfx=4 autosave=1 view=1`；`--hotkey-save-test 4:0x4B:0` → `hotkey save-test idx=4 vk=75 mod=0 saved-vk=75 saved-mod=0`，`--hotkey-lookup 0x4B:0` → `action=4 name=確定`，`0x0D:0` → `action=-1`；恢复 `--hotkey-save-test 4:0x0D:0` 后 `0x0D:0` → `action=4 name=確定`，`0x51:0x11` → `action=27 name=結束`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot build/shot_cal_v2m.png --log` p0 `node=102 cash=60000 deposit=90000 points=68`、date 2026-12-19。
- 未做/简化：只覆盖现有热键对应功能（如地图旋转仅改视角 rot；「切換選項」与「切換視窗組」都切 viewGroup）；未做重复键冲突提示（同键按表中先出现者生效）；热键表 UI 为文本/自绘表格与按钮（未使用原版每格背景帧）；测试仅覆盖保存/读回/查询与截图，交互按键路径未在无头环境逐一自动化。

## M0.58 语音自动播放（`#NNNN` 前缀，12-audio.md §3）
- `src/game/board.h`：`takeVoiceId()` 取走待播语音号、`extendMessage(seconds)` 语音期间暂停消息倒计时、`setMapIndex(g)`；新增私有 `m_voicePending/m_voiceHint/m_mapIndex`。
- `src/game/board.cpp`：`say()` 与 `postMessage()` 解析开头 `#NNNN`（跳过 5 字符再显示/记录），设置待播语音号；`applyNews(t)` 用 `m_voiceHint = 149+t`（新闻 n → Speaking#(149+n)），`resolveFate()` 用 `t<=32 ? 185+t : 218+4*map+(t-33)`，函数内 `VoiceGuard` 作用域恢复；`say` 仍记录去掉前缀后的正文到日志。
- `src/app/main.cpp`：三处 `game.init()` 后 `game.setMapIndex(gmap)`；无头模拟循环每帧输出 `voice N`；交互循环每帧取走语音号并 `audio.playVoice(vid)`（`--mute` 不播），`audio.voiceBusy() && messageLeft()>0` 时 `game.extendMessage(1/60)` 保持讯息直到语音播完；键盘/鼠标 dismissMessage 前 `audio.stopVoice()`（原版点一下同时结束等待）。
- 测试参数：`--voice-say <text>`（发出的字符串带 `#NNNN` 前缀时解析并输出语音号；测试用）。
- 验证：构建通过；`--skip-setup --sim 5 --seed 12345 --voice-say "#0042測試語音" --shot build/shot_v58_say.png --log` → `voice 42` 且日志正文 `測試語音`（前缀已剥离）；`--news 5` → `voice 154`；`--gmap 1 --fate 35` → `voice 224`；`--fate 3` → `voice 188`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --mute --shot build/shot_reg_m58.png --log` p0 `char=4 node=102 cash=60000 deposit=90000`（与既有基线一致）。
- 简化/未做：新闻/命运沿用现有简体讯息文本（未替换为原版 Big5 全文）；其余带语音号的台词（道具/卡片/事件/拍卖/银行/月结已有部分）尚未接入 `#NNNN` 前缀；不处理语音号越界/缺失（playVoice 无资源时静默）；无头模式仅打印语音号。

## M0.59 角色反应台词（对话气泡，15-reactions.md §0–3）
- 新增 `src/game/lines.h`（`scripts/gen_lines.ps1` 由只读参考 `lines.ts`/`voices.ts` 生成）：12 角色 × 27 事件 / 26 道具 / 90 卡片台词与语音号，`kLineChars=12`。
- `src/game/board.h/.cpp`：`Game::Reaction` 队列（`sayReaction/pollReaction/endReaction/reactionActive`，消失/冬眠/梦游静默、同句不连说、每条 1000ms 起并等语音播完）；`cardReaction(speaker, cardId, mode, face)` 按 `card[ch][mode*30+id-1]` 查表。
- 卡片台词接入：2 均貧、3 購地、4/5 換地/換屋（等级条件）、6 轉向、8 拍賣、11 怪獸、12 拆除、13 搶奪、14 停留、16 夢遊（event[21]）、17 陷害、18 復仇、26 查稅、29 同盟、30 烏龜；修改 `applyCardEffect`/`applyCardTarget`/`useCardSlot` 对应分支。
- `src/app/main.cpp`：`renderReactionUi`（Data#517.6 对话云锚点 (220,130)、`Map#(27+char)` 表情帧 (face+1) 于 (170,130)、16px 0x101010 左对齐 x=200 垂直居中 y=130、`@NN` → Data#519 图标）；`renderFrame` 末尾叠加；交互循环 `pollReaction` 并按 `reactionActive()` 暂停 `game.update`，`msLeft<=0 && !audio.voiceBusy()` 时结束；按键/点击跳过语音；`--reaction-test P:FACE[:TEXT]` 测试参数；无头截图前取一条队列。
- 验证：构建通过；`--reaction-test 0:2:這個地段不錯喔！` / `1:0:@03` 截图（对话云+头像+图标+文字）；`--cards 2 --usecard 2 --pick 32770 --shot build/shot_reaction_card.png` 触发“加減補助啦～”；回归 `--seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68`、date 2026-12-19；交互存活 smoke 通过。
- 未做/简化：事件/道具/新闻台词表已生成但未逐一接入；部分卡片条件略简；`@NN` 仅处理 2 位数字图标；无头模拟不播放反应（队列上限 64）。

## M0.60 事件/道具/付款反应台词（15-reactions.md §3）
- `src/game/board.h`：新增 `eventReactionLine(pi, face, idx)`、`toolReactionLine(pi, face, idx)`、`payMoneyReactions(payer, owner, amount)`；沿用 M0.59 的 `sayReaction` 队列（无头/静默规则不变）。
- `src/game/board.cpp`：
  - `eventReactionLine`（2301）：按 `kEventLines[role][idx]`/`kEventVoice` 入队；`toolReactionLine`（2309）同表；`payMoneyReactions`（2317）：付款方 face1 event[18]、face2 event[9..11]、收款方 face3 event[6..8]。
  - 接入点：企业停留收费 1659；坏神附身 3735（face2 event[22]）、坏神离身 3822（event[23]）；路障拦下/踩地雷/捡到定时炸弹 4067/4074/4083（event[14]/[15]/[16]）；新闻 5/15/19/21（地主 face2 event[3..4]）；命运 0（face2 event[3..4]）、10/11（face2 event[3]）、32（face2 event[3]）、33–36 逃过（face0 event[0]）；免收过路费/设施费 6511/6641（face3 event[13]）；破产 6783（face2 event[25]）；`skipAbsentTurn` 坐牢/住院每回合 50% 概率入队 event[19]/[20]（face2）。
- 验证：构建通过；`--skip-setup --sim 0 --seed 12345 --own-land 1:2:1 --settle-land 1 --shot build/shot_r_toll.png` → 阿土伯「哇~真歹命！」（event 9–11，现金 60000→58800）；`--give-god 15 --settle-land 1` → 先入队坏神 event[22]「啊！悽慘落魄~」再入队免收 [13]（现金不变）；`--own-land 1:1:2 --news 5` 与 `--fate 0 --event 3` → 「捺會按呢？？」；`--fate 33 --event 3 --sim 300 --drive` → 钱夫人「冤枉啊！」（监狱跳过 event[19]）；`--tools 2 --usetool 2 --pick 86 --drive --sim 60..150` 未触发路障反应（未直接验证）。
- 已知简化/未做：部分台词分支（good god 附身、道具使用/放置、银行/商店/月结/拍卖等）未接入；新闻 15/19/21 与命运部分分支的索引依据 `15-reactions.md` §3.4 表；事件台词语音号随入队播放（交互模式经 `pollReaction` 返回语音号）。

## M0.61 住院/坐牢/出国入场台词（15-reactions.md §3.4 / 11 §6，原版 `fcn_0044f2c2`）
- `src/game/board.h`：新增 `admitReactionLine(int pi, int days)`。
- `src/game/board.cpp`：按参考 asm `fcn_0044f2c2` 实现：天数 ≤3 → `event[5]`（表情 2）；4..6 → `event[3]` 或 `event[4]`（`nextRandom() & 1`）；>6 → `event[3]`；天数 0 不说话。
- 接入：`addDaysHospital` 新入院（`hospitalDays` 原为 0 时）→ 入场台词 + `event[20]`；`addDaysPrison` 新入狱（`prisonDays` 原为 0 时）→ 入场台词 + `event[19]`；`addDaysTransit` 新出国/外星人 → 入场台词；已在监狱/医院再加天数不重复播（同原版 `test dh,dh; jne skip`）。
- 验证：构建通过；`--skip-setup --sim 0 --seed 12345 --fate 33 --shot build/shot_adm_prison.png` → 阿土伯「嘸蝦米！」（`event[5]`，3 天）；`--fate 7`（外星人绑架 3 天）入场台词入队；`--give-god 15 --fate 12` 队列先坏神 `event[22]` 后入院台词；回归 `--auto 1 --seed 12345 --sim 2500` p0 `char=4 node=102 cash=60000 deposit=90000`、date 2026-12-19（基线不变）。4..6 天 / >6 天分支按 asm 实现，截图未直接单独取到（被前置反应/消息框遮挡），已记入待办。
- 简化/未做：原版入院动画（推床/牢房/飞机 FLC）仍无，台词与 `event[19]/[20]` 在入场时连续入队；`event[3/4/5]` 分支未逐一截图验证；命运 5/9、good god 附身、道具使用/放置、银行/商店/月结/拍卖等台词仍未接入。

## M0.62 付款/收款/幸免台词阈值对齐（15-reactions.md §3.3，原版 fcn_0044f4ed / f42d / f354 / f567）
- `src/game/board.cpp` `payMoneyReactions` 改为按原版 asm 的金额分级：
  - 付钱人：若收款人 == `mostHostile(payer)` 且金额≥5000·PI 且 rand&1 → `event[18]`（表情 1）；否则 ≥9000·PI → `event[9]`、≥5000·PI → `event[9]|[10]`、>0 → `event[11]`（表情 2）。
  - 收款人（≠付款人，表情 3）：≥9000·PI → `event[6]`、≥5000·PI → `event[6]|[7]`、≥2000·PI → `event[8]`；低于 2000 不说话。
- 新增 `avoidReactionLine(pi, amount)`（`src/game/board.h/.cpp`，原版 `fcn_0044f567`）：厄运被化解（幸免）时 ≥9000·PI → `event[12]`、≥5000·PI → `event[12]|[13]`、>0 → `event[14]`，表情 3。接入命运 14–16 罚款（3000·PI）、17–19 罚款（base·PI）、23/24 遗失钱包（base·PI）、26 被倒会（8000·PI）、30 付保险金（5000·PI）的 `r==1` 幸免分支。
- 验证：构建通过；`--give-god 15 --settle-land 1` 队列 `event[22]`→免收 `event[13]` 顺序不变；`--own-land 1:2:1 --settle-land 1` 阿土伯 1200 仍 `event[11]`「哇~真歹命！」；`--give-god 2 --fate 14` →「好哩家在！」（`event[14]`，3000<5000）；`--give-god 2 --fate 17` →「憨人有憨福！」（`event[13]`，6000≥5000 分支）；回归 `--auto 1 --seed 12345 --sim 2500` p0 `char=4 node=102 cash=60000 deposit=90000 points=68`、date 2026-12-19。
- 简化/未做：命运 5/9、其他金额事件（银行/商店/月结/拍卖）与 good god 附身台词仍未接入；`fcn_0044f627`（拥有同名地产≥3 处时的台词）与 `fcn_0044f42d/f354` 在其他调用点（命运/新闻/神明）的用法未全部接入；`event[18]` 采用现有 `mostHostile` 近似原版 `find_most_hostile_player`。

## M0.63 命运 5/8/9 与 receiveCard 满手规则（06-events-gods-places.md §3.1，原版 fcn_0044c3b7 / c7ef / c91f）
- `src/game/board.cpp` `fatePrecondition`：命运 5 前置条件 = 存在其他存活且持有卡片（>0）的玩家；命运 8/9 前置条件 = 当前玩家持有任一股票（`m_playerStocks[m_current][slot].shares > 0`）；此前三者恒为 false（被跳过）。
- `resolveFate` 新增分支：
  - 命运 5 生日：对每个其他存活且有卡的玩家，移除其一张卡（随机；人类选卡 UI 细节文档标注未实测，这里简化为随机）并由当前玩家 `receiveCard` 收取；收到 ≥1 张时 `say` 提示并 `eventReactionLine(cur, 0, nextRandom() & 1)`（`event[0|1]`，表情 0）。
  - 命运 8 违约交割：`luckRoll(1)`，r=1 免除；否则对每支 `shares>0` 的股票卖出 `trunc(shares*10/100)` 张（`sellStock(..., 0)` 款项入奖池），r=2 不加倍、无台词。
  - 命运 9 变卖所有股票：`luckRoll(1)`，r=1 免除；否则全部持股 `sellStock(..., 1)`（款项进存款），然后 `eventReactionLine(cur, 2, 5)`（`event[5]`，表情 2）。
- `receiveCard` 满 15 张改为原版 `_rich4_receive_card` 规则：先 `consumeCard` 最便宜的一张（回池），再放入新卡；此前是“只有新卡更贵才替换”的简化逻辑。
- 测试参数：`--give-card` 支持逗号分隔多组 `P:ID,P:ID,...`；`main.cpp` 中 `--fate` 应用移到 `--stock-give/--stock-set/--stock-buy/--stock-sell/--stock-daily/--stock-div` 之后，便于“先给股票再抽命运”。
- 验证：构建通过。`--give-card 1:7,2:3,3:5 --fate 5` → 日志「生日快樂 收到 3 張卡」，p0 `cards=3`、p1/p2/p3 `cards=0`，截图 `shot_f5.png` 气泡「歹勢啦！」。`--stock-give 0:0:100 --fate 8` → 日志「賣出中国信托10張」「違約交割 賣出股票 10 張」，stock0 `hold=90,0,0,0`、`pool=10010 quota=1899`、`lottery pool=1090`。`--stock-give 0:0:100 --fate 9` → 日志「賣出中国信托100張」「變賣所有股票 100 張」，p0 `deposit=100900`（+10900）、stock0 `hold=0`、`pool=10100`，截图 `shot_f9.png` 气泡「嘸蝦米！」。`--give-god 2 --stock-give 0:0:100 --fate 8` → 日志「違約交割 幸免」，持股不变。`--give-card` 一次给 16 张 → p0 `cards=15`（满手先丢最便宜）。回归 `--auto 1 --seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68`、date 2026-12-19。
- 简化/未做：生日的人类选卡界面（原版 `fcn_0044192a`）未做，人类玩家也随机拿卡；原版选卡细节在文档中本来就是「推测·待实测」；`sellStock` 的 say 日志（「阿土伯 賣出…」）会排在命运汇总消息前；未逐一验证多支股票的命运 8/9（逻辑按 12 支循环）。

## M0.64 同名地段台词 event[15/16/17]（15-reactions §3.4，原版 fcn_0044f627 / fcn_0040f8be / fcn_0040b110）
- 原版核对：`fcn_0044f627(地名, flag)` 统计当前玩家拥有的同名地块数，`<3` 不说；`flag==0`（买地）说槽 16，`flag!=0`（加盖，等级<5 且拥有≥3）掷骰 `rand()%3==0` 说槽 17，表情 0。房子升到 5 级说槽 15（表情 0，且不再调 `f627`）。福神（godId 3/4）免费加盖由 `fcn_0040f8be` 调 `fcn_0040b110`，升到 5 级也说槽 15；天使卡、魔法屋、机器工人调用 `b110` 只播特效 Data#523，不说槽 15。
- `src/game/board.h/.cpp`：新增 `sameStreetReactionLine(pi, landIdx, upgrading)`；`magicUpgradeAtNode(int pi, bool sayMaxLevel = false)` 在 `sayMaxLevel && level==5` 时说 `event[15]`；福神处（AskKind LandBuy/LandUpgrade/FacilityBuy/FacilityUpgrade、chooseFacility、settleLand、settleFacility）传 `true`，魔法屋 case 5 保持 `false`；人类 AskKind LandBuy/LandUpgrade 与 AI settleLand 买地/加盖分支按上述规则说槽 16/17/15。
- 调试：`--log` 下 `sayReaction` 追加 `[say pX fN] 台词` 到日志；`main.cpp` 的 `lands:` 日志改为带地名 `[台北市]`。
- 验证：构建通过。`--own-land 1:1:0 --own-land 2:1:0 --settle-land 3 --drive --answer y` → `lands: 3:o1:l0[台北市]`、气泡「來泡茶啦！」（槽 16）。`--own-land 4:1:4 --settle-land 4 --drive --answer y` → `4:o1:l5`、气泡「大家有閒來坐喔！」（槽 15）。`--own-land 1:1:1 --own-land 2:1:0 --own-land 3:1:0 --settle-land 1` 种子 2/6/7 出现日志 `[say p0 f0] 樓仔厝起歸排！`（槽 17，1/3 概率符合）。`--give-god 4 --own-land 4:1:4 --settle-land 4` → level 5、`[say p0 f0] 大家有閒`。回归 `--auto 1 --seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 `--seed 7 --sim 60000` 162ms。
- 简化/未做：槽 17 用 `nextRandom()%3==0` 代替原版 `rand()%3==0`；设施升到 5 级同样走 `magicUpgradeAtNode` 说槽 15（原版设施免费升级是否也进 `f8be` 未逐行确认）；买地的 `f627` 在人类 Ask 确认后与 AI 结算分支接入，命运/新闻等其他买地/加盖路径未接入；`fcn_0040b0cd` 星爆特效在 M0.65 接入。

## M0.65 房子/设施升到 5 级的烟花特效（原版 fcn_0040b0cd）
- 原版核对：`fcn_0040b0cd`（rich4.asm:13550-13575）读取 Data#523（0x20b）并 `fcn_0045144f(res, 0, 0x28, 1, 0x5a)`：在 (0,40) 播 440×440 烟花 FLC，配 Effect#90。调用点：天使卡 `rich4_card_tianshika.asm:198`（无槽 15）、天使神明落地 `rich4_gods.asm:1304`（无槽 15）、福神落地 `rich4_gods.asm:1690`（先 say 槽 15 再烟花）、魔法屋 case 5 `rich4_magic_house.asm:924`（无槽 15）、买地/加盖到 5 级 `rich4_player_core_actions.asm:460/1861/2043`（先 say 槽 15 再烟花）、机器工人 `rich4_tool_jiqigongren.asm:98`（无槽 15）。
- `src/game/board.h`：新增 `bool takeFxAnim(int &res, int &sfx)`、`std::deque<std::pair<int,int>> m_fxAnimQueue`、`queueUpgradeFireworks()`（`emplace_back(523, 90)` 并记日志 `[fx] upgrade fireworks (Data#523, sfx 90)`）。
- `src/game/board.cpp`：所有升到 5 级的路径调用 `queueUpgradeFireworks()`：人类 AskKind LandUpgrade/FacilityUpgrade、AI `settleLand`/`settleFacility`、`freeBuildAt`、`applyCardTarget` 天使卡 case 9 地块/设施、`pickAt` 机器工人工具 9、`magicUpgradeAtNode`、`freeUpgradeAtNode`；其中 `sayMaxLevel` 语义路径（买/加盖/福神）同时说槽 15，天使卡/魔法屋/机器工人/天使神明只说烟花。
- `src/app/main.cpp`：交互循环改为 `if (game.takeFestivalAnim(festAnimRes, festAnimSfx) || game.takeFxAnim(festAnimRes, festAnimSfx))`，复用节日 FLC 播放/渲染机制（Data#523 在 (0,40)；动画关闭时不播）。
- 验证：构建通过。`--own-land 4:1:4 --settle-land 4 --drive --answer y --log` → `[say p0 f0] 大家有閒` + `[fx] upgrade fireworks`。`--give-god 4` 福神免费升级 → say + fx。天使卡（`--give-card 0:9 --usecard 9 --pick 2004`）→ 仅 fx。机器工人（`--give-tool 0:9 --usetool 9 --pick 2004`）→ 仅 fx。天使神明落地（`--give-god 9 --own-land 4:2:4 --settle-land 4`）→ 地块升 5 级且仅 fx。设施：`--own-fac 1:1:4:1 --settle-fac 1 --drive --answer y` 与 AI 模式（`--auto 1 --own-fac 1:1:4:1 --settle-fac 1`）→ lv5 + fx；`--auto 1 --own-land 4:1:4 --settle-land 4` → say 槽 15 + fx。`--fest-flc 523 --fest-flc-frame 10 --shot build\shot_m65_fx523.png` 确认 Data#523 帧可渲染。回归 `--auto 1 --seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 `--seed 7 --sim 60000` 156ms。
- 简化/未做：烟花只有交互循环播放（无头 `--sim/--shot` 只入队不播；`--log` 可见 `[fx]` 标记）；多个 5 级同时升满时逐个排队播放（与原版每次调用 `fcn_0045144f` 依次阻塞播完一致）；未做跳过动画的按键细节（沿用节日 FLC 的任意键/点击跳过）。

## M0.66 拍卖公告语音（12-audio.md §3，Speaking#0131–0148）
- 依据：`12-audio.md` §3 语音号表与只读参考 `voices.ts`（`VOICE_TEXT`）：131「公開拍賣土地一處。」、132「底價%d元 請意者出價。」、135「%d元成交」、136–147「恭喜%s購得此地！」（角色 0..11 约翰乔…金貝貝，136+角色号）、148「無人出價，宣佈流標。」。
- `src/game/board.h`：新增公开 `enqueueVoice(int)`（入 `std::deque<int> m_voiceQueue`）与 `takeQueuedVoice(int&)`；`m_voicePending`（`say`/`#NNNN` 用）语义不变。
- `src/game/board.cpp`：`startAuction` 开拍入队 131、132；无人可出价（`participants==0 || first<0`）入队 131、148；`auctionFinish` 成交入队 135 与 136+win.character，流拍入队 148。面板显示文字沿用现有文本。
- `src/app/main.cpp`：无头模拟循环额外逐条打印 `m_voiceQueue` 的 `voice N`；交互循环在 `!audio.voiceBusy()` 时每帧取一条排队语音播放（`--mute` 时直接清空队列），避免 131/132 两条同时叠播。
- 验证：构建通过。`--auction 2002 --sim 5 --log` → `voice 131` `voice 132`、`AUCTION start 台北市 base=2500`。`--auction 2002 --sim 1500 --log` → `voice 131 132 135 145`、`AUCTION bid 孙小美 3000`、`AUCTION sold 台北市 to 孙小美 3000`（145 = 136+9 孙小美）。`--own-fac 1:0:9:1 --auction 4001 --sim 400 --log` → `voice 131 132 148`、`AUCTION no sale 花蓮市`。回归 `--auto 1 --seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 `--seed 7 --sim 60000`。
- 简化/未做：只有交互模式真正出声（无头打印号码）；`participants==0` 无人分支未单独构造测试（与流拍分支同一入队逻辑）；银行/商店/魔法屋/乐透等其余面板台词与按钮音效未接。

## M0.67 商店/银行/乐透面板语音（12-audio.md §3，Speaking#0000–0016 / 0075–0085）

- 依据：`12-audio.md` §3 语音号表、只读参考 `voices.ts`（`VOICE_TEXT`）与 `shop.ts`/`bank.ts`/`lottery.ts`：商店 0 有什麼我能為你服務的嗎/1 請挑選你想要兌換的卡片/2 抱歉！你的點數不足/3 對不起！您的卡片欄已滿/4 歡迎下次再來/5 歡迎光臨道具店/6 您要兌換什麼道具/7 對不起，您的點券不夠/8 很抱歉！您的道具欄已滿/9 這個道具會員才能兌換/10 謝謝惠顧；乐透 11 哈囉！一券在手希望無窮/12 只要一千元就有獲得大獎的機會/13 請圈選您的幸運號碼/14 拜拜！祝您中獎/15 太可惜了！您的現金不足/16 下次再來吧；银行 75 歡迎光臨大富翁銀行/76 需要我為您服務嗎/78 請輸入您要貸款的金額/79 您的貸款手續已完成/80 請於三個月內還清貸款/82 請輸入您預備還款的金額/83 很抱歉！您的現金不足/84 您的還款手續已完成/85 謝謝您的惠顧（77/81/86–91 未接：額度提示與董事長室无对应 UI）。
- `src/game/board.h`：`shopSetPage(page)` 改为切换生效时 `enqueueVoice(np == 0 ? 1 : 6)`（重复点击同页不重播）。
- `src/game/board.cpp`：`resolveShop` 人类开店入队 0、1；`shopBuyCard` 点数不足入队 2、手牌≥15 入队 3；`shopBuyTool` 点数不足入队 7、`p.tools[id] >= 9` 入队 8；`shopLeave` 在 `AskKind::Shop` 询问中离开时入队 4（卡片页）或 10（道具页）；`bankFinishAtm`（ATM→柜台）入队 75、76；`bankLoan` 成功（`x>0` 后）入队 79、80；`bankRepay` 现金+存款不足入队 83、成功入队 84；`bankLeave`/`bankCounterLeave` 入队 85；`resolveEvent` case 9 现金<1000 入队 15、Ask 分支入队 11、13；`chooseLotto` 现金<1000 入队 15、购买成功入队 14、取消（号码无效/取消）入队 16。
- `src/app/main.cpp`：交互模式柜台点击「申請貸款」（lx 282–408, ly 324–366）与「償還貸款」（lx 470–590, ly 326–366）时分别入队 78、82（输入提示音）。
- 验证（构建通过）：商店点数不足 `--seed 5 --give-points 0:0 --shop-at 1 --drive --shop "card:0;page:1;tool:0;leave" --sim 60 --log 1` → `voice 0 1 2 6 7 10`；`--give-points 0:6000 --shop-at 1 --drive --shop "page:1;tool:0;leave"` → `voice 0 1 6 10`；15 张手牌买卡 → `voice 0 1 3 4`；银行 `--event 14 --drive --bank "deposit:5000;finish;loan:30000;repay:10000;leave" --sim 120` → `voice 75 76 79 80 84 85`、p0 `cash=55000 deposit=115000 loan=20000 due=20895`；乐透 `--event 9 --drive --answer 7` → `voice 11 13 14`，`--answer n` → `voice 11 13 16`。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot --log` p0 `char=4 node=102 ref=0 cash=60000 deposit=90000 points=68 god=0`；长跑 `--seed 7 --sim 60000` 156ms。
- 简化/未做：human 乐透现金<1000 的 15 分支无直接测试参数（代码路径与商店一致）；银行「现金不足」83 未构造触发（贷款额受 wealth−loan 限制）；语音仅在交互模式真正出声，无头模式仅打印 `voice N`；魔法屋 37–57、乐透开奖 17–36、董事长 86–91、按钮音效与其他面板台词未接。

## M0.68 乐透开奖语音（12-audio.md §3，Speaking#0017–0034）

- 依据：`12-audio.md` §3「开奖主持 0017–0019、得主名 0020–0031、0032–0036」、只读参考 `voices.ts` 的 `VOICE_TEXT` 与 `ui/screens/lottery.ts` `drawScreen`：17「嗨！又到了每月十五號樂透開獎時間～」、18「現在馬上為您開出這一期的號碼……」、19「本月份的得主是……」、20–31 得主名（20+角色号）、32「恭喜您獨得所有獎金！」、33「SORRY！本月份沒有人得獎～」、34「獎金將累積到下個月……」。
- `src/game/board.cpp`：`drawLottery()` 入口在奖池>0 且已售>0 时入队 17、18；有得主分支入队 19、`20 + p.character`、32（在原发奖与 say 之前）；无人中奖分支入队 33、34（奖池与号码保留逻辑不变）。
- 验证（构建通过）：`--skip-setup --auto 1 --seed 12345 --date 2027-01-14 --event 9 --sim 4000 --log 1` → `voice 17 18 33 34`，`date 2027-01-16 pool=1000 sold=1`（无人中奖）；遍历 seed 1..120 找到 `seed=19` → `voice 17 18 19 24 32`（24 = 20+角色 4 阿土伯）、`date 2027-01-16 pool=0 sold=0`（发奖并清空）。回归 `--auto 1 --seed 12345 --sim 2500 --log` p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 `--seed 7 --sim 60000` 正常。
- 简化/未做：无开奖画面（Panel#15/16/17 舞台、摇奖机与号码球、玩家票框、主持/得主头像动画均未绘制），仅按原版顺序把语音入队（交互模式下依次播放，无头打印 `voice N`）；35「希望下次得獎者就是您！」与 36「行動要快喔！」参考实现与流程里未见使用，未接入；开奖音效 #57/#58 与 MIDI09 未接。

## M0.69 魔法屋语音（12-audio.md §3，Speaking#0037–0057）

- 依据：`12-audio.md` §3「占卜师 0037–0045、对象组 0046–0057」、参考 `voices.ts` 与 `ui/screens/magic.ts`：进场 37「進來魔法屋，就得完全照我的指示！」、38「我選出符合條件的人。」、39「你來決定他們的命運～」（电脑 AI 不播 39）；对象组 46–57（46 財產最多的人、47 土地最多的人、48 房屋最多的人、49 現金最多的人、50 存款最多的人、51 點券最多的人、52 走路的人、53 騎機車的人、54 開汽車的人、55 神明附身的人、56 所有男生、57 所有女生）；40「嘿～輪到你了！」（轮到人类玩家选择魔法时）；41「天靈靈地靈靈～」（施法时，AI 与人类相同）。参考实现中 42–45 未被任何流程调用，未接。
- `src/game/board.cpp`：`resolveMagicHouse()` 在选中对象组后入队 37、38，非 AI 再入队 39，随后入队组别语音 `46 + g`；AI 分支 `enqueueVoice(41)` 后 `applyMagic`；人类分支入队 40 后进入 `AskKind::MagicHouse`。`chooseMagic(int e)` 在 `applyMagic` 前入队 41。测试专用 `--debug-magic g:m`（m≥0）仍直接施法，不播入场语音。
- 验证（构建通过）：人类 `--skip-setup --seed 12345 --debug-magic 0:-1 --drive --magic 3 --sim 5 --log 1` → `voice 37 38 39 46 40 41`；AI `--auto 1 --debug-magic 0:-1 --sim 5 --log 1` → `voice 37 38 46 41`；组别映射 `--auto 1 --debug-magic 11:-1 --sim 5 --log 1` → `voice 37 38 57 41`（11 所有女生）。注意无头测试需 `--sim > 0` 才会打印队列语音。
- 简化/未做：无魔法屋画面（Panel#18 占卜师、八卦盘、12 符号、水晶球对象组、FLC#20 施法闪光等均未绘制）；人类流程仍是直接选 12 种魔法之一（无先选对象组、再选魔法、确认施法的两步流程）；魔法屋音效未接；42–45 未使用。

## M0.70 医院柜台与探病语音（12-audio.md §3，Speaking#0127–0130）

- 依据：`12-audio.md` §3「NPC 道谢 0123–0126、医院柜台 0127–0130」、参考 `ui/screens/bail.ts`：医院柜台 127「您好！請問您要替誰辦理出院手續？」、128「請稍後！」、129「ＯＫ！您的朋友已經可以出院了！」、130「要保重身體喔！」、NPC 道谢 123–126（按 NPC 4..7 对应 124/125/123/126）。参考实现中 128 的台词在 bail.ts 未使用（未接）；监狱探监无对应语音台词；123–126 只用于保释释放的 NPC 角色（本重构没有 NPC 在押，未接）。
- `src/game/board.cpp`：`resolveVisit(bool hospital)` 人类询问分支在 `hospital` 时入队 127；`chooseBail(int pi)` 释放成功且 `m_bailHospital` 时入队 129；取消（`pi < 0` 且医院）时入队 130。监狱无语音变化。
- 验证（构建通过）：`--skip-setup --seed 12345 --give-points 0:100 --custody 1 h 2 --event 5 --drive --answer y --sim 5 --log 1` → `voice 127 129`、p0 `points=70`、p1 `hosp=128`（出院标记）；`--answer n` → `voice 127 130`；监狱 `--custody 1 p 2 --event 4 --drive --answer y --sim 5 --log 1` → 无语音、p1 `prison=128`。
- 简化/未做：无医院/监狱探视画面（Panel#65 医院走廊+护士、Panel#63 监狱墙、床位/牢房头像、NPC 4..7 小偷/强盗/流氓/间谍与 300 点保释、提示框、离场动画）；我方人类界面仍是列表选择；NPC 道谢 123–126 与其对应 NPC 未实现。

## M0.71 银行特别融资与董事长室（02 §8.7 / 09 §7.7，完成）

- 规则依据：`02-gameplay-rules.md` §8.7、`09-ui-layout.md` §7.7、参考 `game.ts` 银行金融函数与 `ui/screens/bank.ts` 的 `chairmanRoom`。
- `src/game/board.h`：`PlayerState` 增 `specialFinance`；`AskKind::BankChairman`；公开 `bankChairmanAvailable/bankOperator/bankFinanceInfo/bankEnterChairman/bankChairmanLeave/bankFinanceBorrow/bankFinanceRepay/debugBankAt/debugSetDeposit/debugSetSpecialFinance`；私有 `forcedDebit/financeReserve/financeRecall`；`m_stockTraded`，`aiStockBuy/aiStockSell` 改返回 `bool`（是否成交，供 `financeRecall` 触发）。
- `src/game/board.cpp`：
  - 新增 `bankChairmanAvailable`（当前玩家站在 6001..7999 且该企业 `category==7 && controller==current+1`）、`bankOperator`（最后一个 cat7 且 controller!=0 的企业）、`bankFinanceInfo`（total=其他在世玩家存款和、used=当前玩家 specialFinance、left=max(0,total-used)）、`bankEnterChairman`（Ask 中 BankAtm/BankCounter → BankChairman，入队 86）、`bankChairmanLeave`（入队 91 后 77，回到 BankCounter 大厅）、`bankFinanceBorrow`（暂停放款时拒绝；x=clamp(amount,0,left)，deposit+=x 且 specialFinance+=x，成功入队 91 并结束银行询问）、`bankFinanceRepay`（x=clamp(amount,0,specialFinance)；现金+存款不足入队 90 并返回 false；先扣存款再扣现金，specialFinance-=x，成功入队 91 并结束）。
  - `financeReserve`：经营者（bankOperator）非当前玩家且有 specialFinance>0 时统计其他在世玩家存款；不足则显示「银行资金准备 不足N元 由经营者X垫付！」并 forcedDebit(op,短差)、op.specialFinance-=短差；`forcedDebit` 先扣存款再扣现金，不够则 bankrupt；接入 bankWithdraw 与 aiBankAtm。
  - `financeRecall`：所有非经营者且 specialFinance>0 的在世玩家 →「银行经营权易主！」＋「姓名 强制偿还N元 银行特别融资！」→ forcedDebit 并清零；接入 aiStockBuy/aiStockSell（traded 时）、closeStockMarket（m_stockTraded）、交易界面关闭点、命运 8/9（未豁免时）；buyStock/sellStock 置 m_stockTraded，openStockMarket/openStockForCard 清零；bankrupt 清零 specialFinance。
  - 存档升级 R4SV0002（新增 FIN1 块保存 specialFinance）；读档兼容 v1（缺失为 0）。`resolveBank` 中控制者仍先进入 ATM；`debugBankAt(ci)` 直接跳到银行流程。
- `src/app/main.cpp`：
  - 大厅（Panel#23.0）：非控制者画百叶窗 Panel#23.1（锚点 (62,198) 放在 (320,240) → 左上 (258,42)，修正此前把锚点当左上角的坐标 bug）；控制者不画百叶窗并在 (492,245) 写 14px 特別融資（按原版顺序绘制，被右侧账户卡覆盖）；申请贷款/偿还贷款文字、账户卡与日历、提示音 78/82 沿用。
  - 董事长室（Panel#23.2 全屏）：(443,427) 26px 特別融資标题；Panel#23.20 @(10,125) 统计板 + 16px 标签「客戶存款總額/目前融資金額/尚可融資金額」(78,147/195/243) 与右对齐金额 (128,163/211/259)；Panel#23.16 按钮 (11,305)/(11,362) + 20px「週轉現金/歸還款項」(67,324/382)；bankStopDays 时 Panel#23.23 禁止符号 @(67,324)；Panel#23.18 EXIT @(11,419)；点击窗口（268..591 × 51..273）进董事长室；週轉/歸還/EXIT 热区；bankPrompt 3/4 复用金额输入气泡显示「請輸入週轉/歸還金額」；右键/Esc 房间→回大厅、大厅→离开。
  - 无头脚本 `--bank` 新增 `room`、`finance:<n>`（先入队 87）、`finrepay:<n>`（先入队 89）、`chairleave`；`--company-set`/`--stock-give` 改为可重复参数并移到股票参数之后应用；新增 `--bank-at <ci>`、`--set-deposit P:N`、`--set-sfin P:N` 调试参数。
- 验证（构建通过）：
  - 借款：`--company-set 1:1:7:500 --company-set 3:2:7:0 --set-deposit 1:50000 --bank-at 1 --drive --bank "finish;room;finance:5000" --sim 5 --log 1` → `voice 75 76 86 87 91`，日志「阿土伯 特别融资借出 5000 元」，p0 deposit=95000 sf=5000、loan 不变。
  - 回大厅：`--bank "finish;room;chairleave"` → `voice 75 76 86 91 77`。
  - 还款：`--set-sfin 0:4000 --set-deposit 0:10000 --bank "finish;room;finrepay:2000"` → `voice 75 76 86 89 91`，p0 deposit=8000 sf=2000。
  - 预留金：`--company-set 1:2:7:500 --company-set 3:2:7:0 --set-sfin 1:200000 --bank-at 1 --drive --bank "withdraw:90000;finish;leave" --sim 20 --log 1` → 日志「阿土伯 提款 90000 元」「银行资金准备」；p0 cash 150000 deposit 0；经营者 p1 deposit 10000（90000−65000）、cash 75000、sf 135000。
  - 强制还款：`--stock-give 0:0:100 --stock-give 1:0:200 --set-sfin 0:40000 --fate 8 --sim 5 --log 1` → `voice 193`（命运 8）、日志「银行经营权易主！」「银行特别融资！」，p0 deposit=50000 sf=0，`stock 0 hold=90,200,0,0`，C3 ctrl2。
  - 存读档：`--save-test build/sim_m71.sav` 后 `--load-test` → p0 sf=3000 保留；旧 v1 存档 `build/pool0b.sav` 读入成功且 sf=0。
  - 回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 161ms。截图 `build/shot_m71_roomui_2.png`、`build/shot_m71_hall_ctrl.png`、`build/shot_m71_hall_other.png`。
- 简化/未做：董事长台词框 Panel#23.22 与原版台词文本未绘制（仅语音入队）；按钮悬停/按下帧 17/19、原版房间内金额输入控件未做（沿用通用金额气泡）；大厅侧栏账户卡/日历未实现从 640 滑到 440 的滑入动画；大厅控制者的「特別融資」文字被账户卡覆盖，按原版汇编顺序保留；`--company-set` 的 controller 覆盖会被后续成交的 `updateCommercialOwner` 重算，测试需让持股真正决定经营者。
## M0.72 董事长室台词框（Panel#23.22，完成）

- 依据：`09-ui-layout.md` §7.7（台词框 Panel#23 frame 22 画在 (214,50)，20 px 黑字居中于 (339,95)）、参考 `ui/screens/bank.ts` 的 CHAIRMAN 台词（hello「董事長親自蒞臨\n不知有何指教？」、askLend「請輸入您要\n週轉的金額∼」、askRepay「請輸入您要\n還款的金額∼」、joke「董事長您別開玩笑了∼」、bye「董事長慢走！」）。
- `src/app/main.cpp`：新增文件级 `gChairSpeech`（0 无 / 1 欢迎 / 2 周转询问 / 3 还款询问 / 4 玩笑）；`renderFrame` 董事长室分支在统计板之后绘制 `Panel#23.22` @(214,50)，20px 0x101010 逐行居中于 x=339，首行 y = 95 − (行数−1)×10（2 行时 85/105）；交互路径：点击窗口进房置 1（`bankEnterChairman` 成功后）、点击週轉（l>0）置 2、點擊歸還（sf>0）置 3、还款不足（`bankFinanceRepay` 返回 false）置 4、透支成功/取消输入/Esc/右键/EXIT/回大厅置 0；无头 `--bank` 脚本的 room/finance/finrepay/chairleave/leave 同步设置，便于截图验证。
- 验证（构建通过）：`--company-set 1:1:7:500 --company-set 3:2:7:0 --bank-at 1 --drive --bank "finish;room" --sim 2` 截图 `build/shot_m72_room_hello.png`（欢迎台词）；`--set-deposit 1:50000 --bank "finish;room;finance:0" --sim 5 --log` → `voice 75 76 86 87`、截图 `build/shot_m72_room_ask.png`（詢問週轉金額）；`--set-sfin 0:4000 --bank "finish;room;finrepay:0" --sim 5` → `voice 75 76 86 89`、截图 `build/shot_m72_room_repay.png`；`--set-sfin 0:200000 --set-deposit 0:0 --bank "finish;room;finrepay:200000" --sim 8 --log` → `voice 75 76 86 89 90`、p0 `sf=200000` 不变、截图 `build/shot_m72_room_joke.png`（玩笑台词）。注意无头驱动每 tick 只处理一个 `--bank` 词，`--sim` 需 ≥ 词数。回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 154ms。
- 简化/未做：按钮悬停/按下帧（Panel#23 17/19）、房间内金额输入的原版控件、离开房间时「董事長慢走！」台词框短暂停留、账户卡/日历滑入动画仍未做；台词框文字使用 UTF-8 常量（main.cpp 中其余已有中文字串为 \\u 转义）。
## M0.73 福神/天使/恶魔/土地公落地讯息与台词（06 §5.5 / 11 §3.6，完成）

- 依据反汇编 `fcn_0040b110`（免费升级，含设施 level 0 先随机设型再升到 1）、`fcn_0040f8be`（福神）、`fcn_0040f381`（天使/恶魔/土地公落地）及字符串 ref_004634c0/4d7/4f2：`%s顯靈\n\n加蓋一層房屋！`、`小惡魔顯靈\n\n拆毀一層房屋！`、`土地公顯靈\n\n強佔土地！`。
- `src/game/board.cpp` `Game::magicUpgradeAtNode(int pi, bool sayMaxLevel)`：重写为福神(3/4)与天使(9)共用升级：成功前按神名输出原版讯息（小福神/大福神/天使）；福神到 5 级→event[15]+Data#523 烟花，否则 event[0|1]；天使不触发角色反应；连锁地 0→1 同样处理；设施 level 0 现在会先随机设型并升到 1（对齐 fcn_0040b110；旧版天使对空地设施直接拒绝）。10 处 `if (magicUpgradeAtNode(m_current, true)) say("福神加護：免費升級", 1.4);` 调用改为直接调用，删除自造提示。
- `Game::applyLandingGod`：天使改走 `magicUpgradeAtNode(pi, true)`（不再单独文字）；恶魔讯息改 `小惡魔顯靈\n\n拆毀一層房屋！`；土地公强占成功后 `土地公顯靈\n\n強佔土地！` + `eventReactionLine(pi,0,0)`（event[0]）。
- 验证：`--give-god 3 --own-land 1:1:4 --settle-land 1 --drive --answer y --sim 10` → 阿土伯气泡 event[15]「大家有閒來坐喔！」、L1 lv5（shot_m73_fs_top.png）；`--give-god 3 --own-land 2:1:1 ...` → lv3 气泡「福氣啦！」（event[1]，shot_m73_fs_mid.png）；`--give-god 9 --own-land 1:1:1 ... --answer y` → lv3，讯息框「天使顯靈\n\n加蓋一層房屋！」（shot_m73_angel.png）；`--give-god 10 --own-land 1:1:2 ... --answer n` → lv1 讯息「小惡魔顯靈\n\n拆毀一層房屋！」（shot_m73_demon.png，反应气泡显示先前附身 event[22]）；`--give-god 12 --own-land 1:2:1 ...` → L1 owner 变 p0，土地公 event[0] 入队（先显示过路费 event[11]，shot_m73_dirt.png）；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 157ms。
- 教训：批量替换 `const std::string nm = kCharacterNames[p.character];` 时不可用无差别 Replace（会删除所有函数同名声明，导致 applyCardEffect/applyCardTarget/useToolId/attachGod/pickAt/applySlotResult/resolveEvent 编译失败；已按函数恢复）。
## M0.74 命运 5 生日卡人类选卡界面（06 §3.1 entry 5 / fcn_0044c3b7，完成）

- `src/game/board.h`：`AskKind` 新增 `BirthdayCard`；新增 `chooseBirthdayCard(int k)`、`birthdayHand()`、`birthdayGiver()` 与私有状态 `m_birthGivers / m_birthHand / m_birthGiverPos / m_birthGot`；新增 `startBirthdayAsk()` / `finishBirthdayAsk()`。
- `src/game/board.cpp` `resolveEvent` case 5：
  - 收卡前先固定给卡者列表（其他 active 且持卡>0 的玩家），与参考 `events.ts birthday()` / asm 一致。
  - AI 玩家保持原逻辑：逐 giver 随机取一张。
  - 人类玩家：进入 `AskKind::BirthdayCard`，逐个 giver 弹出「向X收一張卡片」，收完最后一人后显示「生日快樂 收到 N 張卡」并 `eventReactionLine(cur, 0, nextRandom()&1)`（event[0|1]），随后调用 `applyLandingGod`（与被动卡提示收尾一致，避免 resolveLanding 在 Ask 分支跳过神明效果）。
  - `chooseBirthdayCard(k)`：校验 Ask 状态，k 越界/负数按原版不可取消取第一张（`k=0`）；对 giver `consumeCard(giver, id)`、对当前玩家 `receiveCard(cur, id)`、`++m_birthGot`，推进到下一个 giver；无更多 giver 时 `finishBirthdayAsk`。
  - `answer(bool)`：BirthdayCard 时 Y/Enter = 取第一张，N/Esc/右键忽略（保持选卡列表，不取消）。
- `src/app/main.cpp`：
  - 无头驱动：`AskKind::BirthdayCard` 接受 `--answer "2;1"`（逐个 giver 的 1-based 下标，`y`=第一张，`n`=停在当前选卡界面）；`--answer` 为空时停在列表供截图。
  - 交互界面：自定义选卡面板（60,70,360×344，金色边框），标题 `askText()`，给卡者手牌两列显示（1..15：`kCardNames`，左列 8 个 x=140，右列 8 个 x=340，y=132+26*row，高亮色 0xFFFFE060，索引 800+k），底部提示「選擇一張卡片」；无 YES/NO 按钮。
  - 输入：数字键 1..9 选择可见选项；鼠标左键点击两列行选择（范围 x60..420、行带 y=132±13+26*row）；右键/ESC 对 BirthdayCard 走 `answer(false)` 被忽略（不可取消）。
  - 悬停检测（yesHover 800+k）与 `inAskBtn` 排除 BirthdayCard。
- 验证（构建通过）：
  - 列表显示：`--skip-setup --seed 12345 --give-card "1:1,1:3,1:7,2:9" --fate 5 --drive --sim 0 --shot build\shot_m74_bday_list.png --log 1` → p0 cards=0, p1 cards=3, p2 cards=1，截图列表「向孙小美收一張卡片 / 1.均富卡 2.購地卡 3.改建卡」。
  - 选择生效：`... --fate 5 --drive --answer "2;1" --sim 20 --shot build\shot_m74_bday_done.png --log 1` → p0 cards=2, p1 cards=2, p2 cards=0；气泡「福氣啦！」。
  - AI：`--auto 1 ... --fate 5 --sim 5` → p0 cards=2, p1=2, p2=0。
  - 单一给卡者：`--give-card "2:9" --fate 5 --drive --answer "1" --sim 5` → p0 cards=1, p2 cards=0。
  - 满手牌：p0 15 张 + p1 一张，答 "1" → p0 cards=15（receiveCard 按既有逻辑丢最便宜一张）。
  - 不可取消：`--answer "n"` → p0 cards=0，仍停在选卡界面。
  - 回归：`--auto 1 --seed 12345 --sim 2500` → p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 158ms。
- 简化/未做：选卡面板为自定义样式（未还原原版 `fcn_0044192a` 的图形素材）；手牌满时人类「让卡回牌堆」的询问未做（当前沿用 receiveCard 自动丢最便宜）；数字键仅 1..9，10–15 需鼠标；给卡过程无原版卡牌飞行动画/音效。
## M0.75 医院/监狱探视画面（2026-12-18）
- `src/app/main.cpp`：
  - 新增 `BailUiState gBailUi {pick, hover, hoverBtn}` 与 `gBailMsg`（0 欢迎、1 点数不足、2 确认、3 离开）；主循环检测进入 Bail 问询时重置。
  - `renderFrame` `askBail` 分支改为全屏原版素材：监狱先 `fb.fillRect(0,0,640,480,argb(0x101010))` 再画 Panel#63.0（牢房窗口透明，避免透出地图与侧栏）；医院 Panel#65.0；在院/在押玩家帧 `(hosp?14:5)+character`，医院槽 `(297,1+120*idx)`，监狱槽 `(33/185/336/487,24)` 并叠牢栏 Panel#63.3；空牢房 Panel#63.4（含下排 4 个空位 y=183）；医院护士 Panel#65.4 @(104,110)；选中项 2px 黄框（医院 147×102 / 监狱 121×137）；提示框 Panel#65.3 / Panel#63.2 写姓名(16px)/保釋點數(14px)/30點(16px)；气泡 Panel#65.2 @(8,8) / Panel#63.1 @(196,312)（欢迎、不足、确认 `要保釋X嗎？\n還剩N天・保釋點數30點`、离开），18px 黑字分两行居中；点数牌 Panel#65.30 @(8,432) / Panel#63.21 @(542,432) 右对齐当前玩家点券（20px 白字黑阴影）；确认/取消按钮 Data#440 @(172,296) 悬停切换帧；无选择时底部提示「左鍵點選 右鍵離開」。
  - 鼠标：点床位/牢房选中候选（点数 <30 提示不足）、确认按钮 `chooseBail(pick)`、取消回欢迎、右键取消或离开；键盘 Enter/快捷键 8 确认已选候选，ESC/快捷键 9 取消或离开（Bail 专属分支先于通用回答，避免 `answer(true)` 误选首位）；悬停检测槽位矩形与确认/取消按钮。
  - 无头/交互共用状态；`--custody` 仅支持一次（多次传参后者覆盖前者），一次只能放入一名在院/在押者；无头下 `--drive --answer y/n` 仍走 `answer(bool)`（保首位/离开）用于截图与回归。
- 验证（构建通过）：
  - 医院截图 `--skip-setup --seed 12345 --give-points 0:100 --custody 1 h 3 --event 5 --drive --sim 0 --shot build\shot_m75_hosp.png` → Panel#65 走廊 + 护士 + 孙小美床位 + 蓝色气泡「您好！請問您要替誰 / 辦理出院手續？」+ 点券 100。
  - 监狱截图 `--custody 1 p 3 --event 4` → Panel#63 牢房 + 孙小美栏后 + 气泡「探監時間到了。/ 要保釋誰呢？」+ 点券 100；修复了 Panel#63.0 透明牢窗透出地图/侧栏的问题（暗底 0x101010）。
  - 无头保释 `--give-points 0:100 --custody 1 h 3 --event 5 --drive --answer y --sim 5 --log 1 --shot ...` → voice 127/129，p0 points=70，p1 hosp=128（出院待走门口）。
  - 回归 `--auto 1 --seed 12345 --sim 2500` → p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 `--seed 7 --sim 60000` 158ms。
- 简化/未做：NPC 4..7 与 300 点保释（无在押 NPC）；提示框/气泡字号未逐像素对齐原版（19px/14px 等）；确认/取消/离开后不保留原版约 1.8s「ＯＫ！您的朋友已經可以出院了！」等台词画面（直接回地图显示消息）；AI 探视沿用 M0.38/M0.70 逻辑。
## 里程碑 0.76：魔法屋全屏画面（原版 Panel#18 + 施法 FLC Panel#20）

- **魔法屋画面（原版素材）**
  - `board.h`：`magicGroup()` / `magicTargets()` 访问器与 `enqueueMagicCastVoice()`（施法开始时播 Speaking#0041）。
  - `main.cpp`：新增 `MagicUiState`/`gMagicUi`、`kMagicSym[12]`、`kMagicLabel[12]`、`kMagicGroups[12]`；`askMagic` 分支改为 Panel#18 全屏场景：魔法阵底图（帧 0）、目标组水晶球（帧 11+g @锚点(326,296)）、12 符号（帧 23+i，中心见 kMagicSym；选中/悬停叠半透明黄光）、名称标签帧 6/7/9/10 + 16px 法术名、占卜师帧 1/2（无选择(241,140)/有选择(182,142)）、台词板帧 8 @(320,384)（开场三句「進來魔法屋，就得/完全照我的指示！」「我選出符合條件的人。」「你來決定他們的命運∼」→ 对象组名 →「「X」就決定是這個嗎？」）、施法按钮 Panel#23.16 @(506,426)「施法！」、顶部 14px 提示。法术名使用 board.cpp 的 `kMagicNames`。
  - 交互：开场每 1.25s 自动推进一句（共 4 步），任意键/点击跳到选择；数字键 1..9→法术 0..8、0→9、`-`→10、`=`→11，再次同键/Enter 确认；鼠标按符号中心 ±40 命中、再次点同符号或点「施法！」确认；选中播 SFX#39、施法 SFX#59。确认后播放 Panel#20 FLC（25 帧，按 delayMs 计算时长，叠在魔法阵场景上并隐藏标签/台词板），FLC 播完才 `game.chooseMagic(e)`；施法语音 41 在 FLC 开始时入队（`chooseMagic` 本身不再入队）。
  - 截图测试参数：`--magic-intro N`（0..3 开场台词步、4 选择阶段）、`--magic-pick N`（预选法术）、`--magic-cast-ms N`（施法进度毫秒，预览 FLC）、`--panel-flc <res> --panel-flc-frame N`（截图上叠加任意 Panel FLC 帧预览）。
- 验证（构建通过）：
  - `--skip-setup --seed 12345 --debug-magic 3:-1 --magic-intro 0 --shot build\\shot_m76_intro0.png` → 魔法阵场景 + 占卜师 + 台词板第一句。
  - `--magic-intro 3` → 台词板「現金最多的人」；`--magic-intro 4 --magic-pick 4` → 标签「存入所有現金」+ 台词板 +「施法！」。
  - `--magic-cast-ms 260` → Panel#20 FLC 叠在魔法阵上（已有选中符号状态）。
  - 无头选择 `--debug-magic 3:-1 --drive --magic 4 --sim 5` → 语音 37,38,39,49,40,41；回归 `--auto 1 --seed 12345 --sim 2500` → p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 约 159ms。
- 简化/未做：占卜师语音与台词自动推进未逐句严格同步（固定 1.25s/句，点击可跳过）；无对象数量/头像提示框（参考重构新增）；「施法！」按钮无悬停/按下帧切换；未接魔法屋面板按钮音效（MIDI09 等）。

## 里程碑 0.77：乐透开奖全屏画面（原版 Panel#15 + FLC#16/17）

- 规则依据 `06-events-gods-places.md` §8、`09-ui-layout.md` §7.8，视觉参照参考重构 `lottery.ts` 的阶段/坐标/配色，并对照原版帧图与 `Panel#15` 帧表。
- 开奖改为阻塞式时间线（`Game::drawLottery()` + `LotteryDraw`），不在结算瞬间完成：15 号开奖时冻结游戏，`advanceLotteryDraw()` 按 60fps 拍推进阶段（hello 1400ms → now 1200ms → spin 摇奖机 123 帧 + 等待 54 帧 → 公布 中奖 1400ms / 没中 500ms → 中奖 女郎/爆炸 900ms / 没中 SORRY 1600ms → 中奖 彩带 1800ms / 没中 累积 1600ms → 中奖 得奖金额 1800ms），结束后恢复游戏。中奖判定、发奖与奖池/号码清空/保留仍在 `drawLottery()` 内一次完成，画面只负责演绎结果。
- 画面（`src/app/main.cpp` `renderLotteryDraw`）：Panel#15.0 舞台；FLC#16 摇奖机 @(183,75)；主持 Panel#15.1/2/4/5 @(472,66)/(418,66)/(489,116)/(505,66)；女郎 Panel#15.3 @(7,66)、得奖举牌 Panel#15.6 @(0,0)（池标签随举牌上移到 (91,19)/(91,56)）；气泡 Panel#15.22 @(300,47) 四行居中于 (383,117)；累積獎金 20px 0x4F35B1 @(77,193) / 奖池 20px 0xE0202A @(77,228)；玩家头 Panel#15.25+角色 @(x+20,y+30)、所持号码 Panel#13 两位数字（x+54+40k，两行 y+15/y+45）；开出的号码球 Panel#15.37+d @(286,405)/(358,405)，球面大数字 Data#517.8+d @(300,220)/(340,220)；中奖爆炸 Panel#15.24 圆心 (320,200) + 角色名 28px 红字 0xE0202A @(320,180)；没中爆炸 Panel#15.23 圆心 (320,200) + SORRY/累積 文案；彩带 FLC#17 @(205,0)。层级按原版：玩家框 → 号码球/大数字 → 爆炸/中奖名 → 彩带（球在框上，爆炸盖大数字）。开奖期间鼠标/滚轮/键盘操作被屏蔽。
- 代码：`src/game/board.h` 新增 `LotteryDraw` 结构体、`lotteryDrawActive()/lotteryDraw()/debugGiveTicket()/debugLottery()` 与私有 `advanceLotteryDraw()`；`board.cpp` 重写 `drawLottery()` 与新增 `advanceLotteryDraw()`，`endTurn()` 在日期推进到 15 号时调用，`update()` 在开奖激活时冻结并推进；`reset`/读档清空开奖状态。测试参数：`--ticket P:N`（可重复，给该玩家号码 N，同时奖池 +1000）与 `--lottery-draw <stage>`（立即开奖并跳到阶段 0..6，spin 额外拨 30 帧、其余 12 帧，用于截图）。
- 验证（构建通过）：
  - 中奖（p0 持 1..12，共 12 张 ≥11）：`--skip-setup --seed 12345 --ticket 0:1..0:12 --lottery-draw N --sim 0 --shot ...` → 阶段 0..6 截图显示气泡字、摇奖机、号码球 09、爆炸中奖名「阿土伯」、女郎举牌（奖池上移）、彩带。
  - 没中（`--ticket 0:1`，seed 12345）：阶段 0..5 截图显示 SORRY/累積 爆炸文案与主持哭帧 #15.4，号码球压在玩家框上、爆炸盖住球面大数字。
  - 真实流程：`--auto 1 --seed 12345 --date 2026-12-14` + `--ticket 0:1..0:12 --sim 3000` → date 2026-12-15、pool=0、sold=0、p0 cash 60000→72000（12 张中奖得 12,000）且随后恢复行动（sim 3800 已移动到 node 102）；另用 `--ticket 0:1 --ticket 1:2` 验证未中奖时奖池 2000 与号码保留、开奖结束后恢复。
  - 回归：`--auto 1 --seed 12345 --sim 2500` → p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 `--seed 7 --sim 60000` 约 159ms。
- 简化/未做：开奖音效 #57/#58 与 MIDI09 未接；开奖各阶段语音已入队（17,18,19,20+角色,32/33,34）；`--lottery-draw` 仅供测试；15 号开奖与月结报告的先后关系未作专门对齐。
## 里程碑 0.78：面板悬停帧、按钮音效与主题音乐修正

- 参照 `12-audio.md` §1.2/§2.2 与 `09-ui-layout.md` §7.7：乐透购买场景改回 MIDI07，乐透开奖全屏画面期间切到 MIDI09（原实现购买误用 MIDI09）；节日音乐保持最高优先。
- 银行面板（`src/app/main.cpp`）：新增 `gBankHover`；董事长室「週轉現金/歸還款項」悬停用 Panel#23.17（普通 16），EXIT 悬停用 23.19（普通 18）；大厅窗口/贷款纸/还款纸/EXIT 与房间按钮悬停切换播放 UI#0；点击进入窗口/週轉/歸還/EXIT 以及 Enter/Esc 确认取消补 UI#1/#2/#4，週轉停牌时 UI#3。
- 魔法屋：`MagicUiState` 新增 `hoverCast`，鼠标悬停「施法！」用 Panel#23.17（普通 16）；点击跳过开场补 UI#1。
- 探视画面：候选床位/牢房与确定/取消按钮悬停切换播放 UI#0。
- 设施类型选择：点击补 UI#1。
- 验证：构建通过；悬停帧与按钮音效属鼠标交互路径，无头模式无法直接截图，已核对帧尺寸一致（Panel#23.16/17 = 114x40、23.18/19 = 80x40）；回归 p0 与长跑 163ms 通过。
## 里程碑 0.79：地图物件 FLC 与音效补齐

- 依据 `11-map-effects.md` §4.2 与 `12-audio.md` §2.4：
  - 恶犬：步行被咬 → Data#532 白煙打鬥（38×114ms，Effect#93）@(0,40)；騎車 → Data#552（18×71ms，Effect#85）@(0,40)。
  - 地雷 / 定時炸彈爆炸 → Data#525 小爆炸（8×114ms，Effect#82）@(0,40)。
  - 點券格 10/11/12 → Data#537 點券翻轉（31×39，14×71ms，Effect#98）@(204,180)；卡片格 13 → Data#536（28×40，14×71ms，Effect#99）@(208,180)。
  - 禮物拾取 Effect#35；寶箱拾取 Effect#36。
- `src/game/board.h`：`FxAnim{res,sfx,x,y}` 队列与 `queueFxAnim()`；`takeFxAnim(res,sfx,x,y)` 带屏幕位置；煙花仍為 Data#523 @(0,40)（`queueUpgradeFireworks`）。
- `src/app/main.cpp`：FLC 疊層記錄 `(festAnimX,festAnimY)` 並按位置 blit；地圖 FLC 音效不再依賴動畫開關（關閉動畫仍播放 Effect）。
- 验证：构建通过；事件 10/13 headless 正常（得 50 點券 / 查封卡）；回归 p0 仍為 node=102 cash=60000 deposit=90000 points=68；长跑 seed 7 / 60000 步 164ms。
## 里程碑 0.80：查询界面资产页字号对齐原版

- 依据 `09-ui-layout.md` §7.10 与 `rich4.asm` 信息画面（fcn_00423070，:13801/:13816..14090）：
  - 资产页标签改为 20 px 黑字（不加粗），文字 `現金/存款/貸款/總資產`、`股票/點券/保險/企業`。
  - 数值自 22 px 改为原版 28 px：现金/存款/贷款/总资产 右对齐 x=330，股票/点券/保险/企业 右对齐 x=602；
    土地/连锁店/房屋/设施的 `×N` 计数同样为 28 px，右对齐 x=250。
- `src/app/main.cpp` `renderInfoUi()`：字号与 align 调整；截图验证 `--info-ui 1 --info-page 0` 显示 28 px 数值与 20 px 标签；地产/股票页仍为 16 px。
- 验证：构建通过；回归 p0 仍为 node=102 cash=60000 deposit=90000 points=68；长跑 seed 7 / 60000 步 158ms。
## 里程碑 0.81：建设服务与机器工人空地设施类型选择

- 依据原版反汇编 `rich4_asm\rich4.asm`：fcn_0040b110 (:4570-4674) 与 fcn_00440aac (:84134-84211)，参考 `game.ts` buildEmptyPlot：人类在空地设施上免费加盖/建设时应弹 5 选 1 设施类型选单（0..4 = 公園/旅館/購物中心/加油站/研究所，不可取消）；AI 在自己的地块随机 1..4，在他人地块建公園（0）。
- `src/game/board.h`：新增 `finishConstructionPick(int ci, int instance, bool controller, bool built, bool capped)`；新增 4 个字段 `m_askFreeBuild/m_askFreeSecond/m_askFreeCompany/m_askFreeTool9`。
- `src/game/board.cpp`：
  - `freeBuildAt` 设施空地：人类 → 打开 `AskKind::FacilityType`（保存免费标志，不扣费）；AI → 按地块归属选型。
  - `pickAt` 建设服务分支：选地后若打开设施类型选单，记录公司/是否为控制者二次加盖并把剩余流程延后到 `finishConstructionPick`（收工程费、认购股份、`applyLandingGod`）；工具 9 空地设施：人类打开同一选单，AI 按规则选型。
  - `chooseFacility`：处理免费加盖/工具 9/建设服务选型；工具 9 消耗道具并返回 Idle；付费选型按地价/设施地价×物价指数收费，保留天使/福神额外加盖。
  - `openFacilityMenuForTest`、`settleFacility` 付费选单入口清零免费标志。
- `src/app/main.cpp`：无头 `--answer` 支持 FacilityType 的 `0`..`4`；`--company` 调用移到 `--company-set` 应用之后，避免调试覆盖顺序问题。
- 验证：构建通过；控制者建设服务（`--company-set 1:1:11:100 --own-fac 1:1:0:0 --company 1 --pick 4001 --drive --answer 2`）→ F1 lv2 type2（購物中心）现金不变；冻结菜单截图显示 5 个设施类型图标；非控制者（控制器 p1）→ 现金 60000→56000（工程费 4000）、F1 lv1 type3；机器工人 9（`--give-tool 0:9 --usetool 9 --pick 4001 --answer 4`）→ F1 lv1 type4（研究所）；AI 自己的空地 → lv2 随机类型；回归 p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 seed 7 / 60000 步 156ms。
- 说明：AI 非控制者建设服务不选他人空地（`aiBestBuildPlot` 只挑自有地块）与原版 `fcn_0040b455` 行为一致（02 §5：电脑在自己的普通住宅用地/大块地里取最大值；人类才可任意选地）。（天使/福神/魔法屋空地设施类型选单已由 M0.86 补齐。）

## 里程碑 0.82：银行账户卡滑入动画

- 依 `09-ui-layout.md` §7.7：进入银行场景时账户卡从 x=640 每 50ms 左移 40px 滑到 x=440（共 5 步 / 约 250ms）。
- `src/app/main.cpp`：新增文件级 `gBankCardDx`（无头截图默认 0）；银行场景 `Panel#23.15` 账户卡及其角色名/現金/存款/貸款 标签与金额按 `cardX = 440 + gBankCardDx` 平移；交互主循环在进入 `BankCounter/BankChairman` 时记录 `bankSlideStart`，以 `gBankCardDx = max(0, 200 - (elapsed/50)*40)` 计算偏移，离开银行场景归零；新增截图测试参数 `--bank-card-dx <0..200>`。
- 验证：构建通过；`--bank-card-dx 120` 截图中账户卡与文字整体右移 120px，`--bank-card-dx 0`/未指定时与原银行大厅截图一致；回归 p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 seed 7 / 60000 步 154ms。
- 已知差异：银行场景内日历（原版 x=440,y=280 随卡滑入）尚未在该场景单独绘制（既有简化，本次未改）；滑入期间未屏蔽鼠标点击。

## 里程碑 0.83：银行侧栏日历随账户卡滑入

- 依 `09-ui-layout.md` §7.7：银行侧栏由账户卡 (x,0) 与日历 (x,280) 组成，从 x=640 滑到 x=440；M0.82 只滑入了账户卡，本轮补上日历。
- `src/app/main.cpp`：
  - 把原 `if (viewGroup == 0 || viewGroup == 2)` 的日历绘制块（日视图/月视图，Panel#2、节日 RAW16 图、年/月/星期/日文字）提取为 lambda `drawCalendar(int dx)`，所有 x 坐标加 `dx`；普通 HUD 调用 `drawCalendar(0)`，行为与之前一致。
  - 银行场景在账户卡与金额文字之后调用 `drawCalendar(cardX - 440)`，日历与 `Panel#23.15` 账户卡使用相同偏移（x=440+gBankCardDx），并受 `--bank-card-dx` 测试参数控制。
- 验证：构建通过；`--company-set 1:1:7:500 --bank-at 1 --drive --bank "finish" --sim 2` 截图中账户卡下方 (440,280) 显示日历（2026 / 12月 / 星期五 / 18）；`--bank-card-dx 120` 时卡与日历同步右移 120px；普通 HUD 截图与改动前一致；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 seed 7 / 60000 步 159ms。
- 遗留：银行滑入期间仍未屏蔽鼠标点击（M0.82 已记）。

## 里程碑 0.84：银行侧栏滑入期间屏蔽鼠标点击

- `src/app/main.cpp`：事件循环内新增 `bankSlideLocked()` lambda：当处于 `BankCounter/BankChairman` 场景、进入该场景至少经过一帧（`wasBankScene`）且 `SDL_GetTicks() - bankSlideStart < 250` 时返回 true（对应 x=640→440、5 步×50ms 的滑入过程）。
  - 左键按下处理：在打开帮助/选项之后、通用点击处理之前判断 `bankSlideLocked()`，为 true 时清 `mouseDown` 并忽略本次点击（不播按钮音效、不触发银行按钮/窗口/面板切换）。
  - 右键松开处理：同样在 `bankSlideLocked()` 时忽略（不会误关银行场景）。
- 验证：构建通过；银行大厅/董事长室/回归/长跑均不受影响（p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；seed 7/60000 步 165ms）；滑入期间点击屏蔽属交互时序行为，无头模式无法直接模拟，为代码路径核查。
- 遗留：滑入期间键盘输入未屏蔽。

## 里程碑 0.85：查询界面按钮按下帧与翻页热区

- 依 `09-ui-layout.md` §7.10：Panel#9.6 = EXIT 按下、9.12 = 分类按钮按下 97×40、9.7/9.8 = 上/下翻页按下 30×30。
- `src/app/main.cpp`：
  - `InfoUiState` 新增 `int press = -1`（0..2 分类按钮、3 EXIT、4 上翻页、5 下翻页）。
  - `renderInfoUi()`：分类按钮按下时先叠 Panel#9.12 于 (12, 282+64i)，文字右/下各移 1px；EXIT 按下帧 9.6；地产页按下翻页时叠 Panel#9.7（上，595,370）或 9.8（下，595,418）。
  - 交互点击（分类按钮、EXIT、上/下翻页）设置 `press`，左键松开清除；翻页热区按 §7.10 调整为上 (594..628, 370..404)、下 (594..628, 418..452)。
  - 新增截图测试参数 `--info-press <0..5>`。
- 验证：构建通过；`--info-ui 1 --info-page 0 --info-press 1/3` 与 `--info-page 1 --info-press 4/5` 截图确认分类按钮/EXIT/翻页按钮按下帧位置（翻页箭头高亮对齐原底图）；不带 `--info-press` 的资产页截图 hash 与 M0.80 一致（28516FE586E5）；回归 p0 不变；长跑 seed 7/60000 步 156ms。

## 里程碑 0.86：天使/福神/魔法屋在空地设施上的人类选型

- 依原版 `rich4_asm\rich4.asm` `fcn_0040b110`（:4570-4674）→ `fcn_00440aac`（:84134-84211）/ `fcn_0043fae4`（:82901）：人类在空地设施上获得免费加盖时先弹 5 选 1 设施类型选单，AI 按原版（设施主人 == 当前玩家 → `rand()%4+1`，否则类型 0 公園）。
- `src/game/board.h`：新增 `m_magicFreeBuild / m_magicFreePi / m_magicFreeGid / m_magicFreeSay`，记录待完成的免费选型。
- `src/game/board.cpp`：
  - `magicUpgradeAtNode()` 设施空地且目标为人类（`!m_players[pi].ai`）时打开 `AskKind::FacilityType`（清空免费/建设服务标志，记录魔法来源），返回 true；AI 仍按归属随机/公園并建立。
  - `chooseFacility()` 识别 `m_magicFreeBuild`：按所选类型建立（`f.type=type; f.level=1`）、按来源显示「天使/大福神/小福神顯靈 加蓋一層房屋！」（非福神/天使如魔法屋则只显示「加蓋一層房屋！」）、福神触发反应台词 event[0|1]；随后 `AskKind=None`、`Phase=Settle`。
  - `answer()` 在 `applyLandingGod()` 后若进入 `FacilityType` 询问则提前返回（保留询问，不重置阶段）；`chooseMagic()` 在 `applyMagic()` 后同样保留 `FacilityType` 询问；`applyMagic()` 魔法 5 遇人类选型时提前返回（暂停其余目标）；`openFacilityMenuForTest()` 清理 `m_magicFreeBuild`。
  - `announce()` 对无神明来源（魔法屋）不再误报「小福神顯靈」，改只显示「加蓋一層房屋！」。
- `src/app/main.cpp`：无头 `--answer` 通用分支与 FacilityType 分支都支持 `;` 分隔的多步答案（如 `"y;2"`：先回答购买询问，再选设施类型）。
- 验证（构建通过）：
  - 人类天使：`--give-god 9 --settle-fac 1 --drive --answer "y;2"` → `facstate: F1[o1 lv1 t2]`，讯息框「天使顯靈 / 加蓋一層房屋！」。
  - 人类大福神：`--give-god 4 --settle-fac 1 --drive --answer "y;3"` → `F1[o1 lv1 t3]`，反应气泡「福氣啦！」。
  - 魔法屋魔法 5（就地加蓋房屋）：`--stand 85 --debug-magic 0:-1 --drive --magic 5 --answer 2` → `F1[o0 lv1 t2]`，`log: 阿土伯 就地加蓋房屋`。
  - AI 天使：自己的空地 `--auto 1 --give-god 9 --settle-fac 1` → `F1[o1 lv1 t1]`（随机 1..4）；他人空地 `--own-fac 1:2:0:0` → `F1[o2 lv1 t0]`（公園）。
  - 回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 seed 7 / 60000 步 153ms。

## 里程碑 0.87：抢夺卡人类选择对方卡片/道具窗口

- 依 `04-cards.md` §3.13 / 原版 `fcn_0044192a`：人类对另一名玩家用抢夺卡（13）时，先弹出“对方的卡片与道具”窗口（Panel#11.0@(14,70) 卡片 5×3、Panel#11.1@(14,270) 道具 5×3，卡名 20px 白字黑边、道具图标锚点与 ×数量同自有面板），再点选要抢走的一张卡或一件道具；右键/Esc 取消（返回 0，不消耗抢夺卡）；AI 保持取第一张卡 / 第一件道具。
- `src/game/board.h`：`AskKind::StealPick`；公开 `chooseStealCard(int slot)`、`chooseStealTool(int toolId)`、`cancelStealPick()`、`stealTarget()`；私有 `m_stealTarget`。
- `src/game/board.cpp`：
  - `pickAt()`：人类 `cid==13` 且目标是玩家实例 `0x8000|(1<<k)` 时不立即结算，设 `m_stealTarget=k`、`m_askKind=StealPick`、`Phase::Ask`、清 `m_pickCard`。
  - `applyCardTarget()` case 13：AI 路径补 `updateHostility(t, m_current, kCardPrices[返回值] * m_priceIndex)`（返回值=卡 id 或道具 id，原版用返回值查卡片价格表），道具改用 `consumeTool(t, tid, true)`。
  - 新函数：`chooseStealCard`（`consumeCard(t,id)`→`receiveCard(cur,id)`（满手丢最便宜）→敌意（卡 id 查价表）→最后才 `consumeCard(cur,13)`（若满手时抢夺卡已被丢弃则静默无事，原版 Q11））；`chooseStealTool`（`consumeTool(t,id,true)`→`receiveTool(cur,id)`（每种上限 9）→敌意（道具编号查卡片价格表）→最后消耗抢夺卡）；`cancelStealPick` 回收 Ask 状态回 `Phase::Idle`。
- `src/app/main.cpp`：渲染 `askSteal`（卡片格 y 75 起、道具格 y 275 起，悬停格高亮 1400+slot / 1500+toolId）；左键点格→`chooseStealCard/Tool`；右键与 Esc→`cancelStealPick`；无头 `--answer` 支持 `c<slot>` 选卡、`t<id>` 选道具、`n`/`x` 取消；隐藏 YES/NO 按钮与按钮悬停提示。
- 验证（构建通过）：
  - 卡片：`--give-card "0:13,0:1,0:2,1:7,1:9" --usecard 13 --pick 32770 --answer "c1" --drive` → p1 卡片 2→1、p0 3→3（收到后被消耗抢夺卡）、p1 `host=160,0,0,0`（卡 9 价 160）。
  - 道具：`--give-tool "1:3" --answer "t3"` → p1 地雷 2→1、p0 地雷 1→2、p1 `host=35,0,0,0`（道具 3 查卡价表 35）。
  - 取消：`--answer "n"` → p0 卡片 2（保留 13）、p1 卡片 2、无敌意。
  - 窗口截图 `build/shot_m87_window.png`：对方卡片 4 张（改建卡/天使卡/冬眠卡/請神符）在 (14,70)，道具 6 种在 (14,270) 含 ×数量。
  - 回归 p0 `node=102 cash=60000 deposit=90000 points=68`；长跑 seed 7 / 60000 步 153ms。
- 尚未做：生日（命运 5）仍使用 M0.74 自绘列表面板（原版同为 fcn_0044192a，可后续改用本次窗口素材，不可取消）。

## 里程碑 0.88：命运 5 生日选卡改用原版共享选卡窗口

- 依原版 `rich4.asm` 生日调用（~100275–100364）与 `fcn_0044192a`（85434–85583）：`fcn_0044192a(target, current, mode)`，mode=0（生日）只显示对方卡片网格 `Panel#11.0` 于 (14,70)，mode=1（抢夺卡）另显示道具网格于 (14,270)；生日标题 `向%s收一張卡片` 20px 白字黑阴影（`fcn_0044f9d8` 0x14/0xF0F0F0/0x101010，`fcn_0044fabc` 坐标 (24,10)；本作因 HUD 工具列占顶部改画在 (24,50)），调用方不检查返回值即进入下一名给卡者 → 不可取消；AI 仍随机取卡。
- `src/app/main.cpp`：
  - `askBday` 渲染由 M0.74 自绘深色列表改为原版布局：先画标题 `向<给卡者>收一張卡片`（20px 白字 + 黑阴影），再 `Panel#11.0` 画在 (14,70)，按 `game->birthdayHand()` 5×3 格以 20px 白字黑阴影写卡名（点击区 (19+80c, 75+56r) 80×56，悬停高亮 `800+k`）。
  - 鼠标点击改为同一格公式（col/row）校验 `k < hand.size()` 后 `game.chooseBirthdayCard(k)`；悬停热区同步改为 5×3 网格。
  - 右键对 `BirthdayCard` 不再播放取消音效/不取消（新增空分支）。
  - 键盘 1..9 与无头 `--answer` 行为不变（`n` 保持界面、数字/y 选卡）。
- 验证（构建通过）：
  - 列表窗口截图 `build/shot_m88_bday_list.png`：Panel#11.0 于 (14,70)，三张卡名（均富卡/购地卡/改建卡）按格中心排布，标题「向孙小美收一張卡片」画在 (24,50)，位于工具列下方、面板上方。
  - 选卡：`--give-card "1:1,1:3,1:7,2:9" --fate 5 --drive --answer "2;1" --sim 5` → p0 cards 0→2、p1 3→2、p2 1→0。
  - 不可取消：`--answer "n"` → p0 cards=0、p1 cards=2，截图仍显示选卡窗口。
  - 回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 seed 7 / 60000 步 152ms。

## 里程碑 0.89：投降（認輸）与死神召唤

- 规则：玩家投降即破产；若在世人类 >1 且其他在世玩家 >1，则召唤死神（神明 15）附身指定他人 7 天；只有一名在世人类时直接破产，不出现对话。
- `src/game/board.cpp`：新增 `surrenderCurrent()`（进入 `AskKind::SurrenderDeathGod` 阶段 0，入队语音 42；不足多人类条件时直接 `bankrupt(m_current)+endTurn()`）、`chooseDeathTarget(int)`（阶段 1 校验候选，入队语音 44 并进入阶段 2）、`surrenderDeathDecline()`（拒绝，入队语音 45，自身破产并结束回合）、`finishDeathGodCast()`（`attachGod(target,15)` 后自身破产并结束回合）；`answer()` 处理阶段 0 的 YES/NO，阶段 1 为确认施法（18 帧×71ms，默认约 1.75s）后调用 `finishDeathGodCast()`。
- `src/app/main.cpp`：新增 `SurrenderUiState` 与 `gSdUi`；渲染分支复用魔法屋画面（Panel#18.0 魔法阵与占卜师、Panel#18.8 台词板、Data#440 YES/NO，阶段 1 为带序号的目标列表；语音 42/43/44/45）；鼠标/键盘/悬停/右键处理；交互循环在阶段 2 以 FLC 时长推进并结算。
- 选项面板 `renderOptionsUi()`/`optionsUiClick()` 在 (PX+20,PY+182) 新增自绘“投降（認輸）”按钮，点击调用 `surrenderCurrent()`。
- 测试参数：`--humans N`（前 N 名玩家为人类，默认 1）、`--surrender`（让当前行动者尝试投降）。
- 验证：`--humans 2 --surrender --drive --answer "y;2" --sim 180` → `voice 42,43,44`、日志“死神 附身 钱夫人！…”“阿土伯 破产了！”，p0 `active=0`、p2 `god=15 godDays=13`；`--answer "n"` → `voice 42,45`、p0 破产无人附身；单人类 `--surrender` → 直接破产无对话框；截图 `build/shot_m89_confirm.png`、`build/shot_m89_target.png`、`build/shot_m89_options.png`；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`，长跑 seed 7/60000 步 157ms。

## 里程碑 0.90：乐透选号画面动效与台词

- 依 `09-ui-layout.md` §7.8：选号画面 `Panel#12.0` 上补闪灯 `Panel#14` FLC（`(8,8)` 循环）、女郎眨眼（帧 3/4/3 @ `(273,63)`，100ms 定时 1/32）与说话嘴型（帧 5/6 @ `(273,105)`，语音播放中）。
- 对话框 `Panel#12.8 @ (360,20)` 改按原版台词：默认“哈囉！一券在手，希望無窮！”，悬停空号“NN 號，要買這張嗎？”，悬停已售号“NN 號已經售出了，換一個號碼吧！”；移除原自绘“一張 1000 元 / 右鍵離開”提示与额外价格行（金额只显示在奖金条）。
- 测试参数 `--lottery-hover <n>` 强制悬停提示截图（0 默认 / 1..36 号码）。
- 验证：构建通过；截图 `build/shot_m90_after.png`、`build/shot_m90_hover.png`、`build/shot_m90_hover_sold.png`；购买 `--event 9 --drive --answer 7 --sim 5` → voice 11/13/14；离开 `--answer n` → voice 11/13/16；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`，长跑 seed 7/60000 步 158ms。

## 里程碑 0.91：右侧玩家面板四分页（原版 09 §4）

- 依 `09-ui-layout.md` §4.1–4.5：HUD 右侧大面板 `Panel#0.0..3` 四分页（0 資金 / 1 地產 / 2 股票 / 3 其他），每名玩家独立记忆分页（`src/app/main.cpp` 新增 `gPanelPage[12]`；新游戏清零）。
- 行标题按原版运行时绘制：12px 0x101010 顶左对齐于 `(450,80/145/208)`——頁0 現  金 / 存  款 / 總資產；頁1 土  地 / 連鎖店 / 設  施；頁2 總市值 / 成  本 / 經營權；頁3 點  卷 / 貸  款 / 保險期。
- 数值右对齐 x=600、顶 y=102/166/230、12px：页0 现金/存款/总资产；页1 土地+设施数 / 连锁店数 / 已建成设施数；页2 `stockValue` / `stockCostValue` / 控制企业数；页3 点券 / 贷款 / 保险 `N天`；页3 贷款≠0 且到期非当日时在 `(500,146)` 12px 顶左追加剩余天数 `N天`（`board.h` 新增公开访问器 `daySerial()`）。
- 分页标题：18px、字距 −1、居中 `(627,35/108/178/250)`，选中页 0x101010、未选 0x404040。
- 切页：鼠标点击右侧 `x≥616 && y<280` → 页 = ⌊y/70⌋（视窗组≠2；变化时播 UI 点击音并重画）；热键「上/下页」(PgUp/PgDn，hkAct 25/26) 分页 −1/+1 循环（视窗组≠2）。
- 同盟标记：`p.ally != 0` 时在 `(524,64)` 画同盟对象头像第 1 帧（大小面板通用）。
- 测试参数：`--hud-page <0..3>`（截图标模式：设当前玩家大面板分页）。
- 验证：构建通过；`--hud-page 0..3` + 测试数据截图 `build/shot_m91_p0/p1/p2/p3.png` 与 `shot_m91_p2b.png`（买入后总市值/成本均 $10,900）；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`；长跑 seed 7 / 60000 步 157ms。
- 旧差异清理：HUD 分页 16px/x=621 偏右裁剪项已按 §4.2 修正；查询界面按 09 §7.10 仅 ±10 行翻页，无逐行滚动（旧待办表述已更正）。

## 里程碑 0.92：工程车拆房补齐敌意与限制条件（05 §3.11）

- 依 `05-tools-and-shop.md` §3.11：工程车（道具 12）停下结算后拆除脚下他人建筑；梦游/住宿中不拆；若地块有主人（土地或设施），原地主对拆除者敌意 `+30×物价指数`。
- `src/game/board.cpp` `engineeringDemolish()`：增加 `sleepwalkDays != 0 || hotelDays != 0` 直接返回；土地与设施拆除分支在清零等级/类型（保留所有权）前记录 `owner = owner-1`，若为其他玩家则调用 `updateHostility(owner, m_current, 30LL * m_priceIndex)`。
- 验证：构建通过；土地拆房 `--tools 12 --usetool 12 --own-land 1:2:3 --settle-land 1 --sim 5 --shot --log 1` → `landstate: L1[o2 lv0 c0]`、p1 `host=30,0,0,0`；设施（类型 2）`--own-fac 1:2:2:2 --settle-fac 1` → `facstate: F1[o2 lv0 t0]`、p1 `host=30,...`；他人旅馆停留（`--own-fac 1:2:2:1`，p0 住宿 `hotelDays`）与 `--give-hotel 0:2` 住宿守卫下不拆除、敌意不变；回归 p0 `node=102 cash=60000 deposit=90000 points=68 sf=0`，长跑 seed 7 / 60000 步 153ms。

## 里程碑 0.93：道具使用台词与机器娃娃物件轮换

- 依 `15-reactions.md` §3.5 与 `lines.h`：`src/game/board.cpp` `useToolId()` 在成功使用道具 1..13 时调用 `toolReactionLine(m_current, 0, id - 1)`（表情 0，1 秒），补齐道具使用台词与语音。
- 机器娃娃（道具 1）：
  - `beginDollSegment()` 每走一段 `pushSfx(38)`（Effect#38 机器娃娃走路，近似原版每步循环）。
  - `handleDollArrival()` 清理节点物件前记录类型，若移除神明 1..12，则按 06 §5.2 生成成对的另一只 `spawnGodObject(partner, m_dollNode)`（1↔2、3↔4…11↔12）。
  - 飞弹/核弹爆炸清除地图物件同样记录类型并补成对生成。
- 验证：构建通过；`--tools 2 --usetool 2 --sim 5 --shot --log 1` → `[say p0 f0] 甲我凍咧`；`--tools 1 --usetool 1 --obj <1:1,1:2,...全节点>` 900 步 `doll active=0`，物件列表出现 type2（初始仅 type1 及默认物件）；AI 自动对局会使用机器娃娃，伙伴生成消耗 RNG 使 deterministic 走向变化：回归 p0 `node=101 points=130 dir=7 cash=60000 deposit=90000`，长跑 seed 7 / 60000 步 156ms。

## 里程碑 0.94：剩余界面/事件音效（12-audio §2.5）

- `src/game/board.cpp`
  - `chooseLotto()` 购买成功：`pushSfx(31)`（乐透付钱 Effect#31）。
  - `stockDividends()` 有分红时：`pushSfx(61)`（上市公司分红 Effect#61）。
  - `stockInputCommit()`：买入成交后 `pushSfx(40)`、卖出成交后 `pushSfx(41)`（12-audio §2.5 股市确定买入/卖出）。
  - `auctionBid()` 出价成功：`pushSfx(63)`；`auctionFinish()`：`pushSfx(29)`（拍卖出价/落槌）。
- `src/app/main.cpp`
  - 股市数量输入 Esc 取消与右键取消/关闭（`stockInputCancel`、关闭资讯/持股/股市）：`uiSfx(4)`（UI[3] 取消）。
  - 新游戏设置点击“确定”：**M2.04 起按原版改为过渡计时器启动时（`setupStartTransition` 后立即）播 `uiSfx(5)`**（原版 WM_TIMER `KillTimer`+`SetTimer(50ms)`、state=2 后 `push 0x46ccd0` → Effect#5，rich4.asm:6608-6618）；开局完成后不再补播；设置界面点击任何选项 `uiSfx(1)`。
  - 无头模拟循环新增 `sfx <id>` 输出（`takeSfxEvents()`），用于验证事件音效；新增测试参数 `--stock-commit S:MODE:N`（打开股市→选行→输入数量→提交→关闭），用于验证 `stockInputCommit` 的 #40/#41。
- 验证：构建通过。`--stock-commit 0:1:10 --sim 5` → `sfx 40`，p0 `deposit=88910`（10 股 × 109）；`--stock-give 0:0:100 --stock-commit 0:2:10 --sim 5` → `sfx 41`；`--event 9 --drive --answer 7 --sim 5` → `sfx 31` + `voice 11/13/14`；`--stock-give 0:0:100 --stock-div --sim 5` → `sfx 61`；`--auction 2002 --sim 800` → `sfx 63`、`sfx 29`。回归 p0 与 M0.93 基线一致（`node=101 points=130 dir=7 cash=60000 deposit=90000`）；长跑 seed 7 / 60000 步 161ms。
- 未接/待确认：月初利息 #27/#28/#60 已在 M0.32 月结报告步骤中设置（`s.sfx`）；选项/存读档/帮助/新游戏的悬停音效（M0.95 已补齐，见下）；拉霸/转盘循环 #51/#52 已由 slot 逻辑使用 #51；乐透 35–36、医院 128、NPC 123–126 仍无触发点；大富豪跑马灯属重制版新增。

## 里程碑 0.95：剩余界面悬停音效（UI#0）

- `src/app/main.cpp`（鼠标移到可交互项时播放 `uiSfx(0)`，即 12-audio §2.5 UI[0] = Effect 0）：
  - 查询界面：`InfoUiState` 新增 `hover`，悬停玩家页签、EXIT、三个分类按钮、地产页五个筛选按钮、上下翻页键时播放。
  - 交易公布栏：每帧按 `tradeUiHit` 更新 `hoverTab/hoverRow/hoverBtn`（原仅点击时更新），悬停目标变化时播放。
  - 存读档界面：槽位悬停变化时播放。
  - 帮助界面：`HelpUiState` 新增 `hover`，悬停章节与子题列表时播放。
  - 新游戏设置：悬停设置行/左右箭头/地图/角色/确定时播放。
  - 选单/格子类问答（`gAskYesHover`）：设施类型 5 格、乐透选号网格、商店卡/道具/离开/翻页、被动选择（免费/嫁祸/嫁祸目标）、生日选卡网格、抢夺卡窗口。
  - 魔法屋：12 符号悬停（`gMagicUi.hover` 变化时）播放。
- 验证：构建通过；回归 p0 与 M0.93/M0.94 基线一致（`node=101 points=130 dir=7 cash=60000 deposit=90000`）；长跑 seed 7 / 60000 步 172ms；`--info-ui 1 --info-page 1 --sim 0 --shot` 正常；`--event 9 --drive --answer 7 --sim 5 --log 1` 输出 `sfx 31`、`voice 11/13/14`。悬停音效属交互路径，无头环境未自动化。

## 里程碑 0.96：消失（出国/外星人）计数器与 FLC 对齐原版

- 依 `01-turn-and-movement.md §3.2`、`06-events-gods-places.md §2.4`、`11-map-effects.md §6.2`、`15-reactions.md §3.1` 与反汇编 `fcn_0040d375 / fcn_0040d4e5 / fcn_0040c912`：
  - `src/game/board.h`：`addDaysTransit(int pi, int days, int type = 0)`（type 0 出国、1 外星人）。
  - `src/game/board.cpp` `addDaysTransit()`：首次消失写入状态字节 `(days & 0x3f) | (type ? 0x40 : 0)`，清旅馆/医院/监狱，播 FLC `Data#558`（飞机，sfx 96）或 `Data#533`（UFO，sfx 84）于 `(0,40)`；已在消失中时低 6 位天数叠加并保留/写入外星人位。
  - `tickTurnCounters()`：回合开始先处理消失 +51 —— 位 7 到期待重现时播同一 FLC 并清零（本回合可正常行动）；否则减 1，低 6 位归零时置位 7。
  - `skipAbsentTurn()`：不再自行递减消失计数；讯息框按原版优先级 住宿→消失→坐牢→住院，文本改为 `%s住宿中/消失中/坐牢中/住院中\n\n還剩%d天！`（消失天数取低 6 位）。
  - 冬眠（+54）不可行动讯息改为 `%s冬眠中\n\n還剩%d天！`（`15-reactions.md §3.1`）。
  - 命运 6/7 传入 type（0 出国观光 / 1 外星人绑架）；企业类别 1（航空旅遊費）付款后改调 `addDaysTransit(m_current, n, 0)`（原版 `fcn_0040d375`）。
- 验证：构建通过。`--fate 7 --sim 0` → `外星人綁架 阿土伯 3 天`、p0 `tr=67`（0x43）；`--auto 1 --fate 7 --sim 1500` → `tr=65`、日志 `阿土伯消失中\n\n還剩3天！`/`還剩2天！`；`--sim 2300` → `tr=192`（0xC0 待重现）；`--sim 3400` → `tr=0` 已恢复行动。`--fate 6` → `強迫阿土伯出國觀光 3 天`、`tr=3`（位 6 未置）。`--give-hotel 0:2` → `阿土伯住宿中\n\n還剩1天！`、`hotel=128`。Data#533/558 资源存在（r4tool info）。回归 p0 与 M0.93 基线一致（`node=101 points=130 dir=7 cash=60000 deposit=90000`），长跑 seed 7 / 60000 步 165ms。
- 说明：重现/离开 FLC 经既有 fxAnim 队列（M0.79）播放；无头截图路径不消费 FLC 队列，故仅能验证资源存在与计数/讯息；住宿中 FLC 属交互动画路径。

## 里程碑 0.97：魔法屋多目标选型恢复与银行输入键音效

- 修复：`src/game/board.cpp` `applyMagic()` 以索引遍历目标；「就地加蓋房屋」（case 5）遇到人类空地设施弹出 `FacilityType` 选单时，保存剩余目标到 `m_magicRest` 与 `m_magicRestSpell` 后返回。`chooseFacility()` magicFree 分支结算后恢复并继续处理剩余目标；`resolveMagicHouse()` 与 `chooseMagic()` 开始时清空挂起状态（`src/game/board.h` 新增成员）。
- 新增多人测试钩子：`Game::debugStandPlayer(int pi, int node)`、`debugStandPlayerOnRef(int pi, uint32_t ref)`；CLI `--stand-p P:NODE`、`--stand-ref P:REF`。
- 音效：`src/app/main.cpp` 银行提示框与 ATM 输入（数字、Backspace、c、m）按原版 `12-audio.md §2.5` 播放 `Effect#7`。
- 验证：构建通过。`--stand-ref 0:4001` → p0 `node=85 ref=4001`。多目标：`--skip-setup --seed 12345 --humans 2 --stand-p 0:85 --stand-ref 3:4002 --debug-magic 10:5 --drive --answer "2" --sim 10 --log 1` → 日志 `阿土伯 就地加蓋房屋` 与 `约翰乔 就地加蓋房屋`，`facstate: F1[o0 lv1 t2] F2[o0 lv1 t0]`（F1 人类选型 2、F2 AI 随机 0）。回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 tr=0`；长跑 seed 7 / 60000 步 166ms。

## 里程碑 0.98：点击/选点/失败音效与医院监狱静音对齐

- 按 `12-audio.md §2.5` 对齐规则：
  - 地图选点（左键松开）：合法目标 `pickAt` 返回 true → `uiSfx(2)`（UI[2] 确认）；非法/未命中 → `uiSfx(3)`（UI[4] 错误）；取消（右键/Esc）沿用 `uiSfx(4)`（UI[3]）。
  - 卡片面板点击：仅点击有卡的格子才调用 `useCardSlot`；卡片函数返回 0（`useCardSlot` false）时播 `uiSfx(3)`（UI[4] 错误）；空格不响应。
  - 设施类型选单右键取消补 `uiSfx(4)`（UI[3]）。
  - 乐透选号「离开」：`Game::chooseLotto` 取消分支 `pushSfx(4)`（12-audio：离开 UI[3] = Effect#4）。
  - 道具店（Shop）与医院/监狱探视（Bail）画面左键不再播全局点击音 `uiSfx(1)`，并移除探视画面自有的选择/确认/取消音效（12-audio：这三个画面没有点击音效，只有音乐和语音）。
- 验证：构建通过；`--skip-setup --seed 12345 --event 9 --drive --answer n --sim 5 --log 1` 输出 `sfx 4`、`voice 11/13/16`；回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 tr=0`；长跑 seed 7/60000 步 176ms。鼠标悬停/点击音效与卡片失败音效属交互路径，按代码核对。

## 里程碑 0.99：股市面板按钮按下态与悬停音效

- 按 `09-ui-layout.md` §7.6（按钮矩形：页签 (16,9)–(124,39)、買進 (128,9)–(198,39)、賣出 (202,9)–(272,39)、公司資訊 (276,9)–(410,39)、EXIT (552,8)–(623,40)）“按下有「按下」效果（同 §7.2：内容右下移 1 像素、上边和左边压暗）”。
- `src/app/main.cpp`：新增 `kStockBtnRect[5][4]`、`stockBtnAt()`、`gStockBtnHover`/`gStockBtnPress`；股市列表页按钮文字按下时右下移 1px 并用半透明黑压暗按钮上边/左边 1px；鼠标按下时记录命中的按钮，松开/离开股市/切换页面或打开输入/公司资讯时清除；鼠标移动悬停于任一按钮时播 UI[0]（Effect#0）。新增 `--stock-btn-press <0..4>` 截图测试参数（`--open-stock` 时强制按下态）。
- 验证：构建通过；`--open-stock --stock-sel 0 --stock-btn-press 0/1/4 --sim 0 --shot` 截图与基线对比确认页签/買進/EXIT 文字右下移与上/左边压暗；回归 p0 `char=4 node=101 ref=0 cash=60000 deposit=90000 ... points=130 ... dir=7 sf=0 tr=0`；长跑 seed 7 / 60000 步 152ms。
- 已知差异：推/松开交互与悬停音效需真实鼠标操作，无头模式仅验证绘制；其余面板按钮音效/按下帧仍未接。

## 里程碑 1.00：转盘画面（旅馆/购物中心/航空/保险）

- 依 `02-property-bank-bankruptcy.md` §4.4、`09-ui-layout.md` §6.5、`12-audio.md` §2.5：
  - 他人停留的旅馆/购物中心（1/2 类）改走转盘：进入收费分支先播 Effect#55，再做免收判定（同盟/地主外出/查封，免收时不转）；Data#517.5 对话框（锚点 (220,140)）显示「X的旅館／請進來休息…」等四套文本，Panel#(68+kind) 轮盘（锚点 (220,320)，帧号 2+当前格）由天使逐格转动，停止后天使换按下帧；无动画/无头模式直接取停止格结算。
  - 轮盘四张表（12 格，0xFF 记为空 ·，原版 `ref_00475d0c`）：航空 `[1,·,0,·,1,·,2,·,3,·,2,·]`；旅馆 `[·,·,1,·,·,4,·,3,·,·,2,·]`；购物中心 `[1,·,6,·,5,·,4,·,3,·,2,·]`；保险 `[5,·,3,·,30,·,20,·,15,·,10,·]`；结果从停止格起顺时针取首个非空值（电脑停止帧 39 → 从 `(start+3)%12` 起）。
  - 航空公司（类别 1）：控制者本人不出转盘；他人停留且控制者未破产时转盘，0 → 「不用出國！」不扣费，n>0 → 旅遊費 = 地价×n×物价指数（付给企业控制者）、消失（出国）n 天，付款后按原版播付款反应台词。
  - 保险公司（类别 4）：控制者本人转盘得免费投保天数；他人转盘得天数并付保險費 = 地价×n×物价指数。
  - 旅馆/购物中心：消费倍数 n 走原结算（旅馆住宿天数/住院入狱出国理赔、购物中心金额×物价指数、福神/财神/穷神/天使等修正）；调整后费用为 0 时不触发免费/嫁祸卡询问。
  - 转盘期间屏蔽地图/工具列/键盘等输入，播放 Effect#52 循环音；转动节奏为参考实现 `wheel.ts` 的 36ms/帧、1/2/3/4 减速节拍 12 格、结果保持 40 帧。
- `src/game/board.h/.cpp`：新增 `wheelPending/wheelKind/wheelName/wheelStartCell/finishWheel` 与私有 `startWheel/settleFacilityAfterWheel`；`resolveCompany` 的航空公司他人、保险公司本人/他人改为挂起转盘后 return，原有反应台词移入 `finishWheel`；`resolveLanding` 在转盘挂起时延迟 `applyLandingGod/engineeringDemolish` 到结算后执行；设施收费分支的 Effect#55 由 `payFacilityFee` 提前到 `settleFacility` 免收判定之前（02 §4.4）。
- `src/app/main.cpp`：`runWheel/wheelLine/WheelUiState/renderWheelUi`、`--wheel-ui <kind>:<cell>[:pressed]` 截图参数、无头 `--sim` 自动完成挂起转盘、交互主循环轮盘计时/输入/音效/渲染。
- 验证：构建通过；`--wheel-ui 1:4:0` 与 `2:7:1` 截图确认 Dialog 文本/轮盘面板/天使帧与按下帧；`--own-fac 1:2:1:1 --settle-fac 1 --anim 1` 旅馆 → `wheel kind=1 start=8 stop=39 cell=2 value=1`、现金 60000−400=59600、hotel=128；航空公司（`--company-set 1:2:1:500 --company 1 --anim 1`）→ 旅遊費 500、tr=1；保险公司他人 → 保險費 2500、ins=5、反应「真衰∼」；保险公司本人 → 「臺灣人壽 保險 免費加保 5 天」、现金不变、ins=5。
- 回归 p0 `char=4 node=101 ref=0 cash=60000 deposit=90000 ... points=130 ... dir=7 tr=0`；长跑 seed 7 / 60000 步 166ms。

## 里程碑 1.01：过路费/设施费文案、提示队列与神明修正对齐

- 依 `02-property-bank-bankruptcy.md` §3.3–3.7、§4.3–4.4 与参考核心 `game.ts` collect：
  - 收费流程改为与参考相同的顺序：先显示收费提示，再走神明修正、敌意、被动卡、死神代付；提示用新通知队列 `pushNotice` 逐条显示（前一条 1.5s 结束后下一条，期间 `Phase::Settle` 等待队列清空）。
  - 过路费：地主可收条件（非本人/非同盟）、死神代付（死神 14/15 附身者代付并提示「由X賠償」）、同盟分成（同名地块合计或连锁 2000×数量，按 allyPart/total 拆给地主与同盟）、敌意仅计实际归属部分 ÷100；不再显示旧的简化「付过路费」文案。
  - 设施费（加油站 `500×车辆倍数×骰子点数×物价指数`，车辆 0/3 不收费）、旅馆住宿费、购物中心金额：补齐收费前缀提示（`地名 + 地主名 + 请付N元`、`休息N天/費用M元！`、`消費金額為 N倍=M元`）；旅馆/购物中心先播 Effect#55、免收时不转盘。
  - 免收提示 9 种原因（查封、同盟、死神、住宿、消失、坐牢、住院、冬眠、梦游）各带原文案并触发「幸运」反应（event[13]）。
  - 财神/穷神修正：小财神减半、大财神免付、小穷神加付 50%、大穷神加倍，各带原文案；修正为 0 时触发幸免反应。旧的 7/8/15 号神归零处理已移除。
  - 过路费/设施费的免费卡、嫁祸卡询问保留原顺序（在敌意之后、付款之前），相关气泡文案改走同一提示队列以保证按序显示。
- `src/game/board.h/.cpp`：新增 `pushNotice/ownerFeeExempts/godModifyFee/deathPaySubstitute/completeFacilityPayment` 等私有函数与 `m_noticeQueue`；重写 `payLandToll/payFacilityFee/settleLand/settleFacility/settleFacilityAfterWheel` 相关收费分支；多处 `m_message.clear()` 时清空队列。
- 验证：构建通过；过路费（付 1200、敌意 12、反应「哇∼真歹命！」）、大/小财神/穷神修正、住宿中地主免收（幸运反应）、购物中心转盘（kind=2 value=1，60000→59600）、旅馆转盘（讯息「休息1天 費用400元！」、住宿费+敌意 24）、免费卡（先提示 7500 元后「使用免費卡，免付過路費」、敌意仍 75）均通过；加油站 type3 路径无 CLI 可设 vehicle 仅代码核对。
- 回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 162ms。

## 里程碑 1.02：15 日分红表与乐透开奖顺序修正

- 依 `01-turn-and-movement.md` §4.2 第 12 步（日 == 15 时先 `fcn_0042ba97` 上市公司分红表，再 `_rich4_ui_letou_kaijiang_entry` 乐透开奖）：此前 `endTurn` 在 15 日立即调用 `drawLottery()`，导致乐透开奖覆盖分红表。
- `src/game/board.h/.cpp`：新增 `m_lotteryPending`；`stockDismissDividends()` 改为 `board.cpp` 中定义的成员函数（关闭分红表（计时结束或被点击关闭）时若有待开奖则调用 `drawLottery()`）；`endTurn` 在 15 日若 `m_stockDivOpen` 已打开则只置待开奖标记；`update()` 中分红表计时归零改调用 `stockDismissDividends()`；新游戏/重置清空待开奖标记。
- 验证：构建通过；`--skip-setup --seed 12345 --date 2026-12-14 --ticket 0:7 --auto 1 --sim ... --log 2`：`sim 2300` 截图显示分红表（Panel#76.0「上市公司分紅」），`sim 2600` 截图显示乐透开奖画面（摇奖机旋转、07 号码），随后输出开奖语音 17/18/33/34（无人中奖路径，奖池与已售号码保留）；回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 165ms。

## 里程碑 1.03：加油站收费测试钩子与住院/坐牢/破产 FLC 动画

- 加油站收费（`02 §4.4`、`game.ts:2086`）核对与测试钩子：`board.h` 新增 `debugSetVehicle/debugSetDiceTotal`，`main.cpp` 新增 `--set-vehicle P:N`、`--set-dice N`。验证（`--own-fac 1:2:1:3 --set-dice 4 --settle-fac 1`）：步行（v=0）不收费；自行车（v=1）`500×1×4×PI=2000`、敌意 20；汽车（v=2）`500×2×4×PI=4000`、敌意 40；工程车（v=3）不收油费但按原版拆设施并附加敌意 30×PI。公式与参考 `vehicle && vehicle < 3 ? 500*(1<<(vehicle-1))*diceTotal*PI : 0` 一致。
- `11-map-effects §6.1/§6.3` 原版入场动画接入：`src/game/board.cpp`
  - `addDaysHospital` 首次入院 `queueFxAnim(524, 92, 0, 210)`（Data#524 救护车带 + Effect#92）；已在院者只加天数不播。
  - `addDaysPrison` 首次入狱 `queueFxAnim(538, 94, 0, 40)`（Data#538 警车 + Effect#94）。
  - `bankrupt` 播放 `queueFxAnim(555, 100, 0, 40)`（Data#555 + Effect#100，原版停 2000ms）。
- 测试钩子：`board.h` 新增 `debugAdmitHospital/debugAdmitPrison/debugBankrupt`，`main.cpp` 新增 `--admit-hospital P:DAYS`、`--admit-prison P:DAYS`、`--debug-bankrupt P`；无头循环模拟交互层消费 FxAnim 队列并打印 `fx res=.. sfx=.. at (..)`。
- 验证：构建通过；`--admit-hospital 0:3` → `fx res=524 sfx=92 at (0,210)`；`--admit-prison 0:3` → `fx res=538 sfx=94 at (0,40)`；`--debug-bankrupt 1` → `fx res=555 sfx=100 at (0,40)`。回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 174ms。
- 已知差异：FLC 播放期间未实现“第 30 / 18 帧重画人物消失”的逐帧重绘（本作住院/坐牢/消失期间本来即不绘制玩家精灵）；Data#555 后未额外停 2000ms；开局空降 FLC（Data#559+角色）未实现。

## 里程碑 1.04：卡片/道具面板按下态与松开选定

- 规则依据：`09 工具列.md` §7.2 卡片面板与 §7.3 道具面板（“按下效果：内容向右下移 1px，上/左边缘压暗 1px；左键松开时选定，不要求仍在格子内；右键松开取消”）。
- `src/app/main.cpp`
  - 新增 `gPanelPressKind`（0 无 / 1 卡片 / 2 道具）与 `gPanelPressSlot`；MOUSEBUTTONDOWN 左键在面板打开时只记录命中的有效格（有卡 / 有道具，下车按钮区不置按下态）；MOUSEBUTTONUP 左键用 `releasedPanelKind/Slot` 选定并清态，不复查松开位置；右键松开同时清按下态。
  - 渲染：按下格卡名/道具图标与数量右下移 1px，上/左边缘各画 1px `argb(0x404040)` 压暗。
  - 新增 `--panel-press <slot>`（配合 `--open-cards`）强制卡片格按下态，用于截图核对。
- 验证：构建通过；`--cards "1,3" --open-cards --panel-press 0 --sim 0 --shot build\shot_m104_press.png` 核对按下格内容右下移与边线；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 161ms。
- 已知差异：未做卡片/道具选定后的「使用%s」宣告与卡图 `Data#570+c`（1500ms）；生日选卡/抢夺（偷卡）等列表仍为按下即选定，未接入同样的按下态；道具栏“下车”按钮无按下态；卡片面板/道具面板的悬停高亮帧未实现。

## 里程碑 1.05：卡片使用宣告画面与原始 16bpp 卡图

- 规则依据：`09-ui-layout.md` §7.2 卡片使用宣告（Data#517.5 讯息框锚点 (220,129)、`使用%s` 16px 白字(0xF0F0F0)黑影(0x101010)居中 (220,129)、卡片大图 Data#(570+卡号) 165×256 顶左 (138,200)、Effect#62、停 1500ms 或松开左/右鼠标/任意键后执行卡片函数；返回 0 播错误音 UI[4] 并保持面板打开）；原版 `fcn_00441f73`（rich4.asm:22062）与人类选卡窗口 `fcn_00441baa`（rich4.asm:85661；宣告期间卡片面板仍显示在背后，由宣告函数保存/恢复 (0,40,440,480)）。
- `src/core/assets.h/.cpp`：新增 `Assets::raw555(Archive a, int res, int w, int h)` 解码原始 16bpp RGB555 图像（Data#571..600，165×256，大小 84480 字节；实测字值 bit15 恒 0、RGB555 解出正确均富卡大图），缓存于 `m_raws`，`clearCache()` 清空。
- `src/app/main.cpp`
  - 新增 `gCardAnnounce/gCardAnnounceSlot/gCardAnnounceId/gCardAnnounceStart` 与 `kCardAnnounceMs = 1500`；`beginCardAnnounce(Game&, int slot)` 记录当前玩家所选手牌并记时；`finishCardAnnounce(Game&)` 清状态并在卡仍存在时调用 `game.useCardSlot(slot)` 返回执行结果。
  - 渲染：在 `renderLotteryDraw` 之后叠加宣告画面——`assets.frame(Data, 517, 5)` 锚点 (220,129)、`使用{卡名}` 16px 白字黑影、`assets.raw555(Data, 570+卡号, 165, 256)` 顶左 (138,200)。
  - 交互：卡片面板左键松开选定改为先 `beginCardAnnounce` 并 `uiSfx(62)`（不再直接 `useCardSlot`）；宣告期间暂停 `game.update` 并拦截其它输入；1500ms 超时或任意键松开、左/右键松开调用 `finishCardAnnounceUi`（执行卡片，失败播 `uiSfx(3)` 错误音；面板保持）；右键/任意键松开均结束宣告（§7.2）。
  - 新增 `--card-announce <slot>`（配合 `--open-cards`）与 `--card-announce-end` 无头截图/执行测试参数，后者打印 `card-announce: slot=.. ok=..`。
- `src/game/board.cpp`：`Game::useCardSlot` 移除三处 `pushSfx(62)`（音效改由宣告开始处/电脑使用处触发）；`Game::aiTryUseCard` 两分支在 `useCardSlot` 成功后各加 `pushSfx(62)`（电脑卡片宣告动画未实现）。
- 验证：构建通过；`--cards "1" --open-cards --card-announce 0 --sim 0 --shot build\shot_m105_announce.png` 截图显示 Data#517.5 框 +「使用均富卡」+ Data#571 RGB555 卡图（165×256，位于 (138,200)）；`--card-announce-end` → `card-announce: slot=0 ok=1`；被动卡 `--cards "19" --open-cards --card-announce 0 --card-announce-end` → `ok=0`（面板保持打开）；回归 p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 161ms。
- 已知差异：电脑使用卡片/道具的宣告画面（Data#517.5+文字+卡图 1500ms）未实现，仅保留 Effect#62 音效；原版 1500ms 期间“点击鼠标/松开按键跳过”的精确事件语义按规则近似实现（超时/任意键松开/鼠标左右键松开结束）；道具使用人类不宣告（与规则一致），电脑道具宣告未实现。

## 里程碑 1.06 — 开局空降动画（11 §6.4 / fcn_00418c55）

- 规则：开局空降 `fcn_00418c55`（rich4.asm:32082；调用点 rich4.asm:1297 的主循环检查玩家 0x80 标志）：玩家第一回合坐标为 (0,0) 时，镜头对准其节点并播 `Data#(559+角色)`（(0,40)、flags 1、无声），角色此期间不绘制；播完坐标 := 节点。数据：`Data#559` 440×440／34 帧×42ms，`Data#563`（阿土伯）30 帧×42ms。
- `src/app/main.cpp`：新增 `StartDropState`（`active/player/time/pending[4]`）、`gDropEnabled` 与 `startDropAnim/startDropSeconds/beginStartDrop/finishStartDropPlayer/resetStartDrop`；空降为阻塞演出（期间不推进 `game.update`）：每位玩家在其第一回合开始（`game.current()` 的 `pending` 为真、`Phase::Idle`、无询问）时触发，播完清 `pending` 后继续游戏。
- 渲染：`renderFrame` 玩家循环与附身物件（host）循环跳过 `pending` 玩家（原版此时坐标为 (0,0) 不绘制）；`renderFrame` 末尾按时间算 FLC 帧（delay 缺省 42ms）叠 `Data#(559+角色)` 于 (0,40)；交互与无头跟随镜头在空降期间对准正在空降的玩家节点。
- 输入与开关：交互事件循环在空降期间忽略按键，松开任意键/鼠标即跳过当前玩家；`game.update` 门控加入 `!gStartDrop.active`；`applyNewGameFromUI` 按 `gs.animation` 启用空降；`--shot` 无头默认不启用（保持既有基准），`--load-test`/交互读档清除空降状态。
- 测试参数：`--drop-anim`（无头/模拟启用空降）、`--drop-frame <n>`（配合 `--follow 1` 强制空降第 n 帧截图，全部玩家隐藏）、`--drop-player <p>`。
- 验证：`--newgame --drop-frame 10 --drop-player 0 --follow 1 --sim 0 --shot build\shot_m106_drop.png` 显示 Data#563 第 10 帧降落中的阿土伯、地图无玩家站立；`--newgame --auto 1 --drop-anim --anim 1 --follow 1 --seed 12345 --sim 5000` 依次打印 `startdrop: player 0..3 done` 且游戏继续（date 推进、p0 行动）；回归基线 `p0 node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 153ms。
- 已知差异：`Game::init` 仍立即为所有玩家选定落点（原版落点亦在初始化时选定，仅坐标在空降后才设置），空降的 0x80 标志与 (0,0) 坐标语义未写入 Game 状态与存档（读档后不重播空降）；空降以 FLC 叠加层方式呈现，未逐帧重绘其下层画面；跳过逻辑为“松键/鼠标松开立即结束当前玩家”，与原版帧计时近似。

## 里程碑 1.07：商店（09 §7.4）滑入动画与按下态

- 规则依据：`09-ui-layout.md` §7.4 商店——Panel#10 卡片页(0)/道具页(16)；商品清单 `base+1` 222×462 @(5,10) 不透明；玩家持有格 Panel#11.0（卡片）/Panel#11.1（道具）@(227,293)；页签 `base+13` @(542,13)；EXIT `35` @(556,246)。首次进入页面：清单从 x=-222 滑入（每 tick 步长 40 递减 3），持有格从 x=640 滑入（步长 80 递减 7）；滑入中点击跳过；页签/EXIT 按下帧松开生效；持有格按下效果同 §7.2（内容右下移 1px、上/左边缘 1px 压暗，松开卖出不复查位置）；右键松开立即离开（滑入中只跳过）。
- `src/app/main.cpp`
  - 新增 `ShopSlideState`（`open/listMoving/heldMoving/listX/heldX/listStep/heldStep/pageSeen[2]/lastPage`）、`gShopTabPress/gShopExitPress/gShopPressCell/gShopSkipClick` 与 `shopSlideBegin/shopSliding/shopSlideFinish/shopSlideSync/shopSlideTick`：商店打开时清单与持有格同时滑入，换页时仅清单滑入（每页首次进入各一次），关闭商店清态；交互循环在 `game.setView` 后与 `game.update` 后同步状态、每帧推进 1 tick，并在滑入期间门控 `game.update`；滑入中点击（左键按下或左右键松开）立即结束滑入，左键跳过后的松开不触发购买/卖出。
  - 渲染：商品清单、卡片/道具行文字与悬停高亮、持有格 Panel#11 及其内容/图标/数量按 `listShift/heldShift` 偏移；页签按下帧 `base+13+1`、EXIT 按下帧 `35+1`；持有格按下格画 80×1 与 1×56 的 `argb(0x404040)` 暗边并把卡名/图标/数量右下移 1px。
  - 输入：左键按下记录页签/EXIT/持有格按下态（持有格需有卡或道具）；左键松开按按下态生效（页签换页、EXIT 离开、持有格卖出不复查位置），未按在任何控件上时按松开位置执行商品行购买；右键松开若在滑入中则只结束滑入，否则离开商店；滑入期间不计算商店悬停高亮。
  - 新增测试参数 `--shop-slide <ticks>`（配合 `--event 15` 截图冻结滑入第 N 个 tick）与 `--shop-press <cell>`（强制持有格按下态截图）。
- 验证：构建通过；`--event 15 --points 500 --give-card 0:1 --give-tool 0:9 --sim 30 --shop-slide 0 --shot build\shot_m107_slide0.png` 仅显示店主/背景（清单与持有格在屏外）；`--shop-slide 4` 清单/持有格处于滑入中途；`--shop-slide 8` 终态与改动前一致，`--shop-press 0` 显示卡格按下态；`--event 15 --points 500 --give-tool 0:9 --drive --shop "page:1" --sim 60 --shop-slide 8 --shop-press 0 --shot build\shot_m107_tool.png` 道具页清单与持有格正常；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 exit 0（约 250ms）。
- 已知差异：店主脸部 50ms 定时动画与说话/滑入分阶段（原版第 1 阶段说话、第 2 阶段滑入、第 3 阶段交互）尚未拆分，滑入与开场提示同时开始；商品行的按下态未实现（原版按下效果同 §7.2）；滑入/按下仅交互路径生效，无头驱动不模拟（测试用冻结参数）。

## 里程碑 1.08：破产流程对齐（02 §9.1/§9.3、11 §6.3）

- 规则依据：`02-property-bank-bankruptcy.md` §9.1（付款方只转出实际拿得出的钱，收款方只收实付）；§9.3 / `fcn_0040cd87` 破产流程——Data#555（10×71ms @(0,40)，Effect#100）后等待总计 2000ms；单人人类破产 → Data#556（14×71ms）Effect#101 + 输家台词 event[26] 并结束（失败）；存活人类为 0 → 结束；仅剩一人 → 胜者台词 event[24]；否则释放资产：土地/设施 owner=0、expire=0，企业经营权清除，股票全卖进乐透池，卡片/道具回池，乐透号码作废；释放的地产与设施合计 >3 块时随机抽 3 块公开拍卖（卖方=银行），逐场进行；全部结束后说破产台词 event[25]（face 2）。
- `src/game/board.h`：新增 `bankruptcyPending()/bankruptcyAuctionActive()/bankruptcyActive()/bankruptcyPlayer()`；`auctionDismiss()` 由内联改为声明；私有 `finishBankruptcy()/releaseBankruptAssets(int)/startNextBankruptAuction()`；状态 `m_bankruptPending/m_bankruptTimer/m_bankruptPlayer/m_bankruptWasHuman/m_bankruptEndTurn/m_bankruptAucQueue/m_bankruptAucActive/m_stockDivDeferred/m_humanCount`。
- `src/game/board.cpp`
  - `transfer`：`credited = amount - max(remaining,0)`，先 `bankrupt(from)` 再记 monthLoss；玩家/乐透池/企业只加 credited。
  - `bankrupt(pi)`：记录 `wasHuman`，坐标对齐节点，`active=false; bankrupt=true`，移除附身神明对象（不生成伙伴），双向解除同盟，清其他玩家对其敌意与全部个人字段，`queueFxAnim(555,100,0,40)`，`m_bankruptPending=true`、2.0s。
  - `finishBankruptcy()`：按 单人人类失败 → 人类为 0 → 仅剩一人 → 释放资产+拍卖 顺序判定；game over 分支清空 phase/ask/面板/开奖/分红状态并派发 Fx 556/101 与 event[26]/event[24]。
  - `releaseBankruptAssets(pi)`：土地(2000+i)/设施(4000+i) owner→0、expire→0；企业 controller=0；股票全卖入乐透池并回 quota/float；卡片回池、道具 1..8 回池、乐透号码清零；refs>3 时 `nextRandom()%cnt` 拒绝抽样选 3 块入拍卖队列。
  - `startNextBankruptAuction()`：逐场 `startAuction(-1, ref)`；队列清空后报破产台词，补显示 15 日被推迟的分红表（say+Effect#61+3s），并执行延后的 endTurn。
  - `auctionDismiss()` 定义（旧内联移除）并在破产拍卖时自动触发下一场；`sayReaction` 允许已破产玩家说话；`update` 顶部处理 2s 破产计时；`requestRoll`/`endTurn` 与 `stockDividends` 接入破产忙碌/推迟逻辑；`init` 统计 `m_humanCount`（`!p.ai`）；`deserializeState` 重置破产 transient 并重算人数。
- `src/app/main.cpp`：交互 `game.update` 门控在 `bankruptcyPending()/bankruptcyAuctionActive()` 时绕过 `festAnimActive/reactionHold`（让 555 播放期间计时推进）；自动存档在破产活跃期跳过（仍消费标志）。
- 验证：构建通过。`--skip-setup --humans 1 --debug-bankrupt 1 --sim 30` → `fx res=555 sfx=100 at (0,40)`、p1 active=0、gameOver=0；`--sim 150` → `[say p1 f2] 嗚∼人家一毛`（event[25]）后正常继续、gameOver=0。`--humans 1 --debug-bankrupt 0 --sim 150` → fx 555→556/101、`[say p0 f3] 愛拼才會贏！`（event[26]）、gameOver=1 winner=-1。p1 持 4 地+1 设施+股票+道具+卡片破产：全部释放，随机 3 地逐场拍卖（`AUCTION start 台北市 base=3750 seller=-1` 三次，均成交给 p3），第 4 地直接无主，设施 owner=0，拍卖结束后播放破产台词。`--humans 2 --surrender --drive --answer "n"` → 双人局投降后破产、gameOver=0。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 exit 0（约 264ms）。
- 已知差异：Data#555/556 FLC 在交互端播放、无头只打印事件，2s 等待从破产瞬间起算（不另等 FLC 播完）；单人人类失败后的原版“再来一局”对话框未实现，仅显示游戏结束横幅；破产函数末尾的音乐/重绘辅助调用（fcn_0040b93b/fcn_004553fe 等）未逐一实现；全 AI 演示模式下首位玩家破产即结束（按 humans==0 判定，与原版一致）。

## 里程碑 1.09：遥控骰子选择界面（09 §7.5、Panel#72）

- 规则依据：`09-ui-layout.md` §7.5——遥控骰子用 Panel#72.0（256×55）在 (92,300) 显示 6 颗骰面；第 i 颗（0..5）点击区 x=104+40i 起宽 30、y=314..342；进入时指针移到面板中央 (220,320)；悬停时在 (104+40i,314) 画骰面第 i+1 帧（30×29）；左键点选返回 1..6，右键取消。
- `src/app/main.cpp`
  - `renderFrame` 新增 `askDice` 分支：`blitUI(Archive::Panel,72,0,92,300)`；`gDiceHover` 0..5 时叠画 `Panel#72` 帧 `1+i` 于 `(104+40*i,314)`；DiceSelect 不再绘制通用消息框与 YES/NO。
  - 交互：进入 DiceSelect 时把指针移到 (220,320)；悬停按格计算（进入新格播 UI#0），移出面板清空；左键松开命中格调用 `chooseDiceNumber(i+1)` 并播 UI#2；右键松开 / Esc / 热键取消调用 `chooseDiceNumber(0)`（不消耗道具）；键盘 1..6 保留并补提示音。
  - 测试参数：`--dice-ui`（直接打开遥控骰子选择界面）、`--dice-hover <0..5>`（无头截图强制悬停格）；`Game::debugDiceSelect()` 测试钩子。
- 验证：构建通过；`--skip-setup --humans 1 --dice-ui --sim 0 --shot` → 仅 Panel#72.0 在 (92,300)、无消息框/YESNO；`--dice-hover 4` → 第 5 格叠画高亮骰面；`--dice-ui --drive --dice 4 --sim 2` → `dice count=1 total=4 phase=1`（选择点数 4 生效）；取消路径回到地图；回归基线不变（`p0 node=101 points=130 dir=7`），长跑 seed 7/60000 退出码 0。
- 已知差异：选择面板的悬停/点选仅交互路径可用（无头只能冻结悬停格）；选择后仍沿用现有 `Phase::Dice` 掷骰流程；右键取消仅播通用取消音。

## 里程碑 1.10：生日/抢夺选卡窗口按下态与道具面板下车格按下态（09 §7.1/§7.2/§7.3/§7.5）

- 规则依据：`09-ui-layout.md` §7.2/§7.5 共享选卡窗口（生日 `fcn_0044192a` mode=0：Panel#11.0 @(14,70)，卡片格 (19+80c,75+56r,80×56)；抢夺 mode=1：卡片 Panel#11.0@(14,70)、道具 Panel#11.1@(14,270)，点击区与按下效果同 §7.2）；§7.3 道具面板第 14 格「下车」（Panel#11.15/16 @(339,247)）按下态与松开即下车；§7.2 按下态 = 内容右下移 1px、格上/左边缘压暗 1px，左键松开选定不复查位置，右键取消。
- `src/app/main.cpp`
  - `gPanelPressKind` 扩展：`0 无 / 1 卡片面板 / 2 道具面板（slot 14=下车格）/ 3 生日选卡（slot=选卡下标）/ 4 抢夺卡片（slot=对方卡槽）/ 5 抢夺道具（slot=道具 id）`。
  - 渲染：生日卡名（3483 起）与抢夺卡片名（3505 起）加偏移与 (19+80c,75+56r) 上/左压暗线；抢夺道具图标/数量（3522 起）加偏移与 (19+80c,275+56r) 压暗线；道具面板下车格（3868 起）按下时 `Panel#11.15` 画在 (339+1,247+1) 并压暗 (339,247)。
  - 鼠标：左键按下在道具面板把「下车」格记为 kind2 slot14；新增 BirthdayCard/StealPick 按下记录（生日网格 k<hand.size()、抢夺卡片 `q.cards[s]>0`、抢夺道具按可见顺序映射 targetId 且 `q.tools[id]>0`）。左键松开：下车格 kind2/14 且机车/汽车 → `getOffVehicle()`，其余道具格 kind2 → `useToolSlot`；生日 kind3 → `chooseBirthdayCard(slot)`；抢夺 kind4/kind5 → `chooseStealCard/chooseStealTool`（均 UI#2）。右键取消仍走原逻辑并清按下态。
  - 测试参数：`--list-press <kind>:<slot>`（无头截图强制按下态，配合生日/抢夺/道具面板命令）。
- 验证：构建通过。按下/未按下截图逐像素比对：生日格 0 差异框 `(19,75)-(98,130)`（844 像素）；抢夺卡片格 0 同框；抢夺道具 id 9 差异框 `(19,331)-(98,386)`（1106 像素，即其可见行 1 列 0）；下车格差异框 `(339,247)-(418,302)`（4000 像素）。回归基线不变：`p0 char=4 node=101 ... points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 exit 0（约 245ms）。
- 已知差异：按下/松开选定仅交互路径可触发（无头用 `--answer` 直接选择、用 `--list-press` 验证绘制）；卡片/道具面板无悬停效果即按 09 §7.2；生日/抢夺点击区域沿用现有自绘网格坐标（Panel 贴图位于 (14,70)/(14,270)、格区 y 偏移 +5）。

## 里程碑 1.11：电脑使用卡片/道具宣告（09 §7.2 / §7.3）

- 规则依据：`09-ui-layout.md` §7.2/§7.3——卡片/道具使用宣告：Data#517.5 消息框锚点 (220,129)（左上 (78,47)、右缘 362、下缘 213），"使用%s" 16px 白字 (0xF0F0F0) 黑阴影 (0x101010) 居中 (220,129)；卡片另画 Data#(570+卡号) 165×256 大图于 (138,200)；宣告时播 Effect#62，显示满 1500ms 后才执行函数，任意键/鼠标松开可跳过；电脑使用卡片与道具均宣告，人类用道具不宣告。
- `src/game/board.h`：新增 `m_aiAnnounceEvents`（`std::vector<std::pair<int,int>>`，kind 1=卡片/2=道具）、`pushAiAnnounce(kind,id)` 与 `takeAiAnnounceEvents()`。
- `src/game/board.cpp`：`aiTryUseCard` 成功路径（股票卡、目标卡、直接效果卡）在 `pushSfx(62)` 后调用 `pushAiAnnounce(1,id)`；`aiTryUseTool` 成功路径调用 `pushAiAnnounce(2,id)`；`useCardSlot` 自身推送 Effect#62 的逻辑移除（M1.05 已移到主程序/电脑端）。
- `src/app/main.cpp`
  - 状态：`gAiAnnounce/gAiAnnounceKind/gAiAnnounceId/gAiAnnounceStart/gAiAnnouncePending`、`kAiAnnounceMs=1500`、`beginAiAnnounce/finishAiAnnounce`（与 M1.05 `gCardAnnounce` 同风格）；渲染在 `renderFrame` 末尾：Data#517.5 按锚点 (220,129) 绘制、`使用%s` 文本（卡片名取 `kCardNames[id]`、道具名取 `kToolNames[id]`）、卡片时叠画 Data#(570+id) 165×256 RGB555（`assets.raw555`）于 (138,200)。
  - 交互：主循环收集 `game.takeAiAnnounceEvents()` 入队，空闲（无卡片/空降/破产/游戏结束）时逐条 `beginAiAnnounce` 并暂停 `game.update`，1500ms 到期或任意键松开/左右鼠标松开结束；KEYDOWN 期间忽略、KEYUP 与其他鼠标分支同 M1.05。
  - 测试参数：`--ai-announce <kind>:<id>`（强制电脑宣告画面静态截图）；无头循环打印 `ai-announce kind=%d id=%d`。
- 验证：构建通过。`--skip-setup --ai-announce 1:1 --sim 0 --shot build\shot_m111_card.png` 显示 Data#517.5 + “使用均富卡” + Data#571 卡图；`--ai-announce 2:9` 显示框 + “使用机器工人”（无卡图）；`--skip-setup --auto 1 --seed 12345 --sim 2500` 日志出现 `ai-announce kind=2 id=4`、`ai-announce kind=2 id=1`；回归基线不变：`p0 char=4 node=101 ... points=130 dir=7 host=0,0,0,0 tr=0`；长跑 seed 7 / 60000 步 exit 0（约 259ms）。
- 已知差异：电脑第 1 回合使用最后一次赠送道具（初始赠送行为）不宣告；宣告与效果在当前实现中同步发生（宣告播放时暂停游戏推进，效果已结算，仅延迟显示）；电脑使用卡后的目标点选画面仍沿用原有直接执行路径；无头模式不模拟宣告计时。

## 里程碑 1.12：商店三阶段（09 §7.4）：说话 → 滑入 → 交互

- 规则依据：`09-ui-layout.md` §7.4——打开商店先进入第 1 阶段「说话」：气泡（Panel#10.15 在 (120,10)，20px 黑字居中 (235,119)）显示店员台词；语音结束或 2000ms 后清除。之后第 2 阶段「滑入」：商品清单从 x=-222、持有格从 x=640 按原版步长滑入；第 3 阶段「交互」：鼠标只在此时响应页签/EXIT/持有格/商品行；说话与滑入期间点击跳过（首次点击跳过说话、再点跳过滑入；右键在说话阶段只跳过说话不离开）。
- `src/app/main.cpp`
  - 状态：`gShopTalking/gShopTalkStart/kShopTalkMaxMs=2000`、`kShopGreetText[2]`（卡片页 “有什麼我能\n為你服務的嗎？” / 道具页 “歡迎光臨\n道具店！”）、`shopTalkEnd()`（结束说话并 `shopSlideBegin(true,true)` 进入滑入）。
  - `shopSlideSync`：商店打开时先置 `gShopTalking=true`（清单/持有格停在 x=-222/x=640 但不滑），关闭时清状态；换页滑入只在非说话阶段触发。
  - 渲染：`gShopTalking` 时气泡显示招呼台词，否则沿用 `messageLeft`。
  - 输入与循环：左键按下在商店分支优先判断 `gShopTalking` → `shopTalkEnd()` 并置 `gShopSkipClick`；右键松开说话中 `shopTalkEnd()`；循环中说话超 2000ms 或 `!audio.voiceBusy()`（至少显示 400ms）时结束说话进入滑入；`game.update` 门控追加 `!gShopTalking`，说话/滑入期间冻结游戏推进与消息计时；hover 条件追加 `!gShopTalking`。
  - 测试参数：`--shop-talk`（冻结第 1 阶段截图：清单/持有格屏外 + 气泡招呼文本）。
- 验证：构建通过（`built build/r4tool.exe / build/rich4.exe`，复制 SDL2/SDL3/iconv DLL）。`--event 15 --points 500 --give-card 0:1 --sim 30 --shop-talk --shot build\shot_m112_talk.png` 显示商店背景 + 气泡 “有什麼我能\n為你服務的嗎？”、清单/持有格均在屏外；`--shop-slide 0` 显示 M1.07 同款屏外态；`--shop-slide 8 --shop-press 0` 显示终态按下态。回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步与 M1.11 基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11）。
- 已知差异：说话阶段使用单一招呼文本（未按语音 0/1 逐句切换气泡文本）；语音队列仍会继续播放入店语音 #1；语音结束判定为音频空闲（支持目录/无音频时按 400ms 下限或 2000ms 上限结束）；商品行为「按下立即买」（规则无按下态，M1.17 已改为按下触发）。

## 里程碑 1.13：原版结束流程与失败「PLAY AGAIN?」（01 §8 / 11 §6.3 / fcn_00407842 / fcn_00406b14）

- 规则原文：01 §8.1 每日胜负判定、§8.2 破产胜负、§8.3 结束码分派；`fcn_00407842`（rich4.asm:8803）；`fcn_00406b14`（rich4.asm:7727）窗口过程；Panel#112：frame 0 为 582×69 彩色「PLAY AGAIN?」标题（锚点 (320,120)），frames 1..10 为数字 0..9（锚点 (320,350)），WM_CREATE 画标题与初始数字，WM_TIMER 每 1000ms 用 MaskBlt 恢复 80×100 区域后换下一数字，计数到 0 发 0x205；任意键/鼠标按下 → 返回 1，10 秒超时 → 返回 0。`fcn_00407842` 返回 1 时（再来一局）再播一次 Data#556+Effect#101 并说输家台词 event[26]，返回 4（读档）；返回 0 时返回 1（回主画面）。
- `src/game/board.h` / `board.cpp`：新增 `endCode()/failureFlow()/failCode()/failPlayer()/resolveFailureFlow(bool)`、`humanPlayerIndex()`、`applyEndCodeForWinner(int)`、`m_humanCount`（init/反序列化重建）。`checkVictory`（01 §8.1）：人类胜→结束码 2（单人）或 3（多人）；单人电脑胜→失败流程 failCode=1；多人电脑胜→结束码 1；均说胜者 event[24]。`finishBankruptcy`（01 §8.2）：单人人类破产→failCode=0（先 Data#556，后 PLAY AGAIN?）；H==0→结束码 1；A==1→胜者台词 + applyEndCodeForWinner；否则继续破产资产释放/拍卖。`resolveFailureFlow(true)`→输家 event[26] 且结束码 4；`false`→结束码 1。`sayReaction` 改为破产者/失败玩家也能播报。
- `src/app/main.cpp`：移除旧自绘「遊戲結束」横幅；新增 `gPlayAgainUi/gPlayAgainStart/gEndFlowHandled`。交互路径：失败流程在 Data#556 与反应台词结束后显示 PLAY AGAIN?（任意键/鼠标按下→`resolveFailureFlow(true)`；10 秒→`resolveFailureFlow(false)`）；结束码 4 打开读档界面（saveUiMode=1）；结束码 1/2/3 回新游戏主画面（`setupActive=true`）；ESC 取消结束码 4 的读档也回主画面；新游戏/读档重置流程状态。测试钩子 `--fail-answer <0|1>`、`--fail-dialog`。
- 验证：构建通过。`--skip-setup --humans 1 --sim 400 --debug-bankrupt 0 --fail-answer 1 --log 2` 输出 `fx res=555 sfx=100 at (0,40)`、`fx res=556 sfx=101 at (0,40)`、`fail-flow: answer=1 endCode=4`、`log: [say p0 f3] 愛拼才會贏！`；`--fail-answer 0` 输出 `fail-flow: answer=0 endCode=1`；`--sim 300 --debug-bankrupt 0 --fail-dialog --shot build\shot_m113_dialog.png` 显示 Panel#112 标题「PLAY AGAIN?」及数字 9（锚点 320,120 / 320,350）；4 人 2 人类破产继续输出 `[say p0 f2] 火燒罟寮` 且无失败流程。回归基线不变（`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`）；长跑 seed 7 / 60000 步与 M1.12 基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11）。
- 已知差异：结束码 1/2/3 统一回新游戏主画面（关卡过关画面 JUMP.MKF、角色结局 ENDnn.AVI 与四关全通判定未实现）；PLAY AGAIN? 倒计时按秒换数字但未做原版 MaskBlt 合成细节；结束码 4 使用本作读档界面（6 槽位布局与原版不同）；无头模式用 `--fail-answer` 立即回答，不模拟 10 秒倒计时与 Data#556 播放时长。

## 里程碑 1.14：GO 按钮交互（09 §5）：拖动、掩码分区、骰子数指示与停留/乌龟状态

- 规则依据：`09-ui-layout.md` §5——Panel#7 帧 0/1 白/黄底 GO、帧 2/3 红禁止（停留中，按 GO 只结束回合不移动）、帧 4/5 乌龟（只走 1 步），每 500ms 闪烁位交替；骰子数指示：步行/工程车 1 槽 (X+7,Y+26)，机车 2 槽 (X+7,Y+16+19i)，汽车 3 槽 (X+7,Y+9+16i)；亮帧 7+2i 画于 +7、暗帧 6+2i 画于 +8（15×15），亮条件为 `i<=n-1` 且不在停留中；鼠标按下在按钮矩形内查 Panel#8 掩码 `[(my-Y)*72+(mx-X)]`：1=骰子暗槽（机车按 y∈[16+19i,16+19i+16) / 汽车按 y∈[9+16i,9+16i+16) 选 n=i+1，步行/工程车不变，播点击音），2=紫色外框（拖动，记相对偏移、X∈[0,568]、Y∈[0,413]），3=GO 面（点击音、开始回合），4=外部无动作；`05-tools-and-shop.md:414`：机车/汽车改骰子数，停留状态非 0 时不能改，选择保留。
- `src/game/board.h` / `board.cpp`
  - 新增公共 `setDiceCount(int n)`（clamp 1..vehicleDiceMax，步行/工程车固定 1）、测试钩子 `debugSetStopDays(n)` / `debugSetTurtleDays(n)`。
  - `requestRoll()`：停留中（stopDays>0）按 GO 只结束回合不移动——递减 stopDays（0x80 语义）、播 “本回合停止行動”、进入 EndWait；`update` 的 Idle 停留分支改为仅 AI 自动结束，人类保持 Idle 等待 GO（GO 显示红禁止帧 2/3、骰子槽全暗）。
- `src/app/main.cpp`
  - 状态：`gGoX/gGoY`（默认 180,120）、`gGoMask`（启动时 `assets.archive(Archive::Panel).readResource(8, ...)` 读取 72×67 掩码）、`gGoDrag/gGoDragOffX/gGoDragOffY`；辅助 `goVisible(game)`（人类活着的 Idle 且无面板/询问/拍卖/破产流程）与 `goButtonFrame(game, goBlink)`（停留→2/3，乌龟→4/5，否则 0/1）。
  - 渲染 `renderFrame`：按上述帧与位置绘制 GO 及骰子槽亮/暗帧（`goBlink` 由交互 `(SDL_GetTicks()/500)&1` 传入）。
  - 输入：左键按下命中掩码 3→`uiSfx(2)`+`requestRoll()`；2→开始拖动（MOUSEMOTION 拖动并 clamp，mouseup 结束）；1→按槽位 `game.setDiceCount(i+1)`+`uiSfx(2)`（停留中不改）；矩形内其它区域不落到地图拖动。
  - CLI：`--go-pos x,y`、`--go-dice n`、`--stop-days n`、`--turtle-days n` 测试钩子（usage 已补行）。
- 验证：构建通过。截图：`build\shot_m114_go.png`（默认 GO）、`shot_m114_car.png`（汽车 3 槽，`--go-dice 2` 前两槽亮）、`shot_m114_pos.png`（`--go-pos 400,300` 位置改变）、`shot_m114_stop.png`（`--stop-days 128` 显示红禁止帧 2 且骰槽全暗）、`shot_m114_turtle.png`（`--turtle-days 1` 显示乌龟帧 4）；`--stop-days 128 --sim 20` 后 p0 stop=0 且未移动/未掷骰（GO 只结束回合）；回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步与 M1.13 基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11，约 307ms exit 0）。
- 已知差异：GO 按钮闪烁仅由 500ms 时间位驱动（无头截图恒为静态帧）；拖动仅在交互路径生效；GO 位置的持久化/存档未实现；点击音用通用点击 UI[2]（原版为 Effect#8 等，未逐一核对）。

## 里程碑 1.15：单人过关画面（01 §8.3 / fcn_004075c1 / fcn_004060e9，JUMP.MKF）

- 规则依据：`01-turn-and-movement.md` §8.3 结束码 2 → `fcn_004075c1`（rich4.asm:8584-8729）：置已通关标记 `0x4990f0[map]=1`，加载 `jump.mkf`（资源 `group*4+map` 为 640×480 RGB555 城市图，资源 8 为 22 帧 SMP 部件：帧 10 星章 27×27、帧 8 红对勾 27×25、帧 11..14/16..19 标签 257×45、帧 15/20 四图面板 257×177），未全通进入 `fcn_004060e9`（rich4.asm:6942-7726）过关选图窗口；四图全通原本播 `END%02d.AVI`/`THANKS.AVI`（当前占位文件不可播放）并设 `0x46caf9=1`。
- 过关窗口行为（`fcn_004060e9` 50ms 定时器）：背景城市图按 `scroll`（+4，满 0x500 归零）按行环绕滚动；角色 `Panel#(100+char)` 帧 `(1-dir)*10 + charFrame + 5`（charFrame 0..9 递增），`charY==0` 时 `rand()%360+100` 并 `dir^=1`、`x0 = dir ? 740 : -100`，否则 `dir==0` 时 `x0+=10`（到 740 归零 charY）、`dir==1` 时 `x0-=10`（到 -100 归零 charY）；角色锚点 `x0 + (dir ? +90 : -90), charY`，财神 `Panel#93` 帧表 `0x46ccc4={0,1,2,3,5,6,12,13,14,15,17,18}`（索引 `dir*6 + godFrame%6`）锚点 `x0 + (dir ? -90 : +90), charY`；四图面板帧 15（group0）/20（group1）锚点 `(320, panelY)`，`panelY` 从 -80 以 `speed=30` 每 tick 加上后 `speed-=1`，`>=360` 时夹到 360；已通关图在面板行右端盖星章 `JUMP#8.10`（面板帧局部 (206, 14+40*m)）；鼠标移动且面板到位时，`x∈[200,440)`、`y∈[280,440)` 对应行 `(y-280)/40+1`，未通关行在 `(320, 300+(hover-1)*40)` 画标签帧 11..14/16..19；左键按下（state==0 且 hover 有效）→ `0x4991b8 = hover-1`（下一张地图）、标签帧局部 (214,8) 盖对勾帧 8、UI[2]、state=2、倒计时=10（500ms 后自动退出）；右键松开直接退出；退出后主循环 `loc_00401def` 结束码 2 未全通回新游戏设置（`loc_00401cb3`）。
- `src/app/main.cpp`：
  - 新增 `gStageCleared[8]`、`StageClearUi`、`stageClearRand/stageClearTick/stageClearStart/stageClearBlit/renderStageClear`（背景行复制滚动、角色/财神/面板/星章/悬停标签/对勾；50ms 定时器累积）。
  - 交互流程：`gameOver && !gEndFlowHandled` 且无失败流程、结束码 2 → 标记当前地图已通关并 `stageClearStart(game, gmap)`；update 循环按 50ms 推进，state==1 时若有选定图则 `ngUi.mapIdx = picked&3`，然后 `setupActive=true`；`game.update` 门控加 `!gStageClear.active`。
  - 交互输入：过关画面期间只处理鼠标移动（悬停行）、左键按下（选定+对勾+UI[2]）、右键松开（退出）；其余输入忽略。
  - 修复 `applyNewGameFromUI` 地图索引：`newMap = (gmap & ~3) + (ui.mapIdx & 3)`；新游戏时重置 `gStageClear.active`。
  - 测试钩子：`--stage-clear <ticks>`（强制过关画面并推进 N 个 tick，标记当前图与同阶段下一图已通关）、`--stage-hover <1..4>`、`--stage-pick <0..3>`（显示对勾与 state=2）；usage 已补行。
- 验证：构建通过。截图：`build\shot_m115_s0.png`（tick 0：背景 Taiwan、面板在 y=-80 仅露底边）、`shot_m115_s50.png`（tick 50：背景滚动、角色/财神运动、面板到位，TAIWAN/CHINA 盖星）、`shot_m115_hover3.png`（悬停 JAPAN 行高亮标签）、`shot_m115_stars.png`（`--gmap 3`：U.S.A 背景，星章在 TAIWAN/U.S.A）、`shot_m115_pick1.png`（选定 CHINA：红对勾盖章）。回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步与 M1.14 基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11，exit 0）。
- 已知差异：四图全通结局 AVI（END%02d.AVI / THANKS.AVI 当前为 5112 字节占位）未播放；过关画面背景音乐经 `wantTheme` 的 `game.gameOver() → MIDI07` 自动接入（无需额外调用）；已通关标记仅保存在本次运行 `gStageCleared`，未写入存档；交互循环过关画面结束后的运行时验证仅静态截图（无头通过 `--stage-clear`）；过关画面只实现单人（humanCount==1）分支，与结束码 2 的触发条件一致。

## 里程碑 1.16：神明附身宣告画面（11-map-effects §3.2 / fcn_0040e2a2）

- 规则依据：`11-map-effects.md` §3.2：`fcn_0040e2a2`（rich4.asm:17856）先以 `fcn_0045144f(Data#540..551, 0x28, 1, -1)` 在 (0,40) 播放神明 FLC，再 `fcn_0044f9d8(0x1c, 0xffffff, 0x101010, 6, 0)` 设 28px 白字 + 深色描边，`fcn_0044fabc(..., x=220, y=460, 7)` 使每行中心 x=220、文字块底边 y=460，最后 `fcn_004528b9(0x960)` 停 2400ms；动画关（RICH4.CFG 动画=0）时不播 FLC 与文字。文本来自 15-reactions 附后的神明台词（`\n\n` 分段）。
- 映射表（gid / FLC / SFX / 文本）：
  - 1 財神 Data#540(11×100ms) sfx102「財神到！\n\n恭喜你！\n\n可得到一千元寶」
  - 2 窮神 Data#541(15×100ms) sfx103「窮神到！\n\n糟糕！\n\n要被扣一千元寶」
  - 3 福神 Data#542(13×100ms) sfx104「福神到！\n\n恭喜你！\n\n可得到一張卡片」
  - 4 衰神 Data#543(4×100ms) sfx105「衰神到！\n\n糟糕！\n\n要損失一張卡片」
  - 5 小財神 Data#544(21×100ms) sfx106「小財神到！\n\n恭喜你！\n\n可得到五百元寶」
  - 6 小窮神 Data#545(13×100ms) sfx107「小窮神到！\n\n糟糕！\n\n要被扣五百元寶」
  - 7 天使 Data#546(13×100ms) sfx108「天使到！\n\n恭喜你！\n\n所有房產免費加蓋一層」
  - 8 惡魔 Data#547(13×100ms) sfx109「惡魔到！\n\n糟糕！\n\n所有房產免費加蓋一層」
  - 9 土地公 Data#548(15×100ms) sfx110「土地公到！\n\n恭喜你！\n\n所有房產免費加蓋一層」
  - 10 惡魔 Data#549(12×100ms) sfx112「惡魔到！\n\n糟糕！\n\n你的所有道具將被丟掉」
  - 12 土地公 Data#550(23×71ms) sfx111「土地公到！\n\n恭喜你！\n\n你的所有道具將被丟掉」
  - 15 死神 Data#551(15×100ms) sfx113「死神到！\n\n糟糕了！\n\n將有人被死神抓走」
- `src/game/board.h`/`board.cpp`：`pushGodFx(player,god)` / `takeGodFxEvents()` / `m_godFxEvents`；`attachGod` 在设置 godDays、放置神明物件与坏神反应之后推入事件（任意合法 gid）。
- `src/app/main.cpp`：
  - 新增 `GodFxState gGodFx`、`std::deque gGodFxPending`、`godFxRes/godFxSfx/godFxText/beginGodFx/drawGodFxText/renderGodFx`；`drawGodFxText` 用 28px `drawTextCenteredOutlined`（白字 0xFFFFFF/描边 0x101010，行中心 x=220，文字块底边 460，空行按行高占位）。
  - `renderFrame` 末尾叠加：FLC 按 `time*1000/delay`（delay 缺省 100ms）播放，播完保留末帧并在 `time >= flcDur` 时绘制文本。
  - 交互事件循环新增 `gGodFx.active` 分支：FLC 阶段忽略全部输入；文字阶段任意键或鼠标按下跳过（`gGodFx.active=false`）。
  - 交互更新段每帧 `takeGodFxEvents()`（仅 `game.animationEnabled()` 时入队）、推进 `gGodFx.time`（FLC 时长 + 2.4s 结束）；在反应台词（`reactionHold`）与各覆盖层/面板/空降/过关/结束流程均结束后、`game.animationEnabled()` 时开始播放并播放对应 SFX。
  - `game.update` 门控与 `monthUi`/`mini`/`slot`/`wheel` 启动门控均加 `!gGodFx.active`；新游戏（`applyNewGameFromUI`）与读档路径重置 `gGodFx`/`gGodFxPending`。
  - 无头循环打印 `god-fx: player=%d god=%d`；测试钩子 `--god-fx <god>`、`--god-fx-ms <ms>`（默认 FLC 结束后 300ms，即白字阶段）；usage 已补行。
- 验证：构建通过。截图：`build\shot_m116_god1.png`（財神白字三段，底边 460）、`shot_m116_god1flc.png`（Data#540 300ms 帧）、`shot_m116_god7.png`（天使「所有房產免費加蓋一層」）；事件：`--skip-setup --give-god 1 --sim 30` 输出 `god-fx: player=0 god=1`（并正常完成拉霸结算）；回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步输出 12 条 god-fx 事件，p0 状态与基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11）exit 0。
- 已知差异：文字行距按 GDI 字高近似（原版 `fcn_0044fabc` 对齐模式 7），未逐像素校对；FLC 阶段不可跳过（原版仅文字阶段可点）；多神同时到达时按队列播放；无头模式只打印事件不驱动画面（用 `--god-fx` 静态钩子截图）；神明附身时机依赖 `attachGod` 触发的正常流程。

## 里程碑 1.17：商店 §7.4 收尾（商品行「立即买」、EXIT 挥手告别、店主挥手手臂帧）

- 规则依据（`09-ui-layout.md` §7.4）：商品行不是「松开买」，而是**按下立即买**第 `floor((y−81)/24)` 行（卡片页，清单 x 14–215, y 81–441）/`floor((y−80)/48)` 行（道具页，x 12–213, y 80–464）——规则对商品行无按下态，原先 M1.12 记录的「商品行按下态未实现」已更正。EXIT 松开后店主挥手（`Panel#10` 挥手手臂帧 `base+3` 叠加画在 `(320,240)`，先画 `base+2` 店主）、说再见、离开；右键松开立即离开。
- `src/app/main.cpp`：
  - 新增告别阶段状态：`gShopByePending/gShopByeStart/kShopByeMs=800`、`kShopByeText[2] = {"歡迎下次再來！","謝謝惠顧！"}`；`shopSlideSync` 关闭商店时重置 `gShopByePending`。
  - 渲染：店主始终先画 `base+2`，告别阶段叠加 `base+3` 挥手手臂；气泡在告别阶段优先显示 `kShopByeText[page]`（同时在 M1.12 的说话/提示气泡逻辑之外）。
  - 输入：商店第 3 阶段按下时——告别中吞掉；商品行按下立即 `shopBuyCard(row)`/`shopBuyTool(row)` 并置 `gShopSkipClick=true`（松开不再重复购买）；EXIT 松开仅进入告别阶段（`gShopByePending=true`）；左键松开不再有商品行兜底购买；右键松开在告别中吞掉；悬停条件加 `!gShopByePending`。
  - 更新循环：告别阶段 `kShopByeMs` 到期后 `game.shopLeave()`（其内部入队 #4/#10 再见语音）；AI 宣告排队门槛与 `game.update` 门控加 `!gShopByePending`。
  - 测试钩子：`--shop-bye`（冻结 EXIT 告别阶段截图），usage 已补行。
- 验证：构建通过；截图 `build\shot_m117_bye.png`（卡片页挥手手臂 + 「歡迎下次再來！」气泡 + 挥手帧）；回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步直接运行 exit 0，p0 状态与基线一致（node=6 cash=29443 deposit=110965 loan=75000 due=20895 points=15 dir=5 god=12 godDays=7 host=30,0,18,11）。
- 已知差异：店主脸部嘴型动画 50ms 定时器未做（始终用 `base+2` 静态店主，告别时叠加挥手手臂）；告别阶段 800ms 为近似（原版无明确时长参数）；交互路径（立即买/告别）仅在代码与静态钩子验证，无头模式不模拟鼠标点击。

## 里程碑 1.18：标题主菜单（Data#1 标题画面 / rich4_ui_main.asm / csrc/main.c）

- 规则依据（`rich4-master/asm/rich4_ui_main.asm`、`rich4-master/csrc/main.c`）：主菜单用 `Data#1` SMP 11 帧——帧 0 为 640×480 底图（logo 与按钮图标已烘焙），奇数帧 1/3/5/7/9 为五个按钮常态，偶数帧 2/4/6/8/10 为悬停帧；五个命中位置 `mpos = {190,380}(START/新游戏 stage0)、{328,380}(LOAD)、{468,378}(OPTION)、{328,450}(EXIT)、{62,380}(NEW STAGE/stage1)`（`ref_0046cb28/2a`）。悬停用偶帧锚点矩形命中，画偶帧并播 UI[0]；左键按下播 UI[1]：START→新游戏设置（gmap=0）、NEW STAGE→新游戏设置（gmap=4）、LOAD→读档界面（成功载入回游戏，失败/取消回标题）、OPTION→选项面板、EXIT→退出；版本号 "V3.11" 16px 0xF0F0F0 阴影右下角 (638,470)；标题音乐 MIDI01（`fcn_004549cf(0)`）。
- `src/app/main.cpp`：
  - 新增 `kTitlePos[5][2]`、`renderTitleScreen(fb, assets, hover)`（Data#1.0 底图 + 奇数帧常态 + 悬停偶帧 + V3.11 文字）、`titleHoverAt(assets, mx, my)`（偶帧锚点命中）；`renderSaveLoadUi(...)` 从 `renderFrame` 内联块抽出，标题上也复用（使用原版 Data#520 读档面板与存档槽数据）。
  - 交互主循环新增 `titleActive/titleHover`：`--skip-setup` 启动仍直接进游戏；正常启动（无 setup 脚本参数）进入标题画面。标题事件处理：鼠标移动命中变化播 UI[0]；左键按下命中播 UI[1] 并分派五按钮（START/NEW STAGE 进入新游戏设置，LOAD 打开读档界面，OPTION 打开选项面板并重置 date/hover/notice，EXIT 置 running=false）；标题下吞掉其它输入。读档成功、应用新游戏均清标题状态；`setupActive` 的 ESC 返回标题；读档取消（endCode 4）回标题。
  - 渲染顺序：过关画面 > 标题（其上加选项面板/读档面板）> 新游戏设置 > 游戏；键盘平移、`game.update` 门控加 `!titleActive`；主题音乐 `titleActive → MIDI01`，标题下不播背景 MIDI00。
  - 测试钩子：`--title`（截图标题画面）、`--title-hover <0..4>`（指定悬停按钮），usage 已补行。
- 验证：构建通过；截图 `build/shot_m118_title.png`（标题底图 + 按钮 + V3.11）、`build/shot_m118_start.png`（悬停 START 偶帧）、`build/shot_m118_load.png`（`--title --title-hover 1 --save-ui 1` 标题上叠读档面板，3 个存档槽正常显示）；回归基线与长跑结果不变。
- 已知差异：未实现原版 `START.AVI` 开场动画（文件为 5KB IV41 占位，见 M3.04 调查）；`show_loading_scene` 加载画面 M3.04 起已实现；新游戏设置界面在本里程碑为自绘（M1.26 起已改为原版 JUMP#8 新游戏设置界面）；标题选项面板为自绘选项界面（M1.29 起主面板文本/坐标/选中标记按原版对齐，交互与子对话框仍为自绘）；标题菜单仅鼠标操作（原版也无键盘热键）。

## 里程碑 1.19：商店店主脸部动画（rich4_shop.asm:648-1088 / 09 §7.4）

- 规则依据（`rich4_shop.asm` 定时器 50ms 状态机）：状态 `S=ref_0048c32f`（低 4 位模式：0 空闲 / 1 卡页眨眼 / 2 道具页眨眼 / 3 卡页换眼神 / 4 道具页换眼神；bit4-7 眨眼步数；bit8-11 眼神样式，0x200/0x100 已结束），页面 `page`（0 卡 / 1 道具），嘴部计时 `ref_0048c314`（独立于 S）。50ms 定时器翻转奇偶字节 `0x48c348`，为 0 时跳过（实际每 100ms 步进一步）。空闲：`r = rand()>>10`；`r==0 且眼神样式!=0` → 进入眨眼 `S|=page+1`；`r==1` → 换眼神 `S=page+3`。卡页眨眼表 `0x4755b8`=[7,8,7,5] 贴 (405,60) 50×33，奇偶 4 → `S=0x200`；道具页眨眼表 `0x4755bc`=[21,22,21,23] 贴 (417,50) 70×44，奇偶 4 → `S=0x100`；卡页换眼神 r=1..3 → 帧 r+3（4/5/6）贴 (405,60)，道具页 r=1..2 → 帧 r+0x16（23/24）贴 (417,50)；同值跳过并写回 S 的 bits8-11。嘴部：说话中或计时期未到才运行；计时期!=0 递减到 0 画闭嘴帧（卡 9 / 道具 25，贴 (405,91) / (417,89)）；计时期==0 且说话中时 1/4 概率张嘴（卡 10/11、道具 26/27 随机）并设 `timer = (rand()&7)|timer`，为 0 置 1。补丁持续覆盖 offscreen 直至被下一次覆盖。
- `src/app/main.cpp`：`gShopFaceS/gShopFaceMouthTimer/gShopFaceEyeFrame/gShopFaceMouthFrame/gShopFacePage/gShopFaceParity/gShopFaceLast/gShopFaceRng`（LCG 1103515245+12345，固定种子 0x12345678）与 `shopFaceRand/shopFaceReset/shopFaceStep(page,speaking)/shopFaceUpdate(speaking,page)`；`shopSlideSync` 在打开/关闭/换页时 `shopFaceReset`；商店渲染在店主 `base+2`（及告别 `base+3`）后叠加眼睛帧 `blitUI(Panel,10,frame, page?417:405, page?50:60)` 与嘴帧 `page?417:405, page?89:91`；交互主循环调用 `shopFaceUpdate(gShopTalking || gShopByePending || (game.messageLeft()>0 && !game.message().empty()), clamp(game.shopPage(),0,1))`（50ms 定时器奇偶拍步进，卡顿超 500ms 丢弃积压）。
- 测试钩子：`--shop-face <eye>:<mouth>`（强制补丁帧截图，-1 表示无）、`--shop-face-run <n>`（固定种子运行 n 步状态机后截图并打印 `shop-face: s=.. eye=.. mouth=.. timer=..`），usage 已补行。
- 验证：构建通过；`--event 15 --points 500 --give-card 0:1 --sim 30 --shop-slide 8 --shop-face 7:10 --shot build\shot_m119_eye7.png`（眼帧 7+张嘴帧 10）、`--shop-face 4:9`（斜视眼帧 4+闭嘴帧 9）、道具页 `--drive --shop "page:1" ... --shop-face 22:26 --shot build\shot_m119_tool.png`（道具页闭眼帧 22+张嘴帧 26）叠加对齐无缝隙；`--shop-face-run 150/300/600` 状态机输出 `s=0x200 eye=5`、`s=0x221 eye=8 mouth=11`、`s=0x200 eye=5`，截图 `build\shot_m119_run300.png` 正常；回归基线不变（`p0 node=101 cash=60000 deposit=90000 points=130 dir=7 host=0,0,0,0 tr=0`）；长跑 seed 7 / 60000 步直接运行 exit 0，状态与基线一致。
- 已知差异：脸部动画随机序列使用固定 LCG（非原版全局 `rand()`），不参与游戏 RNG；交互路径（说话/告别触发嘴型）为代码级实现，无头仅用固定钩子验证；银行柜台/董事长/乐透等其他面板的 50ms 脸部动画（09 §7.7–§7.8）尚未实现。

## 里程碑 1.20：银行柜台 / 董事长室脸部动画（09 §7.7 / rich4_ui_bank.asm fcn_00435062 / fcn_00434492）

- 规则依据（`rich4_ui_bank.asm`）：柜員小姐窗口过程 `fcn_00435062` 50ms 定时器——眼睛 `ref_0048c3df`（低 4 位模式：0 空闲 / 1 眨眼 / 2 换眼神）：空闲每拍 `rand()>>10`，==0 → 置 mode1 眨眼、==1 → 置 mode2 换眼神；mode1 用表 `ref_00475880={7,6,7,5}` 取 `step=(state&0x30)>>4` 贴帧 @(140,114)（Panel#23 帧 7/6/7/5，80×40），`state=(state+0x10)&0x3f`，`(state&0x30)==0` 时 `state=0x80` 回空闲；mode2 `r=rand()%3`，与当前 `(state&0xc0)>>6` 不同则贴帧 `r+3` @(140,114)（帧 3..5，80×40）并写回 `r<<6`。嘴 `ref_0048c3de`：说话（语音/消息活跃）或计时期不为 0 才运行；计时非 0 则递减，到 0 贴闭嘴帧 8 @(140,152)；计时为 0 且说话时 `rand()>>11 < 4` → 贴张嘴帧 `9+(rand&1)`（80×30）并设计时 `=(rand&7)+1`（1..8 拍，50ms/拍）。董事长室 `fcn_00434492` 100ms 定时器：眼睛 `ref_0048c3ce` 仅眨眼（mode0 `rand()>>10==0` → mode1），表 `ref_00475884={12,11,12,0}`，`step=(state&0x30)>>4` 贴 @(496,162)（70×35），`state=(state+0x10)&0x3f`，`(state&0x30)==0x30` 时 `state=0` 且恢复底图脸（不贴补丁）；嘴 `ref_0048c3cd` 帧 `13+(rand&1)` @(496,197)（66×25）、计时 1..8 拍（100ms/拍），归零恢复底图（帧 -1）。
- `src/app/main.cpp`
  - 状态：`gBankEyeState/gBankMouthTimer/gBankEyeFrame(-1=无)/gBankMouthFrame(-1=无)`（柜台）、`gChairEyeState/gChairMouthTimer/gChairEyeFrame/gChairMouthFrame`（董事长室）、`gBankFaceScene(-1/0 无/1 柜台/2 董事长室)`、`gBankFaceLast`、`gBankFaceRng`（固定 LCG 种子 0x2468ACE1，独立于游戏 RNG）；`bankFaceRand/bankFaceReset/bankCounterFaceStep/bankChairFaceStep/bankFaceUpdate`（柜台 50ms、董事长室 100ms；场景切换重置；卡顿 >500ms 丢弃积压）。
  - 渲染：柜台窗口（`!inRoom`）Panel#23.0 后叠加 `gBankEyeFrame` @(140,114) 与 `gBankMouthFrame` @(140,152)；董事长室 Panel#23.2 后叠加 `gChairEyeFrame` @(496,162) 与 `gChairMouthFrame` @(496,197)。董事长室不再绘制大厅账户卡与顶部按钮（原版董事长室覆盖整屏，原实现会挡住董事长脸部）。
  - 交互主循环调用 `bankFaceUpdate(game.asking() && askKind==BankCounter, game.asking() && askKind==BankChairman, audio.voiceBusy() || (messageLeft()>0 && !message().empty()))`（消息框打开时按“说话中”驱动嘴型）。
  - 顺带修复：`bankFinanceBorrow/bankFinanceRepay` 原先 `enqueueVoice(91); // #91    m_askKind = AskKind::None;`，`m_askKind = AskKind::None;` 被注释吞掉导致成功融资后仍残留银行询问状态；已恢复为独立语句并注释 `#91：董事長慢走！`。
- 测试钩子：`--bank-face <n>`（无头截图时对银行柜台/董事长室运行 n 步状态机（说话=true），固定种子，打印 `bank-face: room=.. eyeState=.. eye=.. mouth=.. timer=..`），usage 已补行。
- 验证：构建通过（`built build/r4tool.exe / build/rich4.exe`，复制 SDL2/SDL3/iconv DLL）。探测：柜台 `--bank-face 5` → `room=0 eyeState=0x0 eye=-1 mouth=9 timer=4`；`--bank-face 20` → `eyeState=0x80 eye=5 mouth=8`；董事长室 `--bank-face 55` → `eyeState=0x11 eye=12 mouth=14 timer=3`（扫描 K=1..400 首次眨眼在 55）。截图 `build/shot_m120_counter_base.png`（底图）、`shot_m120_counter_mouth.png`（嘴帧 9 @(140,152)）、`shot_m120_counter_eye.png`（眼帧 5 @(140,114)）、`shot_m120_chair_base.png`（董事长室底图，无大厅账户卡）、`shot_m120_chair.png` 叠加对齐无缝隙。回归基线不变：`p0 char=4 node=101 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=130 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=7 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 seed 7 / 60000 步（带 `--shot`）exit 0，p0 `char=4 node=6 ref=0 cash=29443 deposit=110965 loan=75000 due=20895 rej=0 stop=0 points=15 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=2 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=5 god=12 godDays=7 temper=1 cb=1 ct=1 host=30,0,18,11 sf=0 tr=0`。
- 已知差异：脸部动画随机序列使用固定 LCG（非原版全局 `rand()`），不参与游戏 RNG；交互路径为代码级实现，无头仅以 `--bank-face` 固定种子验证；董事长室眨眼表第 4 项 0 按“恢复底图”处理（不画帧 0）；乐透选号等其余面板脸部动画（09 §7.8）于 M1.22 实现乐透选号部分。

## 里程碑 1.21（2026-12-18）每月银行结算报告小姐脸部动画

- 依据：09-ui-layout.md §7.12【代码确认】动画表（眼/嘴补丁坐标与帧号）；`rich4_monthly_settlement.asm` 100ms 定时器（0x439196 起）：眼状态 0x48c42c、嘴计时 0x48c42b、姿势 0x48c42d（0..6 对应帧 19/24/32/37/38/42/45）。
- 眼睛：无动作时 `rand()>>10`：0→开始眨眼（1/32）、1→开始换眼神（1/32）。眨眼 3 拍画补丁 a,b,a、第 4 拍还原：姿势 0 帧 21,20,21→还原帧 19 自身像素；姿势 2 帧 34,33,34→自身；姿势 4 帧 39,40,39→自身；姿势 1 帧 28,27,28→还原画帧 25，且只有姿势 1 支持换眼神（随机画 25/26，旧值存 0x48c42c bit6）。姿势 3 清空眼状态；姿势 5/6 不处理（动作位保留）。
- 嘴：只在对话显示中或嘴计时未到 0 时动作（原版 `fcn_0044ef3b()!=0` 或 0x48c42b!=0）。空闲时 `rand()>>11 < 4`（1/4）张嘴并保持 `rand()%8+1` 拍，到期画闭嘴帧。姿势 0 张嘴 50% 帧 22、50% 帧 19 自身、闭嘴 23；姿势 1 张嘴 30/闭嘴 29；姿势 2 张嘴 35/闭嘴 36；姿势 5 张嘴 44/闭嘴 43；姿势 3/4/6 无嘴。
- 实现：`MonthUiState` 增 `faceAcc/facePose/eyeState/eyeOverlay(+Pose)/mouthTimer/mouthOverlay(+Pose)/faceRng`（固定 LCG 0x1F2E3D4C，rand 值取 `(seed>>16)&0x7fff`）；`monthFaceTick/monthUiFaceUpdate`（100ms 一拍，按 1/60 帧累计）；`renderMonthReport` 在整帧后按姿势覆盖不透明补丁帧（`kMonthPoseFrames/kMonthEye*/kMonthMouth*` 表）；切步（整帧重画）时清补丁。
- 测试钩子：`--month-face <ticks>`（配合 `--month-report <step>`：运行 N 拍后截图并打印 `month face: ticks=.. pose=.. eyeState=.. eye=.. mouthTimer=.. mouth=..`；`--anim 1` 时步 0 为姿势 0 对话，`--month-stats` 可造悲情人物，步 5/11 分别到姿势 2/5）。usage 已补行。
- 验证：构建通过。姿势 1（步 0）：`--month-face 10` → eyeState=17 eye=28 mouth=30；20 → eye=25；400 → eyeState=64 eye=26（换眼神保持）。姿势 0（`--anim 1` 步 0）：t=11..13 → eye 21,20,21，t=14 还原；t=15 → mouth=22。姿势 2（步 5）t=3 → mouth=35；姿势 5（步 11）t=3 → mouth=44。像素差异：姿势 1 眨眼/换眼神 diff 仅在脸区 (103,120)-(162,179)；姿势 2/5 嘴部 diff 仅在嘴区 (113,161)-(126,176) / (105,142)-(149,164)。截图 `build/shot_m121_p1_base.png`、`shot_m121_p1_blink.png`、`shot_m121_p1_gaze.png`、`shot_m121_p0_mouth.png`、`shot_m121_p2_mouth.png`、`shot_m121_p5_mouth.png`。回归基线不变；长跑 seed 7 / 60000 步（带 `--shot`）exit 0（p0 cards=2 与 M1.20 相同）。
- 已知差异：随机序列为固定 LCG（非原版全局 rand），不参与游戏 RNG；补丁仅以 `--month-face` 固定种子验证，交互路径为代码级实现（100ms 累计）；原版在表面残留状态（姿势 1 眨眼后眼帧 25 长期保留），本实现用覆盖层还原同一行为，并切步清补丁；无头静态截图默认不跑脸动画。

## 里程碑 1.22（2026-12-19）乐透选号女郎脸部动画

- 依据：09 §7.8 与 `rich4_ui_letou.asm` 0x42fa2f 起 100ms 定时器（0x48c350 眼状态、0x48c34c 嘴计时；眨眼帧表 `0x475660={3,4,3}`）。
- 眼：低 4 位为 0 时 `rand()>>10==0`（1/32）开始眨眼（本拍不画）；mode1 按步 `(state&0xf0)>>4` 依次贴 Panel#12 帧 3/4/3 @(273,63)（70×42，透明像素保留底图），第 4 拍还原（不画补丁）并清状态。
- 嘴：说话中或嘴计时非 0 才动作；计时非 0 则递减，到 0 还原；计时为 0 且说话时 `rand()>>11<4`（1/4）→ 贴帧 `5+(rand&1)` @(273,105)（70×18），计时 `rand()&7`（0 按 1，保持 1..7 拍）。
- 实现（`src/app/main.cpp`）：`LotFaceState`（rng 固定 LCG 0x1F2E3D4C、eyeState、mouthTimer、eyeFrame/mouthFrame=-1 还原）、`lotFaceRand/lotFaceReset/lotFaceTick/lotFaceUpdate`（100ms 累计）；渲染在乐透选号画面叠加 `gLotFace.eyeFrame` / `mouthFrame` 补丁帧；交互主循环乐透画面激活时重置并每帧 `lotFaceUpdate(gLotFace, 1/60, gLotTalking)`。取代此前 M0.90 的旧静态眨眼渲染。
- 测试钩子：`--lot-face <ticks>[:talk]`（乐透选号画面打开时运行状态机 N 拍后截图并打印 `lot face: ticks=.. eyeState=.. eye=.. mouthTimer=.. mouth=..`）；usage 已补行。
- 验证：构建通过。状态机扫描（非 talk）：眨眼窗口 t=18–21、61–64、74–77、89–92、102–105（状态 0x1→0x11→0x21→0x31→还原 -1，帧 3、4、3）；talk 扫描：张嘴窗口示例 t=3–6 mouth5、t=8 mouth5、t=11–16 mouth6、t=20–26 timer7..1 mouth5、t=34–40 mouth6（伴眨眼）、t=45–51 mouth5。截图 `build\shot_m122_lot_base.png`、`shot_m122_lot_blink.png`、`shot_m122_lot_mouth.png`；像素差 base↔blink diff=805 bbox=(273,63)-(342,104)，base↔mouth diff=183 bbox=(276,105)-(329,122)，与 Panel#12 帧尺寸（3/4=70×42、5/6=70×18）和贴点吻合。
- 回归说明：旧文档基线 `node=101 points=130` 在本轮无法复现（同命令当前输出 `p0 char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`，date 2026-12-20）；核查确认 M1.22 仅改 UI/状态机，未触碰游戏规则；`--speed 2` 接近旧进度（node=102 points=78 date 2026-12-21）；重复运行 `p0` 行一致（确定性成立）。`--sim 2500/4000/8000/15000` 均正常推进（非卡死，phase=3 为 ToolMove）。长跑 seed 7 / 60000 步（带 `--shot`）exit 0，p0 实测 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（其余字段略）。旧文档基线已过时，后续里程碑以实测记录为准。
- 已知差异：脸部动画随机序列为固定 LCG（非原版全局 `rand()`），不参与游戏 RNG；交互路径为代码级实现（100ms 累计），无头以 `--lot-face` 固定种子验证；无头静态截图默认不跑脸动画。

## 里程碑 1.23（2026-12-19）董事长室台词框、按钮按下态与大厅切换对齐

- 依据：09 §7.7 与 `rich4_ui_bank.asm`（`fcn_00434492` 等）。
- 台词框：`gChairSpeech`（1 进门 #0086、2 週轉询问 #0087、3 归还 #0089、4 还款失败玩笑 #0090、5 离开 #0091）、`gChairSpeechStart`、`kChairSpeechMs=2000`（`fcn_0044ee18`）；进入董事长室立即播 kind 1；週轉/歸還/EXIT/右键触发对应语音与台词；kind 2/3 的 2 秒台词、语音结束或点击跳过后进入数量输入（`bankPrompt` 3/4）；kind 5 台词结束后调用 `game.bankChairmanLeave()` 返回柜台（#0077）；离开董事长室自动清理台词与按下状态。
- 按钮按下态：`gChairPress`（1 週轉、2 歸還、3 EXIT）；左键按下只记录按钮并播 UI[1]（不执行）；渲染週轉/歸還换帧 17 且文字下移 1px 到 (67,325)/(67,383)，EXIT 换帧 19；左键松开执行并恢复（不复查松开位置）：1 若停贷（`bankStopDays!=0`）或可借额 `l==0` 则无反应，否则台词 #0087 后输入；2 若 `specialFinance>0` 则台词 #0089 后输入；3 台词 #0091 后返回大厅（#0077）；右键/Esc 关闭；台词显示中点击跳过（kind 5 跳过会直接完成离开）。
- 脸部动画：董事长室说话状态改为 `gChairSpeech != 0`（原为语音/消息）；`bankFaceUpdate` 增加第四个参数（柜台说话 = 语音/消息，董事长室 = 台词）。额外修复（M1.22 已提到银行脸部动画）：大厅柜台/ATM 左键按下仍播 UI[1]（执行仍在松开）。
- 修复：取消 `bankFinanceBorrow/bankFinanceRepay` 内的 #0091 语音入队（成交后不说话，董事长室与大厅一起关闭，09 §7.7）。
- 测试钩子：`--chair-press <1..3>`（冻结按下态截图）、`--chair-say <1..5>`（强制台词截图）、`--chair-end <0|1>`（结束台词并打印状态）；无头 `--bank` 令牌新增 `chairleave`，`finance`/`finrepay` 已按原版入队 #0087/#0089/#0090 语音与台词。
- 验证：构建通过。`--skip-setup --seed 12345 --company-set 1:1:7:0 --bank-at 1 --drive --bank room --sim 5 --log 2 --shot ...`：截图 `build\shot_m123_room_speech1.png`（#0086 台词 + 隐藏账户卡）、`shot_m123_press1/2/3.png`（按钮按下帧与文字位移；像素差 bbox 分别 (12,305)-(123,401)、(12,362)-(123,454)）、`shot_m123_say5.png`（董事長慢走！）。`--chair-end 1` 输出 `chair-end: speech=1->0 prompt=0 ask=10`；`--chair-say 2/3/5 --chair-end 1` → prompt=3 / prompt=4 / ask=9（回 BankCounter）；kind 4 仅清台词。财务流程：`--bank "room;finance:5000"` → `sf=5000 deposit=95000`；`--set-sfin 0:5000 --bank "room;finrepay:3000"` → `sf=2000 deposit=87000`；`--bank "room;chairleave"` → phase=5(Ask) 回柜台。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot ... --log 2` exit 0，p0 与 M1.22 一致（`node=25 points=68 date 2026-12-20 phase=3`；注意必须带 `--auto 1`，否则人类玩家停在起点）；长跑 `--skip-setup --auto 1 --seed 7 --sim 60000 --shot ... --log 2` exit 0，p0 同 M1.22（`node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`）。
- 已知差异：台词框 2 秒计时使用交互主循环 `SDL_GetTicks()`（无头不推进，靠钩子验证）；台词语音与显示并行（语音结束不提前关闭台词框）；週轉/歸還数量输入模式（`bankPrompt` 3/4）下鼠标点击被吞掉、只能键盘输入（M1.24 起已换成通用数量键盘窗口，可鼠标点击/拖动）；还款失败后保持输入模式并播 #0090 2 秒（沿用此前实现，未逐帧对照原版数量键盘行为）；董事长室内右键/Esc 离开台词为 #0091 后回大厅（#0077）；鼠标按下/松开逻辑未做真实交互自动化测试，仅代码审查与钩子/状态机验证。

## 里程碑 1.24（2026-12-19）通用数量键盘窗口（银行柜台/董事长室）

- 依据：09 §7.7/§2.5「通用数量键盘」与 `rich4.asm` `fcn_00452c02`/`fcn_0045297e`/`fcn_00452b36`：Panel#21 帧 0 底图 128×192、帧 1 滑条暗条 108×12、帧 2/3 MAX/Enter 49×25/57×25、帧 4..15 十二个按下键帽（33×17：4=C、5=0、6=退格、7..15=7,8,9,4,5,6,1,2,3）、帧 16..25 数字 0..9（9×19）；Panel#22 为 128×192 逐像素点击码（1=窗/背景可拖、16=滑条、2..15=按键），坐标基准为窗左上角。
- 行为：窗口默认 (256,144)，按住码 1 可拖动并夹紧 x 0..512、y 0..288；码 2=MAX（填上限）、3=Enter（提交）、4=C（清零）、6=退格（多位删末位，否则保持 0）、数字（去前导零、最长 9 位、输入值超过上限即按上限截断）；按下时贴帧（帧号=码，MAX/Enter 对应帧 2/3）；滑条位于 (10,42) 宽 108，亮段宽按 34 点表 `{3,6,9,12,15,19,22,25,28,31,34,38,41,44,47,50,53,57,60,63,66,69,73,76,79,82,85,88,92,95,98,101,104,107}`，点击/拖动按 `dx<=表[i]` 的最小 i 设值 `buf=trunc(max*i/33)`；显示数字右对齐步进 12，贴点 (107,11)。
- 接入（`src/app/main.cpp`）：`NumKeypadUi gKeypad` 与 `keypadOpen/keypadClose/keypadValue/keypadKeyChar/keypadDigitCode/keypadApply/keypadSliderSet/keypadMask/keypadCodeAt/drawNumKeypad`。银行柜台「申請貸款/償還貸款」与董事长室「週轉現金/歸還款項」在台词结束后打开键盘（`bankPrompt`：1=貸款 max=總資產−貸款、2=還款 max=min(現金+存款,貸款)、3=週轉 max=銀行可融餘額、4=歸還 max=特別融資餘額）；Enter 分别调用 `bankLoan/bankRepay/bankFinanceBorrow/bankFinanceRepay`，歸還失败保持输入并重播 #0090 台词，取消/右键/Esc 关闭。键盘打开时显示 Panel#21 窗口，不再显示 Data#517.5 黄色金额提示。键盘输入：数字→对应键码+UI[7]、Backspace→6、C/DEL→4、M→2、Enter→提交+UI[2]、Esc→取消+UI[4]；鼠标按下设按下帧并吞点击，松开时在码 2..15 上生效（3=提交+UI[2]，其余为按键）并 `noDismissUntil=+150`，否则取消按下；滑条拖动 PlaySfx(9)。
- 测试钩子：`--keypad-codes <c,..>`（shot 时按序执行 2..15，3=提交并打印 `keypad: open=.. x=.. y=.. buf=.. value=.. max=.. pressed=.. prompt=.. ask=..`）、`--keypad-press <2..15>`、`--keypad-slider <dx>`、`--keypad-pos <x>:<y>`、`--bank-prompt <1..4>`（直接打开键盘并打印 `bank-prompt: which=.. max=..`）；usage 已补行。
- 验证：构建通过。`--skip-setup --seed 12345 --company-set 1:1:7:0 --bank-at 1 --drive --bank room --sim 5 --log 0`：週轉（`--chair-say 2 --chair-end 1 --keypad-codes 11,5,5,5`）→ `chair-end: speech=2->0 prompt=3 ask=10`、`keypad: open=1 buf=5000 value=5000 max=210000 prompt=3 ask=10`，截图 `build\shot_m124_kp1.png`；提交 `...,3` → `keypad: open=0 buf=5000 value=5000 max=210000 prompt=0 ask=0`；上限/退格/清零/MAX（9×9,6,6,4,13,14,2）→ `buf=210000 value=210000 max=210000`，截图 `shot_m124_kp_codes.png`；歸還（`--chair-say 3 --chair-end 1 --keypad-codes 5,3`）→ `chair-end: speech=3->0 prompt=4 ask=10`、`keypad: open=0 buf=0 value=0 max=0 prompt=0 ask=10`，截图 `shot_m124_kp4.png`；按键/滑条/位置：`--keypad-press 9` 截图 `shot_m124_kp_press.png`（裁剪 `build\kp_press_crop.png`：9 键显示帧 9 按下态），`--keypad-slider 54 --keypad-pos 700:400` → `keypad-slider: dx=54 value=108181 buf=108181` 且窗口夹紧到 (512,288)，截图 `shot_m124_kp_drag.png`（裁剪 `build\kp_drag_crop.png`）；柜台贷款（`--bank-prompt 1 --keypad-codes 11,5,5,5,3`）→ `bank-prompt: which=1 max=150000`、`keypad: open=0 buf=5000 value=5000 max=150000 prompt=0 ask=8`。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot` exit 0，p0 `node=25 points=68`（同 M1.22/M1.23）；长跑 seed 7/60000（带 `--shot`）exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同 M1.22/M1.23）。
- 已知差异：滑条点击把亮段设为鼠标位置对应的阈值（按 asm 反查表推导，未逐像素实测）；数字输入按「输入值超上限即截断」实现（与 itoa/atoi 原逻辑结果一致）；`bankPromptEnter` 中貸款/還款被引擎拒绝时未额外提示，沿用引擎层行为；键盘操作未做真实鼠标自动化测试，以钩子与状态机验证。

## 里程碑 1.25（2026-12-19）通用数量键盘接入股市买卖与一级市场认购

- 依据：09 §7.6（買進/賣出按钮点击弹出数量输入、0..上限）与 09 §7.7「通用数量键盘」、03-stocks §买量规则；反汇编调用点 `rich4.asm` 0x425ea2/0x4265f5/0x426af2/0x426f0f（股市买卖）、0x41d21f（一级市场认购）、0x434665/0x4346bb/0x435228/0x435360（银行柜台/董事长室，M1.24 已完成）。原版所有数量输入都走同一 `fcn_00453544(max)`（Panel#21 数量键盘窗口）。审计确认 M1.24 键盘实现为通用；本轮把股市与一级市场接入同一键盘。
- 引擎（`src/game/board.h/.cpp`）：新增 `AskKind::StockAmount`（第 21 项）；`stockOpenInput` 后可用 `stockInputMax()`（买进=`min(当日可买量, 存款/股价)`，股价用 `std::max(1.0, price)` 防除零；卖出=持股）；`stockCommitQuantity(int n)` 统一提交（买进 n>0 调 `buyStock` + Effect#40、卖出调 `sellStock` + Effect#41；0 张不成交但关闭输入）；一级市场询问 `companySubscribe` 的「是否認購股份（最多 N 張）？」确认（Store `AskKind::StockSubscribe` → 原 Yes/No 框；老式 `answer(true)` 改为只读询问上限 `stockSubscribeMax()` 并转入 `AskKind::StockAmount`，不再自行买全部）；`stockSubscribeCommit(int shares)`（0 张=取消认购；n>0 按 `stockSlotOfCompany` 调 `buyStock(..., 非市场)` + Effect#40）与 `stockSubscribeCancel()`（AskKind None → Phase::Settle，与旧 AI/人类 0 张路径一致）；以上 API 移入 board.h 公共段。`debugSubscribe(ci)` 测试钩子。
- 界面（`src/app/main.cpp`）：`gKeypadPurpose`（0 银行 / 1 股市买卖 / 2 一级市场认购）；`keypadCommit`/`keypadCancel` 按用途分派（1→`game.stockCommitQuantity`；2→`game.stockSubscribeCommit`；0→原 `bankPromptEnter`/`closeBankPrompt`）；股市 `買進` 模式 1 后 `keypadOpen(game.stockInputMax())`、`賣出` 模式 2 同样；`AskKind::StockAmount` 自动 `keypadOpen(game.stockSubscribeMax())`，离开该询问时关闭；股市买卖的旧自绘输入框（`stockInputMode()!=0`）已移除，`AskKind::StockAmount` 不再画 Data#517.5 消息框/YES-NO，仅画数量键盘。键盘事件：数字/Backspace/C/Delete/M/Enter/Esc 走 `keypadApply`/`keypadCommit`/`keypadCancel`（UI[7]/UI[2]/UI[4]）；鼠标按下：码 1 拖动、码 16 滑条、码 2..15 按下键帽并吞点击；松开时若按下仍在则 2..15 生效（3=提交，其余按键）；右键/Esc 取消。每帧维护：purpose 2 随 `AskKind::StockAmount` 生灭；purpose 1 在股市关闭或输入模式结束（`!game.stockOpen() || game.stockInputMode()==0`）时清理。`drawNumKeypad` 在 `renderFrame` 末尾对任意 `gKeypadPurpose != 0` 绘制；股市打开时无后台消息框干扰。
- 测试钩子：`--stock-keypad <slot>:<mode>`（打开股市、选中行、`stockOpenInput(mode)` 并 `keypadOpen(stockInputMax())` 打印 `stock-keypad: mode=.. shares=.. deposit=.. max=..`）；`--subscribe-ci <ci>`（`game.debugSubscribe(ci)` 打开一级市场询问）；`--keypad-codes` 支持 `16`=取消，3=Enter 提交后若键盘已关闭即停止；钩子打印含 `purpose=`。usage/README 已补两行。
- 验证：构建通过（`scripts/build.sh`）。股市买进：`--skip-setup --seed 12345 --stock-give 0:1:5 --stock-keypad 1:1 --sim 3 --shot build\shot_m125_stock_buy.png` → `stock-keypad: mode=1 shares=5 deposit=90000 max=1355`（当日可买=1355 由 90000/40.7 得，上限取当日可买量）；截图键盘位于 (256,144) 盖在股价表上、无黄色提示。输入 10 张 Enter（`--keypad-codes 13,5,3`）→ `keypad: open=0 buf=10 value=10 max=1355 ... purpose=0`，截图 `shot_m125_buy10.png`：现價 90,000→89,593、持股 5→15、平均成本 27.13；卖出（`--stock-keypad 1:2 --keypad-codes 7,3`，输入 7 被夹到上限 5）→ `keypad: open=0 buf=5 value=5 max=5 ... purpose=0`，截图 `shot_m125_sell3.png`：持股 5→0、现價 90,000→90,203。一级市场认购：`--skip-setup --seed 12345 --subscribe-ci 1 --drive --answer y --sim 30 --keypad-codes 11,5,3` → `subscribe-prompt: max=1000`、`keypad: open=0 buf=50 value=50 max=1000 ... ask=0 purpose=0`，截图 `shot_m125_sub.png`：消息「阿土伯 認購台灣人壽50張」、现金 60,000→58,000（每股 40 元×50）；取消（`--keypad-codes 16`）→ `keypad: open=0 buf=0 value=0 max=1000 ... ask=0 purpose=0`；上限夹紧（`9×9`）→ `keypad: open=1 buf=1000 value=1000 max=1000 ... ask=21 purpose=2`。
- 回归：`--skip-setup --auto 1 --seed 12345 --sim 2500 --shot --log 2` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`（与 M1.23/M1.24 一致）；长跑 `--auto 1 --seed 7 --sim 60000 --shot --log 2` exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 rej=0 stop=0 points=20 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=1 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,606,179,68 sf=0 tr=0`（与 M1.22–M1.24 一致）。回归强确认：`--auto 1` 必需，否则 p0 人类停在起点。
- 已知差异：键盘窗口默认固定在 (256,144)（原版由调用点传入位置，但本实现的股市/银行调用点已统一为默认值；可拖动范围 0..512/0..288）；股票买进上限用 `存款/股价` 与当日可买量取小（沿用引擎既有 `stockOpenInput` 上限规则），不逐分复核四舍五入；键盘提交后不再刷新/回显旧输入框；`--stock-keypad` 钩子直接 `keypadOpen` 而不经按钮点击，鼠标路径为代码审查+键盘状态机验证；一级市场认购数量键盘上限取 `m_stockAmount`（原 `companySubscribe` 计算的 1000 张/余额/剩余股数最小值）。

## 里程碑 1.26（2026-12-19）原版「新游戏设置」界面（JUMP#8 / Data#2 / 下拉菜单）

- 依据：`rich4_new_game.asm`（`draw_game_config_menu`、`draw_game_preview`、`draw_game_char_select`、`_rich4_init_new_game_callback`、`draw_history_list` 等）与 `09-ui-layout.md` §8（对齐/字体）、`01-turn-and-movement.md` §2.1（选项表）。原版 `fcn_00406de7` 用 `JUMP#8` 制作设置面板与地图/角色资源：面板帧 `group*20+1`（192×461）；角色底板 `group*20+0`（440×155 棋盘格）+ `Data#2` 12 个角色 72×72；对勾 `JUMP#8` 帧 8（27×25）；按下帧 2=OK / 3=EXIT / 4=箭头；下拉背景帧 {5,6,5,6,6,7}（3/6 行面板）。背景为 `JUMP[group*4+map]` 城市图经全局调色表压暗（实测约每通道 `(c&0xF8)>>1`）并每 100ms 横向滚动 +4px。
- 界面（`src/app/main.cpp`）：重写 `renderSetupScreen(fb, assets, ui, group)` 与原 `NewGameUIState`（新字段 `hoverHit/hoverChar/pressed/dropRow/dropHover/scroll`）。布局：角色格 @(4,10)（命中 x 8..439、y 15..158，`ch=row*6+col`，`row=(y-15)/72`、`col=(x-8)/72`）；已选角色格调暗并保留；悬停角色（未选或已选）右移 1px 并显示 70×20 名称框（第 0 行框在下方、第 1 行在上方）。面板 @(445,10)：地图对勾 @(595,10+{20,52,84,116}[mapIdx])；六行标签 15px 白字粗体黑影（左垂直居中，x=453，y=10+{228,264,300,336,372,408}）；数值 15px 黑字（右垂直居中，右缘 x=600）：人數 二人/三人/四人、資金 300000/200000/100000/50000/30000/10000（`%d` 无千分位）、行進 步行/機車/汽車、土地權限 無限期/二年/一年/六個月/三個月/一個月、遊戲時間 同上、勝利條件 = 資金×{0,100,50,10,5,3}（0 显示「無限」）。地图行命中原版矩形（x 457..625、y 31/63/95/127 各高 31），点击切换选中地图；按下态：OK/EXIT 帧 2/3 @(456,176)/(544,176)，下拉箭头帧 4 @(602,226+36*(idx))；下拉列表矩形 `{561,251,602,320},{536,287,602,425},{561,323,602,392},{536,195,602,333},{536,231,602,369},{516,267,602,405}`，用 JUMP#8 帧 5/6/5/6/6/7 底图，选项右对齐 x=600、垂直中心 `y1+3+23*i`；高亮项红底（0x9A0000）白字黑影，其余黑字。原版 `group = 地图组`：面板帧 `group*20+1`、背景 `group*4+mapIdx`。
- 交互（交互事件循环）：左键按下：若下拉打开且命中项则应用选项并关闭；否则角色格→`setupToggleChar`（M1.27 起按原版：已选且非电脑则移除，否则在 `numChosen < 人数` 时追加，UI[2]）；OK/EXIT/箭头记录 `pressed`；地图行→改 `mapIdx` 并重绘背景/对勾。左键松开：OK（需要至少 1 名玩家角色）→ M1.27 起进入自动补位阶段（`autoFill=true`），补位完成后由 `applyNewGameFromUI` 进入游戏并播放 Effect#5；EXIT→回标题（`titleActive=true`）；箭头→打开对应下拉（`dropRow=pressed-3`）；其余清零。鼠标移动：更新 `hoverHit/hoverChar` 与 `dropHover` 并播 UI[0]。右键：有下拉则关闭，否则等同 EXIT 回标题。背景滚动使用交互循环累计 100ms +4px（`setupScrollT`）。`applyNewGameFromUI` 修正 `gs.stockGroup = newMap & 7`（stage 1 地图使用对应股市/节假日数据）。
- 测试钩子（`--setup-ui 2` 演示界面）：`--setup-hover-hit <0..12>`、`--setup-press <1..8>`、`--setup-drop <0..5>`、`--setup-drop-hover <0..5>`；截图 `build\shot_m126_base.png`（默认：三人/100000/汽車/一年/二年/1000000、CHINA 对勾、未选角色 4/9 调暗）、`shot_m126_hover.png`（悬停角色 7：右移 1px + 名称框「糖糖」）、`shot_m126_drop.png`（總資下拉 6 项、高亮第 3 项红底）、`shot_m126_ok.png`（OK 按下帧 2）、`shot_m126_g1.png`（`--gmap 4`：STAR/ANCIENT/DINOSAUR/ISLAND 面板与背景）。
- 验证：构建通过（`scripts/build.sh`）。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot` exit 0，p0 `node=25 points=68 date 2026-12-20`（同 M1.22–M1.25）；长跑 `--skip-setup --auto 1 --seed 7 --sim 60000 --log 2 --shot` exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同前）。
- 已知差异（M1.28 后更新）：OK 后的原版 50ms 面板入场过渡与底栏玩家图标动画已由 M1.28 实现；角色格状态 2→4 的红叉标记仅由破产流程 `rich4_player_bankrupt.asm:187` 写入 `0x4990f4=2`（见 `rich4_new_game.asm:3739/3811`），新游戏/过关流程不产生，原 M1.27 句“红叉未复刻”已更正；角色选择上限按原版人数 `numChosen < 人数`（M1.27）；悬停/按下音效沿用项目 uiSfx(0/1/4)；设置界面原版鼠标部分（拖动/悬停角色挪位）为代码级实现，无头用钩子与截图验证；新游戏设置界面不再使用旧自绘界面（旧 M1.18 已知差异句已由本条更新）。

## 里程碑 1.27（2026-12-19）新游戏设置：角色选择上限与 OK 后自动补位（rich4_new_game.asm）

- 依据：`rich4_new_game.asm`（`loc_00405339` 点击角色、`loc_00405439` OK、`loc_00405ca0` WM_TIMER 自动补位、`_rich4_select_nth_player`/`_rich4_remove_selected_player`）与 `01-turn-and-movement.md` §2.1–2.2。原版人数来自 `[0x46cb3c]+2`（2/3/4 人），角色格可点上限为人数（`numChosen < 人数`），非“人数+2”；多余被丢弃角色由原版规则释放。
- 交互（`src/app/main.cpp`）：`NewGameUIState` 增 `chosenAi[4]`、`autoFill`、`autoTimer`；`setupToggleChar` 修正为“已选且非电脑则移除并前移，未选且 `numChosen < 人数` 时追加”，点击音效 UI[2]；OK（松开）后至少选 1 人则进入自动补位阶段 `autoFill=true; autoTimer=0`（不再立即开始）。自动补位：100ms 界面节拍（setup 滚动同节拍），`autoTimer` 计到 10 后清零（即第 11 拍执行）；未满人数时从 `0x4990f4[]==0` 的未选角色中 `rng=1103515245*rng+12345; pick=(rng>>16)%未选数` 抽 1 个补入下一槽并 `chosenAi=true`、`numChosen++`、UI[2]；补满后人角色+AI 槽位正确，下一拍 `applyNewGameFromUI` 开始游戏并播 Effect#5。`buildSettingsFromUI` 的 `isAi` 改为 `chosenAi[k]`，人类占前 k 槽、电脑占余槽，与规则一致。补位/入场阶段屏蔽鼠标与右键输入（原版只处理定时器）。
- 测试钩子：`--setup-pick <ch,..>`（按序 `setupToggleChar`）、`--setup-auto <ticks>`（置自动补位并步进 ticks，打印 `setup-auto: ticks=.. finished=.. fill=.. chosen=.. chars=.. ai=.. ok=..`）；`--setup-test "..."` 新增 `pick=<csv>;auto=<ticks>` 子句并打印同样的 `setup-auto`（`fill=1` 表示仍在补位）。`--setup-ui 2` 仍是演示界面。
- 截图与验证：`build\shot_m127_auto.png`（`--setup-auto 22`：chars 4,9,7，AI 标记第 3 人）；`build\shot_m127_pick.png`（`--setup-pick 11`：4,9,11）。`--setup-test "players=3;pick=4,9,2,3"`（第 4 次点选被拒）；`"players=3;chars=4,9;auto=11;seed=7"` 第 11 拍补 1 人（chosen=3 未满）；`"players=3;chars=4,9;auto=22;seed=7"` 补满后 `setup ok ... ai=0,0,1,1`；`"players=4;pick=4;auto=44;seed=7"` → chars 4,6,8,7 ai 0,1,1,1。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot` exit 0，p0 `node=25 points=68 date 2026-12-20`（同前）；长跑 `--seed 7 --sim 60000` exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同前）。
- 已知差异：原版 OK 后 50ms 面板入场过渡与底栏玩家图标动画已在 M1.28 实现；角色格状态 2→4 的红叉标记不属本界面（仅破产流程使用 `0x4990f4=2`，新游戏/过关流程不调用 `fcn_0040423c`）；补位动画按 100ms 节拍逐拍推进（与原版一致），无头截图用 `--setup-auto` 提前步进整拍模拟。

## 里程碑 1.28（2026-12-19）新游戏设置 OK 后 50ms 过渡与底栏玩家图标（rich4_new_game.asm）

- 依据：`rich4_new_game.asm`（`_rich4_init_new_game_callback` 状态 1→2 切换、`loc_00405f04` 状态 2 定时器、`loc_00405d8f`/`loc_00405f80` 绘制顺序、`loc_00405f6a` 结束过渡、`_rich4_select_nth_player`（`JUMP.MKF` 资源 `9 + 角色*3 + 行进方式` 的 20/27 帧左右角色动画，锚点 (65,143) 等）、`ref_0046cb58` 图标 x 表）与 09 §8.2。补位满后原版 `loc_00405ca0`（计数器旧值==10 且 `[0x48a40d]==[0x46cb3c]+2`）停 100ms 定时器、起 50ms 定时器并置状态 2：角色格与面板上移/右移离屏、底栏已选玩家图标右移并每拍换帧，全部离屏后以返回值 1 结束对话框开始新游戏；状态 2 期间 WM_KEYDOWN 0x100 / WM_LBUTTONUP 0x202 / WM_RBUTTONUP 0x205 立即 KillTimer + Post_0402_Message(1) 结束。
- 状态（`src/app/main.cpp`）：`NewGameUIState` 增 `transition`、`transStep`(初 6，每 50ms +2)、`iconStep`(初 4，上限 30，每拍 +1)、`gridY`(初 10)、`panelX`(初 445)、`iconX[4]`、`iconFrame[4]`；新增 `kSetupIconX[3][4] = {{330,110,0,0},{366,220,74,0},{385,275,165,55}}`（2/3/4 人、右→左）；辅助函数 `setupLayoutIcons`、`setupStartTransition`、`setupTransitionTick`（`gridY -= transStep; panelX += transStep; iconX[i] += iconStep`）、`setupAdvanceIconFrames`（按 `JUMP[9+ch*3+traffic]` 帧数递增；状态 0/1 每 100ms、状态 2 每 50ms 一拍）、`setupIconVisible`/`setupTransitionFinished`（按实际帧锚点与宽高判定屏幕相交，检查最后一槽 `np-1`；无资源测试用近似锚点 (70,143) 128×143）。
- 渲染（`renderSetupScreen`）：按原版顺序 背景滚动 → 底栏已选玩家图标（`(iconX - anchorX, 440 - anchorY)`，帧 `iconFrame % nf`）→ 角色格（`gridY`）→ 设置面板（`panelX`，含对勾/标签/数值/按下帧/下拉列表）。图标在面板之下（面板覆盖图标右缘）。
- 交互：补位完成（`setupAutoFillTick` 返回 true）不再直接开局，而是 `setupStartTransition(ngUi)` → 交互主循环累计 50ms 拍推进 `setupTransitionTick` + `setupAdvanceIconFrames`，`setupTransitionFinished(&assets, ngUi)` 时 `finishSetupTransition()`（清 transition、`applyNewGameFromUI`、`setupActive=false`、`setupAtStartup=false`、Effect#5）。过渡中任意键/鼠标松开/右键松开立即 `finishSetupTransition()`（原版 loc_00405f6a）；自动补位与过渡期间鼠标按下、移动、右键按下忽略（原版状态非 0）。人数下拉变更与标题 START/NEW STAGE/F2/过关后返回设置时复位/重排 `iconX`。
- 测试钩子：`--setup-trans <ticks>`（配合 `--setup-ui 2` 与 `--setup-auto 22`：按 50ms 拍模拟过渡并打印 `setup-trans: ticks=.. finished=.. trans=.. iconX=.. gridY=.. panelX=..`；`--setup-auto 22 --setup-trans 5` → `finished=0 trans=1 iconX=401,255,109,35 gridY=-50 panelX=505`；`trans=12` → `gridY=-218 panelX=673 iconX=492,346,200,126`；`trans=60` → 第 32 拍 `finished=1`（实测资源 32 帧 0 锚点 (52,132)，`709-52=657 ≥ 640` 离屏）`iconX=1001,855,709,635 gridY=-1238 panelX=1693`）。`--setup-test "...;trans=<ticks>"` 打印 `setup-auto ... trans=..` 与 `setup-trans ...`（无资源近似判定：`players=3;pick=4;auto=33;trans=40` → `setup-trans ticks=33 finished=1`；`trans=3` → `finished=0 iconX=384,238,92,18 gridY=-20 panelX=475`）。
- 验证：构建通过（`scripts/build.sh`）。截图 `build\shot_m128_trans5.png`（角色格上移 50px、面板右移至 505、3 个玩家汽车图标右移）、`shot_m128_trans12.png`（角色格/面板已离屏、图标继续右移）、`shot_m128_trans60.png`（全部离屏，仅剩压暗滚动背景）。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot --log 2` exit 0，p0 `node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --shot --log 2` exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同前）。
- 已知差异：过渡动画按 50ms 定时器步进（交互循环用 1/60s 累计近似，`--setup-trans` 逐拍精确模拟）；图标可见性/帧计数在交互中逐帧渲染，未复刻原版把离屏标志写回全局变量；过渡结束后 `applyNewGameFromUI` 直接开局（原版经对话框返回值 1），跳过/点击立即开局的等价行为已保留；角色格状态 2→4 红叉不属本界面（破产流程写入），M1.26/1.27 文档句已更正；补位/设置音效沿用项目 uiSfx 映射。

## 里程碑 1.29（2026-12-19）选项面板文本/坐标/标记按原版对齐（rich4_ui_options.asm）

- 依据：`rich4_ui_options.asm`（`_rich4_ui_options_entry`、`fcn_0040fd49` 主面板重绘 + 选中标记、`fcn_0040fc57` 曲目列表）、`rich4.exe` 字符串与表（`0x474a54` 46 条、`0x474b38` 15 行坐标、`0x474b92/0x474c92`），以及 `Data#3` 帧 0–15（16 帧）实际内容。
- 渲染（`src/app/main.cpp` `renderOptionsUi`）：10 个静态标签改为原版字符串与坐标，15px 黑字（字距 1）：左列垂直居中 x=14：遊戲速度 y25 / 動畫過程 y58 / 音 樂 y90 / 音 效 y122 / 自動存檔 y155；居中：樂 曲 (49,202)、視 窗 (209,202)、日、月曆 (286,226)、縮小地圖 (286,258)、組合畫面 (286,290)。选中标记改为原版贴图：速度第 0..speed 格叠 Data#3.5（15×16）@(81+16i,17)；动画开关叠 Data#3.9（15×15 红点）@(98,50)；音乐 1..4 格叠帧 5 @(89+16i,81) 并在 music>0 时帧 9 @(66,82)；音效同 @(89+16i,113)/(66,114)；自动存档帧 9 @(98,146)；视窗组帧 9 @(218,{218,250,281}[view])。曲目列表用原版 8 首名（星際總動員/重回侏儸紀/夢幻伊甸園/打拼為將來/椰林風情畫/浪漫月世界/熱情的夏夜/漫步星空下），12px 粗体白字+黑影、左对齐垂直居中 x=26、y=233+15r；试听中行画红色边框 (18,226+15r,160×14)。右侧三功能格文字改为 日期更改/熱鍵設定/遊戲說明（原版 a54[12..14] 画在 Data#3.10 贴图 (168,2) 内的 (108,31/85/136)）；取消/確定改为 Data#3.3/3.4 贴图 @(194,314)/(266,314) + 20px 黑字居中 (224,328)/(296,328)。移除了此前的速度/开/关/数字/曲目 n/自命名标签/黄色方块高亮与日期字符串显示。
- 交互不变（`kOptHZ`/`optionsHit`）；自创“投降（認輸）”按钮已在 M1.30 移除（改用原版 mode 1 的「認輸投降」）。
- 验证：构建通过；`--options-ui --sim 2 --shot build\shot_m129_options.png`（options: speed=1 anim=1 music=4 sfx=4 autosave=1 view=1）截图文本/标记/按钮与原版对齐；`--options-ui --options-date` 截图 `build\shot_m129_optdate.png` 日期框正常（199×220 @ (221,130)）。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot build\reg_m129.png` → p0 `node=25 ref=0 cash=60000 deposit=90000 points=68 dir=0 host=0,0,0,0`（同 M1.28）；长跑 `--seed 7 --sim 60000 --shot build\long_m129.png` → p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同前）。
- 已知差异：未采用原版选项窗口过程与原版热区行为；快捷鍵表（Data#3.1 表格与原始設定/取 消/確 定 按钮）已在 M1.31 按原版重绘（仍为自绘交互、无原版 100ms 闪键格动画）；Data#3.10/11 功能格已按 M1.30 支持 mode 0/1（mode 2 未使用）；日期对话框仍用 Data#3.2 底图 + 自绘年月/日历/按钮；菜单按钮音效沿用 uiSfx。

## 里程碑 1.30（2026-12-19）选项面板 mode 0/1 与游戏内系统选单（重新遊戲/認輸投降/結束遊戲）

- 依据：`rich4_ui_options.asm`（`_rich4_ui_options_entry` 2749-3036：`mode` 存 `ref_0048bb58`，`a54[mode*3 + 12..14]` 画在 `Data#3.(10+mode)` 的 (108,31/85/136)，`fcn_00456280` 贴到 frame0 (168,2)，返回值 `result&0x7fff`：1→`fcn_00411aa3`、2→`_rich4_player_surrender`、3→`fcn_00411b46`；`bh&0x80`→`fcn_0041906a(1)`）；调用者 `rich4_ui_main.asm:178-211`（标题 OPTION → mode 0）、`rich4_ui_clicking_top_panel.asm:59-62`（游戏内工具列「系統」→ mode 1）；`rich4_main.asm:343-473` 主循环：`ref_0046caf8=1` → 回标题主菜单（`loc_00401c8c`），`ref_0046caf9=1` → 结束程序（`loc_00401e03` 销毁窗口）。
- 状态（`src/app/main.cpp`）：`OptionsUiState` 新增 `mode`（0 标题选项 / 1 游戏内系统）与 `resultAction`（0 无、1 重新遊戲→回标题、2 結束遊戲→退出）。
- 渲染（`renderOptionsUi`）：按 `mode` 叠加 `Data#3.(10+mode)`（177×174）到面板 (PX+168, PY+2)（mode 1 换成帧 11 的三个人物图标）；右侧三格文字 mode 0 = 日期更改/熱鍵設定/遊戲說明、mode 1 = 重新遊戲/認輸投降/結束遊戲（15px 黑字居中 (276,33/87/138)）；移除 M0.89 自创的「投降（認輸）」矩形按钮及其绘制。
- 交互（`optionsUiClick`）：mode 1 时热区 3 = 重新遊戲（`fcn_00411aa3` 语义：设定日期写为系统今天、保存配置、`resultAction=1` 关闭面板），热区 4 = 認輸投降（`surrenderCurrent()`，失败保持面板），热区 5 = 結束遊戲（保存配置、`resultAction=2` 关闭面板）；取消/確定/其他设置项在两模式通用；热区沿用 `kOptHZ`/`optionsHit`（3/4/5 = 右侧三格）。
- 接入：标题 OPTION 打开选项时 `mode=0`；游戏内工具列「系統」按钮与热键动作 21 打开时 `mode=1`；鼠标主循环收到 `resultAction=1` → `setupActive=false; titleActive=true; titleHover=-1`（回标题，`game.update` 因 `titleActive` 停更），`resultAction=2` → `running=false`。
- 测试钩子：`--options-mode <0|1>`（配合 `--options-ui` 设定截图 mode）、`--options-click <HZ>`（headless 点击选项面板热区中心，打印 `options-click: hz=.. action=.. open=.. mode=..`）；`options:` 打印新增 `mode=`。
- 验证：构建通过（`scripts/build.sh`）。`--options-ui --options-mode 1 --sim 2 --shot build\shot_m130_mode1.png` 截图右侧为人物图标 +「重新遊戲/認輸投降/結束遊戲」、自创投降按钮消失；`--options-click 3` → `action=1 open=0`（重新遊戲）；`--options-click 4` → `action=0 open=0`（認輸投降成功）；`--options-click 5` → `action=2 open=0`（結束遊戲）。回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot build\reg_m130.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 god=0 ... host=0,0,0,0 sf=0 tr=0`（同 M1.28/M1.29）；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long_m130.png` exit 0，p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（同前）。
- 已知差异：mode 1 的「重新遊戲/結束遊戲」在无头测试中只验证 `resultAction`，交互主循环按动作回标题/退出；`fcn_00411aa3` 仅把日期写成今天并回标题（不重置本局存档）；`bh&0x80` 的 `fcn_0041906a(1)` 面板资源恢复未复刻；END 后不触发原版主菜单的 re-init 循环（本作直接回标题画面）；选项面板仍为自绘交互而非原版窗口过程。

## 里程碑 1.31（2026-12-19）快捷鍵設定表按原版重做（rich4_ui_options.asm fcn_00410158 / fcn_00411122）

- 依据：`rich4_ui_options.asm` 2749-2868（`_rich4_ui_options_entry` 把 28 个动作名 12px 粗体白字+黑影画在 Data#3.1 左列 x=62、右列 x=208，行 y=33+16i；按钮「原始設定」「取 消」「確 定」15px 黑字居中 (52,296)/(165,296)/(278,296)）；`fcn_00410158` 键名 12px 粗体黑影画在 x=132/284 同行，0..7 项白色 0xF0F0F0、8..27 项黄色 0xF0F000；`fcn_00411122` 快捷鍵窗口过程（监听态闪烁键格计时器、区域 0x64/0x65/0x66 = 原始設定/取消/確定）；表坐标 (156,72)。
- 代码（`src/app/main.cpp`）：`kHotkeyNames[28]` 改为原版动作名（游標上移/游標右移/游標下移/游標左移/確定執行/取消指令/切換選項/切換視窗組/是<YES>/否<NO>/前進指令/選擇骰子數/股市/交易/卡片/道具/查詢/地圖/地圖向左旋轉/地圖向右旋轉/託管/系統/SAVE GAME/LOAD GAME/輔助說明/向上換頁/向下換頁/結束程式）；`renderHotkeyDialog` 重写为原版表格排布（Data#3.1 @(156,72)，动作名列 x=62/208，键名列 x=132/284，居中、12px、白/黄配色、黑影，监听行叠 58×15 半透明白块于键格，底部提示保留）；`optionsUiClick` 按钮区改为原版三块 y278..312（x17..87 原始設定=恢复快捷键默认值并保留面板；x130..200 取消=还原备份并关闭；x242..312 確定=保存配置并关闭）。
- 字体注意：本机 GDI `CreateFontW` + `FW_BOLD` 对中文会画 tofu（□），因此 `put` lambda 仅对纯 ASCII 用 `bold=true`，含中文时用常规字重 + 右移 1px 重绘一次模拟粗体（黑影同理）。
- 验证：`scripts/build.sh` 通过；`--options-ui --options-hotkeys --sim 2 --shot build\shot_m131_hk.png` 表格/键名/按钮文字正确显示；`--hotkey-sel 5` 截图 `build\shot_m131_hk_listen.png` 显示键格高亮；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot build\reg_m131.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long_m131.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68`。
- 已知差异：未复刻原版监听弹窗与按键输入捕获流程（保留现有按键改写）；中文粗体为假粗体近似。键格 100ms 白块闪格与键列热区已在 M1.32 补上。

## 里程碑 1.32（2026-12-19）快捷鍵表闪键格动画与键列热区（rich4_ui_options.asm fcn_00411122）

- 依据：`rich4_ui_options.asm` 2048-2100（WM_TIMER 100ms：`xor byte [0x48bbaa],1`；亮时在按键中心 (x-26,y-7) 起 53×13 填白 0xf0f0f0 并画黑字键名；灭时从 Data#3.1 恢复底图）、2158-2373（鼠标左键命中：左键名格 x∈[156+0x69,156+0xa0)=[261,316)、右键名格 x∈[156+0x101,156+0x138)=[413,468)，y∈[97,336) 以 16px 求行；点动作名区不选中行）。
- 代码（`src/app/main.cpp`）：`OptionsUiState` 新增 `hkFlash` / `hkFlashNext`；`renderHotkeyDialog` 亮相位改原版白块 53×13 @(键中心-26, 行中心-7) + 黑字键名（其余键名保持白/黄色）；`optionsUiClick` 行选择改为只命中键名格（本地 x∈[105,160) 选左列 0..13、x∈[257,312) 选右列 14..27，y=(ly-72-25)/16，0≤r<14），点中即 `hkListen=true` 并清闪相位。
- 主循环：`optUi.open && hkOpen && hkListen` 时每 100ms 翻转 `hkFlash`（首次进入延迟 100ms 后亮）。
- 测试钩子：`--hotkey-flash <0|1>`（配合 `--options-hotkeys`/`--hotkey-sel` 指定截图亮/灭相位）、`--hotkey-cell <N>`（无头点击第 N 项键名格中心，打印 `hotkey-click: cell=.. sel=.. listening=..`）。
- 验证：`scripts/build.sh` 通过；`--options-hotkeys --hotkey-sel 5 --hotkey-flash 1` 截图 `build\shot_m132_flash.png` 中 Esc 键格为白底黑字；`--hotkey-cell 16` 输出 `hotkey-click: cell=16 sel=16 listening=1`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot build\reg_m132.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long_m132.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68`。
- 已知差异：M1.33 起监听按原版实现（78 键表内捕获、Ctrl→0x1100 继续监听、重复键忽略、右键监听中恢复旧键/非监听仅关窗口、键名用原版表名且空键不画）；仍未复刻原版原生输入管线（现用 SDL 键盘事件 + scancode→VK 映射）；未实现原版窗口过程对按钮/行的悬停反馈；闪格计时器已由 M1.34 按原版 `SetTimer(0xfa)` 改为 250ms 固定拍，未对齐原版定时器消息累积误差。

## 里程碑 1.33（2026-12-19）快捷鍵監聽與捕獲按原版對齊（rich4_ui_options.asm loc_0041170f / loc_00411804 / loc_0041183b / loc_00411915 / fcn_00410158）

- 依据：`rich4_ui_options.asm` 2375-2470（WM_LBUTTONUP：0x64 原始設定 memcpy `_default_hotkeys` 0x38 到 0x48bb10 并清监听；0x65 取消只关闭；0x66 確定 memcpy 0x48bb10→cfg+16 后 `_rich4_write_config` 再关闭；点行 `edi>8` 时 `[0x48bba6]=edi`、旧值存 `[0x48bb8c]`、该项清 0）、2465-2555（WM_KEYDOWN：`[0x48bba6]` 监听中才处理；按 wParam 在 `ref_0047edfa` 8 字节项表匹配表内键（78 项，首字节 0 终止），未命中直接重绘返回；命中 0x11 Ctrl→写 0x1100 继续监听；普通键 `word=hotkeys[sel] | VK`，遍历其余 27 项发现完全相同则忽略并继续监听，否则写回并 `[0x48bba6]=0` 停止监听）、2564-2586（WM_RBUTTONUP：监听中恢复 `[0x48bb8c]` 旧值、清监听、重绘返回；非监听则 KillTimer+`fcn_00402460(0)`+恢复屏幕+`Post_0402_Message` 关闭窗口）、610-750（`fcn_00410158` 键名：按 mod 字节与 vk 字节依次查 78 项键表名拼接，空/未知不画；键名 CTRL-/BS/TAB/ENTER/ESC/SPACE/PG UP/PG DN/END/HOME/←↑→↓/INS/数字/字母/F1-F12/`*+-/`/`;=< >?~[\]'`）。
- 键表：从 `Rich4.exe`（RVA 0x7edfa→文件 0x7D3FA）提取 78 项 VK+名称；默认热键表 `_default_hotkeys`（文件 0x7D3C2）与项目 `kHotkeyDefault` 完全一致（末项 0x1151=Ctrl+Q）。
- 代码（`src/app/main.cpp`）：`OptionsUiState` 新增 `hkOld[2]`；替换 `hotkeyKeyName`（原版表名、mod 前缀、空键返回空串），新增 `hotkeyVkName`/`hotkeyVkAllowed`/`hotkeyScancodeToVk`/`hotkeyStartListen`/`hotkeyCaptureVk`/`hotkeyRightClick`；`renderHotkeyDialog` 空键不画并移除监听提示「請按下新按鍵（Esc 取消）」；`optionsUiClick` 选行改调 `hotkeyStartListen`（保存旧键+清空当前项）；主循环 KEYDOWN 在 `hkOpen` 时：监听中仅用 `hotkeyScancodeToVk(ev.key.keysym.scancode)` 捕获，非监听时无 Esc 关闭（原版 WM_KEYDOWN 不处理）；右键 MOUSEBUTTONUP 的 `optUi.open` 分支新增 `hkOpen`→`hotkeyRightClick`（监听中恢复旧键保留窗口；否则仅关快捷鍵窗口，不写配置不关选项面板）。
- 测试钩子：`--hotkey-press VK[,VK...]`（逗号分隔 VK 序列送入监听捕获，打印 `hotkey-press: sel=.. listening=.. key=XXXX`；`--options-hotkeys` 下 `--hotkey-sel N` 先进入监听）；`--hotkey-right 0|1`（模拟右键：监听中恢复旧键/非监听关闭窗口，打印 `hotkey-right: open=.. sel=.. listening=.. key=XXXX`）。
- 验证：`scripts/build.sh` 通过；`--hotkey-sel 0 --hotkey-press 66`→`key=0042 listening=0`；`--hotkey-press 27`（Esc 已被取消指令占用）→`listening=1 key=0000`；`--hotkey-press 17,66`→`key=1142 listening=0`；`--hotkey-press 124`（F13 表外）→`listening=1 key=0000`；`--hotkey-press 17 --hotkey-right 1`→`hotkey-right: open=1 sel=0 listening=0 key=0026`；无监听 `--hotkey-right 1`→`open=0 sel=-1`；截图 `build\shot_m133_listen.png`（键格清空+白块闪格，无提示文字）、`build\shot_m133_ctrl.png`（CTRL-B、→↓←、ENTER/ESC/TAB/SPACE/PG UP/PG DN/CTRL-Q 原版键名）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 2 --shot build\reg_m133.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long_m133.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`。
- 已知差异：原版监听中按键由窗口过程处理，本项目用 SDL keydown 事件 + scancode→VK 映射近似；进入监听时清空该项的显示/捕获一致，但鼠标点击其它热键格会重新保存旧值并再次清空（原版 WM_LBUTTONUP 亦如此）；快捷键测试钩子为非原版。

## 里程碑 1.34（2026-12-19）快捷鍵窗口按下態、鬆開執行與 250ms 閃格節拍（rich4_ui_options.asm loc_004113d9 / loc_0041170f / loc_00411261 / fcn_00451b9e）

- 依据：`rich4_ui_options.asm` 2060-2100（WM_CREATE `SetTimer(hwnd,_callbackSize,0xfa,0)`；WM_TIMER 需 `[0x48bba6]` 监听索引、`[0x46cb01]` 主循环运行标志与定时器 id 命中才 `xor byte [0x48bbaa],1`；亮时画白块 rect 中心±(26,7)=53×13）、2158-2373（WM_LBUTTONDOWN：`[bb9e]==0` 且监听中才忽略键格，窗口坐标左键格 x∈[105,160)、右 x∈[257,312)、y∈[25,264)（+窗口 156,72），`row=(y-25)/16`，`[bb9e]=row+1`/`row+0x10`，`[bb96]=x+0x84`/`+0x11c`，`[bb9a]=y+0x19+row*16+8`，音 UI[1]；按钮 原始設定 x[17,87)·0x64 音 UI[1]、取消 x[130,200)·0x65 音 UI[3]、確定 x[242,312)·0x66 音 UI[2]，y∈[281,311)，均调 `fcn_00451b9e(rect)` 画按下 bevel）、2374-2470（WM_LBUTTONUP：先 `fcn_00451d4e` 清按下态；0x64 memcpy 默认热键到 0x48bb10 并清监听、窗口保留；0x65 只关闭；0x66 memcpy 0x48bb10→cfg+16 + write_config 后关闭；行 1..29：旧值存 `[0x48bb8c]`、`[bba6]=code-1`、清该项键、重绘）、`rich4_graph_struct.asm` 156/310（fcn_00451b9e 上移 1 行并以 ffcn_004552e7(rect,-16) 压暗边缘；fcn_00451d4e 恢复）。
- 代码（`src/app/main.cpp`）：`OptionsUiState` 新增 `hkPress`（1..14 左列、16..29 右列、0x64/0x65/0x66 按钮）；新增 `hotkeyUiMouseDown`（按原版热区判按钮/键格，监听中忽略键格；按钮音 UI[1]/UI[3]/UI[2]）、`hotkeyUiMouseUp`（0x64 回默认+停监听；0x65 恢复备份+关窗；0x66 `optionsSaveConfig`+关窗；1..29 `hotkeyStartListen(code-1)`）；`optionsUiClick` 开头 `hkOpen` 分支改为直接返回（不再在按下时动作）；`renderHotkeyDialog` 增加 `pressedRect`（内缩变暗 0x28000000 + 左上暗边/右下亮边）绘制 `hkPress` 对应按钮/键格的按下态；交互 MOUSEBUTTONDOWN `optUi.open` 时 `hkOpen` 走 `hotkeyUiMouseDown` 否则 `optionsUiClick`；MOUSEBUTTONUP 左键先判 `hkOpen` 走 `hotkeyUiMouseUp`；主循环闪格间隔由 100ms 改 250ms（首次进入监听后 250ms 才亮，`hkFlashNext = now + 250`）。
- 测试钩子：`--hotkey-cell N` 改为按下+松开两段（打印 `hotkey-down: press=..`、`hotkey-click: cell=.. sel=.. listening=..`）；新增 `--hotkey-btn <0x64|0x65|0x66>`（按钮按下+松开，打印 `hotkey-btn-down`/`hotkey-btn` 含 `open/sel/listening/key0`）与 `--hotkey-hold <1..29|0x64..0x66>`（只按下不松开，供截图验证按下态）。
- 验证：`scripts/build.sh` 通过；`--hotkey-cell 3`（未监听）→`hotkey-down: press=4`、`hotkey-click: cell=3 sel=3 listening=1`；`--hotkey-sel 0 --hotkey-cell 3`（监听中）→`hotkey-down: press=0`、`sel=0 listening=1`（键格点击被忽略）；`--hotkey-sel 0 --hotkey-press 66 --hotkey-btn 0x64`→`key0=0026 open=1 listening=0`；`--hotkey-sel 0 --hotkey-press 66 --hotkey-btn 0x66`→`open=0 key0=0042`，`--cfg-file` 写回 72 字节且 b16-17=42 00；`--hotkey-btn 0x65`→`open=0 sel=-1`；`--hotkey-hold 4` 截图 `build\shot_m134_hold.png`（游標左移键格按下 bevel）；`--hotkey-sel 3 --hotkey-flash 1` 截图 `build\shot_m134_flash.png`（白块 53×13）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log --shot build\shot_m134_reg.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log --shot build\shot_m134_long.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`。
- 已知差异：按下 bevel 用矩形内缩变暗+边线近似原版 fcn_00451b9e/ffcn_004552e7；取消按钮只关窗口不恢复内存热键（M1.70 对齐）；快捷鍵/选项面板仍为事件级实现而非原版窗口过程（无原生 SetTimer/WM_TIMER 消息累积误差）；`--hotkey-*` 钩子非原版。

## 里程碑 1.35（2026-12-19）选项面板按下/鬆開语义与是/否确认（rich4_ui_options.asm fcn_004104af / fcn_004103a3 / _rich4_ui_yesno）

- 依据：`rich4_ui_options.asm` 101-300（`_rich4_ui_draw_options`：Data#3.0 @(147,59)，10 个标签 15px 黑字、Data#3.5/3.9 标记、Data#3.10/11 mode 图标、Data#3.3/3.4 取消/確定图片）、2749-3036（`_rich4_ui_options_entry` 窗口过程：WM_MOUSEMOVE 无热区高亮，WM_LBUTTONDOWN 对热区 0..15 按下即动作（速度/音乐/音效/曲目/視窗組/動畫/自動存檔），3..5 只播音、动作留到 WM_LBUTTONUP；7/8 按下音 UI[4]/UI[2]，鬆開才执行；mode 1 的 3..5 通过 `_rich4_ui_yesno` 确认）、`_rich4_ui_yesno`（Data#440 96×48 三帧 YES/NO 条，悬停音 UI[0]，松开 YES→UI[2]/NO→UI[4]，键盘 Y/N，右键不关闭）、`rich4_ui_clicking_top_panel.asm:62`（工具列「系統」→ mode 1）。
- 代码（`src/app/main.cpp`）：`OptionsUiState` 新增 `confirm`（0 无 / 1 重新遊戲 / 2 認輸投降 / 3 結束遊戲）、`confirmHover`（0/1 YES/2 NO）、`helpRequest`（遊戲說明）；`renderOptionsUi` 去掉旧的自绘悬停高亮与旧底部提示，新增 Data#440 96×48 确认条 @(272,176) 居中绘制（帧 0 常态 / 1 YES / 2 NO）；`optionsConfirmResolve`（YES：1→写今日日期+`optionsSaveConfig`+`resultAction=1` 回标题，2→`surrenderCurrent()` 成功才关面板，3→`optionsSaveConfig`+`resultAction=2` 结束；NO 仅清 confirm）、`optionsConfirmHoverAt`（仅 confirm 时悬停音 UI[0]）、`optionsUiDateClick`、`optionsUiMouseDown`（按下即动作：0 速度、1 音乐音量、2 音效音量、3/4/5 只播音、6 试听（音乐关时 UI[3] 错误音）、7/8 取消/確定按下音、9 动画、10 音乐开关、11 音效开关、12 自动存档、13/14/15 視窗組；`hkOpen`/`confirm`/`dateOpen` 时按下分派给各子窗口）、`optionsUiMouseUp`（鬆開只处理 hot zone 3..8：mode 1 的 3/4/5 设 confirm=1/2/3，mode 0 的 3 日期（取当前游戏日期）/4 熱鍵設定（备份 hotkeys、hkOpen）/5 遊戲說明（helpRequest）/7 取消（恢复配置关面板）/8 確定（保存配置、动画/速度/音量生效关面板）；confirm 打开时 YES 区 [272,320)/NO 区 [320,368) y∈[176,224) 松开判定）、`optionsUiClick` 改为按下+鬆開包装。
- 交互：MOUSEBUTTONDOWN `optUi.open` 时走 `optionsUiMouseDown`；MOUSEBUTTONUP 左键走 `optionsUiMouseUp`；MOUSEMOTION 仅 `confirm!=0` 时调 `optionsConfirmHoverAt`；confirm 打开时右键不关闭选项面板；KEYDOWN 在 confirm 打开时 Y/y=YES、N/n=NO（`optionsConfirmResolve`）。
- 测试钩子：新增 `--options-down HZ`（无头左键按下热区中心并打印 `options-down: hz=.. action=.. open=.. mode=.. ...`）、`--options-up HZ`（松开并打印 `options-up: hz=.. action=.. open=.. mode=.. date=.. hk=.. confirm=.. help=..`）、`--options-confirm 0|1`（回答 confirm 并打印 `options-confirm: yes=.. action=.. open=.. confirm=..`）；`--options-click HZ` 仍可用（改为 down+up 包装）。
- 验证：`scripts/build.sh` 通过；`--options-mode 1 --options-down 3`→按下 confirm=0、无动作；`--options-down 3 --options-up 3 --options-confirm 1`→`action=1 open=0`（重新遊戲回标题）；`--options-down 4 --options-up 4 --options-confirm 1`→`action=0 open=0`（投降成功关面板）；`--options-down 5 --options-up 5 --options-confirm 1`→`action=2 open=0`（结束）；`--options-down 3 --options-confirm 0`→`confirm=0 open=1`（取消确认），`--options-down 9`→`anim=0`（按下即生效）、`--options-down 0`→`speed` 变化、`--options-down 1/2`→`music/sfx` 变化、`--options-down 13`→`view=0`、`--options-down 10`→`music=0`、`--options-down 12`→`autosave` 翻转；`--options-up 3/4/5/7/8` 与 `--options-down 3..8` 测试通过；截图 `build/shot_m135_base.png`、`build/shot_m135_confirm.png`（mode1 hz3 松开后 Data#440 YES/NO 条居中）、`build/shot_m135_help.png`（help 窗口覆盖 options）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\reg135.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long135.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`（同 M1.28–M1.34）。
- 已知差异：确认框用 Data#440 96×48 三帧条近似原版（原版为 Data#517/518 窗口）；未真正挂起原版子窗口进程（日期/快捷鍵/說明在同一事件循环内以 `dateOpen`/`hkOpen`/`helpRequest` 标志模拟）；取消/確定按钮按下未换 Data#3.3/3.4 图片帧（原版按下即贴对应帧，本项目仅靠 `hkPress`/热区模型，主选项面板按钮无按下帧绘制；M1.39 已改用 `pressHZ` 贴 Data#3.3/3.4/3.6）；按住后在不同热区松开按松开坐标判定（与原版 WM_LBUTTONUP 一致）。

## 里程碑 1.36（2026-12-19）投影改原版查表（rich4.asm 0x46ccf0 / 0x474910 / fcn_00407a2c；规则 08 §4.2）

- 依据：`08-sprites-and-board-rendering.md` §4.2；`Rich4.exe` VA 0x46ccf0（RVA 0x6ccf0 → 文件 0x6B2F0）为 int16[8][29][29][2]（项小端 (gy,gx)），VA 0x474910（文件 0x72F10）为 int8[8][4] 分数矩阵（-34,11,-14,-25 / -34,-9,16,-25 / -13,-25,37,-9 / 16,-25,36,11 / 37,-9,16,26 / 36,11,-14,26 / 16,26,-35,11 / -14,26,-35,-9）；`fcn_00407a2c` 的 `asr5` 分数法（`fracOffset`/`tablePoint` 推导：col=(X>>5)-(CX>>5)+14、row 同理，分数乘法用 `asr5`）。
- 代码 `src/core/projection.h`：新增 `ProjectionTable`/`projectionTable()`/`loadProjectionTable(exePath)`（运行时解析 Rich4.exe PE 节表读取 G 与矩阵；UTF-8 路径用 `openFileUtf8`）；`Projection::fracOffset`（`asr5` 等价算术右移）、`tablePoint`（表命中时查表，超 29 格窗口以最近格 + 仿射延伸保持 zoom<1 视图连续）、`projectPoint`（表值 + zoom）、`worldToScreen`（表命中时整数表结果：screen=220/260+zoom*offset）、`screenToWorld` 仍为仿射逆（无调用点）；表未加载时全部回退旧仿射公式。
- 代码 `src/app/main.cpp`：`renderFrame` 地面改为原版式逐格映射——表已加载时遍历可见 32×32 地面格（缓冲 2 格），四角 `projectPoint` 得四边形，逐像素逆仿射取 32×32 地面纹理（原版每格贴图 `fcn_004557a1` 思路；不再用整幅 2304×2304 连续仿射采样）；表未加载时保留旧路径。启动时在 `Assets` 打开前 `loadProjectionTable(gameDir + "\\Rich4.exe")`。新增 `--proj-test`（打印表加载与 8 旋转 (32,0)/(0,32) 屏幕偏移后退出，cam 1152,1152）。
- 验证：`scripts/build.sh` 通过；`--data <Rich4目录> --proj-test` exit 0：`loaded=1`，rot0 dx32=(34,-11) dy32=(14,25)，rot1 (34,9)/(-16,25)，rot2 (13,25)/(-37,9)，rot3 (-16,25)/(-36,-11)，rot4 (-37,9)/(-16,-26)，rot5 (-36,-11)/(14,-26)，rot6 (-16,-26)/(35,-11)，rot7 (14,-26)/(35,9)（与 exe 表一致；离线脚本按 frac+表公式对仿射 968 点最大偏差 4.49px，与规则文档 3.3–4.5px 一致）；截图 `build\shot_m136_z1.png`（`--skip-setup --auto 1 --seed 12345 --sim 2 --zoom 1.0`）、`build\shot_m136_def.png`（默认 0.45）、`build\shot_m136_rot2.png`、`build\shot_m136_rot3.png`（`--rot 2/3 --cam 1152 1152 --zoom 1.0`）：地面/道路/地块与 PARK/NEWS 节点图标对齐、旋转视角正常、默认 zoom 边缘外延连续；与旧仿射 `build\shot_z1.png` 差异 148024 像素（bbox (0,40)-(439,479)，最多 4.5px 位移符合预期）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --shot build\shot_m136_reg.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --shot build\shot_m136_long.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`。
- 已知差异：地面四边形按逐像素逆仿射贴格（未做原版扫描线/格顺序表 0x473610 与四角非平行四边形 1px 级边界规则）；超 ±14 格表窗口用仿射延伸（默认 zoom 1.0 时视图在 ±14 格表内；`--zoom 0.45` 可见边缘约 1.3 格为仿射延伸，最小 zoom 0.15 全为延伸近似）；默认 zoom 0.45 非原版 1.0（M1.37 已改为 1.0）；`screenToWorld` 仍仿射。

## 里程碑 1.37（2026-12-19）默认缩放改为原版 1.0（ViewState::zoom）

- 依据：原版棋盘视图为 1:1 像素比例（`README` 与 `08-sprites-and-board-rendering.md`：1.0 = 原版像素大小）；M1.36 遗留“默认 zoom 0.45”差异。
- 代码（`src/app/main.cpp`）：`ViewState::zoom` 默认值 0.45 → 1.0（注释 M1.37）；usage `--zoom` 说明改为 "initial zoom (default 1.0 = original scale)"；`game.setView(st.rot, st.zoom)` 因此把原版 1.0 传给 `Game::m_viewZoom`（請神符可视范围、飞弹范围等 AI 判定随之与原版比例一致）。
- 验证：`scripts/build.sh` 通过；默认视图截图 `build\shot_m137_def.png`（`--skip-setup --auto 1 --seed 12345 --sim 2`，无 `--zoom`）与 `build\shot_m136_z1.png`（zoom 1.0）像素一致（同一路径渲染的 640×480 画面）；`--zoom 0.45` 显式指定仍可与旧截图 `build\shot_m137_045.png` 对应；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\reg137.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`（与基线一致）；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\long137.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`（与基线一致，说明默认 1.0 未改变 AI 结果）；`--proj-test` 输出不变。
- 已知差异：缩放上限 3.0 / 下限 0.15 为重构版功能（原版无滚轮缩放）；默认视角完全按原版 1.0 后，全景查看需用户显式 `--zoom` 或滚轮缩小；既有文档中的早期默认 0.45 截图仅为历史记录。

## 里程碑 1.38（2026-12-19）日期設定對話框按原版重做（rich4_ui_options.asm fcn_0040ff4b / fcn_00410ac3 / fcn_004119e3）

- 依据：`rich4_ui_options.asm` 412-594（`fcn_0040ff4b(date,x,y)`：Data#3.2 @(221,130) 199×220；左框为月份名表 0x474c94（一月..十二月）@(48,32)、右框年份 itoa(date>>16) @(133,30)，15px 黑字影 0x101010；日历首日 (28+23×weekday, 80)，每格 +23x、到 x=166 换行 +18y；选中日先 `fcn_004561be(...,20,16,0x51916c)` 暗绿底再 15px 白字 0xFFFFFF，其他 15px 黑字）、`fcn_004119e3` 2612-2668（把 系 統/取 消/確 定 烘进 Data#3 frame2 中央 (38,196)/(101,196)/(163,196)）、`fcn_00410ac3` 1416-1954（窗口过程：mousedown 按 0x474ce8 8 个热区设 `[0x474d78]` 按下码并播 UI 音、点箭头贴 frame12/13、按三按钮贴 frame14+文字+1px 并播 UI[1]/UI[3]/UI[2]、日历格 ±10x/±8y 命中即改日；mouseup 才执行：箭头 0 月-1（1→12）、1 月+1（12→1）不跨年、2 年-1（下限 1998）、3 年+1、4 系統=今日、5 取消、6 確定回传日期，日历格松开无动作、不校正日数；右鍵取消无音效）。
- 代码（`src/app/main.cpp`）：新增 `kDateHZ[8][4]`、`kDateMonths[13]`、`kDateButtons[3]`、`kDateButtonCx[3]`、`dateIsLeapYear`/`dateDaysInMonth`/`dateWeekday`、`renderDateDialog`（Data#3.2 背景；左框月名 15px 黑居中 @(X+48,Y+32)，右框年 to_string @(X+133,Y+30)；日历首日 (X+28+23×wd, Y+80)，cx+=23 到 X+166 换行 cy+=18；选中日 20×16 0xFF51916C 底+15px 白字居中；三按钮常态文字 15px 黑居中 @(X+38/101/163,Y+196)，`datePress==4+b` 时叠 Data#3.14 56×31 + 文字偏移 1px；箭头按下 `datePress` 0/2 贴 Data#3.12、1/3 贴 Data#3.13）；`OptionsUiState` 加 `datePress=-1`；删除 `optionsUiDateClick`，改 `optionsUiDateMouseDown`（热区命中设按下码、按钮音 UI[1]/UI[3]/UI[2]、日历格按下即改日）、`optionsUiDateMouseUp`（松开执行箭头/系统/取消/確定，日历格与未知码无动作）、`optionsUiDateCancel`（右键取消，无音效）；`optionsUiMouseDown/MouseUp` 的 dateOpen 分支改走以上函数，打开日期框时重置 datePress；右键 `optUi.dateOpen` 改调 `optionsUiDateCancel`。
- 测试钩子：`--date-down IDX`（对日期框热区 IDX 中心模拟左键按下）、`--date-up`（模拟左键松开）、`--date-day D`（点日历第 D 天，按下+松开）、`--date-right`（右键取消），打印 `date-down:`/`date-up:`/`date-day:`/`date-right:`。
- 验证：`scripts/build.sh` 通过；`--options-date` 截图 `build\shot_m138_d3.png`（左框「十二月」、右框 2026、选中日 15 暗绿底白字，日历布局 1 日在周二列、6 日起换行，底部 系 統/取 消/確 定）；`--date-down 1 --date-up` → `date-up: date=2026-01-19 open=1`（12 月 +1 不跨年，符合原版）；`--date-down 0 --date-up` → 2026-11-19；`--date-down 2/3 --date-up` → 2025-12-19 / 2027-12-19；`--date-day 15` → `day=15 open=1`；`--date-down 6 --date-up` → `open=0 game=2026-12-19`（確定）；`--date-down 5 --date-up` 与 `--date-right` → `open=0`（取消，不改日期）；`--date-down 6` 单独截图 `build\shot_m138_p6.png` 验证 Data#3.14 按下帧 + 文字偏移；`--date-down 1` 单独截图 `build\shot_m138_p0.png` 验证 frame13 箭头按下帧；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\shot_m138_reg.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 ... dir=0 ... host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\shot_m138_long.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 ... host=0,606,179,68 sf=0 tr=0`。
- 已知差异：日期框仍以同一事件循环内 `dateOpen/datePress` 状态模拟原版独立子窗口（非原生窗口过程/自绘标题栏）；月名/年/日文字用 GDI 15px（原版位图字体），位置按原版中心坐标；`datePress` 在窗口外松开也按记录热区执行（原版一致）；确认日期仅 `debugSetDate` 改内存日期、不写 RICH4.CFG（原版同样只写 cfg 内存与 `_global_rich4_cfg+8` dword，不落盘）；测试钩子非原版。

## 里程碑 1.39（2026-12-19）選項面板按下態與常態對齊原版（rich4_ui_options.asm fcn_004105f4 / fcn_004106c1 / fcn_004119e3）

- 依据：`rich4_ui_options.asm` 779-836（跳表 ref_0041034b：3..5→fcn_004105f4、7/8→fcn_004106c1）、1067-1179（按下音：三功能列 UI[1]、取消 UI[4]、確定 UI[2]）、1188-1278（fcn_00410838 滑鼠鬆開先還原 Data#3.(10+mode) 圖標條；mode1 進入 yes/no 確認、mode0 呼叫日期/熱鍵/說明對話框並重繪）、2612-2668（入口 fcn_004119e3 把 取 消/確 定 烘進 Data#3.0 與 frame 3/4、把模式標題/圖標條烘進 frame 0/1/10/11）。
- 代码（`src/app/main.cpp`）：`OptionsUiState` 加 `pressHZ=-1`（optionsDefaults 重置；标题 OPTION、快捷鍵系統、工具列系統三處開面板時重置）；`optionsUiMouseDown` 在 `optionsHit` 後記錄 `pressHZ=hz`（無熱區 -1）；`optionsUiMouseUp` 最開頭清除 `pressHZ=-1`；`renderOptionsUi` 正常態改回只貼 Data#3.0（不再常駐貼 Data#3.3/3.4）；按下時 `pressHZ==7` 貼 Data#3.3 @(PX+194,PY+314)、`pressHZ==8` 貼 Data#3.4 @(PX+266,PY+314)、`pressHZ∈3..5` 貼 Data#3.6（101×36，透明底米色邊框）@(PX+kOptHZ[hz].x,PY+kOptHZ[hz].y)（`Framebuffer::blit` 對 alpha=0 透明像素跳過）；取 消/確 定 20px 黑字中心 (PX+224,PY+328)/(PX+296,PY+328) 保留。
- 测试钩子：`--options-down`/`--options-up` 打印增加 `press=` 字段。
- 验证：`scripts/build.sh` 通过；截图 `build\shot_m139_normal0.png`/`shot_m139_normal1.png`（常態：按钮底框与文字来自 Data#3.0）、`shot_m139_down7.png`（取消按下 frame3）、`shot_m139_down8.png`（確定按下 frame4）、`shot_m139_down3.png`（mode0「日期更改」按下列 frame6 边框）、`shot_m139_down4.png`（mode1「重新遊戲」按下列 frame6）；与常態逐像素 diff 区域：down7 取消按钮 rect (341,373)-(402,402) 1767px、down8 確定 rect (413,373)-(474,402) 1710px、down3 (374,73)-(474,108) 564px、down4 (374,127)-(474,162) 564px（精确对应按下帧区域，无越界）；交互：`--options-mode 0 --options-down 7` → `press=7 open=1`（按住中），`--options-down 7 --options-up 7` → up `press=-1 open=0`（取消关闭）、`--options-down 8 --options-up 8` → up `press=-1 open=0`（確定保存并关闭）、`--options-down 3 --options-up 3` → up `press=-1 date=1`（打开日期框）、`--options-down 4 --options-up 4 --options-mode 1` → up `press=-1 confirm=2`、`--options-down 9 --options-up 9` → down `anim=0`、up `press=-1`、`--options-click 7` → `open=0`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\shot_m139_reg.png` exit 0，p0 `char=4 node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 hosp=0 prison=0 hotel=0 ins=0 active=1 cards=0 sleep=0 turtle=0 ally=0 allyDays=0 walk=0 dir=0 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,0,0,0 sf=0 tr=0`；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\shot_m139_long.png` exit 0，p0 `char=4 node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 ... dir=1 god=0 godDays=0 temper=1 cb=1 ct=1 host=0,606,179,68 sf=0 tr=0`。
- 已知差异：原版按下態在 `fcn_004119e3` 把文字烘进 Data#3 frame 3/4/6；本项目以相同位置的 GDI 文字 + 按下帧叠加模拟（frame 3/4 内文字由我们每次重绘补画）；按住后在面板外松开仅清除 `pressHZ` 不执行动作（原版 WM_LBUTTONUP 依据 `[0x474d74]` 动作，本项目松開依手勢位置判定，与原 M1.35 说明一致）；测试钩子非原版。

## 里程碑 1.40（2026-12-19）原版 SAVE*.DAT 只读导入（07 §5 / rich4_save_files.asm）

- 依据：`07-characters-ai-savefile.md` §5 行 325-417（0x00 magic 0x26、0x04 日期 u32、0x08 地图号 u16、0x0a 阶段 u16、0x0c 玩家数 u32、0x10 玩家 4×0x68、0x1b0 人类数、0x1b4 卡片 4×15、0x22c 卡池 30、0x24a 道具池 8、0x204 对象 46×0x18、0x654 道具 4×15、0x6cc 卡池/道具池后接股价历史 0x6f2/0x6f6、0x21f6 持股 48×8、0x2376 股票 12×0x24、0x2526 交易 4×7×12、0x2676..0x26a2 全局、0x26ba 乐透池、0x26be 36 位、0x26f2/0x26f6 新闻/命运指针、0x26fa 新闻牌堆 36、0x271e 命运牌堆 37、0x2743 视角、0x2747 地图块大小、0x274b 地图块、之后每玩家 0x2718+地图块 快照）；样本 `Rich4\Save0.dat`(95371) 与 `SAVE1.DAT`(90111) 验证。
- 代码（`src/game/board.h`）：新增 `bool Game::loadOriginalSave(const std::string &path);`；`SavePreview` 增加 `bool original`、`int gmap`。
- 代码（`src/game/board.cpp`）：新增原版读取辅助函数与 `Game::loadOriginalSave`：整体读入并校验 magic 0x26、地图号 0..3、阶段 0/1、人数 1..4、地图块尺寸与快照长度；用 `MapData::parse` 解析存档地图块并校验节点/地块/设施/企业数与当前地图资源一致；以 `m_stockGroup=gmap; initStocks(gmap)` 载入基础股价后恢复存档地图工作副本；导入 4×0x68 玩家（char/坐标/节点/方向/车辆与工程车计数/骰数/性格/用卡用道具/现金与股票比例/现金·存款·贷款·特别融资·到期/点券/8 个天数计数/银行拒借·停贷/同盟/保险/神与炸弹对象号/颜色/敌意/月统计；control 低 2 位 0→bankrupt、1 人类、2 电脑，bit2→autopilot）、15 卡与 13 道具、卡池 30 与道具池 8、股价历史游标/表、48 组持股（股数/平均成本）、12 支股票 0x24 动态字段、交易栏 4×7×12（ageDays=0）、地图对象 46×0x18（1..15 神明含死神/16 路障/17 地雷/18 定时炸弹；godDays/bomb timer 用规则默认 7/13/38）、乐透池与 36 位置、新闻/命运指针与牌堆、日期/当前玩家/行进方式/土地期限/最大天数/胜利目标/总资金/物价指数/日数与月数/休市日/基期与市场指数/视角/stage；清空全部临时状态（Phase::Idle、询问/消息/通知/面板/商店/股市/乐透/拍卖/月报/破产权待定/快照/回合标志等）；`peekSaveInfo` 增原版分支（读取头与玩家 char 字节）。
- 代码（`src/app/main.cpp`）：新增 `--orig-save-info <file>`（打印预览并退出）与 `--orig-load <file>`（先 `peekSaveInfo` 取 gmap、加载对应地图，再导入，打印 state/player/lands·objects·stocks 统计）；`--load-test` 对自定义档失败时回退原版导入；`renderSaveLoadUi` 地图图标改用 `SavePreview.gmap`；读档槽位 `slotPathFor` 在 `rich4_saves\SAVE%d.DAT` 不存在时回退 `gameDir\SAVE%d.DAT`（原版存档目录）；交互读档对原版存档走「清预览 → 按 gmap 载入地图 → loadOriginalSave → 刷新角色帧/镜头」；无头/交互存档仍写自定义 `R4SV0002`。
- 验证：构建通过；`--orig-save-info` Save0 → `original=1 gmap=3 stockGroup=0 stage=3 date=2002-10-23 players=4 chars=5,4,11,3`、SAVE1 → `original=1 gmap=7 stockGroup=1 stage=3 date=2002-09-17 players=4 chars=10,9,4,11`；`--orig-load Save0.dat` exit 0 → `orig-load state: date=2002-10-23 players=4 current=0 char=5 node=60 cash=0 deposit=0 loan=0 points=0 days=295 fund=300000 priceIndex=5 traffic=0 deadline=0`、`orig-load lands=43/56 objects=46 stocks=12`；`--orig-load SAVE1.DAT` → `date=2002-09-17 players=4 current=0 char=10 node=4 cash=150000 deposit=150000 loan=0 points=0 days=0 fund=300000 priceIndex=1 traffic=0 deadline=0`、`lands=0/1 objects=46 stocks=12`；`--orig-load --skip-setup --auto 1 --seed 12345 --sim 300` 载入后继续模拟 exit 0（SAVE1 p0 node 4→4003；Save0 P1 阿土伯节点 87 现金 313273/存款 3006949/328 点）；截图 `build\shot_m140_save0.png`（Save0 地图与建筑）、`build\shot_m140_save1.png`（SAVE1 ISLAND 地图、小丹尼）；`--save-ui 1` 读档面板正常输出（`build\shot_m140_loadui.png`）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\shot_m140_reg.png` exit 0，p0 与 M1.39 基线一致（node=25 points=68）；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\shot_m140_long.png` exit 0，p0 与基线一致（node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68）。
- 已知差异：只读导入，写档仍为自定义 `R4SV0002` 格式（不写回原版格式）；原版时光机快照（每玩家 0x2718+地图块）与未知字段（0x4990f0 等）不导入；原版读档后以 GetTickCount 重播种 RNG 未复刻（保持当前 RNG 继续）；原版地图块须与当前版本地图资源节点/地块数一致，跨版本差异会被拒绝；原版存档槽只通过 `rich4_saves\` 无档时回退 `gameDir\SAVE*.DAT` 被列出。

## 里程碑 1.41（2026-12-19）原版 SAVE*.DAT 写回（07 §5 / rich4_save_files.asm）

- 依据：`07-characters-ai-savefile.md` §5 行 325-417 的 0x26 布局，以及 M1.40 导入所反推的可写字段（0x00 头 / 0x10 玩家 4×0x68 / 0x1b0 人类数 / 0x1b4 特殊角色 / 0x204 对象 46×0x18 / 0x654 道具 4×15 / 0x22c 卡池 / 0x24a 道具池 / 0x6f2 股价历史 / 0x21f6 持股 48×8 / 0x2376 股票 12×0x24 / 0x2526 交易 4×7×12 / 0x2676..0x26a2 全局 / 0x26ba 乐透池 / 0x26be 36 位 / 0x26f2 新闻指针 / 0x26f6 命运指针 / 0x26fa 新闻牌堆 36 / 0x271e 命运牌堆 37 / 0x2743 视角 / 0x2747 地图块大小 / 0x274b 地图块 / 之后每玩家 0x2718+地图块 快照）。
- 代码 `src/core/mapdata.h`：`MapData` 新增 `std::vector<uint8_t> raw;`（`parse` 保留原地图块字节，`clear` 清空）。
- 代码 `src/game/board.h`：新增 `bool Game::saveOriginalFile(const std::string &path) const;`。
- 代码 `src/game/board.cpp`：新增写入辅助 `origWrU16/I16/U32/I32/F32` 与 `Game::saveOriginalFile`（校验后按原版布局缓冲）：头 magic=0x26、日期（日/月/年）、地图号（gmap&3）、阶段（gmap>>2）、人数；4×0x68 玩家（美术/坐标/节点/上次节点/方向/车辆低 2 位+工程车高 6 位/骰数/角色/性别表/control=kind+autopilot bit2/aiFlags/性格/AI 现金·股票百分比/贷款比例表/现金·存款·贷款·特别融资·到期/点券/8 个天数计数/银行拒借·停贷/同盟·保险天数/神明槽·炸弹槽(对象号)/月坏运/敌意/月统计/aux0=1 人 2 电脑其余 0）；15 卡与 13 道具、卡池 30、道具池 8；46 对象槽（1..14 固定槽、15/16→槽 14..15、17→16..25、18→26..35、19..36 其余；空槽 type=0；节点 state 写槽号<<16；+1 方向、+4 计时、+5 宿主+1、node 仅非宿主对象写）；股价历史游标与 48 组持股（股数+平均成本）；12 支股票（公司 id/流通池/额度/基础价/昨收/现价/波动/动量/末次消息量，名指针 0、其余常量写原版 68/1）；4×7×12 交易栏（kind/挂牌价/到期日）；全局（人类数/当前玩家/最大天数/目标资产/总资金/涨跌停参数/日数/月数/当前与上月物价指数/休市日/基期/市场指数/日期/视角/0x26d0 与 0x474cb4 原值）；乐透池与 36 位标记、新闻/命运指针与牌堆；地图块（`map.raw` 拷贝后覆盖：节点 state 动态位重算 = 原 state 0xFF0000FF 位 + 玩家占位 0x100<<p + 对象槽号<<16；地块 owner/level/angle/isChain/tmpState/价格/建价/过路费/上次过路费/过期日；设施全部字段含 type/owner/level/angle/tmpState/researchItem/researchTurns/费用/过期；商业企业按当前）；每玩家时光机快照区写 0；结构不合法返回 false。
- 代码 `src/app/main.cpp`：新增 `--orig-export <file>`（`Game::saveOriginalFile`；无头测试钩子打印 `orig-export <file> -> N` 与 `orig-export info: original=1 gmap=.. date=.. players=4 chars=..`）；usage 增行。
- 代码修正（M1.40 导入 bug）：对象方向由错误读 `obj+4` 改为 `obj+1`；寿命/计时读 `obj+4`（限 0x7F）；宿主对象号优先读 `obj+5`（host+1），否则按玩家 godObj/bombObj 反查；空对象槽（node==0 且 host<0）不再加入 `m_objects`（objects 46→8）。
- 验证：`scripts/build.sh` 通过；新局导出 `--skip-setup --auto 1 --seed 12345 --sim 2 --orig-export build\orig_m141_freshb.dat --log 1 --shot build\shot_m141_freshb.png` → `orig-export ... -> 1`、info `original=1 gmap=0 date=2026-12-19 players=4 chars=4,9,3,0`；回读 `--orig-load build\orig_m141_freshb.dat` → `orig-load state: date=2026-12-19 players=4 current=0 char=4 node=23 cash=60000 deposit=90000 loan=0 points=0 days=0 fund=150000 priceIndex=1`、`orig-load lands=0/51 objects=8 stocks=12`；Save0 往返 `--orig-load Save0.dat --orig-export build\orig_m141_save0b.dat` → `lands=43/56 objects=8 stocks=12`、导出 info 与 M1.40 一致，长度 95371=95371、剩余差异 19826 字节（快照 19666；玩家名指针 15；特殊角色表 13；对象动画浮点 91；股票名指针 35；全局浮点 4；地图块 commercial +0x1c 2）；SAVE1 往返 `lands=0/1 objects=8`、长度 90111=90111、diff=87 字节；节点 state 往返 0 差异；`--orig-save-info` 与 `--orig-load` 输出不变；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\shot_m141_reg.png` exit 0，p0 与 M1.39/1.40 基线一致（node=25 points=68）；长跑 `--auto 1 --seed 7 --sim 60000 --log 2 --shot build\shot_m141_long.png` exit 0，p0 与基线一致（node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68）。
- 已知差异：**未在正版 Rich4.exe 中实际读入验证**（仅结构/往返互证与 07 §5 布局一致）；时光机快照区写 0、玩家/股票名指针写 0、特殊角色表与对象 +7/+8..+17 动画浮点/市场趋势浮点写 0、commercial +0x1c..+0x1f 未跟踪（观察值 2 字节）；aux0..aux3 写默认，读回时工程车剩余/梦游骰数等会丢失；`--orig-export` 仅 CLI 无 UI，不更新 `rich4_saves` 槽位；写回文件覆盖原文件需显式调用（不对原版目录自动写入）。

## 里程碑 1.42（2026-12-19）原版存档模板保留（读入原版 SAVE*.DAT 后往返字节一致）

- 依据：M1.41 往返差异来自快照/名指针/特殊角色/对象动画浮点/commercial 等未跟踪字段；改为保留整份导入的原始字节作为模板，导出时只覆盖当前状态字段。
- 代码 `src/game/board.h`：新增 `std::vector<uint8_t> m_origTemplate;`（原版存档原始字节模板）。
- 代码 `src/game/board.cpp`：`Game::init` 清空模板；`loadFromFile` 成功时清空模板；`loadOriginalSave` 末尾保存模板（`m_origTemplate = b;`）；`Game::saveOriginalFile` 计算所需长度，模板长度/magic 0x26/玩家数/地图号/阶段匹配时从 `b = m_origTemplate` 起步，地图块仅在无模板时从 `map.raw` 拷贝，删除股票名指针写 0，玩家 `savedDir` 仅新局写 0x0F；模板存在时保留“未首次落地玩家”（ctrl=0 且 aux0≠0）的原版 aux0 与角色状态字节，不把导入时按出局处理的玩家写成破产/被击败。
- 验证：`scripts/build.sh` 通过（exit 0）；Save0 `--orig-load Save0.dat --orig-export build\orig_m142c_save0.dat` 长度 95371 相等、差异 0 字节；SAVE1 `--orig-load SAVE1.DAT --orig-export build\orig_m142c_save1.dat` 长度 90111 相等、差异 0 字节（`orig-export info` 不变）；导出档回读 `--orig-load build\orig_m142c_save0.dat --sim 100 --log 1` exit 0，状态与直接读 Save0 一致（date=2002-10-23、players=4、char=5 node=60、lands=43/56 objects=8 stocks=12）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1 --shot build\shot_m142_reg.png` exit 0，p0 与基线一致（node=25 points=68）；长跑 `--auto 1 --seed 7 --sim 60000 --log 1 --shot build\shot_m142_long.png` exit 0，p0 与基线一致（node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68）；截图 `build\shot_m142c_save0.png`/`build\shot_m142c_save1.png`。
- 已知差异：模板仅保存在内存：自定义读档/新局会清除，导出到文件后再次导入仍以新模板为基础；模板保留未知字段但不更新（如快照、对象动画浮点、特殊角色表、市场趋势浮点）；M1.43 起 `ctrl=0 且 aux0≠0` 的未首次落地玩家按首回合空降随机落点处理（见下），模板存在时 aux0 与角色状态字节保持原样；`--orig-export` 仍仅 CLI 无 UI，写回原版目录仍需显式参数。

## 里程碑 1.43（2026-12-19）原版存档未首次落地玩家按首回合空降处理

- 依据：`07-characters-ai-savefile.md` §5（`control=0 且 aux0≠0` 为未首次落地；SAVE1 的 P1–P3 为电脑 aux0=2）与 §2.1；`11` §6.4 开局空降；`rich4.asm` `fcn_00418ebd`/`fcn_00418c55` 落地后放弃 control=0 逻辑。
- 代码 `src/game/board.h`：新增 `bool playerUnplaced(int pi) const;`（`active && !bankrupt && node==0 && x==0 && y==0`）与 `bool placeUnplacedPlayer(int pi);`。
- 代码 `src/game/board.cpp`：`placeUnplacedPlayer` 随机取 `state & 0x80ffff00 == 0` 且有邻点的节点（排除其他玩家与物件所在节点），`lastNode` 随机取非 0 邻点，`dir=directionBetween(last,node)`，坐标取节点坐标（原版在起跳空降处写坐标，落地后 control=aux0）；`m_objects` 不参与占用判定（与 `_rich4_find_random_unoccupied_node` 一致：只查节点 state 位，重构版无节点占用位，改为按玩家/物件位置排除）；`Game::tick` 的 `Phase::Idle` 在 `!m_turnStarted` 时若 `playerUnplaced(m_current)` 先调用（AI/人类同）；`saveOriginalFile`：未落地者写 `control=0/aux0=原值（1/2）` 而非误写出局，`aux0` 由 `unplaced ? (ai?2:1) : ctrl` 得出；角色状态字节（0..3）仅在有模板时保留未使用角色的原值。
- 代码 `src/app/main.cpp`：新增 `resetStartDropUnplaced(game, enabled)`（清空 gStartDrop，`pending[k]=playerUnplaced(k)`）；`beginStartDrop` 开头 `if (game.playerUnplaced(player)) game.placeUnplacedPlayer(player);`；三处读档（`--load-test`、`--orig-load`、交互读档）改用 `resetStartDropUnplaced`（原版读档后未落地者也要空降）；两处无头测试载入钩子（`--load-test`/`--orig-load`）从 sim 循环之后移到 sim 循环之前（修复 `--orig-load --sim` 实际轮到模拟的是新局而非载入档）；交互读档后设置 `st.camX/camY` 与 `follow=true`（空降时相机跟落点），并清 `gPlayAgainUi/gEndFlowHandled/gStageClear/gGodFx`。
- 验证：`scripts/build.sh` 通过；`--orig-load SAVE1.DAT` → P1–P3 `ai=1 active=1 node=0`（之前 `active=0`）；`--orig-load SAVE1.DAT --drive --answer n;n;...（40 个 n）--sim 1500 --log` → P1 node=37、P2 node=33、P3 node=68，均 `active=1`，P0 node 4→1；`--orig-load Save0.dat --orig-export` 与 `--orig-load SAVE1.DAT --orig-export` 往返长度分别 95371/90111，差异均 0 字节；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` → p0 `node=25 points=68`；长跑 `--auto 1 --seed 7 --sim 60000` → p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68`（基线一致）。
- 已知差异：原版空降动画的帧数与起跳坐标取整仍按原版 `fcn_00418c55` 近似（100ms×20 拍，起跳 x/y 由节点坐标转换）；随机落点用 `nextRandom()`（原版用 CRT `rand()`，读数时机不同，落点不保证逐拍一致）；未落地玩家若在首回合空降前被保存仍按未落地写回；`--orig-load` 后的空降是直接放到落点（原版跳伞动画帧由既有 `gStartDrop` 负责）。

## 里程碑 1.44 托管 AI 设置面板按原版重做（Panel#77 / rich4_ui_ai_settings.asm / 07 §3.1）

- 参考：`rich4_ui_ai_settings.asm`（`fcn_0041e594` 入口、`fcn_0041dda9` 窗口过程、`fcn_0041db91` 重绘、`fcn_0041da61` 百分比条）、`07-ai-behavior.md §3.1`、`09-ui-layout.md §8.2`（文本对齐/竖排）。
- 代码（`src/app/main.cpp`）：`AiUiState` 改为原版草稿结构——`AiUiSlot slot[4]`（player/control/flags/temper/cashPct/stockPct）+ `sel`/`zone`/`press`，去掉旧的 `player/autopilot/hover` 等字段；新增原版热区表 `kAiZoneRect[15][4]`（zone 2..14，屏幕坐标，严格不等式）与 `kAiTemperDotY[3]={195,227,259}`；`aiUiLoad`（列出 `isHumanPlayer` 的人类槽，`control=1|(autopilot?4:0)`，`flags=card|tool<<1`）、`aiUiHit`（先槽页签 x∈(110,226) y∈(70+83i,153+83i)，返回 `100+i`；再 zone 2..14）、`aiUiSliderValue`（`((x-310)/8)*10` 夹取 0..100）、`aiUiMouseDown`（点当前页签翻转 `control bit2` 托管；`7..12` 记 press；13/14 设值）、`aiUiMouseMove`（仅 zone 13/14 拖动更新）、`aiUiMouseUp`（2/3 翻 flags，4..6 设个性，7..10 比例 ±10，11 把所有槽 `setAiConfig`+`setAutopilot` 写回并关窗，12 关窗不写回）。
- 渲染 `renderAiSetup`：Panel#77.0 @(102,62)；标签按原版坐标/字体烘进画面——20px 粗体白字黑影「託管AI」(173,26)、「個  性」(173,114)、「資金運用比例」(249,246)，16px「使用卡片」(244,53)/「使用道具」(244,84)/「乖寶寶」(244,141)/「普通人」(244,173)/「大老奸」(244,206)；「現金」右缘 191 垂直居中 277、「存款」左缘 305 @277、「股票」右缘 191 @310、「資金」左缘 305 @310；20px 常规黑字竖排「確定」(397,125)/「取消」(397,213)（行距 21）。槽页签 Panel#77.2（常态）/1（选中槽），头像 Panel#77.6+角色号（锚点定位）；托管红点 frame3 @(121,106+83i) 画在所有已占槽，选中槽另画 使用卡片 @(288,107)、使用道具 @(288,139)、个性 @(288,kAiTemperDotY[temper])。百分比条：`blitPart` frame0 子区 (208,265)-(288,322) 恢复屏幕 (310,327) 80×57，再按 `>10*i` 画红条 `fillRect(311+8i,328/361,7,22,0xFF0000)`。按下态：zone 7..10 画 Panel#77.4/5 箭头 @(x0+1,y0+1)；11/12 用 `fillRectBlend(40×56,0xA0000000)` 近似原版调色板 -12 填充。
- 交互（`src/app/main.cpp`）：`SDL_MOUSEBUTTONDOWN` 在 `aiUi.open` 时调用 `aiUiMouseDown(aiUi,lx,ly)` 并抑制通用 `uiSfx(1)`；`SDL_MOUSEBUTTONUP` 调 `aiUiMouseUp(aiUi,game)`；`SDL_MOUSEMOTION` 调 `aiUiMouseMove(aiUi,lx)`（无 hover 音效）；删除旧 AI 的 1..4 键切换、松开即点与悬停逻辑；右键仅关窗不播 UI[2]；`Esc` 仍关闭。
- 测试钩子：`--ai-down X,Y`（按下）、`--ai-move X`（滑块移动）、`--ai-up`（松开）、`--ai-click X,Y`（可重复，按下+松开）、`--ai-state`（打印草稿槽与玩家 AI 配置），均在 `--ai-shot` 前作用于 `shotAi`。
- 验证：`scripts/build.sh` 通过；`--skip-setup --seed 12345 --sim 2 --ai-ui 1 --ai-state` → 槽0 `player=0 control=1 flags=3 temper=1 cash=40 stock=25`；`--ai-click 160,100` → `control=5`（当前槽切托管）；`--ai-click 288,107 --ai-click 288,139` → `flags=0`；`--ai-click 346,203` → `temper=0`；`--ai-click 303,339 --ai-click 397,339` → cash 40→30→40；`--ai-down 350,339 --ai-move 382 --ai-up` → `cash=90`；`--ai-click 346,203 --ai-click 160,100 --ai-click 499,187` → 关窗并写回 `p0 autopilot=1 ai=1 temper=0`；`--ai-click 499,275`（取消）→ 关窗不写回；`--humans 2` 时两个人类槽正确列出，点第 2 槽两次 `sel=1 control=5`；`--ai-down 499,275` → `zone=12 press=12`（暗色按下态）；`--ai-down 303,339` → `zone=7 press=7`（箭头按下帧）；截图 `build/shot_m144_base.png`、`shot_m144_a1.png`（托管红点）、`shot_m144_h2.png`（双人槽）、`shot_m144_hold_arrow.png`、`shot_m144_hold_cancel.png`；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` 与长跑 `--auto 1 --seed 7 --sim 60000` p0 基线不变。
- 已知差异：11/12 按下态用 0xA0000000 暗色近似原版调色板索引 -12 填充；滑块拖动夹取 0..100（原版字节直接存）；面板标签/图标定位按原版像素规格用本重构文字系统重绘，未在真实原版中逐像素比对；其余面板交互仍为简化模型。

## 里程碑 1.45 过关→阶段通关标记与结束流程（01 §8.3 / rich4_new_game.asm fcn_004075c1 / 主循环）

- 参考：`rich4_new_game.asm` `fcn_004075c1`（先置 `0x4990f0[game_map]=1`，读 JUMP/关卡面板与 JUMP#8，逐图盖星章，四图全清时 `sprintf(END%02d.AVI, 角色号+1)`（stage 1）或 `END.AVI`（stage 0），随后 THANKS/OVER.AVI 并置退出标志）、主循环结束码分派（1/3 回主菜单并清 `0x4990f0`、2 过关→新游戏设置、4 读档、失败流程 PLAY AGAIN?）。
- 代码（`src/game/board.h` / `src/game/board.cpp`）：`Game` 新增本阶段 4 图通关标记 `m_mapCleared[4]` 与 `mapCleared/setMapCleared/clearMapCleared/allMapsCleared`；自定义存档新增 `CLR1` 块（写入/读取，旧档缺省全 0）；原版存档导入/导出读写 `0x26aa..0x26ad`；`debugForceEnd(code)` 供测试。
- 代码（`src/app/main.cpp`）：删除全局 `gStageCleared[8]`，过关画面改为读 `game.mapCleared`；`StageClearUi` 新增 `after`（0 回新游戏设置 / 1 回主菜单）；`stageClearStart(game,gmap,after)` 取第一位未出局玩家的角色；新增 `EndFlowAction`/`endFlowAction(game,gmap)` 与 `endingAviLog(stage,character)`；主循环结束分支：读档界面 / 过关画面 / 四图全通结局（记录 `ending: stage=%d avi=END%02d.AVI|END.AVI,THANKS|OVER.AVI exit=1` 后退出；AVI 为 5112 字节 Indeo 占位无法解码，跳过播放，已知差异）/ 回标题；进入标题时清空通关标记；失败流程保持 PLAY AGAIN?。
- 测试钩子：`--map-cleared <csv>`、`--end-test <code>`、`--end-ticks <N>`（打印 `end-test: code=%d action=%d cleared=%d%d%d%d`，2/3 时启动过关画面并推进 N tick；Ending 打印 `ending:` 行），`--stage-clear` 改用 `setMapCleared` 并传 after=0。
- 验证：`scripts/build.sh` 通过；`--end-test 1/4` → action=1/4；`--map-cleared 0,1 --end-test 2` → action=2 cleared=1100；`--end-test 3` → action=3 cleared=1000；`--map-cleared 2,3 --end-test 2` → action=5 cleared=1111 并打印 `ending: stage=0 avi=END.AVI,OVER.AVI exit=1`；`--gmap 4 --map-cleared 1,2,3 --end-test 2` → `ending: stage=1 avi=END01.AVI,THANKS.AVI exit=1`；`--map-cleared 0,2 --save-test` → `--load-test … --end-test 2` → cleared=1010（CLR1 往返）；`--stage-clear 200 --map-cleared 0` 截图 `build/shot_m145_star.png` 两行星章正确；`Save0.dat`/`SAVE1.DAT` 原版往返差异 0（95371/95371、90111/90111 字节）；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=25 points=68`、长跑 `--auto 1 --seed 7 --sim 60000` p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68` 基线不变。
- 已知差异：四图全通结局 AVI 未解码（占位跳过并直接退出）；过关/标题交互流程的无头测试只覆盖 `end-test` 分类与截图，未在真机逐帧验证；`--stage-clear` 钩子仍强制把当前图与组内下一图置为通关以便截图。

## 里程碑 1.46（2026-12-19）时光机快照随自定义存档保存/读取

- 参考：`docs/rules/07-save-format.md` §5.5（原版快照结构：0x2718 字节状态 + 地图块，4 玩家槽）、`05-tools-and-shop.md` §3.10（时光机道具 10 回到最近快照）、`01-game-flow.md`（每回合开始存快照）；原版 `SAVE*.DAT` 与自定义档共用快照概念。
- 代码（`src/game/board.cpp`）：`serializeState()` 在 `CLR1` 之后追加 `SNAP1` 扩展块——4 槽（uint8 valid 后逐字段写 players/lands/facilities/objects/cardPool/toolPool/priceIndex/fund/day/year/month/dayOfMonth/lotteryPool/lotteryOwner/stocks/playerStocks/commercials/history/historyCursor/marketClosedDays/marketIndex/monthCount/dayCount/fateDeck/newsDeck/fatePtr/newsPtr/rng/current，全部 POD 或显式字段）；`deserializeState()` 重置 `m_snapshots` 后按 `SNAP1` 读入 4 槽（带 n 上限校验）：旧档无块则 4 槽保持无效，向后兼容。
- 代码（`src/game/board.h`）：`debugRestoreSnapshot(int)` 测试入口；`src/app/main.cpp`：新增 `--load-usetool <id>`（读档后对当前玩家使用道具，失败不报错）与 `--snapshot-restore <slot>`（读档后恢复指定槽并打印 `snapshot-restore N -> 1/0`）两个测试钩子及用法行；`board.h` 存档注释更新为含快照。
- 验证：`scripts/build.sh` 通过（仅既有 `m` 未使用 warning）；`--snapshot --save-test` → `snap 1 0 0 0`，`--load-test --log 1` → `snap 1 0 0 0`；参考态 A（auto 1 seed 12345 tools 10 sim 0：p0 node=23 ref=8001 cash=60000、p1 node=14 cash=75000）与「B 存快照后 sim 2000（p0 node=25 points=68、p1 node=73、cur=3）→ C 读档 + `--snapshot-restore 0`」对比，C 的 p0/p1/date/dice 与 A 完全一致；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=25 points=68` 不变；长跑 `--auto 1 --seed 7 --sim 60000` p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 host=0,606,179,68` 不变；截图 `build/shot_m146_reg.png`、`build/shot_m146_long.png`、`build/shot_m146_d.png`。
- 已知差异：快照随自定义档保存/读取（`SNAP1`，自定义格式内部扩展）；原版 `SAVE*.DAT` 的快照区（每玩家 0x2718 字节 + 地图副本）于 M1.47 起可导入/导出（见下）；`--load-usetool` 为测试钩子，交互模式读档后时光机走道具面板路径。

## 里程碑 1.47（2026-12-19）原版 SAVE*.DAT 快照区导入/导出（07 §5.5）

- 参考：`docs/rules/07-characters-ai-savefile.md` §5.5（原版时光机快照区：`0x274b+地图大小` 起，每玩家 `0x2718+地图大小` 字节，4 玩家槽；布局 valid+0、日期+4、玩家+8(0x1a0)、特殊角色+0x1a8(0x50)、对象+0x1f8(0x450)、卡片+0x648(0x3c)、道具+0x684(0x3c)、卡片池+0x6c0(0x1e)、道具池+0x6de(8)、历史游标+0x6e8、历史+0x6ec(0x1b00)、持股+0x21ec(0x180)、股票+0x236c(0x1b0)、交易栏+0x251c(0x150)、物价指数+0x266c、全局+0x2670(0x18)、乐透号码+0x268c(0x24)、监狱+0x26b0(8)、医院+0x26b8(8)、新闻/命运下标+0x26c0/+0x26c4、两牌堆+0x26c8/+0x26ec、地图指针+0x2714，后附地图副本 M)；实测样本 `Save0.dat` 有 2 个有效快照（快照 0/1，date=2002-10-22，p0 node=61/60，物价指数 5，dayCount=294），`SAVE1.DAT` 4 槽均无效。全局 0x2670.. 语义：dayCount=294、monthCount=9、marketClosedDays=0、baseIndex=50050、marketIndex=69970、trend=3.65、lotteryPool=3000（其中 50050 与 marketIndex 含义仍为推断）。
- 代码（`src/game/board.h`）：`Snapshot` 新增 `int baseIndex`、`TradeSlot trade[4][7]`、`bool original`（来自原版快照区：还原时 fund/current/rng 不在快照内）。
- 代码（`src/game/board.cpp`）：`saveSnapshot()` 写入 `baseIndex`、复制 `m_trade → trade`、`original=false`；`restoreSnapshot()` 对 `original` 快照跳过 `fund/current/rng` 还原并恢复交易栏；`SNAP1` 自定义块扩展写入/读取 `baseIndex`、`trade`（4×7×{kind,item,price,shares,chain}）、`original`（旧档缺字段按默认值 0/false 兼容）；`loadOriginalSave()` 抽出 `parsePlayer/parseTrade/parseStocks/parseObjects` lambda，读完全局/日期/牌堆后解析 4 个原版快照槽（valid!=1 或越界槽保持无效，valid 槽填入 players/lands/facilities/objects/cardPool/toolPool/priceIndex/day/year/month/dayOfMonth/lotteryPool/lotteryOwner/stocks/playerStocks/commercials/history/historyCursor/marketClosedDays/marketIndex/monthCount/dayCount/fateDeck/newsDeck/fatePtr/newsPtr/baseIndex/trade 并置 `original=true`；`fund/current/rng` 不在原版快照内，沿用当前全局）；`saveOriginalFile()` 在模板之后写出有效快照区：valid=1、日期打包 u32、玩家字段（`writePlayerFields`）、对象槽位重排（`allocObjSlots`/`writeObjects`，附身对象的 node 字段保留落点值）、卡片/道具库存、卡片/道具池、历史游标/历史、持股/股票/交易栏/全局/乐透/监狱/医院/牌堆/地图副本；模板存在时无效槽沿用原版字节，新局无模板则写零；`orig-export` 之前写回对象 +2 字段改为始终写 `node`（修复原版快照中附身对象落点丢失，Save0/SAVE1 往返字节差异 0）。
- 代码（`src/app/main.cpp`）：`--snapshot-restore` 打印扩展：`snapshot-restore %d valid=%d count=%d date=%04d-%02d-%02d node0=%d cash0=%d days=%d priceIndex=%d current=%d`；清理 `map-cleared` 无用变量；M1.47 未新增 CLI 参数。
- 验证（构建：`D:\MySoftwares\rich4-tools\msys64\msys64\usr\bin\bash.exe -lc "cd '/d/MyProjects/AIProjects/Rich4-Code by DeepSeek' && bash scripts/build.sh"` 通过）：原版 `Save0.dat` `--orig-load --snapshot-restore 0` → `valid=1 count=2 date=2002-10-22 node0=61 cash0=0 days=294 priceIndex=5 current=0`，`--snapshot-restore 1` → node0=60；`--orig-load Save0 --snapshot-restore 0 --orig-export build\orig_m147_s0_r0.dat` → 回读该导出档 `valid=1 count=2 date=2002-10-22 node0=61 ...`，orig-load 状态 `date=2002-10-22 current=0 char=5 node=61 cash=0 deposit=974407 loan=953824 points=636 days=294 fund=300000 priceIndex=5`；导出档与原始 Save0 差异 235 字节全部在主块（快照区差异 0）；Save0/SAVE1 往返字节差异 0；自定义 SNAP1：`--skip-setup --auto 1 --seed 12345 --sim 10 --snapshot --save-test build\m147_new.dat` → `--load-test … --snapshot-restore 0` → `valid=1 count=1 date=2026-12-19 node0=23 cash0=60000 days=0 priceIndex=1 current=0`，旧自定义档 `rich4_saves\SAVE1.DAT` 可读且 `--snapshot-restore 1` → `valid=0 count=0`（无 SNAP1 字段向后兼容，load -> 1）；参考态测试 A/B/C：A（seed 12345 tools 10 sim 0 + snapshot）p0 node=23 ref=8001 cash=60000，B 读档 sim 2000 后 p0 node=25 points=68，C 再 `--snapshot-restore 0` → p0 与 A 一致；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=25 points=68` 不变；长跑 `--auto 1 --seed 7 --sim 60000` p0 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68` 不变；截图 `build/shot_m147_s0_r0.png` 等（`--orig-load Save0 --snapshot-restore 0` 后侧栏存款 $974,404、贷款等恢复正确）。
- 已知差异：原版快照的全局 0x2670..0x2688 中 baseIndex 与 marketIndex 两字段含义仍为推断（按估值/指数原样存取，未逐字段验证）；模板模式导入后再导出时，原版快照里的对象 +7/+8..+17 动画浮点/市场趋势浮点与特殊角色表仍沿用模板字节（不更新）；`--snapshot-restore` 仍为测试钩子，交互路径读档后时光机通过道具面板使用；快照区跨地图大小仍要求与当前地图资源一致；未在正版 Rich4.exe 中实际验证。

## 里程碑 1.48（2026-12-19）原版地面扫描线渲染（zoom 1.0）

- 参考：反汇编 `fcn_0040829d`（原版地面格循环，line 9726）、`fcn_004557a1`（四边形填充，line 113984）、`fcn_0045596a`（边扫描，line 114114）、`fcn_00407a2c`（相机小数偏移，line 8982）；`08-sprites-and-board-rendering.md` §4.2/§4.3；投影表 VA 0x46ccf0（8×0xd24）、小数矩阵 VA 0x474910、格顺序表 VA 0x473610（每旋转 0x260 字节，条目 `[0]=行偏移 [1]=列偏移`，0x80 结束，最多 304 条）。
- 代码（`src/core/projection.h`）：`ProjectionTable` 新增 `int8_t order[8][304][2]`（从 `Rich4.exe` RVA 0x73610 加载）与 `orderTable()` 访问；`loadProjectionTable()` 仍加载 G 表与小数矩阵。
- 代码（`src/core/orig_ground.h`，新增）：`renderOriginalGround(dst,w,h,ground,rot,camX,camY,fracX,fracY,clipX0,clipY0,clipX1,clipY1)`——按 0x473610 顺序遍历格（越界跳过、order[0]==0x80 终止），四角点 = `G[rot][row+14][col+14] + frac + (220,260)`，四边 `addEdge` 以 16.16 定点求 x/u/v 斜率（u/v 用带符号 sdy 除法、x 用 |dy|，与 `fcn_0045596a` 的 `neg ebp` 时机一致；du/dv 商为负时低位补 0xffff），每扫描线取左右边 u/v 后逐像素线性插值并采样 `tile.px[(v>>16&31)*32 + (u>>16&31)]`，x 夹取 clip 范围。
- 代码（`src/app/main.cpp`）：`renderFrame` 地面分支在 `projectionTable().loaded && st.zoom == 1.0` 时改调 `renderOriginalGround(..., 0, 40, 440, 480)`；其他缩放保留 M1.36 逐格逆仿射分支；无新 CLI。
- 验证：`scripts/build.sh`（subst X: + MSYS2 bash）通过；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500` p0 `node=25 points=68` 不变（`build/shot_m150_reg.png`）；长跑 `--auto 1 --seed 7 --sim 60000` p0 基线（node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 host=0,606,179,68）不变；`--rot 3` 截图 `build/shot_m150_rot3.png` 地面正确；`--zoom 0.45` 截图 `build/shot_m150_z045b.png` 仍走逆仿射回退正常；与原 M1.43 基线截图差异仅地面区域（16.16 扫描线 vs 逆仿射舍入差异，目视一致）。
- 已知差异：非 1.0 缩放仍用逐格逆仿射近似（缩放 0.15..3.0 为重构版功能）；未在正版运转时逐像素比对（无原版运行环境）；仅 `renderFrame` 主画面使用扫描线，地图预览/小地图等其它视图本就不用地面贴图。

## 里程碑 1.49（2026-12-19）是/否確認框原版行為（懸停判定、右鍵=否、開啟移游標）

- 依據：`rich4.asm` `fcn_0045367e`（YES/NO 窗口過程，line 110725）與 `fcn_00453a32`（line 111044：Data#440 96×48 居中，選項面板以 (320,200) 呼叫 → left=272 top=176）；`09-ui-layout.md` §6.2：WM_CREATE 移游標到 (left+22, top+22)、悬停仅在框内有效（左半 YES / 右半 NO）、左鍵鬆開按悬停判定（hover 0 不執行；YES 播 UI[2]、NO 播 UI[3]）、WM_RBUTTONUP = 否（播 UI[3]）。
- 代码（`src/app/main.cpp`）：
  - `optionsUiMouseUp` 確認分支改按 `o.confirmHover` 判定（hover 0 不執行；YES/NO 音效仍為 playSfx 2/4），不再按座標。
  - 新增 `optionsUiRightClick()`：確認框右鍵 = 否（播 NO 音效並 `optionsConfirmResolve(false)`）；日期框/快捷鍵/選項窗口照舊；交互右鍵分支改呼叫它。
  - 主循環追蹤 `wasOptConfirm`：確認框開啟當幀 `SDL_WarpMouseInWindow` 把游標移到邏輯 (294,198)（原版 left+22,top+22；後續 SDL motion 會令 `optionsConfirmHoverAt` 置 hover=1 並播 UI[0]）。
  - 測試鉤子：`--options-confirm` 先設 `confirmHover`（1/2）再鬆開；新增 `--options-confirm-hover 0|1|2`、`--options-rclick`。
- 驗證：构建通过；`--options-mode 1 --options-click 3 --options-confirm 1` → `action=1 open=0 confirm=0`；`--options-confirm 0` → `confirm=0 open=1`；`--options-confirm-hover 0 --options-confirm 1` → `confirm=1 open=1`（不執行）；`--options-confirm-hover 2 --options-confirm 1` → `confirm=0 open=1`；`--options-rclick`（確認/日期/快捷鍵/選項四種）→ `confirm=0 open=1/1/1/0 date=0 hk=0`；回歸 `node=25 points=68` 與長跑 `node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 points=20 dir=1 host=0,606,179,68` 不變。
- 已知差異：游標 warp 與滑鼠懸停音效僅交互模式可觀察；確認框仍以 Data#440 三幀條 + 同進程狀態機模擬原版 child window（原版 `_rich4_ui_yesno` 為獨立窗口）。

## 里程碑 1.50（2026-12-19）自动化冒烟测试脚本与稳定性压力验证

- 新增 `scripts/smoke.sh`（MSYS2 bash）：`--build` 可选先构建；默认执行基线/钩子断言（回归、长跑、托管 AI 面板、是/否确认悬停判定 3 项、结束流程 2 项、原版 Save0 快照导入；需环境变量 `SAVE0` 指向原版 Save0.dat，否则跳过）；`--stress [N]` 追加 8 地图 × N 种子 × `--sim 30000 --auto 1` 压力测试。
- 校验命令：`bash scripts/smoke.sh --stress 5` → `PASS` 共 10 项、`smoke: pass=10 fail=0`；另手工跑 8 地图 × 40 种子 × 30000 tick（320 局）全部 exit 0。
- 教训（再次确认）：无头模式必须带 `--shot`，否则进入 SDL 交互循环挂起（本里程碑压测首次漏 `--shot` 挂起约 10 分钟，进程 WS 约 750MB）。
- 已知差异：无新增功能差异；脚本依赖构建产物与默认游戏目录（可用 `--game-dir=` 或环境变量 `GAME_DIR` 覆盖）。

## 里程碑 1.51（2026-12-19）原版扫描线地面渲染扩展到任意缩放

- 目标：M1.48 的扫描线地面只在 zoom 1.0 生效，其他缩放仍走逐格逆仿射（已知差异）；本里程碑让 `renderOriginalGround` 支持任意 zoom。
- 代码 `src/core/orig_ground.h`：`renderOriginalGround` 新增 `double zoom = 1.0`；角点用 `Projection::tablePoint`（G 表 + 相机分数，超出 ±14 格窗口按仿射外推）计算，再按 `220 + zoom*ox`、`260 + zoom*oy` 求屏幕角点（16.16 定点 x、整数 y）；zoom==1.0 保持 M1.48 原整数打包（像素结果完全一致）；zoom>=1.0 仍按原版 0x473610 304 格顺序表；zoom<1.0 时视图超出 29×29 表窗口与顺序表，枚举全部地图格并走扫描线，且每格只清理由该格 y 跨度覆盖的扫描线行。
- 代码 `src/app/main.cpp`：`renderFrame` 地面分支在投影表已加载时所有缩放都调用 `renderOriginalGround(..., st.zoom)`，删除 M1.36 的逐格逆仿射分支（仅在表未加载时保留连续仿射回退）。
- 验证：`scripts/build.sh` 通过（subst X: + MSYS2 bash）；zoom 1.0 截图与 M1.48 基线 `build/shot_m150_reg.png` 逐像素一致（`--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1`，`build/shot_m151_reg2.png`）；`--zoom 0.45` 与 `--rot 3 --zoom 0.45` 截图地面铺满无黑洞（`build/shot_m151_z045c.png`、`build/shot_m151_rot3_z045.png`）；`--zoom 1.5` 正常（`build/shot_m151_z15.png`）；`scripts/smoke.sh` pass=9 fail=0（含 regression/longrun）；长跑 p0 基线一致；耗时 2500 tick 三档 zoom 均 ~0.16s。
- 已知差异：zoom<1 时超出 ±14 格表窗口的格为仿射外推（既有近似）；未在正版运转时逐像素比对（无原版运行环境）。

## 里程碑 1.52（2026-12-19）小地图旋转钮按下帧与松开旋转（09 §3.5）

- 原版规则（`rich4.asm` 小地图窗口过程）：旋转钮热区相对小地图左上 x∈[443,493]（含端点）、y∈[top+3,top+28]（top=280 视窗组1 / 80 视窗组2，视窗组0不响应），按钮=(lx−443)/25+1；左键按下只播 UI[1] 并画按下帧 Data#517.18（左）/19（右）并记按下态，不改 rot；左键松开才执行：左钮 rot=(rot−1)&7、右钮 rot=(rot+1)&7，画回常態帧 20/21 并清按下态；热区外忽略。
- 代码 `src/app/main.cpp`：新增 `minimapRotButtonAt(lx, ly, viewGroup)` 与 `minimapRotRelease(press, rot)`；`renderFrame` 末尾新增 `int mapRotPress = 0` 参数，按下按钮改画 Data#517 帧 18/19、其余 20/21；交互状态新增 `mapRotPress`（新局重置），mousedown 小地图分支改为记录按下 + 播 UI[1]（删除按下即旋转），mouse-up 左键开头调用 `minimapRotRelease`；CLI 新增 `--map-rot-press <1|2>`（截图按下态）与 `--map-rot-click <1|2>`（测试：按下不改 rot、松开旋转），hook 打印 `minimap-rot: b=… view=… hit=… press=… rot0=… rotDown=… rotUp=…`。
- 验证：构建通过；`--skip-setup --seed 12345 --sim 2 --view 2 --map-rot-click 1/2 --map-rot-press 1/2` 输出 `hit=1 press=1 rot0=0 rotDown=0 rotUp=7` / `hit=2 press=2 rotUp=1`；`--view 0` → `hit=0 press=0 rotUp=0`；截图 `build/shot_m152_rot1.png`/`rot2`/`normal` 与裁剪 `build/m152_rot1_crop.png` 等确认按下帧 18/19；`scripts/smoke.sh` 追加 minimap-rot-left/right/view0 用例后 pass=12 fail=0（含 regression/longrun 基线一致）。
- 已知差异：小地图旋转钮不做按下后的重复旋转（原版同样仅松开旋转一次）；其余小地图细节（拖动看别处、右键退出）按 M0.41 既有实现。

## 里程碑 1.53（2026-12-19）地图点选资讯框（09 §6.4 / fcn_00417559）

- 原版规则：地图视图区左键点选命中对象后显示 Data#517 帧 0..3 资讯框（189×116，锚点 (0,0)/(0,116)/(189,0)/(189,116)），框帧号 =（点击 y−40 ≥ 116 ? 1 : 0）+（点击 x > 251 ? 2 : 0），框左上 = 点击点 − 帧锚点；文字 16px 白色粗体黑影居中，中心 x = 点击 x ± 103（左/右），首行中心 y = 点击 y + 42（下方）/ −96（上方），行距 18；命中顺序按原版 ID 缓冲：Map#26 地形掩码（土地帧 0/1、设施与企业帧 2/3，随旋转取奇偶）→ 排序精灵透明形状 → 节点圆圈（Map#26 帧 4，51×51，锚点 25,25，仅 `state & 0x00ffff00 == 0` 的节点），从后往前取；对象 ID：节点 1..1999、土地 2000+i、设施 4000+i、企业 6000+i、景观 8000+i、玩家 0x8000|(1<<p)、物件 0x8000|((slot+1)<<8)；文本：节点名；土地 地主(0)/类型或「連鎖店」(18)/等级名(36)/价格或连锁价(54)（空地价=地价；连锁=物价指数×2000 并缀 ×数量；他主=同名非连锁地收费合计）；设施 地主(0)/空地(27)/公园(27)/加油站(27)+×1000(54)/旅馆、购物中心 名称(18)+等级(36)+×费率×PI(54)/研究所 名称(18)+等级(36)+研究道具(54)；企业 控制者(0)/名称(27)/餘股:%d(54)；景观 名称(27)；玩家/NPC 名称(25)；物件 名称(25)。鼠标移动或松开即关闭（原版 0x475270 标志）。
- 代码 `src/app/main.cpp`：新增 `MapInfoState/MapInfoLine/MapHit` 与 `gMapInfo/gMapHits`；`buildMapInfoLines`（9 类对象文本与行距）、`mapInfoPickAt`（倒序按命中表：圆圈半径或精灵 alpha 形状）、`mapInfoShowAt/mapInfoHide/renderMapInfo`（Data#517 帧 0..3 + 按框朝向居中绘制）；`Drawable` 新增 `infoId`，`addSprite` 增加 `infoId` 参数，玩家（0x8000|(1<<p)）、物件（inst）、土地/设施/企业（2000/4000/6000+i）登记命中；`renderFrame` 开头登记 Map#26 掩码命中、排序绘制后登记精灵命中、末尾追加未占用节点圆圈命中；资讯框在 renderFrame 末尾绘制。
- 交互：`goVisible(game)`（人类回合且 GO 可见）时左键在地图视图区（kViewX/Y/W/H）按下 → 命中则显示并播 UI[1]、不开始拖动；任意左键按下、左键松开、右键、鼠标移动均收起；无头测试钩子 `--map-info <x,y>`（点击点显示）、`--map-info-id <n>`（强制对象 id，解码测试）、`--map-info-hide`，输出 `map-info: x=… y=… id=… show=… frame=… lines=…` 与 `map-info-line: dy 文本`。
- 验证：构建通过；`--own-land 17:1:2 --map-info-id 2017 --map-info 220,200` → 4 行「阿土伯/店  舖/二級/$1,200」；设施 `--own-fac 1:1:3:1` 旅馆 → 阿土伯/旅  館/三級/×2500，公园/加油站/购物中心/研究所各行距与文本正确；企业 `--company-set 1:1:0:500` → 阿土伯/臺灣人壽/餘股:5000（改用 `game.commercials()` 取控制器）；物件 `--obj 16:56 --map-info-id 35072`（slot 8）→ 路障；节点 56 → 台中市；玩家 32769 → 阿土伯、32776 → 约翰乔；真实点击网格（seed 12345 sim 2）命中节点/设施/土地/景观（玉山、阿里山等）与细探玩家（(112,40)→约翰乔）；框朝向边界 y=155→帧0、y=156→帧1、x=251→帧0、x=252→帧2；截图 `build/shot_m153_info.png`、`shot_m153_fr300_120.png` 等确认框位置与文字居中。
- 已知差异：命中表用动态列表近似原版 440×440 ID 缓冲（覆盖顺序与形状语义一致，但非逐像素缓冲；离屏/缩放按当前视口）；资讯框鼠标「移动即关闭」与原版一致，但拖动地图与点选的互斥按当前交互实现（点中对象不开始拖动）。
- 测试：`scripts/smoke.sh` 追加 map-info-land/facility/object/frame 4 项用例（总 16 项，含 regression/longrun 基线一致：p0 node=25/points=68，长跑 p0 node=50/ref=2012/cash=19801/host=0,606,179,68）。

## 里程碑 1.54（2026-12-19）存读档面板悬停黄框对齐原版双层矩形

- 原版依据：`rich4_ui_save_load.asm` LOAD 悬停 = 外层 rect (127, 22+72r, 452, 76) + 内层 (128, 23+72r, 450, 74)，SAVE 悬停 = 外层 (127, 55+72r, 452, 76) + 内层 (128, 56+72r, 450, 74)，色 0xFFFF00；两矩形并集为 2px 黄框，行帧顶端 y 时外框占 y−2..y+73。
- 代码 `src/app/main.cpp` `renderSaveLoadUi` 的 `hoverFrame`：原先底边画在 y+74（下边多 2px）、侧边高 78；改为底边 y+72（高 2）与侧边高 76，即原版外/内矩形并集形状；上下边位置对 LOAD（y=24+72r）与 SAVE（y=57+72r）与 asm 完全一致。
- 验证：`--title --save-ui 1 --save-ui-slot 1` 与 `--save-ui 2 --save-ui-slot 2` 截图 `build/shot_m154_load.png`/`shot_m154_save.png`；像素抽查 LOAD 行 1（y=96）：黄框行 94/95 与 168/169、列 127/128 与 577/578；回归 p0 与长跑 p0 基线一致；`scripts/smoke.sh` pass=15 fail=0（含 map-info 4 项）。
- 已知差异：无（悬停黄框形状与位置已按原版 asm 坐标）。

## 里程碑 1.55（2026-12-19）目标点选器（地图点选）视图边缘自动卷动

- 原版依据：`rich4.asm:92560 fcn_00446ae8`（窗口过程 `fcn_00445e4d`，rich4.asm:91576）与规则 09 §7.5：点选目标时指针在视图边缘会按 50ms 定时卷动地图——左 x=0 方向 2、右 x≥440 方向 4、上 y≤40 方向 1、下 y=479 方向 3（顺序左/右/上/下）；相机速度从 8 起每拍 +4，判定 `<=0x40` 后加到 68（asm `cmp edi,0x40; jg`），方向按 `((dir*2+旋转)-2)&7` 取 16.16 八方向表（0x4751b0），相机夹 220..2084；离开边缘 KillTimer 并把速度重置 8；计时滚动期间 WM_MOUSEMOVE 直接返回、鼠标松开点击被忽略；仅 flags 含 0x80 的「可滚动」调用启用边缘卷动（其余调用只保留点选/取消）。
- 代码 `src/app/main.cpp`：`pickInstanceAt` 后新增 `gPickEdgeDir/gPickScrollSpeed/gPickScrollActive/gPickPrevActive/gPickScrollAcc`、`pickEdgeDirAt`（与 hotkeyPan 同序）、`pickEdgeUpdate`（进入边缘激活、离开重置）、`pickScrollTick`（速度/方向/相机夹取，ashift16 等价 asm sar）、`pickScrollAdvance`（50ms 累计节拍）、`pickScrollReset`；左键松开 pick 分支在 `gPickScrollActive` 时忽略点击并重置，右键分支在激活时不取消；通用 MOUSEMOTION 分支前调用 `pickEdgeUpdate(pickEdgeDirAt(lx,ly))`；每帧在键盘平移块后 `if (game.pickActive())` 执行（首次进入点选时用当前鼠标位置补一次边缘判定，对应原版 WM_401 合成 WM_MOUSEMOVE），否则 `pickScrollReset()`。
- 测试钩子：`--pick-edge-test <x,y>:<ticks>[:rot[:camX[:camY]]]`（模拟指针位于 (x,y) 持续 ticks 个 50ms 节拍，打印 `pick-edge: at=(x,y) dir=.. rot=.. cam0=(..)` 与每拍 `pick-edge: tick=N speed=.. cam=(x,y)`）。
- 验证（截图模式无头运行）：
  - `200,40:5:0` → dir=1，cam Y 1152→1140→1124→1104→1080→1052（speed 12/16/20/24/28）。
  - `0,200:2:0` → dir=2，X 1140→1124；`440,200:1:0` → dir=4，X 1164；`200,479:1:0` → dir=3，Y 1164。
  - `200,40:1:1` → dir=1 rot=1 → cam=(1143,1143)（对角 −9）；`200,40:30:0:300:200` → tick1 cam=(300,220) 后夹住 220..2084（speed 12…68）；`0,40:1:0` → dir=2（左优先）；`200,200:1` → dir=0 不动。
  - 回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1` p0 基线一致（`node=25 ref=0 cash=60000 deposit=90000 loan=0 due=0 rej=0 stop=0 points=68 … host=0,0,0,0 sf=0 tr=0`）；长跑 `--auto 1 --seed 7 --sim 60000 --log 2` p0 基线一致（`node=50 ref=2012 cash=19801 deposit=90613 loan=75000 due=20896 … dir=1 … host=0,606,179,68`）；exit 0。
- `scripts/smoke.sh` 新增 4 项用例：`pick-edge-up`（`--pick-edge-test 200,40:1:0` 期望 `tick=1 speed=12 cam=(1152,1140)`）、`pick-edge-rot`（`:1:1` 期望 `cam=(1143,1143)`）、`pick-edge-priority`（`0,40:1:0` 期望 `dir=2`）、`pick-edge-clamp`（`200,40:1:0:300:200` 期望 `cam=(300,220)`）。
- 已知差异：仅启用「flags 含 0x80」的可滚动调用对应的边缘卷动行为；原版点选时的鼠标指针形状切换（0x475e0d 表）自 M1.56 起接入（常态 41、边缘卷动 34/40/38/36、合法 11/非法 5）； flags 位过滤（0x01/0x02/0x04/0x10/0x20）的悬停筛选/临时过滤，本项目合法判定沿用 `Game::pickCandidates/pickAt` 与 `pickInstanceAt` 的最近候选节点规则。

## 里程碑 1.56（2026-12-19）原版软件鼠标指针（Data#0 光标图集）
- 原版依据：`rich4.asm` 仅 LoadCursorA(0,0x7f00)+ShowCursor；`fcn_004020fa` 初始化软件光标——从 Data.mkf 资源 0 取 43 帧光标图集（Data#0，首帧 27×18；帧表：0 STOP、5 红 X 不可、11 目标准星、34/36/38/40 上/右/下/左箭头、41 默认箭头、42 忙，12–33 为卡片/道具/手形/炸药/爪印等），`ShowCursor(0)` 隐藏系统指针，5ms 定时器 `fcn_00401f98` 重绘/擦除；`fcn_004021f8` 设置形状帧，`fcn_00402250`/`fcn_0040235d` 绘制/恢复（左上角=GetCursorPos−帧头 anchor）。方向表 0x475e0d：dir1 上=34、dir2 左=40、dir3 下=38、dir4 右=36；常态 `fcn_004021f8(0x29,1,0)` 帧 41；点选器合法目标按 `(flags>>16)^(flags>>24)` 取形状、非法用 5，WM_202/205 返回前恢复 0x29。
- 代码 `src/app/main.cpp`：新增 `cursorShapeForEdgeDir`、`drawSoftwareCursor`（`assets.frame(Data,0,shape)` 按 `frameInfo` 锚点绘制于 mx−anchorX, my−anchorY）；窗口创建后 `SDL_ShowCursor(SDL_DISABLE)`；交互主循环在全部 UI 绘制后、`SDL_UpdateTexture` 前读取逻辑鼠标坐标叠加软件光标：非标题/新游戏/过关画面时，点选卷动中按方向用 34/40/38/36，点选模式按 `pickInstanceAt` 合法→11、非法→5，否则 41。
- 测试钩子：`--cursor-test <x,y>:<shape>`（无头截图叠加光标并打印 `cursor-test: shape=.. pos=(..) anchor=(..) size=(..) blit=(..)`）。
- 验证：`--cursor-test 300,200:41` → anchor=(1,1) size=(23,23) blit=(299,199)；5 → anchor=(16,16) size=(32,32) blit=(284,184)；11 → anchor=(15,14) size=(31,29) blit=(285,186)；34 → (12,2)/(24,32)/(288,198)；36 → (30,12)/(32,24)/(270,188)；38 → (12,30)/(24,32)/(288,170)；40 → (2,12)/(32,24)/(298,188)；截图裁剪（build/m156_crop_*.png）确认箭头/红 X/准星方向与锚点；回归 `--skip-setup --auto 1 --seed 12345 --sim 2500 --log 1` 与长跑 `--auto 1 --seed 7 --sim 60000 --log 2` p0 基线一致；`scripts/smoke.sh` 增 3 项（cursor-normal/invalid/edge-up）后 `pass=23 fail=0`（带 SAVE0）。
- 已知差异：仅实现常态 41、边缘卷动 34/40/38/36、点选合法 11/非法 5；Data#0 其余帧（0/1/2/3/4/6–10/12–33/42 等）与调用者 flags 的具体形状/忙态未接；点选合法判定沿用 `pickCandidates/pickAt`+`pickInstanceAt`；隐藏系统光标仅交互模式（无头截图不受影响）。

## 里程碑 1.57（2026-12-19）点选上下文光标形状（fcn_00446ae8 flags → Data#0 帧）
- 原版依据：点选器 `fcn_00445e4d`（WM_401）把 `fcn_00446ae8(flags)` 的高两字节 XOR 作为光标形状 `shape=(flags>>16 ^ flags>>24)&0xff`，命中合法目标画该形状、非法画 5；卡/道具目标调用者 flags 0x0e0cxxxx 得 2（红袋+钟），工具调用者分别为路障 0x1→0（STOP）、地雷 0x10001→1、定时炸弹 0x20001→2、飞弹 0x300c0→3、核子飞弹 0x400c0→4、机器工人 0x2090006→11、传送机源 0x1200036→33（爪印）、传送机目的地/建设选地→11。
- 代码 `src/app/main.cpp`：新增 `cursorShapeForPick(game)`（pickCard→2；pickStage>0→11；按 pickTool 2→0/3→1/4→2/7→3/11→33/13→4/其它→11）；交互软件光标点选合法时由固定 11 改为 `cursorShapeForPick`；无头 `--cursor-pick <x,y|auto>` 钩子（auto 取首个候选实例屏幕位置）打印 `cursor-pick: tool=.. card=.. stage=.. shape=..` 并叠加光标。
- 验证（默认镜头 seed 12345）：`--tools <id> --usetool <id> --cursor-pick auto` → 工具 2/3/4/7/9/11/13 形状 0/1/2/3/11/33/4；`--cards 2 --usecard 2 --cursor-pick auto` → card=2 shape=2；传送机 `--pick 2001` 后 stage=1 → shape=11；错误点 (230,288) → shape=5。`--cursor-test 300,200:<shape>` 锚点：0(14,9)/(27,18)、1(15,15)/(29,29)、2(9,16)/(18,31)、3(5,14)/(12,29)、4(6,14)/(12,28)、33(16,13)/(32,26)。回归/长跑 p0 基线一致；`scripts/smoke.sh` 增 4 项（cursor-pick-roadstop/card/teleport/invalid）后 `pass=27 fail=0`（带 SAVE0）。
- 已知差异：忙态帧 42（动画/落子在执行时）未接；点选调用者 flags 并非全部 1:1 映射到我们的 pickTool/pickCard（如路障/地雷/定时炸弹在部分调用者传 0x10001/0x20001，当前按工具 ID 近似）；Data#0 其余帧（6–10 等）未接入。

## 里程碑 1.58（2026-12-19）選擇嫁禍對象對話框（09 §6.1 / fcn_00440e1a）
- 原版依据：`rich4.asm` `fcn_00440e1a` 用 `Data#517.5`（锚点 (220,140)）显示标题「選擇嫁禍對象」，候选数为 N 时用 `Data#518` 第 (N−2) 帧（177/257/337×97，锚点 (220,320)）在 `(12+80k,12)` 各格贴 `Data#2` 角色立绘；每格命中区域 80×72（整格 80 间距，含 8px 间隙），悬停格画 3 层 `0xFFFF00` 1px 框（左上 cell−3，78/76/74 方形）；左键松开返回格号（UI[2]）、右键取消（UI[3]）；候选由 `beginJiaHuoPrompt` 排除当前玩家与非 active 玩家，k<0 走 `passivePaySite`。
- 代码 `src/app/main.cpp`：修复 demo 帧选择为候选数−2；`jiaHuoPickCellAt(assets,nCells,lx,ly)`（80 宽整格含间隙、y<72）；渲染按框几何放置格与悬停黄框（`yesNoHover 700+k`）；真实询问进入时指针移到 (220,320)（`SDL_RenderLogicalToWindow` + `SDL_WarpMouseInWindow`，交互模式）；新增 `--jiahuo-test 2..4`、`--jiahuo-ask`、`--jiahuo-click x,y`、`--jiahuo-hover x,y` 钩子；`src/game/board.h` 增公共测试钩子 `debugJiaHuoAsk()`。
- 验证：`--jiahuo-test 2/3/4` → `cells=2/3/4 frame=0/1/2 left=132/92/52 top=272 w=177/257/337`；真实询问 `--jiahuo-ask` → `kind=17 cells=3`；点击 (150,300)/(230,300)/(310,300) → k=0/1/2 ok=1 kind_after=0，越界 (90,300)/(350,300)/(150,360) → k=-1 ok=0 kind_after=17，间隙 (180,300) → k=0 ok=1；悬停 (230,300) → k=1（`build/shot_m158_hover1.png`）；回归 p0 基线（node=25 … points=68）与长跑 p0 基线（node=50 ref=2012 … host=0,606,179,68）不变；`scripts/smoke.sh` 增 4 用例（jiahuo-cell0/cell2/invalid/hover）后 `pass=31 fail=0`（带 SAVE0）。
- 已知差异：悬停高亮为 1px 三层实线，按原版几何近似；对话框仅在人类 `PassiveJiaHuoPick` 询问态可用（键盘/鼠标/--answer 序列）。

## 里程碑 1.59（2026-12-19）卡片/道具宣告框按原版裁剪到 y≥40（09 §10 #12 / fcn_00441f73）
- 原版依据：`rich4.asm:86037` `fcn_00441f73` 先 `fcn_00451e7e` 保存/裁剪 `RECT(0,40,440,480)`（左 0、上 40、右 440、下 480），`Data#517.5` 框画在锚点 (220,129)（框顶实际 y=28）但只在对屏幕 `Blit` 时用该矩形裁剪；1500ms 后 `fcn_00451edb` 恢复同一区域 → 宣告框上缘 12px（y 28..39）永远被工具列覆盖，不破坏 0..39 行工具列。
- 代码 `src/app/main.cpp`：卡片宣告（`gCardAnnounce`）与电脑卡/道具宣告（`gAiAnnounce`）的 `Data#517.5` 框及卡片大图 `Data#(570+id)` blit 传 `Rect{0,40,440,480}` 裁剪（使用 `Framebuffer::blit` 既有 clip 参数）；文字中心 (220,129) 不受影响。
- 验证：`--cards 1 --card-announce 0 --shot` → `build/shot_m159_after.png`：工具列完整、框从 y=40 起显示；像素对比 `shot_m159_after.png` vs 同场景无宣告 `shot_m159_base.png` 在 rows 0..39 差异 0；修复前 `shot_m159_before.png` vs base rows 0..39 差异 362 px。回归/长跑 p0 基线不变；`scripts/smoke.sh` 带 SAVE0 `pass=31 fail=0`。
- 已知差异：宣告期间若有其它浮层（如卡面板）绘制顺序仍以当前交互模型为准；未在正版运行中逐像素比对。

## 里程碑 1.60（2026-12-19）选择类面板与按钮音效按原版对齐（12-audio §2.5 / 09 §7.2 / fcn_004416f0 / fcn_00441f73）
- 原版依据：`12-audio.md` §2.5 画面音效表——卡片格/道具格点击 UI[1]（`fcn_004416f0` WM_LBUTTONDOWN 播 `0x482322`=UI[1]），选卡后宣告 Effect#62（`fcn_00441f73` 播 `0x482402` 指向的 0x3E=62），错误 UI[4]；图标选择（设施类别 `fcn_00440aac`、选对象玩家 `fcn_00440e1a`、研究所 `fcn_0044101d`）悬停 UI[0]、选中 UI[1]、取消 UI[3]（嫁祸窗口过程 WM_LBUTTONUP 播 0x482322、WM_RBUTTONUP 播 0x482332）；工具列 GO、骰子数 UI[1]；新游戏设置点击 UI[1]；银行柜台点击 UI[1]、取消 UI[3]；共享数量键盘（`fcn_0045367e`）悬停 UI[0]、確定 UI[2]、取消 UI[3]；YES/NO 悬停 UI[0]、YES UI[2]、NO UI[3]。
- 代码 `src/app/main.cpp`：共享卡片/道具面板与生日/抢夺选卡窗口有效格按下时补播 `uiSfx(1)`（卡片格、下车格、道具格、生日选卡、抢夺选卡、抢夺选道具 6 处，按下即响、松开只选定）；`PassiveJiaHuoPick` 点击音与 `DiceSelect` 选中音由 `uiSfx(2)` 改 `uiSfx(1)`；移除 `BirthdayCard`/`StealPick` 松开时多余的 `uiSfx(2)`（点击音已在按下时播放）；新游戏角色点击、GO 面点击、骰子数槽点击、死亡对象点击（图标选择）由 `uiSfx(2)` 改 `uiSfx(1)`；电脑卡片/道具宣告补播 `uiSfx(62)`（人类宣告已有 `uiSfx(62)`）。
- 保持：数量键盘確定/Enter 与 YES/NO 仍为 `uiSfx(2)`；取消/无效/错误沿用 `uiSfx(4)`/`uiSfx(3)`；选择类面板悬停 UI[0] 沿用 M0.95 通用悬停块；界面音效保持 `--mute` 门控。
- 验证：构建通过；`scripts/smoke.sh`（带 SAVE0）`pass=31 fail=0`；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致。
- 已知差异：键盘数字快捷选择（非原版输入，属测试/便利路径）仍沿用旧音效；卡片/道具宣告期间其它浮层绘制顺序同 M1.59；未在正版运行中做听感比对。

## 里程碑 1.61（2026-12-19）小游戏光标形状（13-mini-games §1.3/§1.5 / fcn_004021f8）
- 原版依据：规则 13 §1.3/§1.5 与 `rich4_small_games.asm`——企鹅挖宝 READY GO 后 `fcn_004021f8(0x2a, ...)`（Data#0 帧 42 靶标），射气球 `fcn_004021f8(9, 3, 5)`（帧 9..11 每 5 tick×5ms=25ms 轮换准星，`rich4_mouse_utils.asm` `fcn_00401f98` 5ms 定时器按 `[0x48a170]` 帧数、`[0x48a174]` 间隔 tick 推进 `[0x48a172]`），喜从天降不换光标；结束阶段企鹅/气球均恢复箭头 0x29(41)（企鹅结束时隐藏）。
- 代码 `src/app/main.cpp`：新增 `minigameCursorShape(const MiniGame&, unsigned long elapsedMs)`——非活动或 stage!=2 → 41；kind 6 → 42；kind 7 → `9 + (elapsedMs / 25) % 3`；kind 8 → 41。交互循环 `mini.active()` 时优先使用该形状替换普通箭头（点选边缘卷动/上下文形状逻辑保留为其它分支）；新增测试参数 `--minigame-cursor X,Y[:ms]`（usage、变量、解析；两个 headless 小游戏路径在 render 后叠加光标并打印 `minigame-cursor: kind=... stage=... ms=... shape=...`）。
- 验证：构建通过；`--minigame 6 --minigame-skip --minigame-ticks 1 --minigame-cursor 320,200:0` → shape=42；`--minigame 7 ...:0/25/50` → shape=9/10/11；`--minigame 8` → 41；intro（`--minigame 7 --minigame-ticks 0`）→ 41；截图 `shot_m161_6_0.png`（企鹅靶标）、`shot_m161_7_25.png`（准星 10）、`shot_m161_8_25.png`（箭头 41）。`scripts/smoke.sh`（带 SAVE0）新增 4 用例后 **pass=35 fail=0**；回归 p0 与长跑 p0 基线逐字段一致。
- 已知差异：气球准星相位用 `SDL_GetTicks()` 绝对值取模（非从玩中开始计时），与原版 25ms 相位不保证同拍；企鹅结束隐藏光标仅按规则在交互阶段恢复 41，隐藏时机以主循环渲染为准；未在正版逐帧比对。

## 里程碑 1.62（2026-12-19）其余原版窗口光标（Data#0 / fcn_00436ef8 / fcn_0042f7fc）
- 原版依据：`rich4.asm` — ATM 窗口过程 `fcn_00436ef8` 在行 71983/72039 调 `fcn_004021f8(0x1b, ...)`（Data#0 帧 27 手形；条件为当前玩家 +0x3c==0，即银行停贷天数 0），离开/关闭时 72531/72585/72679 恢复 0x29 帧 41；乐透选号窗口过程 `fcn_0042f7fc` 在行 62499 调 `fcn_004021f8(0x1c, ...)`（Data#0 帧 28 红笔），62664 恢复 0x29。
- 代码 `src/app/main.cpp`：新增 `windowCursorShapeFor(int askKind, bool bankStopDays)`（`AskKind::BankAtm` 且 `bankStopDays==0` → 27，否则 0；`AskKind::Lottery` → 28，否则 0；0 表示不覆盖默认 41）；交互循环软件光标分支在小游戏之后、点选边缘卷动/上下文形状之前应用该窗口形状（`game.asking() && windowCursorShapeFor((int)game.askKind(), game.cur().bankStopDays) != 0`）。
- 测试：新增参数 `--cursor-window-test bank[:0|1]|lottery`（usage/变量/解析；headless 打印 `cursor-window: kind=... bankStop=... shape=...`）。
- 验证：构建通过；`bank:0` → kind=8 shape=27，`bank:1` → kind=41，`lottery` → kind=7 shape=28；`scripts/smoke.sh`（带 SAVE0）新增 3 用例后 **pass=38 fail=0**；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致。
- 已知差异：仅接 ATM 窗口手形与乐透选号红笔及 M1.57/M1.61 的光标；Data#0 其余帧（卡片/心形动画帧 12..26 等）仍未接；交互分支仅在 `game.asking()` 且 askKind 匹配时生效；未在正版运行中逐拍比对。

## 里程碑 1.63（2026-12-19）红卡/黑卡选股动画光标（Data#0 帧 12..26 / fcn_00444f25 & fcn_0044503f）
- 原版依据：`rich4.asm` — 红卡 `fcn_00444f25` 选股前 `fcn_004021f8(0x0c, 0x0f, 0x0a)`（Data#0 帧 12..26，15 帧、每帧 10 tick=50ms 循环），选完 `fcn_004021f8(0x29, 1, 0)` 恢复箭头 41；黑卡 `fcn_0044503f` 同样处理（行 90294/90304/90368/90377）。
- 代码 `src/app/main.cpp`：新增 `stockCardCursorShape(unsigned long elapsedMs)` = `12 + (elapsedMs/50) % 15`；交互循环软件光标分支在小游戏与 ATM/乐透窗口之后、边缘卷动/点选上下文之前：`game.stockCardMode()` 时记录首次进入时刻 `gStockCardCursorBase` 并按经过毫秒切换帧 12..26，离开选股窗口后复位；新增测试参数 `--cursor-stockcard-test <ms>`（usage/变量/解析；headless 打印 `cursor-stockcard: ms=... shape=...`）。
- 验证：构建通过；`ms=0/49/50/700/750` → `shape=12/12/13/26/12`；`scripts/smoke.sh`（带 SAVE0）新增 3 用例后 **pass=41 fail=0**；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致。
- 已知差异：动画起点用进入选股窗口的 SDL tick（与原版 5ms 定时器计数器不保证同拍）；`game.stockCardMode()` 时的光标动画未在正版运行中逐帧比对。

## 里程碑 1.64（2026-12-19）交易公布栏原版主面板（Panel#73 / rich4_ui_sale.asm）

- 原版依据：`rich4_ui_sale.asm` `_rich4_ui_sale_entry`、`fcn_004249c2`（主面板重绘：Panel#73 帧 0 @(22,66)、玩家头像 `Data#2` 帧=角色 于 (0x2c,0x54+0x48i)、挂牌图标格 帧=8+种类+4×性别 于 (0x68+0x48b,0x72+0x48i)）、`fcn_00427c21`（WM_201/202 热区：道具/SALE 区 x(464,536)×y(74,114)、EXIT 区 x(536,608)×y(74,114)，第 7 槽已占→「公佈欄已滿，請先撤件！」，点挂牌格→购买/下架）。
- 代码 `src/app/main.cpp`：`TradeUiState` 增加 `sellList/hoverIcon`；新增 `tradeCharIsFemale`（性别表：女=3,5,7,8,9,11）、`tradeBoardHit`、`tradeHoverUpdate`、`renderTradeSellList`（点击道具/SALE 区打开的上架子列表，沿用翻页/玩家切换/价格输入）；重写 `rrenderTradeUi`（原版主面板：头像、挂牌图标格、顶部热区黄框、图标格悬停黄框+详情框 Data#517.5 @(220,140)：角色名+物品行+挂牌天数+点击提示、状态行、上架子列表与价格输入框）；重写 `tradeUiClick`（主面板：道具/SALE 区、EXIT、挂牌格=自己下架/他人购买；上架子列表：翻页/切换玩家/EXIT/选资产进价格输入）。
- 交互：鼠标按下/每帧悬停改走 `tradeHoverUpdate`（覆盖主面板与上架子列表两种命中；悬停音 UI[0] 沿用）；右键/Esc 关闭；价格输入 Enter/tradeAdd 保留。
- 测试钩子：`--trade-ui <n>` 打开主面板；`--trade-tab >0` 打开上架子列表覆盖层；`--trade-price <n>` 打开上架子列表+价格输入；新增 `--trade-hover-icon <player*7+slot>` 与 `--trade-click X,Y`（可重复；打印 `trade-click` 结果）。
- 验证：构建通过；截图 `build/shot_m164_board.png`（主面板挂牌图标）、`shot_m164_hover.png`（图标悬停详情）、`shot_m164_sell.png`（上架子列表）、`shot_m164_price.png`（价格输入）；功能测试 `--trade-click 140,300` 购买成交（cash 60000→59200、slot 2:0 清空）；`--trade-click 500,90` 打开上架子列表、`--trade-click 200,160` 打开价格输入（price=1）；`--trade-click 560,85` 关窗；回归/长跑 p0 基线一致；`scripts/smoke.sh`（带 SAVE0）新增 4 用例后 pass=47 fail=0。
- 已知差异：M1.65 起主面板挂牌详情子窗口按原版 fcn_0042704e 实现（Panel#73 帧 6/7/8、撤件/購買按钮、Data#440 是/否确认、右键/Esc 关详情）；上架子列表页签/翻页仍沿用旧自绘列表（原版为 Data#517.5 提示框 + Panel#73 帧 3..8 各分类表格子窗口，未逐一实现）；分类表格子窗口未实现；悬停详情框为近似布局；原版按下态高亮帧（SALE/道具悬停帧 +0xd8 等）未逐帧实现。

## 里程碑 1.65（2026-12-19）交易公布栏挂牌详情子窗口（fcn_0042704e / Panel#73 帧 6/7/8）
- 原版依据：`rich4_ui_sale.asm` `fcn_0042704e`（`0x42704e` 窗口过程）：帧选择 = kind1 股票→Panel#73 帧7（192×256，按钮 y=0xec）、kind2 地产→帧8（192×288，按钮 y=0x109）、kind3 道具/kind4 卡片→帧6（192×224，按钮 y=0xcb），窗口居中 left=224、top=128/112/96；头像图标（8+kind+4×sex）画在 (left+0x70, top+6)；卖家名 16px 白字 (left+0x3a, top+0x28)；文字行 y 见各帧（0x5c 起 18/32px 步进）；底部「撤 件 / 購 買」按钮 (left+0x34, top+btnY)、EXIT 烘焙在帧内；按钮热区 y∈(top+btnY−12, top+btnY+12)；他人挂牌点击 → `_rich4_ui_yesno(0x140,0xf0)` = Data#440 96×48 居中 (272,216)；自己挂牌点击 → `fcn_004247d5` 下架；右键/ESC 关闭详情。
- 代码 `src/app/main.cpp`：`TradeUiState` 增加 `detailPlayer/detailSlot/detailHover/detailConfirm/detailConfirmHover`；新增 `tradeDetailFrame/tradeDetailGeom/tradeDetailButtonAt/tradeDetailLines/renderTradeDetail`；`tradeHoverUpdate` 详情分支；`tradeUiClick` 详情分支（Data#440 YES/NO、撤件、EXIT、右键/Esc 先关详情）；主面板点挂牌格改为打开详情（不再直接买/撤）；`--trade-click` 输出扩展为 open/sell/price/hover/icon/detail/dhover/confirm/chover/slot20/cash0/p0tool1/status。
- 验证：构建通过；截图 `build/shot_m165_detail.png`（详情框）、`shot_m165_confirm.png`（Data#440 确认）、`shot_m165_buy.png`（成交！）、`shot_m165_land.png`（台北市/商 場/三級/市價 $4,000元/售價 $15,000元）、`shot_m165_stock.png`（台灣人壽/持有張數 5 張/市價 $200元/售價 $9,000元）、`shot_m165_card.png`（均贫卡/市價 $20,000元/售價 $100元）；流程测试：打开详情→確認(confirm=1)→YES 成交（cash 60000→59200、slot20=3→0、p0tool1=2）→详情关闭；NO 保留详情；EXIT 关详情；own 撤件→已下架；回归 p0（`--auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致；`scripts/smoke.sh`（带 SAVE0）新增 trade-detail-open/confirm-no/exit/remove-own 用例后 pass=51 fail=0。
- 已知差异：详情文字为自绘近似（字号/颜色沿用 16px 白字黑影）；`Data#440` 确认条复用 options 的实现；分类表格子窗口与 Data#517.5 提示框仍未按原版逐一实现；`--trade-click` 为无头测试钩子，未在正版运行中逐拍比对。
## 里程碑 1.66（2026-12-19）通用数量键盘窗口手形光标（09 §10 #9 / fcn_00452c02）
- 原版依据：`rich4.asm:16751` `fcn_00452c02`（通用数量键盘把 window proc，入口 `fcn_00453544`）WM_401 初始化调用 `fcn_004021f8(0x1b,0,1)`，将 Data#0 帧 27（30×31 手形）设为软件鼠标指针；子窗 128×192 位于 (256,144)，载入 Panel#21（128×192）与 Panel#22（逐像素点击掩码）；数字/MAX/清除/退格/滑条既有逻辑保持不变，按键音效效果 7/9 已对齐 12-audio §2.5 与 09 §7.2。
- 代码 `src/app/main.cpp`：交互软件光标分支在 `windowCursorShapeFor`（ATM/乐透窗口）分支后追加 `else if (gKeypad.open) cshape = 27;`；`--cursor-window-test` 增加 `keypad` 参数（shape=27）；usage 行同步。
- 验证：构建通过；`--cursor-window-test keypad` → `cursor-window: kind=0 bankStop=0 shape=27`；`lottery` → kind=7 shape=28、`bank:0` → kind=8 shape=27 不变；`scripts/smoke.sh`（带 SAVE0）新增 cursor-window-keypad 用例后 **pass=52 fail=0**；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致。
- 已知差异：手形光标仅覆盖通用数量键盘窗口（其余 Data#0 帧 2..8 等仍未接）；键盘拖动移动与原版 5ms 定时器刷新的逐拍时序未比对；未在正版运行中逐帧比对。

## 里程碑 1.67（2026-12-19）拍卖窗口原版化第一期（Panel#26 / rich4_ui_auction.asm）
- 原版依据：`rich4_ui_auction.asm` `_rich4_ui_auction_entry`（2458 起）与窗口过程 `fcn_0043a2dd`（412 起）：拍卖房间底图 Panel#26 帧 0 @(0,0)、礼仪小姐帧 17 @(67,63)、拍卖师帧 25 @(123,24)（结束时落槌帧 24）；「標價：」标签 @(182,242) 与 `%d元` @(272,262)；右侧按钮列 7 个：帧 3/5/7/9/11/13/15（常态 87×39；按下帧 +1）绘于 x=363、中心 y 表 `0x475b84` = {133,181,229,277,325,373,421}；点击命中 `loc_0043bb86`：x∈[363,450)、|y−cy|≤0x13(19)；7 个按钮语义依次 PASS、+100、+500、+1000、+5000、+10000、Give up。
- 代码 `src/app/main.cpp`：`if (game->auctionOpen())` 渲染块（原 6534 起自绘 400×320 深色框）改为用 `put26()` 画 Panel#26 帧 0/17/25（`auctionResult()!=0` 用帧 24）；`drawTextLeft("標價：",20,0xF0F0F0,182,242,true)` + `drawTextCentered(formatNumber(auctionStart())+" 元",20,0xF0F0F0,272,262,true)`；右侧状态列 x0=540（标题/底價/現價/最高出價/message/玩家状态行，y=40/72/98/124/150/180+20i）；人类出价回合画 7 按钮帧于 (363, cy[k]-19)，对现金不足的加价按钮叠 `0x80000000` 暗色；等待/继续文本 x0,y280。新增 `auctionButtonAt(lx,ly)` 命中辅助（返回 -1/0..6），交互左键（原 11024-11045 块）改用该辅助；新增 `--auction-click <x,y>` 无头测试钩子（打印 `auction-click (x,y) -> btn=.. running=.. price=.. high=.. turn=.. result=..`），usage 同步。
- 验证：构建通过；截图 `build/shot_m167_auction.png`（AI 首出价，无按钮）、`shot_m167_human.png`（--humans 2：PASS/+100/+500/+1000/+5000/+10000/Give up 原版按钮列，+5000/+10000 对玩家 1 现金不足叠暗）、`shot_m167_after_bid.png`（点击 +100 后 price 2600、high=1、turn=2）；`--auction-click` 测试：405,181 → btn=1 price=2600 high=1 turn=2；405,133 → btn=0；405,421 → btn=6；100,100 → btn=-1；405,140 → btn=0（上半区边界）；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致；`scripts/smoke.sh`（带 SAVE0）新增 auction-bid-100/auction-pass/auction-fold/auction-miss 后 **pass=56 fail=0**。
- 已知差异：仅第一期（底图/人物/7 按钮/標價文本 + 现有状态列放在右侧墙面）；原版右侧状态/消息/玩家名文本坐标、物品卡图、拍卖师/主持逐帧动画与按拍时序、落槌/成交语音动画、按钮按下帧（+1）与悬停高亮、购买确认与竞拍结算画面仍未按原版完整复刻；右侧状态列文本叠在画面上（原版画在独立区域）。

## 里程碑 1.68（2026-12-19）拍卖窗口原版化第二期：物品展示图与右侧玩家行（rich4_ui_auction.asm entry 2448-3060）
- 原版依据：入口 `_rich4_ui_auction_entry` 2448-2675 计算物品展示帧 `[0x48c494]`：土地 level=0 无人 0x5a / 有主 0x5b+角色；level>0 普通地图（stage==0）连锁 0x32、否则 0x1d+map×5+level；超时空（stage!=0）连锁 0x83+map、否则 0x73+map×5+level。设施 level=0 无人 0x67 / 有主 0x68+角色；level>0 普通地图 0x33+(type−1)×5+level（type=0 公园 0x33）；超时空 0x33 系近似（type=0 map0 用 0x97，其余待逐项核对）。物品图绘于 (232,180)，「標價：」18px 白色 @(182,242) 左上锚、价格 18px 白色右对齐 y=262（先画物品图再画文字，同原版顺序）。
- 右侧玩家行（2927-3060）：为每名入席玩家按行 y=80+120×行：状态 0/8 画现金 `%d元` 右对齐 x=620、y=行+14（垂直居中）；状态 1..7 画状态串居中 x=590、y=行+14（住宿中/消失中/坐牢中/住院中/冬眠中/夢遊中/賣方，字体 18px 白色+黑影）；立绘 Panel#(0x1b+3×角色)=坐姿用于可出价/卖方、Panel#(0x1c+3×角色)=站姿用于其余，锚点绘于 (590,行)；首个可出价者叠 Panel#26 黄色剪影帧 0x4e+角色 @(590,行)。我方状态映射：0/3 现金行，1 跳過，2 放棄，4 冬眠中，5 坐牢中，6 住院中，7 夢遊中，8 賣方（M1.75 起改为原版状态码与文字，见 M1.75）。
- 代码 `src/app/main.cpp` 拍卖渲染块：删除自绘右侧信息栏（标题/底價/現價/最高出價/消息/玩家状态行 x0=540）与「等待…」文本；按原版坐标/帧公式实现物品帧、18px 文本、玩家立绘行与剪影；仅成交/流拍后显示消息与继续提示（(320,436)/(320,462)）。
- 验证：构建通过；截图 `shot_m168_base.png`（空地 2002 → 帧 0x5a 挂牌出售图）、`shot_m168_land3.png`（--own-land 2:1:3 → 帧 0x20 三级楼图、標價 6250）、`shot_m168_fac.png`（--own-fac 1:1:2:1 旅馆二级 → 帧 0x35 旅馆图、標價 8000）；smoke（带 SAVE0）56 项全过；回归 p0 与长跑 p0 与基线逐字段一致。
- 已知差异：超时空（stage!=0）设施物品帧公式已由 M1.73 精确核对（type0→map0?0x97:0x33；type3→0x475be2[map]；type1/2/4→level+5×(type1:0/type2:1/type4:2)+0x475bd2[map]）；物品图尺寸随帧变化，个别高帧与「標價」文字行轻微重叠但顺序与原版一致（文字在图上）；玩家状态文字映射已由 M1.75 改为原版状态码/文字（住宿中/消失中/坐牢中/住院中/冬眠中/夢遊中/賣方）；拍卖师/礼仪小姐动画、按钮按下帧与悬停、落槌/成交时序、竞拍过程语音与结算画面仍属后续。

## 里程碑 1.69（2026-12-19）拍卖按钮高亮帧与按下/松开语义（rich4_ui_auction.asm fcn_0043a2dd）
- 原版依据：`rich4_ui_auction.asm` 1330-1440：轮到人类（状态 3）时按钮区 (0x16b,0x72)-(0x1c9,0x1c0) 画高亮帧 4+2k（94×46）居中于 (406, cy[k])（`fcn_00456418` 锚点）；非人类回合恢复该区背景、不画按钮；2258-2385 `loc_0043bb25`（WM_LBUTTONDOWN）：命中 x∈[0x16b,0x1c1]=[363,449]、|y−cy|≤0x13(19)，按下时改画常态帧 3+2k（87×39）并记按压字节 `0x48c4af = k+1`；2384-2457 `loc_0043bc59`（WM_LBUTTONUP）：按压字节非 0 → 重画高亮帧并 `PostMessage(0x407, k)`（不复查光标位置，松开即执行）；420-520 `loc_0043a3fc`（WM_0x407）：先播 `0x475bc2` 音效（Effect#63，规则 12「拍卖 出价 Effect#63」），k=0 PASS、k=6 Give up/Fold、k=1..5 按 `0x475ba2` 加价表出价。
- 代码 `src/app/main.cpp`：新增 `gAuctionBtnDown`（-1..6）；拍卖渲染块人类回合画高亮帧 4+2k 居中 (406,cy[k])（尺寸取自图像；现金不足暗块按高亮帧 94×46 居中），`gAuctionBtnDown==k` 时该按钮改画常态帧 3+2k；鼠标左键按下只记 `gAuctionBtnDown=auctionButtonAt(lx,ly)`，左键松开对已按按钮执行动作并 `uiSfx(63)`；非人类回合/拍卖关闭/非运行态重置；新增 `--auction-press <idx>` 按下态截图钩子与 usage。
- 验证：构建通过；截图 `build/shot_m169_human.png`（--humans 2：高亮帧 4/6/8/10/12/14/16）、`shot_m169_press.png`（--auction-press 1：+100 常态帧 3）、`shot_m169_press6.png`（Give up 常态帧 15）；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致；`scripts/smoke.sh`（SAVE0）`pass=56 fail=0`（auction-bid-100/pass/fold/miss 通过）。
- 已知差异：悬停无额外高亮（原版如此）；拖动离开按钮后松开仍执行（原版同，不复查位置）；拍卖师/礼仪小姐逐帧动画、落槌帧 24 与成交语音动画、竞拍结算画面、`0x475ba2` 加价表逐项核对仍未复刻；`--auction-click` 仍为直接动作测试钩子（不经过按下态）。

## 里程碑 1.70（2026-12-19）快捷鍵窗口取消按钮语义（原版不恢复内存热键）

- 原版依据：`rich4_ui_options.asm` 快捷鍵窗口 `WM_LBUTTONUP` 0x65（取消）只关闭窗口、不写配置也不还原内存热键数组——本会话内已捕获的新键在关闭后继续生效，配置仍只由「確定」(0x66) 写回。
- 代码：`src/app/main.cpp` `hotkeyUiMouseUp` code==0x65 分支去掉 `std::memcpy(o.hotkeys, o.hkBackup, sizeof o.hotkeys)`，仅 `hkOpen=false`、`hkListen=false`、`hkSel=-1`；「原始設定」(0x64) 仍回默认并保留窗口，「確定」(0x66) 仍写配置关窗。
- 验证：`--options-ui --options-hotkeys --hotkey-cell 0 --hotkey-press 71 --hotkey-btn 0x65` → `hotkey-press: sel=0 listening=0 key=0047`、`hotkey-btn: code=101 open=0 sel=-1 listening=0 key0=0047`（捕获的新键保留；旧行为会还原为默认 0026）；`--hotkey-btn 0x64` → `open=1 key0=0026`（原始設定仍重置默认）。
- 回归/长跑 p0 基线逐字段一致；smoke（带 SAVE0）pass=56 fail=0。
- 已知差异：`hkBackup` 不再被取消分支使用；快捷鍵窗口仍为事件级实现（非原生窗口过程/计时器）；未在真实窗口内手动点取消验证。
## 里程碑 1.71（2026-12-19）新游戏设置界面压暗改用原版调色板查表（ffcn_004552e7）

- 原版依据：`ffcn_004552e7` 压暗走 Rich4.exe `0x485d68 + level×32` 的 5bit 通道表；level=-16 表值 = floor(v5×15/31)（从 exe 转储：0,0,1,1,2,2,…,15,15）。
- 代码：`src/app/main.cpp` 新增 `paletteDim555(c, level)`（5bit 通道查表并还原 ARGB），`setupDimColor` 改为调用它（替换旧 `>>1` 近似）；选中的角色格改用同一 LUT 对 72×72 逐像素压暗（替换 50% 黑 blend 近似）。
- 验证：构建通过；`--setup-ui 2 --shot`（shot_m171_setup.png）与 `--setup-pick 3`（shot_m171_setup_sel.png）截图检查；回归 p0（seed 12345 sim 2500）与基线一致；smoke（带 SAVE0）pass=56 fail=0。
- 已知差异：背景与角色格压暗只替换了这两处；拍卖现金不足暗块与乐透两处压暗已于 M1.72 处理；其余 `fillRectBlend(0x80000000)` 压暗仍为近似，未逐一改为原版调色板 LUT；未在正版运行中逐像素比对。
## 里程碑 1.72（2026-12-19）拍卖不足按钮不再压暗 + 乐透压暗改调色板查表

- 原版依据：`rich4_ui_auction.asm` 无 `ffcn_004552e7` 调用，出价不足（`price+add>cash`，539-552）静默返回；`rich4_ui_letou.asm:140` 以 `ffcn_004552e7(-10)` 压暗已售号码格 62×46，`:246` 以 `ffcn_004552e7(-16)` 压暗玩家框 296×60（ffcn_004552e7(dest, x, y, w, h, level)）。
- 代码 `src/app/main.cpp`：删除拍卖渲染中对买不起加价按钮的 `fillRectBlend(0x80000000)` 暗块（保留 M1.69 高亮/按下帧）；彩票选号已售格（31+64c, 272+48r, 62×46）改用 `paletteDim555(fb 像素, -10)` 逐像素压暗（替换 0x90000000 blend 近似）；乐透开奖四玩家框（296×60）改用 `paletteDim555(..., -16)`（替换 0x80000000 blend 近似）；AI 设置面板「確定/取消」按下态 40×56 压暗改用 `paletteDim555(..., -12)`（原版 `rich4_ui_ai_settings.asm:607`，替换 0xA0000000 blend）；新游戏设置悬停角色的 70×20 名字框改用 `paletteDim555(..., -20)`（原版 `rich4_new_game.asm:396`，替换 0x60FFFFFF 半白 blend）；`paletteDim555` 前向声明。
- 验证：构建通过；截图 `build/shot_m172_draw.png`（`--ticket 0:1 --ticket 1:5 --ticket 2:9 --ticket 0:12 --ticket 2:33 --lottery-draw 0`）确认已售格与玩家框压暗；`build/shot_m172_auction.png`（`--humans 2 --auction 2002`）；`--ai-ui 1 --ai-down 499,187` 与无按下对照在 40×56 区域采样差 234 点（`build/shot_m172_ai_press.png` / `shot_m172_ai_ctrl.png`）；`--setup-ui 2 --setup-hover-hit 0` 截图 `build/shot_m172_setup_hover.png` 显示名字框压暗；回归 p0（`--skip-setup --auto 1 --seed 12345 --sim 2500`）与长跑 p0（`--auto 1 --seed 7 --sim 60000`）与基线逐字段一致；smoke（带 SAVE0）pass=56 fail=0。
- 已知差异：交易公布栏主面板按下态已由 M1.74 按原版压暗（SALE 72×40 + 分类弹出帧 17 @(464,116) + 子格 62×38、EXIT 72×40、挂牌图标格 72×72，均 -12），分类子格的点击选择与分类表格子窗口仍未接入；其他 `fillRectBlend` blend 尚未逐一改为原版调色板 LUT；乐透选号整屏仅在逻辑上按 asm 层级替换，未在本次以正版截图逐像素比对。
## 里程碑 1.73（2026-12-19）拍卖超时空设施物品帧公式精确化（rich4_ui_auction.asm 2635-2673）

- 原版依据：rich4_ui_auction.asm 设施物品帧：level==0 有主 0x68+角色/无主 0x67；level>0 且 stage==0：type==0→0x33，否则 0x33+(type-1)*5+level；level>0 且 stage!=0：跳表 0x43bdd1 显示 type0→loc_0043c064（map==0 用 0x97，否则 0x33）、type3→loc_0043c07a（0x475be2[map]）、type1/2/4→loc_0043c08d（type4 视为 base 2；frame=level+5*base+0x475bd2[map]）；表值 0x475bd2=[134,167,151,51]、0x475be2=[150,183,167,62]（DGROUP 映射 VA-0x463000+0x61600）。
- 代码 src/app/main.cpp 拍卖设施物品帧分支改为上述原版规则（替换 M1.68 的近似式）。
- 验证：构建通过；--gmap 4 --own-fac 1:1:2:4 --auction 4001 截图 146 号研究帧（build/shot_m173_r4.png）、--gmap 5 --own-fac 1:1:2:3 --auction 4001 截图 183 号加油站帧（shot_m173_gas.png）、--gmap 6 --own-fac 1:1:2:0 --auction 4001 停车场帧（shot_m173_park.png）；回归 p0（seed 12345/sim 2500）与长跑 p0（seed 7/sim 60000）与基线逐字段一致；smoke（带 SAVE0）pass=56 fail=0。
- 已知差异：loc_0043c08d 读取自 [0x48c498] 而非当前设施，但该值为 fcn_0042545e 传入的本拍卖设施副本（类型/等级同源），本表公式与之等价；拍卖师/礼仪小姐动画、落槌/成交时序与结算画面仍属后续。
## 里程碑 1.74（2026-12-19）交易公布栏主面板按下态与 SALE 分类弹出（rich4_ui_sale.asm fcn_00427c21）

- 原版依据：rich4_ui_sale.asm:4709-5046 WM_201/WM_200：按下 SALE 框 (464,74)-(536,114) 以 fcn_004552e7(-12) 压暗 72×40 并在 (464,116) 画 Panel#73 帧 17（2×2 分类图标），子格命中 col=(x−473)/63、row=(y−125)/39、idx=col*2+row，悬停子格 62×38 以 -12 压暗；按下 EXIT 框 (536,74)-(608,114) 以 -12 压暗 72×40；按下挂牌图标格 (104+72b,114+72i) 以 -12 压暗 72×72；离开时重绘恢复。
- 代码 src/app/main.cpp：TradeUiState 新增 pressBtn（1 SALE / 2 EXIT / 100+挂牌 idx）与 hoverSub（1..4）；tradeHoverUpdate 计算子格悬停；renderTradeUi 删除 M1.64 的自绘悬停黄框/悬停详情框，改为上述原版 -12 压暗（paletteDim555）、帧 17 弹出与子格压暗；交互循环 MOUSEBUTTONDOWN 记录按下态、MOUSEBUTTONUP 执行点击后清除、右键清除；SALE 第 7 槽已占时不进入按下态（原版提示「公佈欄已滿請先撤件！」）。
- 测试钩子 --trade-press x,y（可重复）：打印 trade-press x,y -> press=%d sub=%d。
- 验证：构建通过；截图 build/shot_m174_sale.png（--trade-ui 1 --trade-press 500,90，SALE 压暗 + 分类弹出）、shot_m174_sub.png（追加 --trade-press 568,183，sub=4 子格压暗）、shot_m174_exit.png、shot_m174_icon.png（--trade-add 2:3:1:800 --trade-press 140,300，press=114）；回归 p0（seed 12345/sim 2500）与长跑 p0（seed 7/sim 60000）与基线逐字段一致；smoke 新增 4 用例（trade-press-sale/sub/exit/icon），带 SAVE0 pass=60 fail=0。
- 已知差异：分类子格的点击选择与后续资产分类表格子窗口仍未接入（当前 SALE 松开仍打开自绘上架子列表）；子格悬停沿用固定 63×39 网格，未按原版 idx 计算在悬停离开时的帧 17 重绘细节逐像素比对。
## 里程碑 1.75（2026-12-19）拍卖玩家状态码与行显示对齐原版（rich4_ui_auction.asm 2700-2790 / 3060-3160 / 0x475b34）

- 原版依据：入口 2700-2790 状态赋值顺序：现金≤起拍→8；旅馆（+0x32/+50）→1 住宿中；消失（+0x33/+51）→2 消失中；坐牢（+0x34/+52）→3 坐牢中；住院（+0x35/+53）→4 住院中；冬眠（+0x36/+54）→5 冬眠中；梦游（+0x37/+55）→6 夢遊中；卖家→7 賣方。状态文字表 0x475b34[1..7]：住宿中/消失中/坐牢中/住院中/冬眠中/夢遊中/賣方（原版无 跳過/放棄 文字）。WM_0x407：PASS（按钮 0）置状态 1；Give up（按钮 6）清空参与槽 0x48c434（从列表移除、行上移）；出价后清除 PASS 标记。行渲染：状态 0→现金+Panel#27；状态 8→现金+Panel#28；状态 1..6→文字+Panel#28；状态 7→文字+Panel#27；首个状态 0 画黄色剪影帧 0x4e+角色。
- 代码 `src/game/board.cpp` / `board.h`：`startAuction` 按原版顺序重设 `m_aucReason`（新增 `hotelDays→1`、`transitDays→2`，顺序：现金 8→住宿 1→消失 2→坐牢 3→住院 4→冬眠 5→梦游 6→卖家 7）；`auctionPlayerState` 改返回原版状态码（PASS→1、放弃/未参与→-1）。
- 代码 `src/app/main.cpp`：右侧玩家行渲染跳过 -1（不留空行）、按原版文字表映射 1..7、现金行仅 0/8、立绘 (0 或 7)→Panel#27 否则 Panel#28；新增测试钩子 `--give-status P:KIND:DAYS`（1 住宿 2 消失 3 坐牢 4 住院 5 冬眠 6 梦游）。
- 验证：构建通过；`--auction 2002 --give-status 1:1:2` → `states=7,1,0,0`（截图 `build/shot_m175_s1.png`）；消失/坐牢 → `states=7,0,2,3`（`shot_m175_s2.png`）；`--auction-click 405,133` PASS → `turn=2 states=7,1,0,0`（`shot_m175_pass.png`）；`--auction-click 405,421` Give up → `states=7,-1,0,0`；回归 p0（seed 12345/sim 2500）与长跑 p0（seed 7/sim 60000）逐字段一致；smoke 新增 4 用例（auction-state-hotel/transit-jail/pass/giveup-removed），带 SAVE0 `pass=64 fail=0`。
- 已知差异：住宿中/消失中玩家同样被排除出拍卖（按原版）；原版 PASS 后显示「住宿中」的怪异行为仍按 asm 保留；拍卖师/礼仪小姐动画与结算画面仍属后续。

## 里程碑 1.76（2026-12-19）交易公布栏 SALE 分类子窗口（rich4_ui_sale.asm fcn_004267a4 / fcn_00426c2e）

- 原版依据：rich4_ui_sale.asm fcn_00427c21 WM_0x40f..0x412 分发到 fcn_004258c1(股票)/fcn_0042608f(地产设施)/fcn_004267a4(道具)/fcn_00426c2e(卡片)；SALE 分类弹出命中格 63×39、idx=col*2+row，左键松开 PostMessage 0x40e+idx。道具窗口（fcn_004267a4）：Panel#73 帧 3 于 (140,160)，13 种道具按数量>0 依次排 5×3 格（图标 Panel#74 帧 id-1，24×20 于 (160+72c,208+32r)，数量 %d 右对齐），命中区 x∈(140,500)/y∈(192,288)，col=(x-140)/72、row=(y-192)/32、idx=row*5+col，悬停框 (141+72c,193+32r,70×30)。卡片窗口（fcn_00426c2e）：Panel#73 帧 4 于 (140,160)，玩家 15 卡槽非空依次排入同 5×3 格，卡名居中 flag2 于 (176+72c,208+32r)。
- 代码 `src/app/main.cpp`：`TradeUiState` 新增 saleMenu/subWin/subHover/sellKind；新增 tradeSaleSubAt/tradeSubWinCellAt/tradeSubWinItems 与 renderTradeSubWin（帧 3/4、Panel#74 图标+数量、卡名、悬停 bevel）；tradeHoverUpdate 记录子窗口悬停与分类弹出按下；tradeUiClick：SALE 弹出 2×2 松开发起对应功能（1/2 打开过滤后的自绘上架列表，3/4 打开原版道具/卡片子窗口，点击格子进入 priceOpen）；Esc/右键按 子窗口→分类弹出→上架列表→主面板 顺序关闭；无头 `--trade-click` 每次追加 tradeHoverUpdate 并打印 subwin/sale/subhover。
- 测试钩子：`--trade-click x,y` 扩展打印 `subwin=%d sale=%d subhover=%d`；`--trade-ui 1` + `--tools 1` / `--cards 5` 驱动道具/卡片子窗口验证。
- 验证：构建通过；`--trade-ui 1 --trade-click 500,90` → sale=1；`--trade-click 567,144`（分类弹出道具格）→ subwin=3；`--trade-click 176,208` → price=1 subwin=0；`--cards 5` + 567,183 → subwin=4，176,208 → price=1；截图 `build/shot_m176_tools.png`、`build/shot_m176_cards.png`（原版帧 3/4 网格与图标/卡名）；`scripts/smoke.sh` pass=67/0；回归/长跑基线一致。
- 已知差异：股票/地产子分类仍为自绘过滤列表（未做原版 3 列表格窗口 fcn_004258c1/fcn_0042608f）；子窗口仅有悬停 bevel 框（未按原版 fcn_00451b9e 逐像素，无按下态/音效）；道具窗口只列数量>0 的 13 种道具（原版 id 顺序 row-major）。

## 里程碑 1.77（2026-12-19）交易公布栏 股票/地产 上架子窗口（rich4_ui_sale.asm fcn_004258c1 / fcn_0042608f / fcn_00424aea）

- 原版依据：交易主面板 WM_0x40f..0x412 分发 fcn_004258c1(股票)/fcn_0042608f(地产), 其中股票窗口 fcn_004258c1：Panel#73 帧 1 @(152,32) 336×416；关闭按钮 X 帧 18 @(463,38)，命中 (463,484)×(38,59)；WM_401 清空 0x48c29c 的 12 行映射，遍历 12 支股票持有张数>0 依次排入行（y 从 80 起步长 32）：名称居中 x=200、持有张数右对齐 x=332、市值 trunc(张数×股价) 右对齐 x=478；行悬停白色 1px 框 (152,64+32r,336,32)（fcn_0045620f(0x46caec,...)）；点击行 → 提示框「請輸入欲賣出的張數」（fcn_00424502：Panel#73 帧 5 @(227,42) 184×88，文字 x=320 y=86 居中）+ 通用数量键盘（上限=持有张数）；确定后以市值×10 为上限的价格键盘，价格非 0 则 tradeAdd(kind=1,item=股票槽,price,shares) 并 PostMessage 0x205 关窗。
- 原版依据：地产窗 fcn_0042608f + fcn_00424aea：Panel#73 帧 2 @(112,32) 416×416；页签 5 个「全  部/住宅區/商業區/房  屋/連鎖店」20px 居中 x=152+80t、y=48，高亮帧 19 @(112+80t,32)；收集函数 collect_player_estates（rich4_player_properties.asm：0 全部土地后设施 / 1 土地 / 2 设施 / 3 土地 level!=0 且 !isChain / 4 土地 level!=0 且 isChain）；行 y=96 起步长 32（最多 11 行），页签命中 x∈(112,511) y∈(32,64)；右侧按钮列 x∈(511,528)：y 33..51 关闭、64..96 上页、96..128 下页；行悬停白框 (112,96+32r,399,32)；列：名称居中 147、类型居中 231（土地 isChain→連鎖店 否则 level 名表 0x475138；设施 level0→空  地 否则类型名表 0x475150）、售价右对齐 352、费用右对齐 424、租约居中 471（expire!=0 → sprintf("%02d/%d/%d") 年月日；否则「無限期」）；土地价=(price+level×buildCost)×PI，设施价=(landPrice+level×fee[0])×PI；费用土地=calculate_land_toll(owner+1,0)（已含 PI；连锁地块按连锁数×2000×PI），设施=type!=0&&level!=0 ? fee[level]×PI : 0；点击行 → 提示「請輸入欲拍賣的價格\n\n（市價：%d元）」+ 价格键盘（上限=市价×10），确定后 tradeAdd(kind=2,item=ref,price,0)（ref 土地 2000+i、设施 4000+i）并关窗。
- 代码 src/app/main.cpp：TradeUiState 新增 subTab/subScroll/subBtn/subHoverRow/subHover/pendingPrompt 等；新增 tradeSubWinStockRows / tradeSubWinEstateRows / tradeSubWinEstateTabAt / tradeSubWinEstateBtnAt / renderTradePrompt；renderTradeSubWin 绘制股票/地产窗口（帧 1/2、X 帧 18、页签高亮帧 19、行悬停框与各列数值）；tradeHoverUpdate 计算子窗口行悬停；tradeUiClick：SALE 分类 1→subWin=1、2→subWin=2（替换旧 sellList 过滤路径），子窗口内关闭 X/右键/Esc 关窗，页签切换重置滚动，上/下页滚动 ±11，行点击打开提示框与数量键盘（purpose=3 股数 / purpose=4 价格），键盘确定后两段式进入价格或 tradeAdd 并重置 subWin；全局 gTradePrompt 保存提示框文本/位置；`Game::calcLandToll` 改为 public（src/game/board.h）；无头 `--trade-click` 打印新增 subtab/subscroll/subbtn/subrow/sellkind，`--keypad-codes` 驱动两段式输入。
- 测试钩子：`--stock-give P:S:N`、`--own-land`、`--own-fac` 配合 `--trade-ui 1 --trade-click 500,90` → `504,144`（股票窗）/`504,183`（地产窗）→ 行/页签/按钮点击 → `--keypad-codes`。
- 验证：构建通过（build/rich4.exe 4348768 字节）；`--stock-give 0:0:5 --stock-give 0:3:10` → 股票窗两行（中国信托 $5 $545 / 台积电 $10 $1,800，build/shot_m177_stock2.png）；点击行 200,80 → purpose=3 max=5（shot_m177_stock_kp1.png）；codes 11,3,13,14,3 → `keypad: open=0 ... buf=12 value=12 max=5450 ... purpose=0 t0=1/0/12/5`；codes 16 取消；codes 2,3 → purpose=4 max=5450；地产窗（--own-land 1:1:2 --own-land 2:1:0 --own-fac 3:1:2:1）三行（台北市 店 鋪 $3,500 $3,500 無限期 / 台北市 空 地 $2,500 $3,500 無限期 / 墾丁 旅 館 $6,000 $1,200 無限期，shot_m177_estate4.png）；页签点击 432,48 → subtab=4（shot_m177_estate_tab2.png）；行点击 200,112 → purpose=4 max=35000（shot_m177_estate_kp2.png）；codes 14,3 → `t0=2/2001/2/0`；scripts/smoke.sh 新增 5 用例并更新 12 处打印期望，带 SAVE0 `pass=73 fail=0`。
- 已知差异：子窗口提示框/键盘沿用 M1.24 通用键盘（未按原版 fcn_00453544 细节重做）；子窗口悬停框用 bevel 近似（未按原版 fcn_00451b9e 逐像素，无按下态/音效）；页签/行文字用原版字号与坐标但字形未逐像素；原版按行局部重绘清除旧框，本实现整窗重建近似。

## 里程碑 1.78（2026-12-19）交易子窗口按下态与原版交互流程（rich4_ui_sale.asm fcn_00427c21 / fcn_0042608f / fcn_004267a4 / fcn_00426c2e / fcn_00451b9e）

- 原版依据：WM_201 左键按下记录状态，WM_202 松开执行。主面板（fcn_00427c21）：SALE 按下即弹出分类框（state 0x48c2ca=1；槽 6 已占时先显示「公佈欄已滿\n\n請先撤件！」并等待 1500ms/按键松开，fcn_00424502+fcn_004528b9(1500)），松开在子格上投递 0x40e+sub（1 股票/2 地产/3 道具/4 卡片），松开在其它位置只关闭弹出；EXIT 按下 state=2、松开关窗；挂牌图标格按下 100+7*player+slot、松开开详情（fcn_0042704e）。股票窗（fcn_004258c1）：无按下态，只有悬停白框与关闭 X 帧 18@(463,38)，行/X 松开执行。地产窗（fcn_0042608f）：页签按下即切换（fcn_00424aea(tab,0) 重置滚动）；右侧按钮 1/2/3（关闭/上页/下页，rect (512,33,15,17)/(512,65,15,30)/(512,97,15,30)）按下 fcn_00451b9e 内陷、松开 fcn_00451d4e 还原后执行；行悬停白框 (112,96+32r,399,32)。道具/卡片窗（fcn_004267a4/fcn_00426c2e）：无悬停，按下格（rect (141+72c,193+32r,70,30)）或 X（rect (429,161,70,30)）→ 内陷 fcn_00451b9e；松开：X 关窗，格则 fcn_00424502 市价提示 + fcn_00453544(市价×10) 键盘 → tradeAdd(kind 3/4, id, price, 0) 关窗；按空处/窗外不关窗。fcn_00451b9e：内容整体右移+下移 1px（底行/右列旧像素丢弃），首行与左列 palette 压暗 −16（fcn_004552e7 经 LUT）；fcn_00451d4e 用保存的背景恢复。
- 代码 `src/app/main.cpp`：`TradeUiState` 新增 subHoverBtn（股票窗 X 悬停）与 subPress（道具/卡片窗按下态：0 無 / 100 X / 格 idx+1）；新增 `tradePressedEffect`（fcn_00451b9e 近似：内容右移下移 1px、首行/左列压暗 −16）与 `tradeUiMouseDown`（WM_201 按下：主面板 SALE/EXIT/图标格、地产页签与按钮、道具/卡片格与 X；清提示）；`tradeUiClick` 改为按按下态执行（松开）：SALE 子格开 subWin 1/2/3/4、地产按钮 1 关窗/2 上页/3 下页、道具/卡片 X 关窗/格开键盘、EXIT 关窗、图标开详情（不再按松开坐标判定）；`tradeHoverUpdate` 增股票窗 X 悬停（subHoverBtn）与地产窗行悬停（subHoverRow），道具/卡片窗无悬停；`renderTradeSubWinStock` 画 X 帧 18、`renderTradeSubWinEstate` 画按钮按下内陷、`renderTradeSubWin` 画格/X 内陷；全局 `gTradeNotice`/`gTradeNoticeUntil`（底部提示，y=196，1500ms）与 `renderTradePromptBox`（Panel#73 帧 5 @(227,196)）；`tradeKeypadCommit` 关窗时清 sub 状态、`tradeKeypadCancel` 清按下态；Esc/右键先清提示（等待被按键/右键打断），Esc 关闭子窗口时清 subHoverRow/subBtn/subHoverBtn/subPress；交互 mousedown 改调 `tradeUiMouseDown`、mouseup 调 `tradeUiClick` 后清按下态并刷新悬停（数量键盘打开时让位键盘）；事件钩子新增 `--trade-move x,y`，`--trade-press`/`--trade-click`/`--trade-move` 按命令行顺序统一处理（C 在按下态挂起时只作松开），打印行新增 trade-move 与 trade-sub-press/trade-sub-click（含 subwin/subtab/subscroll/subbtn/subpress/subhoverbtn）。
- 测试钩子：`--trade-move x,y` 模拟 WM_200 移动；`--trade-press 500,90 --trade-move 504,144 --trade-click 504,144` 打开股票窗（504,183 地产/567,144 道具/567,183 卡片）；`--trade-press <格/X>` + `--trade-click` 同点验证按下态与松开执行。
- 验证：构建通过（build/rich4.exe 4357737 字节）；`--trade-press 500,90 --trade-move 504,144 --trade-click 504,144` → subwin=1；道具窗格 176,208 按下→松开 + `--keypad-codes 14,3` → keypad purpose=0 t0=3/1/2/0；地产页签点击 192,48 → subtab=1，按钮 520,80 按下→松开执行；smoke.sh 旧用例改为按下-移动-松开语义并新增 6 条（trade-sale-full-click/trade-estate-button-press/trade-estate-tab-press/trade-tools-cell-press/trade-tools-x-press/trade-stock-x-close）→ pass=79 fail=0；regression/longrun 基线不变；截图 build/shot_m178_cell.png（道具窗格按下内陷）、build/shot_m178_btn2.png、build/shot_m178_popup.png。
- 已知差异：tradePressedEffect 的按下内陷像素位移已于 M1.81 按 fcn_00451b9e 精确化（自底向上无回卷右下移 1px + 顶行/左列 -16 压暗，仍以显示缓冲近似面内存位移）；提示等待为非阻塞 1500ms（原版阻塞 PeekMessage 直到 1500ms 或按键松开）；卖/买子窗口按下态无音效（原版 fcn_00451d4e 为恢复，无提示音）；道具/卡片/股票点击后键盘/提示的局部重绘为整窗重建近似；左侧旧自绘上架子列表（--trade-tab 入口）仍保留作调试/兼容。

## 里程碑 1.79（2026-12-19）挂牌详情窗按下-松开语义按原版对齐（rich4_ui_sale.asm fcn_0042704e / fcn_00451b9e / fcn_004247d5 / fcn_004255da）

- 原版依据：详情窗（fcn_0042704e）无 WM_200 悬停高亮；WM_201/0x203 命中按钮即 fcn_00451b9e 内陷并记录 state（0x48c2c1：1 撤件/購買、2 EXIT），按钮 rect 左 (x0+0x10, y0+0x48c2c8-12, 72, 24)、右 (x0+0x68, 同 y, 72, 24)；WM_202 松开先 fcn_00451d4e 还原，再按按下态执行、不复查松开位置：state 2 → PostMessage 0x205 关窗；state 1 → 自己（当前玩家）fcn_004247d5(current, slot) 下架，他人先 `_rich4_ui_yesno(320,240)`，YES 才 fcn_004255da(player, slot) 购买，返回 0（成功）才 fcn_004247d5 下架并关窗；失败/NO 保持详情窗仅清 state。详情窗无 ESC 处理；右按钮无文字（帧 6/7/8 自带空白粉按钮）。字符串 0x463ef7「撤 件」/0x463efd「購 買」。
- 代码 `src/app/main.cpp`：TradeUiState 新增 detailPress（0 無 / 1 左按钮 / 2 右按钮）；tradeHoverUpdate 详情窗不再设置 detailHover（固定 0），仅保留确认条 detailConfirmHover；renderTradeDetail 移除黄框 ring，detailPress==1 时对左按钮 (left+0x10, top+btnY-12, 72, 24) 调 tradePressedEffect，==2 时对右按钮 (left+0x68, top+btnY-12, 72, 24)；tradeUiClick 详情分支仅按 detailPress 执行（不按松开坐标），EXIT 关窗清 detailPress，自己撤件关窗，他人确认条 YES 购买成功（rc==0）才关窗清 detailPress/detailHover，失败保留详情窗并显示「您的現金不足！」等状态；tradeUiMouseDown 在 detailPlayer>=0 且未弹确认条时记录 detailPress=tradeDetailButtonAt(...) 并返回；打开详情/Esc/右键关闭详情时清 detailPress；`--trade-press` 在详情窗打印 `trade-detail-press <x,y> -> detail=P:S press=N`，headless C 事件挂起判定加入 detailPress。
- 验证：构建通过；`--trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331` → `trade-detail-press 276,331 -> detail=2:0 press=1`；按下 276,331 后松开到 100,100 → confirm=1 chover=1 detail=2:0（不复查松开位置）；`--trade-add 2:3:1:999999 ... --trade-click 290,240` → detail=2:0 confirm=0 status=您的現金不足！（窗口保留）；按下 360,331 松开到 100,100 → detail=-1:-1；截图 shot_m179_press.png 对照 shot_m179_nopress.png（左按钮 rect 差异 1274 像素，裁剪对照 m179_btn_cmp.png）；smoke.sh 新增 4 条（trade-detail-press / trade-detail-press-release-elsewhere / trade-detail-press-buy-fail / trade-detail-press-exit-release-elsewhere）→ pass=83 fail=0；regression/longrun 基线不变。
- 已知差异：tradePressedEffect 的自底向上位移近似已于 M1.81 精确化；确认条按钮按下态（YES/NO）仍按 M1.49 悬停语义实现；详情窗标题/文字字形未逐像素。

## 里程碑 1.80（2026-12-20）交易详情购买确认条按原版是/否窗口 + 测试日期确定性（rich4_ui_yesno.asm fcn_0045367e，src/game/board.cpp:327）

- 原版依据：`_rich4_ui_yesno`（Data#440，96×48 三帧，中心 (320,240) → 左上 (272,216)）：WM_401 设悬停=0 并 `SetCursorPos(left+0x16, top+0x16)` 指针移到 (294,238)；WM_200 只在条内更新悬停（左半 YES=1 / 右半 NO=2），变化时播 UI[0]（悬停音），出条外恢复帧 0、悬停=0 且不播；WM_202 左键松开：悬停=0 直接返回；悬停=1 播 UI[2] 返回 1；悬停=2 播 UI[4] 返回 0；WM_205 右键松开播 UI[4] 返回 0；WM_KEYDOWN 只认 YES 热键（Ctrl 置 0x1100 组合键）→ UI[2] 返回 1 与 NO 热键 → UI[4] 返回 0，其它键忽略、无 ESC 关闭。
- 代码 `src/app/main.cpp`：新增 `yesNoStripHoverAt(left, top, lx, ly)`（条内左半 1 / 右半 2 / 条外 0）；`tradeHoverUpdate(ui, game, lx, ly, Audio*)` 在 detailConfirm 时用 `yesNoStripHoverAt(272,216)` 更新 detailConfirmHover，悬停 0→1/2 时播 UI[0]；`tradeDetailConfirmResolve(game, ui, yes)`：NO 直接返回，YES 调用 tradeBuy 并设 status（成交！/您的現金不足！/道具欄已滿/卡片欄已滿/無法購買），rc==0 才关详情并清 detailPress；`tradeUiClick(game, ui, lx, ly, Audio*)` 的 detailConfirm 分支按已记录 detailConfirmHover 执行（0 返回并清 confirm/hover；1 播 UI[2]→YES；2 播 UI[4]→NO），不按松开坐标；键盘分支（detailConfirm 打开时）仅 hkAct==8/9 有效（YES/NO 热键 → UI[2]/UI[4] + 清 confirm/hover + resolve），Esc 与其它键不处理；确认条打开时交互循环把指针校正/移动到 (294,238)（`SDL_RenderLogicalToWindow` + `SDL_WarpMouseInWindow`，wasTradeDetailConfirm）；右键松开仍关闭确认条并播 UI[4]（原版 WM_205）；`TradeUiState tradeUi` 声明前移到键盘回调之前；全部 tradeHoverUpdate/tradeUiClick 调用点补 Audio*（交互传 `muteArg ? nullptr : &audio`，headless 传 nullptr）。
- 测试日期确定性：`Game::init`（`src/game/board.cpp:327`）读系统日期后立即执行首日 `updateStocksDaily()`，其内 `stockMarketClosed()` 依赖星期/节日；2026-12-20（周日）起 regression/longrun/cursor-pick-card 等基线随本地日期漂移（回归实际 node=78/79 而非 25）。新增 `Game::debugSetStartDate(y,m,d)`（board.h 成员 `m_startYear/m_startMonth/m_startDay`，init 时优先使用），main.cpp 在 `--date` 解析后、`game.init` 之前调用，使 `--date` 能完整复现基线；不带 `--date` 时行为不变（仍读系统日期）。`scripts/smoke.sh` 的 `run_case` 与 stress 循环统一追加 `--date 2026-12-19`。
- smoke 更新：旧用例 trade-ui-buy / trade-detail-confirm-no / trade-detail-press-buy-fail 在 YES/NO 点击前补 `--trade-move`；trade-detail-press-release-elsewhere 期望 `chover=1→0`（新悬停边界）；新增 trade-confirm-outside-keeps、trade-confirm-move-then-outside-click。
- 验证：构建通过（build/rich4.exe 2026-12-20 01:14:29，4353505 字节）；headless: `--trade-add 2:3:1:800 --trade-ui 1 --trade-click 140,300 --trade-press 276,331 --trade-click 276,331` → confirm=1 chover=0；`--trade-move 340,240 --trade-click 340,240` → confirm=0（NO，详情保留）；`--trade-move 290,240 --trade-click 290,240` → detail=-1:-1 cash0=59200 p0tool1=2 status=成交！；`--trade-move 340,240 --trade-move 100,100 --trade-click 100,100` → confirm=1 chover=0；现金不足 → detail=2:0 status=您的現金不足！；`--date 2026-12-19` regression 与基线一致（node=25 ref=0 cash=60000 points=68 dir=0），longrun 一致（node=50 ref=2012 cash=19801 points=20 dir=1 host=0,606,179,68），cursor-pick-card 输出 `shape=2`；smoke `pass=85 fail=0`（build/m180_smoke3.log）；截图 build/shot_m179_press.png、build/m179_btn_cmp.png、build/shot_m180_choose_yes.png、build/shot_m180_choose_no.png、build/m180_confirm_cmp.png。
- 已知差异：确认条悬停音 UI[0] 与确定/取消音 UI[2]/UI[4] 仅交互音频开启时播；键盘 YES/NO 热键确认只在交互键盘路径（headless 未加对应钩子用例，代码路径与选项面板共用 hkAct 8/9 语义）；光标 warp 在 SDL 下按窗口逻辑坐标换算；确认条 96×48 悬停仅按左右半判定（与原版一致）。

## 里程碑 1.81（2026-12-20）交易按下内陷像素语义按原版 fcn_00451b9e 精确化（rich4.asm:108267）

- 原版依据：fcn_00451b9e 把 rect 右/下当开区间，W=right-left、H=bottom-top；16bpp 面行距 640；先备份右列（H-1 像素）与末行（W 像素），随后从 B-2 行向上到 T 行，用 fcn_00456de8（memcpy(dst,src,len)，arg1=dst/arg2=src/arg3=len）把每行 L..L+W-2 的 2W-2 字节复制到下一行 L+1..L+W-1（无回卷，右列/左列保留原像素）；再用 fcn_004552e7 对顶行 (L,T,W,1) 与左列 (L,T+1,1,H-1) 各压暗 -16（LUT）。
- 代码 `src/app/main.cpp` tradePressedEffect：原 M1.78 的整块循环位移（末列/末行回卷）改为自底向上的 memmove——把行 r-1 的 x..x+w-2 复制到行 r 的 x+1..x+w-1（右列/左列保留原像素），再对顶行与左列第 2 行起各自 paletteDim555(-16) 压暗一次（去掉顶行与左列交叉像素的重复压暗）；所有按下态（道具/卡片格、X、地产右侧按钮、详情窗按钮、主面板按下等）共用该函数。
- 验证：构建通过（build/rich4.exe 重建）；道具窗格按下 176,208 相对基准 shot_m181_base.png 在 (141,193)-(211,223) 差异 2035 像素；裁剪对照 build/m181_cell_cmp.png（左按下/右基准：内容右下移 1px、无回卷、顶/左压暗）；详情窗按下截图 build/shot_m181_detail.png；smoke 全量 `pass=85 fail=0`（build/m181_smoke.log，含 regression/longrun 基线不变）。
- 已知差异：无新增；旧自绘上架子列表仍保留（同 M1.78）；按下内陷仍以显示缓冲像素位移近似原版对 16bpp 面内存的位移（语义一致）。

## 里程碑 1.82（2026-12-20）快捷鍵表按下內陷改用原版 fcn_00451b9e 精確效果（rich4.asm 22031-22255）

- 原版依據：快捷鍵窗口 WM_LBUTTONDOWN 的三個按鈕熱區為 x∈[X+0x11,X+0x57]/[X+0x82,X+0xc8]/[X+0xf2,X+0x138]、y∈[Y+0x119,Y+0x137]（70×30），左列鍵格 x∈[X+0x69,X+0xa0]（55×15，code=row+1）、右列鍵格 x∈[X+0x101,X+0x138]（55×15，code=row+16），與 M1.34 的 `hkPress` 矩形一致；按下時呼叫 `fcn_00451b9e` 做內陷效果（右/下開區間矩形：內容自底向上無回卷右/下移 1px + 頂列/左列 palette −16 壓暗），鬆開 `fcn_00451d4e` 還原並依 code 執行（≤8 忽略、9..14/16..29 進入鍵值監聽、0x64 還原原始設定、0x65 取消、0x66 確定）。
- 代碼（`src/app/main.cpp`）：`renderHotkeyDialog` 內 M1.34 的 `pressedRect` bevel 近似（內縮變暗 + 左上暗邊/右下亮邊，5 次 `fillRectBlend`）改為呼叫 M1.81 依 `fcn_00451b9e` 精確化的 `tradePressedEffect`，矩形與 `hkPress` 熱區不變。
- 驗證：`--options-ui --options-hotkeys --hotkey-hold 100` 與 `--hotkey-hold 9` 截圖對比基準：按鈕熱區 (173,353,70,30) 差異 940 像素、鍵格熱區 (261,225,55,15) 差異 719 像素（整塊內容位移 + 邊緣壓暗）；`build/shot_m182_base.png`、`shot_m182_btn.png`、`shot_m182_cell.png`、`m182_cmp.png`。全量 smoke `pass=85 fail=0`（`build/m182_smoke.log`，regression/longrun 基線不變）。
- 已知差異：按下內陷仍以顯示緩衝近似原版面記憶體位移（同 M1.81）；快捷鍵表其餘部分沿用 M1.31–M1.34 實現（無新增差異）。

## 里程碑 1.83（2026-12-20）競拍者氣泡（rich4.asm fcn_0043a2dd WM_TIMER loc_0043a6d5）

- 原版依據：拍賣窗口 100ms 定時器 loc_0043a6d5 在競拍者出價／PASS／放棄後，依行動者座位（`[0x48c4a4]&3`，rowY = 0x50 + 0x78×座位）在右側繪 Panel#26 幀 1 氣泡（142×113，錨點 (0x1e0, rowY−0xf) → 左 406、上 rowY−74），並以 `fcn_0044f9d8(16, 0x101010, 0, 2, 0)` 深色 16px 字、`fcn_0044fabc(0, 文字, 480, rowY−15, flag 2)` 居中繪「%d元」（0x465050，不帶千分位）／「PASS」（0x465055）／「放棄」（0x46505E）；10 拍×100ms 後由背景緩衝恢復並清 `[0x48c4a5]` 停止。原版出價（fcn_0043a155）另在座位繪 Panel#26 幀 0x4e+角色小像。
- 代碼：`src/game/board.h` 新增 `auctionSpeech()/auctionSpeechSlot()/auctionSpeechPrice()/auctionSpeechTimer()` 及 `m_aucSpeech/m_aucSpeechSlot/m_aucSpeechPrice/m_aucSpeechTimer`；`src/game/board.cpp` 的 `startAuction` 重置、`auctionBid` 設 sp=1＋當次價格、`auctionPass` sp=2、`auctionFold` sp=3（各 1.0s）、`auctionFinish` 清除；`Game::update` 的 `if (m_aucOpen)` 開頭遞減計時（≤0 清為 0/-1/0）。`src/app/main.cpp` 拍賣渲染（按鈕後）繪 Panel#26 幀 1（frameInfo 錨點）與深色 16px 文字 `%d元`/`PASS`/`放棄`（座位→rowY=80+120×slot），並於無頭輸出增 `auction-speech sp=%d slot=%d price=%d`。
- 驗證：`--skip-setup --humans 2 --seed 12345 --sim 2 --auction 2002 --auction-click 405,181/405,133/405,421` → `auction-speech sp=1 slot=1 price=2600`／`sp=2 slot=1 price=0`／`sp=3 slot=1 price=0`；`--humans 4 --sim 30` 仍 sp=1、`--sim 61` → `sp=0 slot=-1 price=0`（到期）；截圖 `build/shot_m183_bid.png`（2600元）、`shot_m183_pass.png`（PASS）、`shot_m183_fold.png`（放棄，座位行 y=200）。`scripts/smoke.sh` 新增 8c 四用例（auction-speech-bid/pass/fold/expire），全量 `smoke: pass=89 fail=0`（`build/m183_smoke.log`，regression/longrun 基線不變）。
- 已知差異：拍賣師／禮儀小姐逐幀動畫、落槌動畫、競拍者小像閃爍等其餘 WM_TIMER 動畫仍未實現（維持靜態幀）；氣泡以每幀重繪取代表面背景保存/恢復；AI 出價與畫面間仍無原版 100ms 節拍延時。


## 里程碑 1.84（2026-12-20）拍卖画面脸部补丁动画按原版 100ms 阶段机（rich4.asm fcn_0043a2dd WM_TIMER 77358-77870）

- 原版依據：`[0x48c4ae]` 位 0-3 阶段 0/1/2、位 4-5 拍賣師小補丁序號、位 6-7 禮儀小姐小補丁序號；100ms 一拍：
  - 階段 0：`t=rand()>>10`（`fcn_00456f2d` 獨立 LCG：`state*0x41C64E6D+0x3039`，取 `(state>>16)&0x7FFF`）；`t==0` 且非說話→階段 1，`t==1`→階段 2（各 1/32 概率）。
  - 階段 1（非說話才畫，拍賣師小補丁）：idx=(byte&0x30)>>4，區域 (163,45) 28×15；idx<3 畫幀 `[0x475ba0+idx]`={26,27,26}@(163,45)，idx==3 用 `fcn_00456495` 裁剪幀 25 源 (sx=40,sy=21,w=28,h=15)@(163,45)；隨後 +0x10，若 &0x30==0 清低 4 位。
  - 階段 2（禮儀小姐小補丁）：idx=(byte&0xC0)>>6，區域 (127,90) 16×14；idx<3 畫幀 `[0x475ba3+idx]`={18,19,18}@(127,90)，idx==3 用 `fcn_0045643d` 裁剪幀 17 源 (sx=61,sy=29,w=16,h=14)@(127,90)；隨後 +0x40，若 &0xC0==0 清低 4 位。
  - 說話/閒置嘴型：條件 `fcn_0044ef3b()!=0 || [0x48c4ad]!=0`（`[0x4762c4]` = 說話文字顯示起始時刻，0=無說話）；`[0x48c4b0]!=0`（拍賣師說話中）區域 (183,65) 40×30：倒計時非 0 減 1，減到 0 畫幀 22，入口為 0 時 `rand()>>11 <4` 才畫幀 23 並置倒計時 `(rand()&7)+1`；`[0x48c4b0]==0` 區域 (166,60) 30×25：減到 0 畫幀 28，入口為 0 時 `rand()>>11 <4` 才畫幀 29 並置倒計時 `(rand()&7)+1`。
- 代碼（`src/app/main.cpp`）：新增 `blitFrameSubAnchored(fb, assets, archive, res, frame, x, y, sx, sy, w, h)`（減錨點 + `fb.blitPart`）；新增 `struct AuctionFaceState`（`rng=1u, phase, aIdx, hIdx, countdown, patchA=-1, patchH=-1, facePatch=0, acc`；`nextRand()`/`reset()`/`tick(bool speechActive)`/`advance(double dt, bool speechActive)` 每 0.1s 一拍）與全局 `static AuctionFaceState gAuctionFace`。拍賣渲染在 `put26(0/17/25)` 底圖後疊加：`patchH`（{18,19,18}@(127,90) 或裁剪幀 17 (61,29,16,14)）、`patchA`（{26,27,26}@(163,45) 或裁剪幀 25 (40,21,28,15)）、`facePatch`（1=幀 28@(166,60)、2=幀 29@(166,60)、3=幀 22@(183,65)、4=幀 23@(183,65)）。兩個 `game.update(1.0/60.0)` 後加 `if (game.auctionOpen()) gAuctionFace.advance(1.0/60.0, game.auctionSpeechTimer()>0.0); else gAuctionFace.reset();`（以 60Hz 遊戲固定步進代替原版 100ms 定時器；獨立 LCG 不擾動遊戲 RNG）。
- 驗證：MSYS2 `bash scripts/build.sh` exit=0（`build/rich4.exe` 4357590 字節 2026-12-20 02:37:54）；`--skip-setup --humans 2 --seed 12345 --sim N --shot build/shot_m184_tN.png --auction 2002`：N=1/120/240/360 與 N=1 頭部區域像素差 0；N=600/900 差 217 像素、bbox=(127,90)-(142,103)（恰為禮儀小姐 16×14 補丁區，幀 18/19）→ 階段機生效；`build/m184_face_cmp.png`、`build/m184_hpatch_zoom.png`。全量 smoke `pass=89 fail=0`（`build/m184_smoke.log`，regression/longrun 基線不變）。
- 已知差異：`speaking` 恆 false，`facePatch` 3/4（幀 22/23）說話嘴型路線未觸發（需拍賣師台詞 `[0x48c4b0]` 狀態，屬後續）；拍賣師/禮儀小姐逐幀動畫其餘狀態（落槌/競拍者小像閃爍）仍未實現；補丁無獨立截圖鉤子，僅以 sim tick 觸發驗證。


## 里程碑 1.85（2026-12-20）拍卖师说话状态与结果发表姿势/说话嘴型路线（rich4.asm 77192-77340 / 77239-77310 / 77387 / 76772-76796）

- 原版依據：
  - 結果發表由說話文字顯示系統驅動（timer 每拍先 `fcn_0044ee18(0)`，回傳 0 才進狀態機）：state 9 → `loc_0043b412`：以幀 0 還原房間區域 (123,24) 154×160、畫幀 21（0x108）@(124,27)（錨點扣除）+ 幀 17 禮儀小姐 @(67,63)、`fcn_004542ce(0x475bba)` 播 Effect#29、置 `[0x48c4b0]=1`、顯示 0x465098「#0135%d元成交」（語音 135）；state 10 → `loc_0043b4d8`：重繪房間區域、畫幀 25（0x138）@(123,24) + 幀 17 @(67,63)、清 `[0x48c4b0]=0`、顯示 `0x475b54[char]`（「#0136恭喜約翰喬購得此地！」等，語音 136+char）；state 11 → `loc_0043b5b5`：`fcn_00402460(0)`、KillTimer、按贏家結束拍賣。流標走 `loc_0043af4b`/`0043b2cd`：顯示 0x465063「#0148無人出價，宣佈流標。」（語音 148）後直接 state 11。原版拍賣全段 asm 無幀 24（0x12c）引用；競拍中／得標者語音期間均畫幀 25。
  - 階段 1（拍賣師小補丁）僅 `[0x48c4b0]==0` 時處理（77387 `cmp byte [0x48c4b0],0; jne loc_0043b853` 跳過，不推進 aIdx/phase）；說話狀態嘴型用幀 22/23 @(183,65) 40×30，非說話用幀 28/29 @(166,60) 30×25；倒計時減到 0 分別畫幀 22/28，入口為 0 時 `rand()>>11<4` 才畫幀 23/29 並置 `(rand()&7)+1`。
  - 字串解碼（VA→0x61600+(VA−0x463000)，CP950）：0x465098「#0135%d元成交」、0x465063「#0148無人出價，宣佈流標。」、0x475b54[char]「#0136..恭喜X購得此地！」，與 `src/game/board.cpp` `auctionFinish` 既有 `enqueueVoice(135/136+char/148)` 一致。
- 代碼（`src/app/main.cpp`）：
  - `AuctionFaceState::tick(speechActive, speaking)`：階段 1 在 speaking 時不處理（保持 phase/aIdx 不變，模擬 77387）；`advance(dt, speechActive, speaking)`。
  - 全域 `gAuctionSpeaking`：主循環語音分派 `audio.playVoice(qv)` 後置 `(qv == 135)`；`gAuctionSpeaking && !audio.voiceBusy()` 先清 false；mute 模式 `takeQueuedVoice` 迴圈內同樣賦值；拍賣關閉時清 false。測試鉤子 `--auction-speaking`（`gAuctionSpeakForced=true` 強制說話狀態）。
  - 拍賣渲染：原 `put26(result!=0?24:25, 123, 24)` 改為 `gAuctionSpeaking||gAuctionSpeakForced ? slotBlitAnchored(..., 26, 21, 124, 27) : slotBlitAnchored(..., 26, 25, 123, 24)`（錨點扣除，對應原版 77239/77301）。
  - 兩處 `gAuctionFace.advance(...)` 傳 `gAuctionSpeaking || gAuctionSpeakForced || game.auctionSpeechTimer()>0.0` 與說話布林；無頭輸出新增 `auction-speaking speaking=%d face=%d patchA=%d patchH=%d`。
- 驗證：MSYS2 `bash scripts/build.sh` exit=0（`build/rich4.exe` 4360482 字節 02:49:02，後改 printf 重建第二版）；`--skip-setup --humans 2 --seed 12345 --sim N --shot ... --auction 2002 --auction-speaking`：N=10/20/30/60/90… 探針顯示 `speaking=1`、`face` 在 3（幀 22）／4（幀 23）間切換、`patchA=-1`（說話中階段 1 被禁）→ 說話嘴型路線觸發；截圖 `build/shot_m185_speak.png`（幀 21 姿勢＋幀 22/23 嘴型）與 `build/shot_m185_base.png`（幀 25）像素差 20441、bbox (123,24)-(322,375)；正常無 `--auction-speaking` 時 `speaking=0`。全量 smoke `pass=89 fail=0`（`build/m185_smoke.log`，regression/longrun 基線不變）。
- 已知差異：說話狀態以語音 135 播放（主循環 `qv==135`）近似原版 `[0x48c4b0]`；無頭/靜音模式不實際播放語音，需 `--auction-speaking` 觸發說話路線；原版結果發表期間台詞以說話文字系統顯示並在語音結束後自動進 next state（100ms 狀態機整體）仍未複刻（引擎仍用底部 aucMessage + 1.8s/點擊自動關閉）；競拍者小像閃爍等其餘 WM_TIMER 動畫未實現。


## 里程碑 1.86（2026-12-20）竞拍者小像高亮与立绘资源映射按原版对齐（rich4.asm fcn_0043a155 / fcn_0043c110 78420-78475）

- 原版依據：
  - 拍賣入口 `78420-78475` 右側玩家列繪製立繪：`word [seat+0x48c436] == 7`（賣方）畫 `[seat+0x48c43c]`（Panel#27+3×角色 第一幀），其餘畫 `[seat+0x48c440]`（Panel#28+3×角色 第一幀）；資源於 `78280-78321` 以 `fcn_00450441(panel.mkf, 3×char+0x1b/0x1c/0x1d)` 載入（即 `3×char` 步長，非 7×char）。
  - 競拍中當前競指標記由 `fcn_0043a155`（75762-75901）實現：座位 y = 0x50+0x78×seat；先畫 Panel#26 幀 `0x4e+角色` 剪影於 (590,y)（錨點扣除），`flag!=0` 時再畫 `fcn_0045663e(fb, framePtr, 0, 590, y)` 立繪（競拍者回合用 Panel#27+3ch，放棄用 Panel#28+3ch）；每次以 `fcn_00452808` 將舊/新矩形取並集後 `InvalidateRect`（經查是矩形並集，不是白框閃爍）。
  - M1.68 摘要「7×char」係誤讀；實際為 `27+3×char` / `28+3×char` / `29+3×char`，與現有 `3*ch` 公式一致，僅本次修正了「stt==0 一律用 Panel#27」的錯誤近似。
- 代碼（`src/app/main.cpp` 拍賣渲染段）：
  - 移除 `silDone`（第一行 stt==0 畫剪影）近似；改為 `activeBidder = game->auctionRunning() && game->auctionTurn()==i`：僅當前競拍者畫 Panel#26 剪影 `0x4e+ch` 於 (590,y) 並用 `27+3ch` 立繪；
  - 立繪資源 `res = (stt==7 || activeBidder) ? 27 : 28 + 3*ch` 第一幀（賣方 27、其他 28），對照原版 78450。
- 驗證：構建成功（`build/rich4.exe` 2026-12-20 03:01:07）；`--skip-setup --auto 1 --seed 12345 --sim 2 --auction 2002` 截圖 `build/shot_m186_auction.png`：賣方 Panel#27、當前競拍者 Panel#27+剪影、其他 Panel#28；smoke 結果見 `build/m186_smoke.log`（待補記）。
- 已知差異：原版 fcn_0043a155 的整段「每 tick 依座位表重繪剪影/立繪並只 Invalidate 髒矩形」仍為近似——現行引擎只依 `auctionTurn()` 重繪當前競拍者，未保存每座位獨立立繪資源幀與座位高亮狀態；得標者/放棄者使用 Panel#27/28 切換瞬間的動畫節奏未逐一複刻；無獨立自動測試（已有 auction 相關 smoke 用例不變）。


## 里程碑 1.87（2026-12-20）拍賣得標者小像慶祝動畫（rich4.asm WM_TIMER 76532-76800）

- 原版依據：`rich4.asm:76532-76800` 拍賣 WM_TIMER 在結果階段（`[0x48c4a6]` 計數非 0）對 `[0x48c4a8]` 座位（得標者）以資源 `[0x48c444]`（= Panel#29+3×角色，`78315-78321` 載入）循環播放其多幀立繪：先還原該座位區域背景（`fcn_0045643d` 幀 0 子矩形），再 `fcn_0045663e(fb, img, 幀, 590, y)` 繪幀；`edi=(tick % frame_count)`、0→frame_count、實際幀 `edi-1`，每拍（100ms）遞增，`tick>=0x3c`（60 拍≈6 秒）為止；流標（不進該分支）不播。
- 代碼（`src/app/main.cpp` 拍賣渲染段）：玩家行立繪資源在結果顯示期間（`!auctionRunning() && auctionResult()==1 && auctionWinner()==i`）改用 `29+3×角色`，幀序以 `SDL_GetTicks()/100 % 幀數` 循環（幀數由 `assets.frame()` 探測上限 16）；其餘維持 M1.86（`stt==7`/當前行 27+3ch，其他 28+3ch 幀 0）。流標或非得標者不套用。
- 驗證：構建成功（`build/rich4.exe` 2026-12-20 03:07:46）；`--skip-setup --humans 2 --seed 12345 --sim 90 --log 0 --auction 2002 --auction-click 405,421 --shot build/shot_m187_result.png`：`auction ... result=1 winner=3`，截圖確認結果畫面得標者（約翰喬）行使用 Panel#29 動畫資源；smoke 結果見 `build/m187_smoke.log`。
- 已知差異：原版 60 拍（約 6 秒）後才進 next state 結束拍賣，本引擎結果畫面仍沿用 1.8 秒／任意鍵關閉；得標者小像每 100ms 換幀以真實時間 `SDL_GetTicks()` 計（無頭截圖只取當幀）；`fcn_0043a155` 其餘座位表逐 tick 重繪與放棄者 28+3ch 瞬時切換節奏未逐一複刻。


## 里程碑 1.88（2026-12-20）拍賣成交後 6 秒慶祝階段（rich4.asm 76532-76800 WM_TIMER 計數 0x48c4a6）

- 原版依據：`rich4.asm:76532-76800` 結果階段以 `[0x48c4a6]` 計數（每拍 100ms）播放得標者立繪，`tick>=0x3c`（60 拍 ≈ 6 秒）後才進入狀態機語音（`loc_0043b412` 狀態 9：`#0135%d元成交`、`loc_0043b4d8` 狀態 10：`#0136+角色 恭喜X購得此地！`）；流標（`loc_0043b2cd`）不進此慶祝，直接狀態 11 顯示 `#0148`。
- 代碼（`src/game/board.h` / `src/game/board.cpp`）：新增 `double m_aucCeleb` 與 `auctionCelebrating()`；`auctionFinish` 成交時不再立即 `enqueueVoice(135)/(136+角色)`，改置 `m_aucCeleb = 6.0`；`Game::update` 在 `m_aucResult != 0` 時先遞減 `m_aucCeleb`，到期才排入 135 與 136+角色並顯示結果訊息/提示；流標維持立即 `enqueueVoice(148)`；`auctionDismiss`/`startAuction` 歸零 `m_aucCeleb`。`src/app/main.cpp`：慶祝期間不畫結果訊息（7430 行）與「點擊或按任意鍵繼續」（7466 行），無頭/鍵盤/滑鼠/拍賣點擊的關閉路徑在慶祝中忽略（`!game.auctionCelebrating()` 才 `auctionDismiss()`）；新增無頭輸出 `auction-celeb celebrating=%d`。
- 驗證：構建成功（`build/rich4.exe` 2026-12-20 03:13:46）；`--skip-setup --humans 2 --seed 12345 --sim N --log 0 --date 2026-12-19 --auction 2002 --auction-click 405,421 --shot ...`：N=90/120/400 → `result=1 winner=3` 且 `auction-celeb celebrating=1`（截圖 `build/shot_m188_120.png` 無結果文字/提示，得標者 Panel#29 動畫）；N=460 → `celebrating=0` 且出現成交訊息（`build/shot_m188_460.png`）；N=560 已關閉；regression 基線與 `--date 2026-12-19` 一致（`node=25 ... points=68`）；smoke `pass=91 fail=0`（`build/m188_smoke.log`，新增 `auction-celeb-start/end` 兩用例）。
- 未改/已知差異：慶祝結束後仍以 1.8 秒自動關閉（原版為語音狀態 9/10/11 依序播畢再由 `KillTimer` 關閉）；土地/設施所有權仍在 `auctionFinish` 即轉移（原版於狀態 11 結束才 `fcn_00401966(winner)`），故展示物在慶祝期間已換成新地主圖示；慶祝中點擊被忽略（原版可略過語音）；語音 135/136 在慶祝結束後才開始播放（原版狀態 9 即開始語音）。

## 里程碑 1.89（2026-12-20）拍賣成交結果語音分段（rich4.asm 76772-77352 狀態 9/10/11）

- 原版依據：`rich4.asm:77216-77352`（loc_0043b412 狀態 9、loc_0043b4d8 狀態 10、loc_0043b5b5 狀態 11）：慶祝 60 拍後、語音系統空閒（`fcn_0044ee18(0)` 非 0）時狀態 9 播語音 135「#0135%d元成交」並置說話狀態（`[0x48c4b0]=1`、幀 21、效果 0x475bba），同時轉狀態 10；語音結束後狀態 10 播語音 136+角色「#0136+角色 恭喜X購得此地！」並清說話狀態（回幀 25），轉狀態 11；語音結束後狀態 11 播 UI 音、`KillTimer`、`fcn_00401966(winner)` 結束拍賣。
- 代碼（`src/game/board.h` / `src/game/board.cpp`）：新增 `int m_aucStage`（0 無 / 1 成交語音 / 2 恭喜語音）與 `auctionResultStage()`；`auctionFinish` 成交時不再設定成交訊息與 135/136 語音，僅置 `m_aucCeleb=6.0`；`Game::update`：慶祝結束 → 排入 135、`m_aucMessage` 設「%d元成交」、stage=1；每段以 2.4 秒（近似原版語音時長）計時：stage 1 → 排入 136+角色、`m_aucMessage` 改「恭喜X購得此地！」、stage=2；stage 2 或流拍（維持 1.8 秒）計時到即 `auctionDismiss()`；`startAuction`/`auctionDismiss` 歸零 `m_aucStage`。`src/app/main.cpp` 新增無頭輸出 `auction-result stage=%d`。
- 驗證：構建成功（`build/rich4.exe` 2026-12-20 03:20:49）；`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --sim N --log 0 --auction 2002 --auction-click 405,421 --shot ...`：N=90 → `celebrating=1 stage=0`；N=450/460/560 → `celebrating=0 stage=1`（`build/shot_m189_460.png` 顯示「3000元成交」）；N=600/700 → `stage=2`（`build/shot_m189_600.png` 顯示「恭喜錢夫人購得此地！」）；N=740 已關閉；smoke 結果見 `build/m189_smoke.log`。
- 未改/已知差異：語音時長：M1.91 起互動循環於 2.4 秒已到但語音仍播時凍結推進（等待 = max(語音長, 2.4s)，近似原版輪詢 `fcn_0044ee18`）；無頭/靜音仍按固定 2.4 秒；狀態 9/10 的幀 21/25 與說話狀態由既有 M1.84/M1.85 機制處理；M1.92 起所有權/現金移交延到結果語音結束後的 `auctionDismiss`（原版狀態 11 `fcn_00401966`）；M1.90 起結果語音階段點擊/按鍵可跳過（慶祝 60 拍仍不可跳過）。

## 里程碑 1.90（2026-12-20）拍賣互動左鍵出價修復與成交結果語音點擊/按鍵跳過（rich4.asm WM_0x201/WM_0x407、12-audio §3.1 fcn_004544f6）

- 原版依據：`12-audio.md:203` fcn_004544f6 等語音期間左鍵/右鍵/按鍵停語音並結束等待；拍賣狀態 9/10（M1.89）在 fcn_0044ee18(0) 空閒時推進；原版按鈕 WM_0x201 按下記錄、WM_0x202 鬆開執行（M1.69 說明）。
- 修復（`src/app/main.cpp`）：M1.69 的「左鍵按下記錄 gAuctionBtnDown」原誤放進左鍵鬆開分支（前面 `if (game.auctionOpen())` 提前 continue 後成為死代碼），導致互動左鍵出價/棄權/放棄實際不生效；移入 MOUSEBUTTONDOWN 左鍵的 `game.auctionOpen()` 分支（進行中記按鈕、非進行中跳語音/關閉），並刪除鬆開分支中的重複塊。
- 新增 `Game::auctionSkipResultSpeech()`（`src/game/board.h` / `src/game/board.cpp`）：結果語音階段 stage 1 → 立即 stage 2（排入 136+角色、消息「恭喜X購得此地！」、m_aucTimer=0）；stage 2 → 立即 `auctionDismiss()`；慶祝（celebrating）與流拍返回 false。鍵盤（11079）、左鍵按下（11658）、右鍵（12777）、無頭 auction-click（8935）在 !running&&!celebrating 時先調用 skip。
- 新增測試鉤子 `--auction-skip-tick <tick>`（可重複，於 sim loop 指定 tick 調用 skip 並輸出 `auction-skip tick=%d ok=%d open=%d stage=%d`）。
- 驗證：構建 exit=0（`build/rich4.exe` 2026-12-20 03:34:05）；`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --sim 461 --log 0 --auction 2002 --auction-click 405,421 --auction-skip-tick 460` → `auction-skip tick=460 ok=1 open=1 stage=2`；`--sim 531 ... --auction-skip-tick 460 --auction-skip-tick 530` → `auction-skip tick=530 ok=1 open=0 stage=0`；regression `--date 2026-12-19 --seed 12345 --sim 2500` 基線一致（node=25 ref=0 cash=60000 deposit=90000 points=68 dir=0）；smoke 見 `build/m190_smoke.log`。
- 已知差異：跳過路徑由點擊/按鍵立即推進（原版經事件停語音 + 下一輪 fcn_0044ee18(0) 推進，約延遲一幀）；慶祝 60 拍仍不可跳過；語音段落仍固定 2.4 秒計時。

## 里程碑 1.91（2026-12-20）拍賣結果語音等待：語音長度與 2.4 秒取最大值（12-audio §3.1 fcn_004544f6 / fcn_0044ee18）

- 原版依據：拍賣成交結果語音階段（M1.89 狀態 9/10）每拍輪詢 fcn_0044ee18(0)，語音仍播時不推進；原版等待時間 = max(語音 WAV 長度, 2.4 秒訊息計時)。
- 改動（src/game/board.h）：新增 double auctionResultElapsed() const { return m_aucTimer; }（M1.91 註釋），供互動循環查詢當前結果階段已計時秒數。
- 改動（src/app/main.cpp）：互動主循環 game.update（if (!saveUiOpen && ...) 內）改為計算本幀 dt：當 game.auctionOpen() && !game.auctionRunning() && !game.auctionCelebrating() && game.auctionResultStage() >= 1 && audio.voiceBusy() && game.auctionResultElapsed() >= 2.4 時 gdt = 0.0，其餘 gdt = 1.0/60.0，再 game.update(gdt)。效果：語音比 2.4 秒長時，階段在 2.4 秒處凍結等待語音播完；語音較短時仍在 2.4 秒推進；無頭/靜音（voiceBusy=false）路徑不變。
- 構建：ash scripts/build.sh exit=0（首次 patch 誤中無頭循環 main.cpp:9406 audio 未声明，回退後改到互動循環 13189-13191）；uild/rich4.exe 2026-12-20 03:39:19，4359533 字節。
- 驗證：regression --skip-setup --auto 1 --seed 12345 --sim 2500 --date 2026-12-19 --log 0 --shot build/shot_m191_reg.png → p0 char=4 node=25 ref=0 cash=60000 deposit=90000 points=68 dir=0（與基線一致）；--sim 461 --auction 2002 --auction-click 405,421 --auction-skip-tick 460 → auction-skip tick=460 ok=1 open=1 stage=2；--sim 531 ... skip 460/530 → auction-skip tick=530 ok=1 open=0 stage=0；SAVE0=... bash scripts/smoke.sh → smoke: pass=95 fail=0（uild/m191_smoke.log）。
- 已知差異：語音階段等待為 max(語音長, 2.4s)；M1.90 起結果語音階段點擊/按鍵可跳過；慶祝 60 拍仍不可跳過。
## 里程碑 1.92（2026-12-20）拍賣成交所有權/現金移交延到結果語音結束後（原版狀態 11 fcn_00401966）

- 原版依據：拍賣成交後狀態 9（135 成交語音）、狀態 10（136+角色 恭喜語音）、狀態 11（loc_0043b5b5：fcn_00402460(0)、KillTimer、fcn_00401966(winner)）才移交地產與現金；此前 60 拍慶祝與兩段語音期間地塊仍屬原主、得標者現金未扣。
- 改動（src/game/board.h / src/game/board.cpp）：新增 m_aucPendingTransfer/m_aucPendingWinner/m_aucPendingPrice 與 auctionTransferPending()；auctionFinish 成交時只記錄待移交（土地/設施 owner、expire、	ransfer(winner, seller, price, 0) 全部延後）；新增 applyAuctionTransfer() 並在 auctionDismiss() 最前調用（涵蓋正常結束、結果語音跳過 stage 2、中途關閉等所有關閉路徑）；startAuction 重置待移交欄位。
- 無頭輸出（src/app/main.cpp）：拍賣開啟時新增 auction-transfer pending=%d winnerCash=%lld。
- 驗證：構建 exit=0（uild/rich4.exe 2026-12-20 03:48:00，4360196 字節）；--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --sim 600 --log 0 --auction 2002 --auction-click 405,421 → auction-transfer pending=1 winnerCash=90000（uild/shot_m192_600.png：地塊圖仍為原「售」、錢夫人 90,000 元未扣）；--sim 740 → p2 ... cash=87000（競拍結束後扣款完成）；SAVE0=... bash scripts/smoke.sh → smoke: pass=97 fail=0（uild/m192_smoke.log，新增 auction-transfer-wait / auction-transfer-done 用例）。
- 已知差異：原版 fcn_00401966 內部細節未逐行核對；拍賣中存檔不支援（既有）；流拍（result=2）不轉移（不變）。
## 里程碑 1.93（2026-12-20）拍賣得標者慶祝立繪改由引擎 100ms 拍計驅動（原版 rich4.asm 76538-76665 WM_TIMER）

- 原版依據：慶祝 60 拍（rich4.asm 76532-76775 WM_TIMER）以 [0x48c4a4]>>16 拍計數；每拍取 ebx=([0x48c4a4]>>16)−1：ebx==0 重畫 Panel#27+3×角色 幀 0；ebx 1..59 以 edi=(ebx % n，餘 0 取 n) 取 Panel#29+3×角色 幀 edi−1；ebx≥60（0x3c）清 [0x48c4a6] 結束。
- 改動（src/game/board.h / src/game/board.cpp）：新增 int auctionCelebTicks() const（m_aucCeleb 由 6.0 遞減，elapsed=6.0−m_aucCeleb，t=floor(elapsed/0.1+1e-6)，clamp 0..59；非慶祝回 -1）。
- 改動（src/app/main.cpp）：得標者行慶祝立繪 res/fi 改由 auctionCelebTicks() 決定：ticks==0 → Panel#27+3×角色 幀 0，ticks≥1 → Panel#29+3×角色 fi=(ticks−1)%n（n 最多 16 幀探測）；無頭新增 `auction-celeb-tick ticks=%d`。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 03:55:29）。
- 驗證：--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --log 0 --sim N --shot build/shot_m193_N.png --auction 2002 --auction-click 405,421：sim 90 ticks=5、95→6、100→7、120→10、200→24、400→57、450→−1；截圖 sim 120/126 像素差 187 px（bbox 575,164-608,182，得標者動畫幀變化）；SAVE0=... bash scripts/smoke.sh → smoke: pass=98 fail=0（build/m193_smoke.log，新增 auction-celeb-tick 用例）。
- 已知差異：僅得標者立繪幀序改引擎驅動；fcn_0043a155 每 tick 座位表重繪、放棄者立繪瞬換等仍近似（M1.87/M1.88 既有）；拍賣逐拍節拍以固定 1/60 模擬步進換算，非真實 WM_TIMER。
## 里程碑 1.94（2026-12-20）競拍出價氣泡期間出價者立繪暫隱（原版 rich4.asm WM_TIMER 76238-76242 fcn_0043a155）

- 原版依據：出價語音首拍（step==1 且 type==0）呼叫 `fcn_0043a155(hwnd, seat, image=0, flag=0)` —— 以 Panel#26 幀 0 還原該座位剪影區域（fcn_0043a155 75816-75836 分支），出價期間立繪被擦除；PASS/放棄不走該分支（76007-76027 只設狀態與語音），立繪保留。
- 改動（src/app/main.cpp 拍賣玩家行渲染）：新增 `bidSpeechErase = auctionSpeech() == 1 && auctionSpeechSlot() == i`，在出價氣泡（speech=1）期間跳過該玩家的剪影與立繪繪製；PASS/放棄（speech=2/3）照舊繪製。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:00:34）。
- 驗證：`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --sim 2 --log 0 --auction 2002 --auction-click 405,181 --shot build/shot_m194_bid.png` → `auction-speech sp=1 slot=1 price=2600`；截圖確認出價者（第 1 行）氣泡 2600元 且立繪已隱藏；`--auction-click 405,133` → `auction-speech sp=2 slot=1 price=0`，截圖確認 PASS 行仍顯示立繪。
- 已知差異：原版僅在 step==1 擦剪影區域、後續 step 不重畫；本引擎在整個 1 秒氣泡期間隱藏立繪（近似）；原版 fcn_0043a155 每拍座位表重繪與放棄者立繪瞬換仍未逐位元複刻。
## 里程碑 1.95（2026-12-20）拍賣結果慶祝與結果語音並行時序（原版 rich4.asm fcn_0043a2dd WM_TIMER 76532-76775 / 77188 / 77342-77352 / fcn_0044ee18）

- 原版依據：結果確定當拍 `or byte [0x48c4a6],1` 並設 [0x48c4ac]=9（77188），此後每 100ms 拍先跑頂部慶祝立繪計數（76532-76775：ebx=拍−1，Panel#27+3×角色/Panel#29+3×角色），再 `fcn_0044ee18(0)` 輪詢訊息空閒才分派狀態 9→10→11；狀態 9（loc_0043b412）顯示「%d元成交」與 voice 135，狀態 10（loc_0043b4d8）顯示「恭喜X購得此地！」與 voice 136+角色，狀態 11（loc_0043b5b5，77342-77352）立即 KillTimer 並移交（fcn_00401966）。故 6 秒慶祝立繪與兩段結果訊息/語音並行，狀態 11（約 0.1+2×2.4 秒）即關閉拍賣（慶祝未完亦被關閉）。
- 改動（src/game/board.cpp）：
  - Game::update 拍賣段：移除「先 m_aucCeleb 倒數 6s→stage1」串行分支；m_aucCeleb 改為每幀獨立遞減；result==1 改狀態機：stage0（結果確定後約 0.1s 的下一拍）→stage1（pushSfx(29) 落槌、enqueueVoice(135)、訊息「%d元成交」）；stage1 2.4s→stage2（enqueueVoice(136+角色)、訊息「恭喜X購得此地！」）；stage2 2.4s→auctionDismiss()（applyAuctionTransfer 移交）；流拍維持 1.8s 關閉但設 m_aucStage=1。
  - Game::auctionFinish：移除立即 pushSfx(29)；result==1 清空 m_aucMessage、設 m_aucCeleb=6.0、m_aucStage=0；流拍設 m_aucStage=1 使訊息/提示顯示。
  - Game::auctionSkipResultSpeech：移除 `m_aucCeleb > 0` 限制（慶祝期間也可跳過結果語音：stage1→2、stage2→dismiss）。
- 改動（src/app/main.cpp）：結果訊息顯示條件改 `!auctionRunning() && auctionResultStage() >= 1 && !auctionMessage().empty()`；提示「點擊或按任意鍵繼續」條件改 `auctionResultStage() >= 1`；鍵盤/左鍵按下/右鍵/滾輪 4 處改 `if (!auctionSkipResultSpeech() && !auctionCelebrating()) auctionDismiss();`；幀凍結（M1.91 語音等待）條件移除 `!auctionCelebrating()`，僅 `!auctionRunning() && auctionResultStage() >= 1 && audio.voiceBusy() && auctionResultElapsed() >= 2.4`。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:10:30，4361290 字节）。
- 驗證：`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --log 0 --auction 2002 --auction-click 405,421 --sim N`：sim 95/110/120/130 → `auction-celeb celebrating=1` + `auction-result stage=1`；sim 240/250/300 → `celebrating=1` + `stage=2`；sim 400/450/600 → 拍賣已關閉（p2 cash 87000、pending 移交完成）；sim 110/120 ticks=9/10；auction-skip tick120 → ok=1 open=1 stage=2，tick120+170 → 第二條 ok=1 open=0 stage=0。截圖 shot_m195_stage1.png（stage1「3000元成交」訊息+提示，得標列慶祝中）、shot_m195_stage2.png（「恭喜錢夫人購得此地！」+提示）。scripts/smoke.sh 時間期望更新（speech1 sim120、speech2 sim300、skip tick 120/170、transfer-wait sim200、刪除 auction-celeb-end 用例、新增 auction-parallel-celeb-stage1）→ `smoke: pass=98 fail=0`（build/m195_smoke.log）。
- 已知差異：M1.96 起每段結果語音等待 2.0s（原版 fcn_0044ee18 0x7d0 逾時；M1.91 語音凍結使互動等待=max(語音長,2.0s)）；慶祝立繪以 1/60s 模擬拍換算而非真實 WM_TIMER；狀態 9/10 的拍賣師整身立繪幀 21/25 與 speaking 狀態切換（M1.97 起依結果階段：stage1 說話幀 21、其餘幀 25）已接線；禮儀小姐幀 17 恆常繪製；fcn_0043a155 每 tick 座位表重繪（放棄/成交者立繪瞬換）仍近似。

## 里程碑 1.96（2026-12-20）拍賣結果訊息/語音逾時改為原版 2.0 秒（rich4.asm fcn_0044ee18:103768-103804）

- 原版依據：狀態 9/10（成交/恭喜）呼叫 `fcn_0044ecb6` 顯示訊息並記錄 `timeGetTime`（0x4762c4），其後每 100ms 拍由 `fcn_0044ee18(0)` 檢查：訊息顯示超過 `0x7d0`=2000ms 即關閉並回傳完成；語音仍在播放時（`[0x49715b]!=0`）改以 `fcn_004544b9` 更新時間戳等待語音。現行引擎固定等待 2.4s 比原版超時長 400ms。
- 改動（src/game/board.cpp）：結果語音計時 stage1→stage2 與 stage2→dismiss 的 `>= 2.4` 改為 `>= 2.0`（加 M1.96 註釋；流拍 1.8s 不變）。
- 改動（src/app/main.cpp）：互動主循環語音凍結幀條件 `auctionResultElapsed() >= 2.4` 改 `>= 2.0`（audio 仍播時仍凍結等語音，見 M1.91）；其餘不變。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:16:05）。
- 驗證：`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --log 0 --auction 2002 --auction-click 405,421 --sim N`：sim 95/120 → celebrating=1 stage=1；sim 200/215/240/300 → stage=2；sim 320/340/460 → 已關閉；smoke 98/0（build/m196_smoke.log，含 auction-parallel-celeb-stage1）。
- 已知差異：語音長於 2.0s 時等待 = 語音長（M1.91 互動凍結）或音效末端（無頭）；原版 fcn_0044ee18 每 100ms 拍輪詢，訊息關閉時刻與拍對齊；此處沿用 1/60s 逐幀計時。

## 里程碑 1.97（2026-12-20）拍賣師說話狀態改由結果階段驅動（原版 rich4.asm 77270 / 77327 / 75952）

- 原版依據：`[0x48c4b0]` 僅在開局清 0（75952）、狀態 9（loc_0043b412，77270）設 1、狀態 10（loc_0043b4d8，77327）設 0；狀態 9 畫拍賣師幀 21@(124,27)+禮儀小姐幀 17@(67,63)，狀態 10 及其他畫幀 25@(123,24)+17；狀態 11（loc_0043b5b5）清理。臉部補丁動畫的條件是訊息顯示中 `[0x4762c4]`（`fcn_0044ecb6` 設定、`fcn_0044ee18` 每拍輪詢，逾時 2.0s）。
- 改動（src/app/main.cpp）：
  - 新增 `auctionSpeakingNow(game)`（`auctionOpen && !auctionRunning && auctionResult()==1 && auctionResultStage()==1`）與 `auctionSpeechActiveNow(game)`（`auctionSpeechTimer()>0 || (auctionOpen && !auctionRunning && auctionResultStage()>=1)`）；刪除全域 `gAuctionSpeaking`（原 M1.85 依 #0135 語音播放狀態）。
  - 渲染拍賣師幀 21 的條件改為 `gAuctionSpeakForced || auctionSpeakingNow(*game)`，其餘畫幀 25。
  - 臉部補丁 advance（無頭與互動循環）改用上述述詞，結果訊息顯示期間（stage>=1）也啟動補丁動畫（對應 `[0x4762c4]` 由 `fcn_0044ecb6` 設定）。
  - 互動語音消費移除 `gAuctionSpeaking = (qv == 135)` 與 `if (gAuctionSpeaking && !audio.voiceBusy())` 重置。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:24:04，4361322 字节）。
- 驗證：`--skip-setup --humans 2 --seed 12345 --date 2026-12-19 --log 0 --auction 2002 --auction-click 405,421 --sim N`：sim 60 → stage0 speaking=0；sim 120 → stage1 speaking=1 face=4；sim 220/300 → stage2 speaking=0；sim 400 已關閉。截圖 build/shot_m197_120.png（幀 21 說話姿態＋「3000元成交」訊息）。smoke.sh 新增 auction-speaking-stage1/-stage2。
- 已知差異：慶祝計數仍以 1/60s 模擬換算 100ms 拍而非 WM_TIMER；臉部補丁 rng 以固定種子 1 近似原版執行期序列；`speechActive` 以模擬時間 2.0s 窗口近似 `[0x4762c4]` 的 timeGetTime 輪詢。

## 里程碑 1.98（2026-12-20）存/讀檔面板改為左鍵按下即選定/執行（rich4_ui_save_load.asm fcn_0040363a / fcn_004039c2）

- 原版依据：讀檔窗口 `loc_004038eb`（WM_LBUTTONDOWN 0x201/0x203）：hover 行有效（x∈129..577、y∈24..456、row=(y−24)/72）且該格有存档 → 播 UI[2] (`ref_0048232a`)、`fcn_00402460(0)`、`Post_0402_Message(row)` 即時處理，不等待左鍵鬆開；存檔窗口 `fcn_004039c2` 同構（x∈129..577、y∈57..417、row=(y−57)/72+1，1..5 槽）。WM_MOUSEMOVE 行變更播 UI[0]（已於 M1.54 實作），WM_RBUTTONUP 播 UI[3] (`ref_00482332`) 關閉（已實作）。
- 改動（src/app/main.cpp）：把 `saveUiOpen` 的讀檔/存檔處理從 SDL_MOUSEBUTTONUP 分支整体移至 SDL_MOUSEBUTTONDOWN 左鍵分支（含 loadFromFile 失敗時回退原版存档 loadOriginalSave、成功後清除 titleActive/重置空降/刷新玩家幀/相機跟隨等後處理；存檔分支 saveToFile + 刷新存檔清單）；鬆開分支只吞掉事件並設 `noDismissUntil=now+150`。
- 無效格/範圍外座標按下不動作（與原版一致）；失敗仍播 uiSfx(3) 錯誤音。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:34:05，4361322 bytes）。
- 驗證：行為變更僅在互動事件迴圈（無頭 hooks `--save-ui/--save-ui-slot` 直接呼叫 UI 邏輯，不經此分支）；已編譯通過與人工代碼核對。smoke 沿用既有 100 條（M1.97 pass=100 fail=0）。
- 已知差異：左鍵按下執行後，原版鼠標鬆開事件落到主視窗但此時視窗已關閉；本引擎鬆開事件由 M1.99 的 saveUiPressConsumed 旗標吞掉；讀檔失敗音效沿用 uiSfx(3)（原版失敗回傳分支未逐行核對音效）。

## 里程碑 1.99（2026-12-20）存/讀檔左鍵按下執行後吞掉對應鬆開事件（rich4_ui_save_load.asm fcn_0040363a / fcn_004039c2）

- 改動（src/app/main.cpp）：
  - 新增局部狀態 `bool saveUiPressConsumed = false;`（位於 `bool saveUiOpen = (saveUiMode != 0);` 之後）。
  - 左鍵按下分支 `if (saveUiOpen)` 處理完讀檔/存檔後設置 `saveUiPressConsumed = true;`。
  - 左鍵鬆開分支開頭（`mouseDown = false;` 之後）檢查 `saveUiPressConsumed`：若為真則清零、設 `noDismissUntil = SDL_GetTicks() + 150;` 並 `continue;`，吞掉該鬆開事件，避免在視窗已關閉後落入主介面/棋盤的鬆開處理（原版鬆開落到已關閉視窗所在的主視窗，不應觸發任何 UI）。
- 構建：bash scripts/build.sh exit=0（build/rich4.exe 2026-12-20 04:38:00，4361322 bytes，SHA256 24E166…7F1A2）。
- 驗證：smoke 全套 pass=100 fail=0（build/m199_smoke.log）；互動鬆開路徑仍不經無頭 smoke 覆蓋，代碼逐行核對。
- 已知差異：若左鍵按下後未鬆開即右鍵關閉窗口並再鬆開左鍵，旗標仍會被下一次左鍵鬆開清除，屬邊緣情形；存/讀檔失敗音效沿用 uiSfx(3)。

## 里程碑 2.00（2026-12-20）存/讀檔按下吞事件旗標的關閉清理（rich4_ui_save_load.asm fcn_0040363a / fcn_004039c2）

**目标**：M1.98/M1.99 把存/讀檔改成左键按下即执行并吞掉对应松开事件；若面板在左键松开前被其他方式关闭（Esc、右键），残留的 `saveUiPressConsumed` 会把之后游戏内的一次普通左键松开错误吞掉。本里程碑补上旗标清理。

**实现**（`src/app/main.cpp`）：
- 左键 `SDL_MOUSEBUTTONDOWN` 主分支开头：`if (!saveUiOpen) saveUiPressConsumed = false;`——任何新按下若存/讀檔面板未打开，先清残留旗标。
- 存/讀檔面板 Esc 关闭处（`saveUiOpen = false;`）与右键关闭处各加 `saveUiPressConsumed = false;`。

**验证**：
- `scripts/build.sh` 构建通过（`build/rich4.exe` 2026-12-20 04:47:12，4361322 字节）。
- `scripts/smoke.sh`（含 SAVE0 原版存档）通过：pass=100 fail=0。
- 边缘场景（交互面板内按下后 Esc/右键关闭）无头钩子无法模拟，仅代码审查与构建/smoke 验证。


## 里程碑 2.01（2026-12-20）說明窗口按原版幀與互動重做（rich4_ui_help.asm 620-1200 / 0x476254；Help.mkf 資源 0 幀 1..11）

**目标**：M0.42 的說明窗口為自繪色條、11 行子題、15 行正文；本里程碑改用原版 Help 面板幀、8 行×34px 子題、每頁 13 行、行首 '\@' 分頁、六矩形命中與按下/鬆開/懸停互動。

**实现**（`src/app/main.cpp`）：
- `HelpUiState` 增 `hoverHit`、`pressHit`、`pageStarts`；`kHelpSubRows=8`、`kHelpTextRows=13`。
- `helpUiLoadText`：行首 '\@' 記為分頁（不顯示），`pageStarts` 記頁首行索引；`helpTextPageCount` 用 `pageStarts.size()`。
- `renderHelpUi`：Help 資源 0 幀 1 章節高亮 (winX+26, winY+58+36i)、幀 2/3 子題底 (winX+108, winY+78+34r)、幀 4/5（按壓 6/7）上下捲箭頭 (winX+170, winY+43/59) 僅 count>8、幀 8/9（按壓 10/11）翻頁箭頭 (winX+322/343, winY+48) 僅 pages>1；字級/座標：章節名 12px 居中 (winX+59, winY+73+36i)、中欄章節標題 12px (winX+140, winY+57)、子題名與右欄題頭 15px 居中 (winX+150, winY+94+34r)/(winX+270, winY+63)、正文 12px 左對齊 (winX+232, winY+90+18r)，色 0x101010；移除 ▲▼ 與頁碼文字。
- `helpHitAt` 六矩形表 {22,38,91,361},{104,78,196,361},{170,43,192,58},{170,59,192,74},{322,48,345,80},{343,48,366,80}；`helpUiClick` 章節/子題按下即選、箭頭/翻頁僅記 pressHit；`helpUiMouseUp` 鬆開執行上下捲 8 行（同步調整 subScroll/sub）或翻頁；`helpUiHover` 懸停新命中播 UI[0]；主迴圈左鍵命中才播 UI[1]、鬆開呼叫 helpUiMouseUp、運動更新 hover。
- 測試鉤子 `--help-click X,Y`（按下+鬆開並印狀態）、`--help-press X,Y`（只按下）；無頭 help-ui 印 `help-ui chapter=.. sub=.. subScroll=.. page=.. pages=..`。

**验证**：
- `scripts/build.sh` exit=0（build/rich4.exe 2026-12-20 05:14:07，4363485 字节）。
- 截图：shot_m201_help.png（單頁無翻頁箭頭/原版幀）、shot_m201_help6.png（30 子題顯示捲動箭頭）、shot_m201_pg0.png / shot_m201_pg1.png（'\@' 分頁，第 1 頁續文）、shot_m201_pgpress.png。
- 無頭互動：選章 179,185→chapter=2；子題 270,168→sub=1；下捲 300,107→sub=8 subScroll=8，再上捲 300,91→sub=0 subScroll=0；翻頁 470,100→page=1、450,100→page=0；chapter 1 sub 0 pages=3。
- smoke.sh 新增 7 例（help-ui-pages/chapter-click/sub-click/scroll-down/scroll-up/page-next/page-prev）後 pass=107 fail=0。

**已知差异**：子題/正文行數按原版 8 行/13 行；懸停音效已由 M2.06 移除（原版回調無 WM_MOUSEMOVE 分支）；滾輪已由 M2.07 移除（原版回調無 WM_MOUSEWHEEL）；翻頁箭頭僅 pages>1 顯示；按壓態只在 --help-press 或互動按住時顯示。
## 里程碑 2.02（2026-12-20）樂透開獎收尾台詞 #0035/#0036（rich4.asm 63870-63918 / 0x475628,0x47562c）

**目标**：原版樂透開獎在得獎/流標結果畫面之後，於 state 8→9→10 先 `fcn_0044ec30` 配置 Panel#15 幀 22 氣泡 (300,47) 與文字偏移 −10，再依序顯示「希望下次得獎者就是您！」（#0035）與「行動要快喔！」（#0036）；本引擎先前在最終階段結束即關閉視窗，缺少這兩段收尾語音與台詞。

**实现**：
- `src/game/board.cpp` `Game::advanceLotteryDraw`：既有結尾後新增兩個收尾階段（中獎路徑 stage 7/8、流標路徑 stage 6/7），各 120 tick（原版訊息等待 fcn_0044ee18 2000ms 近似）；進入時 `enqueueVoice(35)` / `enqueueVoice(36)`；`Game::debugLottery` 上限放寬為 8（中獎）/7（流標）。
- `src/app/main.cpp` `renderLotteryDraw`：收尾階段最上層畫 Panel#15 幀 22 於 (300,47)，16px 0x101010 文字中心 (383,107)（原版 −10 偏移）；#0035 三行「希望下次／得獎者就／是您！」、#0036 單行「行動要快喔！」。
- `--lottery-draw <stage>` 範圍更新為 0..8（usage 同步）。

**验证**：
- `scripts/build.sh` exit=0（build/rich4.exe 2026-12-20 05:34:05，4363997 字节）。
- 流標路徑（`--ticket 0:7 --lottery-draw 6/7`）截圖 shot_m202_6/7.png：第 6 階「希望下次得獎者就是您！」三行、第 7 階「行動要快喔！」。
- 中獎路徑（11 張票 `--ticket 0:1..0:11 --lottery-draw 7/8`）截圖 shot_m202_w7/w8.png：第 7 階 #0035、第 8 階 #0036；彩帶/爆炸保留在氣泡下。
- 全套 `smoke.sh` → `smoke: pass=107 fail=0`（build/m202_smoke.log）。

**已知差异**：收尾每段固定 120 tick（2s）近似原版 fcn_0044ee18 的 max(2s, 語音長) 等待，未檢查語音是否播完；中段動畫時序沿用既有近似。
## 里程碑 2.03（2026-12-20）新游戏设置自动补位 UI[2] 提示音（rich4_new_game.asm:3257-3271）

**目标**：原版新游戏设置按 OK 后进入自动补位阶段，每放入一个电脑角色时在 WM_TIMER 判定 `0x48a421==0x168` 且该槽位尚未被占（`byte[0x4990ef+slot]==0`）→ 播放 UI[2]（`ref_0048232a`，rich4_new_game.asm:3269-3271）。本引擎 `setupAutoFillTick` 只改状态、无提示音。

**实现**：
- `src/app/main.cpp` 自动补位循环：先记录 `beforeChosen = ngUi.numChosen`，`setupAutoFillTick` 返回后若 `ngUi.numChosen != beforeChosen` 则 `uiSfx(2)`；补位完成进入过渡的逻辑不变。

**验证**：
- `scripts/build.sh` exit=0（build/rich4.exe 2026-12-20 05:43:29）。
- 全套 `smoke.sh` → `smoke: pass=107 fail=0`。
- 该音效仅交互模式可闻（无头 `--setup-auto` 走静音路径），以代码审阅 + 构建 + 回归 smoke 验证。

**已知差异**：自动补位节奏沿用 M1.27 的每 11 个 100ms tick 动作一次近似；UI[2] 只在新增角色时播一次（原版在计时器分支内，本引擎等价）。
## 里程碑 2.04（2026-12-20）新游戏设置 Effect#5 时机改为过渡计时器启动时（rich4.asm:6583-6618 / 12-audio §6）

**目标**：按原版，Effect#5（新游戏开始音）不是在「进入游戏后」播放，而是在新游戏设置窗口 WM_TIMER 里 `KillTimer` + `SetTimer(50ms)`、`state=2` 之后立刻播放（`push ref_0046ccd0` → `loc_004054cb`，表 `0x46ccd0`={5}）。

**代码**（`src/app/main.cpp`）：
- 交互主循环自动补位完成处：`setupStartTransition(ngUi)` 之后新增 `uiSfx(5)`（过渡计时器启动时）。
- `finishSetupTransition` 中删除原 `audio.playSfx(5)`（不再在真正开局时播放）。

**验证**：`bash scripts/build.sh` exit=0（`build/rich4.exe` 2026-12-20 05:50:19）；`smoke.sh` 全套 pass=107 fail=0；无头路径静音，属于交互可听差异，以代码 + 构建 + 回归验证。

**已知差异**：过渡中点击可提前结束过渡（原版 `loc_00405f6a` 支持），此路径下 Effect#5 已在过渡启动时播过，与现在一致。

## 里程碑 2.05（2026-12-20）樂透開獎收尾語音等待改為 max(2.0 秒,語音長)（rich4.asm 63870-63918 / fcn_0044ee18）

**目标**：原版樂透開獎收尾台詞（#0035「希望下次得獎者就是您！」、#0036「行動要快喔！」）以 fcn_0044ee18 等待訊息窗閒置：2.0 秒訊息計時與語音長度取最大值；本引擎先前 M2.02 每段固定 120 tick（2s），語音較長時會提前切換/關閉。

**实现**：
- src/app/main.cpp 互動主循環 gdt 語音凍結（既有 M1.91/M1.96 拍賣結果邏輯旁）：當 game.lotteryDrawActive()、目前 stage ≥ 收尾第一段（中獎路徑 7、流標路徑 6）、ld.stageFrame >= 120（2.0 秒）且 audio.voiceBusy() 時令 gdt = 0.0，即凍結開獎階段計時等待語音播完；語音較短/靜音/無頭路徑不變。
- 未改動 src/game/board.cpp 階段時長表（收尾維持 120 tick）；等待延長只在互動模式有聲時生效。

**验证**：
- scripts/build.sh exit=0（build/rich4.exe 2026-12-20 05:54:50，4364197 字節）。
- 全套 smoke.sh → smoke: pass=107 fail=0（build/m205_smoke.log；無頭路徑 timing 不變）。
- 已知差異：語音等待僅對收尾兩段（35/36）作用；中段動畫時序仍沿用既有近似；無頭/靜音模式仍固定 2s。

## 里程碑 2.06（2026-12-20）說明窗口移除原版不存在的懸停音效（rich4_ui_help.asm 690-1170）

**目标**：原版說明窗口回調（
ich4_ui_help.asm 620-1200）只處理點擊/右鍵/鍵盤，無 WM_MOUSEMOVE 分支與懸停音效；M2.01 曾以「懸停音效補 UI[0]」近似，與原版不符。

**实现**：
- src/app/main.cpp helpUiHover(lx, ly, h) 不再接受 Audio*，改為只更新 h.hoverHit = helpHitAt(lx, ly)；移除命中六矩形時的 audio->playSfx(0)。呼叫點（互動循環）同步改為 helpUiHover(lx, ly, helpUi);。
- 保留原版點擊/按下語義：左鍵按下僅在命中六矩形時播 UI[1]（rich4_ui_help.asm:770-775）、右鍵關閉播 UI[3]（706-712）、翻頁/捲動按壓幀（6/7/10/11）。

**验证**：
- scripts/build.sh exit=0（build/rich4.exe 2026-12-20 05:59:38）。
- 全套 smoke.sh → smoke: pass=107 fail=0（build/m206_smoke.log）。

**已知差异**：滾輪快速捲動仍保留（原版未實測）；翻頁箭頭僅 pages>1 顯示。

## 里程碑 2.07（2026-12-20）說明窗口移除原版不存在的滾輪捲動（rich4_ui_help.asm）

**目标**：原版說明窗口回調（rich4_ui_help.asm）無 WM_MOUSEWHEEL 分支；本引擎先前保留滾輪快速捲動（M2.01 已知差異），與原版不符。

**实现**：
- src/app/main.cpp 刪除 helpUiWheel；互動輪詢 SDL_MOUSEWHEEL 當 helpUi.open 時改為忽略（不捲動、也不穿透縮放地圖）。
- 仍保留原版點擊/按鍵/按壓幀語義（六矩形命中、左鍵 UI[1]、右鍵 UI[3]、翻頁/捲動按壓幀 6/7/10/11）。

**验证**：
- scripts/build.sh exit=0（build/rich4.exe 2026-12-20 06:04:21）。
- 全套 smoke.sh → smoke: pass=107 fail=0（build/m207_smoke.log）。

**已知差异**：無新增。

## 里程碑 2.08（2026-12-20）清除說明窗口遺留的懸停音與舊 22px 命中區塊（rich4_ui_help.asm）

**目标**：M2.06 只改了 helpUiHover() 本体，主循环 MOUSEMOTION 中另一段舊版懸停區塊仍以 22px 列座標計算 helpUi.hover 並在命中時播 UI[0]，與原版說明窗口無懸停音效不符。

**实现**：
- src/app/main.cpp 刪除該段舊區塊（原 22px 列/uiSfx(0)）；說明窗口不再有任何懸停音效，僅保留 M2.01 的 helpUiHover() → helpHitAt() 更新 hoverHit。

**验证**：
- scripts/build.sh exit=0（build/rich4.exe 2026-12-20 06:07:40）。
- 全套 smoke.sh → smoke: pass=107 fail=0（build/m208_smoke.log）。

**已知差异**：無新增。

## 里程碑 2.09（2026-12-20）研究所研发完整接入（rich4_player_core_actions.asm fcn_0041c84f / rich4.asm fcn_0044101d、fcn_004402d7 / 02 §4.5–4.6）

**目标**：补全原版研究所研发流程：设施 type=4 且 level>=1 的地主落地（非梦游）时，在设施落地/升级询问结束后触发研发选单（fcn_0044101d）；人类用 Panel#11 五格选单位道具（只能选 1..level），AI 自动选 level；写入 researchItem 并置 researchTurns=5；此后每个回合开始（fcn_0041c84f）对自有研究所倒计时，归零时提示「%s開發完成！」并获得对应道具（id=8+researchItem）；researchItem>level 时取消（清 0）。

**实现**：
- src/game/board.h：`AskKind` 增加 `Research`；新增 `chooseResearch(int option)`、`askIndex()`、`m_researchAfterAsk` 延迟触发；测试钩子 `debugSetResearch` / `debugTickResearch`。
- src/game/board.cpp：
  - `maybeResearch(idx)`：原版前置（所有者=当前玩家+1、type=4、level!=0、tmpState&0xF==0、玩家非梦游）；人类置 `AskKind::Research`、`m_askIdx` 与文本「請選擇欲開發道具」；AI 写 `researchItem=level`、`researchTurns=5`。
  - `resolveLanding`：清 `m_researchAfterAsk`；设施落地结算后若处于 Ask（FacilityUpgrade/FacilityType）则记下 idx 等 `answer()`/`chooseFacility()` 回到 Settle 再 `maybeResearch`，否则立即检查；`answer()` FacilityUpgrade 与 `chooseFacility()` 末尾补延迟触发。
  - `chooseResearch(option)`：1..level → `researchItem=option`、`researchTurns=5`；其余（含 -1）取消不改字段；回 `Phase::Settle`。
  - `tickResearchTurns(pi)`：回合开始（Idle 首拍、`applyBankTurnStart` 之后）遍历自有 type=4 且 `researchTurns>0` 的设施：`item>level` 清 0 取消；否则 `--turns`，归零时 `say(原版表名+"開發完成！",1.5)` 并 `receiveTool(pi, 8+item)`；表名按原版 0x47ff22 繁體「機器工人/時光機/傳送機/工程車/核子飛彈」。
- src/app/main.cpp：
  - 研发选单渲染：Panel#11 frame0 @(20,280)，5 个图标 frame10+i @(68+76i,324)，`i>=level` 的格 `(35+76i,297,66,54)` 调色板 −16 压暗；Data#517.5 消息框 @(220,140) + 16px 文本「請選擇欲開發道具」@(220,122)；悬停双层 1px 黄框 (32+76i,294,71,59)/(33+76i,295,69,57) + (220,154) 居中道具名；悬停音 UI[0]；左键有效格 UI[1]+`chooseResearch(i+1)`（`i<level` 才生效）；右键 UI[3]+`chooseResearch(-1)`。
  - 交互命中区 x∈[35,406]、y∈[297,351]、格宽 76；通用 YES/NO 绘制排除 `askResearch`；悬停音网格加入 Research。
  - 无头 `--answer` 支持 Research 数字 1..5 / n 取消；新增 `--research-info F` / `--research-seed F:ITEM:TURNS` / `--research-ticks N` 测试钩子与输出。

**验证**：
- scripts/build.sh exit=0（build/rich4.exe 2026-12-20 06:57:18）。
- 无头：`--drive --answer n;1` 打开研发框（ask=22）→ 选择后 item=1 turns=5；`--research-seed 1:2:5` + 回合开始/`--research-ticks` 倒计时归零 → 日志「時光機開發完成！」且 p0t10=1；item>level（3>2）→ turns 清 0 且不发道具。
- 截图 build/shot_m209_research3.png 核对选单与暗格（2 亮/3 暗）。
- 全套 smoke.sh → smoke: pass=106 fail=0（build/m209_smoke.log；orig-snapshot 因未设 SAVE0 跳过）。

**已知差异**：研发选单按下内陷未实现（原版 fcn_00451b9e，按下时操作格内容右移 1px 并压暗）；仅松开时执行，其它无新增。（M2.10 已补齐按下内陷与点击音时机）

## 里程碑 2.10（2026-12-20）研发选单按下内陷与点击音时机（rich4_event_ui.asm fcn_004402d7 / fcn_00451b9e）

**目标**：修复 M2.09 已知差异——原版研发选单（fcn_004402d7）在 WM_LBUTTONDOWN 时对命中格（hover 有效且 < level）播 UI[1]=0x482322 并对 RECT{左=35+76i, 上=297, 右=101+76i, 下=351} 调用 fcn_00451b9e 画按下内陷；WM_LBUTTONUP 仅还原并返回值，不播放点击音。

**实现**：
- src/app/main.cpp 鼠标按下分支（生日/抢夺选卡处理之前新增 AskKind::Research 分支）：命中 x∈[35,406]、y∈[297,351]，idx=(lx−35)/76；仅 idx∈[0,5) 且 idx<level 时设 `gPanelPressKind=6`、`gPanelPressSlot=idx` 并 `uiSfx(1)`；命中不合法格不播音、不记录。
- 研发选单渲染：在悬停黄框/道具名之后，若 `gPanelPressKind==6 && 0<=slot<level`，调用既有 `tradePressedEffect(fb, 35+76*slot, 297, 66, 54)`（M1.81 精确化的 fcn_00451b9e：内容自底向上右移 1px、顶行/左列 −16 压暗）。
- 鼠标松开选择分支移除 `uiSfx(1)`（修正 M2.09 在松开时才播放点击音的问题，点击音只在按下时播放，与原版 WM_LBUTTONUP 一致）；松开/右键仍由既有逻辑清 `gPanelPressKind=0`。

**验证**：
- scripts/build.sh 通过（build/rich4.exe 2026-12-20 07:16:06）。
- 无头 `--list-press 6:1` 强制按下态截图 build/shot_m210_press.png，与基线 build/shot_m209_research3.png 像素比对差异 bbox=(111,297)-(176,350)，恰好等于 idx=1 操作格 rect (35+76=111, 297, 66×54)；放大对比 build/m210_cell_cmp.png 可见内容右移 1px 与顶行/左列压暗。
- 全套 smoke.sh → smoke: pass=106 fail=0。

**已知差异**：无新增。

## 里程碑 2.11（2026-12-20）设施类别选单按原版对齐（rich4_event_ui.asm fcn_00440aac / fcn_0043fae4）

- 原版 fcn_00440aac 把设施类别图 Data#517.4 画在 (43,279)，消息 0x465289「請選擇設施類別」居中 (220,122)；回调 fcn_0043fae4 的命中区为 x∈[50,390)、y∈[286,354)，格宽 68，idx=(x-50)/68。
- 渲染：悬停格改为原版三层 1px 黄框 0xFFFF00，分别位于 (50+68i,286,68,68)、(51+68i,287,66,66)、(52+68i,288,64,64)；在 (220,154) 以 align 4 画设施名（kToolNames 同序带空格名 公  園/旅  館/購物中心/加油站/研究所）；移除旧 2px 淡黄框 (FFE060)。
- 交互：FacilityType 的悬停与左键松开命中区改为原版 50..390 / 286..354、/68；左键松开播 UI[1] 后 chooseFacility；打开时指针移到 (220,320)（centerWarp 增加 FacilityType/Research，依据 fcn_0043fae4 / fcn_004402d7 WM_401 SetCursorPos(220,320)）；右键取消保持原版 UI[3]→Effect4。
- 新增无头测试钩子 `--fac-hover <0..4>`（gFacHoverOverride，复用 `--test-facility` 打开界面）：`build/shot_m211_fac.png` 验证 hover=2 显示「購物中心」与第三格三层黄框（放大图 build/m211_fac_crop.png）。
- 全套 smoke.sh → smoke: pass=106 fail=0。

**已知差异**：无新增。

## 里程碑 2.12（2026-12-20）魔法屋按原版 fcn_004325c2 状态机重做（rich4_magic_house.asm / rich4_event_ui.asm fcn_004402d7 附近）

- 原版魔法屋流程：Panel#18 帧 0 底图 + 帧 1 占卜师 @(241,140)；进场按 100ms 定时器逐句台词（#0037「進來魔法屋…」→#0038「我選出符合條件的人。」→#0039「你來決定他們的命運∼」），随后占卜师闭眼补丁帧 3 @(286,188) 停 10 拍（跳过时 1 拍），播放本回合条件组台词（#0046..#0057），再显示 #0040「嘿～輪到你了！」并进入可选符号状态；台词显示通过 Panel#18 帧 8 台词板 @(320,384)，每句至少等待 2 秒或语音播完（fcn_0044ecb6/fcn_0044ee18）。
- 鼠标交互按原版：仅读取 Panel#19 640×480 字节掩码（1..12=12 个符号、13=中央水晶球、0=空白），悬停显示 Panel#18 帧 23..34 高亮 + 符号名称（kMagicNames 与标签帧）；左键单击符号立即进入施法（显示帧 2 兴奋姿势 + 组球帧 11+g、播放 #0041 台词语音、随后播放 Panel#20 施法 FLC 与 Effect#59，播完执行法术）；点中央水晶球重播条件组台词并回到可选状态；左键/右键在开场前三句期间跳过台词（停语音、清排队语音、闭眼 1 拍进入组台词，无音效）；step7 之外的按键/点击无效，移除旧自创「施法！」按钮、顶部提示文字、键盘数字选符号与悬停/点击音效。
- 渲染/逻辑：主循环改用 `magicUiTick` 100ms 节拍推进台词等待、闭眼倒计时、嘴部补丁帧（帧 5 @(286,217)，说话/停顿期间 1/4 概率，Panel#18 帧 3/5 锚点为 0）、step8 FLC 与法术执行（`--magic-timeline` 可无头验证）；人类魔法屋 `Game::resolveMagicHouse` 不再预先排队语音（由 UI 状态机按阶段播放），AI 分支按原版只显示组名+法术名讯息 1.5 秒后直接执行；新增 `Game::clearVoiceQueue()` 供跳过时清空语音。
- 测试钩子：`--magic-intro 0..5`（0..4=step1..3/step5/step7，5=step4 闭眼）、`--magic-pick 0..11`、`--magic-cast-ms <ms>`、`--magic-timeline <sec>` / `--magic-timeline-skip` / `--magic-timeline-cast <0..11>`；截图 build/shot_m212_intro0..5.png、shot_m212_pick0.png、shot_m212_pick11.png、shot_m212_cast500.png。
- 全套 smoke.sh 新增 3 条魔屋时间线用例 → smoke: pass=109 fail=0。

**已知差异**：无新增（旧 M0.76 描述的“数字键操作”已移除，以本次状态机为准）。

## 里程碑 2.13（2026-12-20）樂透開獎所有台詞等待 max(2.0s, 語音長)（rich4_ui_letou.asm fcn_0043010c / rich4_player_say.asm fcn_0044ee18）

- 原版 `fcn_0043010c` 每 50ms 定时器 tick 先调用 `fcn_0044ee18(0)`，返回 0 时不推进状态；`fcn_0044ee18` 在超过 `0x7d0`（2000ms）后轮询语音播放状态 `fcn_004544b9`，仍在播放则继续等待，播完才恢复台词板并前进。
- 实现：`src/game/board.cpp` `advanceLotteryDraw` 所有台词阶段最短 120 拍（stage0/1=120、中奖 stage3=120、未中 stage4/5=120、中奖 stage6=120、收尾 #0035/#0036=120）；`src/app/main.cpp` 主循环在台词阶段 `stageFrame>=120` 且 `audio.voiceBusy() || game.hasQueuedVoice()` 时冻结 `gdt`；`src/game/board.h` 新增 `hasQueuedVoice()`。
- 顺带修复：无人中奖时 `baseMaxStage=5`，stage 6 是收尾 #0035，但 switch `case 6` 曾无条件 `enqueueVoice(32)`，现改为仅 `d.winner >= 0` 才播 #0032（“恭喜您獨得所有獎金！”），此前无人中奖会多播该句。
- 渲染补齐：中奖 stage6 按原版 state6 用 Panel#15 帧22 台词气泡 @(300,47) 显示 #0032「恭喜您獨得所有獎金！」，原版 fcn_0044ecb6 画在爆炸/彩带之上，现放在收尾气泡绘制阶段（位于彩带之后）。
- 验证：无头 `--ticket 0:N` + `--lottery-draw 0` 语音序列检查：未中奖 17,18,33,34,35,36；11 张票强制中奖 17,18,19,24,32；截图 `build/shot_m213_wintext2.png`；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`。

**已知差异**：无新增（全部台词阶段已按 max(2.0s, 语音长) 等待；原版 state 机 50ms 的细粒度内部计时仍按既有阶段近似）。

## 里程碑 2.14（2026-12-20）說明窗口按原版 14 行/@ 分頁、NUL 原樣行與鍵盤/箭頭門檻（rich4_ui_help.asm fcn_0044dd9f / fcn_0044dfb4 / WM_KEYDOWN；rich4_ui_ai_settings.asm 無 WM_KEYDOWN）

- 原版 Help 視窗：NUL 分行不按欄寬折行（保留內部空行）；每頁最多 14 行或遇下一行 '@' 分頁；page0 繪製時決定 `[0x48c5ec]`，箭頭命中與鍵盤換頁（cfg+66/68 = hkAct 25/26）皆需 pagerVisible，換頁播 UI[1]；無 ESC 關閉、無方向鍵切換章節/子題；右鍵關閉 UI[3]=Effect4。
- 實作：`src/app/main.cpp` `HelpUiState` 新增 `pagerVisible`；`helpUiLoadText` 改逐 NUL 收集原行（含空行，'@' 保留為分頁標記）並用 14 行/'@' 建 pageStarts；`renderHelpUi` 14 行原樣繪製、箭頭只在 `pagerVisible` 時畫；`helpUiMouseUp` 頁碼點擊需 `pagerVisible`；說明鍵盤只保留 hkAct 25/26 換頁（UI[1]）；託管面板 AI 設定移除 ESC 關閉（原版視窗過程無 WM_KEYDOWN）。
- 驗證：無頭 `--help-chapter 3 --help-sub 0` pages=7、p0/p6 截圖 `build/shot_m214_res20_p0.png` `build/shot_m214_res20_p6.png`；res7 pages=3 點下一頁 1→2→2 截圖 `build/shot_m214_res7_clicks.png`；res1 pages=1 點箭頭 acted=0 截圖 `build/shot_m214_res1.png`；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`。

**已知差异**：无新增（分頁行為與原版 14 行/'@' 對齊；說明窗仍為 640x480 固定尺度、字型渲染沿用既有近似）。

## 里程碑 2.15（2026-12-20）魔法屋選符懸停音效（rich4_magic_house.asm fcn_004325c2 / db 0x27）

- 原版魔法屋 state 7（選符階段）WM_MOUSEMOVE 以 Panel#19 遮罩值更新 hover；新值 1..12 且與舊值不同時，還原舊符號、畫高亮/標籤/名稱並呼叫 `_rich4_play_sound_effect(ref_004757e7)`，`ref_004757e7 = db 0x27` → Effect#39；值 0（空白）與 13（中央水晶球）不播音效。魔法屋主選符狀態機左鍵/右鍵亦無額外 UI 音效（42..45 死神/投降對話音效屬既有 gSdUi 路徑）。
- 實作：`src/app/main.cpp` MagicHouse 鼠標移動分支（M2.15）以 `magicMaskAt((int)lx,(int)ly)` 更新 `gMagicUi.hover`，當 `gMagicUi.step == 7`、新值 1..12 且不同於舊 hover 時 `uiSfx(39)`。
- 驗證：`bash scripts/build.sh` 成功（僅既有未用參數/懸空引用警告）；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`（magic-timeline 全 PASS）。
- 已知差异：无新增（未在正版交互模式實際聽測音效；遊戲邏輯未變）。

## 里程碑 2.16（2026-12-20）樂透開獎搖獎階段時序對齊（rich4_ui_letou.asm:1407-1480 / fcn_0044ec30）

- 原版 fcn_0043010c 在 state3（搖獎）進入時 `fcn_00450ced` 載入 Panel#16 FLC 並把 counter 0x48c37c 清零；之後每個 50ms tick `counter++`，到 `0x14=20` 拍（1 秒）才開始每拍呼叫 `fcn_00450f04` 播放 FLC 幀，FLC#16 共 41 幀（2050ms），之後才判定中獎號碼並轉入 state4/state7。合計 20+41=61 個 50ms 拍=3050ms（60Hz 下 183 幀）。
- 實作：`src/game/board.cpp` `Game::advanceLotteryDraw()` stage2 時長 177→183；`src/app/main.cpp` `renderLotteryDraw()` 新增 `spinDelay=60`、`spinFrames=123`、`spinTotal=183`，stage2 前 60 幀固定顯示 FLC#16 幀 0，之後按 `(stageFrame-spinDelay)*1000/60` ms 播幀 1..41；stage2 主持動畫幀維持整個階段；兩顆號碼球改為 `stage>2 || (stage==2 && stageFrame>=spinTotal)` 才顯示。
- 驗證：build 成功（既有警告）；`--skip-setup --seed 12345 --ticket 0:1..0:11 --lottery-draw 2`（stage2 第 30 拍）截圖 `build/shot_m216_stage2_a.png` 顯示 FLC#16 幀 0（未轉動）；同命令加 `--sim 60` 截圖 `build/shot_m216_stage2_b.png` 顯示轉動中的搖獎機（幀已前進）；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`。
- 已知差异：樂透狀態機其餘視覺/語音仍沿用 M2.13 的階段近似（不在本次範圍）；未在正版逐拍對照。

## 里程碑 2.17（2026-12-20）樂透中獎揭曉語音與時序對齊（rich4_ui_letou.asm:1567-1753 / 2397-2514）

- 原版 fcn_0043010c 在 state3 中獎時只顯示 #0019（0x475618）並在語音/2 秒等待結束後進入 state4 分支 loc_00430485；該分支才以 ref_00475630[角色]（#0020..#0031 得主名）呼叫 `_rich4_draw_text` 啟動得主名字語音，重畫得主揭曉畫面（女郎幀 6、主持幀 5、爆炸幀 24、兩顆號碼球、獎池與名字），最後播放 Effect#58（ref_00475683 db 0x3a=58）並轉 state5。state5 `loc_00430f43` 每 50ms tick 先 `cmp counter,0x1e`（超過 30 拍=1500ms）才逐拍 `fcn_00450f04` 播放彩帶 FLC#17 36 幀（1800ms），完成後進 state6 顯示 #0032。
- 實作：`src/game/board.cpp` `Game::advanceLotteryDraw()` 把 winner 的 `enqueueVoice(20 + character)` 從 stage3 移到 stage4 進入時（與 `pushSfx(58)` 同處），stage4 winner 時長 54→90 幀（原版 30 拍×50ms=1500ms）；stage5 維持 108 幀（36 幀×50ms=1800ms）。合計揭曉到 #0032 前 =90+108=198 幀（3300ms，對應原版 30+36 個 50ms 拍）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning）；`--skip-setup --seed 12345 --drive --mute --ticket 0:1..0:11 --lottery-draw 3` 探針：`--sim 100` 僅輸出 voice 17/18/19，`--sim 109` 才多出 voice 24（阿土伯名字），確認名字語音改在 stage4 才入隊；`--lottery-draw 4` 截圖對照 `shot_m217_s4_77.png`/`shot_m217_s4_78.png` 在 (277,52)-(373,148) 彩帶區開始差異（90 幀切 stage5），`shot_m217_s4_185.png`/`shot_m217_s4_186.png` 在 (300,47)-(487,187) 氣泡區開始差異（stage5 108 幀後進 stage6 顯示 #0032）；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`。
- 已知差异：中獎揭曉/彩帶仍沿用既有視覺近似（未逐拍對照原版 state5 FLC 畫面），得主名字語音長度未驅動 stage4/5 額外等待；其餘階段維持 M2.13/M2.16 近似。

## 里程碑 2.18（2026-12-20）樂透中獎揭曉/彩帶 FLC#17 首幀與拍數校正（rich4_ui_letou.asm:2396-2406 / rich4.asm:15045-15145）

- 原版 state5 `loc_00430f43` 先 `inc counter`（0x48c37c）再 `cmp dl,0x1e; jbe`，counter 由 0 增到 31 才首次呼叫 `fcn_00450f04`，即 state4 結束後需 31 個 50ms 拍（1550ms，60Hz 93 幀）才開始彩帶。`fcn_00450f04` 首次呼叫即以索引 `[0x48c874]=0` 繪製 FLC#17 幀 0（紅色閉合球），之後每拍前進一幀，共 37 幀（0..36，1850ms，60Hz 111 幀）後回傳 0 進入 state6 顯示 #0032。
- 實作：`src/game/board.cpp` `Game::advanceLotteryDraw()` winner `case 4` 93 幀（原 90）、`case 5` 111 幀（原 108）；`src/app/main.cpp` `renderLotteryDraw()` stage5 彩帶改 `flcAt(17, std::min(ms / 50, 36), 205, 0)`（原 `1 + ms/50` 跳過幀 0）。M2.17 已把得主名語音移到 stage4 進入時並與 Effect#58 同播。
- 驗證：`bash scripts/build.sh` 成功（既有 warning）；`--skip-setup --seed 12345 --drive --mute --ticket 0:1..0:11 --lottery-draw 4`：`shot_m218_s4_80.png`→`shot_m218_s4_81.png` 差異 bbox `(287,51)-(369,134)`（FLC#17 幀 0 紅色閉合球首次出現，stage4 93 幀切 stage5）；`shot_m218_s4_191.png`→`shot_m218_s4_192.png` 差異 bbox `(300,47)-(487,187)`（stage6 #0032 氣泡出現，stage5 111 幀結束）；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`。
- 已知差异：中獎揭曉/彩帶以外的樂透視覺仍沿用既有近似；未在正版逐拍對照，得主名語音長度未驅動 stage4/5 額外等待。

## 里程碑 2.19（2026-12-20）被動卡 18–21 無法主動使用對齊原版（rich4_ui_use_card.asm:760-1016 / fcn_004420d5）

- 原版 `fcn_00441c22` 卡片面板流程：选卡後先显示「使用××卡」宣告，调用 `card_functions[id]`；返回 0 时 `_rich4_play_sound_effect(ref_0048233a)`（Effect#3 错误音）并重新打开面板，不消耗卡片、不显示任何提示文字。`fcn_004420d5` 只有 `xor eax,eax; ret`（恒返回 0），card_functions 表 18..21（復仇卡/嫁禍卡/免費卡/免罪卡）全部指向它。
- 实作：`src/game/board.cpp` `Game::useCardSlot` 在 id 合法检查后新增 `if (id >= 18 && id <= 21) return false;`（不提示、不消耗、面板保持打开，由 `main.cpp` 宣告层 `finishCardAnnounceUi` 播 `uiSfx(3)`）；`applyCardEffect` default 移除原本的重建版 `say(...：暂未实现...)`，改为直接 `return false;`。其余 1..17、22..30 效果不变。
- 验证：`bash scripts/build.sh` 成功（既有 warning：main.cpp:4166 unused `assets`、main.cpp:7663 dangling reference `textImage`）；`--skip-setup --seed 12345 --sim 0.2 --log 0 --cards 18 --card-announce 0 --card-announce-end --shot build\shot_m219_passive.png` 输出 `card-announce: slot=0 ok=0`，截圖確認「復仇卡」仍在面板且面板保持开启、无提示文字；19/20/21 均 `ok=0`；主動卡 1（均富卡）同流程 `ok=1`；`bash scripts/smoke.sh` → `smoke: pass=109 fail=0`；src 已无「暂未实现/未实现」占位字符串。
- 已知差异：无新增（仅修正被動卡在重製版的占位提示行为；未在正版逐格点击听测音效）。

## 里程碑 2.20（2026-12-20）银行 ATM 交互对齐原版（rich4_ui_bank.asm:4183-4988 / fcn_00436ef8）

- 原版 `fcn_00436ef8`：加载 Panel#24 frame0 @(60,71)；正常模式画 frame1 @(117,120) 选中提款分页、limit=player.deposit；`bankStopDays!=0` 时改画 frame2 @(199,120) + frame29 禁止符锚点 (157,141)、mode=1、limit=player.cash 且提款分页禁用；18 个矩形命中区（相对 (60,71)：分页 0/1、滑条 3、EXIT 2、3×4 数字键 4..14、C/0/←/MAX/Enter 15..17），矩形表 `0x475888` 为 (offsetX, offsetY, w, h) 每项 9 字节；滑条 offset=x-118，`<0` 取 0、`>=204` 取 limit，否则 `(offset/6+1)*(limit/34+1)` 并夹到 limit；按键按下画 Panel#24 frame(index+1) 于矩形左上，松开才执行（不复查位置）；分页切换 Effect#1，滑条 Effect#9，其余按键 Effect#7；Enter（含金额 0）直接关闭 ATM 返回柜台，EXIT/右键关闭不交易、无音效；ESC 不处理；键盘数字/C/退格/MAX/Enter 映射同鼠标，播放 Effect#7，H 键等价点击滑条 x=220（满额，Effect#9）；底部无任何提示文字。
- 实作：`src/app/main.cpp` 新增 `AtmRect/kAtmRects[18]`、`kAtmChars[18]`、`gAtmPressIdx`、`gAtmSliderDrag`、`atmHitIndex`、`atmLimit`、`atmSliderAmount`、`atmInputDigit`、`atmEnterConfirm`、`atmMouseDown/atmMouseUp/atmMouseDrag`（约 `:4728-4833`）；render 改画 frame2/frame29 与按下 frame，删除自绘底部提示文字（约 `:7277-7305`）；键盘分支改为字母/数字/C/退格/MAX/Enter/H（约 `:11691`）；左键按下记录 pressed、松开不复查执行（约 `:12098-12102` / `:12856`）；右键无音效关闭 ATM（约 `:13409`）；滑条拖动 WM_MOUSEMOVE 更新（约 `:13494`）；重置/离开清理 pressed 与拖动状态（约 `:14194`）；无头测试新增 `--bank-input <n>`、`--atm-press <0..17>`、`--atm-script <tokens>`（`down:x,y` / `up` / `move:x,y`）、`--bank-stop-days <n>` 并打印 `atm-state: ask= mode= input= cash= deposit= press=`。
- 验证：`bash scripts/build.sh` 成功（既有 warning main.cpp:4166 unused `assets`、main.cpp:7776 dangling reference `textImage`）；`--bank-at 1` 基线截图 `build/shot_m220_atm0.png`（无提示字、frame1 选中）；`--atm-press 5` 与基线 diff bbox `(157,282)-(190,299)`（仅该键按下帧），`build/m220_press_cmp.png` 对比确认；`--atm-script` 案例：`tabd` → mode=1 input=0，`digits`（7,8,3）→ input=783，`max` → 90000，`slider` (220,220) → 47664，`drag`(118→322) → 90000，`withdraw` (MAX+Enter) → ask=9 cash=150000 deposit=0，`deposit` (存款分页+7+Enter) → ask=9 cash=59993 deposit=90007，`exit` → ask=9 余额不变；`--bank-stop-days 1 --atm-script "down:130,140;up;down:130,290;up;down:260,315;up"` → mode=1 input=60000、截图 `build/shot_m220_stop.png` 显示禁止符与右分页选中；`scripts/smoke.sh` 新增 `atm-withdraw`、`atm-deposit`、`atm-slider-drag`、`atm-stop-tab` 四个回归用例 → `smoke: pass=113 fail=0`。
- 已知差异：原版每次按钮/滑条操作调用整屏重绘 `fcn_00436d3a`，当前为即时模式重绘（滑条拖动音效与命中区域已由 M2.21 补齐）。

## 里程碑 2.21（2026-12-20）ATM 滑条拖动按原版命中区域与每次播放 Effect#9（rich4_ui_bank.asm:4991-4997 / 4183-4320）

- 原版 `fcn_00436ef8` 的 WM_MOUSEMOVE 分支：当按下区 `[0x48c40b]==4`（滑条）时，以当前坐标 PostMessage(0x201) 转发 WM_LBUTTONDOWN；WndProc 重新按 18 矩形表命中测试，只有仍落在滑条矩形 `{53,137,215,166}`（绝对 `{113,208,328,237}`）时才会重算金额并播放 `ref_00482352`（Effect#9），且每次命中都播放（不判断数值是否变化）；移出滑条矩形则本次移动不更新金额。
- 实作：`src/app/main.cpp` `atmMouseDrag(Game&, long long&, int x, int y)` 新增 `y` 并通过 `atmHitIndex(x,y)==3` 限定滑条矩形；命中时无条件返回 9（Effect#9），不再以值是否变化为条件；无头 `--atm-script` 的 `move:x,y` 与交互 SDL_MOUSEMOTION 两个调用点同步传入 y；`atmMouseUp` 仍不复查松开位置（原版一致）。
- 验证：`bash scripts/build.sh` 成功（既有 warning main.cpp:4166 unused `assets`、main.cpp:7776 dangling reference `textImage`）；`--bank-at 1 --atm-script "down:220,220;move:200,300;move:250,220;up"` → `atm-state: ask=8 mode=0 input=60904 ...`（移出滑条 y=300 的移动未改值，回到 (250,220) 计算出 60904）；`scripts/smoke.sh` 新增 `atm-slider-outside`（`down:220,220;move:200,300;up` → `input=47664`），全量 `smoke: pass=114 fail=0`。
- 已知差异：拖动中移出滑条的按钮转发已由 M2.22 补齐；原版每次操作整屏重绘 `fcn_00436d3a` 仍以即时模式重绘近似。

## 里程碑 2.22（2026-12-20）ATM 滑条拖动移入其他按钮时按原版转发按下（rich4_ui_bank.asm:4991-4997 / 4183-4625）

- 原版 `fcn_00436ef8` 在滑条拖动中（`[0x48c40b]==4`）每个 WM_MOUSEMOVE 都以当前坐标 PostMessage(0x201)；该消息再由窗口过程按 18 矩形表重新命中：落在滑条→Effect#9 并更新金额；落在其他按钮矩形→进入该按钮按下态（分页立即切换/重置输入，EXIT/数字键等待鼠标松开执行）；落在所有矩形外→无动作，且下一次移动仍可回到滑条继续拖动。
- 实作：`src/app/main.cpp` `atmMouseDrag` 在 `gAtmSliderDrag` 时若命中任意 ATM 矩形则直接复用 `atmMouseDown(game, bankInput, x, y)`（按对应按钮设置按下态/分页切换/滑条值，并返回 Effect#1/#7/#9）；未命中矩形则返回 0 且保留拖动状态；SDK 交互与无头 `--atm-script` 的 `move:` 均走此路径。
- 验证：`bash scripts/build.sh` 成功（既有 warning main.cpp:4166 unused `assets`、main.cpp:7776 dangling reference `textImage`）；`--bank-at 1 --atm-script "down:220,220;move:300,140;up"` → `atm-state: ask=9 mode=0 input=0 cash=60000 deposit=90000 press=-1`（滑条拖入 EXIT，松开关闭 ATM）；`--atm-script "down:220,220;move:200,140;up"` → `atm-state: ask=8 mode=1 input=0 ...`（拖入存款分页立即切换并清零）；`--atm-script "down:220,220;move:200,300;up"` 仍保持 `input=47664`（矩形外不更新）；`scripts/smoke.sh` 新增 `atm-slider-into-exit`、`atm-slider-into-tab`，全量 `smoke: pass=116 fail=0`。
- 已知差异：原版每次执行按钮/滑条转发的 WM_LBUTTONDOWN 后调用 `fcn_00436d3a` 整屏重绘；本实作仍为即时模式按帧重绘。

## 里程碑 2.23（2026-12-20）通用数量键盘滑条拖动与 H 键/ESC/Enter 对齐原版（rich4.asm:16830-17503 / fcn_00452c02）

- 原版 `fcn_00452c02`（`rich4.asm:17248-17445`）WM_MOUSEMOVE：`pressed==0x10` 时仅当**当前坐标掩码仍为 0x10（滑条）** 才重新计算数值（`dx=相对x-0xa`，查 `ref_0047e725[0..0x21]` 阈值表得 `trunc(max*i/33)`，dx<=0→"0"），且**每次命中都播 `ref_00482352`（Effect#9）**，不判断数值是否改变；移出滑条掩码则本次移动不更新也不播音。原版 WM_KEYDOWN（`:16930-17070`）：ESC 未映射（忽略）；Enter 映射到码 3 并播 `ref_0048234a`（Effect#7）后 PostMessage(0x202) 提交；H 键设码 0x10 并把 lParam 定位到窗口相对 `(0x40,0x2f)` 后 PostMessage(0x200)（WM_MOUSEMOVE 命中滑条掩码播 Effect#9，滑条约至 50% 上限，按阈值表实际为 i=17→trunc(max*17/33)）；WM_RBUTTONUP 播 `ref_00482332`（Effect4）关闭键盘，和本实作右键取消一致。
- 实作：`src/app/main.cpp` 新增 `keypadSliderDrag(Assets&, int x, int y)`：仅 `keypadCodeAt==16` 时调用 `keypadSliderSet(x)` 并返回 true；鼠标按下滑条、SDL_MOUSEMOTION（`gKeypad.pressed==16`）、无头 `--keypad-drag` 共用；命中即播 Effect#9（去掉旧“值改变才播”）。键盘：去掉键盘窗口 `SDLK_ESCAPE` 取消分支（原版未映射，右键仍取消）；Enter/KP_Enter 改为播 Effect#7 后 `keypadCommit()`（旧为 Effect#2）；新增 `SDLK_h` 定位到窗口相对 `(0x40,0x2f)`，命中滑条掩码播 Effect#9。新增测试钩子 `--keypad-drag <x,y;x,y>`、`--keypad-h`。
- 验证：`bash scripts/build.sh` 成功（既有 warning main.cpp:4166 unused `assets`、main.cpp:7783 dangling reference）；`--bank-at 1 --bank-prompt 1 --keypad-drag "320,191;300,300;366,191;257,150" --keypad-h` → `keypad-h: hit=1 value=77272 buf=77272`、拖点 `320,191 hit=1 value=77272`、`300,300 hit=0 value=77272`、`366,191 hit=1 value=140909`、`257,150 hit=0 value=140909`（max=150000）；`scripts/smoke.sh` 新增 `keypad-slider-mask`、`keypad-slider-drag`、`keypad-slider-h`，全量 `smoke: pass=119 fail=0`。
- 已知差异：键盘窗口位置固定 (256,144) 已与 `fcn_00453544` 初始化的 `0x100,0x90` 一致（原版各调用点只传 max，不传位置）；拖动范围 0..512/0..288 与背景掩码 1 对齐；M2.24 起键盘仅映射主键盘数字 0x30..0x39、C、M、Enter、Backspace、H（KP_0..9/Delete/ESC 不再映射，KP_ENTER 视同 VK_RETURN）；Keyboard Enter 与鼠标释放复用相同提交路径，原版通过 PostMessage(0x202) 绕回同一跳跃表，行为等价。

## 里程碑 2.24（2026-12-20）通用数量键盘键盘码对齐原版（rich4.asm:16930-17094 / fcn_00452c02）

- 原版 `fcn_00452c02` WM_KEYDOWN 仅映射主键盘 VK 0x30..0x39、0x43('C')、0x4D('M')、0x0D(Enter)、0x08(Backspace)、0x48('H')；未映射小键盘 VK_NUMPAD0..9(0x60..0x69)、Delete(0x2E) 与 ESC(0x1B)，小键盘 Enter 在 Windows 上对应 VK_RETURN。
- 实作：`src/app/main.cpp` 新增 `keypadKeyCodeFromSym(SDL_Keycode)`（仅主键盘 SDLK_0..SDLK_9→数字码、SDLK_c→4、SDLK_m→2、SDLK_BACKSPACE→6，其余返回 -1）；通用数量键盘（purpose 1..4）与银行提示键盘（bankPrompt!=0）的键盘分支共用该映射，移除 `SDLK_KP_0..9` 数字与 `SDLK_DELETE` 清除绑定，保留 `SDLK_KP_ENTER` 作为 VK_RETURN；银行提示键盘同步去掉 ESC 关闭并补 H（定位窗口相对 (0x40,0x2f) 命中播 Effect#9），Enter 改走 `keypadCommit()` 播 Effect#7（与 M2.23 统一）。新增测试钩子 `--keypad-keymap`。
- 验证：`bash scripts/build.sh` 成功（既有 warning main.cpp:4166 unused `assets`、main.cpp:7792 dangling reference）；`--keypad-keymap` 输出 `keypad-keymap: 0=5 9=9 kp0=-1 kp9=-1 delete=-1 esc=-1 c=4 m=2 backspace=6 enter=-1 kp_enter=-1 h=-1`；`scripts/smoke.sh` 新增 `keypad-keymap`，全量 `smoke: pass=120 fail=0`。
- 已知差异：`--keypad-codes` 调试钩子仍可直接投递数字码，不受物理键盘限制；SDL 无法区分主键盘 Enter 与 Windows 报告为 VK_RETURN 的小键盘 Enter（保留 KP_ENTER 接受）。

## 里程碑 2.25（2026-12-20）存/讀檔確認音效時機對齊原版（rich4_ui_save_load.asm:275-305 / :562-607）

- 原版讀檔窗口回調 `fcn_0040363a`（`rich4_ui_save_load.asm:275-294`）：`loc_004038eb` 在點擊有效槽位（`byte[0x48a344+row]!=0`）後**先**播 UI[2]（`ref_0048232a`→Effect#2），再 `PostMessage` 返回槽位號；後續讀檔由調用方執行，失敗不另播音。寫檔窗口回調 `fcn_004039c2`（`:562-576`）同樣先播 UI[2] 再呼叫 `_rich4_save_game_to_file`。取消/右鍵皆 UI[4]（`ref_00482332`→Effect#4，`:296-305`/`:598-607`），整份窗口過程無 Effect#3 失敗音。
- 実作：`src/app/main.cpp` 存/讀檔面板讀檔點擊分支在通過有效槽位檢查後先 `uiSfx(2)` 再嘗試讀檔（移除舊 `uiSfx(ok ? 2 : 3)`）；寫檔分支同樣先 `uiSfx(2)` 再 `saveToFile`（移除舊 `uiSfx(ok ? 2 : 3)`）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`、`main.cpp:7792` dangling reference）；全量 `bash scripts/smoke.sh` → `smoke: pass=120 fail=0`（未新增用例；存/讀檔 UI 單擊路徑無無頭鉤子，本次以原版窗口過程源碼核對 + 回歸冒煙驗證）。
- 已知差异：無新增；存/讀檔 UI 仍為事件級實現（無原版原生窗口過程/游標/按鍵路徑）；原版寫檔函數失敗分支未逐行核對返回值。

## 里程碑 2.26（2026-12-20）選項面板日期/熱鍵取消音效修正為 Effect#4（rich4_ui_options.asm:1628-1645 / :2334-2336）

- 原版聲音表 `rich4.asm:39750-39778`：`ref_0048231a=0x00`、`ref_00482322=0x01`、`ref_0048232a=0x02`、`ref_00482332=0x04`、`ref_0048233a=0x03`。日期設定對話框滑鼠按下 `loc_00410bc8`（`rich4_ui_options.asm:1494-1705`）的 4..7 區共用 `loc_00410d84`：idx4 系統→Effect#1；idx5 取消→`ref_0048231a+(3*8)=ref_00482332`→Effect#4；idx6 確定→Effect#2；idx7 日曆→Effect#1（`loc_00410e78`）。
- 快速鍵視窗 `rich4_ui_options.asm:2317-2344`：取消按鈕（x 0x82..0xc8）在左鍵按下播放 `ref_00482332`→Effect#4；原始設定為 Effect#1、確定為 Effect#2。
- 修正：`src/app/main.cpp` `optionsUiDateMouseDown` idx==5 由 `snd(3)` 改為 `snd(4)`；`hotkeyUiMouseDown` 取消按鈕（0x65）由 `snd(3)` 改為 `snd(4)`；同步更新註解。Effect#3（`ref_0048233a`）仍用於真正錯誤提示（如音樂關閉時選曲）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`、`main.cpp:7792` dangling reference）；`--options-ui --options-date --date-down 5 --date-up` → `date-up: press=-1 open=0`、日期不變；`--date-down 6 --date-up` 行為不變；`--options-ui --options-hotkeys --hotkey-btn 0x65` → `hotkey-btn: code=101 open=0 sel=-1`；全量 `bash scripts/smoke.sh` → `smoke: pass=120 fail=0`。
- 已知差异：無新增；日期/快捷鍵對話框仍為事件級實現（非原生子窗口）；本次僅修正音效表 ID 對應。

## 里程碑 2.27（2026-12-20）銀行 ATM 與股票輸入鍵盤映射對齊原版（rich4_ui_bank.asm:4625-4770 / rich4.asm:16760-16828）

- 原版 ATM `fcn_00436ef8` 的 WM_KEYDOWN（`rich4_ui_bank.asm:4626-4768`）只映射 VK `0x30..0x39`（主鍵盤數字）、`0x43`(C)、`0x4D`(M)、`0x48`(H)、`0x08`(Backspace)、`0x0D`(Enter)；對應區：C→zone 0xe、M→0x11、H→zone4 並 post WM_LBUTTONDOWN(0x201) 到 (220,223)、Backspace→0x10、Enter→0x12；未映射小鍵盤數字(0x60..0x69)、Delete、ESC。
- 原版股票數量輸入使用通用鍵盤窗 `fcn_00453544`（`rich4.asm:16760-16828` 訊息分派與 `:16930-17094` WM_KEYDOWN）：僅主鍵盤 0x30..0x39、C、M、Enter、Backspace、H；不處理 ESC，右鍵 WM_RBUTTONUP 播 `ref_00482332`→Effect#4 後關閉（`loc_004534a3`）。
- 実作：`src/app/main.cpp` 新增 `atmKeyCodeFromSym`（1=主鍵盤數字、2=Backspace、3=C、4=M、5=H、6=Enter，其餘 -1）並用於 BankAtm 鍵盤分支，移除對全域 `digit`（含 KP_0..9）與 `SDLK_DELETE` 的接受；股票輸入 fallback 分支改為僅 `SDLK_0..9`、`SDLK_c`、`SDLK_BACKSPACE`、`SDLK_RETURN/SDLK_KP_ENTER`（移除 DELETE 與 ESC 取消）。
- 測試：新增 `--atm-keymap` 無頭鉤子並在 `scripts/smoke.sh` 加入 `atm-keymap` 用例，期望 `0=1 9=1 kp0=-1 kp9=-1 delete=-1 esc=-1 c=3 m=4 backspace=2 enter=6 kp_enter=6 h=5`。`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`、`main.cpp:7804` dangling reference）；全量 `bash scripts/smoke.sh` → `smoke: pass=121 fail=0`。
- 已知差异：無新增；互動式按鍵事件路徑（真實 SDL 鍵盤事件）未新增無頭模擬，僅以映射函數探針 + 回歸冒煙驗證。

## 里程碑 2.28（2026-12-20）股市主窗口移除原版不存在的鍵盤快捷鍵並對齊右鍵音效（rich4_ui_stock.asm:1729-1765 / :2336-2361 / :1651-1663）

- 原版股市主窗口 `fcn_0042aaff`（`rich4_ui_stock.asm:1729-1765`）只分派 `WM_MOUSEMOVE(0x200)`、`WM_LBUTTONUP(0x202)`、`WM_LBUTTONDBLCLK(0x203)`、`WM_RBUTTONUP(0x205)`、`WM_PAINT(0xf)`、`WM_USER+? (0x401/0x40b)`，**沒有 WM_KEYDOWN(0x100)**；ESC、TAB 等鍵在數量輸入之外不應有作用（數量輸入鍵盤已於 M2.24/M2.27 對齊）。
- 原版 `loc_0042b22f`（`:2336-2361`）右鍵：`ref_0048c2ec`（view）非 0 時只切回 0 並重繪、**不播音效**；view==0 時播 `ref_00482332`（Effect#4 取消音）後關閉市集。股票資料子窗口 `fcn_00429d65`（`:761-781`，`:1651-1663`）`WM_LBUTTONUP` 與 `WM_RBUTTONUP` 都直接 `Post_0402_Message(0)` 關閉、**無音效**。
- 実作：`src/app/main.cpp` 移除股票主窗口鍵盤分支中的 `SDLK_ESCAPE` 關閉/切視圖與 `SDLK_TAB` 切換視圖，數量輸入分支不變；新增 `stockRightClick(Game&)` 統一右鍵行為（選股/數量輸入/休市畫面維持 Effect#4；資料子頁 view==2 與走勢子頁 view==1 返回不播音；view==0 關市集播 Effect#4），SDL 右鍵分支改呼叫該函數。新增 `--stock-rightclick` 無頭測試鉤子（配合 `--open-stock`、`--stock-view`、`--stock-sel`、`--date`）並在 `scripts/smoke.sh` 新增 `stock-rightclick-market`、`stock-rightclick-view1`、`stock-rightclick-info`、`stock-rightclick-closed` 四用例。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`、`main.cpp:7832` dangling reference）；`--date 2026-12-15 --open-stock --stock-rightclick` → `open=0 view=0 sfx=4`；`--stock-view 1` → `open=1 view=0 sfx=0`；`--stock-sel 0 --stock-view 2` → `open=1 view=0 sfx=0`；`--date 2026-12-20 --open-stock --stock-rightclick` → `open=0 view=0 sfx=4`；全量 `bash scripts/smoke.sh` → `smoke: pass=125 fail=0`。
- 已知差异：無新增；股市主窗口鍵盤移除僅依原版窗口訊息分派與探針推論，無頭模式無法注入 SDL 鍵盤事件，故無 ESC/TAB 直測；股票卡/數量輸入取消等子模式沿用既有實作與既有回歸煙霧。

## 里程碑 2.29（2026-12-20）拍賣窗口移除原版不存在的鍵盤出價與右鍵放弃（rich4_ui_auction.asm:412-451 / fcn_0043a2dd）

- 原版拍賣窗口過程 `fcn_0043a2dd`（`rich4_ui_auction.asm:412-451`）只分派 `WM_LBUTTONUP(0x202)`、`WM_LBUTTONDOWN(0x201)`、`WM_LBUTTONDBLCLK(0x203)`、`WM_PAINT(0xf)`、`WM_TIMER(0x113)`、`WM_USER+1(0x401)`、`WM_USER+5(0x405)`、`WM_USER+7(0x407)`，其餘走 `DefWindowProc`；**沒有 `WM_KEYDOWN(0x100)`，也沒有 `WM_RBUTTONUP(0x205)`**。原版競拍出價/放弃只能點擊原版按鈕（PASS/+100/+500/+1000/+5000/+10000/Give up），競拍中右鍵不應放弃。
- 結果語音等待階段例外：原版 `fcn_004544f6`（`12-audio.md` §3.1；`board.cpp:9018` 註釋）語音等待期間可按鍵/點擊停止語音並提前進下一狀態，因此保留結果階段的按鍵與右鍵跳過語音行為。
- 実作：`src/app/main.cpp` 新增 `static bool auctionRightClick(Game&)`（在 `gAuctionBtnDown` 宣告後）：`auctionRunning()` 時回 `false`（不作用）；否則依既有流程 `!auctionSkipResultSpeech() && !auctionCelebrating()` 時 `auctionDismiss()`，清 `gAuctionBtnDown=-1` 回 `true`（表示已消費）。鍵盤分支 `else if (game.auctionOpen())` 移除競拍中 `1..5/P/F` 出價/放弃程式碼，僅保留結果階段 dismissal；SDL 右鍵分支改用 `auctionRightClick(game)`，進行中不消費也不設 `noDismissUntil`。
- 測試鉤子：新增 `--auction-rightclick`（無頭模式立即注入右鍵，輸出 `auction-rightclick: running=%d handled=%d turn0=%d turn1=%d`）、`--auction-rightclick-tick <tick>`（模擬 tick 注入，輸出含 `tick/running/handled/turn0/turn1/stage/open`）。`scripts/smoke.sh` 新增 `auction-rightclick-running`（`--auction 2002 --humans 2` → `running=1 handled=0 turn0=1 turn1=1`）與 `auction-rightclick-result`（`--auction 2002 --auto 1 --sim 170 --auction-rightclick-tick 140` → `tick=140 running=0 handled=1 stage=2 open=1`，turn 用 `[0-9]+` 因固定日期下 turn 可不同）兩用例。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`、`main.cpp:7842` dangling reference `textImage`）；`--auction 2002 --humans 2 --auction-rightclick` → `running=1 handled=0 turn0=1 turn1=1`（競拍中右鍵不放弃）；`--auction 2002 --auto 1 --sim 170 --auction-rightclick-tick 140 --date 2026-12-19` → `tick=140 running=0 handled=1 turn0=3 turn1=3 stage=2 open=1`（結果階段右鍵仍可跳過語音進入 stage2）；全量 `bash scripts/smoke.sh` → `smoke: pass=127 fail=0`。
- 已知差異：無新增；鍵盤競拍移除僅以原版視窗分派與程式碼審查確認，無頭模式未注入 SDL 鍵盤事件，故無「按 1..5/P/F 無效」的直接互動冒煙用例。

## 里程碑 2.30（2026-12-20）交易公布栏键盘与地产子窗口热键翻页对齐原版（rich4_ui_sale.asm:2511-2542,2984-3022）

- 原版交易公布栏主窗口过程 `fcn_0042545e` 没有 `WM_KEYDOWN(0x100)` 分支；`rich4_ui_sale.asm` 中唯一键盘分支位于地产上架子子窗口过程 `fcn_0042608f`（`loc_004266aa`，`:2984-3022`）：累计按键值（Ctrl 时置 0x1100），与 `RICH4.CFG` 热键 25（`cfg+66`，向上換頁）匹配时调用 `fcn_00424aea(kind, 2)`，与热键 26（`cfg+68`，向下換頁）匹配时调用 `fcn_00424aea(kind, 1)`；页切换无音效；`fcn_00424aea` 中 mode 2 仅在 `scroll>0` 时 `scroll-11`，mode 1 仅在 `scroll+11<total` 时 `scroll+11`。
- 実作：`src/app/main.cpp` 新增 `tradeSubWinEstatePage(game, ui, next)` 与 `tradeSubWinHotkey(game, ui, hkAction)`（仅 `subWin==2` 且动作 25/26 生效），地产子窗口翻页按钮与热键共用该分页逻辑；交易主窗口键盘分支移除原版不存在的 ESC 关闭主窗/子窗/详情、上/下键滚动与 `1..4` 切换玩家页签，保留详情确认条（原版 `_rich4_ui_yesno` YES/NO 热键）、旧自绘 `priceOpen` 对话框（仅测试钩子可达）及 `gTradeNotice` 被首个按键清除（原版 `fcn_004528b9` 等待提示被打断）。
- 测试钩子：新增 `--trade-key <act>`（通用热键动作，配合 `--trade-ui` 注入，输出 `trade-hotkey act=%d -> subwin=%d subtab=%d subscroll=%d handled=%d`）。`scripts/smoke.sh` 新增 `trade-estate-hotkey-page-down`（12 块自有地，`--trade-key 26` → subscroll=11）、`trade-estate-hotkey-page-up`（26 后再 25 → subscroll=0）、`trade-hotkey-ignored-main`（subwin=0 → handled=0）与 `trade-hotkey-ignored-stock`（subwin=1 → handled=0）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4166` unused `assets`；`textImage` dangling reference 移至 `main.cpp:7856`）；无头探针 25 块地 `--trade-key 26/26/25/25` → subscroll 11/22/11/0；全量 `bash scripts/smoke.sh` → `smoke: pass=131 fail=0`。
- 已知差异：無新增；無頭模式未注入 SDL 鍵盤事件，主窗口 ESC/方向鍵/1..4 移除與地產子窗口熱鍵僅以代碼審查、共用分頁函數與 `--trade-key` 探針驗證。

## 里程碑 2.31（2026-12-20）存讀檔/小地圖移除不存在鍵盤操作，玩家資訊窗鍵盤與右鍵音效對齊原版（rich4_ui_save_load.asm:68-98,357-385 / rich4_ui_small_map.asm:26-66 / rich4_ui_player_info_view.asm:50-83,112-121,578-633 / rich4.asm:12625-12722）

- 原版依據：`rich4_ui_save_load.asm` 兩個窗口過程（載入 fcn_0040363a、存檔 fcn_004039c2）只分派 0x201/0x203/0x205/0x401/0xf/0x200，沒有 WM_KEYDOWN；`rich4_ui_small_map.asm` 窗口過程 fcn_0040a801 只分派 0x205/0x401/0xf，也沒有 WM_KEYDOWN 且右鍵直接 fcn_00402460(0)+Post_0402_Message(0)（無音效）。`rich4_ui_player_info_view.asm` 窗口過程 fcn_00423cf3 才處理 0x100/0x101：WM_KEYDOWN（loc_00424374）僅當 `[0x4753fc]==1`（地产页）時比對 cfg+66/68（熱鍵 25/26），把 `[0x48c284]=5/6` 後 PostMessage(WM_LBUTTONUP)；不處理 ESC、數字鍵與 1..3 頁籤切換，也不播音效。info 窗口的 WM_RBUTTONUP（loc_00424409）直接關窗，無音效。原版滾動 helper `rich4.asm:12625` fcn_004225a3：direction 2（向上）在 scroll==0 時不變、否則 scroll-=10；direction 1（向下）在 scroll+11>count 時不變、否則 scroll+=10。
- 実作（`src/app/main.cpp`）：移除 `saveUiOpen` 的 ESC 關窗（改為吞掉全部按鍵，存/讀檔仍以滑鼠左鍵/雙擊選擇、右鍵取消並播 Effect#4）；移除 `mapUiOpen` 的 ESC 關窗與右鍵關閉的 `uiSfx(4)`；`infoUi.open` 的 WM_KEYDOWN 分支改為呼叫 `infoUiKeyAction(game, infoUi, hkAct)`——只在 page==1 且 action 25/26 時滾動 ±10，並照原版邊界（下滾需 `scroll+11 <= 地產列數`）；移除 ESC 關窗、`hkAct 2/0` 方向鍵捲動、`hkAct 3/1` 與數字 1..3 切頁。新增 helpers `infoUiPropRowCount`、`infoUiScrollPage`、`infoUiKeyAction`（在 buildInfoRows 後）並讓資訊窗滑鼠上下翻頁按鈕共用 `infoUiScrollPage`，修正原本無上界累加；移除資訊窗右鍵的 `uiSfx(4)`。
- 測試鉤子：新增 `--info-scroll <n>`（資訊窗初始 scroll）與 `--info-key <act>`（可重複，套用 `infoUiKeyAction`，輸出 `info-key act=%d -> page=%d scroll=%d handled=%d`）。`scripts/smoke.sh` 新增 5 個用例：`info-hotkey-scroll-down`（11 块地，26 → scroll=10 handled=1）、`info-hotkey-scroll-up`（11 块地，初始 scroll=10，25 → scroll=0 handled=1）、`info-hotkey-scroll-bound`（10 块地，26 → 不變 scroll=0 handled=1）、`info-hotkey-ignored-page0`（page=0，26 → handled=0）、`info-hotkey-ignored-esc-like`（page=1，act=9 → handled=0）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `main.cpp:4203` unused `assets`、`main.cpp:7879` dangling reference `textImage`）；全量 `bash scripts/smoke.sh` → `smoke: pass=136 fail=0`。
- 已知差異：無新增；無頭模式未注入 SDL 鍵盤事件，存讀檔/小地圖按鍵忽略、資訊窗 ESC 移除與右鍵無音效以代碼審查及 `--info-key` 探針確認。

## 里程碑 2.32（2026-12-20）移除新游戏设置/选项面板/银行柜台/全局原版不存在的 ESC 与 F2 捷径（rich4_new_game.asm:2539-2568 / rich4_ui_options.asm:1982,2465 / rich4_ui_bank.asm:4212）

- 原版依據：`rich4_new_game.asm:2539-2568` 窗口过程仅当状态 ecx==2（过渡）處理 WM_KEYDOWN 並跳 loc_00405f6a（push 1 结束过渡，与 WM_LBUTTONUP/WM_RBUTTONUP 同路径）；正常设置状态（ecx==1）WM_KEYDOWN 落到 DefWindowProc（loc_00405ee2），無 ESC/F2。`rich4_ui_options.asm:1982` 是該檔唯一 WM_KEYDOWN 分支 `loc_0041183b`（line2465）：仅當 `[0x48bba6]!=0`（快捷鍵監聽）時處理，否則直接返回；選項面板與日期對話框沒有 ESC 關閉。`rich4_ui_bank.asm:4212` 只有 ATM 分支 `loc_004374ac` 處理 WM_KEYDOWN，櫃台/董事長室無 ESC 離開。標題主選單 `rich4_ui_main.asm:43-219` 也只有滑鼠/繪製訊息，沒有 F2 或全域 ESC。
- 実作（`src/app/main.cpp`）：setupActive 按鍵分支只保留 `ngUi.transition` 任意鍵完成過渡與 autoFill 忽略按鍵，移除 `SDLK_ESCAPE`（啟動退出/遊戲中回標題）與 `SDLK_F2`（關閉設定）；optUi 分支移除 `SDLK_ESCAPE`（關日期對話框或選項取消），保留快捷鍵監聽與確認條 Y/N 熱鍵邏輯；移除無視窗開啟時 `SDLK_F2` 重開新遊戲設定面板（連同 ngUi/setupLayoutIcons 重置）；bankAsk 分支移除 `SDLK_ESCAPE` 離開櫃台/董事長室（含 UI[3] 音效與 #0091 排程，右鍵/EXIT 路徑不變）；主迴圈 switch 移除全域 `case SDLK_ESCAPE: running=false`（系統退出熱鍵 hkAct 27 與視窗關閉仍可用）。
- 影響/文件：README 第5行狀態升至「里程碑 2.32」並追加 M2.32 說明；執行章節移除 Esc/F2 宣稱、改述面板用右鍵或界面按鈕關閉、退出遊戲用標題 EXIT 或系統選項「結束遊戲」；「交互按鍵」段落同步移除說明的 Esc/F2 與小地圖/查詢/選項面板已不存在的 ESC 關窗宣稱（價錢輸入等未改分支保留原說明）。
- 驗證：`bash scripts/build.sh` 成功（既有 warning main.cpp:4203 unused `assets`、main.cpp:7879 dangling reference `textImage`）；`grep SDLK_ESCAPE|SDLK_F2` 確認 setup/options/bank/全域分支已移除，剩餘僅金鑰表映射（銀行 ATM/通用鍵盤已排除）與 ask 分支（SurrenderDeathGod/Bail/StealPick/DiceSelect 的 ESC 取消、trade priceOpen 舊路徑待後續審計）；全量 `bash scripts/smoke.sh` → `smoke: pass=136 fail=0`。
- 已知差異：無頭模式未注入 SDL 鍵盤事件，本改動以 asm 依據、代碼審查與回歸冒煙（136/0）確認；ask 分支（sd/bail/steal/dice）ESC 取消與 trade priceOpen 舊路徑 ESC 未在本里程碑更動。

## 里程碑 2.33（2026-12-20）移除原版不存在的 ask 鍵盤快捷鍵（rich4_magic_house.asm:1328-1357 / rich4_magic_house.asm:2439-2677 / rich4_ui_use_card.asm:760-1016）

- 原版依據：全 asm 掃描 `cmp ...,0x100` 只有 9 處（rich4.asm 通用數量鍵盤 16775、video 33、new_game 2565、bank ATM 4212、help 644、options 1982、player_info 73、sale 2535、yesno 58）。`rich4_magic_house.asm` fcn_004325c2 分派只有 0x201/0x202/0x203/0x205/0x113/0x200/0x401/0x405/0xf（1328-1357），無 0x100：魔法屋、死神問答/目標選擇只接受滑鼠；`rich4_ui_use_card.asm` 卡片入口/共享選卡窗（fcn_0044192a）與探視保釋、設施類型 fcn_0043fae4、遙控骰子選點也都無 WM_KEYDOWN。
- 実作（`src/app/main.cpp`）：在 ask 分支（約 11854 起）將 sdAsk（SurrenderDeathGod）/magicAsk/Bail/StealPick/PassiveJiaHuoPick/BirthdayCard/DiceSelect 合併為「按鍵全部忽略」分支，移除 Enter、Y/N、ESC、方向數字等快捷選擇與相關 uiSfx；global hkAct 8/9 的 `game.answer` 不再作用於這些 ask。移除 legacy tradeUi.priceOpen 的 ESC 取消分支（該分支僅無頭 `--trade-price` 截圖用）。其餘原版有鍵盤的視窗（通用鍵盤、ATM、Help 翻頁、選項快捷鍵監聽、資訊窗地產頁熱鍵、交易地產子窗、yes/no 視窗）不變；AskKind::SurrenderDeathGod 等 Mouse 路徑與 _rich4_ui_yesno 的 YES/NO 熱鍵不變。
- 影響/文件：README 第5行狀態升至「里程碑 2.33」並追加 M2.33 說明。
- 驗證：`bash scripts/build.sh` 成功（既有 warning main.cpp:4203 unused `assets`、main.cpp:7879 dangling reference `textImage`）；`grep SDLK_ESCAPE|SDLK_F2` 剩餘僅按鍵映射表（atm/keypad 的 ESC 掃描排除）與 legacy trade price（已無 ESC）；全量 `bash scripts/smoke.sh` → `smoke: pass=136 fail=0`。
- 已知差異：原版 ask 無鍵盤但無頭模式未注入 SDL 鍵盤事件，靠 asm 分派掃描、代碼審查與回歸冒煙確認；選卡/選點仍可用滑鼠或既有無頭 `--answer` 腳本。

## 里程碑 2.34（2026-12-20）通用數量鍵盤鬆開 Enter 不再多播 Effect#2（rich4.asm:16830-17190 / 17248-17461 fcn_00452c02）

- 原版依據：`rich4.asm:16830-16928` WM_LBUTTONDOWN/DBLCLK 對掩碼碼 2..15 於按下時播 `ref_0048234a`（Effect#7）；`17148-17245` WM_LBUTTONUP 先復原按鍵圖、再依碼 2..15 跳表執行（碼 3=Enter 直接 `_Post_0402_Message`），整段無 `_rich4_play_sound_effect` 呼叫；`17000-17005` 鍵盤 Enter 也先播 Effect#7 再 PostMessage(0x202)。右鍵 `17449-17450` 播 `ref_00482332`（Effect#4）。因此鬆開 Enter 不應有額外 Effect#2。
- 実作（`src/app/main.cpp`）：移除通用數量鍵盤兩條滑鼠鬆開路徑多餘的 `uiSfx(2)`：1) 股市/一級市場認購 `gKeypad.open && gKeypadPurpose!=0` 的 mouse-up 分支（原 `keypadCommit(); uiSfx(2);`）；2) 銀行 `bankPrompt!=0 && gKeypad.open` 的 mouse-up 分支（原 `bankPromptEnter(); uiSfx(2);`）。鍵盤 Enter 保留 `uiSfx(7); keypadCommit();`、按下鍵 2..15 保留 `audio.playSfx(7)`、滑條命中保留 `playSfx(9)`、右鍵取消保留 `uiSfx(4)`。
- 影響：通用數量鍵盤（銀行貸款/還款/週轉、股市買賣、一級市場認購、交易公布欄股數/價格）點擊 Enter 提交時不再多播 Effect#2；提交功能與既有無頭鉤子不變。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `src/app/main.cpp:4203` unused `assets`、`:7879` dangling reference `textImage`）；全量 `bash scripts/smoke.sh` → `smoke: pass=136 fail=0`。
- 已知差異：此為音效時序小修，無頭模式無音訊事件輸出，靠 asm 控制流對照、代碼檢查與全量冒煙驗證。

## 里程碑 2.35（2026-12-20）移除銀行大廳與探視畫面的重构版自创提示字

- 原版依據：`rich4_ui_bank.asm` 無「左鍵 選擇業務 右鍵/右下 EXIT 離開」等底部提示字；`RICH4.EXE` 中亦檢索不到「左鍵」「選擇業務」「右鍵」「右下」等字串（黑體/regular 均找不到）。`rich4_ui_hospital.asm:1124-1154` / `rich4_ui_prison.asm:459-489` 只繪「保釋點數」「%d點」等原版文字，沒有「左鍵點選 右鍵離開」提示。
- 実作（`src/app/main.cpp`）：1) 銀行櫃檯大廳（`renderFrame` BankCounter/BankChairman 分支）刪除以 `drawTextCentered` 繪製的兩行底部提示「左鍵 選擇業務 右鍵/右下 EXIT 離開」（原 7487-7490 行，含影子）；2) 醫院/監獄探視畫面未選取玩家時的自創提示「左鍵點選 右鍵離開」（原 6989-6990 行）刪除，保留點券牌、提示框與選取後按鈕。
- 影響：僅移除自创 UI 文字，不改互動流程；`--bank-at 1 --drive --bank "finish" --sim 1 --bank-card-dx 0 --shot build\shot_m235_counter.png` 截圖確認銀行大廳底部不再顯示提示字；原版大廳仍有 Panel#23.0 場景、EXIT、申請貸款/償還貸款選項卡、右側帳戶卡與日曆。
- 驗證：`bash scripts/build.sh` 成功（既有 warning `src/app/main.cpp:4203` unused `assets`、`:7879` dangling reference `textImage`）；全量 `bash scripts/smoke.sh` → `smoke: pass=136 fail=0`。

## 里程碑 2.36（2026-12-20）死神召唤对话按原版回调重做（rich4_magic_house.asm:2146-2680,2880-3037 / rich4_ui_options.asm:2706-2742）

- 原版依据：投降后 `_rich4_call_god_of_death_callback` 在独立子窗口内运行：WM_401 保存候选数并发 0x405，WM_405 自动显示 #0042「你想召喚死神，\n為你復仇嗎？」（fcn_0044ecb6，台词板 Panel#18.8）；计时器每 100ms 调 `fcn_0044ee18(waitflag)`，等满 2 秒且语音播完才进入 #0043「你要死神附身在誰身上？」；随后进入阶段 4 在 (320,384) 的台词板上显示 Data#2 角色头像（72×72，Y=348，X 表 0x4757d8：2 人 {238,330}、3 人 {211,284,357}），鼠标悬停命中 y∈[346..420]/x∈[x0,x0+72] 时播 UI[0]（ref_0048231a）并画黄色双框 (x0-2,346,76,76)/(x0-1,347,74,74)，移出恢复底板；鼠标左键 DOWN（0x201/双击 0x203）命中后播 UI[1]（ref_00482322），画占卜师 frame2 anchored(182,142)，显示 #0041「天靈靈地靈靈～」并等待语音/2 秒，结束后 KillTimer、`fcn_0045144f(Panel#20,0,0,0,0x3b=59)` 播放施法 FLC 并 Post 结果（选中玩家+1）；右键任意阶段播 UI[3]（ref_00482332，Effect#4）、停语音并返回 0；没有 YES/NO、键盘快捷键、数字姓名列表或「左鍵點選 右鍵放棄」提示。
- 実作：`src/game/board.h` 更新 `surrenderStage` 注释（1=#0042 台词、2=#0043 台词、3=头像选择、4=#0041 台词、5=施法 FLC），新增 `advanceDeathGodDialog()`、`deathTarget()` getter；`src/game/board.cpp` `answer()` 的 SurrenderDeathGod 分支改为无动作，`surrenderCurrent()` 改为 stage=1 + voice42，`advanceDeathGodDialog()` 1→2（voice43）/2→3/4→5，`chooseDeathTarget()` 仅 stage==3 接受（设 target、stage=4、voice41），`finishDeathGodCast()` 要求 stage=5；`src/app/main.cpp` `SurrenderUiState` 改为 `{hoverTarget=-1, lineTime, castTime, castStarted}`，新增 `surrenderUiTick()`（台词阶段累计 2s 且 `!voiceBusy && !voiceQueued` 后推进；施法阶段播 `Panel#20` FLC 与 `Effect#59`，结束时附身死神并破产），重写 askSd 渲染（台词板 #0042/#0043/#0041 20px E0E0E0/202020、stage3 Data#2 头像 + 黄色双框、stage4 frame2@(182,142)、stage5 FLC），移除旧 YES/NO、数字姓名列表和自创提示；交互鼠标按下在 stage3 命中头像即播 UI[1] 并 chooses，右键播 UI[4] + 停语音/清队列 + decline；headless 测试仅 stage3 消费 `--answer` token（n/x 取消、y 第一目标、数字选择）；新增 `--sd-info` 状态打印。
- 验证：`bash scripts/build.sh` 成功（既有 warning `src/app/main.cpp:4203` unused `assets`、`:7917` dangling reference `textImage`）；`--humans 2 --surrender --drive --sd-info` 无头序列确认 stage1(30t)→stage2(150t)→stage3(250t)→选择 2 后 stage4 target=2→cast(420t) stage5→done(520t) `ask=0 stage=0 active=0111 god=0,0,15,0`，取消 `--answer n` 260t `active=0111 god=0,0,0,0`；截图 `build/shot_m236_stage1.png`~`stage4.png`、`shot_m236_cast.png`（施法 FLC）、`shot_m236_done.png`、`shot_m236_decline.png`。
- 已知小差异：回调的 idle 嘴型补丁帧动画已由 M2.37 接入；语音由重构引擎音频层播放（无原版 MCI 同步），仅以 2s 与 voiceBusy/队列门控近似。

## 里程碑 2.37（2026-12-20）死神召唤回调 idle 嘴型补丁 100ms 动画（rich4_magic_house.asm:2321-2437）

- 原版依据：`_rich4_call_god_of_death_callback` 的 WM_TIMER（100ms）在 `state != 5` 时执行 idle 动画：仅当台词计时器 `fcn_0044ef3b() != 0` 或嘴型剩余拍数 `[0x48c3ab] != 0` 时处理；拍数 >0 时递减，归零后以 Panel#18 frame4（闭嘴 60×18）画于 (286,220)；拍数 0 且台词进行中时 `rand()>>11 < 4`（1/4 机率）触发：`rand()&1` 奇数画 frame1 源区 (45,77,60×21) 于 (286,217)，偶数画 frame5（张嘴 60×21）于 (286,217)，随后 `rand()&7` 设剩余拍数（0 改 1）。
- 実作（`src/app/main.cpp`）：`SurrenderUiState` 新增 `animAccum`、`mouthHold`、`mouthState`（0 默认 / 1 frame1 源区 / 2 frame5 / 3 frame4）；新增 `surrenderIdleAnimTick()` 每 100ms 一拍模拟上述逻辑；`surrenderUiTick()` 在 stage 1/2/3（原版 state1/3/4）累积 100ms 拍并调用 idle 动画，stage 4/5（原版 state5 及 FLC）跳过；askSd 渲染在阶段 1/2/3 依次叠加对应嘴型补丁（frame1 源区用 `fb.blit` 的 clip Rect{286,217,60,21}）；新增测试钩子 `--sd-mouth 0..3` 强制显示补丁。
- 验证：`bash scripts/build.sh` 成功（既有 warning `src/app/main.cpp:4203` unused `assets`、`:7917` dangling reference `textImage`）；`--surrender --humans 2 --sim 30 --sd-mouth 0..3` 截图 `build/shot_m237_mouth0..3.png` 与拼接对照 `build/m237_mouth_cmp.png`（默认/源区/张嘴/闭嘴四种嘴型可见）；全量 `bash scripts/smoke.sh` 保持通过。
- 说明：本引擎使用 60Hz 帧步长累积 100ms 拍；随机序列按引擎 `std::rand()`，不保证与原版逐拍一致。

## 里程碑 2.38（2026-12-20）召唤死神对话播放 MIDI08 主题（rich4_magic_house.asm:2764-2772 / 3007-3015 / 12-audio §1.2）

- 原版依据：魔法屋与召唤死神入口均调用 `fcn_004549cf(7)`（MIDI08 主题），对话结束 `Wait_0402_Message` 返回后调用 `fcn_00454bcc` 停止主题并恢复背景；`12-audio.md:59` 明确「魔法屋、召唤死神 → MIDI08」。重构版此前仅对 `AskKind::MagicHouse` 设置主题 8，`SurrenderDeathGod` 对话期间回落背景音乐。
- 実作（`src/app/main.cpp`）：新增 `static bool askingUsesMagicMusic(const Game &game)` 统一判定 `AskKind::MagicHouse` 与 `AskKind::SurrenderDeathGod`；主循环 `wantTheme` 分支改用该 helper 返回 8；`--sd-info` 输出追加 `sd-music: theme=%d`（8 或 0）用于无头验证。
- 验证：`bash scripts/build.sh` 成功（既有 warning `src/app/main.cpp:4203` unused `assets`、`:7962` dangling reference `textImage` 行号偏移）；`--humans 2 --surrender --drive --sd-info --sim 30` → `ask=20 stage=1` 且 `sd-music: theme=8`；`--answer 2 --sim 520` 对话完成 → `ask=0`、`sd-music: theme=0`；`--debug-magic 3:-1 --sd-info --sim 1`（魔法屋）→ `ask=14`、`sd-music: theme=8`。`scripts/smoke.sh` 新增 `deathgod-music-intro`、`deathgod-music-done` 两用例，全量 `smoke: pass=143 fail=0`。
- 说明：实际音频播放路径仍由主题优先级 `audio.setTheme(8)` 驱动，对话结束时由 askKind 清除回背景/节日/其他主题。

## 里程碑 2.39（2026-12-20）路障/地雷/定时炸弹放置播放原版音效（rich4_tool_luzhang.asm / rich4_tool_dilei.asm / rich4_tool_dingshizhadan.asm）

- 原版依据：三支工具成功放置对象后分别调用 `_rich4_play_sound_effect(ref_0048236a/ref_00482372/ref_0048235a)`，对应 `rich4.asm:39750-39905` 音效表的 Effect#33/34/10（路障/地雷/定时炸弹）。
- 実作（`src/game/board.cpp` `pickAt()` m_pickTool 2..4 分支）：放置并 `consumeTool()` 后 `pushSfx(tid == 2 ? 33 : (tid == 3 ? 34 : 10))`。
- 验证：`--skip-setup --seed 12345 --sim 1 --log 0 --tools 2 --usetool 2 --pick 2` 输出 `sfx 33`；tools 3/4 分别输出 `sfx 34` / `sfx 10`。`scripts/smoke.sh` 新增 `tool-place-sfx-roadstop/mine/timebomb` 三用例，全量 `bash scripts/smoke.sh` → `smoke: pass=146 fail=0`。

## 里程碑 2.40（2026-12-20）神明離身播放原版 Effect#54（rich4_gods.asm `_rich4_detach_god`:138-240）

- 原版依据：`_rich4_detach_god` 在玩家不在旅馆/消失/坐牢/住院（`player+0x32` dword 为 0）时执行神明物件回收动画并 `_rich4_play_sound_effect(ref_004823e2)`，对应 `rich4.asm:39750-39905` 音效表的 Effect#54；四种状态任一非 0 时直接移除物件、不播放该音效。
- 実作（`src/game/board.cpp` `Game::detachGod()`）：清除 `godId/godDays` 后，若 `hotelDays/transitDays/prisonDays/hospitalDays` 均为 0 则 `pushSfx(54)`；之后再处理离开台词与坏神反应台词。
- 验证：`--skip-setup --seed 12345 --sim 1 --log 0 --give-god 5 --cards 22 --usecard 22`（送神符送走穷神）输出 `sfx 54`，且 `god=0 godDays=0`；`scripts/smoke.sh` 新增 `god-detach-sfx` 用例，全量 `bash scripts/smoke.sh` → `smoke: pass=147 fail=0`。

## 里程碑 2.41（2026-12-20）工具选择/放置不再显示自创提示气泡（rich4_tool_*.asm）

- 原版依据：各 `rich4_tool_*.asm`（路障/地雷/定时炸弹/机器娃娃/传送机/飞弹/遥控骰子/机器工人/时光机/工程车/核子飞弹等）只在入口调用 `_rich4_player_say` 播角色反应台词，没有 `fcn_0044ecb6`/`fcn_0044fabc`/`fcn_0044ec30` 等提示框调用；放置完成后只执行 `animate_object`/`play_sound_effect`（路障 Effect#33、地雷 Effect#34、定时炸弹 Effect#10）并扣工具数，不会显示「放置了…」气泡。
- 实作（`src/game/board.cpp`）：移除 `Game::useToolId` 的工具 2-4「請選擇放置的道路格子」提示、7/9/13 目标选择提示、11 传送机目标选择提示；移除 `Game::cancelPick` 的传送机取消回退提示与 `Game::pickAt` 的放置完成 `say(nm+" 放置了…")` 气泡。保留入口反应台词与放置音效。
- 验证：`--skip-setup --seed 12345 --sim 0.2 --log 1 --tools 2 --usetool 2` 仅印 `[say p0 f0] 甲我凍咧`；截图 `build/shot_m241_tool2.png` 只显示反应气泡、无自创选择提示。全量 `bash scripts/smoke.sh` → `smoke: pass=147 fail=0`。

## 里程碑 2.42（2026-12-20）卡片/建设目标选择不再显示自创提示气泡（rich4_card_*.asm）

- 原版依据：各 `rich4_card_*.asm` 只通过 `_rich4_player_say` 播角色反应台词，没有 `fcn_0044ecb6`/`fcn_0044fabc`/`fcn_0044ec30` 等提示框；卡片效果失败时原版回传 0，由卡片界面播放错误音（Effect#3），不显示自创失败文字。原版 `select_instance_with_mouse` 只切换鼠标选格，不显示目标/取消提示。
- 实作（`src/game/board.cpp`）：移除 `Game::resolveCompany` 建设服务/免费加盖目标提示；移除 `Game::useCardSlot` 的「請選擇目標（右鍵取消）」、拍卖卡非土地文字（「拍賣卡：此地不是土地」）与无目标文字（「沒有可選的目標」）；移除 `Game::pickAt` 传送机第二阶段「請選擇傳送的目的地（右鍵返回）」提示。保留角色反应台词与卡片/工具音效。
- 验证：`--skip-setup --seed 12345 --sim 0.2 --log 1 --cards 2 --usecard 2` 与 `--cards 8 --usecard 8` 无自创 `[say]` 提示输出；全量 `bash scripts/smoke.sh` → `smoke: pass=147 fail=0`。

## 里程碑 2.43（2026-12-20）移除原版没有的自创操作提示文字

- 原版依据：`RICH4.EXE` 与游戏数据文件（Big5 全文检索）均不存在「點擊或按任意鍵繼續」「按任意鍵繼續」字串；拍卖窗口 `fcn_0043a2dd` 也没有绘制该提示。原版数字键盘/交易输入框使用原生 Panel#21/22 与 Data#517.5 提示框，不显示「Enter 確定 右鍵取消」；原版上架列表也没有「右鍵/Esc 關閉 數字鍵 1-4 切換玩家」提示。
- 实作（`src/app/main.cpp`）：删除拍卖结果显示时的「點擊或按任意鍵繼續」自创提示；删除旧版自绘上架列表的「右鍵/Esc 關閉 數字鍵 1-4 切換玩家」提示与旧价格输入框的「Enter 確定 右鍵取消」提示。保留原有等待/跳过行为、结果文字与键盘/鼠标操作。
- 验证：建置成功（仅有既有警告）；全量 `bash scripts/smoke.sh` → `smoke: pass=147 fail=0`。

## 里程碑 2.44（2026-12-20）遥控骰子选择窗左键按下即选择/错误音/取消，移除悬停音（rich4_ui_use_tool.asm fcn_00446774）

- 原版依据：`rich4_tool_yaokongtouzi.asm` 读 Panel#72，`_rich4_player_say` 后画 frame0 @(92,300)，`Wait_0402_Message(fcn_00446774,0)`；仅有非 0 返回值才 `_rich4_after_player_use_tool(current,8)` 并保存点数。`rich4_ui_use_tool.asm:992-1282` 的回调只处理 WM_401（清选择、SetCursorPos(220,320)）、WM_MOUSEMOVE、WM_LBUTTONDOWN、WM_RBUTTONUP、WM_PAINT，无 WM_KEYDOWN / WM_LBUTTONUP。
- 交互细节：鼠标移动命中 y∈[314,343)、x 起点 104+40i、宽 30（0x1e），进入新骰面时旧格还原 frame0、新格画 Panel#72 frame (i+1)；**无悬停音效**。WM_LBUTTONDOWN（0x201）若选择非 0 → UI[1]（0x482322）并 `Post_0402_Message(点数)`；选择为 0 → Effect#3（0x48233a）且窗口保持。WM_RBUTTONUP（0x205）→ UI[3]（0x482332）并返回 0。原版在左键按下时立即选择，不等待松开。
- 引擎修正（`src/app/main.cpp`）：新增 `diceSelectCellAt(lx,ly)`（`ly>=314 && ly<343`，`c=floor((lx-104)/40)` 再判 `x∈[104+40c,134+40c)`，1..6 对应 c+1）；在鼠标按下分支处理 `AskKind::DiceSelect`：命中 `uiSfx(1)` + `game.chooseDiceNumber(cell+1)`（不播悬停音），未命中 `uiSfx(3)`，`mouseDown=false; continue;`；删除 WM_LBUTTONUP 中 DiceSelect 选择；悬停分支改为只设置 `gDiceHover = diceSelectCellAt(lx,ly)`，移除 `uiSfx(0)`。
- 测试钩子：新增 `--dice-click <x,y>`（`main.cpp` 文件级 `std::string diceClickArg`、解析、headless 在 `debugDiceSelect()` 后模拟左键按下）：命中打印 `dice-click: x=%d y=%d cell=%d chosen=%d error=0` 并调用 `chooseDiceNumber`；未命中打印 `dice-click: x=%d y=%d cell=-1 chosen=0 error=1`。验证：`--skip-setup --seed 12345 --sim 0 --log 0 --dice-ui --dice-click 120,330` → `cell=0 chosen=1 error=0`（`build\shot_m244_hit.png` 选择条已消失）；`--dice-click 100,330` → `cell=-1 chosen=0 error=1`（`build\shot_m244_miss.png` 选择条仍在）；`--dice-hover 2` 截图 `build\shot_m244_hover.png` 高亮第 3 个骰面。
- 冒烟：`scripts/smoke.sh` 新增 `dice-click-hit` / `dice-click-miss` 两例（位于 `deathgod-music-done` 后）；建置成功（仅既有 `main.cpp:4203` unused `assets`、`main.cpp:7971` dangling reference 警告）；全量 `bash scripts/smoke.sh` → `smoke: pass=149 fail=0`。

## 里程碑 2.45（2026-12-20）Shop/FacilityType/Lottery/Research 模态询问窗忽略全局键盘热键

- 原版依据：`rich4_shop.asm:304-370` 的商店窗口过程只处理 0x205/0x401/0x113/0x201/0x202，没有 WM_KEYDOWN；`rich4_event_ui.asm` 的设施类型选单 `fcn_0043fae4` 与研究所研发选单 `fcn_004402d7` 均无 WM_KEYDOWN；`rich4_ui_letou.asm` 乐透选号窗口全文无 WM_KEYDOWN（仅 `:2655 add [0x48c350],0x100` 非消息比较）。这些模态子窗打开时主窗口全局热键（Y/N 确认、视野组切换等）不应生效。
- 引擎问题：`src/app/main.cpp` 的 SDL_KEYDOWN 分发此前只把 MagicHouse/SurrenderDeathGod/Bail/StealPick/PassiveJiaHuoPick/BirthdayCard/DiceSelect 列入“无键盘”空分支；Shop、FacilityType、Lottery、Research 会落入下方一般热键派发：`hkAct==8/9` 会调用 `uiSfx(2/4)` 与 `game.answer(true/false)`（其中 Lottery 会执行 `chooseLotto(-1)` 直接取消选号并播 Effect#4/语音16），`hkAct==6/7` 也会切换视野组并播 UI[1]。
- 实作（`src/app/main.cpp`）：新增文件级 `static bool askKindIgnoresKeyboard(Game::AskKind k)`，把 Shop、FacilityType、Lottery、Research 加入与原 M2.33 相同的无键盘集合（MagicHouse/SurrenderDeathGod/Bail/StealPick/PassiveJiaHuoPick/BirthdayCard/DiceSelect）；KEYDOWN 改为 `if (game.asking() && askKindIgnoresKeyboard(game.askKind()))` 进入空分支，余下热键派发不变。
- 测试钩子：新增 `--ask-key-test`（headless 在 `--shot` 下打印 `ask-key-test: Shop=1 FacilityType=1 Lottery=1 Research=1 MagicHouse=1 SurrenderDeathGod=1 Bail=1 StealPick=1 PassiveJiaHuoPick=1 BirthdayCard=1 DiceSelect=1 LandBuy=0 BankAtm=0 BankCounter=0 StockAmount=0`）；`scripts/smoke.sh` 新增 `ask-key-test` 用例。
- 验证：建置成功（仅既有 `src/app/main.cpp:4203` unused `assets`、`src/app/main.cpp:7971` dangling reference 警告）；`ask-key-test` 探针全项符合预期；全量 `bash scripts/smoke.sh` → `smoke: pass=150 fail=0`。

## 里程碑 2.46（2026-12-20）乐透选号窗左键按下选号、无悬停音效、右键单一取消音（rich4_ui_letou.asm fcn_0042f7fc）

- 原版依据：`rich4_ui_letou.asm` 的选号窗口过程 `fcn_0042f7fc`（消息分发 560-599）只处理 0x201/0x203→`loc_0042fe8c`、0x205→`loc_0043003d`、0x401、0x405/0x406、0x113、0xf；没有 WM_MOUSEMOVE（无悬停高亮与悬停音 UI[0]）、没有 WM_LBUTTONUP、没有 WM_KEYDOWN。`loc_0042fe8c` 在左键按下（含双击）时判定闭区间 x∈[30,606]、y∈[271,463]（+0x1e..+0x25e、+0x10f..+0x1cf），列 `(x-30)/64`、行 `(y-271)/48`，每行 9 格，号码 `row*9+col+1`；已售格忽略，未售格写 owner、现金-1000、奖池+1000、PostMessage(0x406,wParam=3) 并播 `ref_0047566b`（Effect#31）；无通用 UI[1] 点击音。右击 `loc_0043003d` 播 `ref_00482332`（UI[3]/Effect#4）后 PostMessage(0x406,wParam=5)。
- 引擎修正（`src/app/main.cpp`）：
  - 新增 `lotteryTicketNumberAt(lx,ly)`（闭区间命中与每行 9 格换算，返回 1..36 或 0）。
  - 鼠标左键按下在死亡之神分支后新增 `AskKind::Lottery` 分支：命中未售号码即调用 `game.chooseLotto(number)`（其内部 `pushSfx(31)`/#0014 语音与台词保持），不播通用点击音，吞掉按下事件（`mouseDown=false; noDismissUntil=...; continue;`）；已售/界外点击无动作，窗口保持打开。
  - 删除 mouse-up 的 Lottery 选号处理（仅吞掉松开事件）；删除悬停分支中的乐透高亮与 `yesHover=200+n`，并将 Lottery 从 `gridAsk` 悬停音集合移除；右键链新增 `AskKind::Lottery` 分支只调用 `game.answer(false)`，避免外层 `uiSfx(4)` 与 `chooseLotto(-1)` 内部 `pushSfx(4)` 重复。
- 测试钩子与冒烟：新增 `--lottery-click <x,y>`（headless 在 `eventArg` 后模拟左键按下并打印 `lottery-click: x=34 y=295 number=1 owner=1 pool=1000 asking=0 error=0`）；`scripts/smoke.sh` 新增 `lottery-click-hit` / `lottery-click-sold` / `lottery-click-miss` 三例。验证：`--event 9 --lottery-click 34,295` → `lottery-click: x=34 y=295 number=1 owner=1 pool=1000 asking=0 error=0`（`build\shot_m246_hit.png` 购买成功）；`--ticket 0:1 --event 9 --lottery-click 34,295` → `number=1 owner=1 pool=1000 asking=1 error=1`（`build\shot_m246_sold.png` 窗口保持）；`--event 9 --lottery-click 20,260` → `number=0 owner=0 pool=0 asking=1 error=1`。建置成功（仅既有警告）；全量 `bash scripts/smoke.sh` → `smoke: pass=153 fail=0`。

## 里程碑 2.47（2026-12-20）生日/搶奪共享選卡窗對齊原版：無通用點擊音、右鍵取消、生日跳過給卡者（rich4_ui_use_card.asm fcn_004413ec / fcn_0044c3b7）

- 原版 `rich4_ui_use_card.asm` 共享選卡窗 `fcn_004413ec` 在按下/右鍵路徑皆無 `_rich4_play_sound_effect`；生日 `fcn_0044c3b7`／搶奪呼叫方在共享窗返回 0 時跳過當前給卡者（`++m_birthGiverPos; startBirthdayAsk();`）並取下一人。
- 實作：`src/game/board.h` 新增 `cancelBirthdayCard()`；`src/game/board.cpp` `answer()` 的 `BirthdayCard` 否答改呼叫 `cancelBirthdayCard()`；`src/app/main.cpp` 刪除生日/搶奪卡片/搶奪道具三處按下 `uiSfx(1)`，右鍵 `StealPick`/`BirthdayCard` 僅取消（無音效），無頭 `--answer n|x` 呼叫取消。
- 驗證：建置成功（僅既有警告）；`--skip-setup --seed 12345 --sim 0 --log 1 --give-card 1:1 --fate 5 --shot build/shot_m247_bday.png` 顯示「向孫小美收一張卡片」與均富卡；`--sim 1 --drive --answer n` 關閉詢問並保留卡片；`--give-card 0:13 --give-card 1:1 --usecard 13 --drive --answer n --sim 1` 可取消搶奪窗。

## 里程碑 2.48（2026-12-20）移除时光机/载具/遥控骰子自创提示气泡（rich4_tool_*.asm）

- 原版 `rich4_tool_shiguangji.asm:29-31` 只在入口调用 `_rich4_player_say`，随后 `_rich4_restore_last_state` 返回 0 时直接退出，不显示「沒有可回到的過去」或「時光倒流！」；`rich4_tool_jiche.asm`/`rich4_tool_qiche.asm`/`rich4_tool_gongchengche.asm` 也只有入口 `_rich4_player_say` 反应台词；遥控骰子选点窗（Panel#72）没有「請選擇骰子點數」文字。
- 实作：`src/game/board.cpp` `Game::useToolId` 删除：机车/汽车/工程车 AI 额外 `say("使用了…")`；时光机失败/成功 `say("沒有可回到的過去"/"時光倒流！")`；遥控骰子 `m_askText` 设置；default 分支的「暂未实现」气泡与未使用的 `nm` 局部变量。保留入口 `toolReactionLine` 反应台词。
- 验证：建置成功（仅既有警告）；`--give-tool 0:10 --usetool 10 --log 1` 无自定义气泡；`--usetool 8 --log 1` 仅输出入口反应台词 `搖幾點卡好？`，无额外提示。全量 smoke → pass=153 fail=0。

## 里程碑 2.49（2026-12-20）移除传送机/导弹/工程车工具效果的自创气泡（rich4_tool_chuansongji/feidan/hezifeidan/jiqigongren.asm）

- 原版 `rich4_tool_chuansongji.asm`、`rich4_tool_feidan.asm`、`rich4_tool_hezifeidan.asm`、`rich4_tool_jiqigongren.asm` 只在入口调用 `_rich4_player_say`（反应台词），其余为选目标/动画/音效/状态处理，没有自创文字气泡。
- 实作：`src/game/board.cpp` 删除 `ApplyTeleport` 的 4 处「傳送機：…」气泡、`applyMissile` 的「飛彈／核子飛彈轟炸！」气泡、`pickAt` 工具9 的地块/设施升级与建立设施文字气泡（5 处），并移除未使用的 `nm` 局部变量；保留入口 `toolReactionLine` 与原有音效/动画。
- 验证：建置成功（仅既有警告）；全量 `smoke.sh` 通过（`pass=153 fail=0`）。

## 里程碑 2.50（2026-12-20）被动卡宣告框与人类确认/选择流程对齐原版（rich4_card_passive.asm / fcn_00441f73、00440ba8、00440cac、00440e1a）

- 原版 `rich4_card_passive.asm`：`_rich4_try_use_card_mianzuika`/`mianfeika`/`jiahuoka`/`fuchouka` 在发动时先用 `fcn_00441f73` 显示卡片宣告框（Data#517.5 框锚 (220,129)、16px 居中文字、Data#570+卡号大图 (138,200)、Effect#62、等待 1500ms；左键/右键松开或 WM_KEYDOWN 提前结束），之后才进入普通消息框（fcn_00440cac，框锚 (220,140)，无卡图）或人类询问窗；人类嫁禍单候选使用是/否确认 `fcn_00440ba8("是否嫁禍給%s？")`，多候选使用 `fcn_00440e1a("請選擇嫁禍對象...")`，免费卡询问 `"%s\n\n是否使用免費卡？"`；AI 嫁禍卡在宣告后显示 `fcn_00440cac("嫁禍給%s！",1500)`；免罪/復仇宣告后直接消耗并触发持卡者/对象反应台词。原版多候选选人后不显示额外「嫁禍給X！」消息（仅 AI 路径显示）。
- 实作：`src/game/board.cpp` 被动卡函数改为 `pushPassiveAnnounce(cardId, text)`：免罪 21 `X\n\n免罪卡生效！`；免费 20 `使用免費卡`；AI 嫁禍 19 先 `X\n\n嫁禍卡生效！` 再 `嫁禍給Y！`；人类 `beginJiaHuoPrompt` 先宣告 19 再设 `PassiveJiaHuo`/`PassiveJiaHuoPick`，免费卡人类询问使用原版文案 `阿土伯\n\n是否使用免費卡？`；`answerPassiveFree`/`chooseJiaHuoTarget` 补齐 cardReaction（免罪/免费/嫁祸持卡者与目标、復仇卡 18 反应）并移除自创 `say/pushNotice` 被动卡提示；`cardReaction` 仍按 15-reactions §2 查表。
- `src/app/main.cpp`：新增全局被动卡宣告状态 `gPassiveAnnounce/gPassiveAnnounceCardId/gPassiveAnnounceText` 与待播队列 `gPassiveAnnouncePending`（从 `Game::takePassiveAnnounceEvents()` 收集），1500ms 定时/左键松开/右键松开/WM_KEYDOWN 结束；宣告期间暂停 `game.update` 与反应台词轮询，等宣告播完后再处理后续排队宣告/反应；渲染 Data#517.5 框、16px 文本（fcn_00441f73 锚 y=129 带卡图，普通消息锚 y=140）、Data#570+id RGB555 卡图裁剪 RECT(0,40,440,480)；宣告期间隐藏 `PassiveFree`/`PassiveJiaHuo`/`PassiveJiaHuoPick` 的询问 UI（`askHiddenByPassiveAnnounce`），避免公告与 YES/NO 或选人框重叠。新增 `--passive-info`（打印 ask kind/text/card 数）与 `--passive-announce-test <cardId|0>` 调试/截图钩子；帮助文本补上 `--passive-announce-test`。
- 验证：建置通过；`--passive-info` 与截图 `build/shot_m250_jia_single_ask.png`、`build/shot_m250_jia_multi.png`、`build/shot_m250_ann_free.png`、`build/shot_m250_ann_jia19.png`、`build/shot_m250_ann_jia0.png` 分别验证人类单候选确认、多候选选择、免费卡/嫁祸卡宣告框与普通消息框（宣告期间询问窗隐藏）；`--settle-land 1 --cards 19` 与 `--drive --answer 2 --log 1` 验证人类嫁祸目标选择、持卡消耗与费用转移；`--passive-free-ask`、`--passive-jiahuo-single-ask`、`--passive-jiahuo-multi-ask`、`--passive-free-announce`、`--passive-jiahuo-announce` 五个冒烟用例加入 `scripts/smoke.sh`，全量 → `pass=158 fail=0`；README 里程碑与状态更新到 2.50。
## 里程碑 2.51（2026-12-20）主动卡片反应/公告按原版对齐（rich4_card_*.asm）

- 原版依据：逐张核对 `rich4_card_*.asm` 与 `15-reactions.md`：主动卡使用 `_rich4_player_say` 播角色反应（face/mode 表），不使用引擎自创提示气泡；均富/转向/改建/天使/恶魔/涨价/查封等在成功/使用路径播卡主台词；请神符/送神符失败静默；查税（卡26）成功用 `fcn_00440cac("抽取%s\n\n%d元稅金！",1500)` 消息框并让被抽者播 victim 台词；红卡/黑卡（24/25）人类 `player_say` 后进入股市，AI 用 `fcn_00440cac("對%s使用%s！",1500)`，选股/消费由股市流程决定；梦游（16）按原版对目标播放 `event[21]` 台词/语音并设置 5 天梦游，可被免罪/嫁祸/復仇；抢夺（13）卡主台词在目标选择前播，取消不消耗，成功后受害者播 `card[2][13]`。
- `src/game/board.cpp`（`applyCardEffect`/`applyCardTarget`/`pickAt`/`chooseStealCard`/`chooseStealTool`）：移除卡1/3/6/7/9/10/13/15/16/22/23/26/27/28 等的自创 `say`；补齐 cardReaction（卡1 face3、卡6 自身与转向目标、卡7 face3、卡9 face3、卡10 face0、卡13 卡主与 victim、卡15 恒消耗并播 face3、卡16 用户与 victim `event[21]`、卡22/23 仅成功 face0、卡26 用户与被抽者、卡27/28 face0）；卡3 现金不足、卡26 查税结果改用 `pushPassiveAnnounce(0, text)` 普通消息框（无卡图、1500ms），查税金额按原版四舍五入规则与 payer 名字；卡24/25 在 `useCardSlot` 先入队用户台词，`stockCardPick` 仅 AI 推送「對X使用紅卡/黑卡！」并消费，人类静默；卡13 无卡/道具时不再显示自创失败文字；保留 `cardReaction` 查表与原版卡图/音效。
- `src/app/main.cpp`：`--reaction-peek` 移到 `--pick` 处理之后以便检查目标卡的 reaction；新增 `--stand-land <idx>` 让无头测试站到指定土地（ref=2000+idx）；沿用 `gPassiveAnnounce` 的消息框通路（cardId=0 时 Data#517.5 文本居中，不画卡图）。
- 验证：建置成功（仅既有 `main.cpp:4204` unused `assets`、`main.cpp:7994` dangling-reference 警告）；`--reaction-peek` 核对卡9/10/13/15/16/24/25/26/27/28/22 输出与原版 face/文本一致（如卡13 `我是賊仔賊公會|的會長！`、卡16 `有魂無體|親像稻草人～`、卡26 `抽取孙小美||20000元稅金！`、AI 红卡 `對中国信托使用红卡！`）；`scripts/smoke.sh` 新增 9 个 `card-msg-*` 用例（位于被动卡用例后、压力测试前），全量 → `smoke: pass=167 fail=0`；README 状态更新到 2.51。
- 已知范围：本轮只覆盖上述主动卡；原版执行引擎内的其它自创 `say`（银行/商店/新闻/命运/事件等旧路径）不在本轮范围；红卡/黑卡 AI 测试需用开市日（如 `--date 2026-12-21`）。

## 里程碑 2.52（2026-12-20）主动卡 reaction 表情逐项对齐

- 原版依据：`rich4_card_guaishouka.asm:67,191` 与 `rich4_card_chaichuka.asm:72,291` 的 `_rich4_player_say` 均以 `push 0` 调用使用者，face=0；受害者（地主）均为 `push 1`，face=1。拆除卡对道路物件的分支（chaichuka.asm:202-246）不触发 victim 台词，使用者台词仍按脚本在入口后播报（face=0）。
- `src/game/board.cpp`：卡11 怪獸、卡12 拆除的使用者 `cardReaction` 由 `face=3` 改为 `face=0`（含陆地、设施与道路物件共 5 处：3930/3943/3957/3966/3983 行附近）；victim 调用保持 `face=1`。随后逐项核对卡4/5/8/10/13/14/16/17/26/27/28/29/30 的 face/mode 与调用顺序，均与原版脚本/15-reactions 表一致，无需改动。
- 验证：构建通过（仅既有 main.cpp 警告）；`--reaction-peek` 输出：卡11 `active=1 player=0 face=0 text=拆掉\|重蓋卡緊啦！`，卡12（陆地/道路物件）`active=1 player=0 face=0 text=拆厝喔！`；`scripts/smoke.sh` 新增 `card-msg-monster-user`、`card-msg-demolish-user`、`card-msg-demolish-object-user` 三个用例，全量 → `smoke: pass=170 fail=0`；README 状态更新到 2.52。

## 里程碑 2.53（2026-12-20）魔法屋施法消息对齐原版（rich4_magic_house.asm fcn_00431caa）

- 原版 `fcn_00431caa` 对每个目标玩家先 `sprintf("%s\n\n", name)`，再接对应法术名或「得到%s！」等结果，通过 `fcn_00440cac` 显示 1500ms 普通消息框（Data#517.5 无卡图）；魔法 2/4 等在高亮效果前显示法术名，魔法 5/9（升级/拆除）仅在空闲且站在土地/设施上时显示并随后让目标说「？？？...」，魔法 6 在发卡后显示「得到X！」，魔法 11 显示「拍賣當格土地」并进入拍卖。
- `src/game/board.cpp` `Game::applyMagic` 全部改用 `pushPassiveAnnounce(0, text)`（普通消息框）：0 賣卡、1 抽命运、2 坐牢、3 定身、4 存款、5 升级、6 随机卡（「得到卡名！」）、7 转向、8 卖道具、9 拆除、10 住院、11 拍卖。5/9 增加原版 `idle` 与节点 2000..6000 前置判定并在非询问阶段补「？？？...」反应；11 记录 `m_aucPostSayPlayer`，拍卖结束由 `auctionDismiss` 补目标反应；`resolveMagicHouse` 的 AI 组别/法术消息改为普通消息框。`src/game/board.h` 增加 `m_aucPostSayPlayer`。
- `src/app/main.cpp` 将 `--stand-land` 处理移到 `--debug-magic` 之前，便于测试站地施法。
- 验证：构建通过（仅既有警告）；`--skip-setup --auto 1 --seed 12345 --debug-magic 0:2/4/6/8/11` 分别输出 `passive-announce card=0 text=阿土伯||立刻坐牢三天/存入所有現金/阿土伯||得到…！/變賣所有道具/拍賣當格土地`；`--stand-land 1 --debug-magic 0:11 --shot` 成功进入拍卖并显示「拍賣當格土地」；`scripts/smoke.sh` 新增 6 个 `magic-msg-*` 用例（含 `magic-msg-auction`），全量 → `smoke: pass=176 fail=0`；README 状态更新到 2.53。

## 里程碑 2.54（2026-12-20）商店赠品与买卖消息对齐原版（rich4_shop.asm / fcn_0044f230）

- 原版依据：`rich4_shop.asm:1908-1986` 只在商业企业（ref 6001..7999）的 controller 为当前玩家时触发赠品：`rand()&1` 选 `rich4_receive_random_tool`/`receive_random_card`，以 `fcn_00440cac("歡迎董事長光臨\n\n送您%s！", 1500ms)` 显示普通消息框，再调用 `fcn_0044f230(player, price)` 按价值阈值播报角色反应（`>100` 用 event 台词0，`>50` 随机0/1，`>0` 用台词1）；商店购买/出售路径没有 `fcn_00440cac` 或 `_rich4_player_say` 自创提示，只有原版语音与界面数值更新。`rich4_tool_utils.c:43-63` 的 `receive_random_tool` 在栏位已满/无库存时可能不实际入库但仍在有可用工具池时返回工具编号，原版赠品流程仍会显示消息。
- `src/game/board.cpp`：`Game::resolveShop` 赠品分支改用 `pushPassiveAnnounce(0, "歡迎董事長光臨\n\n送您<名>！")`，按 `toolPrice`/`cardPrice` 分档调用 `eventReactionLine(m_current, 0, line)`；`shopBuyCard`/`shopBuyTool`/`shopSellCard`/`shopSellTool` 移除全部自创 `say`（点券不足、栏位已满、库存送完、购买/卖出摘要），保留原版 `enqueueVoice` 语音、扣点券、物品入库/出库与营业额更新。
- 测试：`src/game/board.h` 增加 `debugSetShopOwner`；`src/app/main.cpp` 增加 `--own-shop C:O` 测试参数。`--newgame --players 2 --skip-setup --seed 12345 --log 1 --own-shop 1:1 --shop-at 1 --shop leave --sim 1 --shot` 输出 `passive-announce card=0 text=歡迎董事長光臨||送您路障！` 及 `log: [say p0 f0] 歹勢啦！`（固定 `--date 2026-12-19` 下）；`--drive --give-points 0:500 --shop-at 1 --shop 'card:0;tool:0;sellcard:0;selltool:1;leave'` 后点券变化且无 `log: [say`。`scripts/smoke.sh` 新增 `shop-gift-announce`、`shop-gift-reaction`、`shop-buy-sell-messages`，全量 → `pass=179 fail=0`；README 状态更新到 2.54。

## 里程碑 2.55（2026-12-21）股市消息对齐原版（rich4_ui_stock.asm / rich4_ai_stock.asm）

- 原版依据：`rich4_ui_stock.asm` 人类买卖按钮在涨/跌停时调用 `fcn_00440cac(0x464088/0x464097, 0x800003e8)`，`fcn_00440cac` 的高位标志使消息框与文字右移 100px；停牌、配额为 0、无持股等路径无消息/无通用错误音。`rich4_ui_stock.asm:1298/1398` 在 `eip1/eop1==0` 时不显示消息。`rich4_ai_stock.asm:672/1372` 以 `sprintf("%s\n\n買進%s%d張")` / `"賣出"` 调 `fcn_00440cac(..., 1500)`；`rich4_ui_stock.asm` 买卖、认购、分红流程无 `_rich4_player_say`。
- `src/game/board.h`：`PassiveAnnounce` 结构现含 `cardId/text/durationMs/xOffset`，`pushPassiveAnnounce` 支持可配置时长与 x 偏移，`takePassiveAnnounceEvents` 返回新结构；新增 `stockSuspended(slot)` 与可选平均成本的 `debugGiveStock(pi,slot,shares,avgCost)`。
- `src/game/board.cpp`：删除 `buyStock`/`sellStock`/`companySubscribe`/`stockDividends` 全部自创 `say`（分红保留 Effect#61 与结算面板）；`aiStockBuy`/`aiStockSell` 在每笔成交后推入普通公告「玩家名\n\n買進/賣出+名+張數張」（1500ms）。
- `src/app/main.cpp`：`gPassiveAnnounce` 支持 duration/xOffset；cardId=0 普通消息框使用全宽 clip 避免右移框截断；新增人类股市按钮处理：停牌/无持股/限额 0 静默，涨跌停 1 秒右移 100 消息框；`--stock-ui-buy`、`--stock-ui-sell`、`--stock-msg-test`、`--ai-stock-sell-test` 测试钩子。
- 验证：`--date 2026-12-18 --newgame --players 2 --stock-set 0:110:100:1:0 --stock-ui-buy 0` 输出涨停消息（dur=1000,xo=100）；跌停卖出、停牌静默、AI 卖出公告（`--stock-give 1:11:10:10 --stock-set 11:100:100:0:0 --ai-stock-sell-test 1`）均通过；`scripts/smoke.sh` 新增 `stock-msg-*` 与 `stock-ui-*` 共 6 用例，全量 → `smoke: pass=185 fail=0`；README 状态更新到 2.55。

## 里程碑 2.56（2026-12-21）交易公布栏购买消息对齐原版（rich4_ui_sale.asm / fcn_00424502）

- 原版依据：`rich4_ui_sale.asm:1691` `fcn_004255da` 对现金不足/道具栏满/卡片栏满仅在人类（`byte [player+21]==1`）调用 `fcn_00424502(msg,1)` + `fcn_004528b9(1500)` + `fcn_00424620()`；AI 静默。原始字符串 ref_00463e50「您的現金不足！」、0x463e5f「恭喜您獲得經營權！」、0x463e72「道具欄已滿\n\n無法購買！」、0x463e89「卡片欄已滿\n\n無法購買！」。`fcn_00424502(text,flag)`：flag0 顶 y=42，flag1 顶 y=196；框 x=227..413、高 88，框体 Panel#73 frame5（184×88）@(227,top)，文字 16px 深色对齐居中 x=320、y=top+0x2c。
- `src/game/board.h`：`PassiveAnnounce` 新增 `style`（0=普通/卡片消息框，1=交易消息框）；`pushPassiveAnnounce` 参数追加 `style=0`。
- `src/game/board.cpp`：`Game::tradeBuy` 四条失败消息仅人类玩家调用 `pushPassiveAnnounce(0, text, 1500, 0, 1)`，AI 静默；移除自创 `say` 气泡。
- `src/app/main.cpp`：`gPassiveAnnounce` 携带 style，非零时绘制 Panel#73 frame5 @(227,196) 并居中绘制文字（16px）；新增 `--trade-msg-test <1..4>` 与 `--trade-buy` 调试钩子。
- 验证：构建通过（仅既有警告）；手工验证现金不足/道具栏满/卡片栏满/经营权消息与 AI 静默；`scripts/smoke.sh` 新增 6 个 `trade-msg-*` 用例，全量 → `smoke: pass=191 fail=0`；README 状态更新到 2.56。

## 里程碑 2.57（2026-12-21）神明消息对齐原版（rich4_gods.asm / fcn_00440cac）

- 原版依据：`_rich4_attach_god`（rich4_gods.asm）在神明附身 FLC（Data#540+，`fcn_0040e2a2` 底部 28px 白字 2400ms）之前显示普通消息框 `fcn_00440cac(...,1500)`：gid3「小福神附身\n\n得到%s！」+随机卡（`fcn_0044f230` 卡反应），gid4「大福神附身\n\n得到%s及%s！」+两张卡反应，gid7「小衰神附身\n\n遺失%s！」（无卡跳过消息），gid8「大衰神附身\n\n遺失一半卡片！」（无卡不显示消息）；gid10/12 无此消息。坏神反应 `_rich4_player_say(face2,event_strings+88)` 只在 gid5/6/7/8/15；`_rich4_detach_god` 的 `event_strings+92` 也只限 5/6/7/8/15。
- `src/game/board.cpp`：`attachGod` 用 `pushPassiveAnnounce(0, fmt, 1500)` 替换自创 `say`（小福神/大福神/小衰神/大衰神）；大衰神无卡、小衰神无卡静默；小福神/大福神发卡后按卡价调用与商店相同的 `fcn_0044f230` 价值反应（>100 / >50 随机二选一 / >0）；礼物/宝箱保持原 FLC/台词；坏神反应条件改为 5/6/7/8/15。`detachGod` 移除自创 `say`，仅保留 Effect#54、坏神离身 reaction（5/6/7/8/15）与土地公/伙伴落地。
- `src/app/main.cpp`：`godFxText` 改写为与原版一致的神明附身台词（9 小天使「我可以讓你投資事半功倍！」、10 小惡魔「嘿嘿嘿嘿...你慘了！」/「被我盯上，你完蛋了。」、12 土地公「我那會知影？...」、15 死神「嘿嘿嘿嘿...你慘了！」/「還不快把地契交出來！」）；新增 `--god-msg-test <gid>` 调试钩子（直接打印 `god-msg` 事件与 `god-msg-fx`）。
- 验证：构建通过；`--god-msg-test` 验证 gid3/4/7/8 消息格式、gid15 无消息仅 FLC；`--give-god 5 --cards 22 --usecard 22 --reaction-peek` 得 face2「啊！悽慘落魄∼」；`scripts/smoke.sh` 新增 5 个 `god-*` 用例，全量 → `smoke: pass=196 fail=0`；README 状态更新到 2.57。

## 里程碑 2.58（2026-12-21）土地/设施购买升级消息对齐原版（rich4_player_core_actions.asm）

- 原版依据：`rich4_player_core_actions.asm` 土地/设施购买与升级路径在现金不足时调用 `fcn_00440cac(ref_0046398b, 1500)`（0x46398b「您的現金不足！」）并返回；成功路径无 `_rich4_player_say` 气泡，无土地的购买成功提示（保留 SFX 49/50 与原版询问框）。人类/电脑流程均不出现自创成交文案。
- `src/game/board.cpp`：`settleLand` 无主地/自有地升级、`settleFacility` 无主设施/自有设施升级的 5 处 `say("现金不足！")` 改为 `pushPassiveAnnounce(0, "您的現金不足！", 1500)`；删除人类确认后的购买/升级成功 `say`、`chooseFacility` 与 `freeBuildAt` 建设/免费升级成功 `say`、AI 购买/升级/建设的成交 `say`；保留 `pushSfx(49/50)`、同街/升级反应与神明加盖提示。
- `src/app/main.cpp`：新增 `--set-cash P:N` 测试钩子（在 `--set-deposit` 前应用；`src/game/board.h` 的 `Game::player()` 直接设置现金）；保留原有 `--own-land`/`--own-fac`/`--settle-land`/`--settle-fac`。
- 验证：`--newgame --players 2 --fund 5 --skip-setup --seed 12345 --sim 1 --log 1 --set-cash 0:100 --own-land 1:0:5 --settle-land 1` 输出 `passive-announce card=0 text=您的現金不足！`；升级现金不足（`--drive --answer y`、`--own-land 1:1:1`）、设施购买/升级现金不足同样输出该框；土地升级成功（`--fund 1`、`--own-land 1:1:1`）→ `landstate: L1[o1 lv2`、设施升级成功（`--own-fac 1:1:1:1`）→ `facstate: F1[o1 lv2 t1`，均无 `log: [say`。新增 5 个 `land-*`/`facility-*` 冒烟用例；全量 `scripts/smoke.sh` → `pass=201 fail=0`（longrun 基线因移除气泡停顿而更新）。

## 里程碑 2.59（2026-12-21）银行消息对齐原版（rich4_ui_bank.asm / rich4_ui_bank_atm.asm / rich4_player_core_actions.asm）

- 原版依据：`rich4_ui_bank_atm.asm` `_rich4_ui_bank_atm_entry`(5053) 先检 `bankRejectDays`，非 0 显示 ref_00464bed「銀行拒絕往來\n\n還剩%d天！」1000ms 后返回；人类 `bankStopDays!=0` 在 ATM 打开时显示 ref_00464ad5「銀行暫停放款\n\n還剩%d天！」1500ms。`rich4_ui_bank.asm` `_rich4_ui_bank_entry` 人类分支（1974）在柜台窗口打开时以 `fcn_00440cac` 带 0x800005dc（右移 100px）显示同一暂停放款文案 1500ms；AI 分支还款/贷款成功用 ref_00464af5「%s\n\n償還銀行貸款\n\n%d元」/ ref_00464b0c「%s\n\n向銀行貸款\n\n%d元」（1500ms，金额取扣款/放款前贷款与本次贷款）。每回合开始 `fcn_00436a5a`（`rich4_player_core_actions.asm:4110`）：到期日 d<=0 显示 ref_00464b2c「貸款到期日\n\n強制執行！」1500ms 后 `fcn_00433bd8` 并清零 loan/loanDue，d==1 ref_00464b43「距貸款到期日\n\n還剩１天！」，d==2 ref_00464b5c「距貸款到期日\n\n還剩２天！」，d==3 仅人类特殊窗口（未实现）。`fcn_00436b0a`：银行资金不足经营者垫付 ref_00464b75「銀行資金準備\n\n不足%d元\n\n由經營者%s墊付！」2500ms；经营权易主 ref_00464b9e「銀行經營權易主！」1500ms + ref_00464baf「%s\n\n強制償還%d元\n\n銀行特別融資！」1500ms。
- `src/game/board.cpp`：`applyBankTurnStart` 的到期提醒由 `say` 改为 `pushPassiveAnnounce(0,...,1500)`，d<=0 在 `forceLoanRepay` 后强制清空 `loan/loanDue`，d==1/2 使用全角１/２，移除 `!p.ai` 限制，d==3 静默；`resolveBank` 拒绝往来改为 1000ms 消息框后直接返回，人类暂停放款在打开 `BankAtm` 前推 1500ms 消息框；`aiBankCounter` 还清/新贷款分别推 1500ms 原版文案（还清金额取还款前 loan）；`bankFinishAtm` 暂停放款时推 1500ms、xOffset=100 提示；`financeReserve` 改 2500ms 原版资金准备文案（修正「墊付」）；`financeRecall` 每条改为 1500ms 经营权易主与特别融资追回消息框；同步修正银行相关繁体字（銀行/拒絕/櫃台/強制執行/貸款）。
- `src/app/main.cpp`：新增 `--set-bank-reject N`、`--set-bank-stop N` 测试钩子（在 `--setloan` 应用处附近提前设置当前玩家状态，便于 `--bank-at` 在 sim 循环前触发消息）；`--bank-at`/`--bank` 脚本路径与既有银行 UI 保持不变；headless sim 循环打印 `passive-announce`，debug 截图专属分支不会把消息推入显示状态（与 M2.58 相同机制，测试以打印事件为准）。
- 验证：构建通过（仅既有 warning）；`--newgame --players 2 --skip-setup --seed 12345 --sim 1 --setloan 5000 0/1/2` 分别输出「貸款到期日||強制執行！」「距貸款到期日||還剩１天！」「距貸款到期日||還剩２天！」，d=3 无消息；`--set-bank-reject 5 --bank-at 1` 输出「銀行拒絕往來||還剩6天！」（`bankDaysLeft` 按原版存储偏置 +1）；`--set-bank-stop 1 --bank-at 1` 与 `--bank finish` 分别输出 ATM 入口/柜台两次暂停放款提示；`--auto 1 --setloan 5000 10` 输出「阿土伯||償還銀行貸款||5000元」、`--fund 5 --auto 1` 输出「阿土伯||向銀行貸款||5000元」；`--company-set 1:2:7:0 --set-sfin 1:100000 --bank-at 1 --drive --bank "withdraw:10000;leave"` 输出「銀行資金準備||不足10000元||由經營者孙小美墊付！」。新增 11 个 `bank-msg-*` 冒烟用例；全量 `scripts/smoke.sh` → `pass=211 fail=0`；README 状态更新到 2.59。

## 里程碑 2.60（2026-12-21）生日卡消息对齐原版（rich4_fortune.asm）

- 原版依据：`rich4_fortune.asm` `fcn_0044c3b7`(1084-1264) 在收卡循环中对人类给卡者调用原版共享选卡窗口 `fcn_0044192a`（标题 `向%s收一張卡片`），每个给卡者随机/选一张后转移；收完只要至少收到一张卡（`edi != 0`），调用 `fcn_0041d476(0,0,3)` 刷新画面，随后 `_rich4_player_say(_rich4_current_player, 0, event_strings[char*? + rand()&1])` 播放一次 event[0|1] 角色台词，**没有**「生日快樂 收到N張卡」消息框或气泡。人类与电脑当前玩家路径均是如此。
- 代码改动 `src/game/board.cpp`：`finishBirthdayAsk()`(约2852) 与 `resolveFate()` case 5 的电脑收卡循环结尾(约7691) 删除 `say("生日快樂 收到 ... 張卡", 1.6)`，只保留 `eventReactionLine(current, 0, nextRandom() & 1)`；原版选卡窗口标题与其他行为不变。
- 验证：构建通过（仅既有 warning）；`--newgame --players 2 --skip-setup --seed 12345 --fate 5 --give-card 1:1 --drive --answer 0 --sim 2 --log 1 --shot` 输出仅 `log: [say p0 f0] 歹勢啦！`（无「生日快樂」）；`--auto 1 --fate 5 --give-card 1:1 --sim 2 --log 1` 输出仅 `log: [say p0 f0] 福氣啦！`（无「生日快樂」）。
- 冒烟：在 `scripts/smoke.sh` 的 8j 之后增加 `birthday-msg-human-say-only` 与 `birthday-msg-ai-say-only` 两个自定义断言（存在 `^log: [say p0 f0]` 且无「生日快樂」）；全量 `scripts/smoke.sh` → `pass=213 fail=0`；README 状态更新到 2.60。

## 里程碑 2.61（2026-12-21）原版新闻窗口（rich4_news.asm fcn_0044b6df / csrc/news.c news_events）

- 依据 `rich4_news.asm:3836-3978`、`rich4_news.asm:1020/2430/2869` 与 `csrc/news.c:111-151`：显示 Panel#66 frame0 440×480 NEWS 底图；Data#(441+news) 为 388×251 raw555 新闻图，贴到 (25,44)；6 类 28px 白字黑影标签贴 (24,8)；36 条分类表：0..5=無責任新聞，6..13=政府公告，14..15=社會新聞，16..17=路況報導，18..21=氣象報導，22..35=財經新聞。原版 `fcn_004544f6(0x960)` 轮询消息，等待 2400ms，期间左/右键松开或任意键按下可跳过。
- 实现：`src/game/board.h` 新增 `pushNewsDisplay(int)` / `takeNewsDisplayEvents()` 队列；`src/game/board.cpp resolveNews()` 选中新闻时入队并立即调用 `applyNews(t)`（保持数值/随机/反应顺序）；`src/app/main.cpp` 新增 `gNewsUi` 状态、Panel#66+`Assets::raw555(Data,441+idx,388,251)`+分类标签渲染、事件启动/阻塞/2400ms关闭/跳过输入、`--news-ui <n>` 与 `--news-resolve` 测试钩子；删除 `applyNews` 中 34 条自创 `say("新聞：…")`，保留所有数值效果与现有 reaction/voice 保留。
- 验证：构建通过（仅既有 warning）；`--news-ui 0/6/14/16/18/35` 输出分类 0..5，截图确认底图/新闻图/标签；`--news-resolve --sim 1` 输出 `news-display index=27 category=5` 且无 `新聞：` 日志；移除新闻消息计时使长跑状态更新，已更新 longrun 基线；新增 `news-ui-categories`、`news-display-event`、`news-msg-no-custom-say` 冒烟用例；全量 `scripts/smoke.sh` → `pass=216 fail=0`；README 状态更新到 2.61。

## 里程碑 2.62（2026-12-21）回合开始不能行动提示对齐原版（rich4.asm fcn_0040c912 / fcn_00440cac）

- 原版依据：`rich4.asm:6570-6768 fcn_0040c912` 在玩家不能行动时按 住宿→消失→坐牢→住院→冬眠 顺序写入同一缓冲（后写覆盖），`fcn_00440cac` 显示消息框（1500ms）；住宿/消失无台词，坐牢/住院各自 50% 调 `player_say(face=2, event[19|20])`，冬眠仍调用一次 `player_say(face=1,event[21])` 但被玩家睡眠状态压制；台词在消息框前。格式表：`%s住宿中\n\n還剩%d天！` / `%s消失中\n\n還剩%d天！` / `%s坐牢中\n\n還剩%d天！` / `%s住院中\n\n還剩%d天！` / `%s冬眠中\n\n還剩%d天！`。
- `src/game/board.h`：`PassiveAnnounce` 增加 `bool afterReaction=false`，`pushPassiveAnnounce` 增加对应参数；新增 `hasQueuedReaction()`。
- `src/game/board.cpp`：`requestRoll` 停留分支删除自创 say 并约 2 拍后结束；AI 停留分支同样删除 say；冬眠分支消耗一次 nextRandom 并把消息入队（afterReaction=true，1500ms），不再 say；`skipAbsentTurn` 改为住宿/消失/坐牢/住院依次独立覆盖，坐牢/住院各自 50% eventLine(19/20)，消息入队（afterReaction=true，1500ms），不再使用 say。
- `src/app/main.cpp`：被动公告启动条件增加 `!(front.afterReaction && game.hasQueuedReaction())`，确保随机哀叫（对白云）先完整播放，再显示 1500ms 讯息框。
- 验证：构建通过（仅既有 warning）；`--give-hotel 0:3` → `passive-announce card=0 text=阿土伯住宿中||還剩2天！`；`--give-status 0:2:4` → 消失中還剩4天；`--custody 0 prison 3` → 坐牢中還剩3天并出现 `log: [say p0 f2] 冤枉啊！`；`--give-status 0:4:4` → 住院中還剩4天并出现 `log: [say p0 f2] 唉喲喂呀∼`；`--give-status 0:5:3` → 冬眠中還剩3天且无 say；`--stop-days 128 --drive` → 无 p0 say 且回合切到 p1。新增 6 个冒烟用例；全量 `scripts/smoke.sh` → `pass=222 fail=0`；README 状态更新到 2.62。

## 里程碑 2.63（2026-12-21）企业格收费/建设选择消息对齐原版（rich4_player_core_actions.asm）

- 原版依据：`fcn_00440cac` 消息框，航空/保险/电脑/修车/加油/工程/过路费统一显示「%s\n\n董事長%s\n\n請付%d元%s」（帮派公司用「幫主」）；`0x463a5f` 航空为 0 时「不用出國！」+ `fcn_0044f42d`/`event[2]`；建设类人类选地前「%s\n\n請選擇欲加蓋地點」；`fcn_0044f42d` 企业收费反应分级 ≥9000PI→event[9]、≥5000PI→event[9|10]、>0→event[11]（face2）。
- 代码：`src/game/board.h` 增加 `companyFeeReaction` 声明；`src/game/board.cpp` 增加 `companyFeeMessage()`、`Game::companyFeeReaction()`；`resolveCompany`、`finishWheel`、`finishConstructionPick`、`cancelPick` 中删除自创 `say`，改 `pushPassiveAnnounce(0,...,1500)`；航空 0 补 `eventReactionLine(...,0,2)`；补全建设提示框与取消选地收费提示。
- 验证：构建通过（仅既有 warning）；`company-msg-fee/airline/airline-none/insurance/build-prompt/build-fee/build-owner/build-cancel/reaction-9000` 冒烟通过；长跑基线更新为当前行为（移除企业收费旧随机数的 RNG 消耗与反应分级修正）；全量 `scripts/smoke.sh` → `pass=231 fail=0`。

## 里程碑 2.64（2026-12-21）乐透开场与气泡收尾对齐原版（rich4_ui_letou.asm / fcn_0044ecb6）

- 原版依据：乐透开场 state0..2 依次播 #0011/#0012/#0013（每句等 fcn_0044ecb6 结束或约 2 秒，点击跳过并立即进入下一句/选号）；选号不足 1000 元不关窗，播 #0015「太可惜了！您的現金不足∼」保持 2 秒后返回 0；买票成功播 #0014「拜拜！祝您中獎！」、取消播 #0016「下次再來吧！」并保持窗口 2 秒后关闭；无其他自创气泡。
- 代码：`src/game/board.h` 乐透状态增加 closing/closingStage；`src/game/board.cpp` updateLotteryAsk 增加开场逐句计时（2s）与点击推进、lowCash/closing 状态机、删除低现金自创 say 与旧定时关窗逻辑；`src/app/main.cpp` 乐透气泡渲染按 0011..0016 原版字符串、支持点击跳过开场/成交后延迟关闭。
- 验证：`--lottery-click 34,295` 开场点击后 #0012/#0013 正常推进；低现金显示 #0015 并保留窗口；成交 #0014 后 `asking=1` 保持 2 秒再关闭并进入下一位；取消 #0016 后保持 2 秒再关闭；全量 `scripts/smoke.sh` → `pass=235 fail=0`；README 状态更新到 2.64。

## 里程碑 2.65（2026-12-21）命运全屏卡对齐原版（rich4_fortune.asm fcn_0044db81 / csrc/fate.c）

- 原版依据：`rich4_fortune.asm:3072 fcn_0044db81` 为 modal 全屏卡——Panel#66 frame1 440×480（紫蓝底图），Data 插图 388×251 raw555 贴 (25,44)，正文 28px 白字黑影（F0F0F0/101010）左上 (24,330)；显示 1600ms（`fcn_004528b9(0x640)`）后执行 fate callback 效果，再最多 800ms（`0x320`），左/右键松开或按键可跳过。普通 t=0..32 插图索引 `0x475fb4[t]`，t>=33 用 `0x475fb4[33+(t-33)*4+month-1]`；特殊月/周文本与普通文本来自 `csrc/fate.c:9-89`，`%d` 在显示位置用倍率/金额替换（效果中 `%d` 按幸运倍率再计算，如 t2=10000×幸运倍率、t21=2000×幸运倍率、t33+坐牢天数=1..3 / t36=9 等）。
- 语音与原版 `player_say` 前缀一致：普通 t=0..32 → #0185+t；月/周 t>=33 → #0218 + 4×map + (t-33)，保留原版 `#NNNN` 解析与语音触发。
- 代码改动：`src/game/board.h` 新增 `FateDisplay{index,illustration,text}`、`fateIllustration(t)`、`fateCardText(t)`、`pushFateDisplay`/`takeFateDisplayEvents` 与 `m_fateDisplayEvents`；`src/game/board.cpp` 新增插图索引表与完整原版文本表（含 `%d`），`resolveFate()` 开头入队 `fate-display` 并把原版 `enqueueVoice` 移至开头，删除 34 条自创 `say` 气泡、保留全部效果与 `cardReaction/eventReactionLine`；`src/app/main.cpp` 新增 `drawTextTopLeft`、`gFateUi`/`gFateUiPending`/`fateUiStart`/`fateUiClose`，渲染 Panel#66.1 + Data raw555 + 28px 正文，输入左/右键松开或按键跳过，阻塞 2400ms 并暂停回合推进；新增 `--fate-ui <t>` 与 headless 事件打印。
- 验证：构建通过（仅既有 warning）；`--fate-ui 0/14/33/36` 输出正确 index/illus/text（477/491/505/508），截图确认底图、插图、(24,330) 正文、HUD 从 x440 保留；`--fate 0 --own-land 1:1:1 --sim 1` 输出 `fate-display index=0 illus=477 text=強制拆除房屋一棟` 与反应 `[say p0 f2] 捺會按呢？？`，无命运自创气泡；新增 4 个 `fate-*` 冒烟用例并更新 longrun 基线，全量 `scripts/smoke.sh` → `pass=239 fail=0`。
- 已知简化：命运效果与反应仍在 `resolveFate()` 内同步结算，仅把全屏卡显示阻塞到 2400ms（原版为 1.6s 卡片→效果→0.8s 的分段回调）；因此卡片显示期间后台数值可能已变化，后续可改两阶段回调。

## 里程碑 2.66（2026-12-21）神明落地与投资失败消息对齐原版（rich4_gods.asm / fcn_0040fa61）

- 原版依据：`rich4_gods.asm fcn_0040f381` 处理天使/恶魔/土地公落地，`fcn_0040f8be` 处理小/大福神免费加盖，二者均用 `fcn_00440cac` 显示 1500ms 普通消息框「神名顯靈\n\n加蓋一層房屋！」「小惡魔顯靈\n\n拆毀一層房屋！」「土地公顯靈\n\n強佔土地！」并保留 `player_say` 反应；`rich4_god_object_misc.asm fcn_0040fa61` 对 godId 7/8/15（小衰神/大衰神/死神）显示「神名顯靈\n\n投資失敗！」（ref_00463514，1500ms）并返回1；土地/设施投资流程遇到 7/8/15 时不再购买/升级并显示该消息。
- `src/game/board.cpp`：`chooseFacility()` 的魔法屋免费建设提示、`magicUpgradeAtNode()` 的 `announce` 改为 `pushPassiveAnnounce(0, msg, 1500)`；`applyLandingGod()` 的恶魔拆屋与土地公强占消息同样改为 `pushPassiveAnnounce`；`settleLand` 无主购买/自有升级及 `settleFacility` 无主购买/自有升级四个 `godId==7/8/15` 静默返回点改为先 `pushPassiveAnnounce(0, kGodNames[gid]+"顯靈\n\n投資失敗！", 1500)` 再返回；不再使用自创 `say` 气泡，保留 `eventReactionLine` 反应与数值/概率/RNG 逻辑。
- 验证：构建通过（仅既有 warning）；`--give-god 9 --own-land 1:2:1 --settle-land 1` 输出「天使顯靈||加蓋一層房屋！」且土地升1级；`--give-god 10 --own-land 1:2:2` 输出「小惡魔顯靈||拆毀一層房屋！」且降1级；`--give-god 12 --own-land 1:2:1` 输出「土地公顯靈||強佔土地！」；`--give-god 3 --own-land 1:1:1 --drive --answer y` 依次输出附身礼物与「小福神顯靈||加蓋一層房屋！」；`--give-god 7/8 --own-land 1:0:1` 分别输出「小衰神/大衰神顯靈||投資失敗！」且土地未购买；新增 6 个 `god-msg-*` 冒烟用例；移除消息气泡计时使长跑状态更新，已更新 longrun 基线；全量 `scripts/smoke.sh` → `pass=245 fail=0`；README 状态更新到 2.66。

## 里程碑 2.67（2026-12-21）研究所研发完成提示对齐原版（rich4_player_core_actions.asm fcn_0041c84f）

- 原版依据：`rich4_player_core_actions.asm` 的 `fcn_0041c84f` 在研究所研发倒计时置 0 时调用 `fcn_0041906a(1)` 后，使用 `fcn_00440cac`（参数 0x5dc=1500ms）显示 `sprintf("%s開發完成！", 原版工具表名)`（ref_00463b68），不是角色气泡；随后 `_rich4_receive_tool(当前玩家, researchItem+8)`。
- `src/game/board.cpp`：`tickResearchTurns()` 的完成分支 `say(...)` 改为 `pushPassiveAnnounce(0, std::string(rname)+"開發完成！", 1500)`，仍先提示后 `receiveTool(pi, toolId)`；保留原版繁体工具名表与 `researchItem>level` 取消逻辑。
- 验证：构建通过（仅既有 warning）；`--newgame --players 2 --skip-setup --seed 12345 --sim 1 --own-fac 1:1:3:4 --research-seed 1:2:5 --research-ticks 5` 输出 `passive-announce card=0 text=時光機開發完成！` 且无自创 say；新增 `research-complete-msg` 冒烟用例；全量 `scripts/smoke.sh` → `pass=246 fail=0`；README 状态更新到 2.67。

## 里程碑 2.68（2026-12-21）股市休市流程对齐原版（rich4_ui_stock.asm `_rich4_ui_stock_entry` / rich4_card_hongka.asm / rich4_card_heika.asm）

- 原版依据：`rich4_ui_stock.asm` `_rich4_ui_stock_entry` 在休市日绘制 Panel#75 frame0 大盘表格（16px 表头：持有股數表、股票名稱、成交價、漲跌、交易量、持有股數、平均成本），再以 72px 字体在 (320,240) 白字黑影显示「本日休市」（ref_004640e8）；左/右键松开关闭画面且返回 0。`rich4_card_hongka.asm` / `heika.asm` 先播 `player_say` 使用台词，再调用 `_rich4_ui_stock_entry`；返回 0 时不消耗卡片，回到卡片面板并由用卡流程播放 Effect#3（错误音）。引擎此前在休市日直接 `say("股市今日休市")` 并返回失败，显示黑屏 + 单行「本日休市」，属自创简化。
- 代码改动：`src/game/board.cpp` `openStockForCard()` 删除休市自创 say，休市时仍打开股市并标记 `m_stockClosedScreen=true`、`m_stockView=3`（保留卡片 id），使回传成功并在关闭时统一走失败收尾；`src/app/main.cpp` 新增 `stockCloseHolidayScreen()`（关闭后若为卡模式则重开卡片面板并返回 3）、`stockRightClick` 休市分支与左键松开分支接入该逻辑，按原版仅在卡模式播放 Effect#3；休市渲染改为 Panel#75 frame0 + 16px 表头 + 72px「本日休市」；新增 `--stock-card-close` 测试钩子。
- 验证：构建通过（仅既有 warning）；`--skip-setup --date 2026-12-20 --open-stock --stock-rightclick` 输出 `stock-rightclick: open=0 view=0 sfx=0`（普通休市右键无音）；`--newgame --players 2 --date 2026-12-20 --cards 24 --usecard 24 --sim 1 --log 1` p0 仍 `cards=1`；`--usecard 24 --stock-card-close` 输出 `stock-card-close: open=0 view=0 sfx=3 cardPanel=1 cards=1`；黑卡25同样通过；截图确认 Panel#75 背景、表头与「本日休市」。
- 冒烟：更新 `stock-rightclick-closed` 期望为无音（原自创「股市今日休市」不再出现），新增 `stock-holiday-card-keep`、`stock-holiday-card-close`、`stock-holiday-black-close` 三个用例；全量 `scripts/smoke.sh` → `pass=249 fail=0`；README 状态更新到 2.68。

## 里程碑 2.69（2026-12-21）地图物件触发消息对齐原版（rich4_player_core_actions.asm / rich4_player_say.asm / rich4_tool_*.asm）

- 原版依据：礼物/宝箱在 `rich4_player_core_actions.asm` 到达跳转表中先移除物件并用 `fcn_00440cac` 普通消息框显示 1500ms「得到%s！」/「得到５００點券！」，再以 `rich4_player_say.asm fcn_0044f230` 按物品价值播放角色反应（price>100 → event[0]；price>50 → event[0|1] 随机；price>0 → event[2]，face 0）；宝箱加 500 点券。恶犬/路障/地雷/定时炸弹拾取/转移/爆炸没有自创消息框，只保留原版效果、FLC、音效、toolReactionLine 与角色反应。
- 代码改动：`src/game/board.cpp` `handleArrival` 礼物改为成功取得道具后 `pushSfx(35)`、移除物件、`pushPassiveAnnounce(0,"得到"+道具名+"！",1500)`、`gainReactionLine`；宝箱改普通消息框并 +500 点券；删除恶犬/路障/地雷/定时炸弹相关自创 `say`，恶犬与炸弹爆炸的 `queueFxAnim` 提前到 `addDaysHospital` 之前；新增 `Game::gainReactionLine`。`src/game/board.h` 增加测试钩子 `debugArrive(int)`；`src/app/main.cpp` 增加 `--arrive P` 调试参数并在 `--stand-p/--stand-ref` 后调用。
- 验证：构建通过（仅既有 warning）；`--obj 13:23 --stand-p 0:23 --arrive 0 --sim 95 --log 1` 输出礼物消息框与 face0 反应台词；宝箱输出「得到５００點券！」、face0 反应及 points=500；恶犬/地雷/路障/炸弹输出对应原版 tool 反应且无自创消息框；地雷/恶犬住院 3 天逻辑保留；截图 `build/tmp_m269_*.png` 核对。
- 冒烟：新增 `obj-gift-msg-reaction`、`obj-treasure-msg-reaction`、`obj-roadblock-reaction`、`obj-mine-reaction`、`obj-bomb-reaction`、`obj-dog-silent` 六个用例，更新长跑基线（礼物/宝箱反应与 RNG 消耗变化）；全量 `scripts/smoke.sh` → `pass=255 fail=0`；README 状态更新到 2.69。

## 里程碑 2.70（2026-12-21）探视保释消息与流程对齐原版（rich4_ui_hospital.asm / rich4_ui_prison.asm）

- 原版依据：`rich4_ui_hospital.asm` 固定 Panel#65.2 气泡，开场播 #0127「您好！請問您要替誰\n辦理出院手續？」；点选候选后 YES/NO 由 `_rich4_ui_yesno(0x140,0xf0)` 居中（Data#440 左上 (272,216)）；点数不足播 #0002「抱歉！\n你的點數不足！」并保持探视界面；成功扣 30 点、释放患者并依次显示 #0129「ＯＫ！你的朋友已經\n可以出院了！」→ 1.8 秒 → #0130「要保重身體喔！」→ 1.8 秒 → 关闭；取消医院播 #0130 并关闭；`rich4_ui_prison.asm` 普通流程无气泡、确认后立即返回，仅点数不足显示 #0002；AI 保释成功调用 `fcn_00440cac("保釋%s", 1500)`（角色名去空格）。
- `src/game/board.h`/`src/game/board.cpp`：`chooseBail(int pi, bool keepOpen=false)` 增加保持 Ask 参数，`resolveVisit` AI 成功改为 `pushPassiveAnnounce(0, "保釋"+目标名, 1500)` 并移除自创 `say`；新增 `finishBailAsk()`；点数不足/成功/取消按 keepOpen 分支播对应语音并保持或结束询价；default `answer()` 保持旧关闭行为。
- `src/app/main.cpp`：`BailUiState` 增加 `finishing/finishStage/finishTime`；按原版气泡与状态渲染（医院固定 Panel#65.2、监狱仅不足时 Panel#63.1、YES/NO 移至 (272,216) 并按悬停切换帧、结束台词）；将点击与计时抽为 `bailUiClick`/`bailUiTick` 供交互与无头测试共用，主循环按 1.8 秒与语音忙状态推进 #0129→#0130→关闭；新增 `--bail-ui`、`--bail-click x,y`、`--bail-tick N` 测试钩子。
- 验证：构建通过（仅既有 warning）；`--newgame --players 2 --skip-setup --seed 4 --auto 1 --custody 1 hospital 3 --points 100 --event 5 --sim 1` 输出 `passive-announce card=0 text=保釋沙隆巴斯`；人类医院不足/成功/结束关闭（`--bail-click`/`--bail-tick`）与监狱立即关闭、悬停/台词截图均核对；新增 7 个 `bail-*` 冒烟用例，全量 `scripts/smoke.sh` → `pass=262 fail=0`；README 状态更新到 2.70。

## 里程碑 2.71（2026-12-21）移除乐透中奖与工程车拆除的自创气泡

- 原版依据：`rich4_ui_letou.asm` 开奖阶段无 `fcn_00440cac`/`player_say` 消息调用，中奖语音与 #0032 气泡由开奖 UI 负责；`rich4_tool_gongchengche.asm` 拆建筑仅清等级/类型并增加敌意，无拆除提示文本。
- `src/game/board.cpp`：`engineeringDemolish` 删除两处 `say("<地名> 的建築被拆除", 1.2)`；`startLotteryDraw` 删除中奖者 `say("X 中了樂透！獎金 N元", 3.0)`；保留入账、奖池清零、号码清理与 `enqueueVoice(17)`，语音序列仍为 17/18/19/24/32。
- 验证：构建通过（仅既有 warning）；`--newgame --players 2 --skip-setup --seed 12345 --sim 1 --log 1 --ticket 0:1..11 --lottery-draw 6` → `cash=111000`，无 `log:` 自创文本、语音含 #0032；`--own-land 1:2:5 --set-vehicle 0:3 --settle-land 1` → `L1[o2 lv0 c0 tmp00]`，无拆除 say，仅保留原版角色反应日志。
- 新增 `lottery-no-self-say`、`engineering-no-self-say` 冒烟用例；全量 `scripts/smoke.sh` → `pass=264 fail=0`；README 状态更新到 2.71。
- 至此 board.cpp 中已无其它自创 `say` 文本（仅保留 `Game::say` 定义与通知队列调用）；后续继续核对非 say 界面/音效差异。

## 里程碑 2.72（2026-12-21）保险理赔、地图事件与节日送卡消息框对齐

- 原版依据：`rich4_fortune.asm` fcn_0044ba63 保险理赔 `fcn_00440cac("保險期間\n\n得到理賠金\n\n%d元", 2000ms)`；`rich4_small_games.asm`/`rich4_player_core_actions.asm` 点券事件 `fcn_00440cac("得點券%d點", 1000ms)` 与固定「得點券５０/３０/１０點」，事件 6/7/8/10 按 `fcn_0044f230` 50% 概率播随机 `event[0|1]`、事件 11 固定 `event[2]`、事件 12 无反应；事件 13 `fcn_00441f73(cardId, "得到%s！", 1500ms)` + 卡价 `fcn_0044f230`；`rich4.asm` 节日送卡逐人 `fcn_00441f73` 显示「聖誕節/除夕\n\nX得到Y！」+ 卡价反应。
- `src/game/board.cpp`：`insuranceClaim` 改用 `pushPassiveAnnounce(0, "保險期間\n\n得到理賠金\n\nN元", 2000)`；地图事件 6/7/8 改用 2000ms、10/11/12 改用 1000ms 原版消息框（文本/时长/反应/音效 43 与 FLC 保留）；事件 13 有卡时宣告框 + `gainReactionLine`，无卡静默；`holidayEffects` 改为逐人带卡图宣告框 + `gainReactionLine`，节日名按原版聖誕節/除夕；移除相关自创 `say`。
- `src/game/board.h` / `src/app/main.cpp`：新增 `debugHolidayEffects()`、`--holiday-test` 无头钩子（同时令测试新局 `stockGroup = gmap & 7` 使 `--gmap` 可测节日地图）。
- 验证：构建通过（仅既有 warning）；`--event 6` 输出 `passive-announce card=0 text=得點券63點` 并播 `event[0|1]` 反应；`--event 10/11/12` 输出「得點券５０點/３０點/１０點」；`--event 13` 输出 `passive-announce card=22 text=得到送神符！`；`--give-ins 0:10 --own-fac 1:2:1:1 --settle-fac 1` 输出 `保險期間||得到理賠金||4000元`；`--date 2026-12-25 --holiday-test` 逐人输出 `聖誕節||…得到…！` 与卡价反应。
- 新增 7 个冒烟用例（`event6-msg`、`event10-msg`、`event11-msg`、`event12-msg`、`event13-msg`、`insurance-msg`、`holiday-christmas-msg`）；更新 longrun 基线；全量 `scripts/smoke.sh` → `pass=271 fail=0`；README 状态更新到 2.72。
- 已知简化：节日名仅实现普通日期可命中的「聖誕節」与 type1 12/31「除夕」分支（原表银河系和平日/恐龙蛋节对应天数当前表未命中）；事件 12 仅补状态文字（原版是否另有画面待后续核对）。

## 里程碑 2.73（2026-12-21）小游戏自动奖励消息时长修正

- 原版依据：`rich4_small_games.asm:4388-4405` 的 `loc_00415457` 自动奖励分支计算 `rand()%20 + 50` 后调用 `fcn_00440cac(..., 0x7d0)`，消息框时长为 2000ms；事件 10/11/12 的 `rich4_player_core_actions.asm` 调用仍为 `0x3e8`（1000ms）。
- `src/game/board.cpp`：事件 6/7/8 自动结算的 `pushPassiveAnnounce` 时长由 1000 改为 2000；M2.72 文档中的对应描述同步修正。
- `src/app/main.cpp`：无头模拟在输出 `passive-announce` 后追加 `passive-announce-ms: N`，便于回归断言时长。
- 验证：构建通过（仅既有 warning）；新增 `event6-msg-ms`（期望 2000）与 `event10-msg-ms`（期望 1000）冒烟用例；全量 `scripts/smoke.sh` → `pass=273 fail=0`；README 状态更新到 2.73。

## 里程碑 2.74（2026-12-21）特殊格落地音效修正

- 原版依据：`rich4_player_core_actions.asm:322-345` 仅 E>=2 且 <=0x10 时按 `ref_00475299` 查槽播落地音效；E 2–9、14–16 → 槽10 Effect#43；E 10–13 → 槽16 Effect#48；E1 不播（docs/rules/12-audio.md:137）。
- `src/game/board.h`：新增 `Game::landingEventSfx(int ev)` 统一映射；`debugEvent` 同步播放该落地音。
- `src/game/board.cpp`：`resolveLanding` 使用 `landingEventSfx`；修正旧逻辑 `ev != 0` 下 E1 误播 43、E9 误播 48 的 bug。
- 验证：构建通过（仅既有 warning）；`--event 1` 无 sfx43/48，`--event 2/9/16` 输出 sfx 43，`--event 10/13` 输出 sfx 48；新增 6 个冒烟用例；全量 `scripts/smoke.sh` → `pass=279 fail=0`；README 状态更新到 2.74。

## 里程碑 2.75（2026-12-22）修复设置界面崩溃与缩放后鼠标坐标双重换算

- 崩溃根因：新游戏设置界面 OK 切换过渡时 `coef` 变化使选中角色压暗循环起始 `cy` 为负；`src/app/main.cpp` 的 `renderSetupScreen` 将 `for (int yy = cy; yy < cy + 72 && yy < fb.h; ++yy)` 改为 `yy = std::max(cy, 0)`，避免负索引写入帧缓冲（Windows 事件 0xC0000005，偏移 0x24680）。
- 点击根因：SDL2 的 `SDL_RenderSetLogicalSize` 文档明确说明窗口鼠标/触摸事件坐标已被过滤并缩放到逻辑分辨率；重构版此前对 `ev.motion/ev.button` 坐标再次调用 `SDL_RenderWindowToLogical`，640×480 时因缩放为 1 看不出来，窗口缩放/最大化后坐标被二次换算导致所有按钮点不中。已移除 `src/app/main.cpp` 中 28 处 `SDL_Event` 坐标上的二次换算；`SDL_GetMouseState` 返回原始窗口坐标，其 9 处换算保留，并在 `SDL_RenderSetLogicalSize` 后加注释防止回归。
- 验证：构建通过（仅既有 warning）；临时 `--resize-test` 在最大化 2560×1369 后按 SDL 实际语义（事件已是逻辑坐标）注入点击，START→设置界面→EXIT→标题均生效（临时钩子已移除）；全量 `scripts/smoke.sh` → `pass=279 fail=0`。

## 里程碑 2.76（2026-12-22）命运 32 与魔法屋 0/8 卡片道具回收及消息对齐

- 原版依据：rich4_fortune.asm 命运32 / 06-events-gods-places.md 命运32；rich4_magic_house.asm 魔法屋0/8。新增 `Game::sellAllCards(int)` 与 `Game::sellAllTools(int)`（src/game/board.h、src/game/board.cpp）：卡片清空并逐张加回 `m_cardPool`；道具按当前车辆类型还原到工具槽（1→5 机车、2→6 汽车、3→12 工程车），清空车辆/工程剩余回合/骰子计数，再逐类加回 `m_toolPool` 并计算总价。
- 命运32：`luckRoll(2)` 为 1 且当前有神时只显示 1500ms 普通消息框「<神名>保佑\n\n逃過此劫！」并跳过；否则卖光道具与卡片、点数按 16 位回绕加入玩家点券（反应同原版）；命运10/11 不再遗留旧车辆，道具回池补齐。
- 魔法屋 0/8：改为调用统一回收函数（替代旧仅卡片/简单清零逻辑），修正工程车归还 `m_toolPool[12]`；`--log 1` 增加 `toolpool:`（1..8）与 `cardpool:`（1..30）输出便于断言。
- 验证：构建通过（既有 warning）；`--fate 32` 点数/卡片/道具/池与「大福神保佑」保护路径、`--debug-magic 0:0`/`0:8`、`--fate 10` 均手工验证；新增 6 个 `fate32-*`/`magic*-*` 冒烟用例；全量 `scripts/smoke.sh` → `pass=285 fail=0`；README 状态更新到 2.76。

## 里程碑 2.77（2026-12-22）过路费/设施费/神明修正消息框与文案对齐

- 原版依据：`02-events-gods-places.md` §3.3–3.7/§4.3–4.4、`rich4_player_fee.asm`/`rich4_facility.asm`/`rich4_card_utils.asm`/`rich4_fortune.asm`。`Game::ownerFeeExempts` 9 种免收原因改用原版消息框文案与 `pushPassiveAnnounce(...,1500)`；`Game::godModifyFee` 四句改为分段文案并改 1500ms 被动消息；`deathPaySubstitute`、旅馆休息/购物消费与土地过路费提示同步改被动 1500ms 消息框；`fateCardText` case4 固定为「侵入銀行電腦\n挪用其他人存款10％」；土地升级询问改繁体「升級費用:…元\n\n是否升級？」。
- 验证：构建通过；新增 `fate4-card-percent`、`owner-hotel-exempt-box`、`god1-fee-half-box`、`god5-fee-half-box` 冒烟用例；消息框改动导致长跑推进时序变化，longrun 基线更新为固定 `--date 2026-12-19` 下 p0 node=67/cash=42511/god=9；全量 `scripts/smoke.sh` → `pass=289 fail=0`。README 状态更新到 2.77。

## 里程碑 2.78（2026-12-22）神明附身卡片丢弃与台词修正

- `Game::attachGod`：小衰神（7）按 `rand()%card_num` 选择槽位并丢弃该槽实际卡片（原版 `_rich4_player_drop_random_card`，修正 `s+1` 误当卡 ID）；大衰神（8）按原版 `_rich4_player_drop_half_the_card` 循环递增下标 consume `p.cards[k]`（consume 会前移），仅当卡片数>1 才丢一半；礼物价值反应改用 `gainReactionLine`（>100→0，50<v≤100→随机0/1，0<v≤50→2）；`src/game/lines.h`（71 处）、`src/app/main.cpp` 神明附身文本等的 `∼`(U+223C) 统一替换为原版 `～`(U+FF5E)。
- 调试：新增 `--give-god-late N`（先发卡/道具再触发 `attachGod`），新增 `god7-drop-random-card`、`god8-drop-half-cards` 冒烟用例；长跑基线因随机丢卡路径变化更新为固定 `--date 2026-12-19` 下 p0 node=22/cash=33822/points=518；全量 `scripts/smoke.sh` → `pass=291 fail=0`。README 状态更新到 2.78。

## 里程碑 2.79（2026-12-22）通用界面繁体标签对齐

- `src/app/main.cpp`：账户分页标签 `资金/地产`→`資金/地產`；人物卡 `现  金`→`現  金`、`贷  款`→`貸  款`；统计页 `本月倒毋天數：`→原版 `本月倒楣天數：`；银行大厅 `申请贷款`/`偿还贷款`→`申請貸款`/`償還貸款`。
- 构建通过，全量 `scripts/smoke.sh` → `pass=291 fail=0`。

## 里程碑 2.80（2026-12-22）角色/卡片/道具/神明名称繁体统一

- `src/game/board.cpp` 四张名称表改为原版繁体：`kCharacterNames[12]`（約翰喬、沙隆巴斯、忍太郎、錢夫人、阿土伯、莎拉公主、宮本寶藏、糖糖、烏咪、孫小美、小丹尼、金貝貝）、`kCardNames[31]`、`kToolNames[14]`、`kGodNames[16]`（含小財神、大窮神、小衰神、大衰神、惡犬、小惡魔等）。同步替换 `src/app/main.cpp`、`src/game/board.h`、`scripts/smoke.sh` 中的同名文本。
- 构建通过，全量 `scripts/smoke.sh` → `pass=291 fail=0`。

## 里程碑 2.81（2026-12-22）股票公司名称繁体统一

- `src/game/board.cpp` `kStockTable[8][12]`：96 支股票公司名中的简体用字全部改为原版繁体（如中國信託、台灣人壽、台積電、遠東紡織、東方實業、匯豐證券、長城電機、大眾軟體、豐田汽車、三菱工業、喬治亞人壽、德州儀器、麥當勞、銀河保險、隕石礦業、太陽能電力、聚寶銀樓、狂徒鏢局、逍遙客棧、肥龍保險、侏羅紀影業、長毛象紡織、三葉蟲百貨、狂徒大飯店、愛迪達等）。
- 构建通过，全量 `scripts/smoke.sh` → `pass=291 fail=0`。

## 里程碑 2.82（2026-12-22）银行/ATM 剩余简体文本清理

- `src/game/board.cpp`：`自动柜员机`→`自動櫃員機`、`董事长室`→`董事長室`、`现金不足`→`現金不足`、`无法偿还贷款，破产`→`無法償還貸款，破產`、`偿还贷款`/`还清了贷款`/`还款`→`償還貸款`/`還清了貸款`/`還款`、`贷款`→`貸款`、`特别融资借出/归还`→`特別融資借出/歸還`。
- `src/app/main.cpp`：调试用神明附身说明中的小穷神/大穷神改为小窮神/大窮神。
- 构建通过，全量 `scripts/smoke.sh` → `pass=291 fail=0`。

## 里程碑 2.83（2026-12-22）神明幸运/倒霉消息框

- `src/game/board.cpp`：`luckRoll(kind)` 在神明生效时按原版增加 `pushPassiveAnnounce(0, 1500ms)`：
  - 资金收益：败运 `作祟

獎金作廢！`，好运 `保佑

獎金加倍！`；
  - 资金损失：好运 `保佑

免付罰金！`，败运 `作祟

罰金加倍！`；
  - 坏运：好运 `保佑

逃過此劫！`，败运 `作祟

倒霉加倍！`。
- 命运 32 移除重复的「逃過此劫」消息（统一由 `luckRoll` 发出）；`src/game/board.h` 声明同步为非 const。
- `scripts/smoke.sh` 新增 6 个用例：大財神/小窮神资金收益与损失、大福神逃劫、小衰神倒霉加倍；全量 `pass=297 fail=0`。

## 里程碑 2.84（2026-12-22）窗口标题与开发控制台处理

- `src/app/main.cpp`：主窗口标题改为「大富翁4」；新增 `prepareConsoleWindow()`：禁用控制台 QuickEdit 防止误触暂停游戏；通过 `GetConsoleProcessList` 判断独占控制台（双击启动）时隐藏控制台，脚本/终端共享控制台时保持可见，stdout 日志测试路径不受影响。
- 构建通过，全量 `scripts/smoke.sh` → `pass=297 fail=0`。

## 里程碑 2.85（2026-12-22）命运卡两阶段时序

- `src/game/board.cpp` / `board.h`：`resolveFate()` 选牌/语音/推送卡片后不再立即执行效果，改为入队 `PendingFate{player,type}`；新增 `applyPendingFate()` 执行原 switch 效果；`Game::update` 在 `m_pendingFates` 非空时挂起；`debugFate`（`--fate`）立即清空队列保持回归行为。
- `src/app/main.cpp`：`gFateUiApplied` 标记；卡片显示 1600ms 后调用 `applyPendingFate()`，2400ms 关闭；卡片阶段跳过→立即应用并顺延 0.8s，效果阶段跳过→关闭；被动消息框开始条件增加 `!gFateUi`；无头模拟循环每次 `update` 后自动清空 pending 队列。
- 构建通过；全量 `scripts/smoke.sh` → `pass=297 fail=0`。

## 里程碑 2.86（2026-12-22）窗口最小尺寸

- `src/app/main.cpp`：`SDL_CreateWindow` 后调用 `SDL_SetWindowMinimumSize(win, 640, 480)`，避免窗口缩到小于原版画幅导致操作困难；构建与全量 smoke → `pass=297 fail=0`。

## 里程碑 2.87（2026-12-23）六项体验修复

- 存/读档面板：按 docs/09 原版坐标重排槽位内容，地图缩略图 `Data#520` 在 `(209,y)`、角色头像 `Data#2` 在 `(289+72i,y)` 顶左对齐；读档后 `saveUiOpen=false` 时不再渲染 LOAD 面板，修复读档后残影遮挡。
- 帧率：交互主循环加入 60Hz 帧节拍（性能计数器 + SDL_Delay），避免高刷新率显示器加速游戏；`--sim`/无头/`--auto` 路径保持原速计算。
- 地图对象：`handleGodArrival` 仅在停步（含路障/地雷/定时炸弹造成停步）时触发神明/礼物等落地效果，路过不再触发；`--arrive-pass` 调试钩子新增。
- 新闻/命运：新闻窗口补齐 36 张原版正文文本（`kNewsBody`）并接入对应语音 149+t；显示等待语音播完或 2400ms，点击/按键可跳过并停止语音；命运卡正文与语音经核对保持原版（`--news-ui`/`--news-resolve` 输出增强）。
- 点券 t12 等原版无台词的事件保持无语音（已核对 `rich4_player_core_actions.asm`）。
- 回归：新增 `news-display-text`/`news-display-voice`/`obj-pass-silent`/`god-pass-silent`/`god-stop-triggers`；更新 longrun 基线；全量 `scripts/smoke.sh` → `pass=302 fail=0`。

## 里程碑 2.88（2026-12-23）修复角色/新闻/命运语音被每帧停止

- 根因：交互主循环每帧调用 `monthUiAudio(monthUi, audio)`；当 `monthUi.active==false` 时原函数调用 `audio.stopVoice()`，而角色反应、新闻、命运语音与月结报告共用音频引擎的语音通道，导致所有语音刚播放就被下一帧停止。
- `src/app/main.cpp`：`monthUiAudio` 在月结界面未打开时直接返回，不再停语音；月结期间关闭仍由输入处理里的 `audio.stopVoice()` 停止。
- `src/app/main.cpp --audio-test` 新增 `audio: idle-month-keeps-voice=1` 检查，确认月结空闲时语音仍 busy；`scripts/smoke.sh` 新增 `audio-idle-month-keeps-voice` 用例，全量 `pass=303 fail=0`。
- 真实交互自动演示复核：修复前 12 秒内 `stopVoice` 被调用 503 次、仅 1 条语音刚启动即被停止；修复后仅初始化与 2 条开场语音（1159/1160），无逐帧 stopVoice。

## 里程碑 2.89（2026-12-23）贷款到期前 3 天心形气泡提醒

- 原版依据：`rich4_ui_bank.asm` `fcn_0043695e`/`fcn_00436034` 与规则 02 §8：仅人类玩家、贷款到期前 3 天（`d==3`）弹银行大厅 + 心形气泡，依次说「<角色名>您好」「您向銀行借貸的貸款即將到期。」「請不要忘記喔！」，点鼠标/按键可推进，显示期间冻结回合。
- `src/game/board.h`/`board.cpp`：新增 `loanReminderActive/Player/Stage()`、`advanceLoanReminder()` 与 `m_loanReminderActive/Player/Stage/Timer`；`applyBankTurnStart` 在 `d==3 && !p.ai` 时打开提醒且不推被动消息；`Game::update` 提醒期间按 1.5s/句冻结推进，播完三句自动关闭；新增 `m_turnDoorReady` 保存本回合门口 exit 标记，让提醒恢复后仍能正确走医院/监狱/旅馆门口。
- `src/app/main.cpp`：提醒期间鼠标按下/按键调用 `advanceLoanReminder()`；`bankFaceUpdate` 复用 Panel#23 的 50ms 眼/嘴补丁动画；`renderFrame` 绘制 Panel#23.0 银行大厅、`申請貸款`/`償還貸款` 标签、Panel#23.21 心形框（240,80）与 20px 黑色多行居中文字（357,151）；无头运行输出 `loan-reminder open/stage/close`。
- 回归：`scripts/smoke.sh` 新增 `loan-reminder-open`、`loan-reminder-stage1`、`loan-reminder-stage2`、`loan-reminder-close`、`loan-reminder-ai-skip` 5 个用例；全量 `pass=308 fail=0`（`--shot` 截图确认三句文案与银行大厅显示）。

## 里程碑 2.90（2026-12-23）新闻播报两阶段时序对齐

- 原版依据：`rich4_news.asm fcn_0044b6df` / `csrc/news.c`（规则 06 §4.1、09 §6.6）：新闻板显示后调用 `callback(ev,0)` 绘制正文并执行阶段 0 效果，等 `fcn_004544f6(2400)`（语音播完且至少 2.4s，可点击/按键跳过）后再调用 `callback(ev,1)` 执行阶段 1 效果。阶段 0：`#0-3、16、17、22-28、30-35`；阶段 1：`#4-15、18-21、29`。
- `src/game/board.h`/`board.cpp`：`NewsDisplay` 增加 `paramA/paramB/needsStage1`；`applyNews(int t, NewsDisplay *prep)` 在 `prep` 非空时只执行 callback(ev,0)：阶段 1 的随机目标/文本替换仍立即计算并写入 `NewsDisplay`，数值变更延迟；新增 `applyPendingNewsStage1()` 按保存参数执行阶段 1（#4 灾害清场、#5 拆产、#6/#14 调价、#7 拍卖、#8/#9/#10 奖金、#11/#12/#13 扣税、#15/#18/#19/#20/#21 拆房降级、#29 入狱）；`resolveNews()` 入队带阶段信息的 `NewsDisplay` 并保存 `m_pendingNews`。
- `src/app/main.cpp`：新闻板开始显示时保存 `NewsDisplay`；自动关闭（2400ms 且语音播完）或点击/按键跳过时调用 `newsUiFinish()` 先 `applyPendingNewsStage1()` 再关闭；无头模拟循环每拍在 `game.update` 后立即结算待处理阶段 1，保持回归即时语义；新增 `--news-stage1 <n>` 测试钩子。
- 验证：`--news-stage1 11` 输出 `prepare ... pending=1 cash0=100000`，最终 `p0 ... cash=95000`（阶段 1 的 5% 所得税生效且准备阶段未改现金）；`--news-stage1 27` 为阶段 0 `pending=0`，股票停牌立即生效；新增 `news-stage1-prepare`、`news-stage1-applied`、`news-stage0-immediate` 3 个冒烟用例；全量 `scripts/smoke.sh` → `pass=311 fail=0`。

## 里程碑 2.91（2026-12-23）子窗口点击音效去重

- 问题：`src/app/main.cpp` 左键按下在进入大多数模态子窗口前先调用 `uiSfx(1)`，而设置/卡片/道具/研发/骰子/GO/银行等分支随后又各自调用 `uiSfx(1)`；`Audio::playSfx` 对同 id 音效会先停止再重启，听感是点击音被瞬间重启一次。
- 修复：在通用点击音前计算 `ownClickSound`，命中具备自有音效语义的窗口时不再叠加主窗口 UI[1]：新游戏设置中会改变选择的角色/地图/下拉项、卡片/道具面板格区、研发选单、骰子选择、GO 区域、银行 ATM/柜台/董事长室、存读档、商店/探监、AI 宣告、数量键盘、设施类型选择、投降死神目标选择。设置 OK/EXIT/箭头等仍由通用 UI[1] 发声；骰子选择落空只播放 Effect#3。
- 验证：`scripts/build.sh` 构建通过；`scripts/smoke.sh` 全量 `pass=311 fail=0`；人工复核各分支音效调用点（每个有效点击只保留一次）。

## 里程碑 2.92（2026-12-23）选项面板曲目点击音效对齐

- 原版依据：`rich4_ui_options.asm` `fcn_00410668`（:1039-1059）：音乐音量==0（`[cfg+2]==0`）时播 UI[4]（`ref_0048233a`→Effect#3）并跳过试听；音乐开启时只选曲（`fcn_00454d91`/`fcn_0040fc57`）并回到主选项处理，不播放点击音。
- 修复：`src/app/main.cpp` `optionsUiMouseDown` case 6 移除音乐开启分支的 `snd(1)`；音乐关闭分支保留 `snd(3)`，开关音乐/音效滑条及其他选项按下音不变。
- 验证：`scripts/build.sh` 构建通过；`scripts/smoke.sh` 全量 `pass=311 fail=0`；按 asm 分支人工核对音效调用。

## 里程碑 2.93（2026-12-23）窗口使用原版图标

- 原版依据：游戏目录 `Rich4.ico`（32×32 骰子+A 图标，与从 `Rich4.exe` 提取的关联图标一致）；此前 `src/app/main.cpp` 的 `SDL_CreateWindow("大富翁4", ...)` 未调用 `SDL_SetWindowIcon`，窗口使用默认图标。
- `src/app/main.cpp` 新增 `setWindowIconFromIco(SDL_Window *, const std::string &)`：Win32 `LoadImageW(... IMAGE_ICON, LR_LOADFROMFILE)` → `GetIconInfo` → `GetDIBits` 取出颜色位图；若 32bpp 像素 alpha 全 0，则读取 1bpp `hbmMask` 并按 AND 掩码（1=透明）重建 alpha；BGRA 转为 `SDL_PIXELFORMAT_ARGB8888` surface 后调用 `SDL_SetWindowIcon`。文件缺失/解码失败时静默保留默认图标。
- 在 `SDL_CreateWindow` 成功后调用该函数加载 `gameDir + "\Rich4.ico"`；`R4_DEBUG_ICON` 环境变量下输出 `window-icon: Rich4.ico/failed` 便于验证。无头 `--shot`/`--sim` 路径不创建窗口，不受影响。
- 验证：构建通过；用 Win32 `WM_GETICON` 提取运行窗口图标并与原版 `Rich4.exe` 图标比对一致；`R4_DEBUG_ICON=1` 输出 `window-icon: Rich4.ico`；全量 `scripts/smoke.sh` → `pass=311 fail=0`。

## 里程碑 2.94（2026-12-23）机器娃娃走路音效不再重复播放

- 原版依据：`rules/12-audio.md` §2.2/§2.3（`rich4_player_core_actions.asm`）：机器娃娃走路使用循环槽 9（Effect#38），主循环按 `Phase::ToolMove` 开始/停止循环；原版不在每段行走另推一次性 Effect#38。
- 修复：`src/game/board.cpp` `Game::beginDollSegment` 删除每段 `pushSfx(38)`（原先既由主循环 `setLoopSfx(38)` 循环又每段再推一次性 Effect#38，形成叠加重复）；循环起止由 `Phase::ToolMove` 已有逻辑控制，不改回合同步。
- 验证：`scripts/build.sh` 构建通过；`scripts/smoke.sh` 全量 `pass=312 fail=0`；新增 `doll-walk-no-one-shot-sfx38` 断言，确认机器娃娃行走期间无一次性 `sfx 38` 输出（循环槽由交互主循环负责）。

## 里程碑 2.95（2026-12-23）原版掷骰翻滚 FLC 与点数面

- 原版依据：`rules/08-sprites-and-board-rendering.md` §2.4、`rules/12-audio.md` §2.3、`rich4.asm` `fcn_00419572`（:12122-12220）：角色掷骰动作放完后先算点数，播放 Panel#4/5/6（1/2/3 颗，189×285、36 帧；左上=(136+T.x,48+T.y)，T=0x475224[(8−视图旋转+玩家朝向)&7]；帧间隔按速度 {50,30,20}ms），第 30 帧与 FLC 结束后各播 Effect#10；随后以 Panel#3（18 帧，帧号=第 i 颗×6+点数−1）在翻滚框左上 +(85,145) 按锚点偏移画点数面并停 500ms，再进入移动。
- 修复：`src/game/board.h`/`board.cpp` 新增 `diceAnimStage`（0 角色动作/1 翻滚/2 点面）、`diceRollFrame`、`m_diceValues[3]`，`requestRoll` 每次掷骰保存各颗点数（RNG 顺序不变），删除开场一次性 `pushSfx(10)`；`setSpeedIndex` 同步骰子帧间隔；`Phase::Dice` 在角色动作后依次推进翻滚帧（帧 30 与 36 结束各 `pushSfx(10)`）、点数面 500ms 后才开始移动；`src/app/main.cpp` 在 `renderFrame` 的 HUD 之前绘制 Panel#4/5/6 当前 FLC 帧与 Panel#3 点数面。
- 测试钩子：`--log 1` 的输出新增独立 `dice anim stage=… frame=…` 行（不改既有 `dice count=…` 行格式）。
- 验证：构建通过；新增 `dice-anim-roll`、`dice-anim-face`、`dice-anim-two-sfx10` 冒烟断言；`dice count` 既有回归除长跑基线与 `turn-stop-silent` 模拟节拍外均不变；按新时序更新 longrun 基线与 `turn-stop-silent` 的 `--sim 120→260`；全量 `scripts/smoke.sh` → `pass=315 fail=0`。截图验证翻滚帧 27、点数面 6 点及位置正常。

## 里程碑 2.96（2026-12-23）人物反应同句去重按原版“上一句”语义

- 原版依据：`docs/rules/15-reactions.md` §0.3（`rich4.asm:23542-23544`）——`_rich4_player_say` 记录上一句的文本指针，仅下一句传同一个指针时跳过；任何其他台词（包括没有语音号的台词）都会改写“上一句”状态。
- 修复：`src/game/board.cpp` `Game::sayReaction` 在有语音分支清空 `m_lastReactionText`，在无语音分支将 `m_lastReactionVoice` 归 `-1`，避免无语音台词夹在中间后仍错误屏蔽后续同号语音；`Game::newGame` 与 `loadFromFile` 清空 `m_reactionQueue`/`m_reaction` 并重置两项去重状态，避免跨新局/读档残留上一局的“上一句”。
- 验证：`scripts/build.sh` 构建通过；`scripts/smoke.sh` 全量 `pass=315 fail=0`。

## 里程碑 2.97（2026-12-24）按用户反馈修复十项体验问题

- 依据用户反馈（2026-12-23）：帧率低；天使/大小福神不盖房；情绪气泡语音过早；财神/穷神拉霸时序；神明跟随重叠不同步；银行 BGM 提前响；乐透点击缺标记；未设电脑玩家自动买股；地块图标/颜色错乱；小地图拖动视野回弹。
- 修复：`src/app/main.cpp` 移除 VSYNC、保留 60Hz 节拍，增加公告/反应/神明/拉霸/新闻门控，银行 BGM 改到进入后播放，附身神明按原版偏移表背贴同步，乐透绘制 Panel#12.7 红圈，地块/设施颜色与图标按座位角色映射，小地图按住拖动即时观察且仅原地点击退出；`src/game/board.cpp` 恢复神明/礼物/宝箱路过与停留均触发，AI 股票买卖加 `!p.ai` 守卫，神明 FLC 后结算一次性效果（`finishGodFxEffect`）。
- 验证：`scripts/build.sh` 构建通过；`scripts/smoke.sh` 全量 `pass=317 fail=0`；新增 `lottery-pick-circle`、`stock-human-no-ai-buy` 两个冒烟用例；检查了乐透选号截图（红圈显示）与读档/存档面板截图。

## 里程碑 2.98（2026-12-24）按用户反馈修复十项体验问题

- 依据用户反馈（m82402）：地图实体路过不应触发；掷骰/走路偏慢；小地图拖动后开始行动镜头不回正；多人事件镜头只盯当前人物；滚轮缩放影响选卡；拆除卡未选目标就消失；银行只有首次路过触发存取钱；点击跳过事件语音不同步；过海时载具不变小船；随机卡片事件动画/展示/情绪同时发生。
- 修复：
  - `src/game/board.cpp` / `board.h`：`handleGodArrival` 仅停留时触发；移动结束区分自然停下与强制停下，`naturalStop` 才执行 `resolveLanding`；`passBankAt` 在每次剩步路过银行格时提供 ATM/拒绝提示并继续剩余步数，新增 `m_bankPass` 与 `bankFinishAtm` 续走；`PickTarget` 对人类需要目标卡片等待点选；新增 `playerSpriteSlot` 处理梦游/水路（节点 state Bit31，槽 13/14/15）/交通工具优先级并统一替换骰子与行走帧槽；银行路过测试钩子 `--bank-pass-test`、`debugBankPass`。
  - `src/app/main.cpp`：`timeBeginPeriod(1)` 修复 Windows 定时器粒度导致的慢速；小地图拖动观察在行动开始前自动回正；相机跟随在反应期间改用 `reaction().player`；移除 `SDL_MOUSEWHEEL` 视野缩放；新闻/命运/乐透/消息框跳过时 `stopVoice` + 清空语音队列与编号；公告/新闻/命运 dequeue 增加 `festAnimActive` 门控以串行化随机卡片事件。
- 验证：`scripts/build.sh` 通过；`scripts/smoke.sh` 全量 `pass=317 fail=0`；更新 `obj-pass-no-trigger`、`god-pass-no-trigger` 与 `longrun` 基线；无头验证银行路过 ATM 后剩余步数保留（`opened=1 askAtm=1 steps=3 phaseAfter=2 stepsAfter=3`）。

## 里程碑 2.99（2026-12-24）农历表扩展至 2100 与除夕特例

- 原版依据：`rules/01-turn-and-movement.md` §4.4，原版农历表仅覆盖 1998–2020，2021 年后 `lunarLookup` 返回 0 导致春节等农历节日全部失效；原版以农历 12/31 表示除夕，但腊月只有 29/30 天，因此重制版对除夕按腊月最后一天匹配。
- 修复：`src/game/holidays.h` 新增 1900–2100 通用农历年表与 `lunarFromTable` 换算，`lunarLookup` 在 2021–2100 年改用查表得到农历月日（2021–2030 春节日期已核对），1998–2020 仍走原版 `kLunar` 表；`findFestivalIndex` 增加除夕特例（农历 12 月 29/30 均匹配节日记录中的 12/31）。
- 验证：`scripts/build.sh` 通过；`scripts/smoke.sh` 新增 `holiday-cny-2026`（2026-02-17 `festival: music=14 restday=1`）与 `holiday-eve-2026`（gmap 5、2026-02-16 除夕送卡公告）两个用例，全量 `pass=319 fail=0`；无头 2101 年日历不崩。

## 里程碑 3.00（2026-12-24）查询面板按下帧与松开语义

- 原版依据：`rules/09-ui-layout.md` §7.10 查询面板——EXIT 热区 (492,9)–(602,38) 按下换按下帧、松开才关闭；左侧分类按钮 (12,282/346/410) 起 109×40 区域按下显示按下帧、松开后才切换分类；玩家页签按下即切换；地产页上下翻页钮热区为 (594,370)–(622,398) / (594,418)–(622,446)。
- 修复：`src/app/main.cpp` `InfoUiState` 输入处理改为按下只记录 `press`（分类/EXIT 不再立即生效），左键松开时先提交 `page` 切换或关闭面板，再清除按下帧；翻页钮保持按下即翻页、按下帧持续到松开；同步收窄/校正查询面板 hover 与点击热区（玩家页签 88px、EXIT、分类按钮、翻页钮）。
- 验证：`scripts/build.sh` 通过；`--info-ui 1 --info-page 1 --info-press 0` 截图确认按下帧绘制正常；全量 `scripts/smoke.sh` → `pass=319 fail=0`。

## 里程碑 3.01（2026-12-24）小地图点选同一点退出看别处

- 原版依据：`rules/09-ui-layout.md` §3.5——左键在小地图空白处按下/拖动进入「看别处」，再次点同一个位置退出「看别处」，右键也退出。
- 修复：`src/app/main.cpp` 小地图左键按下若命中当前观察点（容差 50 世界坐标），只置 `mapLookClickPending` 等待松手；松手且期间未拖动时退出「看别处」并把镜头移回当前行动者；开始拖动立即清除 pending 并继续更新观察点，避免拖动回弹。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=319 fail=0`。

## 里程碑 3.02（2026-12-24）修复查询面板按下未记录 press

- 问题：M3.00 在左键松开分支先前的按下分支没有记录 `infoUi.press`，而松开分支在 M3.00 新加的提前 `continue` 又让旧处理块不可达，实际表现为查询面板分类/EXIT/页签点击无响应。
- 修复：`src/app/main.cpp` 把查询面板的命中判定移回左键按下分支：玩家页签/筛选页签/翻页钮按下即生效，分类按钮与 EXIT 仅设置 `press` 并播 UI[1]；松开分支只提交分类切换或关闭并清除按下帧；删除不可达的旧处理块。
- 验证：`scripts/build.sh` 通过；代码路径复核。

## 里程碑 3.03（2026-12-24）查询面板分类悬停热区收紧

- 修复：`src/app/main.cpp` 分类按钮悬停判定从整列 `ly>=282 && ly<446` 改为逐按钮 `282+64p..+40`，空行不再误触发悬停音。
- 验证：`scripts/build.sh` 通过；代码路径复核。

## 里程碑 3.04（2026-12-24）原版加载画面

- 依据：`rich4_loading_scene.asm`（`_rich4_show_loading_scene`）：从 `Data#0x259`（十进制 601）读取 0x96000 字节整屏 640×480 16bpp 位图，直接整屏呈现；`07-characters-ai-savefile.md` §读档要求读档后加载画面至少停留 1000ms。
- 实现：`src/app/main.cpp` 新增 `renderLoadingScreen()`（使用 `Assets::raw555(Archive::Data, 601, 640, 480)` 整屏绘制）；交互模式新游戏开局/读档成功后设置 `loadingUntil=now+1000ms`，加载期间只处理退出、丢弃输入并绘制 Data#0 光标；新增 `--loading-test 1` 无头截图钩子便于直接渲染该画面；新增 `loading-scene` 冒烟用例。
- 验证：`scripts/build.sh` 通过；`--loading-test 1 --shot build/tmp_loading.png` 输出原版 Loading 画面；视觉确认 Corkboard/“Loading” 图与原版 Data#601 一致。

## 里程碑 3.05（2026-12-24）月结报告输入对齐

- 依据：`09-ui-layout.md` §7.12 月结报告窗口过程只处理左/右键松开（WM_LBUTTONUP/WM_RBUTTONUP → `fcn_0044ee18(1)`），没有 WM_KEYDOWN 分支。
- 修复：`src/app/main.cpp` 月结报告 KEYDOWN 链改为空分支，键盘不再停语音或跳过当前步骤；右键松开与左键一致，调用 `audio.stopVoice()` 后清除 `monthUi.wait`。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=320 fail=0`。

## 里程碑 3.06（2026-12-24）喜从天降鼠标甩动跳边

- 依据：`13-mini-games.md` §4.4 / `rich4_small_games.asm` `fcn_00413248`：每 50ms 拍比较记录值 `ref_0047504f` 与当前鼠标 x；`记录值-当前x > 8` 时 `SetCursorPos(0,y)` 并把记录值写成 0；`记录值-当前x < -8` 时移到 639 并把记录值写成 639；未跳边时不更新记录值。
- 实现：`src/game/minigame.h` 增加 `debugTicks()`/`debugGiftBoom()`；`src/app/main.cpp` 增加 `giftMouseWarpTarget()` 与喜从天降逻辑拍检测，在玩中且未爆炸时以 `SDL_RenderLogicalToWindow` 换算逻辑 x=0/639 后调用 `SDL_WarpMouseInWindow`；进入小游戏时以当前逻辑鼠标 x 初始化记录值，推进/结束阶段停止跳边。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=320 fail=0`。

## 里程碑 3.07（2026-12-24）上市公司资讯走势线与饼图

- 依据：`rules/09-ui-layout.md` §7.6 与 `rich4_ui_stock.asm` 公司资讯框——走势线为白色 1px 线，从历史游标槽开始（若游标槽为 0 则从 0 开始）读取最多 144 个样本，遇 0 样本停止，y 不裁剪；饼图仅显示当前玩家（红）与他人（蓝），比例按当前玩家持股 / 10000，从 12 点方向顺时针，并绘制下椭圆柱身、上椭圆与两侧黑边。
- 修复：`src/app/main.cpp` 公司资讯框走势线改为白色 1px 像素连线（`argb(0xFFFFFF)`，Bresenham 步进），按 `stockHistoryCursor()`/`stockHistoryAt()` 读取样本并在 `v<=0` 处停止，移除 Y 裁剪并允许水平线；饼图由按角色/已持有总量改为当前玩家红色 + 他人蓝色、比例 /10000、下椭圆 (414,343)-(591,401) + 上椭圆 (414,336)-(591,394) + 两侧黑边 x=414/590（y=365..372）；`--stock-daily` 支持重复指定以构造多日历史。
- 验证：`scripts/build.sh` 通过；`--stock-give 0:0:2500` + 五次 `--stock-daily` + `--open-stock --stock-sel 0 --stock-view 2` 截图确认白色走势线与约 1/4 红饼图；新增 `stock-company-info` 冒烟用例，全量 `scripts/smoke.sh` → `pass=321 fail=0`。

## 里程碑 3.08（2026-12-24）公司资讯总部图与高低价标签

- 依据：`rules/09-ui-layout.md` §7.6 / `rich4_ui_stock.asm` `fcn_00429d65`：上市企业总部图贴于 (50,107)，图帧由原版表 `0x475530`（8 地图×12 类别）给出，值为 15/24 时按企业股票槽 `+0x19` 分别 `slot-3`/`slot-2` 修正；最高/最低价标签为 12px，右缘 x=88，y=最高点−8 / 最低点+8。
- 修复：`src/game/board.h` 增加 `mapIndex()` 只读访问器；`src/app/main.cpp` 公司资讯框按 `kHqFrame[8][12]` 选择 Panel#75 第 3..28 帧在 (50,107) 绘制总部图；新增最高/最低价 12px 标签（`drawShadowRight(fmtPrice(...), 12, ..., 88, hiY-8/loY+8)`）。
- 验证：`scripts/build.sh` 通过；公司资讯截图确认中国信托总部银行图与左右价签；全量 `scripts/smoke.sh` → `pass=321 fail=0`。

## 里程碑 3.09（2026-12-24）公司资讯静态标签

- 依据：`rules/09-ui-layout.md` §7.6 与 `rich4_ui_stock.asm` 公司资讯初始化段：Panel#75 帧 2 载入后写入 11 个 16px 右对齐（align 6：x 右缘、y 垂直中心）标签与 2 个 12px 居中（align 2）标签，白色 0xF0F0F0 + 0x101010 阴影；面板贴屏原点为 (26,52)。
- 实现：`src/app/main.cpp` 新增 `drawShadowRightMid`（x 右缘 + y 垂直中心），绘制「本月盈餘／平均盈餘／經 營 者」「成交價／漲  跌／週均價」「交易量／漲跌幅／月均價／歷史高價／歷史低價」以及「半年內股價走勢線圖」「持股比例」。
- 验证：`scripts/build.sh` 通过；`--stock-view 2` 截图确认标签与数值列、走势图、饼图对齐；全量 `scripts/smoke.sh` → `pass=321 fail=0`。

## 里程碑 3.10（2026-12-24）公司资讯数值垂直居中

- 依据：`rules/09-ui-layout.md` §7.6 行 569：本月盈余/平均盈余右对齐 (309,123)/(309,162)，成交价/涨跌/周均价列 x=453 y=123/162/203，交易量/涨跌幅/月均价/历史高价/历史低价列 x=589 y=123/162/203/243/283，全部与静态标签同为 align 6（右缘 x、垂直中心）。
- 修复：`src/app/main.cpp` 公司资讯框 11 个数值绘制由 `drawShadowRight(..., yTop)` 改为 `drawShadowRightMid(..., cy)`，消除与左侧标签 4–6px 的上下错位。
- 验证：`scripts/build.sh` 通过；截图确认行内标签与数值同高；`scripts/smoke.sh` 全量。

## 里程碑 3.11（2026-12-24）乞丐施舍与迁移

- 依据：`rules/01-turn-and-movement.md` §7.1 第 2 步 / §6.6、`rules/08-assets-and-animations.md` §1.2、`rules/06-events-gods-places.md` §1。原版破产者 `who_plays=0` 会留在原节点成为乞丐；玩家停在其节点时付 1000×物价指数给系统（计入乐透奖池），然后乞丐被移到远处随机空节点。
- 修复：`src/game/board.cpp` 的 `handleArrival` 在 `wasStopping` 时查找同节点破产者，弹「施捨給乞丐」并调用 `transfer(pi,-1,alms,0)`，若付款导致当前玩家破产则交给破产流程并结束本回合；`bankrupt()` 保留节点并把 `spriteSlot` 设为 18；新增 `Game::moveBeggar(int,int)` 选择距原节点任一轴 ≥300 像素的空节点（不足则任意空节点），随机设置邻接 `lastNode` 与朝向；`src/app/main.cpp` 渲染破产者（B+18）不再跳过非 active 玩家，并加 `--debug-bankrupt` 处理顺序便于测试。
- 验证：`scripts/build.sh` 通过（仅已有警告）；`--stand-p 0:23 --stand-p 1:23 --debug-bankrupt 1 --arrive 0` 输出 `log: alms p0 -> beggar p1 1000`、`log: beggar p1 moved 23 -> 89 (1440,863)`，现金由 100000 变 99000；截图确认乞丐帧；全量 `scripts/smoke.sh` → `pass=323 fail=0`。

## 里程碑 3.12（2026-12-24）读档清空节日音乐计数

- 依据：原版 `ui_save_load.asm loc_00404104` 在读完存档后将节日音乐计数 `0x46cb06` 清零并停掉节日音乐，再切回下一首背景音乐；因此读档不应继承存档前的节日音乐状态（`docs/progress.md` 旧条目“节日音乐计数不随自定义存档保存”与这一原版行为一致，补上的是读档时的清理）。
- 修复：`src/game/board.cpp` 的 `Game::deserializeState` 在读档重置区清零 `m_festMusicTheme`/`m_festMusicDays`，并清空 `m_festAnimPending`/`m_festAnimRes`/`m_festAnimSfx`，避免同一进程内读档后继续播放节日音乐或残留节日 FLC。
- 验证：`scripts/build.sh` 通过；`--date 2000-12-25 --holiday-test` 先用 `--load-test` 读入普通日期存档，输出 `festival: music=0 restday=0`；`scripts/smoke.sh` 新增 `holiday-music-reset-on-load`，全量 → `pass=324 fail=0`。

## 里程碑 3.13（2026-12-24）拍卖竞拍者行按座位号定位

- 依据：`rich4_ui_auction.asm` 行循环 `mov esi, 0x50` → `add esi, 0x78; inc ebx`（座位 0..3），状态为 0 的席位只跳过绘制、不压缩纵坐标；右侧玩家发言气泡本来就按 `auctionSpeechSlot()` 座位号定位，只有行绘制此前使用连续 `row`。
- 修复：`src/app/main.cpp` 拍卖右侧玩家行改用 `const int y = 80 + 120 * i;`，移除局部 `row` 计数。
- 验证：`--humans 2 --auction 2002 --auction-click 405,421` 流程中玩家 0 为卖方、玩家 1 放弃（state -1）、席位 2/3 仍参与；截图确认放弃席位保留空白且后两位保持 y=320/440。全量 `scripts/smoke.sh` → `pass=325 fail=0`。

## 里程碑 3.14（2026-12-24）原版开局动画

- 依据：`rich4.asm` `fcn_00415872`（~27648–28060 行）、`rules/12-audio.md`（Effect#25 开场 / FLC 第 20 帧 Effect#26）、`Jump.mkf` 资源 45(0x2d SMP：0 飞机外观、1 天空、2 门板、3..14 角色)、46(0x2e FLC 220×240 舱门 15 帧 71ms)、47..58(0x2f..0x3a 跳跃/坠落 640×480 40 帧 28ms)、59..70(0x3b..0x46 伞降 640×480 37 帧 42ms)。
- 实现：`src/app/main.cpp` 新增 `OpeningSegment`/`openingBuildTimeline`/`openingDrawSegment`/`openingRenderAt`；交互新局在加载画面结束后按 FLC 自带 delay 播放舱门→跳出→伞降，跳出段同时绘制下一位角色（Jump#45.3+char 锚点 (270,220)）和门板（帧2 锚点 (150,60)），伞降段铺天空帧1；点击/按键跳过当前段；Effect#25 开场播放、每名玩家跳出 FLC 第 20 帧播放 Effect#26，受 `--mute` 控制；读档与无头测试不触发。
- 测试：新增 CLI `--opening-test <ms>`（渲染指定毫秒到 `--shot`，打印 `opening scene at ...`）与三个冒烟用例 `opening-door`/`opening-jump`/`opening-parachute`；全量 `scripts/smoke.sh` → `pass=327 fail=0`；截图 `build/tmp_open_500.png`、`1500`、`3000`、`6000`、`10000` 验证四阶段画面。

## 里程碑 3.15（2026-12-24）开局动画跳过结束整个开场

- 依据：`rich4.asm` `fcn_0045144f` 在启用跳过（`0x48c880` 非零）时，收到 `WM_LBUTTONUP/WM_RBUTTONUP/WM_KEYDOWN` 置跳过标志并返回 1；`fcn_00415872` 对舱门、跳出、伞降三处 FLC 调用后都 `test eax,eax; jne loc_00415cad`，即跳过任一 FLC 会直接进入清理并结束整个开局动画，而不是只跳到下一段。
- 修复：`src/app/main.cpp` 新增 `openingSkipAll`，交互开局收到任意键/鼠标释放时直接把 `openingMs` 推到 `openingTotalMs`；新增 `--opening-skip-test <ms>` 测试钩子，输出 `opening skip: total=... at=... segment=... after=... remaining=0`。
- 验证：`--opening-skip-test 1500` 输出 `opening skip: total=14366 at=1500 segment=1 after=14366 remaining=0`；全量 `scripts/smoke.sh` 新增 `opening-skip-aborts-all` → `pass=328 fail=0`。

## 里程碑 3.16（2026-12-24）已知差异复核与文档整理

- 复核 `docs\progress.md` 原“已知差异与后续”与当前代码：面板按钮音效/按下帧、卡片/道具/事件/银行/拍卖语音等旧条目多数已在 M0.59–M3.15 补齐或过时；`main.cpp` 现有 95 处 `uiSfx` 调用，主要面板与角色语音均已接入。
- 确认仅余硬限制：四图全通结局 AVI 为原版 `Media\*.avi` IV50（本机无解码器，`Rich4\*.avi` 为 5112 字节占位）；`--orig-export` 原版存档写出未在正版游戏内实测；大富豪模式/跑马灯属 Web 重制版新增内容，不在原版还原范围。
- 文档：在“已知差异与后续”顶部新增 M3.16 现状摘要，明确硬限制/非范围项/后续精修项，避免旧里程碑备注继续被当作当前待办。无源码改动，全量 `scripts/smoke.sh` → `pass=328 fail=0`。

## 里程碑 3.17（2026-12-24）原版存档导入/导出字节一致回归

- 目标：针对“原版 SAVE*.DAT 导出未实机验证”这一遗留风险，先用自动化回归锁定无修改回写语义。
- 实现：`scripts/smoke.sh` 在 `SAVE0` 存在时追加 `orig-export-bytes` 用例：不注入测试日期，执行 `rich4.exe --orig-load "$SAVE0" --orig-export "$OUT/orig_export.dat" --shot ...`，断言 `orig-export ... -> 1` 且 `cmp -s` 与原始存档字节一致；不修改游戏源码。
- 验证：手工命令 `--orig-load D:\MyGames\大富翁4超时空之旅\Rich4\Save0.dat --orig-export build\smoke\orig_export.dat` 输出 `orig-export info: original=1 gmap=3 date=2002-10-23 players=4 chars=5,4,11,3`，`Get-FileHash` 两侧相等；全量 `scripts/smoke.sh`（带 `SAVE0`）→ `pass=330 fail=0`。

## 里程碑 3.18（2026-12-24）银行大厅按钮有效性与禁止符号对齐

- 依据：`rules/09-ui-layout.md` §7.7 / `rich4_ui_bank.asm`：暂停放款时贷款按钮上画 Panel#23 帧 23（锚点 14,14 于 345,345）；大厅 hot zones 申請貸款 (282,324)-(408,366) 仅在未停贷时可点、償還貸款 (470,326)-(590,366) 仅在 loan>0 时可点；董事长室禁止符号按锚点 (67,324) 绘制。
- 修复：`src/app/main.cpp` 增加 `bankLobbyLoanAllowed` / `bankLobbyRepayAllowed`；大厅渲染在停贷时補禁止符號；董事长室禁止符號改用 `blitAnchored`；将 BankCounter 鼠标松开处理抽成 `bankLobbyClick(lx,ly)` lambda，无效点击返回 0 不打开键盘/不播语音，有效时分别打开贷款/还款数量键盘并播 #78/#82 语音；新增 `--bank-lobby-click x,y` 无头钩子。
- 验证：构建通过；`--bank-lobby-click` 五种状态验证（停贷点贷款/贷款打开/无贷款点还款/有贷款点还款/EXIT）；新增 `scripts/smoke.sh` 用例 `bank-lobby-stop-loan`、`bank-lobby-loan-open`、`bank-lobby-repay-disabled`、`bank-lobby-repay-open`、`bank-lobby-exit`；全量冒烟 `pass=333 fail=0`。

## 里程碑 3.19（2026-12-24）圣诞节活动：原版音乐映射、地图文案与正常换日发卡

- 用户反馈（2026-12-24 晚）：明天是圣诞节，当前圣诞节背景音乐不对，也不会给玩家发卡片；要求参照原版完善。
- 依据：`rich4.asm:16195-16245` / `rich4_player_core_actions.asm:4833` / `fcn_00452444`；原版音频表主题 13=MIDI14-1、14=MIDI14-2、15=MIDI15、16=MIDI16；节日表地图分支为 4=銀河系和平日、5=恐龍蛋節、6=除夕、其余=聖誕節。
- 修复：`src/core/audio.cpp` `themeFile`/`setTheme` 恢复 14→midi14-1、15→midi14-2、16→midi15、17→midi16；`src/app/main.cpp` 节日音乐 `festivalMusic()+1`、保释音乐改 17/16；`src/game/board.cpp` 节日发卡文案按地图索引分支；新增 `--next-day-test <n>`（`board.h` `debugAdvanceTurns`）以验证正常 `endTurn` 回绕路径触发 `holidayEffects`；`festival:` 诊断行增加 `theme=` 项。另在 `src/app/main.cpp` 于 `--date` 生效后（CLI 新游戏）与交互新游戏入口 `applyNewGameFromUI` 中对当天节日补触发 `game.debugHolidayEffects()`，覆盖原版日期钳制下不会出现、但本作沿用机器真实日期时的“12/25 当天开新局”场景；并在 `scripts/smoke.sh` 为直接调用 `$EXE --newgame` 的 18 条测试命令补齐固定 `--date 2026-12-19`，避免系统日期进入节日影响回归。
- 验证：`--holiday-test`（2026-12-25）输出 `festival: music=13 theme=14 restday=1` 且发卡；`--next-day-test 2`（2 人，12/24→12/25）阿土伯与孫小美各得 1 张卡并播聖誕節文案；`--newgame --date 2026-12-25` 开局即各发随机卡；地图 4/5/6 分别输出銀河系和平日/恐龍蛋節/除夕；新增 `holiday-eve-map6-2026`、`holiday-galaxy-2026`、`holiday-xmas-music`、`holiday-next-day-christmas`、`holiday-newgame-christmas`，更新 `holiday-cny-2026`（theme=15）与 `holiday-eve-2026`（恐龍蛋節）；全量 `scripts/smoke.sh` → `pass=338 fail=0`。

## 里程碑 3.20（2026-12-25）节日顺序/日期继承/新游戏触发与速度默认对齐

- 用户反馈：原版新游戏开在节日当天不会弹节日画面；圣诞节正常顺序应为节日 FLC→逐人“卡片告示→得卡反应”，而不是先放完所有卡片再放反应；设置里改日期后新游戏应沿用；体验速度仍偏慢/帧率偏低。
- 依据：`rich4.asm` `fcn_00452444`（bit1 节日 FLC 同步播完后 bit8 逐人 `receive_random_card` → `fcn_00441f73` 告示 → `fcn_0044f230` 反应）`rich4.asm:16040-16260`；`rules/01-turn-and-movement.md` §4.1 选项日期与全局日期共享；原版零售 `Rich4\RICH4.CFG` 首字节速度=2（最快）。
- 修复：`src/game/board.h` `PassiveAnnounce` 增 `reactionPlayer/reactionPrice`，新增 `queueGainReaction`/`hasPendingFestivalAnim`；`src/game/board.cpp` `holidayEffects()` 为每名在世玩家发卡并挂接得卡反应；`src/app/main.cpp` 节日 FLC 期间阻塞被动告示，被动告示结束后将该玩家的得卡反应入队并用 `afterReaction` 等反应播完再放下一条；卡图显示范围由 18..21 扩为 1..30；删除 `--newgame` 与交互新游戏两处自动 `debugHolidayEffects()`（仅保留 `--holiday-test`）；启动时 `optUi` 日期同步当前游戏日期，交互新游戏在 `dateArg` 为空时以 `optUi` 日期调用 `debugSetStartDate`；`optionsDefaults` 速度默认按零售配置改为 2，并同步现有 `rich4_saves\RICH4.CFG` 首字节 1→2（保留日期等其余字段）。
- 验证：`scripts/build.sh` 通过（仅既有警告）；`--newgame --date 2026-12-25 --players 1 --sim 3 --log 1` 输出 `festival: music=0 theme=0 restday=1` 且无圣诞被动告示；`--newgame --date 2026-12-24 --players 2 --next-day-test 2 --log 1` 输出两张聖誕節被动告示与 `festival: music=13 theme=14 restday=1`；交互主循环静态核对通过（FLC→passive→finish 入队反应→`hasQueuedReaction` 阻塞下一张）；脚本 `scripts/smoke.sh` 更新 `holiday-newgame-christmas-no-trigger`；全量 `scripts/smoke.sh` → `pass=338 fail=0`。

## 里程碑 3.21（2026-12-25）节日 FLC 跳过输入时序

- 依据：原版 `fcn_0045144f`（`rich4.asm:15555`）与 `fcn_004528b9`（`rich4.asm:16433`）在等待期间只把 `WM_LBUTTONUP(0x202)`、`WM_RBUTTONUP(0x205)`、`WM_KEYUP(0x101)` 记为跳过，另处理 `WM_ACTIVATE`（0x3B9）；`WM_KEYDOWN`、`WM_LBUTTONDOWN` 不结束。因此一次点击不能同时结束节日 FLC 和紧随其后的第一张发卡告示。
- 修复：`src/app/main.cpp` 移除 `WM_KEYDOWN`、`WM_LBUTTONDOWN` 对 `festAnimActive`/`gPassiveAnnounce` 的结束；在 `WM_KEYUP`、`WM_LBUTTONUP`（`festAnimActive` 优先于 `gCardAnnounce`）、`WM_RBUTTONUP` 路径按原版跳过，并保留 `noDismissUntil` 150ms 冷却。
- 验证：构建通过；交互脚本（2026-12-25、2 玩家、`--holiday-test --log 1`）截图确认 `flc res=554` 期间点击后立即出现第一张「聖誕節 阿土伯得到購地卡！」卡片告示，约 1.5s 后进入「真好運！」得卡反应；全量 `scripts/smoke.sh` → `pass=338 fail=0`。

## 里程碑 3.22（2026-12-25）神明宣告窗口输入语义

- 依据：原版 `rich4_event_ui.asm` 的 `fcn_00440706` 在 FLC 后调用 `fcn_0043f23e` 等待跳过；等待循环只接受 `WM_LBUTTONUP(0x202)`、`WM_RBUTTONUP(0x205)`、`WM_KEYUP(0x101)`，且要求当前玩家为人类（control+21==1）且未梦游（sleepwalk+55==0）。
- 修复：`src/app/main.cpp` 的 `gGodFx` 文本阶段改为仅在 FLC 时长结束、当前玩家为人类且未梦游时，按鼠标左/右键松开或按键松开跳过；FLC 阶段仍不可跳过。`--god-fx` 无头截图路径保持原行为。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=338 fail=0`。交互路径因 `--god-fx` 钩子在开局/读档时被重置，未能在自动脚本中直接触发神明文本窗口，已按原版代码路径核对。

## 里程碑 3.23（2026-12-25）计时等待窗口的松开跳过语义

- 依据：原版 `fcn_004544f6`（`rich4_sound_effect.asm:915-988`，news/fate/player_say 共用）只把 `WM_LBUTTONUP(0x202)`、`WM_RBUTTONUP(0x205)`、`WM_KEYUP(0x101)` 记为跳过；`WM_KEYDOWN`、`WM_LBUTTONDOWN` 不结束。贷款到期提醒窗口 `fcn_00436034`（`rich4_ui_bank.asm:3014+`）只处理鼠标：左键按下/松开和右键松开，无键盘分支。
- 修复：`src/app/main.cpp` 中 `gFateUi`、`gNewsUi` 改为左/右键松开或按键松开跳过（移除按键按下跳过）；角色反应气泡（`_rich4_player_say` 对应）改为左/右键松开或按键松开时立即停语音并结束反应，按下不再停语音；空降 FLC 的跳过限定左/右键松开或按键松开；贷款到期提醒改为左键按下/松开或右键松开推进，忽略键盘。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=338 fail=0`。交互输入无法在现有冒烟用例中自动模拟，按原版 `fcn_004544f6`/`fcn_00436034` 分支核对。

## 里程碑 3.24（2026-12-25）上市公司分红表文字与静态标签

- 依据：`rich4_ui_stock.asm:3052-3375`（fcn_0042ba97 / 0x464103,0x464168,0x464175,0x46417a,0x46417f）及 rules/09 §7.6。标题 28px 0xF0F0F0 带黑影；其余表头/表体均为 16px 粗体 0x101010 无阴影；12px 粗体静态标签 `人名` align 6 于框内 (104,82)、`公司` align 5 于框内 (18,94)；`紅  利` 16px align 2 于框内 (62,404)；Panel#76.0 原点 (24,24)。
- 修复：`src/app/main.cpp` 分红表绘制补齐 `人名`（屏幕右缘 128、中心 y=106）、`公司`（屏幕左缘 42、中心 y=118）、`紅  利`（屏幕中心 (86,428)）；玩家名/本月盈餘/公司名/红利/盈余/合计统一改为 16px 粗体 0x101010 无阴影，去掉原白/黄色带阴影。
- 验证：`scripts/build.sh` 通过；`build/tmp_m324_div.png` 截图核对三项静态标签与黑色表内文字；全量 `scripts/smoke.sh` → `pass=338 fail=0`。

## 里程碑 3.25（2026-12-25）分红表跳过退场玩家

- 依据：`rich4_ui_stock.asm:3124-3145` 表头循环及 `3211-3241` 红利循环都在 `player_state + 0x15 (active) == 0` 时跳过；之前实现遍历所有 `numPlayers()`，会把已破产退场玩家的名字/上期 `m_lastDiv` 也画进表格。
- 修复：`src/app/main.cpp` 分红表表头、公司行红利单元格与合计行均按 `game->players()[pl].active` 过滤；分红发放入口 `stockDividends()` 原本已只对 active 玩家计算。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=338 fail=0`。

## 里程碑 3.26（2026-12-25）月度结算角色 FLC 完整播放时长

- 依据：原版 `fcn_00450ced`（`rich4.asm:14868+`）与 `fcn_0045144f`（`rich4.asm:15290+`）的 FLC 播放循环：flags 高字节 `(flags>>8)&0xff` 为重复次数（0 表示播放 1 次），每帧按 FLI 头 speed 节拍推进。09 §7.12 表中冠军/悲情 flags 为 0x603/0x403/0x303/0x203/0x003。
- 修复：`src/app/main.cpp` 增加 `kMonthFlcChampRepeats`/`kMonthFlcUnluckyRepeats`，`monthUiStart` 接收 `Assets&`，用 `flcWait()` 按 `frames*delayMs*repeats` 计算悲情/冠军 stats step 的等待时间，取代固定 1.6s；`--month-report` 打印补充 `steps/step/wait`。
- 验证：`scripts/build.sh` 通过；`--anim 1 --month-report 7/12 --month-stats 0:1000:0:0 --month-stats 1:5000:0:0` 输出 `steps=15 step=7 wait=2.56`（悲情，孙小美）与 `step=12 wait=2.84`（冠军，阿土伯），截图确认悲情/冠军庆祝画面；新增两条冒烟用例，全量 `scripts/smoke.sh` → `pass=340 fail=0`。

## 里程碑 3.27（2026-12-25）月结开场等待与舞台切换对齐

- 依据：09 §7.12 第 3–4 步：画出存款牌并加利息后，动画关闭为 3 秒后结束；动画开启则 2 秒后重画舞台、再 1 秒进入悲情/冠军；此前实现把存款牌步骤固定等 3 秒，又额外加入一份 2 秒存款牌重画步骤，动画开启时多等了 3 秒。
- 修复：`src/app/main.cpp` 的 `monthUiStart` 将存款牌步骤等待改为 `anim ? 2.0 : 3.0`，删除动画开启时重复的 2 秒存款牌步骤；保留随后 1 秒 `pose=19` 重画舞台步骤。步骤总数 15→14；`scripts/smoke.sh` 的两个 FLC 等待用例索引改为 step=6/step=11 并同步 steps=14。
- 验证：构建通过；`--month-report 6` 输出 `steps=14 step=6 wait=2.56`，`--month-report 11` 输出 `steps=14 step=11 wait=2.84`；全量 `scripts/smoke.sh` → `pass=340 fail=0`。

## 里程碑 3.28（2026-12-25）月结冠军 FLC 步骤不画小姐

- 依据：09 §7.12 step6 明确注明“这一步原版没有重画小姐（FLC 播放时左侧小姐消失，疑为疏漏）”；此前 `renderMonthReport` 在 `phase==0/1` 时无条件画小姐，导致冠军统计/FLC 步骤左侧仍出现小姐（pose 42）。
- 修复：`src/app/main.cpp` 的小姐绘制条件改为 `(s.phase == 0 || s.phase == 1) && s.stats != 2`，仅冠军 FLC 步骤跳过小姐；悲情统计/FLC 步骤仍正常绘制。
- 验证：构建通过；`--month-report 11` 截图 `build/tmp_m328_champ_no_girl.png` 左侧为背景无小姐；`--month-report 6` 悲情步骤仍显示小姐；全量 `scripts/smoke.sh` → `pass=340 fail=0`。

## 里程碑 3.29（2026-12-25）银行大厅侧栏隐藏与滑入时序

- 依据：`rules/09-ui-layout.md` §7.7 与 `rich4_ui_bank.asm`：进入大厅时账户卡 x=640（`[ref_0048c3d5]=0x280`）在屏外，大厅两个选项与 EXIT 完整可见；点击申请/偿还（`loc_00435d48`/`loc_00435da4`，分别检查停贷 `+0x496ba4`/无贷款 `+0x496b8c`）后设 `delta=-40`、`state=5/9`，50ms 定时器每拍左移 40px 到 x=440（5 步约 250ms），再进入键盘。
- 修复：`src/app/main.cpp` 中 `gBankCardDx` 初值改为 200（隐藏）；大厅仅当 `bankPrompt != 0 || gBankCardDx < 200` 时绘制 Panel#23.15 账户卡与日历；数量键盘仅在 `bankPrompt != 0 && gBankCardDx == 0` 时绘制且只接受主键盘/鼠标键操作；帧循环改为依据 `bankPrompt` 显示状态以 50ms 步进在 0↔200 间滑动（打开键盘滑入，关闭滑回）；滑动中 `bankSlideLocked()` 屏蔽输入，离开银行场景重置 200；无头 `--bank-prompt`/`--bank-lobby-click` 打开提示时直接设为滑入完成态。
- 验证：构建通过；`--bank-lobby-click 345,345 --bank-stop-days 1` 截图大厅两侧文字与 EXIT 完整可见（无侧栏遮挡），`--bank-lobby-click 345,345` 截图显示滑入完成后的账户卡+日历+数量键盘；全量 `scripts/smoke.sh` → `pass=340 fail=0`（含 bank-lobby-stop-loan/loan-open/repay-disabled/repay-open/exit）。

## 里程碑 3.30（2026-12-25）拍卖结果对话气泡

- 依据：`rules/09-ui-layout.md` §7.7 拍卖结果与 `rich4_ui_auction.asm` / `fcn_0044ec30` / `fcn_0044ecb6`：结果阶段以 Panel#26 帧 1（142×113，锚点 (410,60)）绘制对话气泡，20px 0x101010 文字居中于帧中心 (407,57)，显示「%d元成交」「恭喜X購得此地！」或「無人出價，宣佈流標。」。
- 修复：`src/app/main.cpp` 拍卖结果绘制改用 `Panel#26` 帧 1 锚点气泡与居中 20px 黑字，替换底部 (320,436) 16px 黄字；`src/game/board.cpp` 流拍消息补齐句号，无人参与拍卖分支同样进入结果阶段显示流标气泡。
- 验证：重新构建通过；`--auction 2002 --auction-click 405,421 --sim 120/300` 截图 `build/tmp_m330_auc1.png` / `tmp_m330_auc2.png` 分别显示「3000元成交」与「恭喜錢夫人購得此地！」；经 `rich4_text_drawing.asm` 核对原版 DrawTextA 无自动换行（flags=0，仅按换行符分行），长文本溢出气泡属原版表现；全量 `scripts/smoke.sh` → `pass=340 fail=0`。

## 已知差异与后续

> **M3.16 复核（2026-12-24）**：以下长段是历史累积备注，部分条目后来已由更新里程碑解决。按现行代码、规则文档与全量 `scripts/smoke.sh`（pass=328 fail=0）复核，当前明确未完成或受限的项目：
> - **四图全通结局 AVI**：原版 `Media\*.avi` 为 Indeo Video 5（IV50），本机无解码器；`Rich4\*.avi` 是 5112 字节占位。按不引入外部解码库的约束，过关后保留静态画面并退出。
> - **原版 SAVE*.DAT 导出（`--orig-export`）**：M3.31 已对 4 份真实原版存档做无修改导入导出逐字节比对并全部一致（Rich4/Save0.dat、Rich4/SAVE1.DAT、Rich4add/SAVE2.DAT、MultiverseJourney/SAVE1.DAT）；尚未在正版游戏中实机保存后比对。
> - **大富豪模式/跑马灯等**：属于 Web 重制版新增内容，不是原版规则，不在本项目的原版还原范围。
> - **面板按钮按下帧/音效与部分台词**：抽查 `src\app\main.cpp` 已有 95 处 `uiSfx` 调用，主要面板与角色语音均已接入；旧备注中的“未接入”多数过时，但未做逐面板像素级核对，保留为后续精修项而非阻塞项。

- 投影 M1.36 起已改用原版查表（0x46ccf0/0x474910，运行时从 Rich4.exe 加载），M1.37 起默认缩放为原版 1.0；M1.48 起默认缩放时地面按原版扫描线渲染（0x473610 格顺序 + `fcn_004557a1`/`fcn_0045596a` 16.16 定点填充），M1.51 起所有缩放（含 0.15..3.0 重构版缩放）均走原版扫描线（zoom<1 枚举全图格，超 ±14 格窗口为仿射外推）。
- M2.65 命运全屏卡已显示 Panel#66.1+Data 插图+原版文本并按 2400ms 阻塞；M2.85 起改为 1.6s 卡片→执行效果→0.8s 两阶段（可跳过）。
- 命运/新闻的牌堆与指针已随自定义存档写入；被动卡（嫁祸/免费/免罪）已接入过路费/设施费/查税卡/魔法屋/梦游/陷害、命运 6/7/12/13/33..36 与新闻 #29；M0.51 起人类过路费/设施费的免费卡与嫁祸卡改为原版询问（是/否、多候选列表选择、电脑嫁祸目标按敌意/随机规则）；保险体系已补全（M0.48：理赔由保险企业出资、保险天数每日递减与 0x80 到期标记、罚款/冒贷理赔）；旅馆住宿已完成（M0.49：住宿计费与回合跳过、退房走出、旅馆费用住院/坐牢/出国理赔、不触发免费/嫁祸卡）。
- 原版存档未首次落地玩家：M1.43 起读档后按原版首回合空降随机落点到空地（空降动画沿用 `gStartDrop`，落点用 `nextRandom()`，不保证与原版逐拍一致）；`--orig-load`/`--load-test` 测试钩子已移到模拟循环之前。
- 存档/读档可用（自定义 `R4SV0002` 格式，不含镜头与窗口状态；M1.46 起含时光机快照 `SNAP1` 块，旧档缺块则快照为空，原版快照区已由 M1.47 导入/导出；M1.40 起可只读导入原版 SAVE*.DAT 并在原版槽位无自定义档时于读档面板列出；M1.41 起 `--orig-export` 可按原版布局写回 SAVE*.DAT，M3.17 起脚本用 SAVE0 校验无修改导入导出字节一致、未在正版游戏实机验证；M1.42 起读入的原版档保留原始字节模板并在内存中往返字节一致（模板外的未知字段/快照保持原值），新局/自定义读档清除模板，写档仍为自定义格式）；新游戏设置界面已完成（`--newgame` 参数与游戏结束画面）；小游戏三款已实现（M0.55 已补企鹅原版寻路与礼物接物框，M0.56 补礼物原版状态机，见 M0.27/M0.55/M0.56）；音频已实现（音效/语音 WAV + MIDI 音乐；月结报告语音自动播放与角色 FLC 已接入；界面音效已按 M0.50 规范化接入工具列/存读档/询问框/帮助/AI 面板与错误提示；M0.58 起 `#NNNN` 前缀解析与新闻/命运自动语音已接入，道具/卡片/事件/拍卖/银行等其余台词的语音号与部分面板按钮音效尚未接入；M0.66 起拍卖公告 131/132/135/136–147/148 与角色/事件台词语音已接入；M0.67 起商店/银行/乐透面板台词（0–10、75–76/78–80/82–85、11/13–16）已接入，M0.68 起乐透开奖 17–19、20–31、32–34 已接入，M0.69 起魔法屋 37–41、46–57 已接入，M0.70 起医院柜台 127/129/130 已接入，M0.75 起医院/监狱探视画面（Panel#65/#63，床位/牢房/护士/提示框/气泡/点券牌与鼠标键盘操作）已接入（M0.76 起魔法屋 Panel#18 画面与施法 FLC#20 已接入，M0.77 起乐透开奖全屏画面（Panel#15 舞台/主持/女郎/气泡/爆炸/号码球/四玩家框 + FLC#16/17）已接入；开奖音效 #57/#58 与 MIDI09 已接（M0.77/M0.78）），乐透 35–36 已由 M2.02 接入（收尾等待 M2.05 起 max(2.0s, 语音长)，M2.13 起全部台词阶段）、医院 128 经查 RICH4.EXE 0x475cc8 无引用、NPC 道谢 123–126（无在押 NPC）（魔法屋 42–45 已作为 M0.89 投降/死神召唤对话语音接入）、M0.71 起銀行特別融資（无息无期限、预留金补足、经营权易主强制还款）、董事长室界面、存档 v2（兼容 v1）与董事长语音 86–91 已接，董事长台词框 Panel#23.22 已接（M0.72），M0.78 起银行/魔法屋/探视/设施类型面板按钮音效与悬停帧已接入，账户卡与银行侧栏日历滑入动画（M0.82/M0.83）已接且滑入期间屏蔽鼠标点击（M0.84），其余面板按钮音效/按下帧仍未接；M0.94 起乐透付钱 Effect#31、拍卖出价 #63/落槌 #29、股市确定买卖 #40/#41 与取消 UI[3]、上市公司分红 #61、新游戏开始 Effect#5 已接入）。道具 1..13 均有效果（时光机快照已含 stocks/playerStocks/commercials/history 等）；商店卡片/道具买卖已含店主赠品与营业额（M0.37，AI 商店已实现）；工程车拆房已按原版补上敌意 +30×PI 与梦游/住宿限制（M0.92）；机器娃娃已按原版走 9 步、清节点物件并在移除神明时成对生成另一只（M0.93，06 §5.2）；传送机不检查目标是否在当前视口内（`--pick` 不受限）。神明系统已接入（M0.52 起天使/恶魔/土地公落地效果按原版规则：天使免费加盖（含空地设施设型，M0.73）/不检查地主，恶魔拆一层且对原地主附加 30×PI 敌意，土地公按地价×PI×(等级+2)/5 附加敌意并夺地，落地讯息与福神/天使/恶魔/土地公反应台词 M0.73 接入，住宿中他人旅馆不触发；M0.53 起 1..12 成对轮换、13/14 每月 1 日重放、恶犬追土地公与车辆免伤、礼物空道具池不拾取、离开台词仅限 5..8/15；恶犬/地雷/点券/卡片翻转 FLC 与礼物/宝箱音效 M0.79 补上，大富翁跑马灯未实现）；AI 敌意已实现（无大富豪模式跑马灯）；查询界面已完成（M0.31；M0.80 资产页字号对齐原版 09 §7.10）。M0.99 起股市面板按钮按下态（09 §7.6/§7.2）与按钮悬停音效 UI[0] 已接入；M1.00 起旅馆/购物中心转盘画面（Panel#68..#70，天使帧 0/1，Effect#52/55）与航空公司/保险公司转盘（Data#517.5 与 02 §4.4 四张表、暂停地图与解除挂起后补落地神明/工程车）已接入；M1.01 起过路费/设施费提示队列（收费提示→神明修正→敌意→被动卡→死神代付）、同盟分成、旅馆/购物/加油站收费文案与免收 9 种原因提示按 02 §3.3–3.7/§4.3–4.4 对齐，旧简化收费文案与原 7/8/15 号神归零已移除。
- 医院/监狱门口节点 8001/8002 已有出院/出狱走门口格流程（见 M0.38）；医院/监狱探视全屏画面见 M0.75；商业企业格（6001..7999）已做一级市场认股与基础停留收费（resolveCompany）；类别 11 建设服务已实现选地加盖与工程费（见 M0.29；M0.81 起建设服务与机器工人 9 对人类空地设施弹出 5 选 1 设施类型选单并按原版规则收费，AI 自地随机/他地公園；M0.86 起天使/福神/魔法屋空地设施路径同样弹出 5 选 1 设施类型选单，AI 规则与建设服务一致）。消失（出国/外星人）计数器与离开/重现 FLC 已按原版补全（M0.96：fcn_0040d375 / fcn_0040d4e5 计数语义与 Data#533/#558 动画）；M1.03 起住院/坐牢/破产入场播放原版 Data#524/#538/#555 FLC 与 Effect#92/#94/#100；M1.06 起开局空降 Data#559+角色 FLC 按原版规则接入；M1.07 起商店商品清单/持有格滑入动画与页签/EXIT/持有格按下态接入；M1.08 起破产全流程（Data#555/556 动画等待、只转移实付金额、资产释放、最多 3 场公开拍卖、单人失败/全AI/最后胜者判定、15 日分红遇破产推迟）已按 02 §9.1/§9.3 接入；M1.09 起遥控骰子点数选择界面按原版 Panel#72.0 @(92,300)、悬停骰面帧、左键选 1..6 / 右键取消与指针移到 (220,320) 对齐（09 §7.5）；M1.10 起生日/抢夺选卡窗口与道具面板第 14 格「下车」按下态按 09 §7.1/§7.2/§7.3/§7.5 对齐（内容右下移 1px、格上/左边缘压暗 1px，松开选定不复查位置，右键取消）；M1.11 起电脑使用卡片/道具的宣告画面（Data#517.5 消息框 + "使用%s" + 卡片 Data#570+id 大图，1500ms 可跳过）已按 09 §7.2/§7.3 接入；M1.12 起商店打开先进入「说话」阶段（气泡招呼台词，语音结束/2000ms/点击跳过）再滑入（清单/持有格），说话与滑入期间点击跳过、右键只跳过不离开，滑入完成后才允许交互；M1.13 起原版结束流程接入（失败流程 Data#556 后显示「PLAY AGAIN?」Panel#112 标题与倒计时数字，任意键/鼠标按下再来一局→读档界面，10 秒超时回主画面；结束码 1/3 回新游戏主画面）；M1.14 起 GO 按钮按 09 §5 对齐（Panel#7 帧 0/1 闪烁、2/3 停留红禁止、4/5 乌龟，Panel#8 掩码分区，紫色外框拖动并夹紧 0..568/0..413，机车/汽车骰子数槽切换，停留中人类需按 GO 才结束回合并保留骰子数不可改）；M1.15 起单人过关（结束码 2）显示原版过关画面（JUMP.MKF 城市图横滚、角色/财神、四图面板滑入与星章、悬停标签、左键选定盖对勾并回新游戏设置、右键直接回设置；四图全通结局 AVI 未实现）；M1.16 起神明附身宣告画面（Data#540..551 FLC + 底部 28px 白字 2400ms、FLC 播完显示、文字阶段可跳过）已按 11 §3.2 接入；M1.17 起商店商品行按下立即买、EXIT 松开挥手告别（店主挥手手臂帧 + 再见气泡）按 09 §7.4 接入；M1.18 起标题主菜单按原版 rich4_ui_main.asm 接入（Data#1 底图 + 五个按钮常态/悬停帧、悬停与点击音效、START/NEW STAGE→新游戏设置、LOAD→读档、OPTION→选项面板、EXIT 退出、V3.11 版本号、MIDI01 标题音乐），结束码 1/3 回标题主菜单（原 M1.13 句中的“回新游戏主画面”已更正）；M1.19 起商店店主脸部动画按原版 50ms 定时器接入（眨眼/换眼神/嘴型补丁帧、说话中嘴型动画、页面切换重置）；M1.20 起银行柜台（50ms）与董事长室（100ms）脸部动画按 09 §7.7 / rich4_ui_bank.asm 接入（眨眼/换眼神/嘴型补丁帧，董事长室恢复底图脸并隐藏大厅账户卡，顺带修复特别融资后残留询问状态，`--bank-face` 测试钩子）；M1.21 起每月银行结算报告小姐脸部动画按 09 §7.12 / rich4_monthly_settlement.asm 接入（100ms 定时器：眨眼 1/32、换眼神 1/32，眼/嘴补丁帧按姿势 0/1/2/4/5 与 §7.12 表，嘴型仅在对话或嘴未合上时动作，`--month-face` 测试钩子）；M1.22 起乐透选号女郎脸部动画按 09 §7.8 / rich4_ui_letou.asm 接入（100ms 定时器：眨眼 1/32、帧表 {3,4,3} 后第 4 拍还原；嘴型仅在对话或倒计时未到时动作，1/4 概率张嘴帧 5/6 并保持 1..7 拍，`--lot-face` 测试钩子）；M1.23 起董事长室台词框（2000ms 定时、可点击跳过，#0086/#0087/#0089/#0090/#0091 与进入数量输入/返回大厅的状态迁移）及週轉/歸還/EXIT 按钮按下态（帧 17/19、文字下移 1px、松开执行不复查位置、成交后不再播 #0091）已按 09 §7.7 / rich4_ui_bank.asm 接入；M1.24 起通用数量键盘窗口（Panel#21 底图/按下键帽/数字帧 + Panel#22 点击码表）按 09 §7.7 / rich4.asm `fcn_00452c02` 接入，银行柜台申請貸款/償還貸款与董事长室週轉現金/歸還款項共用（拖动夹紧、MAX/Enter/C/退格/数字上限截断、滑条 34 点表），取代此前 Data#517.5 黄色金额输入提示（`--keypad-codes`/`--keypad-press`/`--keypad-slider`/`--keypad-pos`/`--bank-prompt` 测试钩子）；M1.25 起股市買進/賣出与一级市场股份认购张数改用同一通用数量键盘（AskKind::StockAmount、`stockInputMax`/`stockCommitQuantity`/`stockSubscribeMax`/`stockSubscribeCommit`/`stockSubscribeCancel`，上限=当日可买量与存款/股价较小值或持股、认购上限，0 张或取消不成交，`--stock-keypad`/`--subscribe-ci` 测试钩子）；M1.26 起原版「新游戏设置」界面按 `rich4_new_game.asm` 接入（JUMP#8 面板/角色格/对勾/按下帧/下拉菜单/背景压暗滚动、Data#2 角色格、`--setup-hover-hit/--setup-press/--setup-drop/--setup-drop-hover` 测试钩子）；M1.27 起新游戏设置的角色选择上限按原版修正为人数（`numChosen < 人数`，`chosenAi` 标记电脑），OK 后进入自动补位（100ms 节拍中第 11 拍起从 `rand()` 抽未选角色补入下一槽、置位电脑、补满后再等一拍 `applyNewGameFromUI` 开始；`--setup-pick`/`--setup-auto` 与 `--setup-test ...;pick=..;auto=..` 测试钩子），M1.28 起补位满后按原版 50ms 过渡（角色格上移、设置面板右移、底栏已选玩家图标 `JUMP[9+角色*3+行进方式]` 右移并换帧，离屏后开局；过渡中按键/鼠标松开立即开局，`--setup-trans <ticks>` 与 `--setup-test ...;trans=..` 测试钩子，`--setup-ui 2 --setup-auto 22 --setup-trans 5/12/60` 截图验证），角色格红叉状态 2→4 经查仅由破产流程写入，不属新游戏界面（M1.26/M1.27 句已更正）；M1.29 起选项面板文本/坐标/标记按原版对齐（10 个原版标签 15px 黑字、Data#3.5/3.9 选中标记、8 首原版曲名 12px 白字黑影、日期更改/熱鍵設定/遊戲說明、Data#3.3/3.4 取消/確定按钮，`--options-ui` 截图验证）；M1.30 起选项面板按原版区分 mode 0（标题：日期更改/熱鍵設定/遊戲說明，Data#3.10）与 mode 1（游戏内系统：重新遊戲/認輸投降/結束遊戲，Data#3.11，移除自创投降按钮；`--options-mode`/`--options-click` 测试钩子）；M1.31 起快捷鍵設定表按原版重做（`kHotkeyNames[28]` 改原版动作名，Data#3.1 @(156,72)，动作名/键名 12px 粗体黑影按原版坐标 x=62/208 与 x=132/284 分两列、键名 0..7 白 8..27 黄，原始設定/取 消/確 定 按钮 15px 黑字居中与热区 y278..312，`--hotkey-sel` 监听高亮；中文因 GDI 粗体 tofu 用常规字重+1px 重绘近似）；M1.32 起快捷鍵表监听键格按原版 100ms 白块 53×13 闪格（黑字键名）+ 仅键名列热区（左 x∈[105,160)、右 x∈[257,312)，y=(ly-97)/16），`--hotkey-flash`/`--hotkey-cell` 测试钩子；M1.33 起快捷鍵監聽按原版對齊（78 鍵表內捕獲、Ctrl 置 0x1100 繼續監聽、重複鍵忽略、右鍵監聽中恢復舊鍵/非監聽僅關窗口、鍵名用原版表名且空鍵不畫，移除监听提示文案，`--hotkey-press`/`--hotkey-right` 测试钩子；M1.34 起快捷鍵窗口按下態、鬆開執行與 250ms 閃格節拍按原版接入（`hkPress` 熱區判定、`hotkeyUiMouseDown/Up`、监听中忽略键格点击、`--hotkey-btn`/`--hotkey-hold` 测试钩子）；M1.82 起按下內陷由 bevel 近似改為原版 fcn_00451b9e 精確效果（與交易面板共用 `tradePressedEffect`：自底向上無回卷右下移 1px + 頂列/左列 −16 壓暗）；M1.35 起选项面板按下/鬆開語義與是/否確認（Data#440 96×48 三帧确认条、`--options-down/--options-up/--options-confirm` 测试钩子）；M1.36 起投影改原版查表（运行时从 Rich4.exe 读 0x46ccf0/0x474910，`--proj-test`）；M1.37 起默认缩放 1.0（原版像素比例）；M1.38 起日期設定對話框按原版重做（左框月份名/右框年份、日历首日 28+23×weekday/80、+23x/18y 到 166 换行、选中日 0x51916c 20×16、按下帧 12/13 与 14、月/年/系統/取消/確定松开执行、日历格按下改日不校正日数、右键取消，`--date-down/--date-up/--date-day/--date-right` 测试钩子）；M1.39 起選項面板常態/按下態按原版（常態用 Data#3.0 自帶按鈕框，按下時 3..5 疊 Data#3.6、7/8 貼 Data#3.3/3.4，`pressHZ` 於鬆開清除）。
- SHIFT/CTRL 等小细节：原版规则仅用到 Ctrl 修饰（M0.57 热键表与 `main.cpp` 按键派发已实现 Ctrl；Shift 未被规则使用）；M0.91 起 HUD 大面板已按原版四分页、行标题与数值对齐（分页标题 18px 字距 −1 居中 x=627，右缘轻微裁剪为原版坐标所致）。
- 工具列 11 个图标中「讀檔/存檔/道具/卡片/股市/地圖/查詢/托管/交易/系統/說明」均已有实际画面（托管见 M1.44 按原版 Panel#77 重做的 AI 设置面板，交易见 M0.34 交易公布栏（M0.54 起人类挂牌可输入价格；M1.64 起主面板按原版 Panel#73 重做：fcn_004249c2 主面板/7 格挂牌图标格/图标悬停详情框/道具（SALE）区打开上架子列表/EXIT；M1.65 起挂牌详情子窗口 fcn_0042704e 接入（Panel#73 帧 6/7/8、撤件/購買按钮、Data#440 确认、右键/Esc），M1.76 起道具/卡片分类子窗口按原版帧 3/4 实现，M1.77 起股票/地产分类子窗口按原版帧 1/2 实现（fcn_004258c1/fcn_0042608f/fcn_00424aea）；M1.78 起主面板与子窗口按按下-松开语义对齐原版（fcn_00427c21/fcn_00451b9e 内陷、SALE 按住松开投递、地产页签按下切换、公佈欄已滿提示）；M1.79 起挂牌详情窗按原版 fcn_0042704e 按下-松开语义（按下按钮内陷记录状态、松开不复查位置执行、购买失败保留详情窗、无悬停黄框），M1.80 起购买确认条按原版 _rich4_ui_yesno（悬停左半 YES/右半 NO 才生效、悬停音 UI[0] 与确定/取消音 UI[2]/UI[4]、键盘 YES/NO 热键、ESC 无效、右键=NO、打开时指针移到 (294,238)）；M1.83 起競拍者氣泡按原版（Panel#26 幀 1 + 「%d元」/「PASS」/「放棄」、1 秒 TTL）；M1.84/M1.85 起拍賣師臉部補丁與說話狀態動畫（原生 Panel#26 幀 18/19/22/23/26/27/28/29/21/25）；M1.86 起玩家行立繪資源按原版 27+3×角色（賣方與當前競拍者另疊幀 0x4e+角色剪影）與 28+3×角色；M1.87 起得標者小像以 Panel#29+3×角色每 100ms 循環；M1.88 起成交後慶祝 60 拍（6s）、M1.95 起慶祝與結果語音按原版並行；M1.89 起成交結果語音分兩段（135「%d元成交」／136+角色「恭喜X購得此地！」），每段約 2.4 秒；M1.81 起按下内陷按原版 fcn_00451b9e 精确化（自底向上无回卷右下移 1px + 顶行/左列 -16 压暗）；逻辑回归由 scripts/smoke.sh 的 trade-add-fail/trade-add-buy 与 M1.64/M1.65/M1.79 交易面板用例保护），系統见 M0.36 选项面板，視窗組由 M0.39 实际切换，說明见 M0.42 Help.mkf 说明窗）；悬停高亮换帧已实现（M0.33）。
- 快捷鍵設定已實現（M0.57：Data#3.1 表格、RICH4.CFG +16..+71 讀寫、按鍵派發與相機平移；选项面板「快捷鍵」格打开表格）。
- 角色反应台词已实现（M0.59–M0.65：对话气泡 Data#517.6 + 表情头像 + 原版台词/语音；卡片表按 15-reactions §2 接入，事件/道具/付款/新闻/命运/跳过回合、住院/坐牢/出国入场与付款/收款/幸免金额阈值、同名地段与 5 级加盖台词按 §3 接入，升 5 级烟花特效 M0.65 接入；M0.73 起福神/天使/恶魔/土地公落地讯息与福神/土地公反应台词接入；命运 5 生日人类选卡（M0.74 自绘列表，M0.88 改用原版 fcn_0044192a 共享选卡窗口 Panel#11.0@(14,70)（只列卡片、不可取消）；满手牌按原版自动丢弃最便宜卡，04-cards §2.1）与部分面板台词未接入；拍卖公告语音 M0.66 接入）。

## 参考

- 规则文档：`C:\Users\BlueOcean\Documents\rich4-ref\rich4-renew-app-main\docs\rules\`
- 反汇编：`C:\Users\BlueOcean\Documents\rich4-ref\rich4_asm\`
- Web 重构源码（只读参考）：`C:\Users\BlueOcean\Documents\rich4-ref\rich4-renew-app-main\game\src\core\`

## M3.31 原版 SAVE*.DAT 导入导出保真修复

- 背景：M3.16 已知差异复核将“原版 SAVE*.DAT 导出未实机验证”列为待办。本轮直接对 4 份真实原版存档做无修改导入导出比对，发现其中 3 份存在字节差异。
- 修复（`src/game/board.cpp`）：读取原版玩家 +0x12 持久骰子数并保留（AI 回合仍按既有逻辑取满值）；导入/导出时以模板现有节点状态为基准，只重算玩家占位（排除住院/坐牢玩家）与对象槽，保留事件低字节、NPC 占位与其它状态位；无主地图定时炸弹保留计时 0，仅对已附身对象补 36；原版导入导出时沿用模板的监狱/医院占位，不再强制写入新游戏常量。
- 验证：`--orig-load <file> --orig-export <out> --shot <png>`（不注入 `--sim`/`--date`）对 Rich4/Save0.dat、Rich4/SAVE1.DAT、Rich4add/SAVE2.DAT、MultiverseJourney/SAVE1.DAT 四份真实存档逐字节比较，差异均为 0；全量 `scripts/smoke.sh` → `pass=340 fail=0`（不设置可选原版 `SAVE0` 测试夹具）。

## M3.32 财神/穷神拉霸讯息文案修复

- 问题：交互自动对局（2026-12-31 起跨至 2027-01-02）中，神明拉霸机的 Data#517.5 讯息框为空白。根因是 `--slot-test` 曾硬编码完整测试文案，而交互路径的 `slot.infoText` 取自 `game.message()`；`Game::applyGodEffect` 对 gid=1/2/5/6 仅挂起 `m_slotPending`，未设置 `m_message`，导致实际拉霸时无文案。
- 修复（`src/app/main.cpp`）：新增 `slotTextForGod(int god)`，按原版 `rich4_event_ui.asm` `fcn_00440706` 的跳转表与 Big5 原串填入四段拉霸讯息：「小財神附身\n\n向所有對手收...」「大財神附身\n\n送您...」「小窮神附身\n\n付給每個人...」「大窮神附身\n\n損失...」；交互拉霸启动时直接使用该文案，非四神分支才回退 `game.message()`。`--slot-test` 共用同一函数并输出 `slot-text: god=N ok=1`。
- 验证：`build/tmp_m332_slot1.png`/`slot6.png` 截图讯息框显示原文案；`scripts/smoke.sh` 新增 4 条 `slot-text-god-*` 用例，全量 `pass=344 fail=0`。

## M3.33 用户反馈三项修复

- 宇宙地图进入后仍是台湾（`src/app/main.cpp`）：标题页 NEW STAGE 只把全局 `gmap` 设为 4、未加载地图，而 `applyNewGameFromUI` 见 `newMap == gmap` 就沿用旧地图。新增独立 `setupGroup`（0/4）驱动设置界面与新游戏地图组；`applyNewGameFromUI` 总是调用 `loadMapForGmap(newMap)`。`Game::setMapIndex`/`init` 同步 `m_stage`，阶段 1 的监狱卡表生效。
- 游戏内系统设置修改无效（`src/app/main.cpp`）：`optionsUiMouseUp` 在 `mode == 1` 时只处理系统菜单确认（hz 3..5）后即 return，导致游戏内 取消(7)/确定(8) 永远不执行。修复为 7→`optionsUiCancel`，8→保存配置、应用 `setAnimationEnabled`/`setSpeedIndex`/音乐音效音量并关闭面板。
- 最近存档进不去（`src/app/main.cpp`）：CLI `--load-test` 与界面读档原先仅在 `loadFromFile` 失败且存档为原版格式时才切换地图；自定义 map6 存档先以 map0 反序列化失败后无法恢复。现统一 `peekSaveInfo` → `loadMapForGmap(pv.gmap)` → `loadOriginalSave`/`loadFromFile`，调用后再次 `setMapIndex`；真实 `rich4_saves\SAVE0.DAT`（恐龙图）读档成功（`load ... -> 1`，截图显示恐龙图与宮本寶藏）。
- 新增测试钩子 `--title-newgame-test <0|1>`（走交互启动分支，忽略 `--shot`，打印后退出）验证 START→`group=0 map=0 stage=0`、NEW STAGE→`group=4 map=4 stage=1 stockGroup=4 ok=1`；冒烟新增 `options-ingame-cancel`、`options-ingame-confirm`、`title-start-newgame`、`title-newstage-newgame`、`load-map6-save`，全量 `scripts/smoke.sh` → `pass=349 fail=0`。
- 验证截图：`build/tmp_load_user0.png`、`build/tmp_load_map6.png`；`build/rich4.exe` 已重新构建。

## M3.34 资源自包含：提取并整理原版素材

- 目标：把原版游戏的全部运行素材提取进项目并重命名成可读目录，运行时不再依赖原版安装。新增 `assets/`（约 1.0GB），由新工具 `src/tools/r4extract.cpp` 生成：主资源取自 2023 Steam 稳定版 `MultiverseJourney`，7 个 MKF 共 2673 个资源（data 602、map 298、panel 113、effect 115、jump 71、speaking 1374、help 100）逐字节落盘为 `assets/archives/<archive>/NNNN_<语义名>.<ext>`，附 `index.tsv`；全量清单 `assets/manifest.tsv` 记录类型、尺寸、帧数、CRC32、原序号与语义名；`assets/readable/` 提供无损 PNG 与 UTF-8 帮助文本预览。MIDI（语义化背景曲/主题曲名）、UI WAV、AVI 占位与 `earth.ico` 从同目录 `Rich4` 安装补齐（Steam 版不带 MIDI）；另有媒体 OGG 25 首、AVI（高质量原盘与 5112 字节占位分开）、图标以及原版 Rich4.exe 的三张投影/地面顺序表 `tables/projection_tables.bin`。
- 版本去重：安装根目录下三套资源全部入库——主资源为 `MultiverseJourney`（2023 Steam 稳定版）；`assets/variants/legacy_cd/` 为 2001 CD 版 `Rich4`（`Rich4add` 的 MKF 与它相同）相对主资源不同的 10 个资源（Data#584 card_art_14、map#0/2/4/6 地面、jump#0..3 与 jump#8 过关横幅）；`assets/variants/classic_game/` 为早期 4 地图版 `dfw4cskzl_136622\Game` 的 737 个差异资源及 `MapDat.MKF`。差异集只保存与主资源字节不同的资源，附各自 `manifest.tsv`；安装器、可执行文件、存档、配置、日志、说明书等非素材文件不入库。`assets/README.md` 列出来源、差异数量与重新生成命令。
- 运行时去原版依赖：`src/core/mkf.{h,cpp}` 增加目录模式（读 `index.tsv` 映射而非 MKF 偏移）；`src/core/assets.cpp` 自动识别 `archives/data/index.tsv`，缺失时仍回退旧版 MKF 方式；`src/app/main.cpp` 默认资源根改为 `defaultAssetRoot()`（依次探测 exe 同目录、上级、上上级及 cwd 下的 `assets/`），投影优先读 `tables/projection_tables.bin`，图标优先读 `icons/rich4.ico`，用法说明同步；`src/core/audio.{h,cpp}` 默认改读 `audio/midi` 语义文件名，并在旧 `--game-dir` 下回退原文件名；`src/core/projection.h` 增加 raw 投影表载入。`--game-dir` 仍可指向另一份完整提取资源树或旧版 MKF 目录。
- 资源文档与构建：`assets/README.md` 说明目录结构、命名规则、运行时读取与重新生成命令；`README.md` 改为素材随项目提供；`scripts/build.sh` 构建 `r4extract.exe`（链接 zlib）并保留 `r4tool.exe`/`rich4.exe`。
- 验证：默认资源（2023 主资源）下全量烟雾 `pass=349 fail=0`；将原版 `Rich4` 目录临时改名后仍能以 `--game-dir` 缺失状态正常开局并截图（随后恢复）；显式 `--game-dir` 指向旧版原目录仍可运行；`r4extract.exe` 支持 `--loose-dir`、`--variant`、`--archives`、`--baseline`、`--extra`，变体差异数量和索引已核对（legacy_cd 提取 10 个、classic_game 提取 737 个）。

## M3.35 用户反馈三项修复（0.2.1）

- **经典地图名称（`src/tools/r4extract.cpp`、`assets/`）**：2023 主资源的 `Jump#8` 是“關卡一..四”加超时空名称，经典地图名不再正确；新增 `r4extract --classic-jump <2001 CD JUMP.mkf>`，主资源 `archives/jump/0008_stage_complete_banner.smp`、`readable/jump/0008_stage_complete_banner.png` 与 `manifest.tsv` 改用 2001 CD 版布局。新游戏设置经典四图显示 TAIWAN / CHINA / JAPAN / U.S.A.，超时空四图仍显示 STAR / ANCIENT / DINOSAUR / ISLAND；已验证 `--setup-ui 2` 与 `--gmap 4 --setup-ui 2`。
- **设置音量与背景曲目（`src/app/main.cpp`、`src/core/audio.{h,cpp}`）**：
  - 曲目预览原误调 `setTheme(preview+1)`（midi01..08 场景曲）；按原版 `fcn_00454d91` 改为 `playBackground(preview+1)` 播放 `Rich08` / `Rich16..22` 八首背景曲，打开选项时保持场景/背景音乐不变，仅用 `backgroundIndex` 高亮当前实际播放曲目，不再在选项打开期间由主循环强制切回主题。
  - 音乐音量对照 `rich4_media_music.asm`：原版在 `fcn_004545ba` 只读取一次系统 MIDI 基线音量并生成 0 / 0.6 / 0.8 / 0.9 / 1.0 档位表（左右声道分别 `/10*num`），`fcn_0045497b` 直接写表。旧实现的 `applyMusicVolume` 每次以“当前音量”重算，连续调节会复利衰减；现有 `m_musicBaseKnown`/`m_musicBaseVolume` 缓存首次基线并按原版整数档位表写 `midiOutSetVolume`。音量/音效仅在点击“确定”时应用，设置面板音乐/音效块与静音图标仍沿用按下即改本地态、取消还原的原版语义。
  - `scripts/smoke.sh` 的无声自动测试无法验证听觉输出；已通过构建、原有选项与全量回归，交互听音待实机确认。
- **魔法屋三张命运时序与镜头（`src/game/board.{h,cpp}`、`src/app/main.cpp`）**：
  - 原版 `fcn_00431caa` 对多名目标逐个设当前玩家并抽三张命运，全部完成才恢复施法者；旧实现 `applyMagic` case 1 同步对每名目标 `resolveFate` 三次并立刻排队，导致镜头、宣告和三张命运无法逐一播放。
  - 新增 `Game` 的 `m_magicFateActive` 队列状态（目标列表、当前目标、剩余未结算命运、施法者）与 `beginNextMagicFateTarget()`；`applyMagic` 仅建立目标队列，当前目标的三张命运全部完成（`m_pendingFates` 清空）且所有界面/询问/反应/动画静默后，才启动下一目标；全部结束后恢复 `m_current` 为施法者。无头交互分支在 `game.update` 前推进队列，`--debug-magic 0:1` 验证四目标依次公告→三张命运；无头驱动分支同样逐目标推进并输出 `magic-fate-sequence targets=N complete=1`。
  - 冒烟新增 `magic-house-fate-sequence`（4 目标，`targets=4 complete=1`），全量 `pass=350 fail=0`。
- 版本：README/CHANGELOG 更新至 v0.2.1；截图 `build/tmp_fix1_classic.png`、`build/tmp_fix1_star.png`、`build/tmp_magic3_seq2.png`（临时文件，不入库）。

## M3.36 四图全通结局动画（0.3）

- 目标：补齐原版四图全通（经典四图与超时空四图）结局过场，使原版最后一项未接入的流程和表现完整可用。`scripts/smoke.sh` 基线此前为 350。
- 原版流程（`rich4_new_game.asm:4371-4590` `fcn_004075c1`）：四张地图全部通关后，`stage!=0` 取首个活跃玩家角色编号，播放 `END%02d.AVI`（角色号+1），随后 `THANKS.AVI`；`stage==0` 播放 `END.AVI` 与 `OVER.AVI`。原版 `fcn_00451677` 以带窗口 MCI 播放 AVI，所有结局调用传入不可跳过参数，因此结局过场不能按键/点击跳过。
- 原版视频为 Indeo Video 5（IV50）+ PCM 音频，Win10/11 默认无解码器。新增 `tools/extract_cutscenes.py`：用 FFmpeg 把 15 个结局 AVI（END01–END12、END、OVER、THANKS）预解码为 JPEG 帧，并封装成 `assets/video/{stem}.r4v`（`R4CUTV1`：32 字节头记录宽高/帧数/帧率毫秒数/时长，随后每帧 4 字节长度表和连续 JPEG）与同名的 44.1kHz 16-bit PCM `.wav`。共 9214 帧、约 15 分钟；15 个 `.r4v` 约 273.8MB、15 个 `.wav` 约 160.3MB。
- 运行时新增 `src/core/cutscene.{h,cpp}`：用 Windows Imaging Component（`IWICImagingFactory`/`IWICStream`/`IWICBitmapDecoder`）把每一帧 JPEG 解成 32 位像素，最近邻缩放到 640×480；`PlaySoundW` 异步播放同名 WAV（`--mute` 关闭）；`--cutscene-test` 验证解码与帧数，`--cutscene-play` 供交互验证。`scripts/build.sh` 加入 `src/core/cutscene.cpp` 及 `-lwindowscodecs -lole32 -luuid`。
- 接入 `src/app/main.cpp`：新增 `endingCutsceneStems()`/`endingCharacterIndex()`；四图全通 `EndFlowAction::Ending` 分支改为调用 `beginEndingPlayback()`，用 60Hz 时钟按 `frameAt(us)` 顺序播放结局段与 `THANKS.AVI`/`OVER.AVI`，不可跳过；窗口关闭事件可中断退出；播完退出。无头 `--end-test` 仍输出结局判断供回归。`src/core/audio.{h,cpp}` 增加 `stopMusic()`，进入结局时停止 MIDI 主题音乐。
- 验证：`scripts/build.sh` 通过；`--cutscene-test all` 输出 `cutscene-test: clips=15 frames=9214 ok=1`；--cutscene-test 0:0/1:0 截图（`build/tmp_cutscene_classic.png`、`build/tmp_cutscene_end01.png`）画面正常；交互 `--cutscene-play 0:0 --mute` 截图 `build/tmp_cutscene_window.png` 正常、`--cutscene-play 0:0`（有声）运行 3 秒不崩溃；`--skip-setup --gmap 4 --map-cleared 1,2,3 --end-test 2` 输出 `end-test: code=2 action=5 cleared=1111` 与 `ending: stage=1 avi=END01.AVI,THANKS.AVI exit=1`。冒烟新增 `ending-newstage-maps`、两个 `cutscene-endings-*` 与 `cutscene-endings-all`，全量 `scripts/smoke.sh` → `pass=354 fail=0`。
- 未纳入本轮：`START.AVI`、`airplane.avi`、`Flychina/Flyjp/Flytw/Flyus.avi` 仍未接入为游戏内过场（原版 AVI 归档于 `assets/video/high_quality/`）；本轮只补齐四图结局与 `THANKS/OVER`。`assets/README.md` 已补资源格式、WIC 运行时与重新生成命令；README/CHANGELOG 更新至 v0.3。

## M3.37 开局飞行过场（0.4）

- 目标：补齐原版新游戏加载画面与舱门/跳出/伞降时间线之间缺失的机场/飞行过场，对应原版 `fcn_00415872`。`scripts/smoke.sh` 基线此前为 354。
- 原版流程（`rich4.asm:6988` 起 `fcn_00415872`）：在加载 Jump#46/#47+角色/#59+角色 帧后，`0x4991b6 != 0` 时播放 `AIRPLANE.AVI`，否则按 `0x4991b8` 选择 `FLYTW/FLYCHINA/FLYJP/FLYUS`；`fcn_00451677(filename, ref_0046cadc, 1)` 第三个参数为 1，表示飞行过场可跳过；跳过直接跳到开场结束 `loc_00415cad`（不再播放舱门/跳出/伞降），否则播完回到舱门/跳出/伞降时间线。`airplane.avi`/`Fly*.avi` 均为 IV50+PCM。
- 资源：`tools/extract_cutscenes.py` 增加 `opening` 片段集、`--set all|endings|opening` 与 `--skip-existing`；已生成 `assets/video/{fly_tw,fly_china,fly_jp,fly_us}.r4v/.wav`（各 640×480、15fps、100 帧）与 `airplane.r4v/.wav`（9.99fps、133 帧），共 533 帧。沿用 `R4CUTV1` 容器、WIC JPEG 解码与 `PlaySoundW` 播放，无需 Indeo 解码器。
- `src/app/main.cpp`：新增 `openingFlightStem(stage, mapIndex)`（经典四图按地图号选 Fly*，超时空选 airplane）；新游戏开局在加载画面后先入队 `OpeningFlight`，交互主循环播放（可按键/鼠标松开跳过，跳过结束整个开场，否则播完调用 `beginOpeningTimeline()` 进入 Jump#46/47/59 时间线）；`--cutscene-test opening|opening:<gmap>` 无头验证片段选择与解码；新增交互测试钩子 `--newgame-play <gmap>` 从设置流程直接进入指定地图新局。
- 验证：`scripts/build.sh` 通过；`--cutscene-test opening` → `cutscene-test: clips=5 frames=533 ok=1`，`opening:0` 选 `fly_tw`、`opening:4` 选 `airplane`；交互截图 `build/tmp_of_classic.png`（云层）、`build/tmp_of_airplane.png`（跑道）、`build/tmp_of_classic_after.png`（Jump#46 舱门）、`build/tmp_of_skip.png`（跳过回棋盘）；3 秒按键跳过日志 `opening flight skipped`；8.5 秒记录 `opening started: totalMs=12419 players=4`。冒烟新增 `cutscene-opening-all`、`opening-flight-pick-classic`、`opening-flight-pick-super` → `pass=357 fail=0`。
- 文档与发布：`assets/README.md` 更新目录树/视频格式/运行时片段选择与重生成说明；README/CHANGELOG 更新至 v0.4；`START.AVI` 仍未接入，标题页不受影响。

## M3.38 七项游玩体验修复（0.5）

- 用户反馈七项：1) 无全屏模式、最大化不能铺满；2) 开局跳伞人物有重影；3) 送医/入狱瞬间切镜头、救护车/警车抓空气；4) 商店/医院/监狱文字未对齐素材框；5) 股市背景应黑色；6) 空地/自有地块神明结算应先于购地/升级；7) 玩家面板分页标签应在素材框内竖排。`scripts/smoke.sh` 基线此前为 357。
- 全屏/窗口：`main.cpp` 新增 `--fullscreen`、`fullscreenEventWatch` 处理 `F11` / `Alt+Enter`，窗口按 `SDL_WINDOW_FULLSCREEN_DESKTOP` 切换；`SDL_RenderSetIntegerScale(ren, SDL_FALSE)`，最大化时铺满。验证：启动 `--fullscreen` 窗口 2560×1440，窗口模式发 F11 同样切换。
- 开局重影：`openingDrawSegment` 每帧先 `SDL_FillRect` 清空画布再按 飞机帧0→Jump#46 末帧→下一玩家→前门帧2→当前 Jump#47+char 重建；交互 9.1s 抓帧确认残影消失。保留原版“下一名玩家在舱门内等候”的设计。
- 送医/入狱：`board.h` 新增 `CustodyEvent` 队列及 `custodyWaitingReaction/custodyAnimating/finishCustodyAnimation/settleCustodyImmediate/markCustodyFxStarted/custodyCamX/Y` 等接口；`addDaysHospital/addDaysPrison` 改为只保存事发坐标、住院/坐牢天数、保险与入场音效，入队等待；台词结束后由 `advanceCustodyAfterReaction` 传送到医院/监狱、启动原版救护车/警车 FLC，再播设施台词。`main.cpp` 交互循环负责推进/完成后处理/镜头覆写，无头循环调用 `settleCustodyImmediate()` 保持即时时序。交互抓帧确认医院与监狱全流程正确。
- 对齐：保释提示框按原版 `rich4_ui_hospital.asm`/`rich4_ui_prison.asm` 坐标：框内中心 x+41（医院）/x+57（监狱），三行 y+26/48/70，16px 常规字重 0x101010 居中。商店列表按 rules 09 §7.4 与 `rich4_shop.asm` 复核（20px 白字黑阴影、卡片 24px/道具 48px 行距、价格右对齐）现有实现一致，未改。
- 股市：`renderFrame` 打开股市前对当前画布 `SDL_FillRect` 纯黑；截图确认不透明。
- 神明先结算：`board.cpp` 新增 `applyLandingGodOnce` 一次性守卫（`m_landingGodApplied` 在 `resolveLanding`/读档/重置时清零）；自有土地/设施在询问升级前调用，空地购买询问前也调用（土地公与坏神分支仍提前返回），人类确认购买/升级后的旧调用全部改为 Once，避免重复触发。`--give-god 9 --own-land 1:0:0 --settle-land 1 --drive --answer y` 现金 100000→97000（2500 地价 + 500 加盖），确认先神后买；新增冒烟 `god-angel-empty-before-buy`。
- 玩家面板：`main.cpp` 侧栏四个分页标签改为逐字竖排绘制（每字居中 x=627，y 起点按两字块总高居中），不再横排溢出。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=358 fail=0`。交互测试脚本（build/ 下临时文件）：`test_custody_seq.ps1` 抓医院/监狱 6 帧，`test_openflight.ps1`/`test_openflight_skip.ps1` 验证飞行与跳过。

## M3.39 新一轮体验修复（进行中）

- 用户反馈 20 项问题。本轮已落库：设置下拉文字顶部对齐（fcn_0040482c 原版 y 定位）；设置飞行后的 1 秒加载过渡；休市画面左键误触与右键退出；研究所选单背景改用 Data#517.7；商店点券文字 y=255；老虎机转轮窗口黑底；小游戏点击不叠加 UI[1] 提示音；选遥控骰子点取消不再说使用道具台词；电脑转盘禁止玩家代停；使用道具/下车后关闭地图遥看（镜头回正）；水路节点改用 Effect#47 快艇循环声；救护车/警车在人物上车帧（30/18）直接切到医院/监狱；月结启动前等待所有结算/动画/提示清空。
- 送医/入狱动画改为动画期间保留事发地人物与镜头，到上车帧才传送并切场景；finishCustodyAnimation 才 admitToPlace。
- 尚未处理（后续继续）：机器工人/拆除卡的镜头与结算动画、拆除卡自持炸弹/地图道具目标、机器娃娃推走对象的位移动画与音效延后、对象先于格子事件、电脑遥控骰子步数、购物中心/保险结算与台词顺序、路障/地雷/定时炸弹/飞弹/核子飞弹无法使用的原因、遥控骰子相关镜头、月结/股市/节日等其它素材黑底全面排查、以及商店/医院/监狱全部素材框对齐的剩余项。
- 追加：气球未打爆飞离时播放槽19消失音效（槽19原误用于生成）；使用卡片后清除地图遥看让镜头回到主角。- 验证：scripts/build.sh 通过；scripts/smoke.sh → pass=358 fail=0。当前工作区改动已提交（d3a814a、abbb2ce），版本号暂未提升。

- 拆除卡（问题16）：cardTargetList(12)/cardTargetValid 允许选择玩家身上的定时炸弹（type 18，仍排除其它附身神明），命中后沿用 
emoveObjectAt 移除并回收道具库存；新增冒烟 demolish-attached-bomb，smoke 359/0。

- 道具选点点击（问题16）：交互循环左键松开时若处于反应台词且 pickActive()，现在结束台词后继续处理同一次点击的落点选择，不再白吞第一次目标点击；冒烟复测 pass=359 fail=0。

## M3.40 定时炸弹读数与对象优先结算

- 定时炸弹读数（问题16）：`renderFrame` 绘制完地图物件后，对附着在角色身上的 type 18 对象按 08 §3.5 在角色屏幕坐标上方 60px 居中绘制黄色 16px 带描边剩余步数（`--bomb 0 --cam 384 1056 --view 1 --shot` 可复现效果）。
- 对象先于格子事件（问题8）：`Game::handleArrival` 对象强制停（路障/地雷/身上炸弹爆炸）设置 `m_objectForcedStop`，自然停且被对象强制停时不再结算格子事件；礼物/宝箱/落地炸弹拾取产生的宣告或反应台词通过 `m_landingPending` 延迟到 `Phase::Settle` 在宣告与台词播完后调用 `resolveLanding()`。无头模式调用 `flushPendingLanding()` 立即结算。读档/重置清空新增标志。
- 验证：`scripts/build.sh` 通过；`scripts/smoke.sh` → `pass=359 fail=0`。

## M3.41 目标型卡牌/道具聚焦与机器娃娃推出动画

- 目标动画：`Game` 新增 `focusFxOn/clearFxFocus/fxFocusActive` 状态。交互选择目标成功后若排队了地图 FLC，镜头改为聚焦目标位置；动画播完、禁用动画或重置/读档时清除。拆除卡成功播放 Data#529 + Effect#97（68 帧 × 71ms），机器工人升级成功（选地/选设施/设施类型选单）播放 Data#553 + Effect#91（68 帧 × 57ms）。
- 机器娃娃推出对象：`Game` 记录 0.32 秒滑出状态（原对象立即从地图移除，由 UI 按等距方向绘制 `Data#395+type` 滑出 64px 并淡出），镜头/逻辑不受影响；对象音效仍由 Effect 队列按原延迟播放。
- 验证：`scripts/build.sh` 通过；`scripts/smoke.sh` → `pass=361 fail=0`，新增 `card-demolish-fx`、`tool9-upgrade-fx` 两条回归用例；交互测试见 `build/tmp_custody_*`、`--opening-test` 等（临时文件）。
- 仍未解决并继续跟进：电脑遥控骰子步数、菜单/工具按钮实际点击无效的根因、购物中心/保险结算与说话顺序、月结动画时序、音乐切换卡顿，以及其它黑底/对齐残留。

## M3.42 20 项反馈收尾与 0.6 发布

- 复查并关闭 M3.41 遗留项：`chooseDiceNumber`→`Phase::Dice`→`Phase::Move` 的电脑遥控骰子流程在无头日志中确认按所选点数移动（`remote select=4` 后 `total=4`、4 步后自然停下）；保留实测记录后移除临时日志。路线选择/遮挡类强制停车仍遵守路障、地雷、炸弹规则。
- 菜单/工具点击无效的根因确认为“角色反应台词播放期间左键松开直接结束台词并 continue”，已在 `95ba372` 改为 `pickActive()` 时继续处理同一次点击；后续所有工具（路障/地雷/定时炸弹/飞弹/核子飞弹/机器工人等）与拆除卡验证恢复正常。
- 购物中心/保险结算与台词、月结动画覆盖、卡牌/道具目标镜头、机器娃娃推出动画、对象先于格子事件、拆除卡自持炸弹、炸弹读数、黑底素材（老虎机/股市）、点券对齐、研究所背景、设置下拉顶部对齐、开局加载过渡、入狱/送医镜头切点、气球/过海/遥控骰子音效、AI 转盘权限、镜头回正、遥控骰子取消与使用台词时机等均已落入 `d3a814a`、`abbb2ce`、`e8720b3`、`95ba372`、`58f9640`、`46438f1`。
- 验证：`scripts/build.sh` 通过（仅既有 warning）；`scripts/smoke.sh` 全量 `pass=361 fail=0`。
- 发布：README/CHANGELOG 更新至 0.6；构建产物与文档准备打包 `dist/Rich4-Reborn-v0.6-win64.zip`。
- 已知限制：MCI MIDI 设备重新打开可能带来极短切换停顿；其余 20 项均已处理或无头/截图验证通过。

## M3.43 最终收尾（23 项反馈的集中处理）

- 按用户最新要求停止逐项多轮迭代，做最终收尾与发布。2026-12-30 的 23 项反馈中，本版实际完成 4 项代码修复：
  - 附着神明/定时炸弹偏移改为投影后按屏幕像素应用（`addSprite` 增加屏幕偏移参数，渲染附着物时传 `kBombOff`/`kBombOffDouble`），对应 08 §3.5；实际观感待实机确认。
  - 路障/地雷/定时炸弹可放在任意无人、无对象的道路格，不再限制节点 `typeAndIdx`。
  - 飞弹/核子飞弹候选加入所有网格，支持空格落点；选点期间允许左键拖动地图。
  - 研究所五个道具图标按格心居中绘制。
- 其余 19 项（送医/入狱救护车警车时序、商店语音、停留卡、新闻毁房镜头、同街区闪烁顺序、福神送卡说话顺序、恶魔拆房顺序、转盘结算与说话顺序、电脑换地卡/换屋卡、拍卖标记与 AI 节奏、命运出国/征收演出、神明到期飞走、卡片框收起、商店股东赠礼、机器工人/拆除卡镜头、房屋 5 级烟花、天使/福神逐级升级、冬眠卡视觉与电脑买股票）未完成代码修复或未实机验证，已在 `CHANGELOG.md` 0.7 的“已知未完成 / 尚未实机验证的问题”中逐条列出，不再标注为已修复。
- 验证：`scripts/build.sh` 通过（仅既有 warning）；`scripts/smoke.sh` 全量 `pass=361 fail=0`。
- 发布物：README/CHANGELOG 更新到 0.7；`dist/Rich4-Reborn-v0.7-win64.zip`。

## M3.44 卡片宣告前后卡框状态（0.8）

- 用户 23 项反馈第 13 项：选定卡片后先收起卡片面板，再显示「使用%s」宣告与卡片大图；仅在卡片函数返回失败（被动卡或条件不满足）时恢复卡片面板并播错误音。
- `beginCardAnnounce` 调用 `Game::closeCardPanel()`；`finishCardAnnounce` 在 `useCardSlot` 失败且没有其它询问/股市/游戏结束时调用 `Game::openCardPanel()`。
- 测试：新增 `--card-announce` 输出 `panel=` 状态与冒烟用例 `card-announce-panel-restore`；全量 `scripts/smoke.sh` → `pass=362 fail=0`。
- 发布物：README/CHANGELOG 更新到 0.8；`dist/Rich4-Reborn-v0.8-win64.zip`。其余 18 项仍按 0.7 已知问题清单保留。

## M3.45 商店语音与拍卖 PASS

- 商店语音：入店、切换卡片/道具页与离店时清理旧台词队列，避免入店招呼被拖到离店后才播或告别台词混杂。
- 拍卖：PASS 的玩家在拍卖玩家行显示「PASS」，不再套用状态表第 1 项「住宿中」；无头新增 `auction-passed:` 输出与冒烟用例 `auction-pass-flag`。
- 验证：`scripts/build.sh` 通过；全量 `scripts/smoke.sh` → `pass=363 fail=0`。

## M3.46 新闻毁房镜头与拍卖 AI 节奏

- 新闻毁房/外星人袭击：Game 新增 newsFocusX/Y/Timer；applyNews 阶段1清理地块时把镜头焦点设在被毁地产/设施中心，主循环相机优先聚焦该处 1.5 秒，之后回到行动者。新增无头检查 news-focus 与冒烟用例 news-focus-camera。
- 拍卖 AI：互动模式下电脑出价/放弃间隔由 0.45s 延至 0.9s，给玩家留出读价时间；无头回归仍使用原 0.45s 保持测试时序。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=364 fail=0。

## M3.47 同街区过路费联动闪烁

- 收取过路费前按同街名（或连锁店同店主）收集联动地块；联动地块 >1 时镜头聚焦整组地块约 1.2 秒，并以黄色边框闪烁标出所有参与地块（02 §3.3 联动表现）。
- 新增无头日志与冒烟用例 street-toll-flash；验证联动数=2。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=365 fail=0。

## M3.48 神明到期/送走飞升动画

- detachGod 在非静默且玩家不在医院/监狱/旅馆/转运时启动 0.9 秒飞升动画；渲染用 Data#395+god 神明图向上加速离场，并记录 [god-leave] 日志。
- 新增冒烟用例 god-leave-anim（送神符送走穷神时触发）。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=366 fail=0。

## M3.49 换地卡/换屋卡目标与 AI 设施互换

- AI 的换地卡（ID4）与换屋卡（ID5）补充“脚下为设施”的分支：换地卡在其它玩家设施中选总价更高者，换屋卡选更高等级设施；此前 AI 在设施上会直接放弃。
- 目标应用增加 [swap-card] 日志并补充冒烟用例：swap-card-land、swap-card-facility。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=368 fail=0。

## M3.50 命运卡「强制征收」地块演出

- 命运卡 ID1（强制征收）执行前记录并聚焦被征收地块：1.2 秒土地高亮边框与镜头居中，随后清零地主并补偿地价。
- 新增 [fate-flash] 日志与冒烟用例 fate-confiscate-flash。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=369 fail=0。

## M3.51 冬眠/缺席电脑不交易股票

- 回合开始时 AI 自动买卖股票、检查银行经营权前，先排除住宿/住院/坐牢/出国/冬眠中的玩家；修复冬眠中的电脑仍自动买股票。
- 新增 [ai-stock] skip sleeping 日志与冒烟用例 sleep-ai-no-stock。
- 验证：scripts/build.sh 通过；scripts/smoke.sh -> pass=370 fail=0。

### M3.52 2026-12-30

- 修复大小福神附身送卡时，讯息框与人物反应台词同时出现的问题：仅当当前角色反应台词结束后，才启动待显示的被动讯息框（普通待播讯息不受影响）。
- 构建通过；smoke 用例 370 通过，0 失败。


### M3.53 2026-12-30

- 冬眠卡冻结视觉：按原版规则把冬眠玩家的地图精灵调色板转换为冰蓝灰（08 §3.6，R/G 使用 (R+G+B+0x28)>>2，B=255，保留透明像素）；非冬眠玩家不变。
- 截图验证：--give-status 0:5:5 下玩家显示为冰蓝色；构建通过，smoke 370 通过、0 失败。

### M3.54 2026-12-30

- 定时炸弹爆炸后，受炸玩家先以倒地乞丐姿态留在原地，救护车抵达后再送医（入狱/送医流程复用现有 custody 队列），不再瞬间切换成医院状态。
- 构建通过；smoke 370 通过、0 失败；改动位于 src/game/board.cpp（爆炸分支设置 spriteSlot=18）。

## M3.55 救护车完整动画、路障事件、旅馆遮挡与地闪

- 送医/入狱不再在 FLC 第 30/18 帧提前转阶段，改为整段动画播完才进入“到医院/监狱说台词”。
- 路障可放在任意无主/空闲路格；被拦停后继续触发该格的购买/升级/命运等事件。
- 旅馆住宿中（hotelDays>0 且非到期标记）隐藏地图上的玩家。
- 同街区过路费延后到整组地闪结束再结算；闪烁改用整块地半透明亮度脉冲覆盖。

## M3.56 福神/天使额外升级延迟与升级音效

- 福神/天使免费加盖不再在买地/升级回答后立刻叠加，改为 0.5 秒后逐级执行，避免连升两级。
- 魔法屋/福神/天使的每次成功加盖播放升级音效 #50。
- 冒烟用例 god-msg-fugod 延长模拟帧数并验证第二条讯息；`pass=370 fail=0`，推送成功。

## M3.57 抢夺卡目标光标

- 卡片目标选择中，抢夺卡（ID 13）光标改为红色目标十字（Data#0 帧 11），其他卡片维持原状。

## M3.58 大小财神拉霸台词

- `applySlotResult` 补上原版大小财神金额阈值对应的角色反应台词。

## M3.59 飞弹/核子飞弹全图选靶

- 交互模式选择飞弹/核子飞弹目标时，地图临时缩放至全图并居中，结束后恢复原缩放。

## 0.9.1 验证与发布

- `scripts/build.sh` 通过；`scripts/smoke.sh` → `pass=370 fail=0`。

## M3.60 回归补充与剩余项清单

- 新增 `shop-voice-order` 冒烟用例：入店先入队 #0“有什麼我能為你服務的嗎？”、再入队 #1“請挑選你想要兌換的卡片。”，`smoke: pass=371 fail=0`。
- 本轮复核确认：转盘结算中 1/3 连续转盘会在角色反应前先播报被动消息；商店股东赠礼仍走“歡迎董事長光臨 + 随机礼品”被动消息与分手反应；大小财神/穷神老虎机先播放附身演出、再拉霸、最后按金额阈值触发台词；天使/福神普通升级会播出音效，额外免费加盖延迟 0.50 秒执行。
- 仍需后续精修或专门造数据回归：保险股东圈颜色、地价税列表逐人显示、遥控骰子的 AI 步数（当前代码路径按 `m_diceTotal` 移动，未复现仅走一步）、AI 换地与换屋卡概率节奏、使用交通工具/卡片时镜头本地化、个别音效/台词时机与音乐切换卡顿（MCI 重启限制）。
- 工作包：`dist/Rich4-Reborn-v0.9-win64.zip` 已于 0.9 发布，0.9.1 后仅新增测试与文档，未重新打包。

## M3.61 地价税逐人显示

- 新闻 12（所有人繳交地價稅５％）结算时，为每位活跃玩家按行动顺序入队一条“角色名 + 繳交地價稅 N 元”消息，并记录 `[news-tax]` 诊断日志。
- 新增冒烟用例 `news-land-tax-applied` 验证地产税扣款；`smoke: pass=372 fail=0`。

## M3.62 保险股东控制者标识验证

- 按规则 09 §7.6 复核持股表：控股股东（企业控制者）所在持股格为蓝色 `0x0000FF` 底、黄色 `0xF0F000` 数字，其余股东白色阴影数字。
- 使用 `--own-shop 2:1 --stock-view 1 --open-stock --stock-give 1:1:2500` 验证台灣人壽（保险企业）的经营者为玩家 1 时，持股表第 2 行“台灣人壽”对应“孫小美”列正确高亮为蓝底黄字（截图 `build/tmp_ins_hold.png`）。
- 小地图与全图企业/地产/设施标记继续按规则 08 的控制者/所有者角色颜色绘制；此前“保险股东圈颜色”未再复现，保持现有规则实现。
