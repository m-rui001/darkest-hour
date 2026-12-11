// world.cpp — 默认状态、人物加载、DSL 路径读写
#include "world.hpp"
#include "war.hpp"

#include <cstdio>

#include <algorithm>
#include <set>

namespace dh {

std::string episode_zh(const std::string& k) {
    if (k == "euthymia") return "正常";
    if (k == "prodrome_mania") return "躁狂先兆";
    if (k == "prodrome_depression") return "抑郁先兆";
    if (k == "hypomania") return "轻躁狂";
    if (k == "mania") return "躁狂";
    if (k == "depression") return "抑郁";
    if (k == "mixed") return "混合状态";
    if (k == "recovery") return "恢复期";
    if (k == "psychotic") return "精神病性发作";
    return k;
}

Person* World::person(const std::string& id) {
    for (auto& p : people)
        if (p.id == id) return &p;
    return nullptr;
}
const Person* World::person(const std::string& id) const {
    for (auto& p : people)
        if (p.id == id) return &p;
    return nullptr;
}
bool World::flag(const std::string& n) const {
    auto it = flags.find(n);
    return it != flags.end() && it->second;
}
void World::set_flag(const std::string& n, bool v) {
    flags[n] = v;
    flag_day[n] = day;
}
double World::stat(const std::string& n, double def) const {
    auto it = stats.find(n);
    return it == stats.end() ? def : it->second;
}
static bool bounded_stat(const std::string& n) {
    static const char* k[] = {"national_will", "political_capital", "war_support", "cabinet_unity", "commons", "press", "public",
                              "crown", "generals", "whitehall", "opposition_threat", "imperial_integrity", "postwar_vision",
                              "usa", "ussr", "dominions", "free_france", "india", "eire", "spain", "turkey", "ultra",
                              "intelligence", "radar", "air_defense", "deception", "soe", "will_zero_days", "psych_days", "severe_dep_days",
                              "war_weariness"};
    for (auto x : k)
        if (n == x) return true;
    return false;
}

void World::set_stat(const std::string& n, double v) {
    const double out = bounded_stat(n) ? clampd(v, 0, 100) : v;
    if (n == "political_capital" && std::getenv("DH_LOG_CAPITAL"))   // 平衡诊断：谁在动资本
        std::fprintf(stderr, "[capital] %s set %.2f -> %.2f\n", date_str(day).c_str(), stat(n), out);
    stats[n] = out;
}
void World::add_stat(const std::string& n, double dv) { set_stat(n, stat(n) + dv); }

// ---- 衰减修正 ----
void World::add_modifier(const std::string& key, double value, int days, const std::string& source) {
    if (days <= 0 || value == 0) return;
    // 同一来源只留一条：新的覆盖旧的（旧的那份先撤回，再按新值重算）
    for (auto& m : modifiers) {
        if (m.key == key && m.source == source) {
            add_stat(key, -m.applied);
            m.value = value; m.start_day = day; m.until_day = day + days; m.applied = 0;
            tick_modifiers();
            return;
        }
    }
    Modifier m;
    m.key = key; m.source = source; m.value = value; m.start_day = day; m.until_day = day + days; m.applied = 0;
    modifiers.push_back(m);
    tick_modifiers();
}

void World::clear_modifier(const std::string& key, const std::string& source) {
    for (auto it = modifiers.begin(); it != modifiers.end();) {
        if (it->key == key && (source.empty() || it->source == source)) {
            add_stat(key, -it->applied);
            it = modifiers.erase(it);
        } else ++it;
    }
}

void World::tick_modifiers() {
    for (auto it = modifiers.begin(); it != modifiers.end();) {
        int total = it->until_day - it->start_day;
        int left = it->until_day - day;
        double want = (left <= 0 || total <= 0) ? 0.0 : it->value * (double)left / (double)total;
        double delta = want - it->applied;
        if (delta != 0) {
            // 记真实生效的量：数值被 0–100 夹住时不能按"理论值"记录，否则衰减时会把没扣掉的补回去
            double before = stat(it->key);
            add_stat(it->key, delta);
            it->applied += stat(it->key) - before;
        }
        if (left <= 0) it = modifiers.erase(it);
        else ++it;
    }
}

double World::modifier_sum(const std::string& key) const {
    double s = 0;
    for (auto& m : modifiers) if (m.key == key) s += m.applied;
    return s;
}
void World::toast(const std::string& t) {
    toasts.push_back(t);
    if (toasts.size() > 8) { toasts.erase(toasts.begin()); ++toast_first_id; }
}
void World::phase_fact(const std::string& kind, const std::string& text) {
    if (text.empty()) return;
    for (const auto& fact : phase_summary)
        if (fact.kind == kind && fact.text == text) return;
    if (phase_summary.size() >= 5) phase_summary.erase(phase_summary.begin());
    phase_summary.push_back({kind, text});
}
void World::purge_stale_box() {
    std::vector<BoxItem> keep;
    keep.reserve(box.size());
    for (auto& b : box) {
        int d = parse_date(b.date);
        if (!b.requires_decision) {
            // 放了两周没人看的抄送件（晨报等）直接清掉
            if (d != -1 && day - d > 14) continue;   // parse_date 对 1940 年以前的日期返回负数，不能用 d > 0 判断
        } else if (d != -1 && day - d > 365) {
            // 剧本跳了年份（序章 → 1940）：待决件留着，但要重新落款，
            // 否则开局那几份提案会一直标着 1921 年的日期、期限也算错。
            b.date = date_str(day);
            b.due = day + 5;
        }
        keep.push_back(b);
    }
    box = keep;
}

void World::diary_add(const std::string& t) {
    if (!t.empty()) diary_today.push_back(t);
}
void World::diary_pick(const std::string& set) {
    std::vector<std::string> opts;
    size_t pos = 0;
    while (pos <= set.size()) {
        size_t bar = set.find('|', pos);
        std::string t = trim(set.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos));
        if (!t.empty()) opts.push_back(t);
        if (bar == std::string::npos) break;
        pos = bar + 1;
    }
    if (opts.empty()) return;
    if (opts.size() == 1) { diary_add(opts[0]); return; }
    std::string key = std::to_string(std::hash<std::string>{}(set));
    int last = diary_pick_last.count(key) ? diary_pick_last[key] : -1;
    int n = (int)opts.size();
    int idx = (int)(rng.uniform() * n) % n;
    if (idx == last) idx = (idx + 1) % n;
    diary_pick_last[key] = idx;
    diary_add(opts[idx]);
}

Region* War::region(const std::string& id) {
    for (auto& r : regions)
        if (r.id == id) return &r;
    return nullptr;
}
const Region* War::region(const std::string& id) const {
    for (auto& r : regions)
        if (r.id == id) return &r;
    return nullptr;
}
Unit* War::unit(const std::string& id) {
    for (auto& u : units)
        if (u.id == id) return &u;
    return nullptr;
}
Theater* War::theater(const std::string& id) {
    for (auto& t : theaters)
        if (t.id == id) return &t;
    return nullptr;
}
const Theater* War::theater(const std::string& id) const {
    for (const auto& theater : theaters)
        if (theater.id == id) return &theater;
    return nullptr;
}
int War::count_units(const std::string& owner, const std::string& reg) const {
    int n = 0;
    for (auto& u : units)
        if (u.active && u.owner == owner && u.region == reg) ++n;
    return n;
}
double War::units_strength(const std::string& owner, const std::string& reg) const {
    double s = 0;
    for (auto& u : units)
        if (u.active && u.owner == owner && u.region == reg) s += u.strength * (0.5 + 0.5 * u.org);
    return s;
}

// ---------------- 默认状态 ----------------
namespace {

struct CrisisDef {
    const char* id;
    const char* title;
    const char* topic;
    int start, end, window;
    const char* summary;
    const char* stakes;
    const char* room;
    const char* tab;
};

const CrisisDef crisis_defs[] = {
    {"dunkirk_window", "敦刻尔克撤退窗口", "channel", parse_date("1940-05-10"), parse_date("1940-06-05"), 26,
     "若法军的防线再裂开一道口子，我就得从海峡这头找船，把远征军接回来。",
     "撤退失败将折损远征军和国家意志。", "map", "战区"},
    {"cabinet_peace", "内阁主和派暗流", "politics", parse_date("1940-05-10"), parse_date("1940-07-01"), 26,
     "哈利法克斯又提起意大利人。我得让同僚明白，开口问价就已经让了一步。",
     "主和派占上风将削弱内阁团结与下院支持。", "cabinet", "内阁"},
    {"invasion_watch", "海峡入侵警报", "channel", parse_date("1940-06-05"), parse_date("1940-07-01"), 26,
     "从敦刻尔克带回来的是人，重炮还在法国。我得先看看肯特郡有多少枪可用。",
     "海岸防备失利将损伤本土战区准备度与国家意志。", "map", "战区"},
    {"battle_of_britain", "不列颠空战", "air", parse_date("1940-07-01"), parse_date("1941-01-01"), 35,
     "道丁说他还有飞机，缺的是飞行员。我不能再拿中队去填我在地图上画的窟窿。",
     "空防失守将削弱制空权与国家意志。", "map", "海空"},
    {"sea_lion", "海狮警报", "channel", parse_date("1940-07-01"), parse_date("1941-01-01"), 42,
     "我想知道德国人把驳船凑到了哪里，也想知道岸上的守军能不能熬到海军赶来。",
     "海岸防备失利将损伤本土战区准备度与国家意志。", "map", "战区"},
    {"mediterranean_line", "地中海补给告急", "med", parse_date("1941-01-01"), parse_date("1942-01-01"), 35,
     "马耳他又报缺油。我拨船之前，得问问亚历山大港还能抽得出几艘护航舰。",
     "补给失利将削弱地中海战备和马耳他的储备。", "map", "战区"},
    {"eastern_aid", "东线援助承诺", "aid", parse_date("1941-06-22"), parse_date("1942-01-01"), 40,
     "我答应莫斯科的是坦克，贺电他们不收。得趁船队还有空舱，把承诺装上去。",
     "援助失约将损害英苏关系与同盟信心。", "map", "外交"},
    {"north_africa_offensive", "北非反攻窗口", "med", parse_date("1942-01-01"), parse_date("1943-01-01"), 35,
     "我想尽快看到装甲部队向西开拔，可先得弄清油罐车能不能跟上。",
     "反攻筹备失利将削弱中东战区战备与国家意志。", "map", "战区"},
    {"second_front", "第二战场筹备", "landing", parse_date("1943-01-01"), parse_date("1944-06-06"), 40,
     "美国人要我给出日期。我先要一张能兑现的登陆艇清单，再答应他们哪一天渡海。",
     "筹备失利将拖累登陆准备和盟军协调。", "map", "战区"},
    {"western_advance", "西线推进与补给", "landing", parse_date("1944-06-06"), parse_date("1945-01-01"), 35,
     "既然滩头站稳了，我就要知道港口何时能卸下足够的油，让先头部队继续走。",
     "推进失利将挫伤西线战备与国家意志。", "map", "战区"},
    {"atlantic_lifeline", "大西洋吨位生命线", "sea", parse_date("1940-05-10"), parse_date("1945-05-09"), 35,
     "我手头这张沉船清单比炮兵的战报还长。下一个船队进不了港，工厂就得停班。",
     "航路失守将折损商船吨位并打击国家意志。", "map", "海空"},
    {"war_end", "终战与复员安排", "landing", parse_date("1945-01-01"), parse_date("1946-01-01"), 42,
     "我得催着打完这仗，也得预备让带枪去了六年的那些人回家。",
     "安排失当将削弱战备与复员期间的国家意志。", "map", "战区"},
    {"general_election", "战后大选", "politics", parse_date("1945-01-01"), parse_date("1945-07-26"), 35,
     "我知道这几年下院为什么听我的。等士兵们回家，他们会问我房子和工作怎么办。",
     "拉票失利将损伤选民支持与下院声望。", "map", "竞选"},
    {"postwar_reconstruction", "战后复建", "politics", parse_date("1945-07-26"), parse_date("1946-01-01"), 35,
     "许过的房子还没盖起来。我得问问地方议会，砖头和工人究竟缺哪一样。",
     "复建失利将拖累下院支持与内阁团结。", "cabinet", "内阁"},
    {"britain_divided", "英伦危局·力压主和派", "politics", parse_date("1940-05-10"), parse_date("1946-01-01"), 28,
     "政府已经北迁。下院和走廊里都在打听和谈的价码，我得在他们递出白旗前稳住阵脚。",
     "主和派占上风将动摇下院、内阁与全国抗战意志。", "cabinet", "内阁"},
};

const CrisisDef* crisis_def(const std::string& id) {
    for (const auto& def : crisis_defs) if (id == def.id) return &def;
    return nullptr;
}

int crisis_deadline(const CrisisDef& def, int opened) {
    const int next = opened + def.window;
    return def.end - next < 12 ? def.end : next;
}

double readiness(const World& world, const char* theater) {
    const auto* front = world.war.theater(theater);
    return front ? front->readiness : 0.5;
}

double crisis_strength(const World& world, const CrisisDef& def) {
    const std::string topic = def.topic;
    if (topic == "politics") {
        const double support = std::string(def.id) == "general_election" ? world.stat("election_support") : world.stat("cabinet_unity");
        return (support + world.stat("commons")) / 200.0;
    }
    if (topic == "sea") return world.war.tonnage / 23.0 - world.stat("uboat_intensity") * 0.35 - world.war.sinkings_week * 0.8;
    if (topic == "air") return world.war.air_superiority;
    if (topic == "aid") return (world.stat("ussr") + world.stat("lend_lease")) / 130.0;
    if (topic == "med") return (readiness(world, "mediterranean") + readiness(world, "middle_east")) / 2.0;
    if (topic == "landing") return std::max(readiness(world, "france"), readiness(world, "home"));
    if (std::string(def.id) == "dunkirk_window") return (world.war.air_superiority + readiness(world, "france")) / 2.0;
    return readiness(world, "home");
}

void settle_crisis(World& world, const CrisisDef& def, bool success) {
    const double direction = success ? 1.0 : -1.0;
    const std::string topic = def.topic;
    world.add_stat("national_will", success ? 0.9 : -1.4);
    if (topic == "politics") {
        world.add_stat("commons", 1.8 * direction);
        world.add_stat(std::string(def.id) == "general_election" ? "election_support" : "cabinet_unity", 2.5 * direction);
    } else if (topic == "sea") {
        world.war.tonnage = clampd(world.war.tonnage + 0.4 * direction, 0, 40);
        world.set_stat("tonnage", world.war.tonnage);
        for (auto& line : world.war.production) if (line.id == "merchant") line.stock = world.war.tonnage;
    } else if (topic == "air") {
        world.war.air_superiority = clampd(world.war.air_superiority + 0.035 * direction, 0, 1);
    } else if (topic == "aid") {
        world.add_stat("ussr", 4 * direction);
    } else {
        const bool dunkirk = std::string(def.id) == "dunkirk_window";
        const bool mediterranean = std::string(def.id) == "mediterranean_line";
        const char* theater = dunkirk ? "france" : mediterranean ? "mediterranean" :
                              topic == "med" ? "middle_east" : topic == "landing" && world.war.theater("france") ? "france" : "home";
        if (auto* front = world.war.theater(theater)) front->readiness = clampd(front->readiness + 0.055 * direction, 0, 1);
        if (mediterranean) world.add_stat("malta_supply", 3 * direction);
        if (dunkirk) {
            world.add_stat("national_will", success ? 1.5 : -3.0);
            for (auto& unit : world.war.units) {
                if (unit.active && unit.owner == "GBR" && starts_with(unit.id, "bef_"))
                    unit.strength = clampd(unit.strength + (success ? 0.05 : -0.30), 0, 1);
            }
        }
    }
    const std::string text = std::string(def.title) + (success ? "如期办成。" : "到期未能办成。") +
                             (success ? "国家意志回升，相关部门得到喘息。" : def.stakes);
    world.phase_fact("crisis", text);
    world.diary_add(text);
    world.toast(text);
}

}  // namespace

void World::sync_crises() {
    std::vector<Crisis> active;
    if (!ending.empty()) { crises.clear(); return; }
    for (const auto& def : crisis_defs) {
        if (day < def.start || day >= def.end) continue;
        if (std::string(def.id) == "britain_divided" && !flag("britain_divided")) continue;
        const auto old = std::find_if(crises.begin(), crises.end(), [&](const Crisis& crisis) {
            return crisis.id == def.id && crisis.opened >= def.start && crisis.opened <= day &&
                   crisis.deadline > day && crisis.deadline == crisis_deadline(def, crisis.opened);
        });
        if (old != crises.end()) active.push_back(*old);
        else {
            int opened = def.start;
            while (crisis_deadline(def, opened) <= day) opened = crisis_deadline(def, opened);
            const int deadline = crisis_deadline(def, opened);
            const double progress = clampd(63 + 32 * (crisis_strength(*this, def) - 0.5) +
                                           0.35 * (day - opened), 43, 89);
            active.push_back({def.id, opened, deadline, progress, 0, progress});
        }
    }
    crises = std::move(active);
}

void World::tick_crises() {
    for (auto& crisis : crises) {
        const auto* def = crisis_def(crisis.id);
        if (!def) continue;
        const double strength = clampd(crisis_strength(*this, *def), 0, 1);
        crisis.progress = clampd(crisis.progress + 2.0 * strength - 1.05, 0, 125);
        crisis.trend = crisis.progress - crisis.day_start;
        crisis.day_start = crisis.progress;
        if (day + 1 == crisis.deadline) settle_crisis(*this, *def, crisis.progress >= 100);
    }
}

bool World::move_crises(const std::string& topic, double change) {
    bool matched = false;
    for (auto& crisis : crises) {
        const auto* def = crisis_def(crisis.id);
        if (!def || (topic != def->topic && topic != crisis.id)) continue;
        const double previous = crisis.progress;
        crisis.progress = clampd(crisis.progress + change, 0, 125);
        if (previous != crisis.progress) crisis.trend = crisis.progress - crisis.day_start;
        matched = true;
    }
    return matched;
}

Json World::crises_snapshot() const {
    Json result = Json::arr();
    if (!ending.empty()) return result;
    for (const auto& crisis : crises) {
        const auto* def = crisis_def(crisis.id);
        if (!def || crisis.deadline <= day || crisis.opened > day) continue;
        const int days = crisis.deadline - day;
        result.push(Json::obj());
        Json& item = result.a.back();
        item["id"] = crisis.id;
        item["title"] = def->title;
        item["urgency"] = days <= 5 && crisis.progress < 100 ? "critical" : days <= 12 || crisis.progress < 60 ? "high" : "watch";
        item["progress"] = static_cast<int>(crisis.progress);
        item["target"] = 100;
        item["days_left"] = days;
        item["trend"] = std::round(crisis.trend * 10) / 10;
        item["summary"] = def->summary;
        item["stakes"] = def->stakes;
        item["room_hint"] = def->room;
        item["tab_hint"] = def->tab;
    }
    return result;
}

void World::init_defaults() {
    day = parse_date("1940-05-10");
    start_day = day;
    phase = 0;
    phase_summary.clear();
    crises.clear();
    desk_ready_day = {};
    pet_interact_day = -1;
    last_proposal_day = day;
    acts_today = 0;
    could_act_today = false;
    idle_days = 0;
    idle_warned = 0;
    sub_day = -1;
    sub_today = sub_delivered = sub_decided = sub_expired = 0;
    sub_last_day.clear();
    tick = 0;
    paused = true;
    speed = 1;
    difficulty = "standard";
    rng.seed(19400510ULL);

    stats = {
        {"national_will", 62}, {"political_capital", 55}, {"war_support", 58},
        {"pm_refusals", 0},   // 首相推辞任命的次数（"再想想"那场戏按它换措辞）
        {"cabinet_unity", 60}, {"commons", 58}, {"press", 55}, {"public", 57}, {"crown", 62},
        {"generals", 55}, {"whitehall", 60}, {"opposition_threat", 35},
        {"war_weariness", 8},   // 厌战：1940 年 5 月英国刚宣战，民众还在敦刻尔克的亢奋里
        {"tonnage", 18.2}, {"ic", 32}, {"manpower", 1.2},
        {"usa", 35}, {"ussr", 20}, {"dominions", 80}, {"free_france", 45}, {"india", 40},
        {"eire", 15}, {"spain", 30}, {"turkey", 35},
        {"imperial_integrity", 80}, {"postwar_vision", 30},
        {"ultra", 20}, {"intelligence", 30}, {"deception", 10}, {"soe", 10},
        {"radar", 40}, {"air_defense", 50},
        // 1941
        {"lend_lease", 0}, {"prisoners_italy", 0}, {"greece_evacuated", 0}, {"crete_evacuated", 0},
        {"crusader_progress", 0}, {"uboat_intensity", 0.3}, {"merchant_loss_rate", 0.02}, {"atlantic_gap", 1.0},
        {"far_east_threat", 30},
        // 1942
        {"torch_progress", 0}, {"alamein_progress", 0}, {"pq17_lost", 0}, {"bombing_area_level", 0}, {"bomber_crew_loss", 0.05},
        {"tube_alloys", 0}, {"second_front_pressure", 20}, {"imperial_preference", 80}, {"national_service", 0}, {"beveridge_support", 0},
        {"malta_supply", 30}, {"tunisia_control", 0.5}, {"stalingrad_pressure", 0}, {"indian_unrest", 20}, {"heart_episodes", 0},
        {"malaya_control", 1.0}, {"solomons_control", 0},
        // 1943
        {"tunisia_progress", 0}, {"husky_progress", 0}, {"italy_progress", 0}, {"salerno_crisis", 0}, {"atlantic_turn", 0},
        {"escort_carriers", 0}, {"vlr_liberators", 0}, {"gomorrah_level", 0}, {"unconditional_surrender", 0}, {"overlord_date", 0},
        {"balkans_lobby", 30}, {"quebec_atomic", 0}, {"burma_arakan", 0}, {"chindit_strength", 0}, {"new_guinea_control", 0.3},
        {"solomons_control_1943", 0.3}, {"central_pacific", 0}, {"kursk_pressure", 0}, {"italy_surrender_pressure", 0},
        // 1944（docs/13 附录 B）
        {"anzio_progress", 0}, {"cassino_progress", 0}, {"diadem_progress", 0}, {"rome_liberated", 0},
        {"overlord_progress", 0}, {"normandy_control", 0}, {"falaise_pocket", 0}, {"market_garden", 0},
        {"v1_intensity", 0}, {"v2_intensity", 0}, {"bulge_pressure", 0}, {"athens_crisis", 0},
        {"percentages_deal", 0}, {"warsaw_uprising", 1}, {"polish_trust_1944", 50},
        {"manpower_1944", 1.0}, {"bomber_crew_loss_1944", 0.05}, {"pulmonary_episodes_1944", 0},
        {"ichigo_pressure", 0}, {"pacific_1944", 0.3}, {"burma_1944", 0.3},
        // 1945
        {"yalta_terms", 0}, {"dresden_level", 0}, {"rhineland_crossed", 0}, {"remagen_bridge", 0},
        {"elbe_linkup", 0}, {"potsdam_terms", 0}, {"atomic_ready", 0}, {"atomic_used", 0},
        {"election_support", 50}, {"labour_seats", 0}, {"postwar_vision_1945", 0},
        {"campaign_actions", 0}, {"campaign_acted_today", 0},
        {"japan_surrender_progress", 0}, {"heart_episodes_1945", 0},
    };

    // 丘吉尔 1940 年的作息：干到凌晨三点，睡到八点。一天必须铺满，缺口算睡眠。
    // 睡 5 小时、欠 3 小时——这是玩家上手后第一个要做的取舍：拿熬夜换办公时间，还是补觉。
    schedule = {
        {8, 9, "bath"}, {9, 10, "box"}, {10, 11, "cos"}, {11, 13, "cabinet"}, {13, 14, "lunch"},
        {14, 15, "nap"}, {15, 18, "work"}, {18, 19, "garden"}, {19, 20, "dinner"},
        {20, 23, "work"}, {23, 3, "night_work"}, {3, 8, "sleep"},
    };
    activities = {
        {"bath", "沐浴", 1, "热水澡。睡前 1–2 小时沐浴有助入睡。"},
        {"box", "红盒子", 1, "批阅文件。"},
        {"cos", "参谋长会议", 1, "与三军参谋长议事。"},
        {"cabinet", "战时内阁", 2, "内阁会议。"},
        {"lunch", "午餐", 1, "午餐与香槟。"},
        {"nap", "午睡", 1, "午睡。20–30 分钟提神，90 分钟改善情绪。"},
        {"work", "案头工作", 3, "口授、备忘、电报。"},
        {"garden", "花园", 1, "园艺与散步。"},
        {"dinner", "晚餐", 1, "晚餐。"},
        {"painting", "绘画", 2, "绘画。心流。"},
        {"bricklaying", "砌砖", 2, "砌砖。体力与专注。"},
        {"reading", "阅读", 1, "阅读。"},
        {"family", "家人", 2, "陪伴家人。"},
        {"night_work", "夜间工作", 4, "工作到凌晨。睡眠债的来源。"},
        {"sleep", "睡眠", 5, "睡眠。"},
        {"bath_night", "睡前沐浴", 1, "睡前热水澡。"},
    };

    mind = Mind{};
    body = Body{};
    war = War{};
    intel = Intel{};   // 评估、余波、来源信任都是这一局的事：重开时不能带上一局的
    flags.clear();
    flag_day.clear();
    box.clear();
    diary.clear();
    toasts.clear();
    toast_first_id = 1;
    chart.clear();
    scene_fired_day.clear();
    daily_last_day.clear();
    diary_today.clear();
    ending.clear();
    // 下面这些只在读档时逐项覆盖：重开一局时必须在这里清掉，否则上一局的在办提案、
    // 国策进度、阁员交易、奇谋冷却、衰减修正会原样带进新的一局。
    action_slips_left = 2;
    policy_enacted_day.clear();
    cabinet_deals.clear();
    gambit_day.clear();
    cabinet_action_day.clear();
    focus_done.clear();
    focus_active.clear();
    focus_progress = 0;
    focus_idle_days = 0;
    focus_saved_progress = 0;
    focus_saved_id.clear();
    modifiers.clear();
    proposals.clear();
    proposal_slots = 3;
    proposal_seq = 0;
    scene_count.clear();
    daily_scene_day = -1;
    scene_fired_episode.clear();
    daily_brief_last.clear();
    diary_pick_last.clear();
    last_war_status.clear();
    seen_illusts.clear();
    pending_milestone.clear();
}

void World::load_people(const std::string& path) {
    bool ok = false;
    std::string txt = read_file(path, &ok);
    if (!ok) return;
    std::string err;
    auto j = Json::parse(txt, &err);
    if (!j || !j->find("people")) return;
    people.clear();
    for (auto& pj : j->find("people")->items()) {
        Person p;
        p.id = pj["id"].str();
        p.name = pj["name"].str();
        p.short_name = pj["short"].str(p.name);
        p.role = pj["role"].str();
        p.portrait = pj["portrait"].str(p.id);
        p.bio = pj["bio"].str();
        if (pj.has("traits"))
            for (auto& x : pj["traits"].items()) p.traits.push_back(x.str());
        p.route = pj["route"].boolean();
        p.alive = pj.has("alive") ? pj["alive"].boolean() : true;
        if (pj.has("init")) {
            const Json& in = pj["init"];
            p.trust = in["trust"].num(50);
            p.respect = in["respect"].num(50);
            p.intimacy = in["intimacy"].num(20);
            p.resentment = in["resentment"].num(0);
            p.where = in["where"].str("london");
            p.mood = in["mood"].str("calm");
            p.def_where = p.where;
        }
        if (pj.has("schedule")) {
            const Json& s = pj["schedule"];
            p.def_where = s["default"].str(p.def_where);
            p.weekend_where = s["weekend"].str(p.def_where);
        } else {
            p.weekend_where = p.def_where;
        }
        p.stage = p.trust >= 75 ? 4 : p.trust >= 60 ? 3 : p.trust >= 45 ? 2 : 1;
        people.push_back(p);
    }
}

void World::load_focuses(const std::string& path) {
    bool ok = false;
    std::string txt = read_file(path, &ok);
    if (!ok) return;
    std::string err;
    auto j = Json::parse(txt, &err);
    if (!j || !j->find("focuses")) return;
    focuses.clear();
    for (auto& fj : j->find("focuses")->items()) {
        Focus f;
        f.id = fj["id"].str();
        f.name = fj["name"].str();
        f.desc = fj["desc"].str();
        f.branch = fj["branch"].str();
        f.scene = fj["scene"].str();
        f.from = fj["from"].str();
        f.tier = fj["tier"].i(0);
        f.days = fj["days"].i(21);
        if (fj.has("req")) for (auto& x : fj["req"].items()) f.req.push_back(x.str());
        if (fj.has("excl")) for (auto& x : fj["excl"].items()) f.excl.push_back(x.str());
        if (fj.has("effects")) for (auto& x : fj["effects"].items()) f.effects.push_back(x.str());
        focuses.push_back(f);
    }
}

void World::load_cabinet(const std::string& path) {
    bool ok = false;
    std::string txt = read_file(path, &ok);
    if (!ok) return;
    std::string err;
    auto j = Json::parse(txt, &err);
    if (!j) return;
    cabinet.clear();
    faction_defs.clear();
    cabinet_axes.clear();
    ledger_labels.clear();
    factions.clear();
    if (j->has("factions"))
        for (auto& x : j->find("factions")->items()) {
            FactionDef f;
            f.id = x["id"].str();
            f.name = x["name"].str();
            f.desc = x["desc"].str();
            f.drift_stat = x["drift_stat"].str();
            f.weight = x["weight"].num();
            if (!f.id.empty()) { faction_defs.push_back(f); factions[f.id] = FactionState{}; }
        }
    if (j->has("axes"))
        for (auto& x : j->find("axes")->items()) {
            AxisDef a;
            a.id = x["id"].str();
            a.name = x["name"].str();
            a.lo = x["lo"].str();
            a.hi = x["hi"].str();
            if (!a.id.empty()) cabinet_axes.push_back(a);
        }
    if (j->has("posts"))
        for (auto& x : j->find("posts")->items()) {
            CabinetPost p;
            p.id = x["id"].str();
            p.title = x["title"].str();
            p.holder = x["holder"].str();
            p.faction = x["faction"].str();
            p.military = x.has("military") && x["military"].boolean();
            if (x.has("stance"))
                for (auto& kv : x["stance"].o) p.stance[kv.first] = kv.second.i();
            if (!p.id.empty()) cabinet.push_back(p);
        }
    if (j->has("ledger_labels"))
        for (auto& kv : j->find("ledger_labels")->o) ledger_labels[kv.first] = kv.second.str();
}

void World::load_cabinet_actions(const std::string& path) {
    bool ok = false;
    std::string txt = read_file(path, &ok);
    if (!ok) return;
    std::string err;
    auto j = Json::parse(txt, &err);
    if (!j || !j->has("actions")) return;
    cabinet_actions.clear();
    for (auto& x : j->find("actions")->items()) {
        CabinetActionDef a;
        a.id = x["id"].str();
        a.post = x["post"].str();
        a.name = x["name"].str();
        a.desc = x["desc"].str();
        a.when = x["when"].str();
        a.diary = x["diary"].str();
        a.cooldown = x["cooldown"].i(21);
        a.cost = x["cost"].i(2);
        if (x.has("effects")) for (auto& e : x["effects"].items()) a.effects.push_back(e.str());
        if (!a.id.empty()) cabinet_actions.push_back(a);
    }
}

double World::faction_approval(const std::string& id) const {
    auto it = factions.find(id);
    return it == factions.end() ? 50.0 : it->second.approval;
}

void World::faction_approve(const std::string& id, const std::string& key, double value, int weeks) {
    auto it = factions.find(id);
    if (it == factions.end()) return;
    FactionState& f = it->second;
    // 同一来源只留一条：新的覆盖旧的（Vic3 的"来源可枚举"）
    for (auto& e : f.ledger)
        if (e.key == key) { e.value = value; e.label = ledger_labels.count(key) ? ledger_labels.at(key) : key; e.expires = weeks > 0 ? day + weeks * 7 : 0; return; }
    LedgerEntry e;
    e.key = key;
    e.label = ledger_labels.count(key) ? ledger_labels.at(key) : key;
    e.value = value;
    e.expires = weeks > 0 ? day + weeks * 7 : 0;
    f.ledger.push_back(e);
}

double World::cabinet_legitimacy(double* coverage, int* excess, int* spread, double* approval, int* vacant_out) const {
    // 席位覆盖：每个派系按"它的职位有多少席在任"折算席位占比（空缺的内阁不算数）
    std::map<std::string, std::pair<int, int>> by_faction;   // 派系 → (在任席, 总席)
    int mil = 0, vacant = 0;
    for (auto& p : cabinet) {
        auto& e = by_faction[p.faction];
        e.second += 1;
        if (p.holder.empty()) { ++vacant; continue; }
        e.first += 1;
        if (p.military) ++mil;
    }
    double cov = 0;
    for (auto& f : faction_defs) {
        auto it = by_faction.find(f.id);
        if (it == by_faction.end() || it->second.second == 0) continue;
        cov += f.weight * (double)it->second.first / (double)it->second.second;
    }
    // 最大路线分歧：任一轴上阁员立场的最大差值（只计最大的一处）
    int max_spread = 0;
    for (auto& ax : cabinet_axes) {
        int lo = 99, hi = -99;
        for (auto& p : cabinet) {
            if (p.holder.empty()) continue;
            auto it = p.stance.find(ax.id);
            if (it == p.stance.end()) continue;
            lo = std::min(lo, it->second);
            hi = std::max(hi, it->second);
        }
        if (hi >= lo) max_spread = std::max(max_spread, hi - lo);
    }
    double avg = 0;
    int n = 0;
    for (auto& kv : factions) { avg += kv.second.approval; ++n; }
    avg = n ? avg / n : 50.0;
    if (coverage) *coverage = cov;
    if (excess) *excess = mil;
    if (spread) *spread = max_spread;
    if (approval) *approval = avg;
    if (vacant_out) *vacant_out = vacant;
    // 每个出缺的席位 −3：一个空着位子的政府不算合法
    double v = 60.0 + 0.40 * cov - 5.0 * mil - 6.0 * max_spread + 0.2 * (avg - 50.0) - 3.0 * vacant;
    return clampd(v, 0, 100);
}

int World::legitimacy_tier() const {
    double v = cabinet_legitimacy();
    if (v < 25) return 0;
    if (v < 50) return 1;
    if (v < 75) return 2;
    if (v < 90) return 3;
    return 4;
}

double World::focus_days_mult() const {
    switch (legitimacy_tier()) {
        case 0: return 2.0;    // 濒临瓦解：国策几乎推不动
        case 1: return 1.5;
        case 2: return 1.0;
        case 3: return 0.9;
        default: return 0.75;  // 同仇敌忾
    }
}

int World::focus_state(const Focus& f) const {
    if (focus_done.count(f.id) && focus_done.at(f.id)) return 3;
    if (focus_active == f.id) return 2;
    if (!f.from.empty() && day < parse_date(f.from)) return 0;
    for (auto& r : f.req) {
        auto it = focus_done.find(r);
        if (it == focus_done.end() || !it->second) return 0;
    }
    for (auto& e : f.excl) {
        auto it = focus_done.find(e);
        if ((it != focus_done.end() && it->second) || focus_active == e) return 0;
    }
    return 1;
}

// ---------------- 特质 ----------------
// 特质影响四维关系的变化倍率。键：trust / respect / intimacy / resentment。
double trait_mult(const std::string& trait, const std::string& field) {
    struct T { const char* id; double trust, respect, intimacy, resentment; };
    static const T TS[] = {
        {"stubborn", 0.75, 1.15, 0.85, 1.30},
        {"loyal", 1.25, 1.0, 1.05, 0.60},
        {"ambitious", 0.85, 1.10, 0.80, 1.20},
        {"proud", 0.85, 1.20, 0.80, 1.25},
        {"warm", 1.10, 1.0, 1.30, 0.70},
        {"prickly", 0.80, 1.05, 0.70, 1.40},
        {"modest", 1.10, 0.95, 1.05, 0.80},
        {"tired", 0.90, 0.95, 1.10, 1.05},
        {"restless", 0.90, 1.0, 0.85, 1.15},
        {"cold", 0.85, 1.10, 0.60, 1.10},
        {"workaholic", 0.90, 1.15, 0.75, 1.10},
        {"pro_american", 1.0, 1.0, 1.0, 1.0},
    };
    for (auto& t : TS)
        if (trait == t.id) {
            if (field == "trust") return t.trust;
            if (field == "respect") return t.respect;
            if (field == "intimacy") return t.intimacy;
            return t.resentment;
        }
    return 1.0;
}

const char* trait_zh(const std::string& trait) {
    if (trait == "stubborn") return "固执";
    if (trait == "loyal") return "忠诚";
    if (trait == "ambitious") return "野心";
    if (trait == "proud") return "骄傲";
    if (trait == "warm") return "温和";
    if (trait == "prickly") return "难相处";
    if (trait == "modest") return "谦逊";
    if (trait == "tired") return "疲惫";
    if (trait == "restless") return "躁动";
    if (trait == "cold") return "冷";
    if (trait == "workaholic") return "工作狂";
    if (trait == "pro_american") return "亲美";
    return trait.c_str();
}

// ---------------- DSL 路径 ----------------
static bool mind_field(Mind& m, const std::string& f, double*& out) {
    if (f == "valence") out = &m.valence;
    else if (f == "activation") out = &m.activation;
    else if (f == "sleep_debt") out = &m.sleep_debt;
    else if (f == "regularity") out = &m.regularity;
    else if (f == "allostatic") out = &m.allostatic;
    else if (f == "kindling") out = &m.kindling;
    else if (f == "cognition") out = &m.cognition;
    else if (f == "willpower") out = &m.willpower;
    else if (f == "meaning") out = &m.meaning;
    else if (f == "insight") out = &m.insight;
    else if (f == "impulsivity") out = &m.impulsivity;
    else if (f == "anhedonia") out = &m.anhedonia;
    else if (f == "grandiosity") out = &m.grandiosity;
    else if (f == "hubris") out = &m.hubris;
    else if (f == "stress") out = &m.day_stress;
    else if (f == "loss") out = &m.day_loss;
    else if (f == "positive") out = &m.day_positive;
    else if (f == "meaning_gain") out = &m.day_meaning;
    else return false;
    return true;
}

static bool mind_const(const Mind& m, const std::string& f, double& out) {
    if (f == "hubris") { out = m.hubris; return true; }
    if (f == "valence") out = m.valence;
    else if (f == "activation") out = m.activation;
    else if (f == "sleep_debt") out = m.sleep_debt;
    else if (f == "regularity") out = m.regularity;
    else if (f == "allostatic") out = m.allostatic;
    else if (f == "kindling") out = m.kindling;
    else if (f == "cognition") out = m.cognition;
    else if (f == "willpower") out = m.willpower;
    else if (f == "meaning") out = m.meaning;
    else if (f == "insight") out = m.insight;
    else if (f == "impulsivity") out = m.impulsivity;
    else if (f == "anhedonia") out = m.anhedonia;
    else if (f == "grandiosity") out = m.grandiosity;
    else if (f == "stress") out = m.day_stress;
    else if (f == "loss") out = m.day_loss;
    else if (f == "positive") out = m.day_positive;
    else if (f == "meaning_gain") out = m.day_meaning;
    else if (f == "episode_days") out = m.ep.days;
    else if (f == "episodes") out = (double)m.ep.onsets.size();
    else if (f == "severity") out = m.ep.severity;
    else if (f == "prodrome") out = m.ep.prodrome;
    else if (f == "recovery_days") out = m.ep.recovery_days;
    else return false;
    return true;
}

static bool body_field(Body& b, const std::string& f, double*& out) {
    if (f == "health") out = &b.health;
    else if (f == "energy") out = &b.energy;
    else if (f == "alcohol") out = &b.alcohol;
    else if (f == "tobacco") out = &b.tobacco;
    else if (f == "heart") out = &b.heart;
    else if (f == "liver") out = &b.liver;
    else if (f == "sleep_hours") out = &b.sleep_hours;
    else if (f == "sleep_quality") out = &b.sleep_quality;
    else return false;
    return true;
}

bool World::get_path(const std::string& path, double& out) const {
    auto parts = split(path, '.');
    if (parts.size() == 2 && parts[0] == "mind") return mind_const(mind, parts[1], out);
    if (parts.size() == 3 && parts[0] == "mind" && parts[1] == "meaning_sources") {
        const MeaningSources& s = mind.sources;
        if (parts[2] == "destiny") out = s.destiny;
        else if (parts[2] == "duty") out = s.duty;
        else if (parts[2] == "family") out = s.family;
        else if (parts[2] == "civilization") out = s.civilization;
        else if (parts[2] == "art") out = s.art;
        else if (parts[2] == "friendship") out = s.friendship;
        else return false;
        return true;
    }
    if (parts.size() == 3 && parts[0] == "mind" && parts[1] == "meds") {
        if (parts[2] == "barbiturate") out = mind.meds.barbiturate;
        else if (parts[2] == "amphetamine") out = mind.meds.amphetamine;
        else if (parts[2] == "therapy") out = mind.meds.therapy;
        else if (parts[2] == "ect") out = mind.meds.ect;
        else if (parts[2] == "insulin") out = mind.meds.insulin;
        else return false;
        return true;
    }
    if (parts.size() == 2 && parts[0] == "body") {
        const Body& b = body;
        if (parts[1] == "health") out = b.health;
        else if (parts[1] == "energy") out = b.energy;
        else if (parts[1] == "alcohol") out = b.alcohol;
        else if (parts[1] == "tobacco") out = b.tobacco;
        else if (parts[1] == "heart") out = b.heart;
        else if (parts[1] == "liver") out = b.liver;
        else if (parts[1] == "sleep_hours") out = b.sleep_hours;
        else if (parts[1] == "sleep_quality") out = b.sleep_quality;
        else return false;
        return true;
    }
    if (parts.size() == 3 && parts[0] == "people") {
        const Person* p = person(parts[1]);
        if (!p) return false;
        if (parts[2] == "trust") out = p->trust;
        else if (parts[2] == "respect") out = p->respect;
        else if (parts[2] == "intimacy") out = p->intimacy;
        else if (parts[2] == "resentment") out = p->resentment;
        else if (parts[2] == "stage") out = p->stage;
        else return false;
        return true;
    }
    if (parts.size() == 2 && (parts[0] == "headline" || parts[0] == "politics")) {
        auto it = stats.find(parts[1]);
        if (it == stats.end()) return false;
        out = it->second;
        return true;
    }
    if (parts.size() == 2 && parts[0] == "stat") {
        auto it = stats.find(parts[1]);
        if (it == stats.end()) return false;
        out = it->second;
        return true;
    }
    if (parts.size() == 2 && parts[0] == "war" && parts[1] == "import_need") { out = war.import_need; return true; }
    // 简写别名：war.tonnage / war.escorts / war.u_boats 等价于 war.naval.*
    if (parts.size() == 2 && parts[0] == "war") {
        if (parts[1] == "tonnage") { out = war.tonnage; return true; }
        if (parts[1] == "escorts") { out = war.escorts; return true; }
        if (parts[1] == "u_boats") { out = war.u_boats; return true; }
        if (parts[1] == "sinkings_week") { out = war.sinkings_week; return true; }
        if (parts[1] == "fighters") { out = war.fighters; return true; }
        if (parts[1] == "bombers") { out = war.bombers; return true; }
        if (parts[1] == "air_superiority") { out = war.air_superiority; return true; }
    }
    if (parts.size() == 3 && parts[0] == "war" && parts[1] == "naval") {
        if (parts[2] == "tonnage") out = war.tonnage;
        else if (parts[2] == "u_boats") out = war.u_boats;
        else if (parts[2] == "escorts") out = war.escorts;
        else if (parts[2] == "sinkings_week") out = war.sinkings_week;
        else return false;
        return true;
    }
    if (parts.size() == 3 && parts[0] == "war" && parts[1] == "air") {
        if (parts[2] == "fighters") out = war.fighters;
        else if (parts[2] == "bombers") out = war.bombers;
        else if (parts[2] == "losses_week") out = war.losses_week;
        else if (parts[2] == "raids_week") out = war.raids_week;
        else if (parts[2] == "air_superiority") out = war.air_superiority;
        else return false;
        return true;
    }
    if (parts.size() == 4 && parts[0] == "war" && parts[1] == "theater") {
        const Theater* t = const_cast<War&>(war).theater(parts[2]);
        if (!t) return false;
        if (parts[3] == "strength") out = t->strength;
        else if (parts[3] == "morale") out = t->morale;
        else if (parts[3] == "control") out = t->control;
        else if (parts[3] == "readiness") out = t->readiness;
        else return false;
        return true;
    }
    return false;
}

bool World::set_path(const std::string& path, double v, int mode) {
    auto parts = split(path, '.');
    double* f = nullptr;
    bool add = (mode == 1);
    if (mode == 2) { v = -v; add = true; }
    if (parts.size() >= 2 && parts[0] == "intel") {
        auto ap = [&](double* p, double lo, double hi) { *p = add ? *p + v : v; *p = clampd(*p, lo, hi); };
        if (parts.size() == 2) {
            if (parts[1] == "ultra_leak") { ap(&intel.ultra_leak, 0, 1.2); return true; }
            if (parts[1] == "double_agents") { intel.double_agents = (int)std::min(12.0, std::max(0.0, add ? intel.double_agents + v : v)); return true; }
            if (parts[1] == "soe_funding") { ap(&intel.soe_funding, 0, 1); return true; }
            if (parts[1] == "spies_caught") { intel.spies_caught = (int)std::max(0.0, add ? intel.spies_caught + v : v); return true; }
            if (parts[1] == "spies_executed") { intel.spies_executed = (int)std::max(0.0, add ? intel.spies_executed + v : v); return true; }
            if (parts[1] == "spies_held") { intel.spies_held = (int)std::max(0.0, add ? intel.spies_held + v : v); return true; }
        }
        if (parts.size() == 4 && parts[1] == "source") {
            IntelSource* s = intel.source(parts[2]);
            if (!s) return false;
            if (parts[3] == "trust") { ap(&s->trust, 0, 1); return true; }
            if (parts[3] == "funding") { ap(&s->funding, 0, 1); return true; }
            if (parts[3] == "reliability") { ap(&s->reliability, 0.1, 0.98); return true; }
        }
        return false;
    }
    auto apply = [&](double* p, double lo, double hi) {
        *p = add ? *p + v : v;
        *p = clampd(*p, lo, hi);
    };
    if (parts.size() == 2 && parts[0] == "mind" && mind_field(mind, parts[1], f)) {
        if (parts[1] == "valence") apply(f, -1, 1);
        else if (parts[1] == "sleep_debt") apply(f, -2, 24);
        else if (parts[1] == "stress" || parts[1] == "loss" || parts[1] == "positive" || parts[1] == "meaning_gain") apply(f, 0, 1000);
        else apply(f, 0, 1);
        return true;
    }
    if (parts.size() == 3 && parts[0] == "mind" && parts[1] == "meaning_sources") {
        MeaningSources& s = mind.sources;
        if (parts[2] == "destiny") f = &s.destiny;
        else if (parts[2] == "duty") f = &s.duty;
        else if (parts[2] == "family") f = &s.family;
        else if (parts[2] == "civilization") f = &s.civilization;
        else if (parts[2] == "art") f = &s.art;
        else if (parts[2] == "friendship") f = &s.friendship;
        else return false;
        apply(f, 0, 1);
        return true;
    }
    if (parts.size() == 3 && parts[0] == "mind" && parts[1] == "meds") {
        if (parts[2] == "barbiturate") apply(&mind.meds.barbiturate, 0, 1);
        else if (parts[2] == "amphetamine") apply(&mind.meds.amphetamine, 0, 1);
        else if (parts[2] == "therapy") apply(&mind.meds.therapy, 0, 1);
        else if (parts[2] == "ect") mind.meds.ect += (int)v;
        else if (parts[2] == "insulin") mind.meds.insulin += (int)v;
        else return false;
        return true;
    }
    if (parts.size() == 2 && parts[0] == "body" && body_field(body, parts[1], f)) {
        if (parts[1] == "sleep_hours") apply(f, 0, 14);
        else apply(f, 0, 1);
        return true;
    }
    if (parts.size() == 3 && parts[0] == "people") {
        Person* p = person(parts[1]);
        if (!p) return false;
        // 特质只放大或缩小"变化量"，不改变绝对值
        auto mult = [&](const char* field) {
            if (!add) return 1.0;
            double m = 1.0;
            for (auto& t : p->traits) m *= trait_mult(t, field);
            return m;
        };
        double v0 = v;
        if (parts[2] == "trust") { v = v0 * mult("trust"); apply(&p->trust, 0, 100); }
        else if (parts[2] == "respect") { v = v0 * mult("respect"); apply(&p->respect, 0, 100); }
        else if (parts[2] == "intimacy") { v = v0 * mult("intimacy"); apply(&p->intimacy, 0, 100); }
        else if (parts[2] == "resentment") { v = v0 * mult("resentment"); apply(&p->resentment, 0, 100); }
        else return false;
        p->stage = p->trust >= 75 ? 4 : p->trust >= 60 ? 3 : p->trust >= 45 ? 2 : 1;
        p->last_contact = day;
        return true;
    }
    if (parts.size() == 2 && (parts[0] == "headline" || parts[0] == "politics" || parts[0] == "stat")) {
        std::string key = parts[1];
        if (key == "tonnage") { war.tonnage = clampd(add ? war.tonnage + v : v, 0, 40); stats["tonnage"] = war.tonnage; return true; }
        if (key == "u_boats") { war.u_boats = std::max(0, (int)std::lround(add ? war.u_boats + v : v)); stats["u_boats"] = war.u_boats; return true; }
        // 走 set_stat：0..100 的政治数值必须夹取（否则剧本能把资本写成负数、意志写成 102）
        set_stat(key, add ? stat(key) + v : v);
        return true;
    }
    // 简写别名：war.tonnage / war.escorts / war.u_boats 等价于 war.naval.*
    if (parts.size() == 2 && parts[0] == "war") {
        if (parts[1] == "tonnage") { war.tonnage = clampd(add ? war.tonnage + v : v, 0, 40); stats["tonnage"] = war.tonnage; return true; }
        if (parts[1] == "escorts") { war.escorts = std::max(0, (int)std::lround(add ? war.escorts + v : v)); return true; }
        if (parts[1] == "u_boats") { war.u_boats = std::max(0, (int)std::lround(add ? war.u_boats + v : v)); return true; }
        if (parts[1] == "sinkings_week") { war.sinkings_week = std::max(0.0, add ? war.sinkings_week + v : v); return true; }
        if (parts[1] == "fighters") { war.fighters = std::max(0.0, add ? war.fighters + v : v); return true; }
        if (parts[1] == "bombers") { war.bombers = std::max(0.0, add ? war.bombers + v : v); return true; }
        if (parts[1] == "air_superiority") { war.air_superiority = clampd(add ? war.air_superiority + v : v, 0, 1); return true; }
    }
    if (parts.size() == 2 && parts[0] == "war" && parts[1] == "import_need") { war.import_need = clampd(add ? war.import_need + v : v, 0, 2); return true; }
    if (parts.size() == 3 && parts[0] == "war" && parts[1] == "naval") {
        if (parts[2] == "tonnage") { war.tonnage = clampd(add ? war.tonnage + v : v, 0, 40); stats["tonnage"] = war.tonnage; }
        else if (parts[2] == "u_boats") war.u_boats = std::max(0, (int)(add ? war.u_boats + v : v));
        else if (parts[2] == "escorts") war.escorts = std::max(0, (int)(add ? war.escorts + v : v));
        else if (parts[2] == "sinkings_week") war.sinkings_week = std::max(0.0, add ? war.sinkings_week + v : v);
        else return false;
        return true;
    }
    if (parts.size() == 3 && parts[0] == "war" && parts[1] == "air") {
        if (parts[2] == "fighters") war.fighters = std::max(0.0, add ? war.fighters + v : v);
        else if (parts[2] == "bombers") war.bombers = std::max(0.0, add ? war.bombers + v : v);
        else if (parts[2] == "air_superiority") war.air_superiority = clampd(add ? war.air_superiority + v : v, 0, 1);
        else if (parts[2] == "losses_week") war.losses_week = std::max(0.0, add ? war.losses_week + v : v);
        else if (parts[2] == "raids_week") war.raids_week = std::max(0.0, add ? war.raids_week + v : v);
        else return false;
        return true;
    }
    if (parts.size() == 4 && parts[0] == "war" && parts[1] == "theater") {
        Theater* t = war.theater(parts[2]);
        if (!t) return false;
        if (parts[3] == "strength") t->strength = std::max(0.0, add ? t->strength + v : v);
        else if (parts[3] == "morale") t->morale = clampd(add ? t->morale + v : v, 0, 1);
        else if (parts[3] == "control") t->control = clampd(add ? t->control + v : v, 0, 1);
        else if (parts[3] == "readiness") t->readiness = clampd(add ? t->readiness + v : v, 0, 1);
        else return false;
        return true;
    }
    return false;
}

bool World::get_path_str(const std::string& path, std::string& out) const {
    auto parts = split(path, '.');
    if (parts.size() == 2 && parts[0] == "mind" && parts[1] == "episode") { out = mind.ep.label; return true; }
    if (parts.size() == 2 && parts[0] == "mind" && parts[1] == "mood") {
        out = mind.ep.label == "euthymia" ? "euthymia" : (mind.ep.label == "mania" || mind.ep.label == "hypomania" ? "manic"
             : (mind.ep.label == "depression" ? "depressive" : "mixed"));
        return true;
    }
    if (parts.size() == 4 && parts[0] == "war" && parts[1] == "theater" && parts[3] == "posture") {
        const Theater* t = const_cast<War&>(war).theater(parts[2]);
        if (!t) return false;
        out = t->posture;
        return true;
    }
    if (parts.size() == 2 && parts[0] == "war" && parts[1] == "date") { out = date_str(day); return true; }
    return false;
}

bool World::set_path_str(const std::string& path, const std::string& v) {
    auto parts = split(path, '.');
    if (parts.size() == 4 && parts[0] == "war" && parts[1] == "theater" && parts[3] == "posture") {
        // 旧版海狮剧本的机动预备队在敌军登陆前执行全国戒备。
        if (parts[2] == "home" && v == "counter" && !WarSim::theater_forces(*this, "home").has_contact) {
            const auto* home = war.theater("home");
            return home && (home->posture == "hold" || WarSim::set_posture(*this, "home", "hold"));
        }
        return WarSim::set_posture(*this, parts[2], v);
    }
    return false;
}

}  // namespace dh
