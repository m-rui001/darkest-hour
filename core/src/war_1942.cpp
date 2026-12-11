// war_1942.cpp — 1942 年战役脚本（每日一次）
// 事件表见 docs/11_1942时间线与场景清单.md §三（3.1–3.4）。区域 id 不存在的事件自动跳过（地图未覆盖）。
#include "war.hpp"

namespace dh {

namespace {

int mmdd_of(int day) {
    int y, m, d;
    from_days(day, y, m, d);
    (void)y;
    return m * 100 + d;
}

Theater& th(World& w, const char* id) {
    static Theater dummy;
    Theater* t = w.war.theater(id);
    return t ? *t : dummy;
}

// 1942 需要 FRA/VIC → GBR 的接管（"火炬"），以及 ITA → GBR（利比亚追击）
void ctrl(World& w, const char* id, const std::string& c) {
    Region* r = w.war.region(id);
    if (!r || !w.change_controller(*r, c)) return;
    r->front = true;
    for (auto& u : w.war.units) {
        if (!u.active || u.region != id || u.owner == c) continue;
        if ((c == "GER" && (u.owner == "GBR" || u.owner == "FRA" || u.owner == "NEU" || u.owner == "SOV")) ||
            (c == "GBR" && (u.owner == "ITA" || u.owner == "GER" || u.owner == "FRA")) ||
            (c == "SOV" && u.owner == "GER") ||
            (c == "JPN" && (u.owner == "GBR" || u.owner == "NLD" || u.owner == "USA")))
            u.active = false;
    }
}

void unit(World& w, const char* id, const char* name, const char* type, const char* owner, const char* region, double str, double exp) {
    if (!w.war.region(region)) return;
    for (auto& u : w.war.units)
        if (u.id == id) return;
    Unit u;
    u.id = id; u.name = name; u.type = type; u.owner = owner; u.region = region;
    u.strength = str; u.org = 1.0; u.exp = exp; u.active = true;
    w.war.units.push_back(u);
}

}  // namespace

void campaign_1942(World& w) {
    int y = 0, m = 0, d = 0;
    from_days(w.day, y, m, d);
    if (y != 1942) return;
    const int md = m * 100 + d;
    War& war = w.war;
    if (md == 101 && !w.flag("war_1942")) {
        w.set_flag("war_1942");
        w.toast("1942 年");
        w.diary_add("一九四二年。美国人来了，日本人也来了。");
    }
    // 分支：国策写入的 flag 改变战局
    const bool atl = w.flag("branch_atlantic"), med = w.flag("branch_mediterranean"), bom = w.flag("branch_bomber");
    const bool emp = w.flag("branch_empire"), rus = w.flag("branch_russia"), sci = w.flag("branch_science"), soc = w.flag("branch_social");
    const bool tube = w.flag("branch_tube_alloys"), over = w.flag("branch_overlord"), balk = w.flag("branch_balkans");
    const bool area = w.flag("area_bombing_official"), bev = w.flag("branch_beveridge");

#define ON(MD, FLAG) if (md == (MD) && !w.flag(FLAG))

    // ---------- 一月 ----------
    ON(101, "united_nations") {
        w.set_flag("united_nations");
        w.add_stat("usa", 4);
        w.add_stat("postwar_vision", 4);
        w.mind.day_positive += 5;
        w.toast("《联合国家宣言》签署");
        w.diary_add("二十六国在华盛顿签了字。我们不再是单独作战。");
    }
    ON(107, "benghazi_lost_1942") {
        w.set_flag("benghazi_lost_1942");
        ctrl(w, "ly_east", "GER");
        th(w, "middle_east").morale -= 0.05;
        w.mind.day_stress += 10;
        w.mind.day_loss += 0.6;
        w.add_stat("national_will", -3);
        w.toast("班加西失守");
        w.diary_add("班加西又丢了。");
    }
    ON(113, "drumbeat") {
        w.set_flag("drumbeat");
        w.add_stat("uboat_intensity", 0.2);
        war.sinkings_week += 0.02;
        w.mind.day_stress += 6;
        w.add_stat("usa", -2);
        w.toast("“击鼓”行动：U 艇开进美国东海岸");
    }
    ON(115, "abda") {
        w.set_flag("abda");
        th(w, "far_east").strength += 0.1;
        th(w, "far_east").morale += 0.03;
        w.toast("ABDA 联合司令部成立");
    }
    ON(121, "msus_lost") {
        w.set_flag("msus_lost");
        w.mind.day_stress += 6;
        w.mind.day_loss += 0.3;
        w.toast("姆苏斯失守");
    }
    ON(131, "singapore_island") {
        w.set_flag("singapore_island");
        th(w, "far_east").strength -= 0.2;
        w.mind.day_loss += 0.5;
        w.mind.day_stress += 8;
        w.toast("英军退入新加坡岛");
    }

    // ---------- 二月 ----------
    ON(204, "production_reshuffle") {
        w.set_flag("production_reshuffle");
        w.add_stat("ic", 3);
        w.toast("内阁改组：比弗布鲁克与利特尔顿对调");
    }
    ON(208, "singapore_assault") {
        w.set_flag("singapore_assault");
        th(w, "far_east").morale -= 0.05;
        w.mind.day_stress += 8;
        w.toast("日军登陆新加坡岛");
    }
    ON(211, "channel_dash") {
        w.set_flag("channel_dash");
        war.escorts = std::max(0, war.escorts - 4);
        war.losses_week += 6;
        w.mind.day_stress += 12;
        w.mind.day_loss += 0.5;
        w.add_stat("public", -3);
        w.toast("“海峡突围”：德国主力舰经英吉利海峡返回德国");
        w.diary_add("他们从海峡里穿过去了。我们看着。");
    }
    ON(214, "area_bombing_official") {
        w.set_flag("area_bombing_official");
        w.add_stat("bombing_area_level", 0.3);
        war.bombers += 20;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.03, 0, 1);
        w.toast("区域轰炸成为正式方针");
        w.diary_add("轰炸机司令部换了方针。目标是城市。");
    }
    ON(215, "singapore_fallen") {
        w.set_flag("singapore_fallen");
        w.set_flag("far_east_collapse");
        double k = WarSim::loss_scale(w);
        th(w, "far_east").strength -= 0.5 * k;
        th(w, "far_east").morale -= 0.20 * k;
        w.add_stat("malaya_control", -1.0);
        w.mind.day_loss += 1.8 * k;
        w.mind.day_stress += 18 * k;
        w.add_stat("national_will", -5 * k);
        w.add_stat("imperial_integrity", -10 * k);
        w.add_stat("dominions", -5 * k);
        w.add_stat("public", -4 * k);
        w.toast("新加坡陷落");
        w.diary_add(k < 0.85 ? "新加坡。白思华投降了。守军多撑了几天，撤出来的人比预想的多。"
                             : (k > 1.1 ? "新加坡。白思华投降了。八万人。补给早就断了。" : "新加坡。白思华投降了。八万人。"));
    }
    ON(219, "darwin_raid") {
        w.set_flag("darwin_raid");
        w.mind.day_stress += 5;
        w.add_stat("dominions", -3);
        w.toast("达尔文遭空袭");
    }
    ON(222, "harris_appointed") {
        w.set_flag("harris_appointed");
        war.bombers += 15;
        w.add_stat("bombing_area_level", 0.1);
        w.toast("哈里斯接任轰炸机司令部");
    }
    ON(223, "sittang") {
        w.set_flag("sittang");
        th(w, "far_east").morale -= 0.05;
        w.mind.day_loss += 0.6;
        w.mind.day_stress += 8;
        w.toast("锡唐河大桥被炸毁");
    }
    ON(225, "abda_dissolved") {
        w.set_flag("abda_dissolved");
        th(w, "far_east").strength -= 0.1;
        w.toast("ABDA 联合司令部解散");
    }
    ON(227, "java_sea") {
        w.set_flag("java_sea");
        th(w, "far_east").strength -= 0.4;
        w.mind.day_loss += 1.0;
        w.mind.day_stress += 12;
        w.add_stat("public", -3);
        w.toast("爪哇海海战");
        w.diary_add("爪哇海。多尔曼的舰队没有回来。");
    }

    // ---------- 三月 ----------
    ON(308, "rangoon_fallen") {
        w.set_flag("rangoon_fallen");
        th(w, "far_east").control -= 0.1;
        w.mind.day_loss += 0.7;
        w.mind.day_stress += 8;
        w.toast("仰光失守");
    }
    ON(309, "java_surrender") {
        w.set_flag("java_surrender");
        w.mind.day_loss += 0.6;
        w.add_stat("imperial_integrity", -3);
        w.toast("爪哇投降");
    }
    ON(322, "cripps_mission") {
        w.set_flag("cripps_mission");
        w.add_stat("india", -4);
        w.add_stat("indian_unrest", 8);
        w.mind.day_stress += 6;
        w.toast("克里普斯使团抵达印度");
    }
    ON(328, "st_nazaire") {
        w.set_flag("st_nazaire");
        w.add_stat("deception", 3);
        w.mind.day_positive += 8;
        w.mind.day_loss += 0.4;
        w.toast("圣纳泽尔突击");
        w.diary_add("圣纳泽尔。坎贝尔号撞上了船坞闸门。");
    }
    ON(328, "lubeck") {
        w.set_flag("lubeck");
        w.add_stat("bombing_area_level", 0.1);
        w.mind.day_positive += 4;
        w.mind.day_loss += 0.2;
        w.toast("吕贝克空袭");
    }
    ON(330, "dehousing_minute") {
        w.set_flag("dehousing_minute");
        w.add_stat("bombing_area_level", -0.1);
        w.toast("“去住房化”备忘录");
    }

    // ---------- 四月 ----------
    ON(405, "ceylon_raid") {
        w.set_flag("ceylon_raid");
        th(w, "far_east").morale -= 0.05;
        w.mind.day_stress += 6;
        w.add_stat("india", -2);
        w.toast("日军空袭锡兰");
    }
    ON(409, "bataan") {
        w.set_flag("bataan");
        w.mind.day_loss += 0.8;
        w.mind.day_stress += 8;
        w.add_stat("usa", 3);
        w.toast("巴丹投降");
    }
    ON(409, "hermes_sunk") {
        w.set_flag("hermes_sunk");
        th(w, "far_east").strength -= 0.2;
        w.mind.day_loss += 0.5;
        w.mind.day_stress += 6;
        w.toast("“竞技神”号被击沉");
    }
    ON(412, "cripps_failed") {
        w.set_flag("cripps_failed");
        w.add_stat("india", -6);
        w.add_stat("indian_unrest", 10);
        w.toast("克里普斯使团破裂");
        w.diary_add("克里普斯回来了。印度人没有接受。");
    }
    ON(415, "malta_george_cross") {
        w.set_flag("malta_george_cross");
        w.add_stat("malta_supply", 5);
        w.mind.day_positive += 6;
        w.add_stat("public", 3);
        w.toast("马耳他获授乔治十字勋章");
    }
    ON(418, "doolittle_raid") {
        w.set_flag("doolittle_raid");
        w.mind.day_positive += 4;
        w.add_stat("usa", 3);
        w.toast("杜立特空袭东京");
    }
    ON(424, "rostock") {
        w.set_flag("rostock");
        w.add_stat("bombing_area_level", 0.1);
        w.mind.day_loss += 0.2;
        w.toast("罗斯托克空袭");
    }
    ON(429, "mandalay_fallen") {
        w.set_flag("mandalay_fallen");
        th(w, "far_east").control -= 0.1;
        w.mind.day_loss += 0.5;
        w.toast("曼德勒失守");
    }

    // ---------- 五月 ----------
    ON(504, "coral_sea") {
        w.set_flag("coral_sea");
        w.add_stat("usa", 4);
        w.mind.day_positive += 6;
        th(w, "far_east").strength += 0.1;
        w.toast("珊瑚海海战");
    }
    ON(505, "madagascar_invaded") {
        w.set_flag("madagascar_invaded");
        th(w, "middle_east").strength -= 0.1;
        w.mind.day_positive += 4;
        w.toast("“铁甲舰”行动：英军登陆马达加斯加");
    }
    ON(506, "corregidor") {
        w.set_flag("corregidor");
        w.mind.day_loss += 0.5;
        w.add_stat("usa", 2);
        w.toast("科雷希多投降");
    }
    ON(520, "molotov_london") {
        w.set_flag("molotov_london");
        w.add_stat("second_front_pressure", 8);
        w.mind.day_stress += 8;
        w.toast("莫洛托夫抵达伦敦");
        w.diary_add("莫洛托夫来了。他要第二战场，今年。");
    }
    ON(526, "anglo_soviet_1942") {
        w.set_flag("anglo_soviet_1942");
        w.add_stat("ussr", 8);
        w.mind.day_positive += 5;
        w.toast("英苏同盟条约在伦敦签署");
    }
    ON(526, "gazala") {
        w.set_flag("gazala");
        th(w, "middle_east").strength -= 0.3;
        w.mind.day_stress += 10;
        w.toast("加扎拉战役开始");
    }
    ON(530, "cologne_1000") {
        w.set_flag("cologne_1000");
        war.bombers += 25;
        w.add_stat("bombing_area_level", 0.15);
        w.mind.day_positive += 6;
        w.mind.day_loss += 0.2;
        w.toast("科隆：一千架轰炸机");
        w.diary_add("一千架轰炸机飞过科隆。");
    }
    ON(531, "burma_retreat") {
        w.set_flag("burma_retreat");
        th(w, "far_east").control -= 0.1;
        w.add_stat("india", -3);
        w.toast("英缅军撤入印度");
    }

    // ---------- 六月 ----------
    ON(601, "essen_raid") {
        w.set_flag("essen_raid");
        w.add_stat("bombing_area_level", 0.1);
        w.toast("埃森空袭");
    }
    ON(604, "midway") {
        w.set_flag("midway");
        w.add_stat("usa", 8);
        th(w, "far_east").strength += 0.4;
        th(w, "far_east").morale += 0.15;
        w.mind.day_positive += 12;
        w.add_stat("national_will", 3);
        w.toast("中途岛海战");
        w.diary_add("中途岛。日本人丢了四艘航母。");
    }
    ON(607, "aleutians") {
        w.set_flag("aleutians");
        th(w, "far_east").morale -= 0.02;
        w.toast("日军占领阿留申群岛");
    }
    ON(612, "harpoon") {
        w.set_flag("harpoon");
        w.add_stat("malta_supply", 3);
        war.escorts = std::max(0, war.escorts - 4);
        w.mind.day_loss += 0.6;
        w.mind.day_stress += 8;
        w.toast("“鱼叉”行动");
    }
    ON(615, "bir_hakeim_fallen") {
        w.set_flag("bir_hakeim_fallen");
        th(w, "middle_east").morale -= 0.05;
        w.add_stat("free_france", 4);
        w.mind.day_loss += 0.5;
        w.toast("比尔哈凯姆陷落");
    }
    ON(617, "washington_june_1942") {
        w.set_flag("washington_june_1942");
        w.mind.day_positive += 4;
        w.toast("丘吉尔抵达华盛顿");
    }
    ON(620, "second_front_demand") {
        w.set_flag("second_front_demand");
        w.add_stat("second_front_pressure", 10);
        w.mind.day_stress += 8;
        w.toast("罗斯福转来斯大林的“第二战场”口信");
    }
    ON(621, "tobruk_fallen") {
        w.set_flag("tobruk_fallen");
        ctrl(w, "ly_east", "GER");
        double k = WarSim::loss_scale(w);
        th(w, "middle_east").strength -= 0.4 * k;
        th(w, "middle_east").morale -= 0.15 * k;
        w.mind.day_loss += 1.8 * k;
        w.mind.day_stress += 18 * k;
        w.add_stat("national_will", -6 * k);
        w.add_stat("public", -5 * k);
        w.add_stat("generals", -4 * k);
        w.toast("托卜鲁格陷落");
        w.diary_add(k < 0.85 ? "托卜鲁格。三万三千人。守军打到了最后，撤出来的比预想多。"
                             : (k > 1.1 ? "托卜鲁格。三万三千人。弹药和油料早就断了。我是在华盛顿听到的。" : "托卜鲁格。三万三千人。我是在华盛顿听到的。"));
    }
    ON(625, "auchinleck_direct") {
        w.set_flag("auchinleck_direct");
        th(w, "middle_east").morale += 0.03;
        w.toast("奥金莱克亲掌第 8 集团军");
    }
    ON(628, "fall_blau") {
        w.set_flag("fall_blau");
        WarSim::eastern_unit(w, "ger_east_16", "ua_east");
        WarSim::eastern_unit(w, "sov_east_112", "su_ural", 0.75);
        WarSim::eastern_unit(w, "ger_east_7", "su_smolensk", 0.65);
        th(w, "russia").strength -= 0.3;
        th(w, "russia").morale -= 0.08;
        w.mind.day_stress += 10;
        w.add_stat("ussr", -3);
        w.toast("“蓝色方案”：德军发动夏季攻势");
    }

    // ---------- 七月 ----------
    ON(701, "sevastopol_fallen") {
        w.set_flag("sevastopol_fallen");
        th(w, "russia").morale -= 0.08;
        w.mind.day_loss += 1.0;
        w.mind.day_stress += 10;
        w.toast("塞瓦斯托波尔陷落");
    }
    ON(701, "first_alamein") {
        w.set_flag("first_alamein");
        w.toast("第一次阿拉曼战役");
    }
    ON(727, "first_alamein_ends") {
        w.set_flag("first_alamein_ends");
        th(w, "middle_east").morale += 0.05;
        w.mind.day_positive += 6;
        w.toast("第一次阿拉曼战役结束：隆美尔被挡住");
        w.diary_add("阿拉曼。隆美尔被挡住了。");
    }
    ON(704, "pq17") {
        w.set_flag("pq17");
        w.set_flag("pq17_crisis");
        w.add_stat("pq17_lost", 24);
        war.lose_shipping(0.6);
        w.mind.day_loss += 1.4;
        w.mind.day_stress += 16;
        w.add_stat("ussr", -6);
        w.toast("PQ-17 船队被解散");
        w.diary_add("PQ-17。二十四艘。是我下的令。");
    }
    ON(708, "stalin_letter_july") {
        w.set_flag("stalin_letter_july");
        w.add_stat("ussr", -3);
        w.add_stat("second_front_pressure", 5);
        w.toast("丘吉尔致信斯大林");
    }
    ON(718, "stalin_reply_july") {
        w.set_flag("stalin_reply_july");
        w.add_stat("ussr", -3);
        w.mind.day_stress += 5;
        w.toast("斯大林回信");
    }
    ON(724, "torch_decided") {
        w.set_flag("torch_decided");
        w.add_stat("usa", 4);
        w.add_stat("second_front_pressure", -6);
        w.mind.day_positive += 5;
        w.toast("英美决定实施“火炬”行动");
    }

    // ---------- 八月 ----------
    ON(804, "cairo_visit") {
        w.set_flag("cairo_visit");
        w.toast("丘吉尔抵达开罗");
    }
    ON(807, "guadalcanal") {
        w.set_flag("guadalcanal");
        w.add_stat("usa", 5);
        w.add_stat("solomons_control", 0.3);
        th(w, "far_east").strength += 0.3;
        w.mind.day_positive += 8;
        w.toast("美军登陆瓜达尔卡纳尔");
    }
    ON(808, "quit_india") {
        w.set_flag("quit_india");
        w.add_stat("india", -8);
        w.add_stat("indian_unrest", 15);
        w.mind.day_stress += 8;
        w.toast("“退出印度”运动");
    }
    ON(810, "pedestal") {
        w.set_flag("pedestal");
        w.add_stat("malta_supply", 12);
        war.escorts = std::max(0, war.escorts - 6);
        war.lose_shipping(0.3);
        w.mind.day_positive += 8;
        w.mind.day_loss += 0.5;
        w.toast("“支座”行动：补给船队抵达马耳他");
        w.diary_add("支座行动。俄亥俄号拖着油船进了瓦莱塔港。");
    }
    ON(812, "moscow_visit") {
        w.set_flag("moscow_visit");
        w.add_stat("ussr", 4);
        w.mind.day_stress += 8;
        w.toast("丘吉尔抵达莫斯科");
        w.diary_add("莫斯科。斯大林没有起身。");
    }
    ON(813, "aluks_change") {
        w.set_flag("aluks_change");
        th(w, "middle_east").morale += 0.08;
        w.add_stat("generals", 2);
        w.toast("亚历山大与蒙哥马利接任中东指挥");
    }
    ON(815, "tube_alloys") {
        w.set_flag("tube_alloys");
        w.add_stat("tube_alloys", 0.2);
        w.toast("“合金管”机构成立");
    }
    ON(819, "dieppe") {
        w.set_flag("dieppe");
        double k = WarSim::loss_scale(w);
        w.mind.day_loss += 1.3 * k;
        w.mind.day_stress += 14 * k;
        w.add_stat("dominions", -3 * k);
        w.add_stat("deception", 3);
        war.losses_week += 10 * k;
        w.toast("迪耶普突击");
        w.diary_add(k < 0.85 ? "迪耶普。加拿大人在沙滩上。登陆艇多数撤回来了。"
                             : (k > 1.1 ? "迪耶普。加拿大人在沙滩上。掩护火力不够，撤不下来的比预想多。" : "迪耶普。加拿大人在沙滩上。"));
    }
    ON(823, "stalingrad") {
        w.set_flag("stalingrad");
        WarSim::eastern_unit(w, "ger_east_16", "su_volga", 0.78);
        WarSim::eastern_unit(w, "ger_east_13", "su_caucasus", 0.72);
        WarSim::eastern_unit(w, "sov_east_13", "su_volga", 0.85);
        if (th(w, "russia").morale < 0.65 && WarSim::effort_of(w) < 0.40) {
            ctrl(w, "su_volga", "GER");
            WarSim::eastern_unit(w, "ger_east_16", "su_ural", 0.52);
            w.toast("德军越过伏尔加河，乌拉尔方向铁路进入警戒");
        }
        th(w, "russia").strength -= 0.2;
        w.add_stat("stalingrad_pressure", 0.3);
        w.mind.day_stress += 10;
        w.toast("斯大林格勒大空袭");
    }
    ON(830, "alam_halfa") {
        w.set_flag("alam_halfa");
        th(w, "middle_east").morale += 0.05;
        w.mind.day_positive += 6;
        w.toast("阿拉姆因战役");
    }

    // ---------- 九月 ----------
    ON(913, "stalingrad_street") {
        w.set_flag("stalingrad_street");
        w.add_stat("stalingrad_pressure", 0.3);
        th(w, "russia").morale -= 0.05;
        w.mind.day_stress += 8;
        w.toast("斯大林格勒巷战开始");
    }
    ON(913, "tobruk_raid_failed") {
        w.set_flag("tobruk_raid_failed");
        w.mind.day_loss += 0.6;
        w.mind.day_stress += 8;
        w.toast("图卜鲁格突袭失败");
    }
    ON(921, "pq18") {
        w.set_flag("pq18");
        w.set_flag("pq17_crisis", false);
        war.lose_shipping(0.3);
        w.add_stat("ussr", 4);
        w.toast("PQ-18 抵达阿尔汉格尔斯克");
    }

    // ---------- 十月 ----------
    ON(1012, "tube_alloys_us") {
        w.set_flag("tube_alloys_us");
        w.add_stat("tube_alloys", 0.2);
        w.add_stat("usa", 3);
        w.toast("英美核合作");
    }
    ON(1023, "lightfoot") {
        w.set_flag("lightfoot");
        w.toast("第二次阿拉曼战役：“捷足”行动");
        w.diary_add("阿拉曼。蒙哥马利开始了。");
    }
    ON(1025, "rommel_back") {
        w.set_flag("rommel_back");
        th(w, "middle_east").morale -= 0.02;
        w.toast("隆美尔返回前线");
    }
    ON(1030, "overlord_1943") {
        w.set_flag("overlord_1943");
        w.add_stat("second_front_pressure", 8);
        w.add_stat("ussr", -4);
        w.toast("“霸王行动”推迟到 1943 年");
    }

    // ---------- 十一月 ----------
    ON(1102, "rommel_retreat") {
        w.set_flag("rommel_retreat");
        w.add_stat("alamein_progress", 0.15);
        w.toast("隆美尔决定撤退");
    }
    ON(1106, "madagascar_surrender") {
        w.set_flag("madagascar_surrender");
        w.mind.day_positive += 3;
        w.toast("马达加斯加法军投降");
    }
    ON(1108, "torch") {
        w.set_flag("torch");
        ctrl(w, "ma", "GBR");
        ctrl(w, "dz", "GBR");
        ctrl(w, "tn", "GBR");
        unit(w, "uk_torch_1", "英军第1集团军", "infantry", "GBR", "dz", 1.0, 0.3);
        unit(w, "uk_torch_2", "英军第2集团军", "infantry", "GBR", "ma", 0.9, 0.3);
        w.add_stat("torch_progress", 0.3);
        w.add_stat("usa", 6);
        th(w, "mediterranean").strength += 0.4;
        w.mind.day_positive += 10;
        w.add_stat("national_will", 4);
        w.toast("“火炬”行动：美英在法属北非登陆");
        w.diary_add("北非登陆。阿尔及尔、奥兰、卡萨布兰卡。");
    }
    ON(1109, "tunisia_axis") {
        w.set_flag("tunisia_axis");
        ctrl(w, "tn", "GER");
        th(w, "mediterranean").strength -= 0.1;
        w.add_stat("tunisia_control", -0.3);
        w.toast("德军占领突尼斯");
    }
    ON(1110, "darlan_deal") {
        w.set_flag("darlan_deal");
        w.add_stat("free_france", -8);
        w.add_stat("press", -4);
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.04, 0, 1);
        w.mind.day_stress += 10;
        w.toast("达尔朗协议");
        w.diary_add("达尔朗。我们和维希的人握了手。");
    }
    // 第二次阿拉曼的胜利改由进度触发（见下方逐日推进）
    ON(1112, "guadalcanal_naval") {
        w.set_flag("guadalcanal_naval");
        w.add_stat("usa", 4);
        th(w, "far_east").strength += 0.2;
        w.mind.day_positive += 5;
        w.toast("瓜岛海战");
    }
    ON(1119, "uranus") {
        w.set_flag("uranus");
        th(w, "russia").morale += 0.15;
        w.mind.day_positive += 10;
        w.add_stat("ussr", 5);
        w.toast("“天王星”行动：苏军反攻");
        w.diary_add("天王星。俄国人从两侧压上来了。");
    }
    ON(1123, "stalingrad_encircled") {
        w.set_flag("stalingrad_encircled");
        w.set_stat("stalingrad_pressure", 0.8);
        w.toast("斯大林格勒合围完成");
    }
    ON(1127, "toulon") {
        w.set_flag("toulon");
        w.add_stat("free_france", 3);
        w.mind.day_positive += 3;
        w.toast("土伦舰队自沉");
    }
    ON(1130, "birthday_1942") {
        w.set_flag("birthday_1942");
        w.mind.day_positive += 4;
        w.toast("丘吉尔 68 岁生日");
    }

    // ---------- 十二月 ----------
    ON(1201, "beveridge_report") {
        w.set_flag("beveridge_report");
        w.add_stat("beveridge_support", 0.2);
        w.add_stat("postwar_vision", 8);
        w.add_stat("public", 4);
        w.mind.day_positive += 8;
        w.toast("《贝弗里奇报告》公布");
        w.diary_add("贝弗里奇报告。书店门口排着队。");
    }
    ON(1210, "national_service_1942") {
        w.set_flag("national_service_1942");
        w.add_stat("national_service", 0.2);
        w.add_stat("manpower", 0.4);
        w.toast("国民服务法令");
    }
    ON(1215, "churchill_heart_1942") {
        w.set_flag("churchill_heart_1942");
        w.body.heart = clampd(w.body.heart - 0.08, 0, 1);
        w.body.health = clampd(w.body.health - 0.04, 0, 1);
        w.add_stat("heart_episodes", 1);
        w.mind.day_stress += 8;
        w.toast("首相心脏不适");
        w.diary_add("又是心脏。医生说这次比去年那次重。");
    }
    ON(1224, "darlan_assassinated") {
        w.set_flag("darlan_assassinated");
        w.add_stat("free_france", 4);
        w.add_stat("press", 2);
        w.mind.day_stress += 5;
        w.toast("达尔朗遇刺");
    }
    ON(1231, "year_1942_done") {
        w.set_flag("year_1942_done");
        w.toast("1942 年结束");
        w.diary_add("一九四二年结束了。这一年我们没有倒下。");
    }

    // 第二次阿拉曼：10-23 起逐日推进，进度到 1.0 即胜利。
    // 加上场景选项的加成（0.1~0.3）和 11-02 的 +0.15，防御节奏下正好落在史实的 11-11 前后；
    // 进攻按准备度提前，撤退拖后；12-01 是硬兜底，历史链条不会断。
    if (md >= 1023 && w.flag("lightfoot") && !w.flag("el_alamein_won") && !w.flag("suez_lost")) {
        w.add_stat("alamein_progress", 0.0275 * WarSim::offensive_tempo(w, "middle_east"));
        if (w.stat("alamein_progress") >= 1.0) {
            w.set_flag("el_alamein_won");
            ctrl(w, "ly_east", "GBR");
            w.set_stat("alamein_progress", 1.0);
            th(w, "middle_east").morale += 0.20;
            w.mind.day_positive += 14;
            w.mind.activation = clampd(w.mind.activation + 0.08, 0, 1);
            w.add_stat("national_will", 6);
            w.add_stat("public", 5);
            {
                // 战报的成色取决于你这几年把补给、制空、装备办成了什么样
                double e = WarSim::effort_of(w);
                if (e >= 0.7) {
                    w.toast("第二次阿拉曼战役：一场干净的大胜");
                    w.diary_add("阿拉曼。推进比参谋部预估的还快。补给没有掉链子。");
                    w.add_stat("national_will", 2);
                    th(w, "middle_east").morale += 0.04;
                } else if (e < 0.45) {
                    w.toast("第二次阿拉曼战役：惨胜。油料和弹药都是掐着点送上去的");
                    w.diary_add("阿拉曼。打赢了。油料和弹药是掐着点送上去的，前沿的报告里全是缺口。");
                    w.add_stat("national_will", -2);
                    w.mind.day_loss += 0.5;
                } else {
                    w.toast("第二次阿拉曼战役胜利");
                    w.diary_add("阿拉曼。这不是结束，甚至不是结束的开始。");
                }
            }
        }
    }

    // ---------- 分支修正（每日） ----------
    if (atl) { war.escorts = std::max(war.escorts, 58); w.add_stat("uboat_intensity", -0.002); }
    if (med) th(w, "middle_east").morale = std::min(0.95, th(w, "middle_east").morale + 0.001);
    if (bom || area || w.flag("branch_area_offensive")) war.bombers = std::max(war.bombers, 700.0);
    if (w.flag("branch_cripps")) w.add_stat("india", 0.01);
    if (emp) w.add_stat("imperial_integrity", 0.01);
    if (rus) th(w, "russia").strength += 0.002;
    if (sci) w.add_stat("ultra", 0.01);
    if (soc) w.add_stat("postwar_vision", 0.01);
    if (tube) w.add_stat("tube_alloys", 0.002);
    if (over) w.add_stat("second_front_pressure", -0.01);
    if (balk) w.add_stat("second_front_pressure", -0.005);
    if (bev) w.add_stat("beveridge_support", 0.002);

    // 1942 年的狼群曲线：1–8 月“第二次幸福时光”（美国东海岸），11–12 月中大西洋反扑
    if (md >= 113 && md <= 831 && !w.flag("drumbeat")) w.set_flag("drumbeat");
    if (md > 901 && w.flag("drumbeat")) w.set_flag("drumbeat", false);
    if (md >= 1101 && md <= 1231 && !w.flag("uboat_crisis_1942")) w.set_flag("uboat_crisis_1942");
#undef ON
}

}  // namespace dh
