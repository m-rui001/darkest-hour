// mind.cpp — 心理引擎。算法与 docs/02_心理医学模型.md §3–§5 一一对应。
#include "mind.hpp"

#include <cstdio>
#include <cstdlib>

namespace dh {

namespace {

const double kSleepNeed = 7.5;

double lognormal_median(Rng& rng, double median, double sigma = 0.35) {
    return std::exp(std::log(median) + sigma * rng.normal());
}

int episode_floor(const std::string& kind) {
    // 下限保证发作能达到 DSM 时长阈值（含先兆期）
    if (kind == "mania") return 12;
    if (kind == "hypomania") return 8;
    return 24;
}

double resilience(const Mind& m, const DayInputs& in) {
    return clampd(0.4 * m.meaning + 0.3 * in.support + 0.3 * m.regularity, 0, 1);
}

void start_episode(World& w, const std::string& kind) {
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    e.active = kind;
    e.days = 0;
    double k = 1.0 + 0.30 * m.kindling;   // 敏化：病程延长
    // 1940 年代（无锂盐）治疗环境下的中位病程；Solomon 2010 的未治疗中位数为上限
    if (kind == "mania") e.planned = (int)std::lround(lognormal_median(w.rng, 28.0, 0.25) * k);
    else if (kind == "hypomania") e.planned = (int)std::lround(lognormal_median(w.rng, 14.0, 0.25) * k);
    else e.planned = (int)std::lround(lognormal_median(w.rng, 45.0, 0.25) * k);
    e.planned = std::max(episode_floor(kind), e.planned);
    e.onsets.push_back(w.day);
    if (kind == "depression") e.last_dep_start = w.day; else e.last_mania_start = w.day;
    // 快速循环：滚动 12 个月 ≥4 次发作
    int recent = 0;
    for (int d : e.onsets)
        if (w.day - d <= 365) ++recent;
    e.rapid = recent >= 4;
}

void end_episode(World& w) {
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    if (e.active == "depression") e.last_dep_end = w.day; else e.last_mania_end = w.day;
    m.kindling = clampd(m.kindling + 0.015 + 0.0008 * e.days, 0, 1);
    e.active = "none";
    e.recovery_days = 14;
    e.days = 0;
}

double management_score(const World& w, const DayInputs& in) {
    const Mind& m = w.mind;
    double s = 0;
    s += 0.30 * m.regularity;
    s += 0.20 * in.rest;
    s += 0.15 * in.support;
    s += 0.15 * m.meds.therapy;
    if (m.ep.active == "mania" || m.ep.active == "hypomania") s += 0.25 * m.meds.barbiturate;
    else s += 0.10 * (1.0 - m.meds.barbiturate);
    return clampd(s, 0, 1);
}

}  // namespace

bool MindEngine::in_episode(const World& w) {
    const std::string& l = w.mind.ep.label;
    return l == "mania" || l == "hypomania" || l == "depression" || l == "mixed" || l == "psychotic";
}

const char* MindEngine::warning_zh(const std::string& id) {
    if (id == "sleep_short") return "睡眠减少";
    if (id == "sleep_debt") return "睡眠债累积";
    if (id == "pressured_speech") return "言语迫促";
    if (id == "grandiosity") return "夸大";
    if (id == "distractibility") return "注意分散";
    if (id == "racing_thoughts") return "思维奔逸";
    if (id == "agitation") return "激越";
    if (id == "anhedonia") return "快感缺失";
    if (id == "fatigue") return "疲乏";
    if (id == "indecision") return "决断困难";
    if (id == "guilt") return "自责";
    if (id == "early_waking") return "早醒";
    if (id == "loss_of_interest") return "兴趣丧失";
    return "其他先兆";
}

std::string MindEngine::mood_lens(const World& w) {
    const std::string& l = w.mind.ep.label;
    if (l == "mania" || l == "hypomania" || l == "prodrome_mania") return "mania";
    if (l == "psychotic") return w.mind.valence > 0 ? "mania" : "mixed";
    if (l == "depression" || l == "prodrome_depression") return "depressive";
    if (l == "mixed") return "mixed";
    return "euthymia";
}

// ======================= 六维意义来源：基线、均值回归、30 天账本 =======================
namespace {

const int kAxes = MindEngine::kMeaningAxes;
const char* const kAxisId[6] = {"destiny", "duty", "family", "civilization", "art", "friendship"};
// 1940-05-10 上台时的基线（丘吉尔史实：自认"命运之人"、把战时首相当职责；爱画画但没空）
const double kBase[6] = {0.65, 0.70, 0.55, 0.50, 0.35, 0.45};
// 允许偏离基线的带宽：六轴都被压在 25–90 之间，越界部分按 kSoft 压缩
const double kUp[6] = {0.25, 0.15, 0.35, 0.40, 0.55, 0.45};
const double kDown[6] = {0.40, 0.45, 0.30, 0.25, 0.10, 0.20};
// 事件增益：剧本里的 += 0.0x 是"一个事件"的量级，不是"每天"的量级。
// 命运/责任/信念的事件密度高，压低增益免得贴顶；家庭/艺术/友谊事件稀少，放大增益让它们也看得见起伏。
const double kGain[6] = {0.35, 0.30, 1.80, 0.45, 3.00, 3.00};
const double kRevert = 0.01;    // 每天向基线回归 1%
const double kSoft = 0.15;      // 越界压缩系数
const double kEventCap = 0.20;  // 单日原始事件量上限
const double kDailyCap = 0.12;  // 增益之后单日变化上限：再大的事件也不会一天跳十几分

struct MeaningLedger {
    bool primed = false;
    int last_day = -9999;
    double prev[6] = {};
    double ring[6][30] = {};    // 每天一个净值变化，按 day % 30 落槽
    int ring_day[30] = {};
    std::string reason[6];      // 最近一次明显变化的归因（当天日记末句）
    int reason_day[6] = {};
};

MeaningLedger& ledger() {
    static MeaningLedger L;
    return L;
}

// 当天日记里挑一句归因：跳过日终的"没人批 / 压了几天 / 没有回"这类逾期通知
const char* const kSkip[] = {"压了", "没人批", "没有回", "没有批", "逾期", "还在盒子里", "红盒子"};
std::string pick_reason(const std::vector<std::string>& lines) {
    for (size_t i = lines.size(); i-- > 0;) {
        bool skip = false;
        for (const char* k : kSkip) if (lines[i].find(k) != std::string::npos) { skip = true; break; }
        if (!skip) return lines[i];
    }
    return lines.back();
}

}  // namespace

const char* MindEngine::meaning_axis_id(int axis) {
    if (axis < 0 || axis >= kAxes) return "";
    return kAxisId[axis];
}

double MindEngine::meaning_base(int axis) {
    if (axis < 0 || axis >= kAxes) return 0.5;
    return kBase[axis];
}

double MindEngine::meaning_delta(const World& w, int axis) {
    if (axis < 0 || axis >= kAxes) return 0;
    const MeaningLedger& L = ledger();
    double sum = 0;
    for (int s = 0; s < 30; ++s)
        if (L.ring_day[s] != 0 && w.day - L.ring_day[s] < 30 && w.day >= L.ring_day[s]) sum += L.ring[axis][s];
    return sum;
}

std::string MindEngine::meaning_reason(const World& w, int axis, int* day) {
    if (day) *day = -1;
    if (axis < 0 || axis >= kAxes) return "";
    const MeaningLedger& L = ledger();
    if (L.reason_day[axis] == 0 || w.day < L.reason_day[axis] || w.day - L.reason_day[axis] > 30) return "";
    if (day) *day = L.reason_day[axis];
    return L.reason[axis];
}

void MindEngine::meaning_daily(World& w) {
    MeaningLedger& L = ledger();
    MeaningSources& s = w.mind.sources;
    double* cur[6] = {&s.destiny, &s.duty, &s.family, &s.civilization, &s.art, &s.friendship};
    if (!L.primed || w.day <= L.last_day) {
        // 首次 / 读档 / 时间回退：清账，从当前值重新起算
        L = MeaningLedger();
        for (int i = 0; i < kAxes; ++i) L.prev[i] = clampd(*cur[i], 0, 1);
        L.primed = true;
        L.last_day = w.day;
        return;
    }
    const bool consecutive = (w.day == L.last_day + 1);
    const int slot = ((w.day % 30) + 30) % 30;
    for (int i = 0; i < kAxes; ++i) {
        const double now = clampd(*cur[i], 0, 1);
        if (!consecutive) { L.prev[i] = now; continue; }   // 剧本内时间跳跃（序章）：不记变化
        const double event = clampd(clampd(now - L.prev[i], -kEventCap, kEventCap) * kGain[i], -kDailyCap, kDailyCap);
        double off = (L.prev[i] - kBase[i]) + event;
        if (off > kUp[i]) off = kUp[i] + (off - kUp[i]) * kSoft;
        if (off < -kDown[i]) off = -kDown[i] + (off + kDown[i]) * kSoft;
        off += (0.0 - off) * kRevert;                      // 向基线回归
        const double v = clampd(kBase[i] + off, 0.05, 0.95);
        if (std::fabs(event) >= 0.004 && !w.diary_today.empty()) {
            // 归因：取当天的日记行；优先挑"我做了某事"的那句，跳过日终的逾期/未批通知
            const std::string& pick = pick_reason(w.diary_today);
            L.reason[i] = utf8_prefix(pick, 60);
            L.reason_day[i] = w.day;
        }
        L.ring[i][slot] = v - L.prev[i];
        L.prev[i] = v;
        *cur[i] = v;
    }
    if (consecutive) L.ring_day[slot] = w.day;
    L.last_day = w.day;
    // 校准用：DH_MEANING_TRACE=1 时每 30 天打印一次六轴
    if (std::getenv("DH_MEANING_TRACE") && (w.day % 30 == 0 || !consecutive)) {
        std::printf("  [meaning] %s  命运 %.2f  责任 %.2f  家庭 %.2f  信念 %.2f  艺术 %.2f  友谊 %.2f\n",
                    date_str(w.day).c_str(), s.destiny, s.duty, s.family, s.civilization, s.art, s.friendship);
    }
}

void MindEngine::step_day(World& w, const DayInputs& in) {
    meaning_daily(w);
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    const int today = w.day;

    // ---- 1) 睡眠（双过程模型的稳态部分）----
    double actual = in.sleep_hours * in.sleep_quality + in.nap_hours * 0.6;
    double deficit = kSleepNeed - actual;
    if (deficit > 0 && m.sleep_debt > 8) deficit *= 0.3;   // 长期睡眠限制的适应
    if (deficit > 0 && m.is_elevated()) deficit *= 1.25;
    m.sleep_debt = clampd(m.sleep_debt + deficit, -2.0, 10.0);
    bool short_sleep = in.sleep_hours < 5.0;
    bool very_short = in.sleep_hours < 3.0;
    bool good_sleep = in.sleep_hours >= 7.0 && in.sleep_quality >= 0.7;

    // ---- 2) 规律度（社会节律）----
    m.regularity = lerpd(m.regularity, clampd(in.routine_regularity, 0, 1), 0.25);

    // ---- 3) 应激 → 异态负荷 ----
    const double vol = w.is_hard() ? 1.45 : 1.0;
    double buffer = 1.0 - 0.35 * in.control - 0.25 * m.meaning - 0.25 * in.support;
    double eff = in.stress * clampd(buffer, 0.25, 1.0) * m.reactivity;
    m.allostatic = clampd(m.allostatic + eff * vol / 100.0 * 0.030 - (0.0015 + 0.0010 * m.regularity + 0.0008 * in.rest), 0, 1);

    // ---- 4) 发作风险（每日风险率）----
    // 正性余温：胜利与转机会累积，冲高躁狂风险
    m.euphoria = clampd(m.euphoria * 0.85 + in.positive * (w.is_hard() ? 1.25 : 1.0) / 30.0, 0, 1);

    bool in_ep = e.active != "none";
    bool recent_dep = today - e.last_dep_start < 30;
    bool post_mania = today - e.last_mania_end < 14;
    // 纪念日反应：玛丽戈德忌日（8 月 17 日）。若此前从未发作过，这一天黑狗第一次登门。
    {
        int yy = 0, mo = 1, dd = 1;
        from_days(today, yy, mo, dd);
        (void)yy;
        if (mo == 8 && dd == 17 && e.onsets.empty() && e.active == "none") {
            start_episode(w, "depression");
            w.toast("八月十七日。玛丽戈德已经走了十九年。");
            in_ep = true;
        }
    }
    if (!in_ep) {
        // 正性事件也抬高躁狂风险：胜利与转机会让一个易感的人冲过头
        double z_man = -8.3 + (w.is_hard() ? 0.55 : 0.0) + 2.0 * (m.activation - 0.5) + 1.0 * (short_sleep ? 1.0 : 0.0) + 1.0 * (1 - m.regularity)
                       + 1.2 * m.allostatic + 1.8 * m.kindling + 1.2 * m.meds.amphetamine + (in.spring_summer ? 0.4 : 0.0)
                       + (recent_dep ? 1.2 : 0.0) - 0.8 * m.meds.barbiturate - 1.0 * m.meds.therapy
                       + 4.0 * m.euphoria;
        double z_dep = -7.0 + (w.is_hard() ? 0.55 : 0.0) + 1.5 * (0.5 - m.activation) + 1.8 * m.allostatic + 2.0 * in.loss + 1.0 * (1 - m.regularity)
                       + 1.6 * m.kindling + (in.autumn_winter ? 0.4 : 0.0) + (post_mania ? 1.5 : 0.0)
                       + 0.8 * in.alcohol + 0.6 * m.meds.barbiturate - 1.0 * m.meaning - 0.8 * in.support;
        double p_man = sigmoid(z_man);
        double p_hypo = std::max(0.0, sigmoid(z_man + 1.3) - p_man);
        double p_dep = sigmoid(z_dep);
        double r = w.rng.uniform();
        if (r < p_man) start_episode(w, "mania");
        else if (r < p_man + p_hypo) start_episode(w, "hypomania");
        else if (r < p_man + p_hypo + p_dep) start_episode(w, "depression");
        in_ep = e.active != "none";
    } else {
        e.days++;
        double mgmt = management_score(w, in);
        int floor_days = episode_floor(e.active);
        if (e.days > std::max((double)floor_days, e.planned * (1.0 - 0.35 * mgmt))) end_episode(w);
    }
    if (e.recovery_days > 0 && e.active == "none") --e.recovery_days;

    // 稳定期敏化缓慢回落
    if (e.active == "none" && e.recovery_days == 0) m.kindling = clampd(m.kindling - 0.0003, 0, 1);

    // ---- 5) 情绪动力学 ----
    double res = resilience(m, in);   // 心理韧性：意义 + 支持 + 规律
    double tgtV, tgtA, rate;
    if (e.active == "mania") { tgtV = 0.55 + 0.30 * (1 - res); tgtA = 0.85; rate = 0.25; }
    else if (e.active == "hypomania") { tgtV = 0.42 + 0.12 * (1 - res); tgtA = 0.70; rate = 0.22; }
    else if (e.active == "depression") { tgtV = -0.45 - 0.35 * (1 - res); tgtA = 0.30; rate = 0.08; }
    else if (e.recovery_days > 0) { tgtV = 0.0; tgtA = 0.50; rate = 0.10; }
    else { tgtV = 0.10 * m.meaning; tgtA = 0.55; rate = 0.12; }

    const double move_rate = rate * (w.is_hard() ? 1.25 : 1.0);
    double dV = (tgtV - m.valence) * move_rate;
    double dA = (tgtA - m.activation) * move_rate;
    if (m.sleep_debt > 3) dV -= 0.005 * vol * std::min(7.0, m.sleep_debt - 3);
    if (very_short) { dV += 0.08 * vol; dA += 0.10 * vol; }          // 睡眠剥夺的急性欣快
    dV -= 0.0012 * eff * vol;
    dV += in.positive * 0.004 * vol * (1.0 - 0.6 * m.anhedonia);  // 抑郁时正性事件失效
    if (m.meds.barbiturate > 0) { dV -= 0.03 * m.meds.barbiturate; dA -= 0.15 * m.meds.barbiturate; }
    if (m.meds.amphetamine > 0) { dV += 0.06 * m.meds.amphetamine; dA += 0.12 * m.meds.amphetamine; }
    if (in.alcohol > 0) dV += 0.03 * std::min(1.0, in.alcohol);
    dV += 0.02 * (m.regularity - 0.5);
    dV += in.creative * 0.012 * (1.0 - 0.5 * m.anhedonia);
    dV += w.rng.normal() * 0.015 * vol;
    dA += w.rng.normal() * 0.010 * vol;
    m.valence = clampd(m.valence + dV, -1, 1);
    m.activation = clampd(m.activation + dA, 0, 1);

    // 药物代谢
    m.meds.barbiturate = std::max(0.0, m.meds.barbiturate - 0.35);
    m.meds.amphetamine = std::max(0.0, m.meds.amphetamine - 0.40);
    if (in.alcohol > 0) w.body.alcohol = clampd(w.body.alcohol + 0.12 * in.alcohol, 0, 1);
    else w.body.alcohol = std::max(0.0, w.body.alcohol - 0.20);

    classify(w);
    update_derived(w, in);

    // 图表
    ChartPoint cp;
    cp.d = date_str(w.day);
    cp.v = m.valence;
    cp.a = m.activation;
    cp.ep = e.label;
    w.chart.push_back(cp);
    if (w.chart.size() > 400) w.chart.erase(w.chart.begin());
}

void MindEngine::classify(World& w) {
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    bool mania_now = m.valence >= 0.6 && m.activation >= 0.7;
    bool hypo_now = m.valence >= 0.4 && m.activation >= 0.6;
    bool dep_now = m.valence <= -0.5 && m.activation <= 0.4;
    bool mixed_now = m.valence <= -0.5 && m.activation >= 0.6;
    bool severe = (m.valence >= 0.85) || (m.valence <= -0.90);
    e.mania_streak = mania_now ? e.mania_streak + 1 : 0;
    e.hypo_streak = hypo_now ? e.hypo_streak + 1 : 0;
    e.dep_streak = dep_now ? e.dep_streak + 1 : 0;
    e.mixed_streak = mixed_now ? e.mixed_streak + 1 : 0;
    e.psych_streak = severe ? e.psych_streak + 1 : 0;

    // DSM-5-TR / ICD-11 时长阈值：躁狂 7 天、轻躁狂 4 天、重性抑郁 2 周、混合特征 7 天
    std::string lab = "euthymia";
    if (e.psych_streak >= 2) lab = "psychotic";   // 重症伴精神病性症状：不限时长
    else if (e.mania_streak >= 7) lab = "mania";
    else if (e.hypo_streak >= 4) lab = "hypomania";
    else if (e.dep_streak >= 14) lab = "depression";
    else if (e.mixed_streak >= 7) lab = "mixed";
    else if (e.recovery_days > 0) lab = "recovery";
    else if (e.active == "mania" || e.active == "hypomania") lab = "prodrome_mania";
    else if (e.active == "depression") lab = "prodrome_depression";

    e.mixed = (lab == "mixed") || (lab == "depression" && m.activation >= 0.6);
    e.psychosis = (lab == "psychotic");
    e.label_days = (lab == e.label) ? e.label_days + 1 : 1;
    e.label = lab;
    e.zh = episode_zh(lab);

    double sev = 0;
    if (lab == "mania" || lab == "psychotic") sev = clampd((m.valence - 0.6) / 0.35, 0.3, 1);
    else if (lab == "hypomania") sev = clampd((m.valence - 0.4) / 0.6, 0.15, 0.6);
    else if (lab == "depression") sev = clampd((-0.5 - m.valence) / 0.45, 0.3, 1);
    else if (lab == "mixed") sev = 0.75;
    else if (lab == "prodrome_mania" || lab == "prodrome_depression") sev = 0.25;
    else if (lab == "recovery") sev = 0.2;
    e.severity = sev;
    e.prodrome = (lab == "prodrome_mania" || lab == "prodrome_depression") ? 0.6 : 0.0;

    int recent = 0;
    for (int d : e.onsets)
        if (w.day - d <= 365) ++recent;
    e.rapid = recent >= 4;
}

void MindEngine::update_derived(World& w, const DayInputs& in) {
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    const std::string& lab = e.label;
    bool dep = lab == "depression" || lab == "mixed" || lab == "prodrome_depression";
    bool man = lab == "mania" || lab == "hypomania" || lab == "prodrome_mania" || (lab == "psychotic" && m.valence > 0);
    bool short_sleep = in.sleep_hours < 5.0;
    bool good_sleep = in.sleep_hours >= 7.0 && in.sleep_quality >= 0.7;

    m.anhedonia = lerpd(m.anhedonia, dep ? 0.8 : 0.0, 0.3);
    m.grandiosity = lerpd(m.grandiosity, lab == "mania" ? 0.8 : (lab == "hypomania" ? 0.35 : (lab == "prodrome_mania" ? 0.2 : 0.0)), 0.3);
    m.insight = lerpd(m.insight, lab == "mania" ? 0.2 : (lab == "hypomania" ? 0.5 : (lab == "psychotic" ? 0.1 : (dep ? 0.7 : 0.9))), 0.2);
    m.impulsivity = lerpd(m.impulsivity, lab == "mania" ? 0.85 : (lab == "mixed" ? 0.75 : (lab == "hypomania" ? 0.5 : 0.25)), 0.3);

    m.cognition = clampd(m.cognition - 0.0012 * m.allostatic - (e.active != "none" ? 0.0015 : 0.0)
                         + (good_sleep && m.regularity > 0.6 ? 0.0012 : 0.0), 0.2, 1.0);

    double wb = 0.75 - 0.4 * m.allostatic - 0.3 * (dep ? 1.0 : 0.0) * (0.5 + 0.5 * e.severity)
                + 0.2 * in.rest + 0.15 * in.support - (m.sleep_debt > 3 ? 0.2 : 0.0);
    m.willpower = lerpd(m.willpower, clampd(wb, 0.05, 1.0), 0.2);

    m.meaning = lerpd(m.meaning, clampd(m.sources.mean(), 0, 1), 0.1);

    double dep_sev = dep ? e.severity : 0.0;
    double hypo_bonus = (lab == "hypomania" || lab == "prodrome_mania") ? 1.0 : (lab == "mania" ? 0.5 : 0.0);
    m.slots = (int)clampd(std::round(4 * m.cognition * m.willpower * (1 - 0.6 * dep_sev) + 2 * hypo_bonus), 0, 8);
    m.slots_max = (int)clampd(std::round(4 * m.cognition * 0.8 + 2), 4, 8);

    m.reactivity = clampd(1.0 + 0.5 * (short_sleep ? 1.0 : 0.0) + 0.4 * (e.active != "none" ? 1.0 : 0.0) - 0.2 * m.regularity, 0.6, 2.2);

    // 预警症状
    std::vector<std::string> ws;
    if (short_sleep) ws.push_back("sleep_short");
    if (m.sleep_debt > 3) ws.push_back("sleep_debt");
    if (man) { ws.push_back("pressured_speech"); ws.push_back("racing_thoughts"); ws.push_back("distractibility"); }
    if (m.grandiosity > 0.3) ws.push_back("grandiosity");
    if (lab == "mixed" || (dep && m.activation > 0.5)) ws.push_back("agitation");
    if (dep) { ws.push_back("anhedonia"); ws.push_back("fatigue"); ws.push_back("indecision"); ws.push_back("early_waking"); ws.push_back("loss_of_interest"); }
    if (dep && e.severity > 0.6) ws.push_back("guilt");
    m.warning_signs = ws;
}

void MindEngine::prescribe(World& w, const std::string& drug, int dose) {
    Mind& m = w.mind;
    if (drug == "barbiturate") {
        double prev = m.meds.barbiturate;
        m.meds.barbiturate = dose <= 0 ? 0.0 : (dose == 1 ? 0.35 : 0.60);
        if (dose > 0) {
            m.cognition = clampd(m.cognition - 0.004 * dose, 0.2, 1);
            w.body.liver = clampd(w.body.liver - 0.001 * dose, 0, 1);
            if (prev > 0 && m.ep.active != "mania" && m.ep.active != "hypomania") m.valence = clampd(m.valence - 0.02 * dose, -1, 1);
            w.toast("莫兰医生：巴比妥（红丸）" + std::string(dose == 1 ? "小剂量" : "大剂量") + "。");
        } else {
            w.toast("停用巴比妥。");
        }
    } else if (drug == "amphetamine") {
        double prev = m.meds.amphetamine;
        m.meds.amphetamine = dose <= 0 ? 0.0 : (dose == 1 ? 0.30 : 0.55);
        if (dose > 0) {
            w.toast("莫兰医生：苯丙胺" + std::string(dose == 1 ? "小剂量" : "大剂量") + "。你觉得自己像换了个人。");
        } else {
            if (prev > 0) m.valence = clampd(m.valence - 0.04, -1, 1);   // 停药反跳
            w.toast("停用苯丙胺。");
        }
    }
}

void MindEngine::doctor(World& w, const std::string& action) {
    Mind& m = w.mind;
    EpisodeState& e = m.ep;
    if (action == "ect") {
        m.cognition = clampd(m.cognition - 0.03, 0.2, 1);
        m.willpower = clampd(m.willpower - 0.10, 0.05, 1);
        w.add_stat("political_capital", -3);
        e.planned = std::min(e.planned, std::max(5, static_cast<int>(e.planned * 0.6)));
        m.valence = clampd(m.valence + 0.15, -1, 1);
        if (e.active == "depression" && e.days >= e.planned) {
            end_episode(w);
            e.dep_streak = e.mixed_streak = e.psych_streak = 0;
            classify(w);
        }
        w.toast("电休克治疗。醒来时你记不起昨天的事。");
    } else if (action == "insulin") {
        w.body.health = clampd(w.body.health - 0.03, 0, 1);
        w.add_stat("political_capital", -1);
        e.planned = std::min(e.planned, std::max(5, static_cast<int>(e.planned * 0.8)));
        m.valence = clampd(m.valence + 0.06, -1, 1);
        w.toast("胰岛素昏迷疗法。");
    } else if (action == "rest") {
        if (e.active != "none") e.planned = std::max(5, (int)(e.planned * 0.85));
        m.regularity = clampd(m.regularity + 0.10, 0, 1);
        m.reactivity = clampd(m.reactivity * 0.9, 0.6, 2.2);
        m.day_stress = std::max(0.0, m.day_stress - (m.is_low() ? 5.6 : 4.0));
        w.toast("莫兰医生要求你卧床休息。");
    } else if (action == "therapy") {
        m.meds.therapy = clampd(m.meds.therapy + 0.2, 0, 1);
        m.insight = clampd(m.insight + 0.05, 0, 1);
        m.sources.art = clampd(m.sources.art + 0.02, 0, 1);
        m.day_stress = std::max(0.0, m.day_stress - (m.is_low() ? 4.2 : 3.0));
        w.toast("心理治疗。");
    }
}

// ---------------- 应对机制（每天一次） ----------------
// 短期收益与长期代价的取舍。发病期可用；安全模式隐藏"喝酒"。
bool MindEngine::coping(World& w, const std::string& kind, std::string* err) {
    Mind& m = w.mind;
    if (m.coping_day == w.day) { if (err) *err = "今天已经用过一次应对机制了"; return false; }
    auto up = [&](double& x, double d, double lo, double hi) { x = clampd(x + d, lo, hi); };
    std::string toast, diary;
    if (kind == "paint") {
        up(m.valence, 0.06, -1, 1); up(m.day_stress, -4, 0, 1000); up(m.sources.art, 0.01, 0, 1); up(m.activation, -0.03, 0, 1);
        w.add_stat("political_capital", -0.25);   // 画画占掉的是办公时间：代价是半小时的权威，跟资本无关
        toast = "你画了一个小时。湖画到一半。"; diary = "画了一个小时。";
    } else if (kind == "walk") {
        up(m.valence, 0.04, -1, 1); up(m.day_stress, -3, 0, 1000); up(m.regularity, 0.01, 0, 1); up(m.sleep_debt, -0.3, -2, 24);
        toast = "你在花园里走了一圈。"; diary = "花园里走了一圈。";
    } else if (kind == "letter") {
        up(m.valence, 0.05, -1, 1); up(m.sources.family, 0.01, 0, 1);
        if (Person* p = w.person("clementine")) { p->intimacy = clampd(p->intimacy + 1, 0, 100); p->trust = clampd(p->trust + 0.5, 0, 100); }
        toast = "你给克莱门汀写了一封短信。"; diary = "给克莱门汀写了信。";
    } else if (kind == "talk") {
        up(m.valence, 0.03, -1, 1); up(m.day_stress, -3, 0, 1000); up(m.insight, 0.02, 0, 1);
        if (Person* p = w.person("colville")) p->intimacy = clampd(p->intimacy + 1, 0, 100);
        toast = "你把柯尔维尔叫进来，说了半小时。"; diary = "和柯尔维尔谈了半小时。";
    } else if (kind == "drink") {
        if (w.safe_mode) { if (err) *err = "安全模式下没有这个选项"; return false; }
        up(m.valence, 0.07, -1, 1); up(m.day_stress, -6, 0, 1000);
        up(w.body.alcohol, 0.08, 0, 1); up(w.body.day_alcohol, 0.08, 0, 1);   // 睡眠质量的惩罚由 build_day_inputs 按酒精量折算
        toast = "你喝了一杯。"; diary = "喝了一杯。";
    } else if (kind == "work") {
        up(m.day_stress, 5, 0, 1000); up(m.sleep_debt, 1.0, -2, 24); up(m.activation, 0.04, 0, 1);
        w.add_stat("political_capital", 1);
        toast = "你把自己埋进文件里。"; diary = "埋首工作。";
    } else if (kind == "cold") {
        up(m.activation, -0.08, 0, 1); up(m.valence, -0.01, -1, 1);
        toast = "冷水浴。你打了个哆嗦。"; diary = "洗了个冷水澡。";
    } else if (kind == "nap") {
        up(m.sleep_debt, -1.5, -2, 24); up(m.activation, -0.03, 0, 1); up(w.body.energy, 0.03, 0, 1);
        toast = "你在扶手椅上睡着了二十分钟。"; diary = "午睡二十分钟。";
    } else {
        if (err) *err = "没有这种应对方式";
        return false;
    }
    m.coping_day = w.day;
    w.toast(toast);
    w.diary_add(diary);
    return true;
}

}  // namespace dh
