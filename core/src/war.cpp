// war.cpp — 战争模拟。1940 年战役按史实时间线推进，玩家的战区训令与兵力改变结果。
#include "war.hpp"

#include <cmath>
#include <map>
#include <set>

namespace dh {

int* Deployment::asset(const std::string& kind) {
    if (kind == "air") return &air;
    if (kind == "escorts") return &escorts;
    if (kind == "divisions") return &divisions;
    return nullptr;
}

const Deployment* War::deployed(const std::string& id) const {
    for (const auto& entry : deployment) if (entry.id == id) return &entry;
    return nullptr;
}

Deployment* War::deployed(const std::string& id) {
    return const_cast<Deployment*>(static_cast<const War&>(*this).deployed(id));
}

bool World::change_controller(Region& region, const std::string& owner) {
    if (region.controller == owner) return false;
    const bool fell = owner == "GER" || owner == "ITA" || owner == "JPN" || owner == "HUN" || owner == "ROM";
    static const std::map<std::string, std::string> names = {{"GER", "德国"}, {"GBR", "英国"}, {"ITA", "意大利"},
        {"FRA", "法国"}, {"SOV", "苏联"}, {"USA", "美国"}, {"JPN", "日本"}, {"GRE", "希腊"}};
    const auto name = names.find(owner);
    const auto& controller = name == names.end() ? owner : name->second;
    TerritoryChange change{day, region.id, region.name, region.controller, owner,
                           region.name + (fell ? "失守，落入" : "易手，现由") + controller + "控制。", fell};
    const bool freed = !fell && (region.controller == "GER" || region.controller == "ITA" || region.controller == "JPN");
    if (freed) change.summary = region.name + "光复，现由" + controller + "控制。";
    region.controller = owner;
    phase_fact("war", change.summary);
    war.territory_changes.push_back(std::move(change));
    if (war.territory_changes.size() > 12) war.territory_changes.erase(war.territory_changes.begin());
    return true;
}

void WarSim::init_deployment(World& w) {
    if (w.war.deployment.empty()) w.war.deployment = {
        {"home", "本土", 12, 14, 8}, {"atlantic", "大西洋", 3, 18, 1},
        {"mediterranean", "地中海", 4, 8, 3}, {"middle_east", "中东", 3, 0, 4},
        {"france", "法国", 0, 0, 0}
    };
    if (!w.war.deployed("france")) w.war.deployment.push_back({"france", "法国", 0, 0, 0});
    if (w.flag("far_east_war") && !w.war.deployed("far_east"))
        w.war.deployment.push_back({"far_east", "远东", 2, 4, 2});
}

// 返回实际生效的（准备度, 控制）变化量：扣减被 0 截断时返回真实扣掉的数
std::pair<double, double> WarSim::deployment_effect(World& w, const std::string& id, const std::string& asset, int amount) {
    std::pair<double, double> applied{0, 0};
    if (id == "home" && asset == "air")
        w.war.air_superiority = clampd(w.war.air_superiority + 0.018 * amount, 0, 1);
    if (auto* theater = w.war.theater(id)) {
        const double rd = (asset == "divisions" ? 0.035 : 0.018) * amount;
        const double ct = (asset == "divisions" ? 0.020 : 0.008) * amount;
        const double r0 = theater->readiness, c0 = theater->control;
        theater->readiness = clampd(r0 + rd, 0, 1);
        theater->control = clampd(c0 + ct, 0, 1);
        applied = {theater->readiness - r0, theater->control - c0};
    }
    return applied;
}

void WarSim::tick_deployment(World& w) {
    init_deployment(w);
    for (auto entry = w.war.in_transit.begin(); entry != w.war.in_transit.end();) {
        if (entry->arrival > w.day) { ++entry; continue; }
        auto* to = w.war.deployed(entry->to);
        if (to) if (auto* count = to->asset(entry->asset)) {
            *count += entry->amount;
            // 有记录就按出发时实际扣掉的数补（来源见底时扣了多少就补多少）；旧存档没记录才按名义值
            if (entry->readiness != 0 || entry->control != 0) {
                if (auto* theater = w.war.theater(entry->to)) {
                    theater->readiness = clampd(theater->readiness + entry->readiness, 0, 1);
                    theater->control = clampd(theater->control + entry->control, 0, 1);
                }
                if (entry->to == "home" && entry->asset == "air")
                    w.war.air_superiority = clampd(w.war.air_superiority + 0.018 * entry->amount, 0, 1);
            } else {
                deployment_effect(w, entry->to, entry->asset, entry->amount);
            }
            const std::string text = "战略预备队抵达" + to->name + "。";
            w.toast(text);
            w.phase_fact("war", text);
            w.diary_add(text);
        }
        entry = w.war.in_transit.erase(entry);
    }
}

Json WarSim::deployment_snapshot(const World& w) {
    Json result = Json::obj();
    result["theaters"] = Json::arr();
    result["in_transit"] = Json::arr();
    result["logistics"] = Logistics::snapshot(w);
    for (const auto& entry : w.war.deployment) {
        Json item = Json::obj();
        item["id"] = entry.id; item["name"] = entry.name;
        item["air"] = entry.air; item["escorts"] = entry.escorts; item["divisions"] = entry.divisions;
        result["theaters"].push(std::move(item));
    }
    for (const auto& entry : w.war.in_transit) {
        Json item = Json::obj();
        item["id"] = entry.id; item["asset"] = entry.asset; item["amount"] = entry.amount;
        item["asset_zh"] = entry.asset == "air" ? "战斗机中队" : entry.asset == "escorts" ? "护航舰" : "预备师";
        item["from"] = entry.from; item["to"] = entry.to;
        item["arrival"] = entry.arrival;
        item["days_left"] = std::max(0, entry.arrival - w.day);
        item["readiness"] = entry.readiness;   // 存档用：抵达时按这个量补给（见 Transfer）
        item["control"] = entry.control;
        result["in_transit"].push(std::move(item));
    }
    return result;
}

namespace {

const char* kAxis = "GER";
const char* kUk = "GBR";

void add_unit(World& w, const std::string& id, const std::string& name, const std::string& type,
              const std::string& owner, const std::string& region, double str = 1.0, double exp = 0.2) {
    Unit u;
    u.id = id; u.name = name; u.type = type; u.owner = owner; u.region = region;
    u.strength = str; u.org = 1.0; u.exp = exp; u.active = true;
    w.war.units.push_back(u);
}

void add_tech(World& w, const std::string& id, const std::string& name, int days, const std::string& desc) {
    Tech t; t.id = id; t.name = name; t.days = days; t.desc = desc;
    w.war.techs.push_back(t);
}

void fallback_regions(World& w) {
    struct R { const char* id; const char* zh; const char* owner; const char* ctrl; const char* terrain; int vp, port, air, fort, infra; };
    static const R rs[] = {
        {"uk_london", "伦敦", "GBR", "GBR", "urban", 50, 5, 5, 4, 5}, {"uk_southeast", "英格兰东南", "GBR", "GBR", "plains", 10, 4, 4, 4, 4},
        {"uk_southwest", "英格兰西南", "GBR", "GBR", "hills", 8, 4, 3, 3, 3}, {"uk_east", "英格兰东部", "GBR", "GBR", "plains", 8, 3, 4, 3, 4},
        {"uk_midlands", "米德兰兹", "GBR", "GBR", "plains", 15, 0, 4, 3, 5}, {"uk_north", "英格兰北部", "GBR", "GBR", "hills", 15, 4, 4, 3, 4},
        {"uk_northeast", "英格兰东北", "GBR", "GBR", "hills", 8, 3, 2, 3, 3}, {"uk_wales", "威尔士", "GBR", "GBR", "hills", 6, 3, 2, 3, 3},
        {"uk_scotland", "苏格兰", "GBR", "GBR", "hills", 12, 4, 3, 3, 3}, {"uk_northern_ireland", "北爱尔兰", "GBR", "GBR", "hills", 5, 3, 2, 2, 3},
        {"eire", "爱尔兰", "EIR", "EIR", "hills", 5, 3, 1, 1, 2},
        {"fr_north", "法国北部", "FRA", "FRA", "plains", 12, 4, 3, 3, 4}, {"fr_paris", "巴黎", "FRA", "FRA", "urban", 50, 0, 4, 3, 5},
        {"fr_normandy", "诺曼底", "FRA", "FRA", "plains", 8, 4, 2, 2, 3}, {"fr_brittany", "布列塔尼", "FRA", "FRA", "hills", 6, 4, 2, 2, 3},
        {"fr_west", "法国西部", "FRA", "FRA", "plains", 6, 2, 2, 1, 3}, {"fr_southwest", "法国西南", "FRA", "FRA", "hills", 6, 2, 2, 1, 3},
        {"fr_south", "法国南部", "FRA", "FRA", "hills", 10, 4, 3, 2, 4}, {"fr_east", "法国东部", "FRA", "FRA", "hills", 10, 0, 3, 4, 4},
        {"nl_west", "荷兰西部", "NEU", "NEU", "marsh", 12, 4, 2, 3, 4}, {"nl_east", "荷兰东部", "NEU", "NEU", "plains", 6, 1, 2, 2, 3},
        {"be_flanders", "佛兰德斯", "NEU", "NEU", "plains", 10, 4, 2, 3, 4}, {"be_wallonia", "瓦隆", "NEU", "NEU", "hills", 6, 0, 2, 3, 3},
        {"lu", "卢森堡", "NEU", "NEU", "hills", 3, 0, 0, 1, 3},
        {"de_north", "德国北部", "GER", "GER", "plains", 15, 4, 3, 3, 4}, {"de_west", "莱茵-鲁尔", "GER", "GER", "urban", 25, 0, 4, 4, 5},
        {"de_central", "德国中部", "GER", "GER", "hills", 10, 0, 3, 2, 4}, {"de_berlin", "柏林", "GER", "GER", "urban", 50, 0, 4, 4, 5},
        {"de_south", "巴伐利亚", "GER", "GER", "hills", 12, 0, 3, 2, 4}, {"de_southwest", "德国西南", "GER", "GER", "hills", 10, 0, 3, 3, 4},
        {"de_saxony", "萨克森", "GER", "GER", "hills", 10, 0, 3, 2, 4},
        {"it_north", "意大利北部", "ITA", "ITA", "plains", 20, 4, 4, 3, 5}, {"it_central", "意大利中部", "ITA", "ITA", "hills", 25, 4, 3, 2, 4},
        {"it_south", "意大利南部", "ITA", "ITA", "hills", 10, 4, 3, 2, 3},
        {"eg_nile", "埃及尼罗河", "GBR", "GBR", "desert", 12, 3, 3, 2, 3}, {"eg_canal", "苏伊士运河", "GBR", "GBR", "desert", 25, 4, 3, 4, 3},
        {"ly_west", "的黎波里塔尼亚", "ITA", "ITA", "desert", 6, 3, 2, 2, 2}, {"ly_east", "昔兰尼加", "ITA", "ITA", "desert", 8, 4, 3, 3, 2},
        {"tn", "突尼斯", "FRA", "FRA", "hills", 6, 4, 3, 3, 3}, {"dz", "阿尔及利亚", "FRA", "FRA", "hills", 6, 4, 3, 2, 3}, {"ma", "摩洛哥", "FRA", "FRA", "mountains", 6, 4, 3, 2, 3},
        {"mt", "马耳他", "GBR", "GBR", "hills", 10, 4, 3, 4, 3}, {"gi", "直布罗陀", "GBR", "GBR", "hills", 10, 4, 2, 5, 3},
        {"no_south", "挪威南部", "GER", "GER", "mountains", 6, 4, 2, 2, 3}, {"dk", "丹麦", "GER", "GER", "plains", 6, 4, 2, 2, 4},
    };
    static const std::vector<std::vector<std::string>> nb = {
        {"uk_southeast", "uk_east", "uk_midlands"}, {"uk_london", "uk_southwest", "uk_midlands"}, {"uk_southeast", "uk_wales", "uk_midlands"},
        {"uk_london", "uk_midlands", "uk_north"}, {"uk_london", "uk_southeast", "uk_east", "uk_north", "uk_wales", "uk_southwest"},
        {"uk_midlands", "uk_east", "uk_northeast", "uk_wales", "uk_scotland"}, {"uk_north", "uk_scotland"}, {"uk_midlands", "uk_southwest", "uk_north"},
        {"uk_north", "uk_northeast"}, {"uk_scotland", "eire"}, {"uk_northern_ireland"},
        {"fr_paris", "be_flanders", "fr_normandy"}, {"fr_north", "fr_west", "fr_east", "fr_normandy"}, {"fr_north", "fr_paris", "fr_brittany"},
        {"fr_normandy", "fr_west"}, {"fr_paris", "fr_west", "fr_southwest"}, {"fr_west", "fr_south", "fr_southwest"}, {"fr_south", "fr_east"},
        {"fr_paris", "fr_south", "be_wallonia", "lu", "de_southwest"}, {"nl_east", "be_flanders"}, {"nl_west", "de_north", "de_west"},
        {"be_wallonia", "nl_west", "fr_north"}, {"be_flanders", "lu", "fr_east", "de_west"}, {"be_wallonia", "fr_east", "de_west"},
        {"de_west", "de_north", "de_central"}, {"de_north", "de_central", "de_berlin", "de_saxony", "be_wallonia", "lu", "fr_east", "de_southwest"},
        {"de_west", "de_berlin", "de_saxony", "de_south", "de_southwest"}, {"de_north", "de_central", "de_saxony"},
        {"de_central", "de_south", "de_southwest"}, {"de_west", "de_central", "de_south"}, {"de_central", "de_berlin", "de_south"},
        {"it_central"}, {"it_north", "it_south"}, {"it_central"}, {"eg_canal"}, {"eg_nile", "eg_canal", "ly_east"}, {"eg_nile", "tn"}, {"ly_west", "ly_east"},
        {"ly_west", "dz"}, {"dz", "tn"}, {"ma", "dz"}, {"it_south"}, {"ma"}, {"no_south"}, {"de_north"},
    };
    w.war.regions.clear();
    int i = 0;
    for (auto& r : rs) {
        Region x;
        x.id = r.id; x.name = r.zh; x.owner = r.owner; x.controller = r.ctrl; x.terrain = r.terrain;
        x.vp = r.vp; x.port = r.port; x.airbase = r.air; x.fort = r.fort; x.infra = r.infra;
        x.cx = 400 + (i % 10) * 120; x.cy = 300 + (i / 10) * 110;
        if (i < (int)nb.size()) x.neighbors = nb[i];
        w.war.regions.push_back(x);
        ++i;
    }
}

}  // namespace

void WarSim::load_map(World& w, const std::string& map_path) {
    bool ok = false;
    std::string txt = read_file(map_path, &ok);
    w.war.sea_zones = {{"sea_atlantic_north", "北大西洋", "", "", "sea", 0, 0, 0, 0, 0, 1.0, false, 811.1, 668.2, {}}};
    if (!ok) { fallback_regions(w); return; }
    std::string err;
    auto j = Json::parse(txt, &err);
    if (!j || !j->find("regions")) { fallback_regions(w); return; }
    if (!(*j)["sea_zones"].items().empty()) {
        w.war.sea_zones.clear();
        for (const auto& zone : (*j)["sea_zones"].items()) {
            Region region;
            region.id = zone["id"].str();
            region.name = zone["name"].str(region.id);
            region.terrain = "sea";
            region.cx = zone["cx"].num();
            region.cy = zone["cy"].num();
            if (!region.id.empty()) w.war.sea_zones.push_back(std::move(region));
        }
    }
    w.war.regions.clear();
    for (auto& rj : j->find("regions")->items()) {
        Region r;
        r.id = rj["id"].str();
        r.name = rj["name"].str(r.id);
        r.owner = rj["owner"].str("NEU");
        r.controller = rj["controller"].str(r.owner);
        r.terrain = rj["terrain"].str("plains");
        r.vp = rj["vp"].i();
        r.port = rj["port"].i(); r.airbase = rj["airbase"].i(); r.fort = rj["fort"].i(); r.infra = rj["infra"].i();
        r.cx = rj["cx"].num(); r.cy = rj["cy"].num();
        if (rj.has("neighbors"))
            for (auto& n : rj["neighbors"].items()) r.neighbors.push_back(n.str());
        if (!r.id.empty()) w.war.regions.push_back(r);
    }
    if (w.war.regions.size() < 20) fallback_regions(w);
}

namespace {

bool is_axis(const std::string& owner) {
    return owner == "GER" || owner == "ITA" || owner == "JPN" || owner == "ROM" || owner == "HUN";
}

bool is_allied(const std::string& owner) {
    return owner == "GBR" || owner == "FRA" || owner == "USA" || owner == "SOV" || owner == "GRE" || owner == "FFL";
}

std::pair<double, double> land_forces(const World& w, const std::string& region) {
    std::pair<double, double> strength{};
    const auto* area = w.war.region(region);
    for (const auto& unit : w.war.units) {
        if (!unit.active || unit.type == "fleet" || unit.region != region) continue;
        // 人回来了、装备丢光了的师照样能打，但打不动：装备完整度直接进战力。
        const double value = unit.strength * (0.5 + 0.5 * unit.org) * (0.4 + 0.6 * unit.equipment);
        if (is_axis(unit.owner)) strength.second += value;
        else if (is_allied(unit.owner) && (unit.owner != "FRA" || !w.flag("war_france_lost") ||
                                          (area && area->controller == "GBR"))) strength.first += value;
    }
    return strength;
}

}  // namespace

bool WarSim::north_africa_offensive(const World& w) {
    if (w.day < parse_date("1941-02-12") || w.day > parse_date("1942-11-07") || w.flag("el_alamein_won")) return false;
    return std::any_of(w.war.units.begin(), w.war.units.end(), [](const auto& unit) {
        return unit.active && is_axis(unit.owner) && unit.type != "fleet" &&
               (starts_with(unit.region, "ly_") || starts_with(unit.region, "eg_"));
    });
}

void WarSim::refresh_battle_boost(Theater& theater, int day) {
    theater.battle_boost_val = 0;
    theater.battle_boost_days = 0;
    for (const auto& [action, ready] : theater.intervene_cd) {
        if (ready <= day || (action != "air_support" && action != "rush_supply")) continue;
        theater.battle_boost_days = std::max(theater.battle_boost_days, ready - day);
        theater.battle_boost_val += action == "air_support" ? 0.15 : 0.10;
    }
}

TheaterForces WarSim::theater_forces(const World& w, const std::string& id) {
    TheaterForces forces;
    const auto* deployment = w.war.deployed(id);
    if (id == "atlantic") {
        forces.allied = deployment ? deployment->escorts : 0;
        forces.enemy = w.war.u_boats;
        forces.has_contact = forces.enemy > 0 && !w.flag("reims_surrender");
        return forces;
    }
    const double reserves = deployment ? deployment->divisions : 0;
    forces.allied = reserves;
    std::set<std::string> enemy_regions;
    for (const auto& region : w.war.regions) {
        if (theater_of(region.id) != id) continue;
        const auto [allied, enemy] = land_forces(w, region.id);
        forces.allied += allied;
        if (enemy > 0.05) enemy_regions.insert(region.id);
        if (allied > 0.05 && enemy > 0.05) forces.has_contact = true;
        if (id == "home" || (allied <= 0.05 && (reserves <= 0 || !is_allied(region.controller)))) continue;
        for (const auto& neighbor : region.neighbors) {
            const auto [near_allied, near_enemy] = land_forces(w, neighbor);
            if (near_enemy > 0.05) {
                enemy_regions.insert(neighbor);
                forces.has_contact = true;
            }
        }
    }
    for (const auto& region : enemy_regions) forces.enemy += land_forces(w, region).second;
    if (id == "home") forces.has_contact = forces.enemy > 0.05;
    if (id == "france" && w.flag("bef_pocket") && !w.flag("dynamo_done") && forces.allied > 0.05)
        forces.has_contact = true;
    if (id == "mediterranean" && north_africa_offensive(w)) {
        forces.has_contact = true;
        forces.enemy = std::max(forces.enemy, 5.5);
    }
    if (id == "middle_east" && north_africa_offensive(w)) {
        forces.has_contact = true;
        forces.enemy = std::max(forces.enemy, 8.5);
    }
    if (id == "far_east" && w.flag("far_east_war") && !w.flag("vj_day")) {
        forces.has_contact = true;
        forces.enemy = std::max(forces.enemy, 4.0);
    }
    return forces;
}

double WarSim::theater_strength(const World& w, const std::string& id) {
    return theater_forces(w, id).allied;
}

int WarSim::escort_need(const World& w) {
    const int year_pressure = w.day >= parse_date("1942-01-01") ? 6 :
                              w.day >= parse_date("1941-01-01") ? 3 : 0;
    return 20 + year_pressure + static_cast<int>(w.war.u_boats / 18.0);
}

double WarSim::theater_power(const World& w, const Theater& theater, double strength) {
    const auto* deployment = w.war.deployed(theater.id);
    const int air = deployment ? deployment->air : 0;
    const double air_factor = air == 0 ? 0.82 : 1.0 + 0.045 * std::min(air, 8);
    double posture = 1.0;
    if (theater.posture == "attack") posture = 0.9 + 0.55 * theater.readiness;
    else if (theater.posture == "hold") posture = 1.12;
    else if (theater.posture == "retreat") posture = 0.7;
    const double boost = theater.battle_boost_days > 0 ? theater.battle_boost_val : 0.0;
    // 丘吉尔步兵坦克：装甲兵跟得上步兵，地面战力整体抬一点。
    const double armor = tech_done(w, "churchill_tank") ? 1.05 : 1.0;
    return strength * armor * (0.65 + 0.35 * theater.readiness) * (0.85 + 0.2 * theater.morale) *
           (0.65 + 0.35 * w.war.raw_eff) * posture * (air_factor + boost);
}

void WarSim::init(World& w, const std::string& map_path) {
    init_deployment(w);
    load_map(w, map_path);
    // 后勤数值表：与地图同一个根目录（<root>/assets/map/regions.json → <root>/content/data/...）
    {
        const auto slash = map_path.find("assets/");
        const std::string root = slash == std::string::npos ? std::string(".") : map_path.substr(0, slash);
        Logistics::load_table(path_join(root, "content/data/war_logistics.json"));
    }

    w.war.theaters = {
        {"home", "本土", "alan_brooke", "defend", 0, 0.7, 0.6},
        {"france", "法国", "gort", "defend", 0, 0.6, 0.5},
        {"atlantic", "大西洋", "pound", "defend", 0, 0.7, 0.55},
        {"mediterranean", "地中海", "cunningham", "defend", 0, 0.7, 0.6},
        {"middle_east", "中东", "wavell", "defend", 0, 0.65, 0.6},
        {"balkans", "巴尔干", "alan_brooke", "defend", 0, 0.6, 0.5},
        {"russia", "苏联战场", "stalin", "defend", 0, 0.7, 0.6, true},
        {"far_east", "远东与太平洋", "pound", "defend", 0, 0.6, 0.5},
    };

    w.war.effort = effort_of(w);

    // ---- 英国远征军（BEF）：1940-05-10 在法国与低地国家 13 个师 ----
    static const char* bef[] = {"fr_north", "be_flanders", "be_flanders", "fr_north", "be_flanders", "fr_north", "be_flanders", "fr_north", "be_flanders", "fr_north"};
    static const char* bef_name[] = {"第1师", "第2师", "第3师", "第4师", "第5师", "第42师", "第44师", "第48师", "第50师", "第51高地师"};
    for (int i = 0; i < 10; ++i) add_unit(w, "bef_" + std::to_string(i + 1), bef_name[i], "infantry", kUk, bef[i], 1.0, 0.25);
    add_unit(w, "bef_arm", "第1装甲师", "armored", kUk, "fr_north", 1.0, 0.2);
    add_unit(w, "bef_tank", "第1陆军坦克旅", "armored", kUk, "be_flanders", 0.8, 0.2);
    // 法国盟军（象征）
    add_unit(w, "fra_1", "法国第1集团军", "infantry", "FRA", "fr_north", 1.0, 0.25);
    add_unit(w, "fra_2", "法国第2集团军", "infantry", "FRA", "fr_east", 1.0, 0.25);
    add_unit(w, "fra_3", "法国第3集团军", "infantry", "FRA", "fr_paris", 1.0, 0.25);
    add_unit(w, "bel_1", "比利时军", "infantry", "NEU", "be_wallonia", 0.9, 0.2);
    add_unit(w, "nl_1", "荷兰军", "infantry", "NEU", "nl_west", 0.8, 0.2);

    // ---- 本土军 ----
    static const char* home_reg[] = {"uk_london", "uk_southeast", "uk_southwest", "uk_east", "uk_midlands", "uk_north", "uk_northeast", "uk_wales", "uk_scotland", "uk_northern_ireland"};
    for (int i = 0; i < 20; ++i)
        add_unit(w, "home_" + std::to_string(i + 1), "本土第" + std::to_string(i + 1) + "师", "infantry", kUk, home_reg[i % 10], 0.8, 0.15);
    add_unit(w, "home_arm1", "本土第1装甲师", "armored", kUk, "uk_midlands", 0.7, 0.15);
    add_unit(w, "home_arm2", "本土第2装甲师", "armored", kUk, "uk_north", 0.7, 0.15);

    // ---- 舰队（海军单位，不参与陆战）----
    add_unit(w, "fleet_home", "本土舰队", "fleet", kUk, "uk_scotland", 1.0, 0.4);
    add_unit(w, "fleet_med", "地中海舰队", "fleet", kUk, "eg_nile", 1.0, 0.4);
    add_unit(w, "fleet_atl", "大西洋护航群", "fleet", kUk, "uk_north", 1.0, 0.3);

    // ---- 中东 ----
    add_unit(w, "me_1", "第4印度师", "infantry", kUk, "eg_nile", 1.0, 0.25);
    add_unit(w, "me_2", "第7装甲师", "armored", kUk, "eg_nile", 0.8, 0.2);
    add_unit(w, "me_3", "第6澳大利亚师", "infantry", kUk, "eg_canal", 0.9, 0.2);
    add_unit(w, "me_4", "英第1骑兵师", "infantry", kUk, "eg_canal", 0.7, 0.15);

    // ---- 轴心国 ----
    static const char* ger_reg[] = {"de_west", "de_west", "de_southwest", "de_west", "de_southwest", "de_central", "de_north", "de_west", "de_south", "de_saxony"};
    static const char* ger_name[] = {"第1装甲师", "第2装甲师", "第5装甲师", "第6装甲师", "第7装甲师", "第9装甲师", "第10装甲师", "第15装甲师", "第4装甲师", "第3装甲师"};
    for (int i = 0; i < 10; ++i) add_unit(w, "ger_pz" + std::to_string(i + 1), ger_name[i], "armored", kAxis, ger_reg[i], 1.0, 0.35);
    for (int i = 0; i < 30; ++i)
        add_unit(w, "ger_" + std::to_string(i + 1), "德第" + std::to_string(i + 1) + "步兵师", "infantry", kAxis, ger_reg[i % 10], 1.0, 0.3);
    add_unit(w, "ita_1", "意大利第10集团军", "infantry", "ITA", "ly_west", 1.0, 0.2);
    add_unit(w, "ita_2", "意大利第5集团军", "infantry", "ITA", "ly_east", 1.0, 0.2);
    add_unit(w, "ita_3", "意大利第4集团军", "infantry", "ITA", "it_north", 1.0, 0.2);

    // ---- 生产 ----
    // 工厂总数固定（见 refresh_factory_pool）。军线多一座，民线就少一座；
    // 民线（或闲置工厂）太少会挤压消费——配给、黑市、民怨。
    w.war.production = {
        {"inf_eq", "步兵装备", 8, 12, 0.75, 5000, 8000},
        {"artillery", "火炮", 4, 4, 0.70, 800, 1200},
        {"fighter", "战斗机", 6, 6, 0.80, 900, 1200},
        {"bomber", "轰炸机", 4, 3, 0.70, 500, 600},
        {"escort", "护航舰", 3, 1.5, 0.70, 40, 60},
        {"merchant", "商船", 5, 2, 0.80, 18.2, 20},
        {"civilian", "民用品", 6, 6, 0.85, 0, 0},
    };
    for (auto& p : w.war.production) p.base_need = p.need;
    refresh_factory_pool(w);
    w.war.research_slots = 6;
    w.war.techs.clear();
    add_tech(w, "radar_chain_home", "本土链雷达", 40, "海岸雷达网。不列颠空战的眼睛。");
    add_tech(w, "shadow_factories", "影子工厂", 30, "民转军产能。飞机产量的倍增器。");
    add_tech(w, "magnetron", "磁控管", 90, "厘米波雷达的核心。蒂泽德使团带去美国的“最宝贵的货物”。");
    add_tech(w, "bombe", "炸弹机", 60, "图灵的机电解密装置。");
    add_tech(w, "jet_engine", "喷气发动机", 150, "惠特尔的涡轮喷气。被空军部忽视了十年。");
    add_tech(w, "penicillin", "盘尼西林", 120, "牛津团队。感染不再等于死亡。");
    add_tech(w, "hedgehog", "刺猬弹", 50, "反潜迫击炮。");
    add_tech(w, "asdic", "ASDIC 声呐", 45, "水下听音。");
    add_tech(w, "escort_carrier", "护航航母", 110, "大西洋中段补上空中缺口。");
    add_tech(w, "synthetic_rubber", "合成橡胶", 100, "失去马来亚后的替代。");
    add_tech(w, "churchill_tank", "丘吉尔步兵坦克", 80, "以他命名的坦克。");
    add_tech(w, "mosquito", "蚊式轰炸机", 95, "木质奇迹。");
    add_tech(w, "tallboy", "高脚柜炸弹", 120, "巴恩斯·沃利斯的地震炸弹。");
    add_tech(w, "colossus", "巨人机", 130, "弗劳尔斯与多利斯山的电子计算机。");
    add_tech(w, "tube_alloys", "合金管计划", 240, "英国核计划。");
    add_tech(w, "operations_research", "运筹学", 40, "布莱克特与“教授们”。用数学打仗。");
    add_tech(w, "home_guard_pike", "地方军长矛", 20, "绝望的武器。也是意志。");
    if (w.war.techs.size() >= 2) { w.war.techs[0].active = true; w.war.techs[0].progress = 0.35; w.war.techs[1].active = true; w.war.techs[1].progress = 0.6; }

    w.war.convoys = {
        {"HX-1", "uk_north", "us_ny", 0.4, 0.3}, {"HX-2", "uk_liverpool", "us_ny", 0.1, 0.2}, {"SL-1", "uk_london", "eg_canal", 0.6, 0.35},
    };
    w.war.tonnage = 18.2; w.war.import_need = 1.0; w.war.sinkings_week = 0.02; w.war.u_boats = 8; w.war.escorts = 40;
    w.war.fighters = 900; w.war.bombers = 500; w.war.losses_week = 30; w.war.raids_week = 0; w.war.air_superiority = 0.6;

    for (auto& t : w.war.theaters) t.strength = theater_strength(w, t.id);
    Logistics::init(w);
}

namespace {

void credit_theater_order(World& world, const std::string& theater, const std::string& posture, double amount) {
    if (theater == "home" || theater == "france") {
        if (world.day < parse_date("1940-06-05")) {
            world.move_crises("dunkirk_window", posture == "retreat" || posture == "hold" || posture == "defend" ? amount : -amount);
        } else {
            world.move_crises("channel", posture == "retreat" ? -amount : amount);
            world.move_crises("air", posture == "retreat" ? -amount : amount * 0.6);
            world.move_crises("landing", posture == "retreat" ? -amount : amount);
        }
    } else if (theater == "middle_east" || theater == "mediterranean") {
        world.move_crises("med", posture == "retreat" ? -amount : amount);
    }
}

}  // namespace

std::string WarSim::canonical_posture(const std::string& posture) {
    return posture == "counter" || posture == "all_out" ? "attack" : posture;
}

static std::string posture_block(const World& w, const Theater& theater, const std::string& posture,
                                 const TheaterForces& forces) {
    if (theater.foreign) return "外国战区不能下训令";
    if (posture != "defend" && posture != "hold" && posture != "attack" && posture != "retreat") return "没有这种训令";
    if (!forces.has_contact && theater.id == "home") {
        if (posture == "attack") return "本土当前无登陆敌军，不能发起地面攻势";
        if (posture == "retreat") return "本土当前无地面交战，不能下令撤退";
        return "";
    }
    if (!forces.has_contact && forces.allied <= 0.05) return "暂无驻军，等待反攻窗口";
    if (posture == "defend") return "";
    if (!forces.has_contact) return "该战区当前没有接敌";
    if ((posture == "attack" || posture == "hold") && forces.allied <= 0.05) return "该战区没有可用驻军";
    if (posture == "attack") {
        if (theater.readiness < WarSim::attack_readiness_gate()) return "战区准备度不足 45%，请先整备";
        const auto* deployment = w.war.deployed(theater.id);
        if (theater.id == "atlantic" && (!deployment || deployment->escorts < WarSim::escort_need(w)))
            return "护航编队不足，无法主动猎潜";
    }
    if (posture == "retreat" && theater.control >= 0.65 && forces.allied >= forces.enemy)
        return "防线尚稳，未到撤退条件";
    return "";
}

std::string WarSim::posture_reason(const World& w, const Theater& theater, const std::string& posture) {
    return posture_block(w, theater, canonical_posture(posture), theater_forces(w, theater.id));
}

std::string WarSim::order_reason(const World& w, const Theater& theater, const std::string& requested) {
    const auto posture = canonical_posture(requested);
    const auto reason = posture_reason(w, theater, posture);
    if (!reason.empty()) return reason;
    if (canonical_posture(theater.posture) == posture && !theater.can_reaffirm(w.day))
        return "60天内已重申过训令，前线需要新部署或增援";
    return "";
}

bool WarSim::set_posture(World& w, const std::string& theater, const std::string& requested, std::string* err) {
    Theater* t = w.war.theater(theater);
    if (!t) { if (err) *err = "没有这个战区"; return false; }
    const auto posture = canonical_posture(requested);
    const auto reason = order_reason(w, *t, posture);
    if (!reason.empty()) { if (err) *err = reason; return false; }
    if (canonical_posture(t->posture) == posture) return reaffirm_order(w, theater, err);
    const std::string crisis_order = "crisis_order_" + theater;
    const auto credited = w.flag_day.find(crisis_order);
    t->posture = posture;
    if (credited == w.flag_day.end() || w.day - credited->second >= 7) {
        t->last_order_day = w.day;
        w.war.last_order_day = w.day;
        credit_theater_order(w, theater, posture, 6);
        w.set_flag(crisis_order);
        w.flag_day[crisis_order] = w.day;
    }
    return true;
}

bool WarSim::reaffirm_order(World& w, const std::string& theater, std::string* err) {
    Theater* target = w.war.theater(theater);
    if (!target || target->foreign) { if (err) *err = "该战区不能重申训令"; return false; }
    if (!target->can_reaffirm(w.day)) {
        if (err) *err = "60天内已重申过训令，前线需要新部署或增援";
        return false;
    }
    const auto posture = canonical_posture(target->posture);
    const auto reason = posture_reason(w, *target, posture);
    if (!reason.empty()) { if (err) *err = reason; return false; }
    target->posture = posture;
    target->last_reaffirm_day = w.day;
    target->last_order_day = w.day;
    w.war.last_order_day = w.day;
    credit_theater_order(w, theater, posture, 4);
    return true;
}

Json WarSim::theater_snapshot(const World& w, const Theater& theater) {
    const auto forces = theater_forces(w, theater.id);
    const bool naval = theater.id == "atlantic";
    const bool home = theater.id == "home" && !forces.has_contact;
    Json state = Json::obj();
    state["id"] = theater.id; state["name"] = theater.name; state["commander"] = theater.commander;
    state["posture"] = canonical_posture(theater.posture);
    state["foreign"] = theater.foreign;
    state["control"] = theater.control; state["readiness"] = theater.readiness; state["morale"] = theater.morale;
    state["strength"] = forces.allied; state["allied_strength"] = forces.allied; state["enemy_strength"] = forces.enemy;
    state["has_contact"] = forces.has_contact; state["is_naval"] = naval;
    state["reaffirm_cooldown"] = theater.reaffirm_cooldown(w.day);
    state["battle_boost_days"] = theater.battle_boost_days;
    state["battle_boost_val"] = theater.battle_boost_val;
    // 师团存量、补给存量、伤亡去向（war_logistics.cpp）
    for (const auto& [key, value] : Logistics::theater_snapshot(w, theater.id).o) state[key] = value;
    char count[48];
    std::snprintf(count, sizeof(count), "%.1f", forces.allied);
    state["unit_label"] = naval ? std::to_string(static_cast<int>(forces.allied)) + " 支护航舰队" : std::string(count) + " 师";
    state["region_ids"] = Json::arr();
    std::string regions;
    int named = 0;
    auto add_region = [&](const Region& region) {
        if (theater_of(region.id) != theater.id) return;
        state["region_ids"].push(region.id);
        if (named++ < 4) {
            if (!regions.empty()) regions += " · ";
            regions += region.name;
        }
    };
    for (const auto& region : w.war.regions) add_region(region);
    for (const auto& region : w.war.sea_zones) add_region(region);
    state["regions_zh"] = regions.empty() ? "暂无管辖地区" : regions;
    const double power = naval ? forces.allied / escort_need(w) :
        theater_power(w, theater, forces.allied) / std::max(0.05, forces.enemy);
    std::string level = "calm", threat = "暂无接敌", hint = "维持整备，留意邻近战区的调防请求。";
    if (!forces.has_contact && forces.allied <= 0.05 && !home) {
        level = "vacant"; threat = "暂无驻军"; hint = "等待反攻窗口。";
    } else if (home) {
        threat = "无地面接敌 · 防空戒备"; hint = "可抽调预备师或空军支援外线，留足本土防空兵力。";
    } else if (forces.has_contact) {
        if (theater.control < 0.28 || (naval && w.war.tonnage < 13.5) || (!naval && power < 0.55)) {
            level = "critical"; threat = "防线告急"; hint = "立即增援，视战况死守要地或撤出前沿。";
        } else if (power < 1.0 || theater.readiness < 0.45) {
            level = "tense"; threat = "兵力或补给吃紧"; hint = "稳守整备，补充空军与前线兵力。";
        } else {
            level = "active"; threat = "交战中"; hint = "准备充足时可发起短期主动攻势。";
        }
        if (naval) hint = "大西洋需要 " + std::to_string(escort_need(w)) + " 支护航舰队，按吨位与沉船走势调防。";
    }
    state["threat_level"] = level; state["threat_zh"] = threat; state["pressure_zh"] = threat;
    state["recommended_hint"] = hint;
    struct Posture { const char* id; const char* label; const char* naval; const char* effect; };
    static constexpr Posture postures[] = {
        {"defend", "稳守整备", "分散护航", "恢复准备度，降低伤亡与消耗"},
        {"hold", "死守要地", "护航死守", "阻滞敌军推进，持续消耗准备度和装备"},
        {"attack", "主动攻势", "主动猎潜", "争取战果，提高伤亡和装备消耗"},
        {"retreat", "有序撤退", "收缩航线", "减少伤亡，代价是控制度或进口下降"},
    };
    state["allowed_postures"] = Json::arr();
    for (const auto& posture : postures) {
        const std::string id = posture.id;
        const auto reason = posture_block(w, theater, id, forces);
        Json option = Json::obj();
        option["id"] = id;
        option["label"] = naval ? posture.naval : home && id == "defend" ? "防空整备" :
                          home && id == "hold" ? "全国戒备" : posture.label;
        option["enabled"] = reason.empty(); option["reason"] = reason;
        option["effect_short"] = !reason.empty() ? "" : home && id == "hold" ?
                                 "压低空袭平民伤亡，消耗准备度与油料" : posture.effect;
        state["allowed_postures"].push(std::move(option));
    }
    return state;
}

bool WarSim::set_production(World& w, const std::string& line, int factories) {
    // 工厂总数是固定的：军线多一座，别的线就少一座。转产要时间——效率按搬动的工厂数往下掉。
    int others = 0;
    ProdLine* target = nullptr;
    for (auto& p : w.war.production) {
        if (p.id == line) target = &p;
        else others += p.factories;
    }
    if (!target) return false;
    int want = std::max(0, std::min(w.war.factories_total - others, factories));
    int moved = std::abs(want - target->factories);
    target->factories = want;
    // 转产损耗：每搬动一座工厂，该线效率掉 4 个点（不低于 0.3）。产线要重新调工装、培训工人。
    if (moved > 0) target->efficiency = std::max(0.3, target->efficiency - 0.04 * moved);
    target->output = production_output(target->id, target->factories);
    target->tended_day = w.day;   // 首相动过这条线：接下来一段时间它不会自己烂下去
    refresh_civilian_share(w);
    return true;
}

// 每座工厂的日产出（不同产线的工时不同）
double WarSim::production_output(const std::string& line, int factories) {
    double k = 1.0;
    if (line == "inf_eq") k = 1.5;
    else if (line == "artillery") k = 1.0;
    else if (line == "escort") k = 0.5;
    else if (line == "merchant") k = 0.4;
    else if (line == "civilian") k = 1.0;
    return factories * k;
}

// 民线占比：民用品不足会挤压消费（配给、黑市、民怨）
void WarSim::refresh_civilian_share(World& w) {
    int civ = 0, total = 0;
    for (auto& p : w.war.production) {
        total += p.factories;
        if (p.id == "civilian") civ = p.factories;
    }
    // 闲置工厂也在造民用品
    int idle = std::max(0, w.war.factories_total - total);
    w.war.civilian_share = w.war.factories_total > 0 ? (double)(civ + idle) / w.war.factories_total : 0.0;
}

void WarSim::refresh_factory_pool(World& w) {
    // 工业产能：ic 越高，工厂越多（影子工厂、租借物资、美国船坞都算在 ic 里）
    int total = (int)std::lround(20.0 + 0.5 * w.stat("ic"));
    w.war.factories_total = std::max(24, total);
    refresh_civilian_share(w);
}

bool WarSim::start_research(World& w, const std::string& tech) {
    int active = 0;
    for (auto& t : w.war.techs)
        if (t.active) ++active;
    if (active >= w.war.research_slots) return false;
    for (auto& t : w.war.techs)
        if (t.id == tech && !t.done && !t.active) {
            if (w.day < t.retry_day) return false;   // 刚失败过：方案要压一阵才能再提
            t.active = true;
            return true;
        }
    return false;
}

bool WarSim::tech_done(const World& w, const std::string& id) {
    for (const auto& t : w.war.techs)
        if (t.id == id) return t.done;
    return false;
}

double WarSim::research_odds(const World& w, const Tech& tech) {
    // 越大的课题越难成；科学顾问、工业产能、失败的经验各有加减；红签催办是赶工，压低把握。
    double p = clampd(0.92 - tech.days / 600.0, 0.55, 0.90);
    if (const Person* lindemann = w.person("lindemann")) p += 0.20 * (lindemann->trust - 50.0) / 50.0;
    p += 0.10 * clampd((w.stat("ic") - 30.0) / 30.0, -1.0, 1.0);
    p += std::min(0.16, 0.08 * tech.failed);
    p -= 0.12 * tech.rushed;
    return clampd(p, 0.15, 0.95);
}

std::string WarSim::research_band(double p) {
    return p >= 0.85 ? "十拿九稳" : p >= 0.65 ? "多半能成" : p >= 0.45 ? "五五开" : "没把握";
}

std::string WarSim::research_note(const World& w, const Tech& tech) {
    std::vector<std::string> parts;
    if (const Person* lindemann = w.person("lindemann")) {
        if (lindemann->trust >= 60) parts.push_back("林德曼亲自盯着");
        else if (lindemann->trust < 45) parts.push_back("林德曼心里没底");
    }
    const double ic = w.stat("ic");
    if (ic >= 40) parts.push_back("工厂有余力");
    else if (ic < 25) parts.push_back("工厂排不开");
    if (tech.rushed > 0) parts.push_back("被红签催办过 " + std::to_string(tech.rushed) + " 次");
    if (tech.failed > 0) parts.push_back("上次失败后改过方案");
    if (parts.empty()) return "按部就班，没有特别顺或特别卡的地方";
    std::string out;
    for (size_t i = 0; i < parts.size() && i < 2; ++i) {
        if (i) out += "；";
        out += parts[i];
    }
    return out;
}

std::string WarSim::theater_of(const std::string& id) {
    if (starts_with(id, "uk_")) return "home";
    if (starts_with(id, "sea_atlantic_") || id == "sea_western_approaches" || id == "sea_north_atlantic" ||
        id == "sea_caribbean") return "atlantic";
    if (starts_with(id, "sea_med_") || id == "sea_aegean" || id == "sea_adriatic") return "mediterranean";
    if (starts_with(id, "sea_pacific_") || id == "sea_south_china" || id == "sea_indian_bay" ||
        starts_with(id, "jp_") || id == "sg" || id == "my" || id == "hk") return "far_east";
    if (starts_with(id, "fr_") || starts_with(id, "be_") || starts_with(id, "nl_")) return "france";
    if (starts_with(id, "eg_") || starts_with(id, "ly_") || starts_with(id, "pa") || id == "iq" || id == "ir" || id == "sy") return "middle_east";
    if (id == "mt" || id == "gi" || id == "cy" || id == "tn" || id == "dz" || id == "ma" ||
        starts_with(id, "it_") || starts_with(id, "gr_")) return "mediterranean";
    if (starts_with(id, "yu_") || id == "bg" || id == "ro" || id == "hu") return "balkans";
    if (starts_with(id, "pl_") || id == "baltic" || id == "by" || starts_with(id, "ua_") || starts_with(id, "su_") || id == "fi" || id == "no_north") return "russia";
    return "";
}

void WarSim::eastern_unit(World& w, const std::string& id, const std::string& region, double strength) {
    for (auto& unit : w.war.units) {
        if (unit.id != id) continue;
        if (region.empty()) { unit.active = false; return; }
        if (Region* target = w.war.region(region)) {
            unit.region = target->id;
            unit.strength = strength;
            target->front = true;
        }
        return;
    }
    Region* target = w.war.region(region);
    if (!target) return;
    const bool german = starts_with(id, "ger_");
    static const std::map<std::string, const char*> names = {
        {"ger_east_7", "德军第7装甲师"}, {"ger_east_16", "德军第16装甲师"},
        {"ger_east_1", "德军第1步兵师"}, {"ger_east_13", "德军第13装甲师"},
        {"sov_east_13", "苏军第13近卫步兵师"}, {"sov_east_1", "苏军第1近卫摩托化师"},
        {"sov_east_70", "苏军第70步兵师"}, {"sov_east_112", "苏军第112步兵师"},
    };
    add_unit(w, id, names.at(id), starts_with(id, "ger_") && id != "ger_east_1" ? "armored" : "infantry",
             german ? "GER" : "SOV", region, strength, 0.35);
    target->front = true;
}

void WarSim::restore_eastern_front(World& w) {
    if (!w.flag("barbarossa")) return;
    for (const auto& unit : w.war.units)
        if (unit.id == "ger_east_7") return;
    const bool late = w.flag("stalingrad_surrender");
    const bool west = w.flag("bagration_front") || w.flag("vistula_oder");
    std::string central = "pl_east";
    if (w.flag("b41_minsk")) central = "by";
    if (w.flag("b41_smolensk")) central = "su_smolensk";
    if (w.flag("typhoon") && !w.flag("fall_blau")) central = "su_moscow";
    if (w.flag("kursk")) central = "by";
    if (west) central = w.flag("vistula_oder") ? "de_berlin" : "pl_east";
    eastern_unit(w, "ger_east_7", central);
    eastern_unit(w, "ger_east_1", "baltic", 0.75);
    eastern_unit(w, "sov_east_70", "su_leningrad", 0.85);
    eastern_unit(w, "sov_east_1", west ? "by" : "su_moscow");
    if (w.flag("stalingrad")) {
        eastern_unit(w, "sov_east_13", late ? "ua_east" : "su_volga");
        if (!late) eastern_unit(w, "ger_east_16", "su_volga", 0.65);
        eastern_unit(w, "ger_east_13", late ? "ua_east" : "su_caucasus", 0.60);
    }
    if (w.flag("fall_blau")) eastern_unit(w, "sov_east_112", "su_ural", 0.75);
    if (!w.flag("kursk") && w.flag("b41_smolensk"))
        if (Region* region = w.war.region("su_smolensk")) w.change_controller(*region, "GER");
    if (w.flag("reims_surrender")) {
        eastern_unit(w, "ger_east_7", "");
        eastern_unit(w, "ger_east_1", "");
        eastern_unit(w, "ger_east_13", "");
    }
}

void WarSim::refresh_fronts(World& w) {
    War& war = w.war;
    war.fronts.clear();
    auto side = [](const std::string& c) -> int {   // 1 = 盟国，-1 = 轴心，0 = 其他
        if (c == "GBR" || c == "USA" || c == "FRA" || c == "SOV") return 1;
        if (c == "GER" || c == "ITA" || c == "JPN") return -1;
        return 0;
    };
    // 每个区域的驻军（按阵营合计）
    std::map<std::string, std::pair<double, double>> force;   // 区域 -> (盟军, 轴心)
    for (auto& u : war.units) {
        if (!u.active || u.type == "fleet") continue;
        int s = side(u.owner);
        if (s == 0) continue;
        auto& f = force[u.region];
        if (s > 0) f.first += u.strength; else f.second += u.strength;
    }
    // 实际阵营：控制者是参战国就按控制者；中立国区域里驻着哪一方的军队就算哪一方。
    // （否则会出现"瑞士—法国南部""土耳其—高加索"这种幽灵战线，每天凭空结算英军伤亡。）
    auto eff_side = [&](const Region& r) -> int {
        int s = side(r.controller);
        if (s != 0) return s;
        auto it = force.find(r.id);
        if (it == force.end()) return 0;
        const double al = it->second.first, ax = it->second.second;
        if (al > 0.01 && ax <= 0.01) return 1;
        if (ax > 0.01 && al <= 0.01) return -1;
        return 0;
    };
    for (auto& a : war.regions) {
        for (auto& bid : a.neighbors) {
            if (bid <= a.id) continue;   // 每对只算一次
            const Region* b = war.region(bid);
            if (!b) continue;
            if (a.controller == b->controller) continue;
            if (!a.front && !b->front) continue;
            int sa = eff_side(a), sb = eff_side(*b);
            if (sa == 0 || sb == 0) continue;   // 有一方既非参战国也没驻军：不是战线
            if (sa == sb) continue;   // 同阵营不同控制者（如自由法国/维希）不算战线
            // 进攻方：看盟军所在战区的方针；防守方针时由轴心进攻
            const Region* allied = sa > 0 ? &a : b;
            const Region* axis = sa > 0 ? b : &a;
            std::string th = theater_of(allied->id);
            std::string posture = "defend";
            for (auto& t : war.theaters) if (t.id == th) posture = t.posture;
            bool we_attack = posture == "attack";
            const Region* att = we_attack ? allied : axis;
            const Region* def = we_attack ? axis : allied;
            double fa = force[att->id].first + force[att->id].second;
            double fd = force[def->id].first + force[def->id].second;
            Front f;
            f.a = att->id;
            f.b = def->id;
            f.attacker = att->controller;
            // 推进度：进攻方在两个区域里的兵力占比（0.5 = 僵持）
            f.progress = (fa + fd) > 0.01 ? clampd(fa / (fa + fd), 0, 1) : 0.5;
            f.active = (fa + fd) > 0.01;
            war.fronts.push_back(f);
        }
    }
}

namespace {

struct Intervention {
    const char* id;
    const char* label;
    const char* cost;
    const char* effect;
};

constexpr Intervention interventions[] = {
    {"air_support", "紧急空军支援", "1 小时 · 战斗机库存 −25", "未来 5 天战区空中支援 +15%，降低伤亡"},
    {"rush_supply", "红签急运补给", "1 张本日办结 · 政治资本 −1", "准备度 +10%，未来 5 天补给加成 +10%"},
    {"hold_order", "电令就地死守", "1 小时", "切换到死守姿态，阻滞敌军推进"},
};

std::string formation(const World& w, const std::string& region, bool axis) {
    for (const auto& unit : w.war.units)
        if (unit.active && unit.region == region && (axis ? is_axis(unit.owner) : is_allied(unit.owner)))
            return unit.name;
    return axis ? "轴心国前线部队" : "盟军前线部队";
}

}  // namespace

std::string WarSim::intervention_reason(const World& w, const Theater& theater, const std::string& action) {
    if (action != "rush_supply" && action != "air_support" && action != "hold_order") return "没有这种战地干预";
    if (!w.ending.empty() || theater.foreign) return "当前不能向该战区下达战地指令";
    const auto cd = theater.intervene_cd.find(action);
    if (cd != theater.intervene_cd.end() && cd->second > w.day)
        return "指令冷却中，还需 " + std::to_string(cd->second - w.day) + " 天";
    if (action == "rush_supply") {
        if (w.action_slips_left < 1) return "今天的本日办结红签已用完";
        if (w.stat("political_capital") < 1) return "政治资本不足";
    } else {
        if (w.hours_left < 1) return "本时段需预留 1 小时";
        if (action == "hold_order") {
            if (theater.posture == "hold") return "该战区已在执行死守指令";
            return posture_reason(w, theater, "hold");
        }
        const auto stock = std::find_if(w.war.production.begin(), w.war.production.end(),
                                       [](const auto& line) { return line.id == "fighter"; });
        if (stock == w.war.production.end() || stock->stock < 25 || w.war.fighters < 25)
            return "战斗机库存不足 25 架";
    }
    return "";
}

void WarSim::report_battles(World& w) {
    auto& war = w.war;
    war.active_battles = Json::arr();
    std::map<std::string, TheaterForces> forces;
    auto add = [&](const Region& region, const std::string& theater, const std::string& kind, double intensity,
                   const std::string& attacker, const std::string& defender, const std::string& note) {
        for (const auto& battle : war.active_battles.items())
            if (battle["region_id"].str() == region.id && battle["kind"].str() == kind) return;
        const auto* front = war.theater(theater);
        const auto* deployment = war.deployed(theater);
        const int air = deployment ? deployment->air : 0;
        if (!forces.contains(theater)) forces.emplace(theater, theater_forces(w, theater));
        const auto force = forces.at(theater);
        const double boost = front && front->battle_boost_days > 0 ? front->battle_boost_val : 0;
        double allied = front ? theater_power(w, *front, force.allied) : 0;
        double enemy = force.enemy;
        Json item = Json::obj();
        item["id"] = "battle_" + region.id + (kind == "air" ? "_air" : "");
        item["region_id"] = region.id; item["region_name"] = region.name;
        item["theater_id"] = theater; item["theater_name"] = front ? front->name : "欧洲大陆";
        item["kind"] = kind; item["intensity"] = clampd(intensity, 0.2, 1.0);
        item["intensity_key"] = intensity >= 0.65 ? "fierce" : "active";
        item["attacker_name"] = attacker; item["defender_name"] = defender;
        item["note"] = note;
        Json modifiers = Json::arr();
        if (kind == "sea") {
            const int need = escort_need(w);
            allied = force.allied * (0.65 + 0.35 * (front ? front->readiness : 0.5)) *
                     (1.0 + 0.05 * air + boost);
            if (front && front->posture == "hold") allied *= 1.22;
            if (front && front->posture == "attack") allied *= 1.35;
            if (front && front->posture == "retreat") allied *= 0.75;
            enemy = need;
            item["status_zh"] = war.tonnage < 13.5 ? "狼群封锁 · 吨位告急" : "护航队遭遇潜艇";
            item["allied_loss_today"] = "沉船 " + std::to_string(static_cast<int>(std::round(war.sunk_today_kt))) + " 千吨";
            item["axis_loss_today"] = "击沉潜艇 " + std::to_string(war.submarines_sunk_today) + " 艘";
            modifiers.push("护航 " + std::to_string(static_cast<int>(force.allied)) + "/" + std::to_string(need));
        } else if (kind == "air" && theater == "home") {
            allied = war.air_superiority * (1.0 + boost + (front && front->posture == "hold" ? 0.22 : 0));
            enemy = std::max(0.05, 1.0 - war.air_superiority);
            item["status_zh"] = "本土防空作战";
            item["allied_loss_today"] = "军人伤亡 " + std::to_string(war.air_casualties_today) + " 人 · 平民伤亡 " +
                                        std::to_string(war.civilian_today) + " 人";
            item["axis_loss_today"] = (war.theater_losses_today.contains("home") ?
                "德军伤亡 " + std::to_string(war.theater_losses_today.at("home").second) + " 人" : "德军伤亡 0 人");
        } else {
            if (!front || allied + enemy <= 0.05) {
                const auto [local_allied, local_enemy] = land_forces(w, region.id);
                allied = local_allied; enemy = local_enemy;
            }
            item["status_zh"] = kind == "air" ? "港口防空作战" : intensity >= 0.65 ? "前沿激战" : "前线交火";
            const auto it = war.theater_losses_today.find(theater);
            const auto losses = it == war.theater_losses_today.end() ? std::pair{0, 0} : it->second;
            const auto split_it = war.theater_split_today.find(theater);
            const CasualtySplit split = split_it == war.theater_split_today.end() ? CasualtySplit{} : split_it->second;
            item["allied_loss_today"] = split.total() > 0
                ? "阵亡 " + std::to_string(split.killed) + " · 负伤 " + std::to_string(split.wounded) +
                  " · 被俘 " + std::to_string(split.captured) + " · 失踪 " + std::to_string(split.missing)
                : "战区伤亡 " + std::to_string(losses.first) + " 人";
            item["axis_loss_today"] = "战区伤亡 " + std::to_string(losses.second) + " 人";
            item["casualty_split"] = Json::obj();
            item["casualty_split"]["killed"] = split.killed;
            item["casualty_split"]["wounded"] = split.wounded;
            item["casualty_split"]["captured"] = split.captured;
            item["casualty_split"]["missing"] = split.missing;
            item["refit_divisions"] = Logistics::refit_divisions(w);
        }
        const double share = allied + enemy > 0 ? 100 * allied / (allied + enemy) : 50;
        item["allied_power"] = static_cast<int>(std::round(share));
        item["axis_power"] = 100 - item["allied_power"].i();
        item["progress"] = kind == "land" && front ? clampd(front->control * 78 + share * 0.22, 0, 100) : share;
        modifiers.push(air == 0 ? "无空中支援 −18% 战力" : "配属空军 " + std::to_string(air) + " 个中队");
        modifiers.push("进口原料开工率 " + std::to_string(static_cast<int>(std::round(war.raw_eff * 100))) + "%");
        if (boost > 0) modifiers.push("战地增援 +" + std::to_string(static_cast<int>(std::round(boost * 100))) + "%");
        item["modifiers"] = std::move(modifiers);
        item["interventions"] = Json::arr();
        if (front && !front->foreign) for (const auto& action : interventions) {
            Json option = Json::obj();
            const auto reason = intervention_reason(w, *front, action.id);
            option["id"] = action.id; option["label"] = action.label;
            option["cost_zh"] = action.cost; option["effect_zh"] = action.effect;
            option["enabled"] = reason.empty(); option["reason"] = reason;
            item["interventions"].push(std::move(option));
        }
        war.active_battles.push(std::move(item));
    };
    for (const auto& front : war.fronts) {
        if (!front.active) continue;
        const auto* target = war.region(front.b);
        const auto* source = war.region(front.a);
        if (!target || !source || is_axis(source->controller) == is_axis(target->controller)) continue;
        const auto [source_allied, source_axis] = land_forces(w, source->id);
        const auto [target_allied, target_axis] = land_forces(w, target->id);
        if (source_allied + target_allied <= 0.05 || source_axis + target_axis <= 0.05) continue;
        const Region& allied = is_axis(source->controller) ? *target : *source;
        const Region& enemy = is_axis(source->controller) ? *source : *target;
        auto theater = theater_of(allied.id);
        if (theater.empty()) theater = theater_of(enemy.id);
        if (!forces.contains(theater)) forces.emplace(theater, theater_forces(w, theater));
        if (!forces.at(theater).has_contact && war.theater(theater)) continue;
        const bool axis_attacks = is_axis(source->controller);
        add(*target, theater, "land", 0.4 + 1.2 * std::min(front.progress, 1.0 - front.progress),
            formation(w, source->id, axis_attacks), formation(w, target->id, !axis_attacks),
            source->name + "方向向" + target->name + "推进，守军正在交火。");
    }
    if (war.u_boats > 0 && !w.flag("reims_surrender")) {
        for (const char* id : {"sea_western_approaches", "sea_atlantic_north", "sea_north_atlantic"}) {
            const auto zone = std::find_if(war.sea_zones.begin(), war.sea_zones.end(),
                                           [&](const auto& area) { return area.id == id; });
            if (zone == war.sea_zones.end()) continue;
            add(*zone, "atlantic", "sea", 0.35 + war.sunk_today_kt / 80.0, "德国海军 U 艇狼群",
                "皇家海军大西洋护航队", "商船队在北大西洋遭遇潜艇，护航队正在接战。");
            break;
        }
    }
    if (theater_forces(w, "home").has_contact) {
        for (const auto& region : war.regions) {
            if (theater_of(region.id) != "home" || land_forces(w, region.id).second <= 0.05) continue;
            add(region, "home", "land", 0.88, formation(w, region.id, true), "英军本土防卫部队", "本土防卫部队正迎击登陆部队。");
        }
    }
    if (w.flag("bef_pocket") && !w.flag("dynamo_done") && theater_forces(w, "france").has_contact)
        if (const auto* pocket = war.region("fr_north"))
            add(*pocket, "france", "land", 0.85, "德国陆军装甲部队", "英国远征军", "远征军正守卫撤离通道。");
    if (north_africa_offensive(w)) {
        if (const auto* malta = war.region("mt"); malta && malta->controller != "ITA")
            add(*malta, "mediterranean", "air", 0.72, "德意空军", "皇家空军马耳他守备队", "战机正在马耳他港上空拦截轰炸机。");
        if (const auto* egypt = war.region("eg_nile"))
            add(*egypt, "middle_east", "land", 0.82, "德意北非装甲部队", "英国第八集团军", "德意部队正沿海岸公路威胁埃及防线。");
    }
    if (war.civilian_today > 0 || war.air_casualties_today > 0)
        if (const auto* london = war.region("uk_london"))
            add(*london, "home", "air", 0.65 + war.civilian_today / 500.0, "德国空军轰炸机群",
                "皇家空军战斗机司令部", "轰炸机逼近英国本土，防空部队正在应战。");
}

double WarSim::offensive_tempo(const World& w, const std::string& theater) {
    const Theater* t = const_cast<War&>(w.war).theater(theater);
    if (!t) return 1.0;
    double k = 1.0;
    if (t->posture == "attack") k = 1.30;
    else if (t->posture == "hold") k = 0.90;
    else if (t->posture == "retreat") k = 0.70;
    // 准备度只在进攻性训令上做微调：门槛 0.45 → ×0.9，满 1.0 → ×1.1
    if (t->posture == "attack")
        k *= 0.9 + 0.2 * clampd((t->readiness - 0.45) / 0.55, 0.0, 1.0);
    // 全局努力度（补给 / 制空 / 装备库存）同样作用于进攻节奏：
    // 0.55 是历史的基准（×1.0）；补给吃紧 0.3 → ×0.89，前线会晚一两周；0.9 → ×1.16，提前。
    k *= clampd(1.0 + 0.45 * (effort_of(w) - 0.55), 0.75, 1.25);
    if (t->battle_boost_days > 0) k *= 1.0 + t->battle_boost_val;
    return k;
}

double WarSim::loss_scale(const World& w) {
    return clampd(1.35 - 0.7 * effort_of(w), 0.6, 1.3);
}

std::string WarSim::war_status(const World& w) {
    // 战况一句话：早期事件过期后就不再重复播报（否则 1941 年的晨报还在写"敦刻尔克撤离完成"）。
    // w.day：130 = 1940-05-10。
    const int d = w.day;
    std::string s;
    auto within = [d](int from, int to) { return d >= from && d <= to; };
    if (w.flag("war_france_lost")) {
        if (d < 1618) s += "法国已停战。";          // 1944-06-06 之前
        else if (d < 1720) s += "法国正在解放。";   // 到 1944 年秋
    }
    if (w.flag("dynamo_done") && d < 260) s += "敦刻尔克撤离完成。";
    if (w.flag("battle_of_britain") && within(191, 525)) s += "不列颠空战进行中。";
    if (w.flag("blitz") && within(250, 496)) s += "闪电战进行中。";
    if (w.flag("compass") && within(343, 405)) s += "北非攻势进行中。";
    // 之后的战局按时间轴给一句话
    if (d >= 1954) s += "德国已投降。";
    else if (d >= 1618) s += "诺曼底登陆已发起。";
    else if (d >= 1286) s += "意大利战局推进中。";
    else if (d >= 1026) s += "北非战事已转折。";
    else if (d >= 538) s += "东线战事进行中。";
    else if (d > 405) s += "北非与地中海战事胶着。";
    if (s.empty()) s = "西线战事胶着。";
    return s;
}

}  // namespace dh
