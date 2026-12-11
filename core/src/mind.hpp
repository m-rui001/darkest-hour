// mind.hpp — 双相障碍模拟：二维潜变量 + DSM/ICD 阈值分类 + kindling + 异态负荷 + 社会节律
#pragma once
#include "world.hpp"

namespace dh {

struct DayInputs {
    double sleep_hours = 6.0, sleep_quality = 0.75, nap_hours = 0.0;
    double stress = 0, loss = 0, positive = 0;   // 当日应激 / 丧失 / 正性事件
    double routine_regularity = 0.7;            // 五锚点规律度 0..1
    double control = 0.5, support = 0.5, rest = 0.5;
    double alcohol = 0, creative = 0;
    bool spring_summer = false, autumn_winter = false;
};

struct MindEngine {
    // ---- 六维意义来源：基线 + 每日均值回归 + 30 天变化账本（罗盘"近期变化"用）----
    static constexpr int kMeaningAxes = 6;
    static const char* meaning_axis_id(int axis);                     // destiny|duty|family|civilization|art|friendship
    static double meaning_base(int axis);                             // 1940-05-10 基线
    static double meaning_delta(const World& w, int axis);            // 最近 30 天累计变化（带符号）
    static std::string meaning_reason(const World& w, int axis, int* day = nullptr);   // 最近一次变化的归因
    static void meaning_daily(World& w);                              // 每天一次：回归基线 + 记账

    static void step_day(World& w, const DayInputs& in);
    static void classify(World& w);
    static void update_derived(World& w, const DayInputs& in);
    static void prescribe(World& w, const std::string& drug, int dose);   // barbiturate | amphetamine
    static void doctor(World& w, const std::string& action);              // ect | insulin | rest | therapy
    static bool coping(World& w, const std::string& kind, std::string* err = nullptr);   // 应对机制：每天一次
    static std::string mood_lens(const World& w);                         // euthymia | mania | depressive | mixed
    static bool in_episode(const World& w);
    static const char* warning_zh(const std::string& id);
};

}  // namespace dh
