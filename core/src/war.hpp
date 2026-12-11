// war.hpp — 战争模拟：战略区、师、战区训令、生产、科研、海空、1940 战役脚本
#pragma once
#include "world.hpp"

namespace dh {

void campaign_1941(World& w);   // 1941 年战役脚本（war_1941.cpp）
void campaign_1942(World& w);   // 1942 年战役脚本（war_1942.cpp）
void campaign_1943(World& w);   // 1943 年战役脚本（war_1943.cpp）
void campaign_1944(World& w);   // 1944 年战役脚本（war_1944.cpp）
void campaign_1945(World& w);   // 1945 年战役脚本（war_1945.cpp）

struct TheaterForces {
    double allied = 0;
    double enemy = 0;
    bool has_contact = false;
};

// 人力、抚恤与补给线（war_logistics.cpp）。
// 兵力、装备、补给在这里都是存量：师有员额与装备，装备有库存，补给有天数。
struct Logistics {
    // 数值表（content/data/war_logistics.json）；缺文件时用内置默认
    static void load_table(const std::string& path);
    static void init(World& w);
    // 每日：医院出院、战俘交换、失踪结案、抚恤入账、整补、补给线
    static void daily(World& w);
    // 伤亡拆分：把 n 个伤亡按比例拆成 阵亡/负伤/被俘/失踪
    static CasualtySplit split(int n, const std::string& kind, double captured_extra = 0.0);
    static void record_casualties(World& w, const std::string& theater, int allied, int enemy, const std::string& kind);
    // 兜底：年度脚本直接写 casualties_today 的部分也拆开
    static void reconcile(World& w);
    static void daily_report(World& w);
    // 撤退：人回来（骨干保留），装备丢光，进整补池
    static void retreat_unit(World& w, Unit& unit, const std::string& from_region);
    static void evacuate_unit(World& w, Unit& unit, double saved_strength);
    // 敌军登陆部队的补给
    static double landing_factor(const World& w);      // 0..1：补给越少战力越低
    static bool landing_starved(const World& w);
    static Json snapshot(const World& w);
    static Json theater_snapshot(const World& w, const std::string& theater);
    static int refit_divisions(const World& w);
    static double treasury(const World& w);
};

struct WarSim {
    // 战败的成色：努力度越低，同样的败仗亏得越多（0.3 → ×1.14，0.9 → ×0.72）
    static double loss_scale(const World& w);
    // 综合努力度：吨位 / 制空 / 准备度 / 装备库存（0..1），daily 与 init 共用
    static double effort_of(const World& w);
    static void init(World& w, const std::string& map_path);
    static void tick(World& w);          // 每 6 小时
    static void daily(World& w);         // 每日（生产、科研、周结算）
    static void load_map(World& w, const std::string& map_path);

    // 指令
    static std::string canonical_posture(const std::string& posture);
    static std::string posture_reason(const World& w, const Theater& theater, const std::string& posture);
    static std::string order_reason(const World& w, const Theater& theater, const std::string& posture);
    static TheaterForces theater_forces(const World& w, const std::string& id);
    static Json theater_snapshot(const World& w, const Theater& theater);
    static bool north_africa_offensive(const World& w);
    static void refresh_battle_boost(Theater& theater, int day);
    static int escort_need(const World& w);
    static double theater_power(const World& w, const Theater& theater, double strength);
    static std::string intervention_reason(const World& w, const Theater& theater, const std::string& action);
    static bool set_posture(World& w, const std::string& theater, const std::string& posture, std::string* err = nullptr);
    static bool reaffirm_order(World& w, const std::string& theater, std::string* err = nullptr);
    // 进攻训令需要的准备度门槛（低于它不能下进攻令）
    static double attack_readiness_gate() { return 0.45; }
    static bool set_production(World& w, const std::string& line, int factories);
    static double production_output(const std::string& line, int factories);
    static void credit_output(World& w, ProdLine& line, double output, bool emergency = false);
    static void refresh_civilian_share(World& w);
    static void refresh_factory_pool(World& w);
    static bool start_research(World& w, const std::string& tech);
    static bool tech_done(const World& w, const std::string& id);
    // 课题不是必定做成的：做到头要掷一次骰子。把握看课题大小、科学顾问、工业产能、失败的经验，
    // 红签催办是赶工，会压低把握。界面上只给档位词。
    static double research_odds(const World& w, const Tech& tech);
    static std::string research_band(double p);                          // 十拿九稳 / 多半能成 / 五五开 / 没把握
    static std::string research_note(const World& w, const Tech& tech);  // 一句话：什么在帮它、什么在拖它
    static void advance_research(World& w, Tech& tech, double days);
    static void init_deployment(World& w);
    static void tick_deployment(World& w);
    static std::pair<double, double> deployment_effect(World& w, const std::string& theater, const std::string& asset, int amount);
    static Json deployment_snapshot(const World& w);
    static void report_battles(World& w);

    // 状态量
    static double theater_strength(const World& w, const std::string& id);
    // 战役推进的快慢：防御 = 1（史实节奏），进攻按准备度加快，撤退拖慢。
    // 年度脚本里"逐日推进、进度到 1.0 才算赢"的战役用它决定快慢。
    static double offensive_tempo(const World& w, const std::string& theater);
    static std::string war_status(const World& w);   // 供日记/简报用的一句话

    // 战线：由"相邻且控制者不同、其中一方是前线"的区域对推导（不靠美术画）
    static void refresh_fronts(World& w);
    static void eastern_unit(World& w, const std::string& id, const std::string& region, double strength = 1.0);
    static void restore_eastern_front(World& w);
    static std::string theater_of(const std::string& region_id);
};

}  // namespace dh
