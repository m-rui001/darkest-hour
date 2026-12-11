// world.hpp — 世界状态：全部可模拟状态 + DSL 路径读写
#pragma once
#include "core.hpp"

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace dh {

// ---------------- 心理 ----------------
struct MeaningSources {
    double destiny = 0.5, duty = 0.55, family = 0.65, civilization = 0.55, art = 0.4, friendship = 0.5;
    double mean() const { return (destiny + duty + family + civilization + art + friendship) / 6.0; }
};

struct MindMeds {
    double barbiturate = 0;   // 0..1 体内活性
    double amphetamine = 0;
    int ect = 0, insulin = 0;
    double therapy = 0;       // 0..1 治疗联盟强度
    int therapy_sessions = 0, rest_sessions = 0;
    int last_ect_day = -999, last_insulin_day = -999, last_rest_day = -999, last_therapy_day = -999;
};

struct EpisodeState {
    std::string active = "none";      // none|mania|hypomania|depression
    int days = 0;                     // 发作开始后的天数
    int planned = 0;                  // 计划病程（天）
    int recovery_days = 0;            // 发作后恢复期剩余
    int last_mania_end = -9999, last_dep_end = -9999, last_dep_start = -9999, last_mania_start = -9999;
    std::vector<int> onsets;          // 发作起始日（用于快速循环）
    int mania_streak = 0, hypo_streak = 0, dep_streak = 0, mixed_streak = 0, psych_streak = 0;
    // 分类结果（DSM/ICD 阈值）
    std::string label = "euthymia";
    std::string zh = "正常";
    int label_days = 0;
    double severity = 0, prodrome = 0;
    bool rapid = false, psychosis = false, mixed = false;
};

struct Mind {
    bool is_elevated() const { return ep.label == "hypomania" || ep.label == "mania"; }
    bool is_low() const { return ep.label == "depression" || ep.label == "mixed"; }
    double valence = 0.10, activation = 0.55;
    double sleep_debt = 1.0, regularity = 0.60, allostatic = 0.30, kindling = 0.10;
    double cognition = 0.86, willpower = 0.70, meaning = 0.60, insight = 0.80, impulsivity = 0.25;
    double anhedonia = 0, grandiosity = 0, reactivity = 1.0;
    double euphoria = 0;                  // 正性事件的余温（0..1），抬高躁狂风险
    // 自大（0..1）：一种性格，不是发作。顺境养出来的傲慢——它让你听不进警告、
    // 相信自己的判断胜过情报机构，然后在一次失败里付代价。躁狂会放大它，抑郁会压低它。
    double hubris = 0.30;
    // 当日累计（跨日结算时消费）
    double day_stress = 0, day_loss = 0, day_positive = 0, day_meaning = 0;
    int coping_day = -1;                 // 最近一次使用应对机制的日期（每天一次）
    MeaningSources sources;
    MindMeds meds;
    EpisodeState ep;
    std::vector<std::string> warning_signs;
    int slots = 5, slots_max = 6;
};

// ---------------- 生理 ----------------
struct Body {
    double health = 0.82, energy = 0.70, alcohol = 0.0, tobacco = 0.35, heart = 0.80, liver = 0.85;
    double sleep_hours = 6.0, sleep_quality = 0.75;
    std::string bedtime = "03:00", wake = "08:00";
    double day_alcohol = 0, day_tobacco = 0;
};

// ---------------- 日程 ----------------
struct ScheduleBlock {
    int start = 0, end = 0;
    std::string activity;
};
struct ActivityDef {
    std::string id, zh;
    int dur = 1;
    std::string desc;
};

// ---------------- 人物 ----------------
struct Person {
    std::string id, name, short_name, role, portrait, bio;
    std::vector<std::string> traits;   // 特质 id（见 trait_mult）
    bool route = false, alive = true;
    double trust = 50, respect = 50, intimacy = 20, resentment = 0;
    int stage = 1;
    std::string mood = "calm", where = "london";
    std::string def_where = "london", weekend_where = "london";
    int last_contact = 0;   // 最后一次互动的 day
    std::string recent_note;
    std::map<std::string, int> action_day;
};

// ---------------- 战争 ----------------
struct Region {
    std::string id, name, owner, controller, terrain;
    int vp = 0, port = 0, airbase = 0, fort = 0, infra = 0;
    double supply = 1.0;
    bool front = false;
    double cx = 0, cy = 0;
    std::vector<std::string> neighbors;
};

// 师：可追踪的存量。strength/org/exp 是原有的三个数；下面四项是"人回来了、装备丢光了"
// 那套账——撤退的部队不再凭空消失，而是带着残员与骨干进整补池。
struct Unit {
    std::string id, name, type, owner, region;
    double strength = 1, org = 1, exp = 0.2;
    bool active = true;
    double equipment = 1.0;        // 装备完整度 0..1（战损、撤退会掉，整补要吃库存）
    std::string state = "front";   // front 前线 | refit 整补 | pow 被俘 | lost 歼灭
    int state_day = 0;             // 进入当前状态的日期
    bool amphibious = false;       // 两栖登陆上来的部队：靠海上补给线活着
};

// 伤亡去向：每日结算拆成四个数，各走各的路。
struct CasualtySplit {
    int killed = 0, wounded = 0, captured = 0, missing = 0;
    int total() const { return killed + wounded + captured + missing; }
};

// 一批在某一天结案的人（出院 / 失踪查明）。
struct PendingCases {
    int day = 0, count = 0;
};

// 战区补给线：存量（天）+ 通断。登陆作战的生命线。
struct SupplyLine {
    std::string theater;
    double stock = 14.0;        // 补给存量（天）
    double status = 1.0;        // 1 通 / 0.5 受威胁 / 0 断
    bool sea = true;            // 依赖海运（吨位、护航）
    double interdiction = 0.0;  // 敌方对这条线的打击 0..1
    int cut_days = 0;           // 连续中断的天数
};

struct Theater {
    std::string id, name, commander;
    std::string posture = "defend";
    double strength = 0, morale = 0.7, control = 0.6;
    bool foreign = false;   // 外国战区：玩家不能下战区训令，只能给物资
    // 准备度：挖工事、囤弹药、练协同。防御时积累，进攻时消耗；进攻训令需要它过线。
    double readiness = 0.5;
    int last_order_day = 130;   // 上次对这个战区下训令（或 reaffirm）的日子
    int last_reaffirm_day = -999;
    int battle_boost_days = 0;
    double battle_boost_val = 0.0;
    std::map<std::string, int> intervene_cd{};
    int reaffirm_cooldown(int day) const { return std::max(0, 60 - (day - last_reaffirm_day)); }
    bool can_reaffirm(int day) const { return reaffirm_cooldown(day) == 0; }
};

struct ProdLine {
    std::string id, name;
    int factories = 0;
    double output = 0, efficiency = 0.7, stock = 0, need = 0;
    int tended_day = -9999;   // 上次被首相照看（批过转产呈文 / 提过提案）的日子
    double base_need = 0;     // 开局需求：实际需求 = base_need × 战争规模系数
};

// ---------------- 提案（首相不能直接下令） ----------------
// 真实首相不"设置生产线"，他提出方案、说服主管阁员、压过财政部、等它落地。
// 每件提案有：投入的政权资本（推动力）、阻力（主管阁员 + 派系 + 反对派 − 合法性）、
// 落地天数、在办名额（内阁带宽）。推动力不够就被驳回，资本照花。
struct Proposal {
    std::string id;        // 唯一 id
    std::string kind;      // production / research / diplo / posture
    std::string payload;   // line=inf_eq;factories=10 | tech=radar | action=usa_lend | theater=home;posture=attack
    std::string title;     // 给玩家看的一句话
    std::string sponsor;   // 主管阁员 id
    std::string sponsor_name;
    int cost = 0;          // 投入的政权资本
    double push = 0, resist = 0;
    int created = 0, due = 0;
    std::string note;      // 驳回理由或落地说明
};

struct Tech {
    std::string id, name, desc;
    int days = 60;
    double progress = 0;
    bool active = false, done = false;
    // 课题不是必定做成的：做到头要掷一次骰子，输了就回到起点附近，过一阵才能再提。
    int failed = 0;            // 失败过几次
    int rushed = 0;            // 被红签催办过几次（催办赶工，压低把握）
    int retry_day = -1;        // 失败后最早可以再立项的日子
    std::string failure_note;  // 上一次为什么没成
};

struct Convoy {
    std::string id, from, to;
    double progress = 0, threat = 0.3;
};

struct Front {
    std::string a, b, attacker;
    double progress = 0;
    bool active = false;
};

struct TerritoryChange {
    int day = 0;
    std::string region_id, region_name, from_owner, to_owner, summary;
    bool fell = false;
};

struct Deployment {
    std::string id, name;
    int air = 0, escorts = 0, divisions = 0;
    int* asset(const std::string& kind);
};

struct Transfer {
    std::string id, asset, from, to;
    int amount = 0, arrival = 0;
    // 出发时从来源战区实际扣掉的准备度/控制（夹取后的真实值）。
    // 抵达时按同一个数补回目的战区：否则来源已经见底时扣不动、到岸却照加，一去一回凭空多出准备度。
    double readiness = 0, control = 0;
};

struct War {
    // ---- 人力、抚恤与补给线（war_logistics.cpp）----
    CasualtySplit split_today, split_total;                    // 我方当日 / 累计
    CasualtySplit enemy_split_today, enemy_split_total;        // 敌军
    std::map<std::string, CasualtySplit> theater_split_today;  // 按战区
    int split_recorded_today = 0, enemy_split_recorded_today = 0;
    int hospital = 0;                    // 医院里躺着的伤员
    int hospital_beds = 60000;
    std::vector<PendingCases> wards;     // 待出院队列
    int recovered_total = 0, invalid_total = 0;
    int pows_ours = 0;                   // 我方战俘（在敌营）
    int pows_theirs = 0;                 // 我们关押的敌俘
    int missing_ours = 0;                // 失踪待查
    std::vector<PendingCases> missing_cases;
    int missing_dead = 0, missing_pow = 0, missing_back = 0;
    int dependents = 0;                  // 领遗属抚恤的人数
    int disabled = 0;                    // 领伤残抚恤的人数
    double pension_monthly = 0;          // 每月抚恤支出（国库点）
    double pension_paid = 0;             // 累计已付
    double gratuity_paid = 0;            // 一次性阵亡抚恤累计
    double compensation_paid = 0;        // 空袭平民赔偿累计
    int pension_arrears_days = 0;        // 抚恤发不出去的累计天数
    int retreated_divisions = 0;         // 累计撤下整补的师
    int evacuated_men = 0;               // 敦刻尔克撤出的人数
    int dynamo_divisions = 0;            // 敦刻尔克撤下的师数
    double dynamo_equipment_lost = 0;    // 敦刻尔克丢掉的装备（按师计）
    std::vector<SupplyLine> supply_lines;
    bool landing_active = false;         // 敌军登陆部队存在
    double landing_supply = 0;           // 敌军登陆部队随行补给（天）
    int landing_starved_days = 0;        // 登陆部队断粮天数
    double landing_interdiction = 0;     // 我方对其补给线的打击 0..1
    SupplyLine* supply_line(const std::string& theater);
    const SupplyLine* supply_line(const std::string& theater) const;

    int bulletin_day = -1;
    int previous_bulletin_day = -1, casualties_yesterday = 0, civilian_yesterday = 0;
    int casualties_today = 0, casualties_total = 0, civilian_today = 0, civilian_total = 0;
    int enemy_losses_today = 0;
    double sunk_today_kt = 0;
    int submarines_sunk_today = 0, atlantic_shortage_days = 0;
    int air_casualties_today = 0;
    std::map<std::string, std::pair<int, int>> theater_losses_today;
    std::vector<Region> sea_zones;
    Json active_battles = Json::arr();
    std::vector<TerritoryChange> territory_changes;
    std::vector<Deployment> deployment;
    std::vector<Transfer> in_transit;
    int transfer_seq = 0;
    void lose_shipping(double million_tons);
    Deployment* deployed(const std::string& id);
    const Deployment* deployed(const std::string& id) const;
    std::vector<Region> regions;
    std::vector<Unit> units;
    std::vector<Theater> theaters;
    std::vector<ProdLine> production;
    std::vector<Tech> techs;
    int research_slots = 6;
    // 工业：工厂总数是固定的（随 ic 增长）。军线多一座，民线就少一座；
    // 闲置的工厂也在造民用品——民线占比过低会挤压消费、引发配给与黑市。
    int factories_total = 36;
    double raw_eff = 1.0;      // 原料与进口受吨位影响的开工率
    double civilian_share = 0.2;   // 民线占比（用于 UI 与配给压力）
    int ration_days = 0;       // 配给恶化的累计天数（连续多日会爆出问题）
    // 海军
    double tonnage = 18.2, import_need = 1.0, sinkings_week = 0.02;
    int last_order_day = 130;   // 上次下达战区训令的日子（首长们等不了太久）
    int unready_days = 0;        // 各战区平均准备度低于 0.2 的累计天数（满 120 天：溃散）
    int u_boats = 8, escorts = 40;
    std::vector<Convoy> convoys;
    // 空军
    double fighters = 900, bombers = 500, losses_week = 30, raids_week = 0, air_superiority = 0.6;
    std::vector<Front> fronts;
    // 周累计
    double wk_sunk = 0, wk_import = 0, wk_air_losses = 0, wk_raids = 0;
    // 战局停摆：首相把补给、制空、准备度都搞砸了，前线会被推回来。
    // 连续停摆 120 天 → 战败。年度脚本只管"历史上发生了什么"，这条管"你把事情办成了什么样"。
    int stall_days = 0;
    double effort = 1.0;      // 0..1，给 UI 展示用的综合努力度

    Region* region(const std::string& id);
    const Region* region(const std::string& id) const;
    Unit* unit(const std::string& id);
    Theater* theater(const std::string& id);
    const Theater* theater(const std::string& id) const;
    int count_units(const std::string& owner, const std::string& region) const;
    double units_strength(const std::string& owner, const std::string& region) const;
};

// ---------------- 案头 ----------------
// 红盒子里的一格。两种来源：
//   1) 剧本场景（scene 非空）：点开就是一场戏；
//   2) 局势生成的呈文（options 非空）：直接批示，过期有后果。
struct BoxOption {
    std::string id, label, hint;
    std::string effects;   // 批示后的效果（DSL，多行用 \n 分隔）
    std::vector<std::string> pros, cons;
    std::string tone;
    std::vector<std::pair<std::string, std::string>> impact;
    bool disabled = false;
    std::string disabled_reason;
    BoxOption(std::string id, std::string label, std::string hint, std::string effects,
              std::vector<std::string> pros = {}, std::vector<std::string> cons = {}, std::string tone = {})
        : id(std::move(id)), label(std::move(label)), hint(std::move(hint)), effects(std::move(effects)),
          pros(std::move(pros)), cons(std::move(cons)), tone(std::move(tone)) {}
};
struct BoxItem {
    std::string id, title, from, date, kind, scene, preview;
    bool urgent = false, requires_decision = false, read = false;
    std::string body;                 // 呈文正文（局势生成的那一类）
    std::vector<BoxOption> options;   // 可批示的选项
    int due = 0;                      // 期限（day）；0 = 没有期限
    std::string on_expire;            // 逾期不批的后果（DSL）
};

bool is_personal_box(const BoxItem& box);

struct DiaryEntry {
    std::string date, text;
};

struct ChartPoint {
    std::string d;
    double v = 0, a = 0;
    std::string ep;
};

// ---------------- 国策（分支骨架） ----------------
struct Focus {
    std::string id, name, desc, branch, scene, from;
    std::vector<std::string> req, excl, effects;
    int tier = 0, days = 21;
};

// ---------------- 内阁与派系（借鉴 Vic3） ----------------
struct CabinetPost {
    std::string id, title, holder, faction;
    std::map<std::string, int> stance;   // 路线轴 -> −2..+2
    bool military = false;               // 军人入阁：每多一人合法性 −5
};
struct FactionDef {
    std::string id, name, desc, drift_stat;
    double weight = 0;                   // 下院席位占比（%）
};
struct AxisDef {
    std::string id, name, lo, hi;
};
struct LedgerEntry {
    std::string key, label;
    double value = 0;
    int expires = 0;                     // 到期日（day）；0 = 永久
};
struct FactionState {
    double approval = 50;
    int tier = 2;                        // 0 敌对 1 不满 2 中立 3 支持 4 忠诚（带 2 点粘滞）
    std::vector<LedgerEntry> ledger;
};

// 阁员行动（借鉴 EU5 的 Cabinet Action）：绑定职位、要求在任、有冷却与成本
struct CabinetActionDef {
    std::string id, post, name, desc, when, diary;
    int cooldown = 21, cost = 2;
    std::vector<std::string> effects;
};

// ---------------- 世界 ----------------
// ---------------- 情报 ----------------
// 首相不知道什么是真的。情报机构递上来的断言可能是假的，
// 玩家必须在不知道真相的时候决定信不信、据此下不下训令。
struct Assessment {
    bool forced_verification = false;
    std::string id;
    std::string topic;        // 主题 id
    std::string question;     // 主题的问题（给玩家看）
    std::string claim;        // 断言（中文）
    std::string source;       // 来源 id
    std::string source_name;  // 来源中文名
    double confidence = 0.6;  // 情报机构自己给的可信度（对玩家可见）
    int day = 0, expires = 0;
    bool truth = false;       // 这份断言是真是假（对玩家隐藏，直到核实或证伪）
    std::string state;        // pending / acted / doubted / verified / expired
    std::string verdict;      // 核实或证伪后写给玩家的一句话
    std::string if_true;      // 采信且为真：效果（DSL）
    std::string if_false;     // 采信但为假：代价（DSL）
    std::string if_missed;    // 是真的却没采信：错失（DSL）
};

struct IntelSource {
    std::string id, name, kind, note;
    double reliability = 0.6;  // 基础可信度：断言为真的概率
    double trust = 0.5;        // 首相对它的信任
    double funding = 0.5;      // 投入
    bool enabled = true;
};

struct IntelMark {
    std::string theater;   // 受影响的战区 id
    std::string topic;     // 来自哪个主题（同一主题只留最新一条）
    std::string note;      // 给玩家看的一句话
    bool good = true;      // 真情报的余利 / 假情报与错失的亏空
    int until = 0;         // 影响持续到哪天
};

struct Intel {
    std::vector<IntelSource> sources;
    std::vector<Assessment> assessments;
    std::map<std::string, bool> topic_truth;   // 主题 → 真相（隐藏）
    std::map<std::string, int> topic_asked;    // 主题 → 已经问过几次
    double ultra_leak = 0;     // Ultra 泄露风险 0..1；到 1 就被德军察觉
    int ultra_down_days = 0;   // Ultra 失效剩余天数（恩尼格玛改机）
    bool ultra_enabled = true;
    int double_agents = 0;     // 双面间谍（二十委员会手里的人）
    int double_agents_lost = 0;
    int spies_caught = 0, spies_executed = 0, spies_held = 0;
    double soe_funding = 0.3;  // 特别行动处经费
    int seq = 0;
    int last_gen_day = -1;
    int correct_acted = 0, wrong_acted = 0, missed = 0;
    // 情报的余波：采信、采信错了、错过真情报，都会在那个战区留下十天半个月的影响。
    // 地图上能看到它——情报不是一次性的加减分，而是会跟着战区走的东西。
    std::vector<IntelMark> marks;

    IntelSource* source(const std::string& id);
    const IntelSource* source(const std::string& id) const;
    Assessment* find(const std::string& id);
};

struct PhaseFact {
    std::string kind, text;
};

struct Crisis {
    std::string id;
    int opened = 0, deadline = 0;
    double progress = 0;
    double trend = 0;
    double day_start = 0;
};

struct CabinetDeal {
    std::string id, person, promise;
    int opened = 0;
    bool fulfilled = false, broken = false;
};

struct World {
    int action_slips_left = 2;
    std::map<std::string, int> policy_enacted_day;
    std::vector<CabinetDeal> cabinet_deals;
    std::map<std::string, int> gambit_day;
    bool change_controller(Region& region, const std::string& owner);
    int last_proposal_day = 130;   // 上次下提案的日子（十天没有就要提醒）
    int acts_today = 0;            // 今天办了几件公事（批示、提案、训令、演说、阁员行动……）
    bool could_act_today = false;  // 今天有没有"能批的呈文 + 够用的钟点"这样的机会
    int idle_days = 0;             // 连续多少天：有机会办公事，却一件都没办
    int idle_warned = 0;           // 怠政提醒已经说到哪一档（1 / 3 / 7 / 14 / 21 天）
    // 时间
    int day = 130;     // 1940-05-10
    int phase = 0;     // 0..3
    std::vector<PhaseFact> phase_summary;
    int pet_interact_day = -1;
    void phase_fact(const std::string& kind, const std::string& text);
    int tick = 0;
    bool paused = true;
    int speed = 1;
    uint64_t rev = 1;

    // 配置
    bool safe_mode = false, auto_daily = false, reduce_motion = false;
    std::string difficulty = "standard";   // "standard" | "hard"（至暗绝境）
    bool is_hard() const { return difficulty == "hard"; }

    Mind mind;
    Body body;
    std::vector<ScheduleBlock> schedule;
    std::vector<ActivityDef> activities;
    std::vector<Person> people;
    War war;
    std::vector<Crisis> crises;
    std::array<int, 3> desk_ready_day{};
    void sync_crises();
    void tick_crises();
    bool move_crises(const std::string& topic, double change);
    Json crises_snapshot() const;
    // 国策树：完成的国策集合、进行中的国策与已推进天数
    std::vector<Focus> focuses;
    std::map<std::string, bool> focus_done;
    std::string focus_active;
    int focus_progress = 0;

    // 内阁与派系（借鉴 Vic3）：职位、派系席位占比、路线轴、派系好感记录
    std::vector<CabinetPost> cabinet;
    std::vector<FactionDef> faction_defs;
    std::vector<AxisDef> cabinet_axes;
    std::map<std::string, std::string> ledger_labels;
    std::map<std::string, FactionState> factions;
    std::vector<CabinetActionDef> cabinet_actions;
    std::map<std::string, int> cabinet_action_day;   // 行动 id → 上次使用的 day
    int focus_idle_days = 0;      // 没有国策在推进的天数（用于"暂停保留 10 天"）
    int focus_saved_progress = 0; // 上一个国策保留的进度
    std::string focus_saved_id;   // 上一个国策的 id

    // 衰减修正（借鉴 Vic3）：一次性给某个数值加/减一个量，按天线性衰减回 0。
    // 数值本身仍然写进 stats（所有读数不用改），这里只负责每天把"已经计入的量"往回收。
    struct Modifier {
        std::string key;      // stat 名
        std::string source;   // 来源（给玩家看的一句话）
        double value = 0;     // 初始量（可正可负）
        int start_day = 0;
        int until_day = 0;
        double applied = 0;   // 目前已经计入 stats 的量
    };
    std::vector<Modifier> modifiers;
    void add_modifier(const std::string& key, double value, int days, const std::string& source);
    void clear_modifier(const std::string& key, const std::string& source = "");
    void tick_modifiers();                       // 每天调用一次：按剩余比例回收，到期移除
    double modifier_sum(const std::string& key) const;   // 当前仍在生效的总量（给 UI 展示）

    std::map<std::string, double> stats;
    std::map<std::string, bool> flags;
    std::map<std::string, int> flag_day;
    Intel intel;
    std::vector<BoxItem> box;
    std::vector<DiaryEntry> diary;
    // 在办提案（首相的"内阁带宽"）：同时只能压着几件事
    std::vector<Proposal> proposals;
    int proposal_slots = 3;
    int proposal_seq = 0;
    // 时间预算：这一段（6 小时）里能用于办公的小时数，由作息决定。
    // 批示呈文、下提案、见阁员都要花小时；用完就只能推进到下一段。
    int hours_phase_total = 0;
    int hours_left = 0;
    int hours_used_today = 0;
    // 统计（给诊断与结局回顾用）：送达 / 批示 / 逾期的呈文数
    int sub_delivered = 0, sub_decided = 0, sub_expired = 0;
    std::map<std::string, int> sub_last_day;   // 呈文 key → 最近一次送达日（同类呈文的冷却）
    int sub_today = 0;                            // 今天已送达几份
    int sub_day = -1;                             // sub_today 对应的日期
    std::vector<std::string> toasts;
    uint64_t toast_first_id = 1;   // toasts[0] 的序号：每条通知有唯一序号，前端按序号只弹一次（否则第二天会把昨天的再弹一遍）
    std::vector<ChartPoint> chart;
    std::map<std::string, int> scene_fired_day;   // 场景 id → 触发日
    std::map<std::string, int> scene_count;       // 场景 id → 已演次数（用于 @repeat）
    int daily_scene_day = -1;                   // 最近一次演日常片段的日期（每天最多一场）
    std::map<std::string, int> scene_fired_episode;   // 场景 id → 触发时的发作序号（@once_episode）
    std::map<std::string, int> daily_last_day;    // 日常 id → 最近触发日
    std::map<std::string, int> daily_brief_last;  // 日常 id → 上次用的短版序号
    std::map<std::string, int> diary_pick_last;   // 变体组键 → 上次用的序号
    std::string last_war_status;                  // 上一条日记里写过的战局摘要
    std::vector<std::string> diary_today;         // 今天新增的日记行
    std::vector<std::string> seen_illusts;        // 已看过的插画（CG 收藏）
    std::string ending;
    std::string pending_milestone;   // 年度收束场景（不终局）：下次推进时打开
    Rng rng;
    int start_day = 130;

    Person* person(const std::string& id);
    const Person* person(const std::string& id) const;
    bool flag(const std::string& n) const;
    void set_flag(const std::string& n, bool v = true);
    double stat(const std::string& n, double def = 0) const;
    void set_stat(const std::string& n, double v);
    void add_stat(const std::string& n, double dv);
    void toast(const std::string& t);
    void diary_add(const std::string& t);
    // 清掉红盒子里放了两周没人看的抄送件（晨报等）。待决件不动。
    // 序章是 1921 年：它的晨报不该一路留到 1940 年。
    void purge_stale_box();
    void diary_pick(const std::string& set);   // "甲|乙|丙"：随机取一条，不连着重复

    // DSL 路径读写：mind.* / body.* / people.<id>.* / headline.* / politics.* / war.* / stat.* / flag.*
    bool get_path(const std::string& path, double& out) const;
    bool set_path(const std::string& path, double v, int mode);   // mode: 0 =, 1 +=, 2 -=
    bool get_path_str(const std::string& path, std::string& out) const;
    bool set_path_str(const std::string& path, const std::string& v);

    void init_defaults();
    void load_people(const std::string& path);
    void load_focuses(const std::string& path);
    void load_cabinet(const std::string& path);
    void load_cabinet_actions(const std::string& path);
    // 内阁合法性（0–100）与它的四个来源；任一指针可为空
    double cabinet_legitimacy(double* coverage = nullptr, int* excess = nullptr, int* spread = nullptr, double* approval = nullptr, int* vacant = nullptr) const;
    int legitimacy_tier() const;          // 0 濒临瓦解 1 勉强维持 2 争议 3 团结 4 同仇敌忾
    double focus_days_mult() const;       // 合法性档位对国策耗时的倍率
    double faction_approval(const std::string& id) const;
    void faction_approve(const std::string& id, const std::string& key, double value, int weeks);
    int focus_state(const Focus& f) const;   // 0 锁定 1 可选 2 进行中 3 已完成
    void bump() { ++rev; }
};

std::string episode_zh(const std::string& key);
double trait_mult(const std::string& trait, const std::string& field);
const char* trait_zh(const std::string& trait);

}  // namespace dh
