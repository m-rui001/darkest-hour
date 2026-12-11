// war_logistics.cpp — 人力、抚恤与补给线。
// 三件事在这里是存量，不是抽象数字：
//   1) 师有员额（strength）与装备（equipment），撤退的师带着残员进整补池；
//   2) 每日伤亡拆成 阵亡/负伤/被俘/失踪，各走各的路（抚恤、医院、战俘营、待查）；
//   3) 每个战区有补给存量（天）与补给线通断；登陆部队靠船团活着，断了线就会垮。
#include "war.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace dh {

namespace {

struct Ratios {
    double killed = 0.24, wounded = 0.52, captured = 0.08, missing = 0.16;
};

// 厌战（war_weariness，0..100）：战争打到第几年，同样的伤亡越来越难忍受。
// 增量 = 当日加权伤亡 × base × (1 + 累计阵亡 × cumulative_rate)，单日增量封顶 daily_cap；
// 缓解来自自然衰减、胜利（年度脚本的胜利旗标、收复失地、击沉潜艇）。数值全部来自 war_logistics.json。
struct Wear {
    double start = 8;
    double w_killed = 1.0, w_wounded = 0.35, w_captured = 0.5, w_missing = 0.6, w_civilian = 2.4;
    double base = 0.0042, cumulative_rate = 0.000025;
    double daily_cap = 1.2;
    double ceiling = 96;   // 越接近上限越难再涨：一次战役不能把厌战顶满
    double decay = 0.05;
    double arrears = 0.12;
    double victory_flag = 2.5, territory = 1.5, uboat = 0.25, uboat_cap = 0.75;
    double mild = 30, clear = 50, severe = 70, alarm = 90;
    double mild_public = 0.03, mild_support = 0.03, mild_will = 0.02;
    double clear_public = 0.07, clear_support = 0.06, clear_will = 0.04, clear_opposition = 0.08;
    double severe_public = 0.12, severe_support = 0.10, severe_will = 0.06, severe_opposition = 0.15;
    double severe_unity = 0.10, severe_stress = 2.0, loss_per_point = 0.006;
    // 交战结果：同样的阵亡，在胜仗里是"值得的牺牲"，在败仗里是"白死的人"。
    double win_ratio = 1.5, lose_ratio = 0.62;          // 敌我损失比：>= win_ratio 算胜仗，<= lose_ratio 算败仗
    double victory_mult = 0.35, stalemate_mult = 1.0, defeat_mult = 1.9;
    double defeat_cap_mult = 2.0;                        // 败仗可以越过单日封顶到这个倍数
    double sea_victory_sunk = 0.05, sea_defeat_sunk = 0.08;   // 千吨：海战按"击沉潜艇 / 沉船吨位"判胜负
};

struct Table {
    double division_men = 10000;
    double retreat_men_keep = 0.70, retreat_equipment_keep = 0.45, retreat_org = 0.50;
    double evac_men_keep = 0.92, evac_equipment_keep = 0.25, evac_org = 0.55, evac_veterancy = 0.05;
    Ratios land, retreat{0.15, 0.35, 0.28, 0.22}, air{0.35, 0.65, 0.0, 0.0}, sea{0.40, 0.20, 0.0, 0.40};
    int hospital_beds = 60000, hospital_days = 45;
    double recover_rate = 0.72;
    int missing_days = 60;
    double missing_dead = 0.45, missing_pow = 0.30, missing_back = 0.25;
    double gratuity = 0.005, dependents_per_killed = 1.2, monthly_per_dependent = 0.0004;
    double monthly_per_disabled = 0.0008, civilian_compensation = 0.002;
    double treasury_start = 60, treasury_income = 0.05, lend_lease_bonus = 0.02, arrears_below = 15;
    double refit_men = 0.035, refit_equipment = 0.030, refit_equipment_cost = 90;
    double refit_manpower_cost = 0.02, ready_men = 0.95, ready_equipment = 0.90;
    double stock_days = 14, max_days = 30, base_delivery = 1.05, contested_burn = 1.15;
    double cut_below = 3, threatened_below = 8, cut_attrition = 0.004;
    double landing_days = 12, strike_air = 0.015, strike_escort = 0.012;
    double strike_superiority = 0.25, strike_bombers = 0.0002;
    Wear wear;
};

Table g;

double num_of(const Json& j, const char* key, double fallback) {
    const Json* v = j.find(key);
    return v && v->type == Json::Num ? v->n : fallback;
}

void read_ratios(const Json& parent, const char* key, Ratios& out) {
    const Json* j = parent.find(key);
    if (!j) return;
    out.killed = num_of(*j, "killed", out.killed);
    out.wounded = num_of(*j, "wounded", out.wounded);
    out.captured = num_of(*j, "captured", out.captured);
    out.missing = num_of(*j, "missing", out.missing);
}

ProdLine* line_of(War& war, const std::string& id) {
    for (auto& p : war.production)
        if (p.id == id) return &p;
    return nullptr;
}

int men_of(double strength) { return static_cast<int>(std::lround(std::max(0.0, strength) * g.division_men)); }

// 国库只在 0..100 里动：支出再大也只是见底，不会变成负数。
void spend(World& w, double cost) {
    const double now = w.stat("treasury", g.treasury_start);
    w.set_stat("treasury", clampd(now - cost, 0.0, 100.0));
}

void pay_gratuity(World& w, int killed) {
    if (killed <= 0) return;
    const double cost = g.gratuity * killed;
    w.war.gratuity_paid += cost;
    spend(w, cost);
    w.war.dependents += static_cast<int>(std::lround(killed * g.dependents_per_killed));
}

void admit_hospital(World& w, int wounded) {
    if (wounded <= 0) return;
    War& war = w.war;
    war.hospital += wounded;
    // 床位挤兑：住不下的那部分按一成死在医院外
    if (war.hospital > war.hospital_beds) {
        const int overflow = war.hospital - war.hospital_beds;
        const int died = static_cast<int>(std::lround(overflow * 0.10));
        war.hospital -= died;
        war.split_today.killed += died;
        war.split_total.killed += died;
        pay_gratuity(w, died);
        if (died > 0 && w.day % 7 == 0)
            w.toast("医院满员：有伤员没能撑过去。");
    }
    war.wards.push_back({w.day + g.hospital_days, wounded});
}

void add_missing(World& w, int missing) {
    if (missing <= 0) return;
    w.war.missing_ours += missing;
    w.war.missing_cases.push_back({w.day + g.missing_days, missing});
}

void add_to(CasualtySplit& a, const CasualtySplit& b) {
    a.killed += b.killed; a.wounded += b.wounded; a.captured += b.captured; a.missing += b.missing;
}

Json split_json(const CasualtySplit& s) {
    Json j = Json::obj();
    j["killed"] = s.killed; j["wounded"] = s.wounded; j["captured"] = s.captured; j["missing"] = s.missing;
    j["total"] = s.total();
    return j;
}

// ---- 厌战 ----
// 原因码（存进 stat "ww_cause"，快照里翻成中文）
enum WearCause { kWearNone = 0, kWearMilitary = 1, kWearCivilian = 2, kWearArrears = 3, kWearVictory = 4,
                   kWearDefeat = 5 };

// 交战结果。厌战的账要按它分开记：胜仗的牺牲有人认，败仗的牺牲没人认。
enum Outcome { kOutcomeStalemate = 0, kOutcomeVictory = 1, kOutcomeDefeat = 2 };

struct OutcomeInfo {
    int code = kOutcomeStalemate;
    double mult = 1.0;
};

const char* wear_cause_zh(int code) {
    switch (code) {
        case kWearMilitary: return "阵亡";
        case kWearCivilian: return "平民";
        case kWearArrears: return "欠饷";
        case kWearVictory: return "胜利";
        case kWearDefeat: return "败仗";
        default: return "";
    }
}

const char* outcome_zh(int code) {
    switch (code) {
        case kOutcomeVictory: return "胜仗";
        case kOutcomeDefeat: return "败仗";
        default: return "";
    }
}

// 判一场仗的胜负：敌我损失比 + 我方是不是在撤。
// 海战（atlantic）口径不同——我方损失的是商船海员，敌方损失的是潜艇，不能直接比人数。
OutcomeInfo classify_outcome(const World& w, const std::string& theater, int allied) {
    const Wear& wr = g.wear;
    const War& war = w.war;
    if (allied <= 0) return {kOutcomeStalemate, wr.stalemate_mult};

    if (theater == "atlantic") {
        if (war.submarines_sunk_today >= 1 && war.sunk_today_kt < wr.sea_victory_sunk)
            return {kOutcomeVictory, wr.victory_mult};
        if (war.sunk_today_kt >= wr.sea_defeat_sunk && war.submarines_sunk_today == 0)
            return {kOutcomeDefeat, wr.defeat_mult};
        return {kOutcomeStalemate, wr.stalemate_mult};
    }

    const auto it = war.theater_losses_today.find(theater);
    const int enemy = it == war.theater_losses_today.end() ? 0 : it->second.second;
    if (enemy <= 0) return {kOutcomeStalemate, wr.stalemate_mult};   // 没有敌方损失可比：按僵持算

    const Theater* t = war.theater(theater);
    const bool retreating = t && t->posture == "retreat";
    const double ratio = static_cast<double>(enemy) / static_cast<double>(allied);
    if (!retreating && ratio >= wr.win_ratio) return {kOutcomeVictory, wr.victory_mult};
    if (retreating || ratio <= wr.lose_ratio) return {kOutcomeDefeat, wr.defeat_mult};
    return {kOutcomeStalemate, wr.stalemate_mult};
}

// 一批伤亡折成"厌战当量"：先按去向加权，再按胜败打折。
double wear_equivalent(const CasualtySplit& s) {
    const Wear& wr = g.wear;
    return s.killed * wr.w_killed + s.wounded * wr.w_wounded + s.captured * wr.w_captured + s.missing * wr.w_missing;
}

// 年度脚本里的好消息：旗标第一次出现的那天降一次厌战。
const char* const kVictoryFlags[] = {
    "dynamo_done", "battle_of_britain_won", "taranto", "compass_done",
    "b41_bardia", "tobruk_taken", "benghazi_taken", "matapan", "u110", "bismarck_sunk",
    "lend_lease_bill", "lend_lease", "b41_us_atlantic_fleet", "b41_pan_american_zone", "b41_fireside",
    "b41_blitz_ends", "b41_iraq_armistice", "b41_syria_armistice", "b41_haile_selassie", "yugoslav_coup",
    "el_alamein_won", "torch", "stalingrad", "stalingrad_encircled", "overlord_1943", "madagascar_surrender",
};

std::string wear_text(double delta, int cause, int killed, int civilian, int outcome) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.1f", delta);
    std::string out = std::string("厌战 ") + buf;
    const std::string tag = outcome_zh(outcome);
    if (cause == kWearMilitary || cause == kWearDefeat)
        out += "（阵亡 " + std::to_string(killed) + " 人" + (tag.empty() ? "" : "，" + tag) + "）";
    else if (cause == kWearCivilian) out += "（平民伤亡 " + std::to_string(civilian) + " 人）";
    else if (cause == kWearArrears) out += "（抚恤金发不出去）";
    else if (cause == kWearVictory) out += "（前线传来捷报）";
    return out;
}

// 每日结算厌战：增量（封顶）− 缓解（衰减/胜利），再把后果压到民心、战意、意志、内阁与反对派身上。
void settle_weariness(World& w) {
    if (w.stat("ww_settled_day", -1) == w.day) return;   // 一天只结一次
    w.set_stat("ww_settled_day", w.day);
    War& war = w.war;
    const Wear& wr = g.wear;
    const CasualtySplit& s = war.split_today;
    const double cumulative = war.split_total.killed;
    const double amp = 1.0 + cumulative * wr.cumulative_rate;

    // 军人：逐个战区判胜负，再按去向加权。胜仗的牺牲有人认，败仗的牺牲没人认。
    // neutral = 不分胜负的当量（封顶用），shaped = 算了胜负之后的当量（入账用）。
    double neutral = 0.0, shaped = 0.0;
    double top_eq = -1.0;
    int top_outcome = kOutcomeStalemate;
    CasualtySplit covered;
    for (const auto& [tid, sp] : war.theater_split_today) {
        const OutcomeInfo oi = classify_outcome(w, tid, sp.total());
        const double eq = wear_equivalent(sp);
        neutral += eq;
        const double here = eq * oi.mult;
        shaped += here;
        add_to(covered, sp);
        if (here > top_eq) { top_eq = here; top_outcome = oi.code; }
    }
    // 没归到任何战区的零头（脚本直接写的部分）：无胜负可言，按僵持算
    if (s.total() > covered.total()) {
        const CasualtySplit rest{s.killed - covered.killed, s.wounded - covered.wounded,
                                s.captured - covered.captured, s.missing - covered.missing};
        if (rest.total() > 0) {
            const double eq = wear_equivalent(rest);
            neutral += eq;
            shaped += eq * wr.stalemate_mult;
        }
    }
    // 失踪者后来确认阵亡：补记一次（那一仗的胜负早已不可考，按僵持算）
    const double confirmed = w.stat("ww_missing_dead_pending", 0);
    if (confirmed > 0) {
        const double eq = confirmed * wr.w_killed;
        neutral += eq;
        shaped += eq * wr.stalemate_mult;
        w.set_stat("ww_missing_dead_pending", 0);
    }
    const int killed_today = s.killed + static_cast<int>(std::lround(confirmed));
    // 单日封顶作用在"不分胜负"的账上，再按胜负重算。
    // 否则一次千人以上的大战役就会被同一顶帽子抹平胜败之别——那正是要避免的。
    const double raw = neutral * wr.base * amp;
    const double cap_scale = raw > wr.daily_cap ? wr.daily_cap / raw : 1.0;
    double up = shaped * wr.base * amp * cap_scale;
    const double hard_cap = wr.daily_cap * wr.defeat_cap_mult;   // 败仗可以越过日常上限，但也有顶
    // 平民：轰炸伦敦比前线阵亡更伤民心
    const double civ = war.civilian_today > 0 ? war.civilian_today * wr.w_civilian * wr.base * amp : 0.0;
    // 欠饷：没发钱比发钱更伤
    const double arr = war.pension_arrears_days > 0 ? wr.arrears : 0.0;
    int cause_up = kWearMilitary;
    if (civ >= up && civ >= arr && civ > 0) cause_up = kWearCivilian;
    else if (arr > up && arr > 0) cause_up = kWearArrears;
    else if (top_outcome == kOutcomeDefeat) cause_up = kWearDefeat;   // 败仗的阵亡要单独说
    up = std::min(up + civ + arr, hard_cap);
    // 饱和：厌战越高，同样的伤亡越难再把它推高（否则 1941 的血战会直接顶满）
    up *= clampd(1.0 - w.stat("war_weariness", wr.start) / wr.ceiling, 0.0, 1.0);

    // 缓解：自然衰减 + 胜利
    double down = wr.decay;
    int victories = 0;
    for (const char* f : kVictoryFlags) {
        if (!w.flag(f)) continue;
        if (w.stat(std::string("ww_seen_") + f, 0) > 0.5) continue;
        w.set_stat(std::string("ww_seen_") + f, 1);
        down += wr.victory_flag;
        ++victories;
    }
    int gained = 0;
    for (const auto& change : war.territory_changes) {
        if (change.day != w.day || change.fell || change.to_owner != "GBR") continue;
        if (gained >= 3) break;
        down += wr.territory;
        ++gained;
    }
    if (war.submarines_sunk_today > 0)
        down += std::min(wr.uboat_cap, war.submarines_sunk_today * wr.uboat);

    const double before = w.stat("war_weariness", wr.start);
    const double delta = up - down;
    const double after = clampd(before + delta, 0, 100);
    w.set_stat("war_weariness", after);
    const int cause = (victories + gained > 0 && down - wr.decay > up) ? kWearVictory : cause_up;
    w.set_stat("ww_delta_today", after - before);
    w.set_stat("ww_cause", cause);
    w.set_stat("ww_killed_today", killed_today);
    w.set_stat("ww_outcome", top_outcome);

    // ---- 后果：每日连续拖累，阈值分明 ----
    if (after >= wr.mild) {
        const bool is_clear = after >= wr.clear, is_severe = after >= wr.severe;
        w.add_stat("public", -(is_severe ? wr.severe_public : is_clear ? wr.clear_public : wr.mild_public));
        w.add_stat("war_support", -(is_severe ? wr.severe_support : is_clear ? wr.clear_support : wr.mild_support));
        w.add_stat("national_will", -(is_severe ? wr.severe_will : is_clear ? wr.clear_will : wr.mild_will));
        if (is_clear) w.add_stat("opposition_threat", is_severe ? wr.severe_opposition : wr.clear_opposition);
        if (is_severe) {
            w.add_stat("cabinet_unity", -wr.severe_unity);
            w.mind.day_stress += wr.severe_stress;
        }
        // 举国厌战会加重他的抑郁
        w.mind.day_loss += (after - wr.clear > 0 ? (after - wr.clear) : 0) * wr.loss_per_point;
        if (after >= wr.alarm) {
            const std::string text = "厌战已到警报线：全国都在问这场仗还要打多久。";
            w.toast(text);
            w.diary_add(text);
        }
    }
}

std::string split_text(const CasualtySplit& s) {
    return "阵亡 " + std::to_string(s.killed) + " · 负伤 " + std::to_string(s.wounded) +
           " · 被俘 " + std::to_string(s.captured) + " · 失踪 " + std::to_string(s.missing);
}

}  // namespace

SupplyLine* War::supply_line(const std::string& theater) {
    for (auto& line : supply_lines)
        if (line.theater == theater) return &line;
    return nullptr;
}

const SupplyLine* War::supply_line(const std::string& theater) const {
    for (const auto& line : supply_lines)
        if (line.theater == theater) return &line;
    return nullptr;
}

double Logistics::treasury(const World& w) { return w.stat("treasury", g.treasury_start); }

void Logistics::load_table(const std::string& path) {
    bool ok = false;
    const std::string txt = read_file(path, &ok);
    if (!ok) return;
    std::string err;
    const auto parsed = Json::parse(txt, &err);
    if (!parsed) return;
    const Json& j = *parsed;
    g.division_men = num_of(j, "division_men", g.division_men);
    if (const Json* r = j.find("retreat")) {
        g.retreat_men_keep = num_of(*r, "men_keep", g.retreat_men_keep);
        g.retreat_equipment_keep = num_of(*r, "equipment_keep", g.retreat_equipment_keep);
        g.retreat_org = num_of(*r, "org", g.retreat_org);
    }
    if (const Json* e = j.find("evacuation")) {
        g.evac_men_keep = num_of(*e, "men_keep", g.evac_men_keep);
        g.evac_equipment_keep = num_of(*e, "equipment_keep", g.evac_equipment_keep);
        g.evac_org = num_of(*e, "org", g.evac_org);
        g.evac_veterancy = num_of(*e, "veterancy_gain", g.evac_veterancy);
    }
    read_ratios(j, "casualty_split", g.land);
    read_ratios(j, "retreat_split", g.retreat);
    read_ratios(j, "air_split", g.air);
    read_ratios(j, "sea_split", g.sea);
    if (const Json* h = j.find("hospital")) {
        g.hospital_beds = static_cast<int>(num_of(*h, "beds", g.hospital_beds));
        g.hospital_days = static_cast<int>(num_of(*h, "days", g.hospital_days));
        g.recover_rate = num_of(*h, "recover_rate", g.recover_rate);
    }
    if (const Json* m = j.find("missing")) {
        g.missing_days = static_cast<int>(num_of(*m, "days", g.missing_days));
        g.missing_dead = num_of(*m, "dead", g.missing_dead);
        g.missing_pow = num_of(*m, "pow", g.missing_pow);
        g.missing_back = num_of(*m, "returned", g.missing_back);
    }
    if (const Json* p = j.find("pension")) {
        g.gratuity = num_of(*p, "gratuity_per_killed", g.gratuity);
        g.dependents_per_killed = num_of(*p, "dependents_per_killed", g.dependents_per_killed);
        g.monthly_per_dependent = num_of(*p, "monthly_per_dependent", g.monthly_per_dependent);
        g.monthly_per_disabled = num_of(*p, "monthly_per_disabled", g.monthly_per_disabled);
        g.civilian_compensation = num_of(*p, "civilian_compensation", g.civilian_compensation);
    }
    if (const Json* t = j.find("treasury")) {
        g.treasury_start = num_of(*t, "start", g.treasury_start);
        g.treasury_income = num_of(*t, "income_per_day", g.treasury_income);
        g.lend_lease_bonus = num_of(*t, "lend_lease_bonus", g.lend_lease_bonus);
        g.arrears_below = num_of(*t, "arrears_below", g.arrears_below);
    }
    if (const Json* r = j.find("refit")) {
        g.refit_men = num_of(*r, "men_per_day", g.refit_men);
        g.refit_equipment = num_of(*r, "equipment_per_day", g.refit_equipment);
        g.refit_equipment_cost = num_of(*r, "equipment_cost", g.refit_equipment_cost);
        g.refit_manpower_cost = num_of(*r, "manpower_cost", g.refit_manpower_cost);
        g.ready_men = num_of(*r, "ready_men", g.ready_men);
        g.ready_equipment = num_of(*r, "ready_equipment", g.ready_equipment);
    }
    if (const Json* s = j.find("supply")) {
        g.stock_days = num_of(*s, "stock_days", g.stock_days);
        g.max_days = num_of(*s, "max_days", g.max_days);
        g.base_delivery = num_of(*s, "base_delivery", g.base_delivery);
        g.contested_burn = num_of(*s, "contested_burn", g.contested_burn);
        g.cut_below = num_of(*s, "cut_below", g.cut_below);
        g.threatened_below = num_of(*s, "threatened_below", g.threatened_below);
        g.cut_attrition = num_of(*s, "cut_attrition", g.cut_attrition);
        g.landing_days = num_of(*s, "landing_days", g.landing_days);
        g.strike_air = num_of(*s, "landing_strike_air", g.strike_air);
        g.strike_escort = num_of(*s, "landing_strike_escort", g.strike_escort);
        g.strike_superiority = num_of(*s, "landing_strike_superiority", g.strike_superiority);
        g.strike_bombers = num_of(*s, "landing_strike_bombers", g.strike_bombers);
    }
    if (const Json* x = j.find("weariness")) {
        Wear& wr = g.wear;
        wr.start = num_of(*x, "start", wr.start);
        wr.w_killed = num_of(*x, "weight_killed", wr.w_killed);
        wr.w_wounded = num_of(*x, "weight_wounded", wr.w_wounded);
        wr.w_captured = num_of(*x, "weight_captured", wr.w_captured);
        wr.w_missing = num_of(*x, "weight_missing", wr.w_missing);
        wr.w_civilian = num_of(*x, "weight_civilian", wr.w_civilian);
        wr.base = num_of(*x, "base_per_casualty", wr.base);
        wr.cumulative_rate = num_of(*x, "cumulative_rate", wr.cumulative_rate);
        wr.daily_cap = num_of(*x, "daily_cap", wr.daily_cap);
        wr.ceiling = num_of(*x, "ceiling", wr.ceiling);
        wr.decay = num_of(*x, "decay", wr.decay);
        wr.arrears = num_of(*x, "arrears", wr.arrears);
        wr.victory_flag = num_of(*x, "victory_flag", wr.victory_flag);
        wr.territory = num_of(*x, "territory", wr.territory);
        if (const Json* o = x->find("outcome")) {
            wr.win_ratio = num_of(*o, "win_ratio", wr.win_ratio);
            wr.lose_ratio = num_of(*o, "lose_ratio", wr.lose_ratio);
            wr.victory_mult = num_of(*o, "victory_mult", wr.victory_mult);
            wr.stalemate_mult = num_of(*o, "stalemate_mult", wr.stalemate_mult);
            wr.defeat_mult = num_of(*o, "defeat_mult", wr.defeat_mult);
            wr.defeat_cap_mult = num_of(*o, "defeat_cap_mult", wr.defeat_cap_mult);
            wr.sea_victory_sunk = num_of(*o, "sea_victory_sunk", wr.sea_victory_sunk);
            wr.sea_defeat_sunk = num_of(*o, "sea_defeat_sunk", wr.sea_defeat_sunk);
        }
        wr.uboat = num_of(*x, "uboat", wr.uboat);
        wr.uboat_cap = num_of(*x, "uboat_cap", wr.uboat_cap);
        wr.mild = num_of(*x, "mild", wr.mild);
        wr.clear = num_of(*x, "clear", wr.clear);
        wr.severe = num_of(*x, "severe", wr.severe);
        wr.alarm = num_of(*x, "alarm", wr.alarm);
        wr.mild_public = num_of(*x, "mild_public", wr.mild_public);
        wr.mild_support = num_of(*x, "mild_support", wr.mild_support);
        wr.mild_will = num_of(*x, "mild_will", wr.mild_will);
        wr.clear_public = num_of(*x, "clear_public", wr.clear_public);
        wr.clear_support = num_of(*x, "clear_support", wr.clear_support);
        wr.clear_will = num_of(*x, "clear_will", wr.clear_will);
        wr.clear_opposition = num_of(*x, "clear_opposition", wr.clear_opposition);
        wr.severe_public = num_of(*x, "severe_public", wr.severe_public);
        wr.severe_support = num_of(*x, "severe_support", wr.severe_support);
        wr.severe_will = num_of(*x, "severe_will", wr.severe_will);
        wr.severe_opposition = num_of(*x, "severe_opposition", wr.severe_opposition);
        wr.severe_unity = num_of(*x, "severe_unity", wr.severe_unity);
        wr.severe_stress = num_of(*x, "severe_stress", wr.severe_stress);
        wr.loss_per_point = num_of(*x, "loss_per_point", wr.loss_per_point);
    }
}

void Logistics::init(World& w) {
    War& war = w.war;
    war.hospital_beds = g.hospital_beds;
    if (w.stats.find("treasury") == w.stats.end()) w.set_stat("treasury", g.treasury_start);
    if (w.stats.find("war_weariness") == w.stats.end()) w.set_stat("war_weariness", g.wear.start);
    war.supply_lines.clear();
    for (const auto& t : war.theaters) {
        SupplyLine line;
        line.theater = t.id;
        line.stock = g.stock_days;
        line.sea = t.id != "russia";   // 苏联战场靠陆路
        war.supply_lines.push_back(line);
    }
}

CasualtySplit Logistics::split(int n, const std::string& kind, double captured_extra) {
    CasualtySplit s;
    if (n <= 0) return s;
    Ratios r = g.land;
    if (kind == "retreat") r = g.retreat;
    else if (kind == "air") r = g.air;
    else if (kind == "sea") r = g.sea;
    const double cap = std::max(0.0, r.captured + (kind == "land" ? captured_extra : 0.0));
    const double sum = std::max(1e-6, r.killed + r.wounded + cap + r.missing);
    const double k = r.killed / sum * n, wd = r.wounded / sum * n, c = cap / sum * n, m = r.missing / sum * n;
    s.killed = static_cast<int>(std::floor(k));
    s.wounded = static_cast<int>(std::floor(wd));
    s.captured = static_cast<int>(std::floor(c));
    s.missing = static_cast<int>(std::floor(m));
    // 余数补给份额最大的一项，保证四个数加起来正好是 n
    int rest = n - s.total();
    const double fk = k - s.killed, fw = wd - s.wounded, fc = c - s.captured, fm = m - s.missing;
    for (int i = 0; i < rest; ++i) {
        const double best = std::max({fk, fw, fc, fm});
        if (best == fw) ++s.wounded;
        else if (best == fk) ++s.killed;
        else if (best == fm) ++s.missing;
        else ++s.captured;
    }
    return s;
}

void Logistics::record_casualties(World& w, const std::string& theater, int allied, int enemy, const std::string& kind) {
    War& war = w.war;
    if (allied > 0) {
        double extra = 0.0;
        if (const Theater* t = war.theater(theater)) {
            if (t->posture == "retreat") extra += 0.12;
            if (t->control < 0.3) extra += 0.06;
        }
        const CasualtySplit s = split(allied, kind, extra);
        add_to(war.split_today, s);
        add_to(war.split_total, s);
        add_to(war.theater_split_today[theater], s);
        war.split_recorded_today += allied;
        pay_gratuity(w, s.killed);
        admit_hospital(w, s.wounded);
        war.pows_ours += s.captured;
        add_missing(w, s.missing);
        // 阵亡数字会落在民心与首相身上。胜仗的牺牲有人认，败仗的牺牲没人认——两者不能同算。
        const double outcome_mult = classify_outcome(w, theater, allied).mult;
        const double grief = std::min(2.0, s.killed * 0.002) * outcome_mult;
        w.mind.day_loss += grief;
        w.add_stat("public", -std::min(0.6, s.killed * 0.0006) * outcome_mult);
    }
    if (enemy > 0) {
        const CasualtySplit s = split(enemy, kind, 0.0);
        add_to(war.enemy_split_today, s);
        add_to(war.enemy_split_total, s);
        war.enemy_split_recorded_today += enemy;
        war.pows_theirs += s.captured;
    }
}

void Logistics::reconcile(World& w) {
    War& war = w.war;
    // 年度脚本直接写 casualties_today 的部分（没有走 record_casualties）在这里补拆
    const int rest = war.casualties_today - war.split_recorded_today;
    if (rest > 0) record_casualties(w, "other", rest, 0, "land");
    const int enemy_rest = war.enemy_losses_today - war.enemy_split_recorded_today;
    if (enemy_rest > 0) record_casualties(w, "other", 0, enemy_rest, "land");
    // 平民伤亡：赔偿金从国库出
    if (war.civilian_today > 0) {
        const double cost = g.civilian_compensation * war.civilian_today;
        war.compensation_paid += cost;
        spend(w, cost);
        w.mind.day_loss += std::min(1.5, war.civilian_today * 0.002);
    }
    settle_weariness(w);
}

int Logistics::refit_divisions(const World& w) {
    int n = 0;
    for (const auto& u : w.war.units)
        if (u.active && u.state == "refit") ++n;
    return n;
}

void Logistics::retreat_unit(World& w, Unit& unit, const std::string& from_region) {
    War& war = w.war;
    const Region* source = war.region(from_region);
    auto british = [](const Region& r) { return r.controller == "GBR"; };
    std::string dest;
    if (source) {
        for (const auto& id : source->neighbors) {
            const Region* near = war.region(id);
            if (near && british(*near)) { dest = near->id; break; }
        }
    }
    if (dest.empty()) {
        const std::string th = WarSim::theater_of(from_region);
        for (const auto& r : war.regions)
            if (british(r) && WarSim::theater_of(r.id) == th) { dest = r.id; break; }
    }
    if (dest.empty()) dest = "uk_southeast";   // 走海路撤回本土
    const double lost = unit.strength * (1.0 - g.retreat_men_keep);
    record_casualties(w, WarSim::theater_of(from_region), men_of(lost), 0, "retreat");
    unit.strength *= g.retreat_men_keep;
    unit.equipment = clampd(unit.equipment * g.retreat_equipment_keep, 0.0, 1.0);
    unit.org = std::min(unit.org, g.retreat_org);
    unit.region = dest;
    unit.state = starts_with(dest, "uk_") ? "refit" : "front";
    unit.state_day = w.day;
    ++war.retreated_divisions;
}

// 海上撤离（发电机行动）：人几乎全回来，装备几乎全丢，番号与骨干保留。
void Logistics::evacuate_unit(World& w, Unit& unit, double saved_strength) {
    War& war = w.war;
    const double lost = saved_strength * (1.0 - g.evac_men_keep);
    record_casualties(w, "france", men_of(lost), 0, "retreat");
    war.evacuated_men += men_of(saved_strength * g.evac_men_keep);
    war.dynamo_equipment_lost += unit.equipment * (1.0 - g.evac_equipment_keep);
    ++war.dynamo_divisions;
    unit.strength = clampd(saved_strength * g.evac_men_keep, 0.05, 1.0);
    unit.equipment = clampd(unit.equipment * g.evac_equipment_keep, 0.0, 1.0);
    unit.org = std::min(unit.org, g.evac_org);
    unit.exp = clampd(unit.exp + g.evac_veterancy, 0.0, 1.0);
    unit.region = "uk_southeast";
    unit.state = "refit";
    unit.state_day = w.day;
    ++war.retreated_divisions;
}

double Logistics::landing_factor(const World& w) {
    if (!w.war.landing_active) return 1.0;
    return clampd(w.war.landing_supply / 8.0, 0.15, 1.0);
}

bool Logistics::landing_starved(const World& w) {
    return w.war.landing_active && w.war.landing_starved_days >= 3;
}

void Logistics::daily(World& w) {
    War& war = w.war;

    // ---- 国库：税入与租借 ----
    {
        double income = g.treasury_income;
        if (w.flag("lend_lease")) income += g.lend_lease_bonus;
        w.set_stat("treasury", clampd(treasury(w) + income, 0, 100));
    }

    // ---- 医院：出院 ----
    for (auto it = war.wards.begin(); it != war.wards.end();) {
        if (it->day > w.day) { ++it; continue; }
        const int n = it->count;
        war.hospital = std::max(0, war.hospital - n);
        const int recovered = static_cast<int>(std::lround(n * g.recover_rate));
        const int invalid = std::max(0, n - recovered);
        war.recovered_total += recovered;
        war.invalid_total += invalid;
        war.disabled += invalid;
        w.add_stat("manpower", recovered / g.division_men * 0.05);   // 康复者归队
        it = war.wards.erase(it);
    }

    // ---- 失踪：结案 ----
    for (auto it = war.missing_cases.begin(); it != war.missing_cases.end();) {
        if (it->day > w.day) { ++it; continue; }
        const int n = it->count;
        war.missing_ours = std::max(0, war.missing_ours - n);
        const int dead = static_cast<int>(std::lround(n * g.missing_dead));
        const int pow = static_cast<int>(std::lround(n * g.missing_pow));
        const int back = std::max(0, n - dead - pow);
        war.missing_dead += dead;
        war.missing_pow += pow;
        war.missing_back += back;
        war.pows_ours += pow;
        war.split_total.killed += dead;
        pay_gratuity(w, dead);
        w.add_stat("ww_missing_dead_pending", dead);   // 迟到的讣告：下一次结算补记厌战
        w.add_stat("manpower", back / g.division_men * 0.03);
        it = war.missing_cases.erase(it);
    }

    // ---- 战俘：红十字对等交换 ----
    if (w.day % 30 == 0 && war.pows_ours > 0 && war.pows_theirs > 0) {
        const int n = std::min({war.pows_ours, war.pows_theirs, 2000});
        war.pows_ours -= n;
        war.pows_theirs -= n;
        w.add_stat("manpower", n / g.division_men * 0.03);
        w.toast("红十字会安排交换战俘：" + std::to_string(n) + " 名英军官兵回国。");
    }

    // ---- 抚恤：每月发一次 ----
    if (w.day % 30 == 0) {
        const double cost = war.dependents * g.monthly_per_dependent + war.disabled * g.monthly_per_disabled;
        war.pension_monthly = cost;
        if (cost > 0) {
            war.pension_paid += cost;
            spend(w, cost);
        }
    }
    // 发不出去：遗属在等，议会与民心都记着
    if (treasury(w) < g.arrears_below) {
        ++war.pension_arrears_days;
        w.add_stat("public", -0.12);
        w.add_stat("commons", -0.06);
        w.mind.day_stress += 0.4;
        if (war.pension_arrears_days == 1 || war.pension_arrears_days % 10 == 0)
            w.toast("国库见底：抚恤金发不出去了。遗属在财政部外面排队。");
    } else if (war.pension_arrears_days > 0) {
        war.pension_arrears_days = std::max(0, war.pension_arrears_days - 1);
    }

    // ---- 整补：补员额（吃人力池）、补装备（吃库存）----
    {
        ProdLine* inf = line_of(war, "inf_eq");
        ProdLine* art = line_of(war, "artillery");
        for (auto& u : war.units) {
            if (!u.active || u.state != "refit") continue;
            bool ready = true;
            if (u.strength < g.ready_men) {
                const double pool = w.stat("manpower", 1.0);
                if (pool > 0.05) {
                    const double gain = std::min(g.refit_men * clampd(pool, 0.3, 1.6), g.ready_men - u.strength);
                    u.strength += gain;
                    w.add_stat("manpower", -gain * g.refit_manpower_cost);
                }
                if (u.strength < g.ready_men - 1e-6) ready = false;
            }
            if (u.equipment < g.ready_equipment) {
                if (inf && inf->stock >= g.refit_equipment_cost) {
                    inf->stock -= g.refit_equipment_cost;
                    u.equipment = std::min(g.ready_equipment, u.equipment + g.refit_equipment);
                }
                if (art && art->stock >= 10) art->stock -= 10;
                if (u.equipment < g.ready_equipment - 1e-6) ready = false;
            }
            u.org = std::min(1.0, u.org + 0.03);
            if (ready) {
                u.state = "front";
                u.state_day = w.day;
                const std::string text = u.name + "整补完毕，重新列入战斗序列。";
                w.toast(text);
                w.phase_fact("war", text);
            }
        }
    }

    // ---- 补给线：存量（天）与通断 ----
    {
        const double ton_factor = clampd(war.tonnage / std::max(0.5, war.import_need * 16.0), 0.35, 1.0);
        const Deployment* atlantic = war.deployed("atlantic");
        const int assigned = atlantic ? atlantic->escorts : 0;
        const double coverage = clampd(static_cast<double>(std::min(assigned, war.escorts)) /
                                       std::max(1, WarSim::escort_need(w)), 0, 1);
        const double uboat_pressure = clampd(war.u_boats / 150.0, 0, 1) * (1.0 - coverage);
        for (auto& line : war.supply_lines) {
            Theater* t = war.theater(line.theater);
            if (!t) continue;
            const auto forces = WarSim::theater_forces(w, line.theater);
            const double burn = forces.has_contact ? g.contested_burn : 1.0;
            double interdiction = line.sea ? clampd(uboat_pressure + 0.03, 0, 0.85) : 0.0;
            if (w.flag("reims_surrender")) interdiction = 0;
            double delivery = g.base_delivery * (1.0 - interdiction) * (line.sea ? ton_factor : 1.0);
            const auto rush = t->intervene_cd.find("rush_supply");
            if (rush != t->intervene_cd.end() && rush->second > w.day) delivery += 0.35;   // 红签急运
            line.interdiction = interdiction;
            line.stock = clampd(line.stock - burn + delivery, 0, g.max_days);
            line.status = line.stock < g.cut_below ? 0.0 : line.stock < g.threatened_below ? 0.5 : 1.0;
            if (line.status > 0.0) { line.cut_days = 0; continue; }
            if (line.cut_days == 0) {
                const std::string text = t->name + "战区补给线中断：前线在挨饿。";
                w.toast(text);
                w.diary_add(text);
            }
            ++line.cut_days;
            t->readiness = clampd(t->readiness - 0.004, 0, 1);
            for (auto& u : war.units) {
                if (!u.active || u.owner != "GBR" || u.state != "front") continue;
                if (WarSim::theater_of(u.region) != line.theater) continue;
                u.strength = std::max(0.2, u.strength - g.cut_attrition);
                u.org = std::max(0.3, u.org - 0.01);
            }
        }
    }

    // ---- 敌军登陆部队的海上补给线 ----
    {
        bool present = false;
        for (const auto& u : war.units) {
            if (!u.active || u.type == "fleet") continue;
            if (u.owner != "GER" && u.owner != "ITA" && u.owner != "JPN") continue;
            const Region* r = war.region(u.region);
            if (r && (r->controller == "GBR" || r->controller == "USA")) { present = true; break; }
        }
        if (!present) {
            war.landing_active = false;
            war.landing_supply = 0;
            war.landing_starved_days = 0;
            war.landing_interdiction = 0;
        } else {
            if (!war.landing_active) {
                war.landing_active = true;
                war.landing_supply = g.landing_days;
                w.toast("敌登陆部队随行补给约 " + std::to_string(static_cast<int>(g.landing_days)) +
                        " 天，之后只能靠船团维持。");
            }
            const Deployment* home = war.deployed("home");
            const Deployment* atlantic = war.deployed("atlantic");
            const Theater* home_order = war.theater("home");
            double strike = g.strike_air * (home ? home->air : 0) +
                            g.strike_escort * ((home ? home->escorts : 0) + 0.5 * (atlantic ? atlantic->escorts : 0)) +
                            g.strike_superiority * war.air_superiority + g.strike_bombers * war.bombers;
            if (home_order && home_order->battle_boost_days > 0) strike += 0.08;
            war.landing_interdiction = clampd(strike, 0, 0.92);
            war.landing_supply = clampd(war.landing_supply - 1.0 + (1.0 - war.landing_interdiction), 0, 30);
            if (war.landing_supply <= 0.5) {
                if (war.landing_starved_days == 0)
                    w.toast("敌登陆部队的船团被切断了：滩头开始断粮。");
                ++war.landing_starved_days;
            } else {
                war.landing_starved_days = 0;
            }
        }
    }
}

void Logistics::daily_report(World& w) {
    War& war = w.war;
    const CasualtySplit& s = war.split_today;
    // 厌战：变化够大就写成人话（阵亡 1,240 人 / 平民伤亡 / 抚恤金发不出去 / 捷报）
    const double delta = w.stat("ww_delta_today", 0);
    const int cause = static_cast<int>(std::lround(w.stat("ww_cause", 0)));
    const double weariness = w.stat("war_weariness", g.wear.start);
    if (std::fabs(delta) >= 0.15 || weariness >= g.wear.alarm) {
        const std::string line = wear_text(delta, cause, static_cast<int>(std::lround(w.stat("ww_killed_today", 0))),
                                           war.civilian_today,
                                           static_cast<int>(std::lround(w.stat("ww_outcome", 0)))) + "，现为 " +
                                 std::to_string(static_cast<int>(std::lround(weariness))) + "。";
        w.diary_add(line);
    }
    if (w.day % 7 != 1) return;
    if (s.total() == 0 && war.hospital == 0 && refit_divisions(w) == 0) return;
    std::string line = "本周伤亡：" + split_text(war.split_total) + "（累计）。";
    if (war.hospital > 0) line += "医院里 " + std::to_string(war.hospital) + " 人。";
    if (war.pows_ours > 0) line += "战俘营里 " + std::to_string(war.pows_ours) + " 人。";
    if (war.missing_ours > 0) line += "失踪待查 " + std::to_string(war.missing_ours) + " 人。";
    const int refit = refit_divisions(w);
    if (refit > 0) line += "整补池里 " + std::to_string(refit) + " 个师。";
    w.diary_add(line);
}

Json Logistics::theater_snapshot(const World& w, const std::string& theater) {
    Json j = Json::obj();
    int front = 0, refit = 0;
    double men = 0, equipment = 0;
    for (const auto& u : w.war.units) {
        if (!u.active || u.owner != "GBR" || u.type == "fleet") continue;
        if (WarSim::theater_of(u.region) != theater) continue;
        if (u.state == "refit") ++refit; else ++front;
        men += u.strength;
        equipment += u.equipment;
    }
    const int total = front + refit;
    j["divisions_front"] = front;
    j["divisions_refit"] = refit;
    j["divisions_total"] = total;
    j["men"] = total ? std::round(men / total * 100) / 100 : 0.0;
    j["equipment"] = total ? std::round(equipment / total * 100) / 100 : 0.0;
    const SupplyLine* line = w.war.supply_line(theater);
    j["supply_days"] = line ? std::round(line->stock * 10) / 10 : 0.0;
    j["supply_status"] = !line ? "none" : line->status >= 1.0 ? "open" : line->status >= 0.5 ? "threatened" : "cut";
    j["supply_status_zh"] = !line ? "无补给线" : line->status >= 1.0 ? "补给线畅通" :
                            line->status >= 0.5 ? "补给线受威胁" : "补给线中断";
    j["supply_interdiction"] = line ? std::round(line->interdiction * 100) / 100 : 0.0;
    const auto it = w.war.theater_split_today.find(theater);
    j["casualties_today"] = split_json(it == w.war.theater_split_today.end() ? CasualtySplit{} : it->second);
    if (theater == "home") {
        j["enemy_landing_supply_days"] = std::round(w.war.landing_supply * 10) / 10;
        j["enemy_landing_interdiction"] = std::round(w.war.landing_interdiction * 100) / 100;
        j["enemy_landing_factor"] = std::round(landing_factor(w) * 100) / 100;
    }
    return j;
}

Json Logistics::snapshot(const World& w) {
    const War& war = w.war;
    Json j = Json::obj();
    j["casualties_today"] = split_json(war.split_today);
    j["casualties_total"] = split_json(war.split_total);
    j["enemy_casualties_total"] = split_json(war.enemy_split_total);
    j["hospital"] = war.hospital;
    j["hospital_beds"] = war.hospital_beds;
    j["recovered_total"] = war.recovered_total;
    j["invalid_total"] = war.invalid_total;
    j["pows_ours"] = war.pows_ours;
    j["pows_theirs"] = war.pows_theirs;
    j["missing_ours"] = war.missing_ours;
    j["missing_dead"] = war.missing_dead;
    j["missing_pow"] = war.missing_pow;
    j["missing_back"] = war.missing_back;
    j["dependents"] = war.dependents;
    j["disabled"] = war.disabled;
    j["pension_monthly"] = std::round(war.pension_monthly * 1000) / 1000;
    j["pension_paid"] = std::round(war.pension_paid * 100) / 100;
    j["gratuity_paid"] = std::round(war.gratuity_paid * 100) / 100;
    j["compensation_paid"] = std::round(war.compensation_paid * 100) / 100;
    j["treasury"] = std::round(treasury(w) * 10) / 10;
    j["pension_arrears_days"] = war.pension_arrears_days;
    j["refit_divisions"] = refit_divisions(w);
    j["retreated_divisions"] = war.retreated_divisions;
    j["evacuated_men"] = war.evacuated_men;
    j["dynamo_divisions"] = war.dynamo_divisions;
    j["dynamo_equipment_lost"] = std::round(war.dynamo_equipment_lost * 100) / 100;
    j["landing_active"] = war.landing_active;
    j["landing_supply_days"] = std::round(war.landing_supply * 10) / 10;
    j["landing_interdiction"] = std::round(war.landing_interdiction * 100) / 100;
    j["landing_factor"] = std::round(landing_factor(w) * 100) / 100;
    j["war_weariness"] = std::round(w.stat("war_weariness", g.wear.start) * 10) / 10;
    j["weariness_delta_today"] = std::round(w.stat("ww_delta_today", 0) * 100) / 100;
    j["weariness_top_cause"] = wear_cause_zh(static_cast<int>(std::lround(w.stat("ww_cause", 0))));
    j["weariness_outcome"] = outcome_zh(static_cast<int>(std::lround(w.stat("ww_outcome", 0))));
    Json lines = Json::arr();
    for (const auto& line : war.supply_lines) {
        Json o = Json::obj();
        o["theater"] = line.theater;
        o["stock_days"] = std::round(line.stock * 10) / 10;
        o["status"] = line.status >= 1.0 ? "open" : line.status >= 0.5 ? "threatened" : "cut";
        o["interdiction"] = std::round(line.interdiction * 100) / 100;
        o["cut_days"] = line.cut_days;
        lines.push(std::move(o));
    }
    j["supply_lines"] = std::move(lines);
    return j;
}

}  // namespace dh
