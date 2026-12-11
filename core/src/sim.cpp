// sim.cpp — 一天循环与状态快照
#include "sim.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <string>

namespace dh {

// ======================= 时段窗口与档位词 =======================
// 一天四段：晨 08:00 / 昼 13:00 / 暮 19:00 / 夜 23:30。有些事只有白天才办得成，有些事只能留到晚上。
// 窗口是位掩码（1 晨、2 昼、4 暮、8 夜，15 = 随时）。查不到的行动一律「随时」——红盒子、提案、
// 写信这类事不该被钟点卡住。
namespace {

struct WindowDef {
    const char* id;
    int mask;
};

const WindowDef kWindows[] = {
    // 人物互动
    {"dine", PH_MORNING | PH_EVENING},
    {"confide", PH_EVENING | PH_NIGHT},
    {"chartwell_time", PH_DAY | PH_EVENING},
    {"summon", PH_MORNING | PH_DAY},
    {"dinner", PH_EVENING},
    // 首相亲决
    {"defiant", PH_DAY},
    {"warmth", PH_EVENING},
    {"america", PH_EVENING},
    {"mockery", PH_DAY | PH_EVENING},
    {"east_end", PH_DAY | PH_EVENING},
    {"fighter_cmd", PH_MORNING | PH_DAY},
    {"shipyard", PH_MORNING | PH_DAY},
    {"home_guard", PH_DAY},
    {"decoy_convoy", PH_EVENING | PH_NIGHT},
    {"fake_landing", PH_EVENING | PH_NIGHT},
    {"double_cross", PH_MORNING | PH_DAY},
    // 奇谋（深夜直扑柏林只留给通宵的人）
    {"norway_raid", PH_EVENING | PH_NIGHT},
    {"balkans_flank", PH_EVENING | PH_NIGHT},
    {"berlin_night_raid", PH_NIGHT},
    {"habakkuk_carrier", PH_DAY},
    // 阁员行动
    {"appease_labour", PH_MORNING | PH_DAY},
    {"calm_the_backbenches", PH_DAY | PH_EVENING},
    {"inspect_the_front", PH_DAY},
    {"tighten_censorship", PH_MORNING | PH_DAY},
    {"civil_defence_drill", PH_DAY | PH_EVENING},
    {"reorganise_the_staff", PH_MORNING},
    {"convoy_review", PH_MORNING | PH_DAY},
    {"air_defence_review", PH_MORNING | PH_DAY},
    // 外交（直接发起；经外相递的呈文与提案落地不受钟点限制）
    {"usa_convoys", PH_EVENING},
    {"usa_lend", PH_EVENING},
    {"usa_tech", PH_EVENING},
    {"ussr_convoy", PH_DAY | PH_EVENING},
    {"ussr_front", PH_DAY | PH_EVENING},
    {"dom_consult", PH_DAY},
    {"india_reform", PH_MORNING},
    {"spain_pressure", PH_DAY | PH_EVENING},
    {"turkey_pressure", PH_DAY | PH_EVENING},
    {"france_appeal", PH_MORNING | PH_DAY},
    // 治疗
    {"rest", PH_EVENING | PH_NIGHT},
    {"therapy", PH_DAY | PH_EVENING},
    {"insulin", PH_MORNING | PH_DAY},
    {"ect", PH_MORNING | PH_DAY},
    // 竞选
    {"broadcast", PH_EVENING},
    {"tour", PH_DAY},
    // 情报与国策
    {"verify", PH_MORNING | PH_DAY},
    {"ultra", PH_MORNING | PH_DAY},
    {"fund", PH_MORNING | PH_DAY},
    {"spy", PH_MORNING | PH_DAY},
    {"start_focus", PH_MORNING | PH_DAY},
};

}  // namespace

int action_window(const std::string& id) {
    for (const auto& x : kWindows)
        if (id == x.id) return x.mask;
    return PH_ANY;
}

std::string window_zh(int mask) {
    if (mask >= PH_ANY) return "随时";
    std::string out;
    for (int p = 0; p < 4; ++p)
        if (mask & (1 << p)) {
            if (!out.empty()) out += "·";
            out += phase_zh(p);
        }
    return out.empty() ? "随时" : out;
}

std::string window_block(const World& w, const std::string& id, const std::string& label) {
    const int mask = action_window(id);
    if (mask >= PH_ANY || (mask & (1 << (w.phase & 3)))) return {};
    return "现在不是时候：" + label + "只能在 " + window_zh(mask);
}

// 情报只给档位：玩家看到的是「可信度 高」，不是 72%。
int confidence_band(double v) { return v >= 0.70 ? 2 : v >= 0.50 ? 1 : 0; }
std::string confidence_word(double v) { static const char* w[] = {"低", "中", "高"}; return w[confidence_band(v)]; }
int leak_band(double v) { return v >= 0.80 ? 3 : v >= 0.50 ? 2 : v >= 0.25 ? 1 : 0; }
int steps_of(double v) { return std::clamp((int)std::lround(v * 5.0), 0, 5); }

namespace {

struct Treatment {
    const char* id;
    const char* label;
    int min_hours;
    bool all_phase_hours;
    int cooldown;
    int MindMeds::* count;
    int MindMeds::* last_day;
    const char* medical_reason;
    const char* effect_note;
};

constexpr Treatment kTreatments[] = {
    {"rest", "卧床休养", 1, false, 1, &MindMeds::rest_sessions, &MindMeds::last_rest_day,
     "你现在精力尚可，莫兰认为不必停工卧床", "缓解压力，改善作息规律，缩短发作病程"},
    {"therapy", "心理疏导", 2, false, 5, &MindMeds::therapy_sessions, &MindMeds::last_therapy_day,
     "当前心境平稳，不必专程安排心理会谈", "缓解压力，提升自知力，巩固治疗关系"},
    {"insulin", "胰岛素昏迷疗法", 2, true, 14, &MindMeds::insulin, &MindMeds::last_insulin_day,
     "胰岛素休克风险极高，仅限中重度发作期由莫兰医生批准实施", "缩短发作、改善心境，但会损害健康并消耗政治资本"},
    {"ect", "电休克治疗", 2, true, 21, &MindMeds::ect, &MindMeds::last_ect_day,
     "电休克是最后手段，仅限重度抑郁或精神病性发作时实施", "强力缩短发作，但会损伤短期记忆并消耗政治资本"},
};

int treatment_cooldown(const World& world, const Treatment& treatment) {
    const int last_day = world.mind.meds.*treatment.last_day;
    return last_day == -999 ? 0 : std::max(0, treatment.cooldown - (world.day - last_day));
}

int treatment_hours(const World& world, const Treatment& treatment) {
    return treatment.all_phase_hours ? world.hours_left : treatment.min_hours;
}

bool treatment_indicated(const World& world, const Treatment& treatment) {
    const Mind& mind = world.mind;
    const EpisodeState& episode = mind.ep;
    const bool active = episode.active != "none";
    if (treatment.count == &MindMeds::rest_sessions)
        return mind.day_stress >= 35 || mind.sleep_debt >= 2.5 || world.body.energy <= 0.78 || active;
    if (treatment.count == &MindMeds::therapy_sessions)
        return !mind.warning_signs.empty() || active || episode.recovery_days > 0 || mind.day_stress >= 45 || mind.sleep_debt >= 3.5;
    if (!active) return false;
    const bool psychotic = episode.active == "psychotic" || episode.label == "psychotic";
    const bool mixed = episode.active == "mixed" || episode.label == "mixed";
    const bool depression = episode.active == "depression" && !mixed;
    if (treatment.count == &MindMeds::insulin)
        return (depression || mixed || psychotic) && (episode.severity >= 0.35 || episode.days >= 5);
    return ((depression || psychotic) && episode.severity >= 0.55) || (depression && episode.days >= 10);
}

std::string treatment_reason(const World& world, const Treatment& treatment) {
    const int days = treatment_cooldown(world, treatment);
    if (days > 0) return std::string(treatment.label) + "仍在冷却，需再等 " + std::to_string(days) + " 天";
    if (!treatment_indicated(world, treatment)) return treatment.medical_reason;
    if (const std::string off = window_block(world, treatment.id, treatment.label); !off.empty()) return off;
    if (world.hours_left < treatment.min_hours)
        return "这一段剩余时间不足，至少需要 " + std::to_string(treatment.min_hours) + " 小时";
    return {};
}

const char* kSupportIds[] = {"clementine", "colville", "moran", "bracken", "beaverbrook", "martin", "mary"};

struct PersonAction {
    std::string id, label, hint;
    int days, cost;
    bool family;
};

const PersonAction person_actions[] = {
    {"dine", "共进一餐", "同在伦敦或周末可约，缓解疲劳并增进感情。", 3, 0, true},
    {"letter", "亲笔写信", "写信问候近况，增进亲密与信任。", 3, 0, true},
    {"confide", "倾诉烦忧", "说说近况以减轻压力，对方会更挂念你的身体。", 5, 0, true},
    {"chartwell_time", "回查特韦尔", "一起到园里走走，减轻压力并改善家庭关系。", 7, 0, true},
    {"summon", "召见私谈", "当面听取意见，改善信任、缓和怨气。", 5, 0, false},
    {"note", "手写便笺", "给一份亲笔答复，维持信任与尊重。", 4, 0, false},
    {"dinner", "私下邀宴", "花两点政治资本，增进信任和亲密。", 10, 2, false},
};

bool family_member(const Person& person) {
    return person.id == "clementine" || person.id == "mary" || person.id == "sarah" ||
           person.id == "randolph" || person.id == "diana" || person.id == "winston_jr";
}

// ---------- 生命周期：生辰 / 已逝 / 年幼 ----------
// Person 结构不带 born（world.cpp 的 load_people 未读该字段），这里按需读一次 people.json 并缓存。
const std::map<std::string, std::string>& person_born_table(const std::string& root) {
    static std::map<std::string, std::string> table;
    static std::string loaded;
    if (root.empty() || loaded == root) return table;
    loaded = root;
    table.clear();
    bool ok = false;
    const std::string txt = read_file(path_join(root, "content/data/people.json"), &ok);
    if (!ok) return table;
    std::string err;
    const auto j = Json::parse(txt, &err);
    if (!j || !j->find("people")) return table;
    for (auto& pj : j->find("people")->items()) {
        const std::string id = pj["id"].str();
        const std::string born = pj["born"].str();
        if (!id.empty() && !born.empty()) table[id] = born;
    }
    return table;
}

std::string person_born(const Sim& sim, const Person& person) {
    const auto& table = person_born_table(sim.root);
    const auto it = table.find(person.id);
    return it == table.end() ? std::string() : it->second;
}

// 出生日 → 天数。注意 parse_date 以 1940-01-01 为零点，1940 年以前返回负数，
// 不能拿 < 0 当失败标志，这里先自己校格式。
bool person_born_day(const Sim& sim, const Person& person, int* out) {
    const std::string born = person_born(sim, person);
    if (born.size() < 10 || born[4] != '-' || born[7] != '-') return false;
    *out = parse_date(born);
    return true;
}

// 出生日之前不进入人物列表（1940-06 时小温斯顿尚未出生）。
bool person_unborn(const Sim& sim, const Person& person) {
    int born = 0;
    if (!person_born_day(sim, person, &born)) return false;
    return sim.w.day < born;
}

// 粗略周岁；生辰未知返回 -1。
int person_age(const Sim& sim, const Person& person) {
    int born = 0;
    if (!person_born_day(sim, person, &born)) return -1;
    return (sim.w.day - born) / 365;
}

bool person_deceased(const Sim& sim, const Person& person) {
    return !person.alive || sim.w.flag("dead_" + person.id) || person.where == "gone";
}

// ---------- 外事：外国政要只能书面往来 ----------
bool role_has(const std::string& role, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (role.find(k) != std::string::npos) return true;
    return false;
}

bool person_foreign(const Person& person) {
    // 英籍印度事务大臣 / 印度总督是英国官职，不算外国政要。
    if (role_has(person.role, {"印度事务大臣", "印度总督"})) return false;
    if (role_has(person.role, {"美国", "德国", "日本", "苏联", "法国", "意大利", "中国", "印度", "加拿大",
                              "澳大利亚", "新西兰", "南非", "波兰", "捷克", "爱尔兰", "芬兰", "罗马尼亚",
                              "希腊", "南斯拉夫", "保加利亚", "丹麦", "维希", "挪威", "荷兰", "比利时",
                              "西班牙", "葡萄牙", "土耳其", "埃及", "伊朗", "巴西", "墨西哥", "阿根廷",
                              "智利", "匈牙利", "奥地利", "瑞士", "瑞典"}))
        return true;
    for (const char* id : {"roosevelt", "de_gaulle", "stalin", "molotov", "maisky", "winant"})
        if (person.id == id) return true;
    return false;
}

// 可传召范围：只有人在英国境内才谈得上召见 / 邀宴。
bool person_reachable(const Person& person) {
    for (const char* place : {"london", "no10", "admiralty", "storeys_gate", "chartwell", "chequers",
                              "buckingham", "commons", "whitehall", "bletchley", "uxbridge", "stanmore"})
        if (person.where == place) return true;
    return false;
}

bool action_is_in_person(const std::string& id) {
    return id == "summon" || id == "dinner" || id == "dine" || id == "chartwell_time";
}

// ---------- 关系标签：家人与非家人各用一套克制的词表 ----------
struct RelationLabel {
    const char* tier;
    const char* zh;
    const char* tone;   // warm / plain / cool / hostile
};

RelationLabel relation_label(const Sim& sim, const Person& person) {
    if (person.id == "churchill") return {"self", "首相 · 本人", "plain"};
    if (person_deceased(sim, person) || person_unborn(sim, person)) return {"none", "", "plain"};
    const int age = person_age(sim, person);
    if (age >= 0 && age < 6) return {"infant", "年幼", "plain"};
    if (family_member(person)) {
        if (person.resentment >= 45) return {"family_grudge", "积怨", "hostile"};
        if (person.resentment >= 32 || person.trust < 38) return {"family_cold", "冷淡", "cool"};
        if (person.trust >= 65 && person.intimacy >= 65) return {"family_close", "亲近", "warm"};
        if (person.trust < 52 || person.intimacy < 45) return {"family_distant", "疏远", "cool"};
        return {"family_care", "挂念", "warm"};
    }
    if (person.resentment >= 60 || person.trust < 20) return {"hostile", "敌意", "hostile"};
    if (person.trust < 40 || person.resentment >= 35) return {"doubt", "存疑", "cool"};
    if (person.trust >= 70 && person.resentment < 20) return {"rapport", "投契", "warm"};
    if (person.trust >= 55) return {"cordial", "尚可共处", "plain"};
    return {"polite", "客气", "plain"};
}

int action_cooldown(const World& world, const Person& person, const PersonAction& action) {
    const auto last = person.action_day.find(action.id);
    return last == person.action_day.end() ? 0 : std::max(0, action.days - (world.day - last->second));
}

// ---------- 邀约：对方可以不来 ----------
// 召见、邀宴、同席都是"请人来"的事。交情深、对方心情好就来；积怨深、心情坏就推掉。
// 被推掉不占时间、不花资本，只是这一天别再催。
bool action_is_invite(const std::string& id) { return id == "summon" || id == "dinner" || id == "dine"; }

double invite_base(const std::string& id) { return id == "summon" ? 0.78 : id == "dinner" ? 0.66 : 0.88; }

const char* odds_word(double p) { return p >= 0.85 ? "十拿九稳" : p >= 0.60 ? "多半会来" : p >= 0.35 ? "没把握" : "多半碰壁"; }

}  // namespace

// 对方答应的把握：看交情、积怨与此刻的心情。
double invite_odds(const Person& person, const std::string& id) {
    double p = invite_base(id);
    p += 0.30 * (person.trust - 50.0) / 50.0;
    p += 0.15 * (person.intimacy - 30.0) / 50.0;
    p -= 0.45 * person.resentment / 100.0;
    if (person.mood == "worried" || person.mood == "aloof") p -= 0.08;
    if (id == "dinner") p -= 0.03;   // 私下邀宴要花一整个晚上
    return clampd(p, 0.05, 0.95);
}

namespace {

std::string invite_refusal(const Person& person, const std::string& id, const std::string& name) {
    if (id == "summon") {
        if (person.resentment >= 35) return name + "回话说今天抽不出空：手上那件事比我的召见要紧。";
        if (person.mood == "aloof") return name + "让人带话：今天不见客。";
        return name + "回话说今天日程排满了，改天再谈。";
    }
    if (id == "dinner") {
        if (person.resentment >= 35) return name + "推了今晚的饭：说是有事，不肯改期。";
        if (person.mood == "worried") return name + "回话说今晚走不开，改日再聚。";
        return name + "说今晚已经有约，饭局改到下周。";
    }
    if (person.resentment >= 32) return name + "说今天不想吃饭，改天再说。";
    return name + "说今天胃口不好，不过来吃了。";
}

std::string action_block(const Sim& sim, const Person& person, const PersonAction& action) {
    const World& world = sim.w;
    if (!person.alive || world.flag("dead_" + person.id)) return "这位人物已故";
    if (person_unborn(sim, person)) return "此人尚未出生";
    // 外国政要：只能书面往来，没有传召、邀宴、同席这一说。
    if (person_foreign(person) && action_is_in_person(action.id))
        return "对方是外国政要，不在传召范围内，只能以书面往来";
    if (!person_foreign(person) && (action.id == "summon" || action.id == "dinner") && !person_reachable(person)) {
        const PlaceDef* pl = sim.nar.place(person.where);
        return std::string("对方远在") + (pl ? pl->zh : person.where) + "，不在传召范围内";
    }
    if (person_foreign(person) && (action.id == "note" || action.id == "letter")) {
        const int need = action.id == "note" ? 40 : 30;
        if (person.trust < need)
            return "关系尚浅，冒昧去信恐失分寸（信任需 " + std::to_string(need) + "）";
    }
    if (!world.ending.empty()) return "战局已结束";
    if (sim.nar.has_scene()) return "请先处理当前场景";
    const int cooldown = action_cooldown(world, person, action);
    if (cooldown) return "还需等 " + std::to_string(cooldown) + " 天";
    const std::string weekday = weekday_zh(world.day);
    if (action.id == "dine" && person.where != "london" && weekday != "星期六" && weekday != "星期日")
        return "对方不在伦敦，可周末再约";
    if (action.id == "confide" && person.id != "clementine" && person.intimacy < 55) return "亲密度需达到 55";
    if (const std::string off = window_block(world, action.id, action.label); !off.empty()) return off;
    // 今天已经推掉过一次：再催就失礼了
    if (action_is_invite(action.id) && person.action_day.count("declined_" + action.id) &&
        person.action_day.at("declined_" + action.id) == world.day)
        return "今天已经请过一次，对方推了";
    if (world.hours_left < 1) return "这一段剩余时间不足";
    if (action.cost > world.stat("political_capital")) return "政治资本不足";
    return "";
}

Json phase_summary_json(const World& world) {
    Json summary = Json::arr();
    for (const auto& fact : world.phase_summary) {
        Json item = Json::obj();
        item["kind"] = fact.kind;
        item["text"] = fact.text;
        summary.push(item);
    }
    return summary;
}

int axis_hour(int h) { return (h - 8 + 24) % 24; }   // 以 08:00 为轴的小时序

double avg(const std::vector<double>& v) {
    if (v.empty()) return 0;
    double s = 0;
    for (double x : v) s += x;
    return s / v.size();
}

struct DeskAction {
    const char* id;
    const char* label;
    const char* hint;
    int hours, capital;
    double extra = 0;
    const char* risk = "";
};

struct DeskGroup {
    const char* key;
    const char* cooldown;
    size_t slot;
    int days;
    std::initializer_list<DeskAction> actions;
};

const DeskGroup speeches = {"speeches", "speech_cd", 0, 7, {
    {"defiant", "铁血死战演说", "我得亲口告诉下院，哪怕退到海滩也不开价求和。", 2, 2},
    {"warmth", "炉边慰民广播", "伦敦人又在防空洞里熬了一夜。我该去话筒前说几句实在话。", 1, 1},
    {"america", "隔海致辞华盛顿", "我得让罗斯福听见伦敦的声音，好让他去跟国会要船。", 2, 2},
    {"mockery", "痛斥轴心国", "我想戳破柏林那番吹嘘，又怕前线的兵听来像我在说笑。", 1, 1},
}};
const DeskGroup inspections = {"inspections", "inspect_cd", 1, 5, {
    {"east_end", "视察伦敦东区", "我带上大衣亲自转一趟，问问昨晚被炸出来的人今晚住哪儿。", 2, 0, 0.13},
    {"fighter_cmd", "赴战斗机司令部", "我去宾利修道院找道丁，看看他还有几支中队轮得过来。", 2, 0, 0.14},
    {"shipyard", "督查克莱德船厂", "我想找管铆工的那个人问问，新船迟迟下不了水，到底缺谁签字。", 2, 1, 0.16},
    {"home_guard", "检阅本土防卫军", "我该去海边看看。要是他们还拿猎枪操练，就得先问枪和子弹从哪儿拨。", 1, 0, 0.09},
}};
const DeskGroup spy_ops = {"spy_ops", "spy_cd", 2, 6, {
    {"decoy_convoy", "佯动护航航线", "我想让柏林猜错船队会出现在哪一片海域，给护航舰腾出几天。", 1, 2, 0.06, "暴露风险：小幅上升"},
    {"fake_landing", "散布虚假登陆情报", "我想叫德国人把预备队留在别处。真要骗过他们，就不能一口气送去太多好消息。", 2, 3, 0.09, "暴露风险：明显上升"},
    {"double_cross", "反间策反", "我先问问情报处，这个落网的家伙到底肯替我们说几分真话。", 1, 2, 0.04, "暴露风险：略升"},
    {"protect_ultra", "封锁密码线索", "这封电报得压下去。前线的人会骂我，但我不能让柏林看出我们读过它。", 1, 0, -0.14, "暴露风险：明显下降（前线暂时承压）"},
}};

int desk_cooldown(const World& world, const DeskGroup& group) {
    return std::clamp(world.desk_ready_day[group.slot] - world.day, 0, group.days);
}

std::string desk_block(const Sim& sim, const DeskGroup& group, const DeskAction& action) {
    if (!sim.w.ending.empty()) return "战局已结束";
    if (sim.nar.has_scene()) return "请先处理当前场景";
    if (const std::string off = window_block(sim.w, action.id, action.label); !off.empty()) return off;
    if (const int cooldown = desk_cooldown(sim.w, group)) return "还需等 " + std::to_string(cooldown) + " 天";
    if (sim.w.hours_left < action.hours) return "这一段剩余时间不足";
    if (sim.w.stat("political_capital") < action.capital) return "政治资本不足";
    if (&group == &inspections && sim.w.body.energy < action.extra) return "精力不足，先歇一歇";
    return "";
}

const DeskAction* begin_desk_action(Sim& sim, const DeskGroup& group, const std::string& id, std::string* err) {
    for (const auto& action : group.actions) {
        if (id != action.id) continue;
        const std::string reason = desk_block(sim, group, action);
        if (!reason.empty()) { if (err) *err = reason; return nullptr; }
        sim.spend_hours(action.hours);
        sim.w.add_stat("political_capital", -action.capital);
        sim.w.desk_ready_day[group.slot] = sim.w.day + group.days;
        return &action;
    }
    if (err) *err = "没有这项首相指令";
    return nullptr;
}

Json desk_snapshot(const Sim& sim) {
    Json desk = Json::obj();
    for (const auto* group : {&speeches, &inspections, &spy_ops}) {
        desk[group->cooldown] = desk_cooldown(sim.w, *group);
        Json actions = Json::arr();
        for (const auto& action : group->actions) {
            Json item = Json::obj();
            item["id"] = action.id;
            item["label"] = action.label;
            item["hint"] = action.hint;
            item["hours"] = action.hours;
            item["cost_cap"] = action.capital;
            item["window"] = window_zh(action_window(action.id));
            const std::string reason = desk_block(sim, *group, action);
            item["available"] = reason.empty();
            item["reason"] = reason;
            if (*action.risk) item["risk"] = action.risk;
            actions.push(item);
        }
        desk[group->key] = std::move(actions);
    }
    desk["gambits"] = sim.gambits_snapshot();
    return desk;
}

void desk_fact(World& world, const DeskAction& action, const std::string& outcome) {
    const std::string text = std::string(action.label) + "。" + outcome;
    world.toast(text);
    world.phase_fact("desk", text);
    world.diary_add(text);
    world.bump();
}

void desk_crisis(World& world, double amount, std::initializer_list<const char*> topics) {
    for (const char* topic : topics) if (world.move_crises(topic, amount)) return;
}

}  // namespace

bool Sim::pm_speech(const std::string& tone, std::string* err) {
    const auto* action = begin_desk_action(*this, speeches, tone, err);
    if (!action) return false;
    const double power = w.mind.is_elevated() ? 1.30 : 1.0;
    w.mind.day_stress += (tone == "warmth" ? 2.0 : 4.0) * power;
    w.mind.sleep_debt = clampd(w.mind.sleep_debt + 0.2 * power, -2, 24);
    w.add_stat("national_will", (tone == "defiant" ? 4.0 : 2.5) * power);
    if (tone == "defiant") {
        w.add_stat("commons", 4 * power);
        if (w.move_crises("channel", 11 * power)) w.move_crises("cabinet_peace", 6 * power);
        else desk_crisis(w, 11 * power, {"politics", "landing", "med"});
    } else if (tone == "warmth") {
        w.add_stat("public", 4 * power);
        desk_crisis(w, 9 * power, {"politics", "air", "med", "landing"});
    } else if (tone == "america") {
        w.add_stat("usa", 4 * power);
        w.add_stat("lend_lease", 1.5 * power);
        desk_crisis(w, 10 * power, {"aid", "sea", "landing"});
    } else {
        w.add_stat("war_support", 3 * power);
        for (auto& front : w.war.theaters) if (!front.foreign) front.morale = clampd(front.morale + 0.025 * power, 0, 1);
        desk_crisis(w, 8 * power, {"air", "med", "landing", "channel"});
    }
    desk_fact(w, *action, "听众有了些底气。我今晚怕是又要晚睡。");
    return true;
}

bool Sim::pm_inspect(const std::string& target, std::string* err) {
    const auto* action = begin_desk_action(*this, inspections, target, err);
    if (!action) return false;
    w.body.energy -= action->extra;
    w.add_stat("national_will", 1.5);
    if (target == "east_end") {
        w.add_stat("public", 4);
        desk_crisis(w, 9, {"politics", "air", "landing", "sea"});
    } else if (target == "fighter_cmd") {
        w.war.air_superiority = clampd(w.war.air_superiority + 0.045, 0, 1);
        w.add_stat("air_defense", 3);
        desk_crisis(w, 11, {"air", "channel", "landing", "med"});
    } else if (target == "shipyard") {
        for (auto& line : w.war.production) if (line.id == "merchant" || line.id == "escort") {
            line.efficiency = clampd(line.efficiency + 0.08, 0, 1);
            line.tended_day = w.day;
        }
        desk_crisis(w, 10, {"sea", "landing"});
    } else {
        if (auto* home = w.war.theater("home")) {
            home->morale = clampd(home->morale + 0.06, 0, 1);
            home->readiness = clampd(home->readiness + 0.04, 0, 1);
        }
        desk_crisis(w, 8, {"channel", "landing", "med", "politics"});
    }
    desk_fact(w, *action, "走这一趟费了些力气。回来以后，我知道该催谁了。");
    return true;
}

bool Sim::spy_op(const std::string& op, std::string* err) {
    const auto* action = begin_desk_action(*this, spy_ops, op, err);
    if (!action) return false;
    change_ultra_leak(action->extra);
    if (op == "decoy_convoy") {
        w.set_flag("desk_convoy_decoy");
        w.set_stat("uboat_intensity", clampd(w.stat("uboat_intensity") - 0.07, 0, 1));
        desk_crisis(w, 11, {"sea", "landing"});
    } else if (op == "fake_landing") {
        w.set_flag("desk_enemy_delayed");
        w.add_stat("deception", 5);
        desk_crisis(w, 12, {"landing", "channel", "med", "sea"});
    } else if (op == "double_cross") {
        w.intel.double_agents = std::min(12, w.intel.double_agents + 1);
        w.add_stat("deception", 4);
        desk_crisis(w, 8, {"channel", "landing", "air", "sea"});
    } else {
        w.set_flag("desk_front_exposed");
        desk_crisis(w, -5, {"landing", "channel", "med", "air", "sea"});
    }
    desk_fact(w, *action, op == "protect_ultra" ? "我压下了那封电报，前线这几天只能靠自己的眼睛。" : "命令已送到情报处。过几天就知道柏林信了几成。");
    return true;
}

void Sim::normalize() {
    // 序章标记与日期必须一致。正常流程由 1939 年剧本清除；调试跳转与旧存档可能漏掉，
    // 这里兼底——否则前端会按序章模式隐藏整个战争界面，只剩一条顶栏。
    if (w.flag("prologue") && w.day >= parse_date("1940-01-01")) w.set_flag("prologue", false);
    w.purge_stale_box();
    w.sync_crises();
}

bool Sim::init(const std::string& project_root, uint64_t seed, std::vector<std::string>* errors, bool prologue, const std::string& difficulty) {
    root = project_root;
    if (save_dir.empty()) save_dir = path_join(root, "saves");
    nar.close(w);
    w.init_defaults();
    // 六维意义来源：1940-05-10 上台时的基线（命运 0.65 / 责任 0.70 / 家庭 0.55 / 信念 0.50 / 艺术 0.35 / 友谊 0.45）
    {
        MeaningSources& s = w.mind.sources;
        s.destiny = MindEngine::meaning_base(0); s.duty = MindEngine::meaning_base(1); s.family = MindEngine::meaning_base(2);
        s.civilization = MindEngine::meaning_base(3); s.art = MindEngine::meaning_base(4); s.friendship = MindEngine::meaning_base(5);
    }
    w.difficulty = (difficulty == "hard") ? "hard" : "standard";
    w.rng.seed(seed);
    if (prologue) {
        // 序章·荒野岁月：从玛丽戈德之死开始
        w.day = parse_date("1921-08-17");
        w.start_day = w.day;
        w.set_flag("prologue");
    }
    w.load_people(path_join(root, "content/data/people.json"));
    w.load_focuses(path_join(root, "content/data/focuses.json"));
    w.load_cabinet(path_join(root, "content/data/cabinet.json"));
    w.load_cabinet_actions(path_join(root, "content/data/cabinet_actions.json"));
    WarSim::init(w, path_join(root, "assets/map/regions.json"));
    WarSim::refresh_fronts(w);
    intel_init();
    std::vector<std::string> errs;
    nar.load(path_join(root, "content"), &errs);
    if (errors) *errors = errs;
    anchor_hist.clear();
    // 开场：把当天的待决场景放进红盒子
    start_day();
    w.hours_phase_total = phase_work_hours(w.phase);
    w.hours_left = w.hours_phase_total;
    w.hours_used_today = 0;
    nar.open_for_phase(w);
    if (!nar.has_scene()) push_reports();
    w.bump();
    return true;
}

// ======================= 1945 竞选 =======================
// 丘吉尔不只是首相，也是候选人。历史上他赢了战争、输掉大选：
// 竞选资本 62 是胜选线，起步 50，靠执政记录与竞选动作往上走。
bool Sim::campaign_active() const {
    return w.day >= parse_date("1945-05-01") && w.day <= parse_date("1945-07-26");
}

// 执政记录 → "应当拿到"的竞选资本：公众、下院、报界、战后愿景、国家意志的综合，
// 减去自大在竞选里说错话的代价。
double Sim::campaign_target() const {
    double composite = 0.30 * w.stat("public") + 0.20 * w.stat("commons") + 0.15 * w.stat("press")
                     + 0.25 * w.stat("postwar_vision") + 0.10 * w.stat("national_will");
    double t = 50.0 + 0.5 * (composite - 62.0) - 14.0 * std::max(0.0, w.mind.hubris - 0.5);
    return clampd(t, 20, 80);
}

void Sim::campaign_daily() {
    if (!campaign_active()) return;
    // 记录不会一夜兑现：每天向目标靠 6%（高于目标的竞选成果同样会被拉回去——
    // 所以想赢不能只靠临门一脚，要靠整个竞选期几乎天天在跑）
    double gap = campaign_target() - w.stat("election_support");
    w.add_stat("election_support", gap * 0.06);
    // 竞选期每天都在花政治资本
    w.add_stat("political_capital", -0.15);
}

// 竞选动作现在不能做的原因：不是竞选期 / 今天已经跑过一场 / 不在时段窗口 / 资本或时间不够。
std::string Sim::campaign_reason(const std::string& kind) const {
    if (kind != "broadcast" && kind != "tour" && kind != "silence") return "没有这种竞选行动";
    if (!campaign_active()) return "现在不是竞选期";
    if (w.stat("campaign_acted_today") >= 1) return "今天已经跑过一场了：一天一场";
    static const std::map<std::string, std::pair<const char*, int>> kCost = {
        {"broadcast", {"竞选广播", 3}}, {"tour", {"走访选区", 2}}, {"silence", {"", 0}},
    };
    const auto& def = kCost.at(kind);
    if (const std::string off = window_block(w, kind, def.first); !off.empty()) return off;
    if (w.stat("political_capital") < def.second) return std::string(def.first) + "要花 " + std::to_string(def.second) + " 点政权资本";
    if (w.hours_left < (kind == "tour" ? 3 : kind == "broadcast" ? 2 : 1)) return "这一段剩余时间不足";
    return {};
}

bool Sim::campaign_action(const std::string& kind, std::string* err) {
    if (const std::string reason = campaign_reason(kind); !reason.empty()) { if (err) *err = reason; return false; }
    if (kind == "broadcast") {
        if (!spend_hours(2, err)) return false;
        w.add_stat("political_capital", -3);
        // 自大越高，越容易在话筒前说错话（"某种形式的盖世太保"）
        double gaffe = 0.12 + 0.55 * std::max(0.0, w.mind.hubris - 0.45);
        // 收益递减：越接近 70 越难再涨（天天握手刷不出大选）
        double k = clampd((70.0 - w.stat("election_support")) / 25.0, 0.10, 1.0);
        if (w.rng.uniform() < gaffe) {
            w.add_stat("election_support", -4);
            w.add_stat("press", -2);
            w.set_flag("campaign_gaffe");   // 剧本场景会接：报界抓住把柄
            w.toast("竞选广播说错了话：工党抓住了把柄。");
            w.diary_add("我在广播里说错了一句话。");
            w.mind.day_loss += 1.0;
            w.mind.hubris = clampd(w.mind.hubris - 0.04, 0, 1);
            w.move_crises("general_election", -7);
        } else {
            w.add_stat("election_support", 2.2 * k);
            w.toast("竞选广播：讲的是战后的房子、工作和配给。");
            w.diary_add("我发表了一次竞选广播。");
            w.move_crises("general_election", 10);
        }
    } else if (kind == "tour") {
        if (!spend_hours(3, err)) return false;
        w.add_stat("political_capital", -2);
        w.add_stat("election_support", 1.8 * clampd((70.0 - w.stat("election_support")) / 25.0, 0.10, 1.0));
        w.mind.day_stress += 4;
        w.toast("走访选区：握手、听抱怨、记下名字。");
        w.diary_add("我走访了一个选区。");
        w.move_crises("general_election", 8);
    } else {
        if (!spend_hours(1, err)) return false;
        w.add_stat("election_support", 0.3 * clampd((70.0 - w.stat("election_support")) / 25.0, 0.10, 1.0));
        w.mind.hubris = clampd(w.mind.hubris - 0.02, 0, 1);
        w.toast("今天不对记者说话。");
        w.diary_add("今天我没有对报界说话。");
    }
    w.add_stat("campaign_acted_today", 1);
    w.add_stat("campaign_actions", 1);   // 竞选动作累计：剧本场景按它触发
    w.bump();
    return true;
}

// ======================= 自大 =======================
// 顺境养傲慢：民意好、报界好、战区士气高，丘吉尔就会越来越相信自己的判断。
// 逆境、损失、疲倦、假情报会把它压下去。慢速回归 0.35。
void Sim::hubris_daily() {
    w.set_stat("campaign_acted_today", 0);
    Mind& m = w.mind;
    double h = m.hubris;
    // 顺境养傲慢：连续的好消息让人相信自己的判断
    double succ = 0;
    succ += clampd((w.stat("national_will") - 55) / 45.0, 0, 1) * 0.006;
    succ += clampd((w.stat("press") - 45) / 55.0, 0, 1) * 0.004;
    double mor = 0, n = 0;
    for (auto& t : w.war.theaters)
        if (!t.foreign) { mor += t.morale; ++n; }
    if (n) succ += clampd((mor / n - 0.55) / 0.45, 0, 1) * 0.004;
    h += std::min(succ, 0.010);
    // 打败仗、损失：傲慢被现实按下去
    if (m.day_loss > 0) h -= 0.008 * std::min(m.day_loss, 3.0);
    // 疲倦不让人谦虚，它让人更轴——睡眠债过高时，傲慢不掉，只是不再被现实纠正
    if (m.ep.label == "mania") h += 0.020;                // 躁狂放大
    else if (m.ep.label == "hypomania") h += 0.010;
    else if (m.is_low()) h -= 0.020;
    h += (0.35 - h) * 0.020;                              // 慢速回归
    m.hubris = clampd(h, 0, 1);
    // 记下"自大到顶"的那一天：之后 60 天内如果被打下来，"自大之后"这场戏会找上门
    if (m.hubris >= 0.72) w.set_flag("hubris_peak");
    // 自大过头会在竞选里说错话（1945 年那句"某种形式的盖世太保"就是）
    if (w.day >= parse_date("1945-05-01") && w.day <= parse_date("1945-07-26") && m.hubris > 0.45)
        w.add_stat("election_support", -0.5 * (m.hubris - 0.45));
}

double Sim::hubris_bias() const {
    if (w.mind.is_low()) return 0;
    // 自大对判断的扭曲：0.45 以上开始高估自己看到的情报
    return clampd(0.30 * (w.mind.hubris - 0.45), -0.15, 0.25);
}

// ======================= 一天 =======================
void Sim::start_day() {
    w.phase = 0;
    w.could_act_today = false;
    w.action_slips_left = 2;
    w.diary_today.clear();
    settle_deals();
    w.sync_crises();
    push_reports();
    w.bump();
}

void Sim::push_reports() {
    // 每天一份晨间战报（阅件）
    const bool night = w.phase == 3;
    const std::string title = night ? "深夜战报" : "晨间战报";
    const std::string report_id = (night ? "night_report_" : "report_") + date_str(w.day);
    for (auto& b : w.box)
        if (b.id == report_id) return;
    BoxItem it;
    it.id = report_id;
    it.title = title;
    it.from = "陆军部";
    it.date = date_str(w.day);
    it.kind = "report";
    it.urgent = false;
    it.requires_decision = false;
    it.read = false;
    it.preview = WarSim::war_status(w);
    it.body = it.preview;
    w.phase_fact("war", title + "：" + it.preview);
    w.box.insert(w.box.begin(), it);
    // 清理：超过 3 天的阅件、已触发场景的待决件
    for (size_t i = 0; i < w.box.size();) {
        bool drop = false;
        if (!w.box[i].scene.empty() && w.scene_fired_day.count(w.box[i].scene)) drop = true;
        if (!w.box[i].requires_decision && parse_date(w.box[i].date) >= 0 && w.day - parse_date(w.box[i].date) > 3) drop = true;
        if (drop) w.box.erase(w.box.begin() + i); else ++i;
    }
    while (w.box.size() > 9) {
        const auto old = std::find_if(w.box.rbegin(), w.box.rend(), [](const BoxItem& item) { return !item.requires_decision; });
        if (old == w.box.rend()) break;
        w.box.erase(std::next(old).base());
    }
}

double Sim::compute_regularity(const std::array<int, 5>& a) const {
    std::vector<std::array<int, 5>> h = anchor_hist;
    h.push_back(a);
    if (h.size() > 7) h.erase(h.begin());
    if (h.size() < 3) return 0.75;
    double var_sum = 0;
    for (int k = 0; k < 5; ++k) {
        double m = 0;
        for (auto& x : h) m += x[k];
        m /= h.size();
        double v = 0;
        for (auto& x : h) v += (x[k] - m) * (x[k] - m);
        v /= h.size();
        var_sum += v;
    }
    return clampd(1.0 - var_sum / 8.0, 0, 1);
}

DayInputs Sim::build_day_inputs() {
    DayInputs in;
    int first_start = 8, last_end = 3;
    double sleep_sum = 0;
    if (!w.schedule.empty()) {
        first_start = w.schedule.front().start;
        last_end = w.schedule.back().end;
        // 睡眠 = 所有睡眠段之和（作息里可能不止一段：夜里一觉、午后一觉）
        for (auto& b : w.schedule)
            if (b.activity == "sleep") sleep_sum += (b.end - b.start + 24) % 24;
    }
    if (sleep_sum > 0) {
        in.sleep_hours = clampd(sleep_sum, 0, 14);
    } else {
        // 没有任何睡眠段：最后一段到第一段之间的空档算睡眠
        int s = last_end % 24;
        int hours = (24 + first_start - s) % 24;
        if (hours == 0) hours = 5;
        in.sleep_hours = clampd(hours, 0, 14);
    }
    // 危机日：入睡时间被推迟
    if (w.mind.day_stress > 30 && w.rng.chance(0.3)) in.sleep_hours = std::max(0.0, in.sleep_hours - w.rng.range(1, 3));
    if (w.mind.ep.active != "none") in.sleep_hours = std::max(0.0, in.sleep_hours - 1.0);

    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:00", last_end % 24);
    w.body.bedtime = buf;
    std::snprintf(buf, sizeof buf, "%02d:00", first_start % 24);
    w.body.wake = buf;

    double q = 0.78 + 0.10 * (w.mind.regularity - 0.5) - 0.20 * w.body.alcohol - 0.15 * clampd(w.mind.day_stress / 60.0, 0, 1)
               - (w.mind.ep.active != "none" ? 0.08 : 0.0) + (w.mind.meds.barbiturate > 0 ? 0.08 : 0.0);
    if (!w.schedule.empty() && (w.schedule.back().activity == "bath_night")) q += 0.06;
    if (w.schedule.size() >= 2 && (w.schedule[w.schedule.size() - 2].activity == "bath" || w.schedule[w.schedule.size() - 2].activity == "bath_night")) q += 0.06;
    in.sleep_quality = clampd(q, 0.2, 1.0);

    // 五锚点
    std::array<int, 5> anchors = {first_start, last_end % 24, 13, 19, 15};
    for (auto& b : w.schedule) {
        if (b.activity == "lunch") anchors[2] = b.start;
        if (b.activity == "dinner") anchors[3] = b.start;
        if (b.activity == "work" && anchors[4] == 15) anchors[4] = b.start;
    }
    if (w.mind.day_stress > 30 && in.sleep_hours < 5) anchors[1] = (anchors[1] + 2) % 24;
    in.routine_regularity = compute_regularity(anchors);
    anchor_hist.push_back(anchors);
    if (anchor_hist.size() > 7) anchor_hist.erase(anchor_hist.begin());

    // 活动 → 休息 / 心流 / 酒精
    double rest = 0, creative = 0, alcohol = 0, nap = 0;
    for (auto& b : w.schedule) {
        int dur = (b.end - b.start + 24) % 24;
        if (dur <= 0) dur = 1;
        const std::string& a = b.activity;
        if (a == "nap") { rest += 0.25; nap += dur; }
        else if (a == "bath" || a == "bath_night") rest += 0.10;
        else if (a == "garden") rest += 0.12;
        else if (a == "family") rest += 0.15;
        else if (a == "painting") { rest += 0.15; creative += dur; }
        else if (a == "reading") { rest += 0.10; creative += dur * 0.5; }
        else if (a == "bricklaying") { rest += 0.10; creative += dur * 0.5; }
        else if (a == "lunch") alcohol += 0.3;
        else if (a == "dinner") alcohol += 0.3;
        else if (a == "night_work") { rest -= 0.15; alcohol += 0.2; }
    }
    if (in.sleep_hours >= 7) rest += 0.2;
    in.rest = clampd(rest, 0, 1);
    in.nap_hours = nap;
    in.creative = creative;
    in.alcohol = clampd(alcohol + w.body.day_alcohol, 0, 1);

    // 掌控感与支持
    double ctrl = 0.35 + 0.25 * clampd(w.stat("intelligence") / 100.0, 0, 1);
    std::vector<double> tc;
    for (auto& t : w.war.theaters) tc.push_back(t.control);
    ctrl += 0.2 * avg(tc) + 0.2 * clampd((double)w.mind.slots / std::max(1, w.mind.slots_max), 0, 1);
    in.control = clampd(ctrl, 0, 1);

    std::vector<double> sup;
    for (auto id : kSupportIds) {
        const Person* p = w.person(id);
        if (p && p->alive) sup.push_back((p->trust + p->intimacy) / 200.0);
    }
    in.support = clampd(avg(sup), 0, 1);

    // 战争背景应激：战时基线 + 空袭
    const bool y1941 = w.day >= parse_date("1941-01-01");
    double background = 6.0 + (w.flag("blitz") ? 4.0 : 0.0) + (!y1941 && w.flag("battle_of_britain") ? 3.0 : 0.0) + (w.flag("war_france_lost") ? 2.0 : 0.0);
    if (y1941) {
        if (w.flag("barbarossa")) background += 3.0;
        if (w.flag("uboat_crisis")) background += 2.0;
        if (w.flag("far_east_war")) background += 4.0;
    }
    // 1942（docs/11 §6.1）：新加坡与托卜鲁格两次重击，11 月“火炬”是唯一一条负向项
    if (w.day >= parse_date("1942-01-01")) {
        if (w.flag("far_east_collapse")) background += (w.day >= parse_date("1942-08-07") ? 1.5 : 3.0);
        if (w.flag("pq17_crisis")) background += 2.0;          // 07-04 → 09-21（PQ-18 抵达）
        if (w.flag("tobruk_fallen") && w.day < parse_date("1942-10-23")) background += 2.0;
        if (w.flag("stalingrad") && !w.flag("stalingrad_encircled")) background += 2.0;
        if (w.flag("uboat_crisis_1942")) background += 2.0;
        if (w.flag("torch")) background -= 2.0;
    }
    // 1943（docs/12 §6.1）：胜利的一年，背景应激以"负荷"为主——战区危机各 +2，德黑兰的外交高压 +3
    if (w.day >= parse_date("1943-01-01")) {
        if (w.flag("kasserine")) background += 2.0;            // 02-19 → 03-06
        if (w.flag("black_may")) background += 2.0;            // 05-24 → 06-17
        if (w.flag("salerno")) background += 2.0;              // 09-09 → 09-16
        if (w.flag("leros")) background += 2.0;                // 09-09 → 11-16
        if (w.flag("tehran")) background += 3.0;               // 11-28 → 12-02
        if (w.flag("churchill_pneumonia")) background += 2.0;  // 12-11 →
    }
    // 1944–45（docs/13 §6.3）：消耗年与胜利—失落的负荷
    if (w.day >= parse_date("1944-01-01")) {
        background += 2.0;                                                    // 战时基线上调
        if (w.flag("anzio_landing") && w.day < parse_date("1944-06-05")) background += 1.5;   // 01-22 → 罗马解放
        if (w.flag("cassino_three_failed") && w.day < parse_date("1944-05-18")) background += 1.5;  // 03-22 → 卡西诺拿下
        if (w.flag("overlord_landed") && w.day < parse_date("1944-09-01")) background += 2.0;   // 06-06 → 08-25
        if (w.flag("arnhem_failed")) background += 1.5;                        // 09-25 →
        if (w.flag("dekemvriana")) background += 2.0;                          // 12-03 →
        if (w.flag("bulge") && !w.flag("bulge_over")) background += 2.0;       // 12-16 → 01-25
    }
    if (w.day >= parse_date("1945-01-01")) {
        if (w.day < parse_date("1945-05-08")) background += 1.5;               // 1-1 → 5-8
        if (w.flag("resign_day")) background += 2.0;                           // 05-23 →
    }
    in.stress = w.mind.day_stress + background;
    in.loss = w.mind.day_loss;
    // 纪念日反应：玛丽戈德（8-17 忌日、11-15 生日）、母亲珍妮（6-29）
    {
        int yy2 = 0, mo2 = 1, dd2 = 1;
        from_days(w.day, yy2, mo2, dd2);
        int md2 = mo2 * 100 + dd2;
        if (md2 == 817 || md2 == 1115 || md2 == 629) in.loss += 1.0;
    }
    in.positive = w.mind.day_positive;
    int yy = 0, month = 1, dd = 1;
    from_days(w.day, yy, month, dd);
    in.spring_summer = (month >= 3 && month <= 8);
    in.autumn_winter = (month >= 9 || month <= 2);
    return in;
}

// ======================= 时间预算 =======================
// 这一段能办公的小时数 = 作息里落在该时段的"办公类"活动小时数。
// 办公类：案头工作、红盒子、参谋长会议、战时内阁、夜间工作。
// 其余（沐浴、午睡、花园、绘画、阅读、家人、三餐、睡眠）不产生办公时间，但能恢复精力与情绪。
// 于是作息就是玩法：把夜晚让给工作，第二天就多出三小时，代价是睡眠债。
int Sim::phase_work_hours(int phase) const {
    static const char* WORK[] = {"work", "box", "cos", "cabinet", "night_work"};
    static const int boundaries[] = {0, 5, 11, 16, 24};
    phase &= 3;
    int hours = 0;
    for (auto& b : w.schedule) {
        bool is_work = false;
        for (auto k : WORK)
            if (b.activity == k) is_work = true;
        if (!is_work) continue;
        int dur = (b.end - b.start + 24) % 24;
        if (dur <= 0) dur = 1;
        for (int i = 0; i < dur; ++i) {
            const int hour = axis_hour(b.start + i);
            if (hour >= boundaries[phase] && hour < boundaries[phase + 1]) ++hours;
        }
    }
    if (w.mind.is_elevated()) return hours + 1;
    if (w.mind.is_low()) return std::max(1, hours - 1);
    return hours;
}

bool Sim::spend_hours(int h, std::string* err, bool governing) {
    if (h > 0 && w.hours_left < h) {
        if (err) *err = "这一段没有时间了：还剩 " + std::to_string(w.hours_left) + " 小时，这件事要 " + std::to_string(h) + " 小时。推进到下一段，或者改作息。";
        return false;
    }
    if (governing) ++w.acts_today;   // 办公事：批示、提案、训令、演说、阁员行动……休整、治病、会客与读剧本不算
    if (h <= 0) return true;
    w.hours_left -= h;
    w.hours_used_today += h;
    return true;
}

bool Sim::doctor_action(const std::string& action, std::string* err) {
    for (const auto& treatment : kTreatments) {
        if (action != treatment.id) continue;
        const std::string reason = treatment_reason(w, treatment);
        if (!reason.empty()) {
            if (err) *err = reason;
            return false;
        }
        if (!spend_hours(treatment_hours(w, treatment), err, false)) return false;
        MindEngine::doctor(w, action);
        ++(w.mind.meds.*treatment.count);
        w.mind.meds.*treatment.last_day = w.day;
        return true;
    }
    if (err) *err = "没有这种治疗方式";
    return false;
}

bool Sim::coping(const std::string& kind, std::string* err) {
    if (w.hours_left < 1) {
        if (err) *err = "这一段剩余时间不足，先推进到下一段";
        return false;
    }
    return MindEngine::coping(w, kind, err) && spend_hours(1, err, false);
}

// 红盒子里"此刻能批"的呈文：要有批示选项，至少一个选项没被挡住，而且这一段的时间够用。
// 只有剧本场景的待阅件不算：读剧情不是办公。家书、医嘱、吊唁与致谢这类私人件也不算：
// 不回信是失礼，不是怠政。
int Sim::actionable_submissions() const {
    int n = 0;
    for (auto& b : w.box) {
        if (b.options.empty() || is_personal_box(b) || w.hours_left < box_hours(b)) continue;
        for (auto& o : b.options)
            if (box_option_reason(b, o).empty()) { ++n; break; }
    }
    return n;
}

// 怠政：今天明明有机会批呈文（某个时段红盒子里有能批的、钟点也够），却一件公事都没办。
// 权威不会自己长：连续不作为，政权资本一天比一天掉得快，后座议员和报界开始点名。
// 只推进时间、点点剧情不算办公——剧情照常发生，但首相的椅子坐不稳了。
// 基础产出约 +2.8/天，所以第 1 天就净流出：什么都不干，资本不会涨，只会一天比一天掉得快。
// 两周以后每天封顶 8 点；配合"资本见底连续 5 天 → 不信任案"，纯挂机大约三周被推翻。
static double idle_drain(int days) { return std::min(8.0, 3.0 + 0.4 * (days - 1)); }

void Sim::tick_idle() {
    // 深夜才递进来的呈文不算：今天已经没有钟点可批了，那不是怠政。
    if (w.could_act_today && w.acts_today == 0) {
        const int d = ++w.idle_days;
        if (std::getenv("DH_LOG_IDLE"))   // 平衡诊断：哪天被判了怠政、当时盒子里有什么
            std::fprintf(stderr, "[idle] %s 第 %d 天  资本 %.1f  可批 %d 份  待决 %zu 份\n", date_str(w.day).c_str(), d,
                         w.stat("political_capital"), actionable_submissions(), w.box.size());
        w.add_stat("political_capital", -idle_drain(d));
        if (d >= 2) {
            w.add_stat("opposition_threat", 0.8 + 0.2 * std::min(d, 10));
            w.add_stat("commons", -0.1);
            w.add_stat("press", -0.1);
        }
        if (d >= 14) w.add_stat("cabinet_unity", -0.5);
        if (d > w.idle_warned && (d == 1 || d == 3 || d == 7 || d == 14 || d == 21)) {
            w.idle_warned = d;
            const char* msg = d == 1 ? "红盒子里有呈文，我今天一件也没办。政权资本开始往下掉。"
                           : d == 3 ? "三天没批一份呈文。后座议员在问首相在忙什么。"
                           : d == 7 ? "一个星期没办公事。报界开始数日子，资本一天比一天掉得快。"
                           : d == 14 ? "两个星期没办公事。内阁里有人绕过我，直接去找哈利法克斯。"
                                     : "三个星期了。再不理事，下院的不信任案就要摆上桌面。";
            w.toast(msg);
            w.diary_add(msg);
        }
    } else {
        w.idle_days = 0;
        w.idle_warned = 0;
    }
    w.acts_today = 0;
}

// 一份呈文要花多少小时：紧急的 2 小时，其余 1 小时；剧本场景按 1 小时计
int Sim::box_hours(const BoxItem& b) { return b.urgent ? 2 : 1; }

// ======================= 外交行动 =======================
// 消耗政权资本，有冷却，成败取决于对方对你的态度。成功与失败都有后果。
struct DiploDef {
    const char* id;
    const char* target;     // 态度数值名（stats 键）
    const char* name;
    int cost;               // 政权资本
    int cooldown;           // 天
    const char* need_flag;  // 需要的 flag（可空）
    int need_min;           // 对方态度下限（低于此值成功率减半）
};

static const DiploDef DIPLO[] = {
    {"usa_convoys", "usa", "请求驱逐舰与护航", 3, 21, "", 40},
    {"usa_lend", "usa", "请求租借物资", 5, 30, "", 55},
    {"usa_tech", "usa", "提议雷达技术共享", 4, 45, "", 60},
    {"ussr_convoy", "ussr", "增派北极船队", 4, 21, "barbarossa", 30},
    {"ussr_front", "ussr", "承诺第二战场", 6, 40, "barbarossa", 40},
    {"dom_consult", "dominions", "征询自治领", 2, 20, "", 50},
    {"india_reform", "india", "承诺战后自治", 5, 60, "", 30},
    {"spain_pressure", "spain", "拉拢西班牙", 3, 30, "", 20},
    {"turkey_pressure", "turkey", "拉拢土耳其", 3, 30, "", 20},
    {"france_appeal", "free_france", "呼吁法国殖民地归附", 3, 30, "", 35},
};

// 外交行动的落地点：提案落地、呈文批示（diplo.go）与直接指令都走这里
static bool diplo_go_impl(World& w, const std::string& id, std::string* err) {
    const DiploDef* d = nullptr;
    for (auto& x : DIPLO)
        if (id == x.id) d = &x;
    if (!d) { if (err) *err = "没有这个外交行动"; return false; }
    std::string cd_key = std::string("diplo_cd_") + d->id;
    int until = (int)w.stat(cd_key, -1);
    if (w.day < until) { if (err) *err = "还在冷却中（" + std::to_string(until - w.day) + " 天）"; return false; }
    if (d->need_flag[0] && !w.flag(d->need_flag)) { if (err) *err = "条件还不成熟"; return false; }
    if (w.stat("political_capital") < d->cost) { if (err) *err = "政权资本不够"; return false; }
    w.add_stat("political_capital", -d->cost);
    w.set_stat(cd_key, w.day + d->cooldown);
    double att = w.stat(d->target);
    double p = clampd(0.25 + att / 120.0, 0.2, 0.95);
    if (att < d->need_min) p *= 0.5;
    bool ok = w.rng.uniform() < p;
    std::string t = d->target;
    if (id == "usa_convoys") {
        if (ok) { w.war.escorts += 6; w.add_stat("usa", -2); w.toast("美国海军同意派出护航舰。"); }
        else { w.add_stat("usa", -1); w.toast("华盛顿婉拒了护航请求。"); }
    } else if (id == "usa_lend") {
        if (ok) { w.add_stat("ic", 3); w.war.tonnage = clampd(w.war.tonnage + 0.2, 0, 40); w.add_stat("usa", -3); w.toast("租借物资装船启运。"); }
        else { w.add_stat("usa", -2); w.toast("国会还在吵。"); }
    } else if (id == "usa_tech") {
        if (ok) { w.add_stat("radar", 5); w.add_stat("usa", -1); w.toast("雷达技术共享启动。"); }
        else { w.toast("美方对等技术交换没有兴趣。"); }
    } else if (id == "ussr_convoy") {
        if (ok) { w.add_stat("ussr", 4); w.add_stat("ic", -2); w.war.tonnage = clampd(w.war.tonnage - 0.15, 0, 40); w.toast("北极船队启航。"); }
        else { w.add_stat("ussr", 1); w.toast("船队被冰情拖住。"); }
    } else if (id == "ussr_front") {
        if (ok) { w.add_stat("ussr", 6); w.add_stat("usa", -2); w.add_stat("dominions", -1); w.toast("你向莫斯科承诺了第二战场。"); w.diary_add("向斯大林承诺第二战场。日期是空的。"); }
        else { w.add_stat("ussr", -2); w.toast("莫斯科认为你的承诺没有诚意。"); }
    } else if (id == "dom_consult") {
        if (ok) { w.add_stat("dominions", 4); w.toast("自治领总理们觉得被尊重了。"); }
        else { w.add_stat("dominions", -1); w.toast("自治领对伦敦的征询反应冷淡。"); }
    } else if (id == "india_reform") {
        if (ok) { w.add_stat("india", 6); w.add_stat("imperial_integrity", -3); w.add_stat("postwar_vision", 2); w.toast("印度政治领袖听到了你的承诺。"); }
        else { w.add_stat("india", -2); w.toast("印度的领袖们不相信伦敦的承诺。"); }
    } else if (id == "spain_pressure") {
        if (ok) { w.add_stat("spain", 5); w.war.tonnage = clampd(w.war.tonnage - 0.1, 0, 40); w.toast("马德里向盟国靠拢了一点。"); }
        else { w.toast("西班牙不为所动。"); }
    } else if (id == "turkey_pressure") {
        if (ok) { w.add_stat("turkey", 5); w.add_stat("ussr", -1); w.toast("安卡拉向盟国靠拢了一点。"); }
        else { w.toast("土耳其两边都不站。"); }
    } else if (id == "france_appeal") {
        if (ok) { w.add_stat("free_france", 5); w.add_stat("usa", 1); w.toast("又一批法国殖民地响应了呼吁。"); }
        else { w.toast("维希的广播压过了你的呼吁。"); }
    }
    (void)t;
    return true;
}

// 首相直接发起的外交行动现在不能做的原因（空串 = 可以）。经外相递的呈文与提案落地不受钟点限制。
std::string Sim::diplo_reason(const std::string& id) const {
    const DiploDef* d = nullptr;
    for (auto& x : DIPLO)
        if (id == x.id) d = &x;
    if (!d) return "没有这个外交行动";
    const int until = (int)w.stat(std::string("diplo_cd_") + d->id, -1);
    if (w.day < until) return "还在冷却中（" + std::to_string(until - w.day) + " 天）";
    if (d->need_flag[0] && !w.flag(d->need_flag)) return "条件还不成熟";
    if (w.stat("political_capital") < d->cost) return "政权资本不够";
    return window_block(w, d->id, d->name);
}

bool Sim::diplo_action(const std::string& id, std::string* err) {
    if (const std::string reason = diplo_reason(id); !reason.empty()) { if (err) *err = reason; return false; }
    return diplo_go_impl(w, id, err);
}

// 供 DSL（diplo.go）调用
bool sim_diplo_go(World& w, const std::string& id, std::string* err) { return diplo_go_impl(w, id, err); }

// ======================= 国策 =======================
// 现在不能开始这项国策的原因（空串 = 可以）。国策要过内阁会议，只有晨间与白天推得动。
std::string Sim::focus_reason(const Focus& f) const {
    if (w.legitimacy_tier() == 0) return "内阁濒临瓦解：现在推不动任何国策";
    const int st = w.focus_state(f);
    if (st == 2) return "已在进行中";
    if (st != 1) return st == 3 ? "已完成" : "未解锁或与已选国策互斥";
    return window_block(w, "start_focus", "推行国策");
}

bool Sim::start_focus(const std::string& id, std::string* err) {
    const Focus* f = nullptr;
    for (auto& x : w.focuses)
        if (x.id == id) f = &x;
    if (!f) { if (err) *err = "没有这个国策"; return false; }
    if (const std::string reason = focus_reason(*f); !reason.empty()) { if (err) *err = reason; return false; }
    // 换国策：旧国策的进度保留 10 天（HOI4 的"空档保留"）
    if (!w.focus_active.empty()) {
        w.focus_saved_id = w.focus_active;
        w.focus_saved_progress = w.focus_progress;
        w.focus_idle_days = 0;
    }
    w.focus_active = f->id;
    // 10 天内回到同一个国策：接着上次进度
    w.focus_progress = (w.focus_saved_id == f->id && w.focus_idle_days <= 10) ? w.focus_saved_progress : 0;
    w.focus_saved_id.clear();
    w.focus_saved_progress = 0;
    w.toast("国策：" + f->name);
    w.diary_add("国策：" + f->name + "。");
    w.bump();
    return true;
}

// 阁员行动现在不能做的原因：职位出缺 / 冷却 / 资本 / 前置条件 / 不在时段窗口。
std::string Sim::cabinet_action_reason(const CabinetActionDef& a) const {
    const CabinetPost* post = nullptr;
    for (auto& p : w.cabinet)
        if (p.id == a.post) post = &p;
    if (!post || post->holder.empty()) return (post ? "「" + post->title + "」" : "主管职位") + "出缺，没有人能办这件事";
    auto it = w.cabinet_action_day.find(a.id);
    if (it != w.cabinet_action_day.end() && w.day - it->second < a.cooldown)
        return "还要等 " + std::to_string(a.cooldown - (w.day - it->second)) + " 天";
    if (w.stat("political_capital") < a.cost) return "政权资本不够（需要 " + std::to_string(a.cost) + " 点）";
    if (!a.when.empty()) {
        bool ok = false;
        if (!Narrative::eval_bool(w, a.when, ok, nullptr) || !ok) return "条件还不成熟";
    }
    return window_block(w, a.id, a.name);
}

bool Sim::cabinet_action(const std::string& id, std::string* err) {
    const CabinetActionDef* a = nullptr;
    for (auto& x : w.cabinet_actions)
        if (x.id == id) a = &x;
    if (!a) { if (err) *err = "没有这个行动"; return false; }
    if (const std::string reason = cabinet_action_reason(*a); !reason.empty()) { if (err) *err = reason; return false; }
    const CabinetPost* post = nullptr;
    for (auto& p : w.cabinet)
        if (p.id == a->post) post = &p;
    if (!spend_hours(2, err)) return false;
    w.add_stat("political_capital", -a->cost);
    for (auto& e : a->effects) {
        if (!Narrative::apply_effect(w, e)) w.toast("这次阁员行动有一项安排未能落实。");
    }
    w.cabinet_action_day[a->id] = w.day;
    const Person* pp = w.person(post->holder);
    w.toast(std::string("阁员行动：") + a->name + "（" + (pp ? pp->short_name : post->title) + "）");
    if (!a->diary.empty()) w.diary_add(a->diary);
    w.bump();
    return true;
}

void Sim::tick_focus() {
    // 新解锁的国策提示一次
    for (auto& fx : w.focuses) {
        if (w.focus_state(fx) != 1) continue;
        std::string k = "focus_avail_" + fx.id;
        if (w.flag(k)) continue;
        w.set_flag(k);
        w.toast("国策可选：" + fx.name);
    }
    if (w.focus_active.empty()) {
        // 空档：保留的进度 10 天后作废
        if (!w.focus_saved_id.empty()) {
            w.focus_idle_days++;
            if (w.focus_idle_days > 10) {
                const auto saved = std::find_if(w.focuses.begin(), w.focuses.end(), [&](const Focus& focus) { return focus.id == w.focus_saved_id; });
                w.toast(saved != w.focuses.end() ? "旧进度已作废：" + saved->name : "先前国策的进度已作废。");
                w.focus_saved_id.clear();
                w.focus_saved_progress = 0;
            }
        }
        return;
    }
    const Focus* f = nullptr;
    for (auto& x : w.focuses)
        if (x.id == w.focus_active) f = &x;
    if (!f) { w.focus_active.clear(); return; }
    // 注意力经济：进行中的国策每天占用首相的注意力（政权资本 −0.35）
    w.add_stat("political_capital", -0.35);
    // 合法性档位改变国策耗时：实际需要 days × mult 天
    w.focus_progress += 1;
    if (w.focus_progress < (int)std::lround(f->days * w.focus_days_mult())) return;
    w.focus_done[f->id] = true;
    w.focus_active.clear();
    w.focus_progress = 0;
    for (auto& e : f->effects) {
        if (!Narrative::apply_effect(w, e)) w.toast("这项国策有一项安排未能落实。");
    }
    w.toast("国策完成：" + f->name);
    w.diary_add("国策完成：" + f->name + "。");
    if (!f->scene.empty()) {
        std::string e2;
        nar.open_scene(w, f->scene, &e2);
    }
}

void Sim::end_day() {
    tick_idle();
    tick_focus();
    tick_proposals();
    settle_box();   // 过期的呈文自己结案（后果照付）；待阅件自动阅讫
    intel_daily();  // 情报：生成评估、过期结算、双面间谍与 SOE
    hubris_daily(); // 自大：顺境养傲慢，逆境与疲倦让它收敛
    campaign_daily();
    DayInputs in = build_day_inputs();
    w.body.sleep_hours = in.sleep_hours;
    w.body.sleep_quality = in.sleep_quality;
    MindEngine::step_day(w, in);

    // 生理
    w.body.energy = lerpd(w.body.energy, clampd(0.35 + 0.45 * in.sleep_quality * clampd(in.sleep_hours / 7.5, 0.4, 1.2)
                                                 - 0.25 * w.body.alcohol + 0.15 * in.rest - 0.2 * clampd(in.stress / 80.0, 0, 1), 0.05, 1), 0.35);
    w.body.heart = clampd(w.body.heart - 0.002 * w.body.tobacco - 0.003 * w.body.alcohol - 0.004 * clampd(in.stress / 100.0, 0, 1) + 0.002 * in.rest, 0, 1);
    w.body.liver = clampd(w.body.liver - 0.003 * w.body.alcohol, 0, 1);
    w.body.health = clampd(0.5 * w.body.heart + 0.3 * w.body.liver + 0.2 * w.body.energy, 0, 1);
    w.body.alcohol = std::max(0.0, w.body.alcohol - 0.15);
    w.body.tobacco = clampd(w.body.tobacco + 0.005, 0, 1);
    w.body.day_alcohol = 0;

    step_people();
    step_politics();
    w.tick_crises();
    push_diary();
    check_endings();

    w.mind.day_stress = 0;
    w.mind.day_loss = 0;
    w.mind.day_positive = 0;
    w.mind.day_meaning = 0;
    w.bump();
}

void Sim::step_people() {
    std::string wd = weekday_zh(w.day);
    bool weekend = (wd == "星期六" || wd == "星期日");
    for (auto& p : w.people) {
        if (!p.alive) continue;
        p.where = weekend && !p.weekend_where.empty() ? p.weekend_where : p.def_where;
        int since = w.day - p.last_contact;
        if (since > 7) p.intimacy = clampd(p.intimacy - 0.03, 0, 100);
        p.resentment = clampd(p.resentment - 0.02, 0, 100);
        p.stage = p.trust >= 75 ? 4 : p.trust >= 60 ? 3 : p.trust >= 45 ? 2 : 1;
        if (w.flag("dead_" + p.id)) p.alive = false;
    }
    // 照护负担：发病期间家人承受压力
    const std::string& lab = w.mind.ep.label;
    if (Person* c = w.person("clementine")) {
        if (lab == "mania" || lab == "psychotic") { c->mood = "worried"; c->resentment = clampd(c->resentment + 0.15, 0, 100); }
        else if (lab == "depression" || lab == "mixed") { c->mood = "worried"; c->intimacy = clampd(c->intimacy + 0.05, 0, 100); }
        else if (lab == "hypomania") c->mood = "amused";
        else c->mood = "calm";
    }
    if (Person* m = w.person("mary")) m->mood = (lab == "euthymia" || lab == "hypomania") ? "bright" : "worried";
}

void Sim::step_politics() {
    auto drift = [&](const char* k, double target, double rate) { w.set_stat(k, lerpd(w.stat(k), target, rate)); };
    double nw = w.stat("national_will");
    drift("cabinet_unity", 55 + 0.2 * (nw - 50), 0.03);
    drift("commons", 50 + 0.3 * (w.stat("war_support") - 50), 0.03);
    drift("press", 50 + 0.3 * (nw - 50), 0.04);
    drift("public", 50 + 0.4 * (nw - 50), 0.04);
    drift("crown", 60, 0.01);
    drift("generals", 55, 0.02);
    drift("whitehall", 60, 0.01);
    drift("national_will", 58, 0.01);
    drift("war_support", 56, 0.01);

    // ---- 派系好感记录（Vic3）：来源可枚举、到期消退、档位带 2 点粘滞 ----
    for (auto& fd : w.faction_defs) {
        auto it = w.factions.find(fd.id);
        if (it == w.factions.end()) continue;
        FactionState& f = it->second;
        double sum = 0;
        for (size_t i = 0; i < f.ledger.size();) {
            if (f.ledger[i].expires > 0 && w.day >= f.ledger[i].expires) { f.ledger.erase(f.ledger.begin() + i); continue; }
            sum += f.ledger[i].value;
            ++i;
        }
        double base = 50 + 0.25 * (w.stat(fd.drift_stat) - 50);
        f.approval = clampd(lerpd(f.approval, clampd(base + sum, 0, 100), 0.25), 0, 100);
        // 档位：0 敌对(<25) 1 不满(<45) 2 中立 3 支持(>55) 4 忠诚(>75)；切换需离开边界 2 点
        static const double bounds[] = {25, 45, 55, 75};
        int raw = 0;
        for (int i = 0; i < 4; ++i) if (f.approval >= bounds[i]) raw = i + 1;
        if (raw != f.tier) {
            double edge = raw > f.tier ? bounds[raw - 1] : bounds[f.tier - 1];
            if (std::fabs(f.approval - edge) >= 2) f.tier = raw;
        }
    }

    // ---- 内阁合法性（Vic3）：结构性数字，影响政权资本与国策耗时 ----
    double leg = w.cabinet_legitimacy();
    int tier = w.legitimacy_tier();

    // 反对派压力：有结构性底线（内阁分裂、合法性低、派系敌对），但会随时间回落。
    // （以前每天只减 0.05，而一次逾期质询就 +3：压力只涨不落，政权资本的日产出被永久压成负数，
    //   勤勉的玩家也会被慢慢拖死——这是"不作为必须失败"做过头的地方。）
    double opp_base = 35;
    if (w.stat("cabinet_unity") < 45) opp_base += 15;
    if (w.flag("pm_exposed") && MindEngine::in_episode(w)) opp_base += 20;
    if (tier <= 1) opp_base += 15;
    for (auto& kv : w.factions)
        if (kv.second.tier == 0) opp_base += 10;
    double opp = w.stat("opposition_threat");
    opp = lerpd(opp, opp_base, 0.08);   // 一次 +3 的冲击大约两周回落到基线
    w.set_stat("opposition_threat", clampd(opp, 0, 100));

    double pc = w.stat("political_capital");
    // 基本盘：战时首相本身就有权威（V4 之后每个批示都要花资本，没有"压下"这种免费选项，
    // 只靠下面这几项随民心涨跌的加成，一个勤勉的玩家也会在两个月里把资本耗光）
    pc += 1.6;
    pc += 0.05 * (w.stat("cabinet_unity") - 50) + 0.03 * (w.stat("commons") - 50) + 0.03 * (w.stat("public") - 50) - 0.06 * (opp - 35);
    pc += 0.04 * (leg - 50);   // 合法性：结构性加成
    if (w.flag("pm_exposed") && MindEngine::in_episode(w)) pc -= 0.5;
    if (std::getenv("DH_LOG_CAPITAL"))
        std::fprintf(stderr, "[regen] %s base 1.60 cab %.2f com %.2f pub %.2f opp %.2f leg %.2f exposed %d -> %.2f\n",
                     date_str(w.day).c_str(), 0.05 * (w.stat("cabinet_unity") - 50), 0.03 * (w.stat("commons") - 50),
                     0.03 * (w.stat("public") - 50), -0.06 * (opp - 35), 0.04 * (leg - 50),
                     (int)(w.flag("pm_exposed") && MindEngine::in_episode(w)), pc);
    w.set_stat("political_capital", clampd(pc, 0, 100));
    w.set_stat("imperial_integrity", clampd(w.stat("imperial_integrity"), 0, 100));

    // 濒临瓦解：每天可能有一位信任最低的阁员辞职
    if (tier == 0 && !w.cabinet.empty() && w.rng.uniform() < 0.06) {
        CabinetPost* worst = nullptr;
        double worst_trust = 1e9;
        for (auto& p : w.cabinet) {
            if (p.holder.empty() || p.id == "pm") continue;
            const Person* pp = w.person(p.holder);
            if (!pp || !pp->alive) continue;
            if (pp->trust < worst_trust) { worst_trust = pp->trust; worst = &p; }
        }
        if (worst) {
            const Person* pp = w.person(worst->holder);
            std::string nm = pp ? pp->short_name : worst->holder;
            w.toast(nm + "辞职：" + worst->title + "出缺");
            w.diary_add(nm + "辞去了" + worst->title + "的职务。");
            w.faction_approve(worst->faction, "resignation", -10, 26);
            worst->holder.clear();
            w.add_stat("cabinet_unity", -4);
            w.add_stat("national_will", -1);
        }
    }
}

void Sim::push_diary() {
    std::string text;
    for (auto& l : w.diary_today) {
        if (!text.empty() && !ends_with(text, "。") && !ends_with(text, "！") && !ends_with(text, "？")) text += "。";
        text += l;
    }
    if (text.empty()) {
        // 没有事件的日子：换着写，不把同一句战局摘要天天抄一遍
        static const char* kQuiet[] = {
            "没有事。",
            "今天没有值得记的事。",
            "平淡的一天。",
            "没有事。伦敦在下雨。",
            "没有事。夜里很安静。",
            "没有事。我把红盒子清空了。",
            "没有事。读了一会儿书。",
            "没有事。睡得比昨天早。",
        };
        int n = (int)(sizeof(kQuiet) / sizeof(kQuiet[0]));
        text = kQuiet[(int)(w.rng.uniform() * n) % n];
        std::string st = WarSim::war_status(w);
        if (st != w.last_war_status) { text += st; w.last_war_status = st; }
        const std::string& lab = w.mind.ep.label;
        static const char* kLow[] = {"今天不想说话。", "今天话很少。", "今天谁也不想见。"};
        static const char* kHigh[] = {"今天话很多。", "今天说了很多话。", "今天停不下来。"};
        if (lab == "depression" || lab == "mixed") text += kLow[(int)(w.rng.uniform() * 3) % 3];
        else if (lab == "mania" || lab == "hypomania") text += kHigh[(int)(w.rng.uniform() * 3) % 3];
    }
    DiaryEntry e;
    e.date = date_str(w.day);
    e.text = text;
    w.diary.push_back(e);
    if (w.diary.size() > 60) w.diary.erase(w.diary.begin());
}

void Sim::check_endings() {
    if (!w.ending.empty()) return;
    if (w.war.atlantic_shortage_days >= 60) { w.ending = "ending_starvation"; return; }
    if (w.flag("uk_fallen")) { w.ending = "defeat"; return; }
    if (w.war.stall_days >= 120) { w.ending = "defeat"; return; }   // 战局停摆四个月：输在补给上
    if (w.war.unready_days >= 120) { w.ending = "unready"; return; }   // 部队四个月没准备好：前线自己垮掉
    if (w.flag("churchill_resigned")) { w.ending = "resigned"; return; }
    if (w.flag("halifax_peace")) { w.ending = "halifax_peace"; return; }
    if (w.stat("national_will") <= 0) {
        w.set_stat("will_zero_days", w.stat("will_zero_days") + 1);
        if (w.stat("will_zero_days") >= 14) { w.ending = "defeat"; return; }
    } else w.set_stat("will_zero_days", 0);
    // 政权资本见底：不信任案不是一天的事——连续五天见底才会被推翻，中间还有补救的机会
    if (w.stat("political_capital") <= 0) {
        w.set_stat("capital_zero_days", w.stat("capital_zero_days") + 1);
        if (w.stat("capital_zero_days") == 1) w.toast("政权资本见底了。后座议员在传不信任案的消息。");
        if (w.stat("capital_zero_days") >= 5) { w.ending = "no_confidence"; return; }
    } else {
        w.set_stat("capital_zero_days", std::max(0.0, w.stat("capital_zero_days") - 1));
    }
    // 下院支持崩盘：连续十四天低于 20
    if (w.stat("commons") <= 20) {
        w.set_stat("commons_low_days", w.stat("commons_low_days") + 1);
        if (w.stat("commons_low_days") == 1) w.toast("下院支持跌破两成。党鞭在走廊里等你。");
        if (w.stat("commons_low_days") >= 14) { w.ending = "no_confidence"; return; }
    } else {
        w.set_stat("commons_low_days", std::max(0.0, w.stat("commons_low_days") - 1));
    }
    if (w.mind.ep.label == "psychotic") {
        w.set_stat("psych_days", w.stat("psych_days") + 1);
        if (w.stat("psych_days") >= 14) { w.ending = "black_dog"; return; }
    } else w.set_stat("psych_days", std::max(0.0, w.stat("psych_days") - 1));
    if (w.mind.ep.label == "depression" && w.mind.ep.severity >= 0.85) {
        w.set_stat("severe_dep_days", w.stat("severe_dep_days") + 1);
        if (w.stat("severe_dep_days") >= 42) { w.ending = "black_dog"; return; }
    } else w.set_stat("severe_dep_days", std::max(0.0, w.stat("severe_dep_days") - 1));
    if (w.body.health <= 0.05) { w.ending = "death"; return; }
    // 年度里程碑：这几处曾经是切片终点（游戏到此为止）。现在只记下这一年的结局、
    // 播一段收束场景，然后继续把这场战争打完。
    auto milestone = [&](const char* date, const char* flag, const std::string& id, const char* year_zh, const char* title) {
        if (w.day < parse_date(date) || w.flag(flag)) return false;
        w.set_flag(flag);
        w.set_flag("end_" + id);
        w.pending_milestone = id;
        w.toast(std::string(year_zh) + "结束：" + title + "。战争还在继续。");
        w.diary_today.push_back(std::string(year_zh) + "结束。" + title + "。");
        return true;
    };
    if (w.flag("sealion_cancelled") || w.flag("sealion_repelled")) {
        if (milestone("1940-12-31", "milestone_1940", "slice_survived", "一九四〇年", "不列颠守住了")) return;
    } else if (milestone("1940-12-31", "milestone_1940", "slice_lost", "一九四〇年", "英吉利海峡没有守住")) return;
    if (milestone("1941-12-31", "milestone_1941", "slice_1941", "一九四一年", "同盟")) return;
    if (milestone("1942-12-31", "milestone_1942", "slice_1942", "一九四二年", "转折")) return;
    if (milestone("1943-12-31", "milestone_1943", "slice_1943", "一九四三年", "胜利之年")) return;
    // 1944 年度切片（docs/13 §七）；--continue-1945 置 skip_1944_end 后继续
    // 胜利者：1945-09-02 密苏里号之后，丘吉尔仍在台上——既没有在 05-23 把红盒子交出去，
    // 也没有在 07-26 输掉大选（输了大选就是"历史的丘吉尔"）
    if (w.day >= parse_date("1945-09-02") && !w.flag("churchill_out") && !w.flag("election_lost")) { w.ending = "victory"; return; }
    // 历史的丘吉尔：1945-11-05（投票日 07-05、结果 07-26，场景日期按用户要求落在 11-05）
    if (w.day >= parse_date("1945-11-05") && (w.flag("churchill_out") || w.flag("election_lost"))) { w.ending = "election_defeat"; return; }
    // 兜底：1945-12-31 之后一律结算
    if (w.day >= parse_date("1945-12-31")) {
        w.ending = (w.flag("churchill_out") || w.flag("election_lost")) ? "election_defeat" : "victory";
        return;
    }
}

// ======================= 玩家动作 =======================
bool Sim::advance(std::string* err) {
    if (!w.ending.empty()) { if (err) *err = "游戏已结束"; return false; }
    if (nar.has_scene()) { if (err) *err = "请先处理当前场景"; return false; }
    w.phase_summary.clear();
    normalize();
    w.phase++;
    w.tick++;
    if (w.phase > 3) {
        w.phase = 0;
        const std::string episode = w.mind.ep.label;
        const auto* clementine = w.person("clementine");
        const std::string family_mood = clementine ? clementine->mood : "";
        end_day();
        w.phase_fact("mind", "昨夜睡眠记为 " + std::to_string(int(std::round(w.body.sleep_hours * 60))) + " 分钟。" +
                     (episode != w.mind.ep.label ? "今晨状态转为" + episode_zh(w.mind.ep.label) + "。" : ""));
        if (clementine && clementine->mood != family_mood && clementine->mood == "worried")
            w.phase_fact("family", "克莱门汀留意到近日的作息变化，问起昨夜睡了多久。");
        w.day++;
        w.tick_modifiers();   // 衰减修正每天回收一点
    }
    if (!w.ending.empty()) { w.sync_crises(); nar.open_for_phase(w); w.bump(); return true; }
    if (!w.pending_milestone.empty()) {
        // 年度收束：播完这一场，战争继续
        std::string id = w.pending_milestone;
        w.pending_milestone.clear();
        std::string e;
        if (nar.open_scene(w, "ending_" + id, &e)) w.phase_fact("war", "年度战况回顾已送达。");
    }
    if (w.phase == 0) { start_day(); w.hours_used_today = 0; }
    w.hours_phase_total = phase_work_hours(w.phase);
    w.hours_left = w.hours_phase_total;
    std::map<std::string, std::string> positions_before;
    if (w.phase == 0) {
        for (const auto& unit : w.war.units) if (unit.active) positions_before[unit.id] = unit.region;
    }
    WarSim::tick(w);
    if (w.phase == 0) {
        for (const auto& unit : w.war.units) {
            if (!unit.active || !positions_before.count(unit.id) || positions_before.at(unit.id) == unit.region) continue;
            if (const Region* target = w.war.region(unit.region)) w.phase_fact("war", unit.name + "移至" + target->name + "。");
        }
    }
    WarSim::refresh_fronts(w);   // 战线跟着控制权与方针变
    WarSim::report_battles(w);
    if (nar.open_for_phase(w)) {
        const SceneDef* scene = nar.def(nar.active().id);
        if (scene) {
            const PlaceDef* place = nar.place(scene->place);
            const bool family_scene = starts_with(scene->place, "chartwell") || scene->box_kind == "family";
            const std::string title = !scene->title.empty() ? scene->title : place ? place->zh : "今日会面";
            w.phase_fact(family_scene ? "family" : "box", "新场景「" + title + "」。");
        }
    }
    deliver_submissions();       // 局势生成的呈文：有期限，逾期有后果
    if (!w.could_act_today && actionable_submissions() > 0) w.could_act_today = true;
    if (w.phase == 3 && w.day >= parse_date("1940-05-10")) push_reports();
    if (w.phase_summary.empty()) {
        if (w.phase == 1 && w.day >= parse_date("1940-05-10")) {
            w.phase_fact("war", "参谋部午间核对了 " + std::to_string(w.war.fronts.size()) + " 条接敌地段。");
        } else if (w.phase == 2 && w.day >= parse_date("1940-05-10")) {
            size_t pending = std::count_if(w.intel.assessments.begin(), w.intel.assessments.end(),
                                           [](const Assessment& item) { return item.state == "pending"; });
            w.phase_fact("intel", "情报值班室交班，待核实评估 " + std::to_string(pending) + " 份。");
        } else {
            w.phase_fact("mind", "本时段作息留下 " + std::to_string(w.hours_left) + " 个可用小时。");
        }
    }
    w.bump();
    return true;
}

bool Sim::scene_next() {
    if (!nar.has_scene()) return false;
    if (nar.next_page(w)) return true;
    // 末页：无选项则关闭
    if (nar.active().options.empty()) { nar.close(w); return true; }
    return false;
}

bool Sim::scene_choose(const std::string& option, std::string* err) {
    if (!nar.has_scene()) { if (err) *err = "没有打开的场景"; return false; }
    if (nar.active().step + 1 < (int)nar.active().pages.size()) { if (err) *err = "请先读完"; return false; }
    const bool chosen = nar.choose(w, option, err);
    if (chosen) w.sync_crises();
    return chosen;
}

bool Sim::scene_skip() {
    if (!nar.has_scene()) return false;
    nar.skip(w);
    w.sync_crises();
    return true;
}

bool Sim::person_action(const std::string& person_id, const std::string& action_id, std::string* err) {
    if (person_id == "churchill") { if (err) *err = "不能对本人发起人物互动"; return false; }
    Person* person = w.person(person_id);
    if (!person) { if (err) *err = "找不到这位人物"; return false; }
    const auto* action = std::find_if(std::begin(person_actions), std::end(person_actions), [&](const PersonAction& candidate) {
        return candidate.id == action_id && candidate.family == family_member(*person) && (candidate.family || person->route);
    });
    if (action == std::end(person_actions)) { if (err) *err = "这位人物没有此互动"; return false; }
    const std::string blocked = action_block(*this, *person, *action);
    if (!blocked.empty()) { if (err) *err = blocked; return false; }
    const std::string name = person->short_name.empty() ? person->name : person->short_name;
    // 邀约：对方可以推掉。推掉不占时间、不花资本，只记一句回话和一天的冷却。
    if (action_is_invite(action_id)) {
        const double p = invite_odds(*person, action_id);
        if (w.rng.uniform() >= p) {
            const std::string text = invite_refusal(*person, action_id, name);
            person->action_day["declined_" + action_id] = w.day;
            person->recent_note = text;
            w.diary_add(text);
            w.toast(text);
            w.phase_fact(action->family ? "family" : "politics", text);
            w.bump();
            return true;
        }
    }
    if (!spend_hours(1, err, false)) return false;   // 会客是私事，不算办公
    w.add_stat("political_capital", -action->cost);
    const Person before = *person;
    auto relationship = [&](double trust, double respect, double intimacy, double resentment) {
        person->trust = clampd(person->trust + trust, 0, 100);
        person->respect = clampd(person->respect + respect, 0, 100);
        person->intimacy = clampd(person->intimacy + intimacy, 0, 100);
        person->resentment = clampd(person->resentment + resentment, 0, 100);
    };
    auto ease = [&](double stress, double warmth, double valence) {
        if (w.mind.is_low() && action->family) stress *= 1.40;
        w.mind.day_stress = std::max(0.0, w.mind.day_stress - stress);
        w.mind.day_positive += warmth;
        w.mind.valence = clampd(w.mind.valence + valence, -1, 1);
        w.mind.sources.family = clampd(w.mind.sources.family + warmth * 0.005, 0, 1);
    };
    std::string text;
    if (action_id == "dine") {
        relationship(2, 0, 4, -2);
        ease(3, 2, 0.025);
        w.body.energy = std::min(1.0, w.body.energy + 0.03);
        text = "同" + name + "吃了一餐。饭后又坐了十分钟，听家里的近况。";
    } else if (action_id == "letter") {
        relationship(2, 0, 3, -1);
        ease(1, 1, 0.01);
        text = "给" + name + "写了封信，问候近况，告诉家里这周何时能通电话。";
    } else if (action_id == "confide") {
        relationship(4, 0, 5, 0);
        ease(7, 2, 0.06);
        w.mind.day_loss = std::max(0.0, w.mind.day_loss - 0.5);
        person->mood = "worried";
        text = "同" + name + "谈了近日睡不着的事。临走前，对方又问了我今晚几点回去。";
    } else if (action_id == "chartwell_time") {
        relationship(3, 0, 6, -4);
        ease(9, 4, 0.045);
        text = "回查特韦尔见了" + name + "。一道沿花园矮墙走了一圈，记下两处松石。";
    } else if (action_id == "summon") {
        relationship(5, 1, 1, -4);
        text = "单独见了" + name + "，留足时间听完对方对手头议程的意见。";
    } else if (action_id == "note") {
        relationship(2, 2, 1, -1);
        text = "给" + name + "送去一张亲笔便笺，确认材料已收到，约好下次再谈。";
    } else {
        relationship(6, 1, 6, -8);
        text = "在小餐厅请" + name + "吃饭，散席前谈妥了手头一件有分歧的事。";
    }
    person->last_contact = w.day;
    person->action_day[action_id] = w.day;
    person->recent_note = text;
    w.diary_add(text);
    w.toast(text);
    w.phase_fact(action->family ? "family" : "politics", text);
    resonate(action->family ? "warm" : "polite", &before);
    if (!action->family) settle_deals("cabinet_voice", person_id);
    w.bump();
    return true;
}

bool Sim::pet_interact(const std::string& pet, std::string* err) {
    std::string text;
    if (pet == "rufus") text = "鲁弗斯把下巴搁在我的膝上，等我挠了挠耳根。";
    else if (pet == "nelson") text = "纳尔逊跳上窗台，挨着我的手背打了个盹。";
    else if (pet == "toby") text = "托比叼来一截树枝，我陪它在门廊上玩了一会儿。";
    else { if (err) *err = "找不到这只宠物"; return false; }
    if (!w.ending.empty()) { if (err) *err = "战局已结束"; return false; }
    if (w.pet_interact_day == w.day) { if (err) *err = "今天已经陪过宠物了"; return false; }
    w.pet_interact_day = w.day;
    w.mind.day_stress = std::max(0.0, w.mind.day_stress - 1.5);
    w.diary_add(text);
    w.toast(text);
    w.phase_fact("family", text);
    w.bump();
    return true;
}

bool Sim::open_box(const std::string& box_id, std::string* err) {
    for (auto& b : w.box)
        if (b.id == box_id) {
            if (!b.scene.empty()) {
                if (nar.has_scene()) { if (err) *err = "已有场景打开"; return false; }
                const int hours = box_hours(b);
                if (w.hours_left < hours) { if (err) *err = "这一段剩余时间不足"; return false; }
                if (!nar.open_scene(w, b.scene, err)) return false;
                spend_hours(hours, nullptr, false);   // 拆阅剧本场景不算办公：只有批示、提案、训令才算
            }
            b.read = true;
            w.toast("已拆阅「" + b.title + "」。");
            w.phase_fact(b.kind == "family" ? "family" : "box", "已拆阅「" + b.title + "」。");
            w.bump();
            return true;
        }
    if (err) *err = "找不到文件";
    return false;
}

void Sim::set_schedule(const std::vector<ScheduleBlock>& blocks) {
    w.schedule.clear();
    for (auto& b : blocks) {
        if (b.activity.empty()) continue;
        w.schedule.push_back(b);
    }
    std::stable_sort(w.schedule.begin(), w.schedule.end(), [](const ScheduleBlock& a, const ScheduleBlock& b) { return axis_hour(a.start) < axis_hour(b.start); });
    // 一天必须铺满：最后一段到第一段之间的缺口算睡眠（否则那段时间是"什么都没排"）
    if (!w.schedule.empty()) {
        int first = w.schedule.front().start;
        int last = w.schedule.back().end;
        int gap = (first - last + 24) % 24;
        if (gap > 0) w.schedule.push_back({last, first, "sleep"});
    }
    w.bump();
}

void Sim::mark_read(const std::string& box_id) {
    for (auto& b : w.box)
        if (b.id == box_id) b.read = true;
    w.bump();
}

// ======================= 快照 =======================
static Json person_json(const Person& p, const std::string& where_zh = "") {
    Json j = Json::obj();
    j["id"] = p.id; j["name"] = p.name; j["short"] = p.short_name; j["role"] = p.role; j["route"] = p.route;
    j["trust"] = std::round(p.trust * 10) / 10; j["respect"] = std::round(p.respect * 10) / 10;
    j["intimacy"] = std::round(p.intimacy * 10) / 10; j["resentment"] = std::round(p.resentment * 10) / 10;
    j["stage"] = p.stage; j["mood"] = p.mood; j["where"] = p.where; j["where_zh"] = where_zh.empty() ? p.where : where_zh;
    j["portrait"] = p.portrait; j["alive"] = p.alive; j["bio"] = p.bio;
    Json tr = Json::arr();
    for (auto& t : p.traits) tr.push(trait_zh(t));
    j["traits"] = tr;
    return j;
}

namespace {

struct DealTemplate {
    const char *id, *label, *desc, *hint;
};

constexpr DealTemplate deal_templates[] = {
    {"labour_budget", "劳工预算", "批准步兵装备或民用品投入，或签署劳工扩编法案。", "劳工部、工党"},
    {"air_priority", "空军优先", "批准战斗机产线投入、空防研发或调中队到本土。", "空军部、战斗机司令部"},
    {"navy_escort", "护航优先", "批准护航舰产线投入、反潜研发或调舰到大西洋。", "海军部"},
    {"cabinet_voice", "保障阁员发言", "与受诺阁员专门交谈，听取其意见。", "任一在任阁员"},
};

const DealTemplate* deal_template(const std::string& id) {
    for (const auto& entry : deal_templates) if (id == entry.id) return &entry;
    return nullptr;
}

struct Gambit {
    const char *id, *title, *desc, *theater, *topic, *reward;
    int hours, capital, cooldown;
    double difficulty;
};

constexpr Gambit gambits[] = {
    {"norway_raid", "强袭挪威北港", "参谋部呈来一份北海特遣案。", "atlantic", "sea", "大幅推进航路危机并削弱潜艇压力。", 2, 5, 25, 0.48},
    {"balkans_flank", "巴尔干软肋突袭", "把地中海的有限增援押在巴尔干方向。", "mediterranean", "med", "大幅推进地中海危机并提升战区控制。", 2, 6, 28, 0.53},
    {"berlin_night_raid", "深夜直扑柏林", "要求轰炸司令部承担一次高风险的政治任务。", "home", "air", "提振国家意志并大幅推进空防危机。", 2, 5, 21, 0.48},
    {"habakkuk_carrier", "冰山航母秘案", "把不寻常的浮冰舰构想交给试验组验证。", "atlantic", "sea", "带动护航研发并大幅推进航路危机。", 1, 4, 35, 0.40},
};

bool elevated_resonance(const Mind& mind) {
    return mind.is_elevated() || mind.ep.label == "prodrome_mania" || mind.ep.active == "hypomania" || mind.ep.active == "mania";
}

int gambit_days(const World& world, const Gambit& gambit) {
    const auto last = world.gambit_day.find(gambit.id);
    return last == world.gambit_day.end() ? 0 : std::max(0, last->second + gambit.cooldown - world.day);
}

std::string gambit_reason(const World& world, const Gambit& gambit) {
    if (!world.ending.empty()) return "战局已结束。";
    if (!elevated_resonance(world.mind) && world.mind.activation < 0.72) return "需要轻躁狂、躁狂、躁狂前驱或激活度达到 0.72。";
    if (gambit_days(world, gambit) > 0) return "参谋部仍在复盘上一次奇谋。";
    if (const std::string off = window_block(world, gambit.id, gambit.title); !off.empty()) return off;
    if (world.hours_left < gambit.hours) return "本阶段办公时间不足。";
    if (world.stat("political_capital") < gambit.capital) return "政权资本不足。";
    return {};
}

}  // namespace

std::string Sim::churchill_feel(const Person& person) const {
    if (person.id == "churchill") return "self";
    for (const char* id : {"halifax", "chamberlain", "cripps", "simon", "hoare"})
        if (person.id == id) return "disliked";
    if (person.trust < 42 || person.resentment >= 28) return "disliked";
    for (const char* id : {"clementine", "mary", "sarah", "beaverbrook", "eden", "lindemann", "ismay", "colville", "roosevelt"})
        if (person.id == id) return "favored";
    if ((person.id == "alan_brooke" || person.id == "brooke") && w.day >= parse_date("1942-01-01") && person.trust >= 70) return "favored";
    return person.trust >= 70 && person.resentment < 20 ? "favored" : "neutral";
}

std::string Sim::mood_fit(const std::string& tone, const Person* person) const {
    const auto feel = person ? churchill_feel(*person) : "neutral";
    if (feel == "self") return "neutral";
    if (tone == "bold" && (w.mind.is_low() || w.mind.ep.active == "depression")) return "clash";
    if (tone == "polite" && (feel == "disliked" || (feel != "favored" && elevated_resonance(w.mind)))) return "clash";
    if (feel == "favored" || tone == "bold") return "match";
    return "neutral";
}

std::string Sim::mood_fit_note(const std::string& tone, const Person* person) const {
    const auto fit = mood_fit(tone, person);
    if (fit == "match") return "正合心意 · 痛快解压";
    if (fit == "clash") return tone == "bold" ? "抑郁期硬撑 · 额外消耗精力" : "违背脾气 · 强忍陪笑会憋火涨压";
    return {};
}

void Sim::resonate(const std::string& tone, const Person* person) {
    if (person && person->id == "churchill") return;
    // 性格是会累积的：总拍板强硬，丘吉尔就越来越相信自己的判断；总陪笑、總走程序，傲气会磨掉一点。
    // （自大不是凭空涨的：它来自你一贯的处置方式，加上顺境。）
    if (tone == "bold") w.mind.hubris = clampd(w.mind.hubris + 0.012, 0, 1);
    else if (tone == "polite") w.mind.hubris = clampd(w.mind.hubris - 0.006, 0, 1);
    else if (tone == "warm") w.mind.hubris = clampd(w.mind.hubris - 0.004, 0, 1);
    else if (tone == "bureaucratic") w.mind.hubris = clampd(w.mind.hubris - 0.002, 0, 1);
    const auto fit = mood_fit(tone, person);
    if (fit == "neutral") return;
    std::string text;
    if (fit == "clash" && tone == "polite") {
        const bool elevated = elevated_resonance(w.mind);
        w.mind.day_stress += elevated ? 8 : 5;
        w.body.energy = clampd(w.body.energy - 0.03, 0, 1);
        if (elevated) w.mind.activation = clampd(w.mind.activation + 0.03, 0, 1);
        text = "违心憋火：我陪足了笑脸，至于那些话，下回还是请他们自己信吧。";
    } else if (fit == "clash") {
        w.body.energy = clampd(w.body.energy - 0.04, 0, 1);
        text = "硬撑：话总算说出了口，桌上那支笔却忽然重得拿不动了。";
    } else if (person && churchill_feel(*person) == "favored") {
        w.mind.day_stress = std::max(0.0, w.mind.day_stress - 3);
        w.body.energy = clampd(w.body.energy + 0.03, 0, 1);
        w.mind.valence = clampd(w.mind.valence + 0.02, -1, 1);
        text = "对胃口：同" + person->short_name + "说话，倒不用先把自己的舌头折成两截。";
    } else {
        w.mind.day_stress = std::max(0.0, w.mind.day_stress - 2);
        w.body.energy = clampd(w.body.energy + 0.02, 0, 1);
        w.mind.day_positive += 1;
        text = "痛快：一句明白话顶得过一摞圆滑的备忘录。";
    }
    w.toast(text);
    w.diary_add(text);
    w.phase_fact("mind", text);
}

bool Sim::cabinet_deal(const std::string& id, const std::string& promise, std::string* err) {
    if (id == "churchill") { if (err) *err = "不能与自己做政治交易"; return false; }
    const auto* terms = deal_template(promise);
    auto* person = w.person(id);
    const bool incumbent = std::any_of(w.cabinet.begin(), w.cabinet.end(), [&](const auto& post) { return post.holder == id; });
    if (!w.ending.empty() || !terms || !person || !person->alive || !incumbent) {
        if (err) *err = "请向在任阁员提出有效承诺。";
        return false;
    }
    int active = 0;
    for (const auto& deal : w.cabinet_deals) {
        if (!deal.fulfilled && !deal.broken) ++active;
        if (deal.person == id && deal.promise == promise && !deal.broken && w.day < deal.opened + 14) {
            if (err) *err = "这项承诺已经谈过。";
            return false;
        }
    }
    if (active >= 2) { if (err) *err = "已有两条承诺等待兑现。"; return false; }
    if (!spend_hours(1, err)) return false;
    const auto deal_id = "deal_" + std::to_string(w.day) + "_" + id + "_" + promise;
    const Person before = *person;
    w.cabinet_deals.push_back({deal_id, id, promise, w.day});
    person->trust = clampd(person->trust + 4, 0, 100);
    person->resentment = clampd(person->resentment - 3, 0, 100);
    const auto text = "我向" + person->short_name + "许下「" + terms->label + "」承诺，对方答应为提案出力。";
    w.toast(text); w.diary_add(text); w.phase_fact("politics", text);
    resonate("polite", &before);
    w.bump();
    return true;
}

void Sim::settle_deals(const std::string& fulfilled, const std::string& person) {
    for (auto& deal : w.cabinet_deals) {
        if (deal.fulfilled || deal.broken) continue;
        auto* member = w.person(deal.person);
        const auto* terms = deal_template(deal.promise);
        if (!terms) continue;
        const bool late = w.day >= deal.opened + 14;
        if (!late && (deal.promise != fulfilled || (!person.empty() && person != deal.person))) continue;
        deal.broken = late;
        deal.fulfilled = !late;
        if (member) {
            member->trust = clampd(member->trust + (late ? -15 : 8), 0, 100);
            if (late) member->resentment = clampd(member->resentment + 18, 0, 100);
        }
        if (late) w.add_stat("cabinet_unity", -5);
        const auto name = member ? member->short_name : deal.person;
        const auto text = late ? name + "斥责我没兑现「" + terms->label + "」的承诺。" : name + "确认「" + terms->label + "」承诺已经兑现。";
        w.toast(text); w.diary_add(text); w.phase_fact("politics", text);
    }
    std::erase_if(w.cabinet_deals, [&](const auto& deal) { return (deal.fulfilled || deal.broken) && w.day >= deal.opened + 28; });
}

void Sim::credit_deals(const std::string& kind, const std::string& payload) {
    if (kind == "production" || kind == "research") {
        if (payload == "inf_eq" || payload == "civilian" || payload == "shadow_factories") settle_deals("labour_budget");
        if (payload == "fighter" || payload == "radar_chain_home" || payload == "magnetron" || payload == "operations_research") settle_deals("air_priority");
        if (payload == "escort" || payload == "asdic" || payload == "hedgehog" || payload == "escort_carrier") settle_deals("navy_escort");
    }
}

Json Sim::deals_snapshot() const {
    Json result = Json::obj();
    result["deal_options"] = Json::arr(); result["deals_active"] = Json::arr();
    for (const auto& terms : deal_templates) {
        Json option = Json::obj();
        option["id"] = terms.id; option["label"] = terms.label; option["desc"] = terms.desc;
        option["target_hint"] = terms.hint; option["cost_note"] = "1 小时，14 天内兑现。";
        result["deal_options"].push(std::move(option));
    }
    for (const auto& deal : w.cabinet_deals) {
        const auto* terms = deal_template(deal.promise);
        if (deal.broken || !terms || w.day >= deal.opened + 14) continue;
        const auto* person = w.person(deal.person);
        Json item = Json::obj();
        item["id"] = deal.id; item["person"] = deal.person; item["person_name"] = person ? person->short_name : deal.person;
        item["promise"] = deal.promise; item["promise_zh"] = terms->label;
        item["days_left"] = deal.opened + 14 - w.day; item["fulfilled"] = deal.fulfilled;
        item["reward_zh"] = "10 天内提案阻力 −12。兑现后信任 +8。";
        item["penalty_zh"] = "违约后信任 −15、怨气 +18、内阁团结 −5。";
        result["deals_active"].push(std::move(item));
    }
    return result;
}

Json Sim::gambits_snapshot() const {
    Json result = Json::arr();
    for (const auto& gambit : gambits) {
        Json item = Json::obj();
        item["id"] = gambit.id; item["title"] = gambit.title; item["desc"] = gambit.desc;
        item["hours"] = gambit.hours; item["capital"] = gambit.capital; item["cooldown_days"] = gambit.cooldown;
        item["days_left"] = gambit_days(w, gambit);
        item["window"] = window_zh(action_window(gambit.id));
        const auto reason = gambit_reason(w, gambit);
        item["available"] = reason.empty(); item["reason"] = reason;
        item["reward_note"] = gambit.reward; item["risk_note"] = "参谋长信任下降、压力与睡眠债上升。败则失去下院支持。";
        result.push(std::move(item));
    }
    return result;
}

bool Sim::launch_gambit(const std::string& id, std::string* err) {
    for (const auto& gambit : gambits) {
        if (id != gambit.id) continue;
        const auto reason = gambit_reason(w, gambit);
        if (!reason.empty()) { if (err) *err = reason; return false; }
        if (!spend_hours(gambit.hours, err)) return false;
        w.gambit_day[id] = w.day;
        w.add_stat("political_capital", -gambit.capital);
        w.mind.day_stress += 7;
        w.mind.sleep_debt = clampd(w.mind.sleep_debt + 1.5, 0, 28);
        for (const char* chief : {"alan_brooke", "pound"}) if (auto* member = w.person(chief); member && member->alive) {
            member->trust = clampd(member->trust - 5, 0, 100);
            member->resentment = clampd(member->resentment + 4, 0, 100);
        }
        auto* theater = w.war.theater(gambit.theater);
        const auto readiness = theater ? theater->readiness : 0.5;
        const bool success = w.rng.uniform() < clampd(0.65 + readiness * 0.35 + w.mind.cognition * 0.18 - gambit.difficulty, 0.15, 0.85);
        if (success) {
            if (!w.move_crises(gambit.topic, 24)) w.move_crises("channel", 12);
            w.add_stat("national_will", id == "berlin_night_raid" ? 8 : 4);
            if (id == "norway_raid") w.war.u_boats = std::max(0, w.war.u_boats - 3);
            if (id == "balkans_flank" && theater) theater->control = clampd(theater->control + 0.12, 0, 1);
            if (id == "habakkuk_carrier") for (auto& tech : w.war.techs)
                if (tech.id == "escort_carrier") WarSim::advance_research(w, tech, 20);
        } else {
            w.add_stat("commons", -6);
            w.add_stat("generals", -4);
            w.move_crises(gambit.topic, -6);
        }
        const auto text = std::string(gambit.title) + (success ? "奏效。参谋长仍为风险大发雷霆。" : "失手。参谋长在阁议上要求说明，下院追问损失。");
        w.toast(text); w.diary_add(text); w.phase_fact("desk", text); w.bump();
        return true;
    }
    if (err) *err = "没有这项奇谋。";
    return false;
}

static Json strvec(const std::vector<std::string>& v);

static void write_box_option(Json& json, const BoxOption& option) {
    json["id"] = option.id; json["label"] = option.label; json["hint"] = option.hint;
    json["pros"] = strvec(option.pros); json["cons"] = strvec(option.cons); json["tone"] = option.tone;
    json["disabled"] = option.disabled; json["disabled_reason"] = option.disabled_reason;
    json["impact"] = Json::arr();
    for (const auto& [text, direction] : option.impact) {
        Json impact = Json::obj();
        impact["text"] = text; impact["dir"] = direction;
        json["impact"].push(std::move(impact));
    }
}

Json Sim::bulletin_snapshot() const {
    const auto& war = w.war;
    Json bulletin = Json::obj();
    bulletin["day"] = war.bulletin_day;
    bulletin["previous_bulletin_day"] = war.previous_bulletin_day;
    bulletin["casualties_yesterday"] = war.casualties_yesterday;
    bulletin["civilian_yesterday"] = war.civilian_yesterday;
    bulletin["date"] = date_str(war.bulletin_day < 0 ? w.day : war.bulletin_day);
    bulletin["casualties_today"] = war.casualties_today;
    bulletin["casualties_total"] = war.casualties_total;
    bulletin["civilian_today"] = war.civilian_today;
    bulletin["civilian_total"] = war.civilian_total;
    bulletin["enemy_losses_today"] = war.enemy_losses_today;
    bulletin["sunk_today_kt"] = war.sunk_today_kt;
    bulletin["active_battles"] = war.active_battles;
    for (auto& battle : bulletin["active_battles"].a) {
        const auto* theater = war.theater(battle["theater_id"].str());
        if (!theater) continue;
        for (auto& option : battle["interventions"].a) {
            const auto reason = WarSim::intervention_reason(w, *theater, option["id"].str());
            option["enabled"] = reason.empty();
            option["reason"] = reason;
        }
    }
    bulletin["territory_changes"] = Json::arr();
    for (auto change = war.territory_changes.rbegin(); change != war.territory_changes.rend(); ++change) {
        Json item = Json::obj();
        item["day"] = change->day; item["date"] = date_str(change->day);
        item["region_id"] = change->region_id; item["region_name"] = change->region_name;
        item["from_owner"] = change->from_owner; item["to_owner"] = change->to_owner;
        item["fell"] = change->fell; item["summary"] = change->summary;
        bulletin["territory_changes"].push(std::move(item));
    }
    std::string headline = war.bulletin_day < 0 ? "尚无已结算战报。" :
        "最新结算：盟军伤亡约 " + std::to_string(war.casualties_today) + " 人，平民伤亡约 " +
        std::to_string(war.civilian_today) + " 人。";
    if (war.previous_bulletin_day >= 0 && war.previous_bulletin_day == w.day - 1) headline = "昨日盟军伤亡约 " + std::to_string(war.casualties_yesterday) +
        " 人，平民伤亡约 " + std::to_string(war.civilian_yesterday) + " 人。";
    if (!war.active_battles.a.empty()) headline += war.active_battles.a.front()["note"].str();
    if (!war.territory_changes.empty() && w.day - war.territory_changes.back().day <= 3)
        headline += war.territory_changes.back().summary;
    bulletin["headline_note"] = headline;
    return bulletin;
}

Json Sim::directive_snapshot() const {
    const auto crises = w.crises_snapshot();
    const Json* priority = nullptr;
    auto rank = [](const Json& crisis) {
        const auto urgency = crisis["urgency"].str();
        return (urgency == "critical" ? 0 : urgency == "high" ? 1000 : 2000) + crisis["days_left"].i();
    };
    for (const auto& crisis : crises.items()) {
        if (crisis["progress"].i() >= crisis["target"].i()) continue;
        if (!priority || rank(crisis) < rank(*priority)) priority = &crisis;
    }
    Json directive = Json::obj();
    directive["steps"] = Json::arr();
    auto step = [&](const std::string& label, const std::string& room, const std::string& tab, const std::string& region = {}) {
        Json item = Json::obj();
        item["label"] = label; item["room"] = room; item["tab"] = tab;
        if (!region.empty() && w.war.region(region)) item["region_id"] = region;
        directive["steps"].push(std::move(item));
    };
    if (priority) {
        const auto id = (*priority)["id"].str();
        directive["title"] = "眼下首要：" + (*priority)["title"].str();
        for (const char* key : {"urgency", "days_left", "progress", "target"}) directive[key] = (*priority)[key];
        directive["why"] = (*priority)["summary"].str() + (*priority)["stakes"].str();
        const auto room = (*priority)["room_hint"].str();
        const auto tab = (*priority)["tab_hint"].str();
        const std::map<std::string, std::string> locations = {{"dunkirk_window", "fr_north"}, {"invasion_watch", "uk_southeast"},
            {"battle_of_britain", "uk_london"}, {"sea_lion", "uk_southeast"}, {"mediterranean_line", "mt"},
            {"north_africa_offensive", "ly_east"}, {"second_front", "fr_normandy"}, {"western_advance", "fr_normandy"},
            {"britain_divided", "uk_midlands"}};
        const auto location = locations.find(id);
        step("处理「" + (*priority)["title"].str() + "」的首要工作", room, tab, location == locations.end() ? "" : location->second);
        if (room == "cabinet" || id == "general_election") step("争取阁员支持", "cabinet", "内阁");
        else if (id == "eastern_aid") step("补足援助物资产线", "map", "生产");
        else step("调防以充实当前战线", "map", "调防");
    } else {
        const bool supply = w.war.tonnage < w.war.import_need * 16.0 || w.war.air_superiority >= 0.45;
        directive["title"] = supply ? "眼下首要：守住大西洋补给" : "眼下首要：恢复本土制空";
        directive["urgency"] = "watch";
        directive["days_left"] = 0;
        directive["progress"] = supply ? w.war.tonnage : w.war.air_superiority * 100;
        directive["target"] = supply ? w.war.import_need * 16.0 : 45.0;
        directive["why"] = supply ? "商船运力决定进口原料和前线补给。" : "制空不足会令空袭伤亡加重，海岸防线失去掩护。";
        step(supply ? "查看船团吨位和沉船" : "查看空防损失", "map", "海空");
        step(supply ? "调护航舰补大西洋缺口" : "把中队调回本土", "map", "调防");
    }
    step("批复红盒子里的紧急呈文", "map", "redbox");
    return directive;
}

bool Sim::set_posture(const std::string& id, const std::string& posture, std::string* err) {
    const auto* theater = w.war.theater(id);
    if (!theater || !w.ending.empty()) {
        if (err) *err = theater ? "战事已经结束" : "没有这个战区";
        return false;
    }
    const auto reason = WarSim::order_reason(w, *theater, posture);
    if (!reason.empty()) { if (err) *err = reason; return false; }
    if (!spend_hours(1, err) || !WarSim::set_posture(w, id, posture, err)) return false;
    WarSim::refresh_fronts(w);
    WarSim::report_battles(w);
    w.bump();
    return true;
}

bool Sim::battle_intervene(const std::string& battle_id, const std::string& theater_id,
                           const std::string& action, std::string* err) {
    WarSim::refresh_fronts(w);
    WarSim::report_battles(w);
    const auto& battles = w.war.active_battles.items();
    const auto battle = std::find_if(battles.begin(), battles.end(), [&](const auto& item) {
        return item["id"].str() == battle_id && item["theater_id"].str() == theater_id;
    });
    auto* theater = w.war.theater(theater_id);
    if (battle == battles.end() || !theater) {
        if (err) *err = "该战区没有这场活跃交战";
        return false;
    }
    const auto reason = WarSim::intervention_reason(w, *theater, action);
    if (!reason.empty()) { if (err) *err = reason; return false; }
    std::string report;
    if (action == "rush_supply") {
        --w.action_slips_left;
        w.add_stat("political_capital", -1);
        theater->readiness = clampd(theater->readiness + 0.10, 0, 1);
        report = "急运补给已签发，前线开始补充弹药。";
    } else {
        if (!spend_hours(1, err)) return false;
        if (action == "air_support") {
            for (auto& line : w.war.production) if (line.id == "fighter") line.stock -= 25;
            w.war.fighters -= 25;
            report = "紧急空军支援已出动，前线获得五天空中掩护。";
        } else {
            if (!WarSim::set_posture(w, theater_id, "hold", err)) return false;
            report = "死守指令已下达，部队转入要点防御。";
        }
    }
    theater->intervene_cd[action] = w.day + 5;
    WarSim::refresh_battle_boost(*theater, w.day);
    WarSim::refresh_fronts(w);
    WarSim::report_battles(w);
    const auto message = theater->name + "：" + report;
    w.toast(message);
    w.phase_fact("war", message);
    w.bump();
    return true;
}

bool Sim::redeploy(const std::string& asset, const std::string& from, const std::string& to, int amount, std::string* err) {
    auto* source = w.war.deployed(from);
    const auto* target = w.war.deployed(to);
    auto* available = source ? source->asset(asset) : nullptr;
    if (!w.ending.empty() || !target || !available || from == to || amount < 1 || amount > 4 || *available < amount) {
        if (err) *err = "无法调防：请检查可用战区、资产和调拨数量（1–4）。";
        return false;
    }
    if (!spend_hours(1, err)) return false;
    *available -= amount;
    const int days = from == "far_east" || to == "far_east" || from == "middle_east" || to == "middle_east" ? 4 : 3;
    // 先扣来源，记下实际扣掉的量；抵达时按同一个量补给目的战区（来回一圈净影响为零）
    const auto taken = WarSim::deployment_effect(w, from, asset, -amount);
    w.war.in_transit.push_back({"tr_" + std::to_string(++w.war.transfer_seq), asset, from, to, amount, w.day + days, -taken.first, -taken.second});
    if (to == "home" && asset == "air") settle_deals("air_priority");
    if (to == "atlantic" && asset == "escorts") settle_deals("navy_escort");
    WarSim::report_battles(w);
    const auto text = "战略预备队自" + source->name + "启程前往" + target->name + "，预计 " + std::to_string(days) + " 天抵达。";
    w.phase_fact("war", text);
    w.diary_add(text);
    w.toast(text);
    w.bump();
    return true;
}

bool Sim::use_action_slip(const std::string& kind, const std::string& id, std::string* err) {
    if (!w.ending.empty() || w.action_slips_left < 1 || w.stat("political_capital") < 1) {
        if (err) *err = "本日办结需要一张红签和一点政权资本。";
        return false;
    }
    auto spend = [&] { --w.action_slips_left; w.add_stat("political_capital", -1); ++w.acts_today; };   // 贴红签也是办公事
    std::string label;
    bool applied = false;
    if (kind == "production") {
        for (auto& line : w.war.production) if (line.id == id && line.factories > 0) {
            spend();
            line.efficiency = clampd(line.efficiency + 0.08, 0, 1);
            WarSim::credit_output(w, line, std::max(1.0, line.output * line.efficiency * w.war.raw_eff), true);
            line.tended_day = w.day;
            credit_deals(kind, id);
            label = line.name;
            applied = true;
            break;
        }
    } else if (kind == "research") {
        for (auto& tech : w.war.techs) if (tech.id == id && tech.active && !tech.done) {
            spend();
            tech.rushed++;   // 红签是赶工：进度立涨，但成不成的把握会降
            WarSim::advance_research(w, tech, 12);
            credit_deals(kind, id);
            label = tech.name;
            applied = true;
            break;
        }
    } else if (kind == "proposal") {
        for (auto& proposal : w.proposals) if (proposal.id == id && starts_with(proposal.note, "已受理")) {
            spend();
            proposal.due = std::max(w.day, proposal.due - 5);
            if (proposal.due == w.day) apply_proposal(proposal);
            label = proposal.title;
            applied = true;
            break;
        }
    } else if (kind == "intel") {
        auto* report = w.intel.find(id);
        if (report && (report->state == "pending" || report->state == "verified") && report->expires >= w.day && !report->forced_verification) {
            spend();
            report->forced_verification = true;
            report->state = "verified";
            report->verdict = report->truth ? "本日办结核实：这份情报属实。" : "本日办结核实：这份情报失实。";
            w.set_flag("intel_verified_" + report->topic);
            w.toast(report->verdict);
            w.diary_add(report->verdict);
            label = report->question;
            applied = true;
        }
    }
    if (!applied) {
        if (err) *err = "该目标当前无法贴红签。";
        return false;
    }
    const std::string text = "本日办结：「" + (label.empty() ? id : label) + "」。";
    w.toast(text);
    w.phase_fact(kind == "intel" ? "intel" : "desk", text);
    w.diary_add(text);
    w.bump();
    return true;
}

Json Sim::snapshot() const {
    const World& w = this->w;
    Json j = Json::obj();
    j["rev"] = (double)w.rev;
    Json g = Json::obj();
    g["version"] = "0.1.0"; g["lang"] = "zh-CN"; g["safe_mode"] = w.safe_mode; g["auto_daily"] = w.auto_daily; g["reduce_motion"] = w.reduce_motion;
    g["difficulty"] = w.difficulty;
    // 序章标记永远跟日期走：过了 1940-01-01 就不是序章。前端靠它隐藏战争界面，不能出现"标记说是序章、日期却是 1941"的矛盾状态。
    g["prologue"] = w.flag("prologue") && w.day < parse_date("1940-01-01");
    j["game"] = g;
    j["difficulty"] = w.difficulty;
    Json t = Json::obj();
    t["tick"] = w.tick; t["date"] = date_str(w.day); t["time"] = phase_time(w.phase); t["weekday"] = weekday_zh(w.day);
    t["day"] = w.day - w.start_day; t["day_num"] = t["day"]; t["phase"] = phase_name(w.phase); t["paused"] = w.paused; t["speed"] = w.speed;
    j["time"] = t;
    static const double clock_hours[] = {8, 13, 19, 23.5};
    static const char* clock_ranges[] = {"08:00 - 12:00", "13:00 - 18:00", "19:00 - 23:00", "23:30 - 08:00"};
    Json clock = Json::obj();
    clock["hour"] = clock_hours[w.phase & 3];
    clock["label"] = phase_zh(w.phase);
    clock["range"] = clock_ranges[w.phase & 3];
    clock["day_progress"] = ((w.phase & 3) + 1) * 0.25;
    j["phase_clock"] = clock;
    j["phase_summary"] = phase_summary_json(w);
    j["crises"] = w.crises_snapshot();
    j["action_slips_left"] = w.action_slips_left;
    j["action_slips_max"] = 2;
    j["bulletin"] = bulletin_snapshot();
    j["directive"] = directive_snapshot();
    j["cabinet"] = deals_snapshot();
    j["desk"] = desk_snapshot(*this);

    Json h = Json::obj();
    for (const char* k : {"national_will", "political_capital", "war_support", "cabinet_unity", "commons", "press", "public", "crown", "generals", "tonnage", "ic", "manpower"})
        h[k] = std::round(w.stat(k) * 10) / 10;
    j["headline"] = h;
    // 仍在生效的衰减修正：UI 要显示"来源 + 还剩几天"
    Json mods = Json::arr();
    for (auto& m : w.modifiers) {
        Json o = Json::obj();
        o["key"] = m.key; o["source"] = m.source;
        o["value"] = std::round(m.applied * 10) / 10;
        o["total"] = std::round(m.value * 10) / 10;
        o["days_left"] = std::max(0, m.until_day - w.day);
        o["days_total"] = std::max(1, m.until_day - m.start_day);
        mods.push(o);
    }
    j["modifiers"] = mods;

    const Mind& m = w.mind;
    Json mj = Json::obj();
    mj["valence"] = std::round(m.valence * 1000) / 1000; mj["activation"] = std::round(m.activation * 1000) / 1000;
    mj["episode"] = m.ep.label; mj["episode_zh"] = m.ep.zh; mj["episode_days"] = m.ep.label_days;
    mj["coping_used"] = m.coping_day == w.day;
    mj["severity"] = std::round(m.ep.severity * 100) / 100; mj["prodrome"] = m.ep.prodrome;
    mj["sleep_debt"] = std::round(m.sleep_debt * 10) / 10; mj["regularity"] = std::round(m.regularity * 100) / 100;
    mj["allostatic"] = std::round(m.allostatic * 100) / 100; mj["kindling"] = std::round(m.kindling * 100) / 100;
    mj["cognition"] = std::round(m.cognition * 100) / 100; mj["willpower"] = std::round(m.willpower * 100) / 100;
    mj["meaning"] = std::round(m.meaning * 100) / 100; mj["insight"] = std::round(m.insight * 100) / 100;
    mj["impulsivity"] = std::round(m.impulsivity * 100) / 100;
    mj["rapid_cycling"] = m.ep.rapid; mj["psychosis"] = m.ep.psychosis; mj["mixed"] = m.ep.mixed;
    mj["slots"] = m.slots; mj["slots_max"] = m.slots_max; mj["reactivity"] = std::round(m.reactivity * 100) / 100;
    mj["anhedonia"] = std::round(m.anhedonia * 100) / 100; mj["grandiosity"] = std::round(m.grandiosity * 100) / 100;
    mj["hubris"] = std::round(m.hubris * 100) / 100;
    Json effects = Json::arr();
    auto describe_effect = [&](const char* tone, const std::string& text) {
        Json entry = Json::obj();
        entry["tone"] = tone;
        entry["text"] = text;
        effects.push(entry);
    };
    if (m.is_elevated()) {
        describe_effect("good", episode_zh(m.ep.label) + "：本段办公多一小时，演说威力提高三成，提案推动力增加八点，朱笔督办更强。");
        describe_effect("warn", "缺觉时睡眠债累积得更快，自大也涨得更快。");
    } else if (m.is_low()) {
        describe_effect("bad", episode_zh(m.ep.label) + "：本段办公少一小时，至少留一小时。");
        describe_effect("good", "自大不再扭曲情报判断，核实假情报的成功率提高四分之一，与家人相处或听医生劝告更能减压。");
    } else {
        describe_effect("good", "办公时间照作息计算，演说和提案按平常发挥。");
    }
    if (hubris_bias() > 0.03) describe_effect("warn", "自大让我高估手头情报的可信度，关键消息最好核对一遍。");
    mj["play_effects"] = effects;
    Json ws = Json::arr();
    for (auto& s : m.warning_signs) { Json o = Json::obj(); o["id"] = s; o["zh"] = MindEngine::warning_zh(s); ws.push(o); }
    mj["warning_signs"] = ws;
    Json ms = Json::obj();
    ms["destiny"] = std::round(m.sources.destiny * 100) / 100; ms["duty"] = std::round(m.sources.duty * 100) / 100;
    ms["family"] = std::round(m.sources.family * 100) / 100; ms["civilization"] = std::round(m.sources.civilization * 100) / 100;
    ms["art"] = std::round(m.sources.art * 100) / 100; ms["friendship"] = std::round(m.sources.friendship * 100) / 100;
    mj["meaning_sources"] = ms;
    {
        // 基线 + 最近 30 天变化 + 归因（罗盘"近期变化"用）
        Json mb = Json::obj();
        Json md2 = Json::obj();
        for (int i = 0; i < MindEngine::kMeaningAxes; ++i) {
            const char* id = MindEngine::meaning_axis_id(i);
            mb[id] = std::round(MindEngine::meaning_base(i) * 100) / 100;
            Json d = Json::obj();
            d["delta"] = std::round(MindEngine::meaning_delta(w, i) * 1000) / 1000;
            int rday = -1;
            d["reason"] = MindEngine::meaning_reason(w, i, &rday);
            d["day"] = rday;
            md2[id] = d;
        }
        mj["meaning_sources_base"] = mb;
        mj["meaning_sources_delta"] = md2;
    }
    Json md = Json::obj();
    md["barbiturate"] = std::round(m.meds.barbiturate * 100) / 100; md["amphetamine"] = std::round(m.meds.amphetamine * 100) / 100;
    md["ect"] = m.meds.ect; md["insulin"] = m.meds.insulin; md["therapy"] = std::round(m.meds.therapy * 100) / 100;
    md["therapy_count"] = m.meds.therapy_sessions;
    md["rest_count"] = m.meds.rest_sessions;
    mj["meds"] = md;
    Json treatments = Json::arr();
    for (const auto& treatment : kTreatments) {
        const std::string reason = treatment_reason(w, treatment);
        Json entry = Json::obj();
        entry["id"] = treatment.id;
        entry["label"] = treatment.label;
        entry["hours"] = treatment_hours(w, treatment);
        entry["all_phase_hours"] = treatment.all_phase_hours;
        entry["cooldown_days"] = treatment_cooldown(w, treatment);
        entry["count"] = m.meds.*treatment.count;
        entry["window"] = window_zh(action_window(treatment.id));
        entry["available"] = reason.empty();
        entry["reason"] = reason;
        entry["effect_note"] = treatment.effect_note;
        treatments.push(entry);
    }
    mj["treatments"] = treatments;
    Json ch = Json::arr();
    size_t start = w.chart.size() > 90 ? w.chart.size() - 90 : 0;
    for (size_t i = start; i < w.chart.size(); ++i) {
        Json c = Json::obj();
        c["d"] = w.chart[i].d; c["v"] = std::round(w.chart[i].v * 1000) / 1000; c["a"] = std::round(w.chart[i].a * 1000) / 1000; c["ep"] = w.chart[i].ep;
        ch.push(c);
    }
    mj["chart"] = ch;
    j["mind"] = mj;

    Json b = Json::obj();
    b["health"] = std::round(w.body.health * 100) / 100; b["energy"] = std::round(w.body.energy * 100) / 100;
    b["alcohol"] = std::round(w.body.alcohol * 100) / 100; b["tobacco"] = std::round(w.body.tobacco * 100) / 100;
    b["heart"] = std::round(w.body.heart * 100) / 100; b["liver"] = std::round(w.body.liver * 100) / 100;
    Json ls = Json::obj();
    ls["hours"] = std::round(w.body.sleep_hours * 10) / 10; ls["quality"] = std::round(w.body.sleep_quality * 100) / 100;
    ls["bedtime"] = w.body.bedtime; ls["wake"] = w.body.wake;
    b["last_sleep"] = ls;
    j["body"] = b;

    Json sc = Json::obj();
    Json blocks = Json::arr();
    for (auto& bl : w.schedule) { Json o = Json::obj(); o["start"] = bl.start; o["end"] = bl.end; o["activity"] = bl.activity; blocks.push(o); }
    sc["blocks"] = blocks;
    sc["regularity"] = std::round(m.regularity * 100) / 100;
    sc["sleep_need"] = 7.5;
    Json acts = Json::arr();
    for (auto& a : w.activities) { Json o = Json::obj(); o["id"] = a.id; o["zh"] = a.zh; o["dur"] = a.dur; o["desc"] = a.desc; acts.push(o); }
    sc["activities"] = acts;
    j["schedule"] = sc;

    Json ppl = Json::arr();
    for (auto& p : w.people) {
        const PlaceDef* pl = nar.place(p.where);
        Json person = person_json(p, pl ? pl->zh : "");
        const auto feel = churchill_feel(p);
        person["churchill_feel"] = feel;
        const bool family = family_member(p);
        const bool deceased = person_deceased(*this, p);
        const bool unborn = person_unborn(*this, p);
        const bool foreign = person_foreign(p);
        const RelationLabel rel = relation_label(*this, p);
        // 生命周期与外事字段：前端据此隐藏未出生者、给已逝者只留生平与印章。
        person["born"] = person_born(*this, p);
        person["age"] = person_age(*this, p);
        person["deceased"] = deceased;
        person["unborn"] = unborn;
        person["foreign"] = foreign;
        person["relation_tier"] = rel.tier;
        person["relation_label"] = rel.zh;
        person["relation_tone"] = rel.tone;
        // 措辞统一：快照里不再输出网络腔的旧文案，已逝 / 未出生者不给任何关系标签。
        person["churchill_feel_zh"] = feel == "self" ? "本人" : rel.zh;
        person["is_family"] = family;
        person["recent_note"] = p.recent_note;
        Json actions = Json::arr();
        for (const auto& action : person_actions) {
            if (p.id == "churchill" || deceased || unborn) continue;
            const bool listed = action.family == family && (family || p.route);
            // 外国政要：当面动作也列出来，但一律不可用并写明理由（界面直接可读）。
            const bool foreign_blocked = foreign && p.route && action_is_in_person(action.id);
            if (!listed && !foreign_blocked) continue;
            Json item = Json::obj();
            item["id"] = action.id;
            item["label"] = action.label;
            item["hint"] = action.hint;
            item["hours"] = 1;
            item["cost_cap"] = action.cost;
            item["cooldown_left"] = action_cooldown(w, p, action);
            item["window"] = window_zh(action_window(action.id));
            const bool invite = action_is_invite(action.id);
            item["invite"] = invite;
            if (invite) item["odds"] = odds_word(invite_odds(p, action.id));
            const std::string reason = action_block(*this, p, action);
            item["available"] = reason.empty();
            item["reason"] = reason;
            actions.push(item);
        }
        person["actions"] = actions;
        ppl.push(person);
    }
    j["people"] = ppl;

    Json pol = Json::obj();
    for (const char* k : {"cabinet_unity", "commons", "press", "public", "crown", "generals", "whitehall", "opposition_threat"})
        pol[k] = std::round(w.stat(k) * 10) / 10;
    // 内阁合法性（Vic3）：数字 + 档位 + 四个来源
    {
        double cov = 0, appr = 0;
        int excess = 0, spread = 0, vacant = 0;
        double leg = w.cabinet_legitimacy(&cov, &excess, &spread, &appr, &vacant);
        pol["legitimacy"] = std::round(leg * 10) / 10;
        pol["legitimacy_tier"] = w.legitimacy_tier();
        pol["legitimacy_coverage"] = std::round(cov * 10) / 10;
        pol["legitimacy_excess"] = excess;
        pol["legitimacy_spread"] = spread;
        pol["legitimacy_vacant"] = vacant;
        pol["legitimacy_approval"] = std::round(appr * 10) / 10;
        pol["focus_mult"] = std::round(w.focus_days_mult() * 100) / 100;
        Json posts = Json::arr();
        for (auto& p : w.cabinet) {
            Json o = Json::obj();
            o["id"] = p.id; o["title"] = p.title; o["holder"] = p.holder;
            const Person* pp = p.holder.empty() ? nullptr : w.person(p.holder);
            o["holder_name"] = pp ? pp->short_name : std::string();
            o["faction"] = p.faction; o["military"] = p.military;
            Json st = Json::obj();
            for (auto& kv : p.stance) st[kv.first] = kv.second;
            o["stance"] = st;
            posts.push(o);
        }
        pol["posts"] = posts;
        Json axes = Json::arr();
        for (auto& a : w.cabinet_axes) {
            Json o = Json::obj();
            o["id"] = a.id; o["name"] = a.name; o["lo"] = a.lo; o["hi"] = a.hi;
            axes.push(o);
        }
        pol["axes"] = axes;
        // 阁员行动：每条带职位、冷却剩余、是否可用
        Json acts = Json::arr();
        for (auto& a : w.cabinet_actions) {
            Json o = Json::obj();
            o["id"] = a.id; o["name"] = a.name; o["desc"] = a.desc; o["post"] = a.post;
            o["cost"] = a.cost; o["cooldown"] = a.cooldown;
            const CabinetPost* post = nullptr;
            for (auto& p : w.cabinet) if (p.id == a.post) post = &p;
            o["post_title"] = post ? post->title : a.post;
            o["holder"] = post ? post->holder : std::string();
            const Person* pp = (post && !post->holder.empty()) ? w.person(post->holder) : nullptr;
            o["holder_name"] = pp ? pp->short_name : std::string();
            auto it2 = w.cabinet_action_day.find(a.id);
            int left = (it2 == w.cabinet_action_day.end()) ? 0 : std::max(0, a.cooldown - (w.day - it2->second));
            o["cooldown_left"] = left;
            o["window"] = window_zh(action_window(a.id));
            const std::string reason = cabinet_action_reason(a);
            o["available"] = reason.empty();
            o["reason"] = reason;
            acts.push(o);
        }
        pol["cabinet_actions"] = acts;
    }
    Json fac = Json::arr();
    auto faction = [&](const char* id, const char* name, double base, bool hostile) {
        Json f = Json::obj();
        f["id"] = id; f["name"] = name;
        double s = base + (w.flag("halifax_peace") ? 15 : 0) - (w.stat("cabinet_unity") - 50) * 0.3;
        f["strength"] = std::round(clampd(s, 0, 100) * 10) / 10; f["hostile"] = hostile || w.stat("opposition_threat") > 60;
        fac.push(f);
    };
    faction("halifax", "哈利法克斯派", 40, false);
    faction("tory_rebel", "托利党后排", 30, false);
    faction("labour_left", "工党左翼", 25, false);
    pol["factions"] = fac;
    // 派系好感记录（与上面"实力"并列：实力是席位，好感是态度）
    {
        Json fl = Json::arr();
        for (auto& fd : w.faction_defs) {
            auto it = w.factions.find(fd.id);
            if (it == w.factions.end()) continue;
            Json o = Json::obj();
            o["id"] = fd.id; o["name"] = fd.name; o["weight"] = fd.weight; o["desc"] = fd.desc;
            o["approval"] = std::round(it->second.approval * 10) / 10;
            o["tier"] = it->second.tier;
            Json led = Json::arr();
            for (auto& e : it->second.ledger) {
                Json le = Json::obj();
                le["key"] = e.key; le["label"] = e.label; le["value"] = e.value;
                le["weeks_left"] = e.expires > 0 ? std::max(0, (e.expires - w.day) / 7) : -1;
                led.push(le);
            }
            o["ledger"] = led;
            fl.push(o);
        }
        pol["faction_ledgers"] = fl;
    }
    j["politics"] = pol;

    const War& war = w.war;
    Json wj = Json::obj();
    Json th = Json::arr();
    for (const auto& theater : war.theaters) th.push(WarSim::theater_snapshot(w, theater));
    wj["theaters"] = th;
    Json fc = Json::arr();
    for (auto& x : w.focuses) {
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["desc"] = x.desc; o["branch"] = x.branch;
        o["tier"] = x.tier; o["days"] = x.days; o["state"] = w.focus_state(x);
        Json ex = Json::arr();
        for (auto& e : x.excl) ex.push(e);
        o["excl"] = ex;
        o["progress"] = x.id == w.focus_active ? w.focus_progress : 0;
        o["window"] = window_zh(action_window("start_focus"));
        const std::string reason = focus_reason(x);
        o["available"] = reason.empty();
        o["reason"] = reason;
        fc.push(o);
    }
    j["focuses"] = fc;
    Json rg = Json::arr();
    for (auto& x : war.regions) {
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["owner"] = x.owner; o["controller"] = x.controller; o["terrain"] = x.terrain;
        o["vp"] = x.vp; o["port"] = x.port; o["airbase"] = x.airbase; o["fort"] = x.fort; o["infra"] = x.infra;
        o["cx"] = std::round(x.cx); o["cy"] = std::round(x.cy); o["front"] = x.front; o["supply"] = std::round(x.supply * 100) / 100;
        rg.push(o);
    }
    wj["regions"] = rg;
    Json un = Json::arr();
    for (auto& x : war.units) {
        if (!x.active) continue;
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["type"] = x.type; o["owner"] = x.owner; o["region"] = x.region;
        o["strength"] = std::round(x.strength * 100) / 100; o["org"] = std::round(x.org * 100) / 100; o["exp"] = std::round(x.exp * 100) / 100;
        un.push(o);
    }
    wj["units"] = un;
    Json pr = Json::arr();
    for (auto& x : war.production) {
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["factories"] = x.factories; o["output"] = std::round(x.output * 10) / 10;
        o["efficiency"] = std::round(x.efficiency * 100) / 100; o["stock"] = std::round(x.stock); o["need"] = std::round(x.need);
        pr.push(o);
    }
    wj["production"] = pr;
    wj["factories_total"] = war.factories_total;
    wj["raw_eff"] = std::round(war.raw_eff * 100) / 100;
    wj["civilian_share"] = std::round(war.civilian_share * 1000) / 1000;
    wj["ration_days"] = war.ration_days;
    Json rs = Json::obj();
    rs["slots"] = war.research_slots;
    Json act = Json::arr(), av = Json::arr(), done = Json::arr(), failed = Json::arr();
    for (auto& x : war.techs) {
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["desc"] = x.desc; o["days"] = x.days;
        if (x.done) { done.push(x.id); continue; }
        o["progress"] = std::round(x.progress * 1000) / 1000;
        o["days_left"] = (int)std::ceil((1.0 - x.progress) * x.days);
        // 成不成只给档位词，不给精确概率；note 是一句话说明什么在帮它、什么在拖它
        const double odds = WarSim::research_odds(w, x);
        o["band"] = WarSim::research_band(odds);
        o["note"] = WarSim::research_note(w, x);
        o["failed"] = x.failed;
        o["failure_note"] = x.failure_note;
        o["retry_in"] = x.retry_day > w.day ? x.retry_day - w.day : 0;   // 没失败过的课题没有冷却（-1 是哨兵，不能拿来减日期）
        if (x.active) {
            o["attempts"] = x.failed + 1;
            o["rushed"] = x.rushed;
            act.push(o);
        } else {
            av.push(o);
            if (x.failed > 0) {
                Json f = Json::obj();
                f["id"] = x.id; f["name"] = x.name; f["failed"] = x.failed; f["note"] = x.failure_note;
                failed.push(f);
            }
        }
    }
    rs["active"] = act; rs["available"] = av; rs["completed"] = done; rs["failed"] = failed;
    wj["research"] = rs;
    Json nv = Json::obj();
    nv["tonnage"] = std::round(war.tonnage * 100) / 100; nv["import_need"] = war.import_need;
    nv["sinkings_week"] = std::round(war.sinkings_week * 1000) / 1000; nv["u_boats"] = war.u_boats; nv["escorts"] = war.escorts;
    Json cv = Json::arr();
    for (auto& x : war.convoys) { Json o = Json::obj(); o["id"] = x.id; o["from"] = x.from; o["to"] = x.to; o["progress"] = std::round(x.progress * 100) / 100; o["threat"] = x.threat; cv.push(o); }
    nv["convoys"] = cv;
    wj["naval"] = nv;
    Json air = Json::obj();
    air["fighters"] = std::round(war.fighters); air["bombers"] = std::round(war.bombers);
    air["losses_week"] = std::round(war.losses_week); air["raids_week"] = std::round(war.raids_week);
    air["air_superiority"] = std::round(war.air_superiority * 100) / 100;
    wj["air"] = air;
    Json dp = Json::obj();
    for (const char* k : {"usa", "ussr", "dominions", "free_france", "india", "eire", "spain", "turkey", "ultra", "intelligence", "radar", "air_defense", "imperial_integrity", "postwar_vision"})
        dp[k] = std::round(w.stat(k) * 10) / 10;
    wj["diplomacy"] = dp;
    Json da = Json::arr();
    for (auto& x : DIPLO) {
        Json o = Json::obj();
        int until = (int)w.stat(std::string("diplo_cd_") + x.id, -1);
        o["id"] = x.id; o["name"] = x.name; o["target"] = x.target; o["cost"] = x.cost;
        o["cooldown"] = until > w.day ? until - w.day : 0;   // 没发起过的行动没有冷却（-1 是哨兵）
        o["locked"] = (x.need_flag[0] != 0) && !w.flag(x.need_flag);   // need_flag 为空（首字符为 0）表示无条件
        o["attitude"] = std::round(w.stat(x.target));
        o["window"] = window_zh(action_window(x.id));
        const std::string reason = diplo_reason(x.id);
        o["available"] = reason.empty();
        o["reason"] = reason;
        da.push(o);
    }
    j["diplo_actions"] = da;
    {
        // 在办提案：给 UI 的队列
        Json ps = Json::arr();
        for (auto& p : w.proposals) {
            Json o = Json::obj();
            o["id"] = p.id; o["kind"] = p.kind; o["title"] = p.title;
            o["sponsor"] = p.sponsor; o["sponsor_name"] = p.sponsor_name;
            o["cost"] = p.cost; o["push"] = std::round(p.push * 10) / 10; o["resist"] = std::round(p.resist * 10) / 10;
            o["days_left"] = std::max(0, p.due - w.day);
            o["open"] = p.due > w.day;
            o["note"] = p.note;
            ps.push(o);
        }
        j["proposals"] = ps;
        j["proposal_slots"] = w.proposal_slots;
        j["proposal_authority"] = std::round(proposal_authority() * 10) / 10;
        {
            Json c = Json::obj();
            c["active"] = campaign_active();
            c["days_left"] = campaign_active() ? parse_date("1945-07-26") - w.day : 0;
            c["support"] = std::round(w.stat("election_support") * 10) / 10;
            c["target"] = std::round(campaign_target() * 10) / 10;
            c["need"] = 62;
            c["acted_today"] = w.stat("campaign_acted_today") >= 1;
            // 广播说错话的风险只给档位，不给精确概率
            c["gaffe_band"] = confidence_band(0.12 + 0.55 * std::max(0.0, w.mind.hubris - 0.45));
            Json cw = Json::obj(), ca = Json::obj(), cr = Json::obj();
            for (const char* kind : {"broadcast", "tour", "silence"}) {
                const std::string reason = campaign_reason(kind);
                cw[kind] = window_zh(action_window(kind));
                ca[kind] = reason.empty();
                cr[kind] = reason;
            }
            c["windows"] = cw; c["available"] = ca; c["reasons"] = cr;
            j["campaign"] = c;
        }
        j["effort"] = std::round(w.war.effort * 100) / 100;
        j["stall_days"] = w.war.stall_days;
        j["unready_days"] = w.war.unready_days;
        j["idle_days"] = w.idle_days;
        j["idle_drain"] = w.idle_days > 0 ? idle_drain(w.idle_days + 1) : 0.0;
        // 努力度对进攻节奏的倍率（1.0 = 史实速度），给 UI 展示
        j["tempo"] = std::round(clampd(1.0 + 0.45 * (w.war.effort - 0.55), 0.75, 1.25) * 100) / 100;
    }
    {
        // 情报只给档位与档词：玩家看到的是「可信度 高」「泄露风险 中」，不是精确数字。
        Json is = Json::arr();
        for (auto& x : w.intel.sources) {
            Json o = Json::obj();
            o["id"] = x.id; o["name"] = x.name; o["kind"] = x.kind; o["note"] = x.note;
            o["reliability_band"] = confidence_band(x.reliability);
            o["trust_band"] = confidence_band(x.trust);
            o["funding_steps"] = steps_of(x.funding);
            o["enabled"] = x.enabled;
            is.push(o);
        }
        Json as = Json::arr();
        for (auto& x : w.intel.assessments) {
            Json o = Json::obj();
            o["id"] = x.id; o["topic"] = x.topic; o["question"] = x.question; o["claim"] = x.claim;
            o["source"] = x.source; o["source_name"] = x.source_name;
            // 自大让你看到的情报比它实际更可信——除非你还有洞察力
            double shown = clampd(x.confidence + hubris_bias() * (1.2 - w.mind.insight), 0.05, 0.98);
            o["confidence_band"] = confidence_band(shown);
            o["date"] = date_str(x.day);
            o["expires"] = date_str(x.expires);
            o["days_left"] = x.expires - w.day;
            o["state"] = x.state;
            o["verdict"] = x.verdict;
            // 真相与效果不发给前端：玩家只能看到"断言 + 可信度"，核实之后才有 verdict
            as.push(o);
        }
        // 情报正在影响哪些战区：采信对了的余利、采信错了与错过的亏空
        Json marks = Json::arr();
        for (auto& m : w.intel.marks) {
            const Theater* t = w.war.theater(m.theater);
            if (!t) continue;
            Json o = Json::obj();
            o["theater_id"] = m.theater; o["theater_name"] = t->name; o["note"] = m.note;
            o["good"] = m.good; o["days_left"] = std::max(0, m.until - w.day);
            marks.push(o);
        }
        // 仍在生效的谍战行动（每项管六天）
        Json ops = Json::arr();
        for (const auto& op : std::vector<std::pair<const char*, const char*>>{
                 {"desk_convoy_decoy", "佯动护航航线"}, {"desk_enemy_delayed", "散布虚假登陆情报"}, {"desk_front_exposed", "封锁密码线索"}}) {
            const auto started = w.flag_day.find(op.first);
            if (started == w.flag_day.end() || !w.flag(op.first) || w.day - started->second >= 6) continue;
            Json o = Json::obj();
            o["id"] = op.first; o["label"] = op.second;
            o["note"] = op.first == std::string("desk_front_exposed") ? "前线暂时只能靠自己的眼睛" : "德军被我们引开了";
            o["days_left"] = 6 - (w.day - started->second);
            ops.push(o);
        }
        Json io = Json::obj();
        io["sources"] = is;
        io["assessments"] = as;
        io["marks"] = marks;
        io["ops"] = ops;
        io["ultra_enabled"] = w.intel.ultra_enabled;
        io["ultra_leak_band"] = leak_band(w.intel.ultra_leak);
        io["ultra_down_days"] = w.intel.ultra_down_days;
        io["double_agents"] = w.intel.double_agents;
        io["double_agents_lost"] = w.intel.double_agents_lost;
        io["spies_caught"] = w.intel.spies_caught;
        io["spies_executed"] = w.intel.spies_executed;
        io["spies_held"] = w.intel.spies_held;
        io["soe_steps"] = steps_of(w.intel.soe_funding);
        io["correct_acted"] = w.intel.correct_acted;
        io["wrong_acted"] = w.intel.wrong_acted;
        io["missed"] = w.intel.missed;
        // 洞察力够高，才看得见"你最近顺得有点多"
        io["hubris_warn"] = !w.mind.is_low() && w.mind.hubris > 0.55 && w.mind.insight > 0.6;
        Json iw = Json::obj(), ia = Json::obj(), ir = Json::obj();
        for (const char* key : {"verify", "act", "doubt", "fund", "spy", "ultra"}) {
            const std::string reason = intel_action_reason(key);
            iw[key] = window_zh(action_window(key));
            ia[key] = reason.empty();
            ir[key] = reason;
        }
        io["windows"] = iw; io["available"] = ia; io["reasons"] = ir;
        j["intel"] = io;
    }
    Json fr = Json::arr();
    for (auto& x : war.fronts) { Json o = Json::obj(); o["a"] = x.a; o["b"] = x.b; o["attacker"] = x.attacker; o["progress"] = x.progress; o["active"] = x.active; fr.push(o); }
    wj["fronts"] = fr;
    wj["deployment"] = WarSim::deployment_snapshot(w);
    j["war"] = wj;

    Json bx = Json::arr();
    for (auto x : w.box) {
        prepare_submission(x);
        Json o = Json::obj();
        o["id"] = x.id; o["title"] = x.title; o["from"] = x.from; o["date"] = x.date; o["kind"] = x.kind;
        o["urgent"] = x.urgent; o["requires_decision"] = x.requires_decision; o["scene"] = x.scene; o["read"] = x.read; o["preview"] = x.preview;
        o["body"] = x.body;
        o["allow_styles"] = o["allow_action_slip"] = allows_action_slip(x);
        o["due"] = x.due > 0 ? date_str(x.due) : "";
        o["days_left"] = x.due > 0 ? x.due - w.day : -1;
        o["hours"] = box_hours(x);
        Json os = Json::arr();
        const Person* correspondent = submission_correspondent(x);
        for (const auto& opt : x.options) {
            Json oo = Json::obj();
            write_box_option(oo, opt);
            oo["mood_fit"] = mood_fit(opt.tone, correspondent);
            oo["mood_fit_note"] = mood_fit_note(opt.tone, correspondent);
            os.push(oo);
        }
        o["options"] = os;
        bx.push(o);
    }
    j["box"] = bx;
    {
        int pend = 0;
        for (auto& b : w.box)
            if (b.requires_decision) ++pend;
        j["box_pending"] = pend;
        j["box_full"] = pend >= 8;   // 待决件满 8 份：新的呈文递不进来
    }
    j["hours_left"] = w.hours_left;
    j["hours_phase_total"] = w.hours_phase_total;
    j["hours_used_today"] = w.hours_used_today;
    j["scene"] = nar.scene_json(w);
    Json dy = Json::arr();
    for (auto& x : w.diary) { Json o = Json::obj(); o["date"] = x.date; o["text"] = x.text; dy.push(o); }
    j["diary"] = dy;
    Json ts = Json::arr();
    for (auto& x : w.toasts) ts.push(x);
    j["toasts"] = ts;
    j["toast_first"] = static_cast<double>(w.toast_first_id);   // toasts[i] 的序号 = toast_first + i
    Json en = Json::obj();
    en["current"] = w.ending;
    Json el = Json::arr();
    for (auto& e : std::vector<std::pair<const char*, const char*>>{
            {"defeat", "深渊"}, {"ending_starvation", "大西洋断供"}, {"unready", "溃散"}, {"halifax_peace", "哈利法克斯的和平"}, {"no_confidence", "弹劾"}, {"black_dog", "黑狗"},
            {"death", "殉道者"}, {"resigned", "辞职"}, {"slice_1942", "转折"}, {"slice_1943", "胜利之年"}, {"slice_survived", "不列颠守住了"}, {"slice_lost", "至暗时刻"}, {"slice_1941", "同盟"}, {"victory", "胜利者"}, {"election_defeat", "历史的丘吉尔"}}) {
        Json o = Json::obj();
        o["id"] = e.first; o["title"] = e.second; o["unlocked"] = w.ending == e.first || w.flag(std::string("end_") + e.first);
        el.push(o);
    }
    en["list"] = el;
    j["endings"] = en;
    j["flags"] = Json::obj();
    for (auto& f : w.flags) if (f.second) j["flags"][f.first] = true;
    return j;
}

// ======================= 存档 =======================
static Json strvec(const std::vector<std::string>& v) {
    Json a = Json::arr();
    for (auto& s : v) a.push(s);
    return a;
}
static std::vector<std::string> to_strvec(const Json& j) {
    std::vector<std::string> v;
    for (auto& x : j.items()) v.push_back(x.str());
    return v;
}

Json Sim::to_json() const {
    const World& w = this->w;
    Json j = Json::obj();
    j["v"] = 1;
    j["action_slips_left"] = w.action_slips_left;
    j["policy_enacted_day"] = Json::obj();
    for (const auto& [id, day] : w.policy_enacted_day) j["policy_enacted_day"][id] = day;
    j["gambit_day"] = Json::obj();
    for (const auto& [id, day] : w.gambit_day) j["gambit_day"][id] = day;
    j["cabinet_deals"] = Json::arr();
    for (const auto& deal : w.cabinet_deals) {
        Json item = Json::obj();
        item["id"] = deal.id; item["person"] = deal.person; item["promise"] = deal.promise;
        item["opened"] = deal.opened; item["fulfilled"] = deal.fulfilled; item["broken"] = deal.broken;
        j["cabinet_deals"].push(std::move(item));
    }
    j["day"] = w.day; j["phase"] = w.phase; j["tick"] = w.tick; j["paused"] = w.paused; j["speed"] = w.speed; j["start_day"] = w.start_day;
    j["safe_mode"] = w.safe_mode; j["auto_daily"] = w.auto_daily; j["reduce_motion"] = w.reduce_motion;
    j["difficulty"] = w.difficulty;
    // RNG 状态拆成两个 32 位整数存：直接存 double 会丢低 11 位（inc 超过 2^53），读档后随机流就不是原来那条
    j["rng_state"] = (double)w.rng.state; j["rng_inc"] = (double)w.rng.inc;   // 旧字段：保留给老存档读取
    j["rng_state_hi"] = (double)(w.rng.state >> 32); j["rng_state_lo"] = (double)(w.rng.state & 0xffffffffULL);
    j["rng_inc_hi"] = (double)(w.rng.inc >> 32); j["rng_inc_lo"] = (double)(w.rng.inc & 0xffffffffULL);
    j["ending"] = w.ending;
    j["phase_summary"] = phase_summary_json(w);
    j["crises"] = Json::arr();
    j["desk_ready_day"] = Json::obj();
    for (const auto* group : {&speeches, &inspections, &spy_ops})
        j["desk_ready_day"][group->cooldown] = w.desk_ready_day[group->slot];
    for (const auto& crisis : w.crises) {
        Json record = Json::obj();
        record["id"] = crisis.id;
        record["opened"] = crisis.opened;
        record["deadline"] = crisis.deadline;
        record["progress"] = crisis.progress;
        record["trend"] = crisis.trend;
        record["day_start"] = crisis.day_start;
        j["crises"].push(record);
    }
    j["pet_interact_day"] = w.pet_interact_day;
    j["hours_left"] = w.hours_left;
    j["hours_phase_total"] = w.hours_phase_total;
    j["hours_used_today"] = w.hours_used_today;
    j["last_proposal_day"] = w.last_proposal_day;
    j["acts_today"] = w.acts_today;
    j["idle_days"] = w.idle_days;
    j["idle_warned"] = w.idle_warned;
    j["sub_day"] = w.sub_day;
    j["sub_today"] = w.sub_today;
    j["sub_delivered"] = w.sub_delivered;
    j["sub_decided"] = w.sub_decided;
    j["sub_expired"] = w.sub_expired;
    Json submission_days = Json::obj();
    for (const auto& entry : w.sub_last_day) submission_days[entry.first] = entry.second;
    j["sub_last_day"] = submission_days;
    Json st = Json::obj();
    for (auto& kv : w.stats) st[kv.first] = kv.second;
    j["stats"] = st;
    Json fl = Json::obj();
    for (auto& kv : w.flags) fl[kv.first] = kv.second;
    j["flags"] = fl;
    Json fd = Json::obj();
    for (auto& kv : w.flag_day) fd[kv.first] = kv.second;
    j["flag_day"] = fd;
    Json sf = Json::obj();
    for (auto& kv : w.scene_fired_day) sf[kv.first] = kv.second;
    j["scene_fired"] = sf;
    Json dl = Json::obj();
    for (auto& kv : w.daily_last_day) dl[kv.first] = kv.second;
    j["daily_last"] = dl;
    Json db = Json::obj();
    for (auto& kv : w.daily_brief_last) db[kv.first] = kv.second;
    j["daily_brief"] = db;
    Json dp = Json::obj();
    for (auto& kv : w.diary_pick_last) dp[kv.first] = kv.second;
    j["diary_pick"] = dp;
    j["last_war_status"] = w.last_war_status;
    Json md = Json::arr();
    for (auto& m : w.modifiers) {
        Json o = Json::obj();
        o["key"] = m.key; o["source"] = m.source; o["value"] = m.value;
        o["start"] = m.start_day; o["until"] = m.until_day; o["applied"] = m.applied;
        md.push(o);
    }
    j["modifiers"] = md;

    const Mind& m = w.mind;
    Json mj = Json::obj();
    for (auto kv : std::vector<std::pair<const char*, double>>{
            {"valence", m.valence}, {"activation", m.activation}, {"sleep_debt", m.sleep_debt}, {"regularity", m.regularity},
            {"allostatic", m.allostatic}, {"kindling", m.kindling}, {"cognition", m.cognition}, {"willpower", m.willpower},
            {"meaning", m.meaning}, {"insight", m.insight}, {"impulsivity", m.impulsivity}, {"anhedonia", m.anhedonia},
            {"grandiosity", m.grandiosity}, {"reactivity", m.reactivity}, {"hubris", m.hubris}, {"slots", m.slots}, {"slots_max", m.slots_max},
            {"day_stress", m.day_stress}, {"day_loss", m.day_loss}, {"day_positive", m.day_positive}, {"day_meaning", m.day_meaning},
            {"src_destiny", m.sources.destiny}, {"src_duty", m.sources.duty}, {"src_family", m.sources.family},
            {"src_civilization", m.sources.civilization}, {"src_art", m.sources.art}, {"src_friendship", m.sources.friendship},
            {"med_barb", m.meds.barbiturate}, {"med_amph", m.meds.amphetamine}, {"med_ect", m.meds.ect}, {"med_insulin", m.meds.insulin},
            {"med_therapy", m.meds.therapy}, {"euphoria", m.euphoria}, {"ep_recovery", m.ep.recovery_days}, {"ep_last_mania_end", m.ep.last_mania_end},
            {"ep_last_dep_end", m.ep.last_dep_end}, {"ep_last_dep_start", m.ep.last_dep_start}, {"ep_last_mania_start", m.ep.last_mania_start},
            {"ep_mania_streak", m.ep.mania_streak}, {"ep_hypo_streak", m.ep.hypo_streak}, {"ep_dep_streak", m.ep.dep_streak},
            {"ep_mixed_streak", m.ep.mixed_streak}, {"ep_psych_streak", m.ep.psych_streak}, {"ep_label_days", m.ep.label_days},
            {"ep_severity", m.ep.severity}}) mj[kv.first] = kv.second;
    mj["ep_active"] = m.ep.active; mj["ep_days"] = m.ep.days; mj["ep_planned"] = m.ep.planned; mj["ep_label"] = m.ep.label;
    mj["therapy_sessions"] = m.meds.therapy_sessions;
    mj["rest_sessions"] = m.meds.rest_sessions;
    mj["last_ect_day"] = m.meds.last_ect_day;
    mj["last_insulin_day"] = m.meds.last_insulin_day;
    mj["last_rest_day"] = m.meds.last_rest_day;
    mj["last_therapy_day"] = m.meds.last_therapy_day;
    Json on = Json::arr();
    for (int d : m.ep.onsets) on.push(d);
    mj["ep_onsets"] = on;
    mj["warning_signs"] = strvec(m.warning_signs);
    j["mind"] = mj;

    const Body& b = w.body;
    Json bj = Json::obj();
    for (auto kv : std::vector<std::pair<const char*, double>>{{"health", b.health}, {"energy", b.energy}, {"alcohol", b.alcohol},
            {"tobacco", b.tobacco}, {"heart", b.heart}, {"liver", b.liver}, {"sleep_hours", b.sleep_hours}, {"sleep_quality", b.sleep_quality}})
        bj[kv.first] = kv.second;
    bj["bedtime"] = b.bedtime; bj["wake"] = b.wake;
    j["body"] = bj;

    Json sch = Json::arr();
    for (auto& x : w.schedule) { Json o = Json::obj(); o["start"] = x.start; o["end"] = x.end; o["activity"] = x.activity; sch.push(o); }
    j["schedule"] = sch;

    Json ppl = Json::arr();
    for (auto& p : w.people) {
        Json o = Json::obj();
        o["id"] = p.id; o["trust"] = p.trust; o["respect"] = p.respect; o["intimacy"] = p.intimacy; o["resentment"] = p.resentment;
        o["stage"] = p.stage; o["mood"] = p.mood; o["where"] = p.where; o["alive"] = p.alive; o["last_contact"] = p.last_contact;
        o["recent_note"] = p.recent_note;
        Json actions = Json::obj();
        for (const auto& action : p.action_day) actions[action.first] = action.second;
        o["action_day"] = actions;
        Json tr = Json::arr();
        for (auto& t : p.traits) tr.push(std::string(trait_zh(t)));
        o["traits"] = tr;
        ppl.push(o);
    }
    j["people"] = ppl;

    const War& war = w.war;
    Json wj = Json::obj();
    Json rg = Json::arr();
    for (auto& x : war.regions) { Json o = Json::obj(); o["id"] = x.id; o["controller"] = x.controller; o["front"] = x.front; o["supply"] = x.supply; rg.push(o); }
    wj["regions"] = rg;
    Json un = Json::arr();
    for (auto& x : war.units) {
        Json o = Json::obj();
        o["id"] = x.id; o["name"] = x.name; o["type"] = x.type; o["owner"] = x.owner; o["region"] = x.region;
        o["strength"] = x.strength; o["org"] = x.org; o["exp"] = x.exp; o["active"] = x.active;
        un.push(o);
    }
    wj["units"] = un;
    Json th = Json::arr();
    for (const auto& theater : war.theaters) {
        Json state = Json::obj();
        state["id"] = theater.id;
        state["posture"] = theater.posture;
        state["strength"] = theater.strength;
        state["morale"] = theater.morale;
        state["control"] = theater.control;
        state["readiness"] = theater.readiness;
        state["last_order_day"] = theater.last_order_day;
        state["last_reaffirm_day"] = theater.last_reaffirm_day;
        state["battle_boost_days"] = theater.battle_boost_days;
        state["battle_boost_val"] = theater.battle_boost_val;
        state["intervene_cd"] = Json::obj();
        for (const auto& [action, ready] : theater.intervene_cd) state["intervene_cd"][action] = ready;
        th.push(state);
    }
    wj["theaters"] = th;
    wj["last_order_day"] = war.last_order_day;
    wj["atlantic_shortage_days"] = war.atlantic_shortage_days;
    wj["submarines_sunk_today"] = war.submarines_sunk_today;
    wj["air_casualties_today"] = war.air_casualties_today;
    wj["theater_losses_today"] = Json::obj();
    for (const auto& [id, losses] : war.theater_losses_today) {
        wj["theater_losses_today"][id]["allied"] = losses.first;
        wj["theater_losses_today"][id]["axis"] = losses.second;
    }
    wj["stall_days"] = war.stall_days;       // 两条失败线的计数器必须进存档（否则读档可以把 120 天的倒计时清零）
    wj["unready_days"] = war.unready_days;
    Json pr = Json::arr();
    for (auto& x : war.production) { Json o = Json::obj(); o["id"] = x.id; o["factories"] = x.factories; o["output"] = x.output; o["efficiency"] = x.efficiency; o["stock"] = x.stock; o["tended_day"] = x.tended_day; pr.push(o); }
    wj["production"] = pr;
    wj["factories_total"] = war.factories_total;
    wj["civilian_share"] = war.civilian_share;
    wj["ration_days"] = war.ration_days;
    wj["effort"] = WarSim::effort_of(w);
    Json te = Json::arr();
    for (auto& x : war.techs) {
        Json o = Json::obj();
        o["id"] = x.id; o["progress"] = x.progress; o["active"] = x.active; o["done"] = x.done;
        o["failed"] = x.failed; o["rushed"] = x.rushed; o["retry_day"] = x.retry_day; o["failure_note"] = x.failure_note;
        te.push(o);
    }
    wj["techs"] = te;
    for (auto kv : std::vector<std::pair<const char*, double>>{{"tonnage", war.tonnage}, {"import_need", war.import_need}, {"sinkings_week", war.sinkings_week},
            {"u_boats", war.u_boats}, {"escorts", war.escorts}, {"fighters", war.fighters}, {"bombers", war.bombers},
            {"losses_week", war.losses_week}, {"raids_week", war.raids_week}, {"air_superiority", war.air_superiority},
            {"wk_sunk", war.wk_sunk}, {"wk_import", war.wk_import}, {"wk_air_losses", war.wk_air_losses}, {"wk_raids", war.wk_raids}})
        wj[kv.first] = kv.second;
    j["war"] = wj;

    Json bx = Json::arr();
    for (auto x : w.box) {
        prepare_submission(x);
        Json o = Json::obj();
        o["id"] = x.id; o["title"] = x.title; o["from"] = x.from; o["date"] = x.date; o["kind"] = x.kind; o["scene"] = x.scene;
        o["preview"] = x.preview; o["urgent"] = x.urgent; o["requires_decision"] = x.requires_decision; o["read"] = x.read;
        o["body"] = x.body;
        o["due"] = x.due;
        o["on_expire"] = x.on_expire;
        Json options = Json::arr();
        for (const auto& option : x.options) {
            Json entry = Json::obj();
            write_box_option(entry, option);
            entry["effects"] = option.effects;
            options.push(entry);
        }
        o["options"] = options;
        bx.push(o);
    }
    j["box"] = bx;
    Json dy = Json::arr();
    for (auto& x : w.diary) { Json o = Json::obj(); o["date"] = x.date; o["text"] = x.text; dy.push(o); }
    j["diary"] = dy;
    Json ch = Json::arr();
    for (auto& x : w.chart) { Json o = Json::obj(); o["d"] = x.d; o["v"] = x.v; o["a"] = x.a; o["ep"] = x.ep; ch.push(o); }
    j["chart"] = ch;
    Json ah = Json::arr();
    for (auto& a : anchor_hist) { Json o = Json::arr(); for (int k = 0; k < 5; ++k) o.push(a[k]); ah.push(o); }
    j["anchor_hist"] = ah;
    j["diary_today"] = strvec(w.diary_today);
    {
        Json ps = Json::arr();
        for (auto& p : w.proposals) {
            Json o = Json::obj();
            o["id"] = p.id; o["kind"] = p.kind; o["payload"] = p.payload; o["title"] = p.title;
            o["sponsor"] = p.sponsor; o["sponsor_name"] = p.sponsor_name;
            o["cost"] = p.cost; o["push"] = p.push; o["resist"] = p.resist;
            o["created"] = p.created; o["due"] = p.due; o["note"] = p.note;
            ps.push(o);
        }
        j["proposals"] = ps;
        j["proposal_slots"] = w.proposal_slots;
        j["proposal_seq"] = w.proposal_seq;
    }
    {
        // 情报：真相也要存（否则读档后核实结果会变）
        Json io = Json::obj();
        Json as = Json::arr();
        for (auto& x : w.intel.assessments) {
            Json o = Json::obj();
            o["id"] = x.id; o["topic"] = x.topic; o["question"] = x.question; o["claim"] = x.claim;
            o["source"] = x.source; o["source_name"] = x.source_name; o["confidence"] = x.confidence;
            o["day"] = x.day; o["expires"] = x.expires; o["truth"] = x.truth; o["state"] = x.state; o["verdict"] = x.verdict;
            o["forced_verification"] = x.forced_verification;
            o["if_true"] = x.if_true; o["if_false"] = x.if_false; o["if_missed"] = x.if_missed;
            as.push(o);
        }
        io["assessments"] = as;
        Json ss = Json::arr();
        for (auto& x : w.intel.sources) {
            Json o = Json::obj();
            o["id"] = x.id; o["trust"] = x.trust; o["funding"] = x.funding; o["reliability"] = x.reliability; o["enabled"] = x.enabled;
            ss.push(o);
        }
        io["sources"] = ss;
        Json tt = Json::obj();
        for (auto& kv : w.intel.topic_truth) tt[kv.first] = kv.second;
        io["topic_truth"] = tt;
        Json ta = Json::obj();
        for (auto& kv : w.intel.topic_asked) ta[kv.first] = kv.second;
        io["topic_asked"] = ta;
        io["ultra_leak"] = w.intel.ultra_leak; io["ultra_down_days"] = w.intel.ultra_down_days; io["ultra_enabled"] = w.intel.ultra_enabled;
        io["double_agents"] = w.intel.double_agents; io["double_agents_lost"] = w.intel.double_agents_lost;
        io["spies_caught"] = w.intel.spies_caught; io["spies_executed"] = w.intel.spies_executed; io["spies_held"] = w.intel.spies_held;
        io["soe_funding"] = w.intel.soe_funding; io["seq"] = w.intel.seq; io["last_gen_day"] = w.intel.last_gen_day;
        io["correct_acted"] = w.intel.correct_acted; io["wrong_acted"] = w.intel.wrong_acted; io["missed"] = w.intel.missed;
        Json mk = Json::arr();
        for (auto& m : w.intel.marks) {
            Json o = Json::obj();
            o["theater"] = m.theater; o["topic"] = m.topic; o["note"] = m.note; o["good"] = m.good; o["until"] = m.until;
            mk.push(o);
        }
        io["marks"] = mk;
        j["intel"] = io;
    }
    j["seen_illusts"] = strvec(w.seen_illusts);
    Json fd2 = Json::obj();
    for (auto& kv : w.focus_done) fd2[kv.first] = kv.second;
    j["focus_done"] = fd2;
    {
        Json sfe = Json::obj();
        for (auto& kv : w.scene_fired_episode) sfe[kv.first] = kv.second;
        j["scene_fired_episode"] = sfe;
    }
    j["focus_active"] = w.focus_active;
    j["focus_progress"] = w.focus_progress;
    {
        Json cad = Json::obj();
        for (auto& kv : w.cabinet_action_day) cad[kv.first] = kv.second;
        j["cabinet_action_day"] = cad;
    }
    j["focus_saved_id"] = w.focus_saved_id;
    j["focus_saved_progress"] = w.focus_saved_progress;
    j["focus_idle_days"] = w.focus_idle_days;
    // 内阁职位持有人与派系好感记录
    {
        Json cab = Json::obj();
        for (auto& p : w.cabinet) cab[p.id] = p.holder;
        j["cabinet_holders"] = cab;
        Json fjs = Json::obj();
        for (auto& kv : w.factions) {
            Json o = Json::obj();
            o["approval"] = kv.second.approval;
            o["tier"] = kv.second.tier;
            Json led = Json::arr();
            for (auto& e : kv.second.ledger) {
                Json le = Json::obj();
                le["key"] = e.key; le["label"] = e.label; le["value"] = e.value; le["expires"] = e.expires;
                led.push(le);
            }
            o["ledger"] = led;
            fjs[kv.first] = o;
        }
        j["factions"] = fjs;
    }
    j["coping_day"] = w.mind.coping_day;
    j["war"]["bulletin"] = bulletin_snapshot();
    j["war"]["deployment"] = WarSim::deployment_snapshot(w);
    j["war"]["transfer_seq"] = war.transfer_seq;
    return j;
}

bool Sim::from_json(const Json& j, std::string* err) {
    if (!j.has("v") || j["v"].i() != 1) { if (err) *err = "存档版本不兼容"; return false; }
    World& w = this->w;
    w.day = j["day"].i(); w.phase = j["phase"].i(); w.tick = j["tick"].i(); w.paused = j["paused"].boolean(); w.speed = j["speed"].i(1);
    w.start_day = j["start_day"].i(w.day);
    w.action_slips_left = std::clamp(j["action_slips_left"].i(2), 0, 2);
    w.policy_enacted_day.clear(); w.gambit_day.clear(); w.cabinet_deals.clear();
    for (const auto& [id, day] : j["policy_enacted_day"].o) w.policy_enacted_day[id] = day.i();
    for (const auto& [id, day] : j["gambit_day"].o) w.gambit_day[id] = day.i();
    for (const auto& deal : j["cabinet_deals"].items())
        if (deal["person"].str() != "churchill") w.cabinet_deals.push_back({deal["id"].str(), deal["person"].str(), deal["promise"].str(), deal["opened"].i(),
                                  deal["fulfilled"].boolean(), deal["broken"].boolean()});
    w.safe_mode = j["safe_mode"].boolean(); w.auto_daily = j["auto_daily"].boolean(); w.reduce_motion = j["reduce_motion"].boolean();
    w.difficulty = j.has("difficulty") && j["difficulty"].str() == "hard" ? "hard" : "standard";
    if (j.has("rng_state_hi")) {
        w.rng.state = ((uint64_t)(uint32_t)j["rng_state_hi"].num() << 32) | (uint64_t)(uint32_t)j["rng_state_lo"].num();
        w.rng.inc = ((uint64_t)(uint32_t)j["rng_inc_hi"].num() << 32) | (uint64_t)(uint32_t)j["rng_inc_lo"].num();
    } else {
        w.rng.state = (uint64_t)j["rng_state"].num(); w.rng.inc = (uint64_t)j["rng_inc"].num();
    }
    w.ending = j["ending"].str();
    w.phase_summary.clear();
    for (const auto& fact : j["phase_summary"].items()) w.phase_fact(fact["kind"].str(), fact["text"].str());
    w.pet_interact_day = j["pet_interact_day"].i(-1);
    w.last_proposal_day = j["last_proposal_day"].i(w.start_day);
    w.acts_today = std::max(0, j["acts_today"].i(0));
    w.could_act_today = false;
    w.idle_days = std::max(0, j["idle_days"].i(0));
    w.idle_warned = std::clamp(j["idle_warned"].i(0), 0, w.idle_days);
    w.sub_day = j["sub_day"].i(-1);
    w.sub_today = j["sub_today"].i();
    w.sub_delivered = j["sub_delivered"].i();
    w.sub_decided = j["sub_decided"].i();
    w.sub_expired = j["sub_expired"].i();
    w.sub_last_day.clear();
    for (const auto& entry : j["sub_last_day"].o) w.sub_last_day[entry.first] = entry.second.i();
    for (auto& person : w.people) { person.recent_note.clear(); person.action_day.clear(); }
    w.stats.clear();
    if (j.has("stats"))
        for (auto& kv : j["stats"].o) w.stats[kv.first] = kv.second.num();
    w.flags.clear();
    if (j.has("flags"))
        for (auto& kv : j["flags"].o) w.flags[kv.first] = kv.second.boolean();
    w.flag_day.clear();
    if (j.has("flag_day"))
        for (auto& kv : j["flag_day"].o) w.flag_day[kv.first] = kv.second.i();
    w.modifiers.clear();
    if (j.has("modifiers"))
        for (auto& e : j["modifiers"].a) {
            World::Modifier m;
            m.key = e["key"].str(); m.source = e["source"].str(); m.value = e["value"].num();
            m.start_day = e["start"].i(); m.until_day = e["until"].i(); m.applied = e["applied"].num();
            if (!m.key.empty()) w.modifiers.push_back(m);
        }
    w.scene_fired_day.clear();
    if (j.has("scene_fired"))
        for (auto& kv : j["scene_fired"].o) w.scene_fired_day[kv.first] = kv.second.i();
    w.daily_last_day.clear();
    if (j.has("daily_last"))
        for (auto& kv : j["daily_last"].o) w.daily_last_day[kv.first] = kv.second.i();
    w.daily_brief_last.clear();
    if (j.has("daily_brief"))
        for (auto& kv : j["daily_brief"].o) w.daily_brief_last[kv.first] = kv.second.i();
    w.diary_pick_last.clear();
    if (j.has("diary_pick"))
        for (auto& kv : j["diary_pick"].o) w.diary_pick_last[kv.first] = kv.second.i();
    if (j.has("last_war_status")) w.last_war_status = j["last_war_status"].str();

    const Json& mj = j["mind"];
    Mind& m = w.mind;
    auto N = [&](const char* k, double def) { return mj.has(k) ? mj[k].num() : def; };
    m.valence = N("valence", 0.1); m.activation = N("activation", 0.55); m.sleep_debt = N("sleep_debt", 1); m.regularity = N("regularity", 0.6);
    m.allostatic = N("allostatic", 0.3); m.kindling = N("kindling", 0.1); m.cognition = N("cognition", 0.86); m.willpower = N("willpower", 0.7);
    m.euphoria = N("euphoria", 0.0);
    m.meaning = N("meaning", 0.6); m.insight = N("insight", 0.8); m.impulsivity = N("impulsivity", 0.25); m.anhedonia = N("anhedonia", 0);
    m.grandiosity = N("grandiosity", 0); m.reactivity = N("reactivity", 1);
    m.hubris = N("hubris", 0.30); m.slots = (int)N("slots", 5); m.slots_max = (int)N("slots_max", 6);
    m.day_stress = N("day_stress", 0); m.day_loss = N("day_loss", 0); m.day_positive = N("day_positive", 0); m.day_meaning = N("day_meaning", 0);
    m.sources.destiny = N("src_destiny", MindEngine::meaning_base(0)); m.sources.duty = N("src_duty", MindEngine::meaning_base(1));
    m.sources.family = N("src_family", MindEngine::meaning_base(2));
    m.sources.civilization = N("src_civilization", MindEngine::meaning_base(3)); m.sources.art = N("src_art", MindEngine::meaning_base(4));
    m.sources.friendship = N("src_friendship", MindEngine::meaning_base(5));
    m.meds.barbiturate = N("med_barb", 0); m.meds.amphetamine = N("med_amph", 0); m.meds.ect = (int)N("med_ect", 0); m.meds.insulin = (int)N("med_insulin", 0);
    m.meds.therapy = N("med_therapy", 0);
    m.meds.therapy_sessions = mj["therapy_sessions"].i(static_cast<int>(std::lround(m.meds.therapy * 5.0)));
    m.meds.rest_sessions = mj["rest_sessions"].i();
    m.meds.last_ect_day = mj["last_ect_day"].i(-999);
    m.meds.last_insulin_day = mj["last_insulin_day"].i(-999);
    m.meds.last_rest_day = mj["last_rest_day"].i(-999);
    m.meds.last_therapy_day = mj["last_therapy_day"].i(-999);
    m.ep.recovery_days = (int)N("ep_recovery", 0); m.ep.last_mania_end = (int)N("ep_last_mania_end", -9999); m.ep.last_dep_end = (int)N("ep_last_dep_end", -9999);
    m.ep.last_dep_start = (int)N("ep_last_dep_start", -9999); m.ep.last_mania_start = (int)N("ep_last_mania_start", -9999);
    m.ep.mania_streak = (int)N("ep_mania_streak", 0); m.ep.hypo_streak = (int)N("ep_hypo_streak", 0); m.ep.dep_streak = (int)N("ep_dep_streak", 0);
    m.ep.mixed_streak = (int)N("ep_mixed_streak", 0); m.ep.psych_streak = (int)N("ep_psych_streak", 0); m.ep.label_days = (int)N("ep_label_days", 0);
    m.ep.severity = N("ep_severity", 0);
    m.ep.active = mj["ep_active"].str("none"); m.ep.days = mj["ep_days"].i(); m.ep.planned = mj["ep_planned"].i(); m.ep.label = mj["ep_label"].str("euthymia");
    m.ep.zh = episode_zh(m.ep.label);
    m.ep.onsets.clear();
    if (mj.has("ep_onsets"))
        for (auto& x : mj["ep_onsets"].items()) m.ep.onsets.push_back(x.i());
    // 派生标志不落存档（也不能直接调 classify：它会再给 streak 加一天）：读档后按存档里的 label 重算
    m.ep.mixed = (m.ep.label == "mixed") || (m.ep.label == "depression" && m.activation >= 0.6);
    m.ep.psychosis = (m.ep.label == "psychotic");
    m.ep.prodrome = (m.ep.label == "prodrome_mania" || m.ep.label == "prodrome_depression") ? 0.6 : 0.0;
    {
        int recent = 0;
        for (int d : m.ep.onsets)
            if (w.day - d <= 365) ++recent;
        m.ep.rapid = recent >= 4;
    }
    m.warning_signs = to_strvec(mj["warning_signs"]);

    const Json& bj = j["body"];
    w.body.health = bj["health"].num(); w.body.energy = bj["energy"].num(); w.body.alcohol = bj["alcohol"].num(); w.body.tobacco = bj["tobacco"].num();
    w.body.heart = bj["heart"].num(); w.body.liver = bj["liver"].num(); w.body.sleep_hours = bj["sleep_hours"].num(); w.body.sleep_quality = bj["sleep_quality"].num();
    w.body.bedtime = bj["bedtime"].str(); w.body.wake = bj["wake"].str();

    w.schedule.clear();
    for (auto& x : j["schedule"].items()) { ScheduleBlock b; b.start = x["start"].i(); b.end = x["end"].i(); b.activity = x["activity"].str(); w.schedule.push_back(b); }
    w.hours_phase_total = j["hours_phase_total"].i(phase_work_hours(w.phase));
    w.hours_left = j["hours_left"].i(w.hours_phase_total);
    w.hours_used_today = j["hours_used_today"].i();
    for (auto& pj : j["people"].items()) {
        Person* p = w.person(pj["id"].str());
        if (!p) continue;
        p->trust = pj["trust"].num(); p->respect = pj["respect"].num(); p->intimacy = pj["intimacy"].num(); p->resentment = pj["resentment"].num();
        p->stage = pj["stage"].i(); p->mood = pj["mood"].str(); p->where = pj["where"].str(); p->alive = pj["alive"].boolean(); p->last_contact = pj["last_contact"].i();
        p->recent_note = pj["recent_note"].str();
        for (const auto& action : pj["action_day"].o) p->action_day[action.first] = action.second.i();
    }

    const Json& wj = j["war"];
    War& war = w.war;
    const auto& bulletin = wj["bulletin"];
    war.bulletin_day = bulletin["day"].i(-1);
    war.previous_bulletin_day = bulletin["previous_bulletin_day"].i(-1);
    war.casualties_yesterday = bulletin["casualties_yesterday"].i(); war.civilian_yesterday = bulletin["civilian_yesterday"].i();
    war.casualties_today = bulletin["casualties_today"].i(); war.casualties_total = bulletin["casualties_total"].i();
    war.civilian_today = bulletin["civilian_today"].i(); war.civilian_total = bulletin["civilian_total"].i();
    war.enemy_losses_today = bulletin["enemy_losses_today"].i(); war.sunk_today_kt = bulletin["sunk_today_kt"].num();
    war.territory_changes.clear(); war.deployment.clear(); war.in_transit.clear();
    const auto& changes = bulletin["territory_changes"].items();
    for (auto change = changes.rbegin(); change != changes.rend(); ++change)
        war.territory_changes.push_back({(*change)["day"].i(), (*change)["region_id"].str(), (*change)["region_name"].str(),
            (*change)["from_owner"].str(), (*change)["to_owner"].str(), (*change)["summary"].str(), (*change)["fell"].boolean()});
    for (const auto& entry : wj["deployment"]["theaters"].items())
        war.deployment.push_back({entry["id"].str(), entry["name"].str(), entry["air"].i(), entry["escorts"].i(), entry["divisions"].i()});
    for (const auto& entry : wj["deployment"]["in_transit"].items())
        war.in_transit.push_back({entry["id"].str(), entry["asset"].str(), entry["from"].str(), entry["to"].str(),
                                 entry["amount"].i(), entry["arrival"].i(w.day + entry["days_left"].i()),
                                 entry["readiness"].num(0), entry["control"].num(0)});
    war.transfer_seq = wj["transfer_seq"].i();
    war.last_order_day = wj["last_order_day"].i(130);
    war.atlantic_shortage_days = wj["atlantic_shortage_days"].i();
    war.submarines_sunk_today = wj["submarines_sunk_today"].i();
    war.air_casualties_today = wj["air_casualties_today"].i();
    war.theater_losses_today.clear();
    for (const auto& [id, losses] : wj["theater_losses_today"].o)
        war.theater_losses_today[id] = {losses["allied"].i(), losses["axis"].i()};
    war.stall_days = wj["stall_days"].i(0);
    war.unready_days = wj["unready_days"].i(0);
    for (auto& x : wj["regions"].items()) {
        Region* r = war.region(x["id"].str());
        if (!r) continue;
        r->controller = x["controller"].str(); r->front = x["front"].boolean(); r->supply = x["supply"].num();
    }
    war.units.clear();
    for (auto& x : wj["units"].items()) {
        Unit u;
        u.id = x["id"].str(); u.name = x["name"].str(); u.type = x["type"].str(); u.owner = x["owner"].str(); u.region = x["region"].str();
        u.strength = x["strength"].num(); u.org = x["org"].num(); u.exp = x["exp"].num(); u.active = x["active"].boolean();
        war.units.push_back(u);
    }
    for (auto& x : wj["theaters"].items()) {
        Theater* t = war.theater(x["id"].str());
        if (!t) continue;
        t->posture = WarSim::canonical_posture(x["posture"].str("defend")); t->strength = x["strength"].num(); t->morale = x["morale"].num(); t->control = x["control"].num();
        if (x.has("readiness")) t->readiness = x["readiness"].num();   // 旧存档没有这一项，沿用默认 0.5
        t->last_order_day = x["last_order_day"].i(130);
        t->last_reaffirm_day = x["last_reaffirm_day"].i(-999);
        t->battle_boost_days = x["battle_boost_days"].i();
        t->battle_boost_val = x["battle_boost_val"].num();
        t->intervene_cd.clear();
        for (const auto& [action, ready] : x["intervene_cd"].o) t->intervene_cd[action] = ready.i();
    }
    for (auto& x : wj["production"].items()) {
        for (auto& p : war.production)
            if (p.id == x["id"].str()) { p.factories = x["factories"].i(); p.output = x["output"].num(); p.efficiency = x["efficiency"].num(); p.stock = x["stock"].num(); p.tended_day = x["tended_day"].i(-9999); }
    }
    // 旧存档没有民用品线：补上，并把工厂总数与占比重新算一遍
    {
        bool has_civ = false;
        for (auto& p : war.production) if (p.id == "civilian") has_civ = true;
        if (!has_civ) war.production.push_back({"civilian", "民用品", 6, 6, 0.85, 0, 0});
        if (wj.has("factories_total")) war.factories_total = wj["factories_total"].i(36);
        else WarSim::refresh_factory_pool(w);
        for (auto& p : war.production) p.output = WarSim::production_output(p.id, p.factories);
        WarSim::refresh_civilian_share(w);
        war.ration_days = wj.has("ration_days") ? wj["ration_days"].i(0) : 0;
    }
    for (auto& x : wj["techs"].items()) {
        for (auto& t : war.techs)
            if (t.id == x["id"].str()) {
                t.progress = x["progress"].num(); t.active = x["active"].boolean(); t.done = x["done"].boolean();
                t.failed = x["failed"].i(); t.rushed = x["rushed"].i(); t.retry_day = x["retry_day"].i(-1); t.failure_note = x["failure_note"].str();
            }
    }
    war.tonnage = wj["tonnage"].num(); war.import_need = wj["import_need"].num(); war.sinkings_week = wj["sinkings_week"].num();
    war.u_boats = wj["u_boats"].i(); war.escorts = wj["escorts"].i(); war.fighters = wj["fighters"].num(); war.bombers = wj["bombers"].num();
    war.losses_week = wj["losses_week"].num(); war.raids_week = wj["raids_week"].num(); war.air_superiority = wj["air_superiority"].num();
    war.wk_sunk = wj["wk_sunk"].num(); war.wk_import = wj["wk_import"].num(); war.wk_air_losses = wj["wk_air_losses"].num(); war.wk_raids = wj["wk_raids"].num();

    w.box.clear();
    for (auto& x : j["box"].items()) {
        BoxItem b;
        b.id = x["id"].str(); b.title = x["title"].str(); b.from = x["from"].str(); b.date = x["date"].str(); b.kind = x["kind"].str(); b.scene = x["scene"].str();
        if (starts_with(b.id, "sub_family")) b.kind = "family";
        if (starts_with(b.id, "sub_doctor")) b.kind = "doctor";
        b.preview = x["preview"].str(); b.urgent = x["urgent"].boolean(); b.requires_decision = x["requires_decision"].boolean(); b.read = x["read"].boolean();
        b.body = x["body"].str();
        b.due = x["due"].i();
        b.on_expire = x["on_expire"].str();
        for (const auto& option : x["options"].items()) {
            auto& entry = b.options.emplace_back(option["id"].str(), option["label"].str(), option["hint"].str(),
                option["effects"].str(), to_strvec(option["pros"]), to_strvec(option["cons"]), option["tone"].str());
            entry.disabled = option["disabled"].boolean();
            entry.disabled_reason = option["disabled_reason"].str();
            for (const auto& impact : option["impact"].items())
                entry.impact.emplace_back(impact["text"].str(), impact["dir"].str());
        }
        if (b.requires_decision && b.scene.empty() && b.options.empty() && starts_with(b.id, "sub_")) continue;
        w.box.push_back(b);
    }
    w.diary.clear();
    for (auto& x : j["diary"].items()) { DiaryEntry e; e.date = x["date"].str(); e.text = x["text"].str(); w.diary.push_back(e); }
    w.chart.clear();
    for (auto& x : j["chart"].items()) { ChartPoint c; c.d = x["d"].str(); c.v = x["v"].num(); c.a = x["a"].num(); c.ep = x["ep"].str(); w.chart.push_back(c); }
    anchor_hist.clear();
    for (auto& x : j["anchor_hist"].items()) {
        std::array<int, 5> a{};
        for (size_t k = 0; k < x.items().size() && k < 5; ++k) a[k] = x.items()[k].i();
        anchor_hist.push_back(a);
    }
    w.diary_today = to_strvec(j["diary_today"]);
    w.proposals.clear();
    if (j.has("proposals"))
        for (auto& x : j["proposals"].items()) {
            Proposal p;
            p.id = x["id"].str(); p.kind = x["kind"].str(); p.payload = x["payload"].str(); p.title = x["title"].str();
            p.sponsor = x["sponsor"].str(); p.sponsor_name = x["sponsor_name"].str();
            p.cost = x["cost"].i(); p.push = x["push"].num(); p.resist = x["resist"].num();
            p.created = x["created"].i(); p.due = x["due"].i(); p.note = x["note"].str();
            w.proposals.push_back(p);
        }
    if (j.has("proposal_slots")) w.proposal_slots = j["proposal_slots"].i(3);
    if (j.has("intel")) {
        Intel& in = w.intel;
        in.assessments.clear();
        for (auto& x : j["intel"]["assessments"].items()) {
            Assessment a;
            a.id = x["id"].str(); a.topic = x["topic"].str(); a.question = x["question"].str(); a.claim = x["claim"].str();
            a.source = x["source"].str(); a.source_name = x["source_name"].str(); a.confidence = x["confidence"].num();
            a.day = x["day"].i(); a.expires = x["expires"].i(); a.truth = x["truth"].boolean(); a.state = x["state"].str(); a.verdict = x["verdict"].str();
            a.forced_verification = x["forced_verification"].boolean();
            a.if_true = x["if_true"].str(); a.if_false = x["if_false"].str(); a.if_missed = x["if_missed"].str();
            in.assessments.push_back(a);
        }
        for (auto& x : j["intel"]["sources"].items()) {
            IntelSource* src = in.source(x["id"].str());
            if (!src) continue;
            src->trust = x["trust"].num(); src->funding = x["funding"].num(); src->reliability = x["reliability"].num(); src->enabled = x["enabled"].boolean();
        }
        for (auto& kv : j["intel"]["topic_truth"].o) in.topic_truth[kv.first] = kv.second.boolean();
        for (auto& kv : j["intel"]["topic_asked"].o) in.topic_asked[kv.first] = kv.second.i();
        const Json& io = j["intel"];
        in.ultra_leak = io["ultra_leak"].num(); in.ultra_down_days = io["ultra_down_days"].i(); in.ultra_enabled = io["ultra_enabled"].boolean();
        in.double_agents = io["double_agents"].i(); in.double_agents_lost = io["double_agents_lost"].i();
        in.spies_caught = io["spies_caught"].i(); in.spies_executed = io["spies_executed"].i(); in.spies_held = io["spies_held"].i();
        in.soe_funding = io["soe_funding"].num(); in.seq = io["seq"].i(); in.last_gen_day = io["last_gen_day"].i();
        in.correct_acted = io["correct_acted"].i(); in.wrong_acted = io["wrong_acted"].i(); in.missed = io["missed"].i();
        in.marks.clear();
        for (auto& x : io["marks"].items()) {
            IntelMark m;
            m.theater = x["theater"].str(); m.topic = x["topic"].str(); m.note = x["note"].str(); m.good = x["good"].boolean(); m.until = x["until"].i();
            if (!m.theater.empty()) in.marks.push_back(m);
        }
    }
    if (j.has("proposal_seq")) w.proposal_seq = j["proposal_seq"].i(0);
    w.seen_illusts = to_strvec(j["seen_illusts"]);
    w.focus_done.clear();
    if (j.has("focus_done"))
        for (auto& kv : j["focus_done"].o) w.focus_done[kv.first] = kv.second.boolean();
    if (j.has("scene_fired_episode"))
        for (auto& kv : j["scene_fired_episode"].o) w.scene_fired_episode[kv.first] = kv.second.i();
    w.focus_active = j["focus_active"].str("");
    w.focus_progress = j["focus_progress"].i(0);
    if (j.has("cabinet_action_day"))
        for (auto& kv : j["cabinet_action_day"].o) w.cabinet_action_day[kv.first] = kv.second.i();
    w.focus_saved_id = j["focus_saved_id"].str("");
    w.focus_saved_progress = j["focus_saved_progress"].i(0);
    w.focus_idle_days = j["focus_idle_days"].i(0);
    // 内阁与派系：定义从 cabinet.json 重新加载（init 已做），这里只恢复状态
    if (j.has("cabinet_holders"))
        for (auto& kv : j["cabinet_holders"].o)
            for (auto& p : w.cabinet)
                if (p.id == kv.first) p.holder = kv.second.str();
    if (j.has("factions"))
        for (auto& kv : j["factions"].o) {
            auto it = w.factions.find(kv.first);
            if (it == w.factions.end()) continue;
            it->second.approval = kv.second["approval"].num(50);
            it->second.tier = kv.second["tier"].i(2);
            it->second.ledger.clear();
            for (auto& le : kv.second["ledger"].items()) {
                LedgerEntry e;
                e.key = le["key"].str(); e.label = le["label"].str(); e.value = le["value"].num(); e.expires = le["expires"].i(0);
                it->second.ledger.push_back(e);
            }
        }
    w.mind.coping_day = j["coping_day"].i(-1);
    w.crises.clear();
    for (const auto* group : {&speeches, &inspections, &spy_ops})
        w.desk_ready_day[group->slot] = j["desk_ready_day"][group->cooldown].i(w.day);
    for (const auto& record : j["crises"].items()) {
        const double progress = clampd(record["progress"].num(), 0, 125);
        w.crises.push_back({record["id"].str(), record["opened"].i(), record["deadline"].i(), progress,
                           clampd(record["trend"].num(), -125, 125), clampd(record["day_start"].num(progress), 0, 125)});
    }
    normalize();   // 读档后校正：旧存档可能带着与日期矛盾的序章标记
    WarSim::restore_eastern_front(w);
    WarSim::refresh_fronts(w);
    WarSim::init_deployment(w);
    WarSim::report_battles(w);
    migrate_submissions(j);
    war.effort = WarSim::effort_of(w);
    nar.close(w);
    w.bump();
    return true;
}

namespace {

const std::array<std::string, 14> save_slots = {"auto", "quick", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};

std::string slot_path(const Sim& sim, const std::string& slot, std::string* err = nullptr) {
    if (std::find(save_slots.begin(), save_slots.end(), slot) == save_slots.end()) {
        if (err) *err = "存档槽无效";
        return "";
    }
    return path_join(sim.save_dir.empty() ? path_join(sim.root, "saves") : sim.save_dir, slot + ".json");
}

std::string save_timestamp(std::time_t when) {
    const std::tm* local = std::localtime(&when);
    char text[32];
    return local && std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", local) ? text : "";
}

std::string legacy_timestamp(const std::string& path) {
    std::error_code ec;
    const auto modified = std::filesystem::last_write_time(path, ec);
    if (ec) return "";
    const auto adjusted = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        modified - decltype(modified)::clock::now() + std::chrono::system_clock::now());
    return save_timestamp(std::chrono::system_clock::to_time_t(adjusted));
}

std::optional<Json> read_save(const std::string& path, std::string* err = nullptr) {
    bool ok = false;
    const std::string text = read_file(path, &ok);
    if (!ok) { if (err) *err = "存档不存在或无法读取"; return std::nullopt; }
    const auto save = Json::parse(text);
    if (!save || (*save)["day"].type != Json::Num || (*save)["v"].i() != 1) {
        if (err) *err = "存档损坏或版本不兼容";
        return std::nullopt;
    }
    return save;
}

bool write_save(const std::string& path, const Json& save, std::string* err) {
    const std::string temp = path + ".tmp";
    std::error_code ec;
    if (write_file(temp, save.dump())) {
        std::filesystem::rename(temp, path, ec);
        if (!ec) return true;
    }
    std::filesystem::remove(temp, ec);
    if (err) *err = "无法写入存档";
    return false;
}

int pending_box_count(const Json& box) {
    return static_cast<int>(std::count_if(box.items().begin(), box.items().end(), [](const Json& item) {
        return item["requires_decision"].boolean();
    }));
}

double legacy_effort(const World& world, const Json& state) {
    const Json& saved_war = state["war"];
    if (saved_war.has("effort")) return saved_war["effort"].num();
    World restored;
    restored.war.tonnage = saved_war["tonnage"].num();
    restored.war.air_superiority = saved_war["air_superiority"].num();
    for (const auto& entry : saved_war["theaters"].items()) {
        const auto* theater = world.war.theater(entry["id"].str());
        if (!theater) continue;
        auto copy = *theater;
        copy.readiness = entry["readiness"].num(0.5);
        restored.war.theaters.push_back(copy);
    }
    for (const auto& entry : saved_war["production"].items()) {
        const std::string id = entry["id"].str();
        const auto line = std::find_if(world.war.production.begin(), world.war.production.end(),
                                       [&](const ProdLine& candidate) { return candidate.id == id; });
        if (line == world.war.production.end()) continue;
        auto copy = *line;
        const double scale = clampd(1.0 + 0.00045 * (state["day"].i() - 130), 1.0, 2.4);
        copy.stock = entry["stock"].num();
        copy.need = copy.id == "fighter" ? std::max(1200.0, copy.base_need * scale * 1.15) : copy.base_need * scale;
        restored.war.production.push_back(copy);
    }
    return WarSim::effort_of(restored);
}

}  // namespace

bool Sim::save(const std::string& slot, std::string* err, const Json& metadata) const {
    const std::string path = slot_path(*this, slot, err);
    if (path.empty()) return false;
    make_dirs(save_dir.empty() ? path_join(root, "saves") : save_dir);
    Json state = to_json();
    Json meta = Json::obj();
    for (const char* field : {"label", "note", "room"}) meta[field] = metadata[field].str();
    meta["saved_at"] = save_timestamp(std::time(nullptr));
    state["meta"] = meta;
    Json summary = Json::obj();
    summary["date"] = date_str(w.day);
    summary["phase"] = phase_name(w.phase);
    summary["day_num"] = w.day - w.start_day;
    summary["headline"] = std::round(w.stat("national_will"));
    summary["effort"] = WarSim::effort_of(w);
    summary["episode"] = w.mind.ep.label;
    summary["pending_box"] = pending_box_count(state["box"]);
    summary["political_capital"] = w.stat("political_capital");
    state["summary"] = summary;
    return write_save(path, state, err);
}

bool Sim::load(const std::string& slot, std::string* err) {
    const std::string path = slot_path(*this, slot, err);
    if (path.empty()) return false;
    const auto state = read_save(path, err);
    if (!state) return false;
    // 事务式读档：from_json 是就地改写世界的，中途失败或抛异常会留下半加载的状态，
    // 玩家既没读上档、也没保住原来那一局。先备份，失败就原样恢复。
    World backup = w;
    const auto hist_backup = anchor_hist;
    try {
        if (from_json(*state, err)) return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("存档损坏：") + e.what();
    } catch (...) {
        if (err) *err = "存档损坏";
    }
    w = backup;
    anchor_hist = hist_backup;
    nar.close(w);
    return false;
}

bool Sim::delete_save(const std::string& slot, std::string* err) const {
    const std::string path = slot_path(*this, slot, err);
    if (path.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::remove(path, ec)) {
        if (err) *err = ec ? "无法删除存档" : "存档不存在";
        return false;
    }
    return true;
}

bool Sim::rename_save(const std::string& slot, const Json& metadata, std::string* err) const {
    const std::string path = slot_path(*this, slot, err);
    if (path.empty()) return false;
    auto state = read_save(path, err);
    if (!state) return false;
    Json& meta = (*state)["meta"];
    if (!meta.has("saved_at")) meta["saved_at"] = legacy_timestamp(path);
    for (const char* field : {"label", "note"})
        if (metadata[field].type == Json::Str) meta[field] = metadata[field];
    return write_save(path, *state, err);
}

Json Sim::list_saves() const {
    Json slots = Json::arr();
    for (const auto& slot : save_slots) {
        const std::string path = slot_path(*this, slot);
        const auto state = read_save(path);
        static const Json empty;
        const Json& data = state ? *state : empty;
        const Json& meta = data["meta"];
        const Json& summary = data["summary"];
        const int day = data["day"].i();
        Json item = Json::obj();
        item["slot"] = slot;
        item["empty"] = !state.has_value();
        item["label"] = meta["label"].str();
        item["note"] = meta["note"].str();
        item["room"] = meta["room"].str();
        item["saved_at"] = meta.has("saved_at") ? meta["saved_at"].str() : state ? legacy_timestamp(path) : "";
        item["date"] = state ? summary["date"].str(date_str(day)) : "";
        item["phase"] = state ? summary["phase"].str(phase_name(data["phase"].i())) : "";
        item["day_num"] = summary["day_num"].i(day - data["start_day"].i(day));
        item["headline"] = summary["headline"].num(std::round(data["stats"]["national_will"].num()));
        item["effort"] = summary.has("effort") ? summary["effort"].num() : state ? legacy_effort(w, data) : 0.0;
        item["episode"] = summary["episode"].str(data["mind"]["ep_label"].str());
        item["pending_box"] = summary["pending_box"].i(pending_box_count(data["box"]));
        item["political_capital"] = summary["political_capital"].num(data["stats"]["political_capital"].num());
        slots.push(item);
    }
    return slots;
}

}  // namespace dh
