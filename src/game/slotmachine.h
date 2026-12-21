// 财富/贫穷之神的拉霸（老虎机）逻辑：规则依据 docs/rules/06-events-gods-places.md §5.7
// 逐帧重放原版 fcn_0043f23e 的循环：每帧约 30ms，转轮位置 0..19（偶数 = 数字 居中，奇数 = 两数字之间）。
// 只负责结果与时间线，画面由 main.cpp 绘制。
#pragma once
#include <array>
#include <functional>
#include <vector>

namespace r4 {

struct SlotRun {
    bool big = false;               // true = 四轮（大财神/大穷神 0..9999），false = 三轮（小财神/小穷神 0..999）
    int pull = 39;                  // 拉杆所在帧（人类 = 点击后的下一帧，>=1；电脑 = 39）
    std::vector<std::array<int, 4>> reels; // 每帧结束后 0..3 号转轮的位置
    int leverUp = -1;               // 拉杆弹回帧
    int stopped[4] = {-1, -1, -1, -1};
    int result = -1;                // 显示金额帧
    int end = -1;                   // 最后一帧
    int digits[4] = {0, 0, 0, 0};   // 结果数字（0 号轮仅四轮机有效）
    int amount = 0;                 // 不乘物价指数
    int randCalls = 0;              // 消耗的随机数个数
};

// 用给定随机源（原版 rand() 等价，返回非负整数）重放整段拉霸。
SlotRun runSlotMachine(const std::function<int()> &rand, bool big, int pull = 39);

} // namespace r4
