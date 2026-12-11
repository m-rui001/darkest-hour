// war_1943.cpp — 1943 年战役脚本（每日一次）
// 事件表见 docs/12_1943时间线与场景清单.md §三。区域 id 不存在的事件自动跳过（地图未覆盖）。
// 1943 是"胜利的一年"：全年不安排重击级别的 loss（单日 ≤1.2），压力主要来自负荷（allostatic / sleep_debt / body.health）。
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

// 1943 需要 ITA → GBR（意大利停战后南部意大利）与 ITA → GER（09-09 德军占领意大利北部），
// 以及 GBR → GER（莱罗斯、科斯）的接管
void ctrl(World& w, const char* id, const std::string& c) {
    Region* r = w.war.region(id);
    if (!r || !w.change_controller(*r, c)) return;
    r->front = true;
    for (auto& u : w.war.units) {
        if (!u.active || u.region != id || u.owner == c) continue;
        if ((c == "GER" && (u.owner == "GBR" || u.owner == "FRA" || u.owner == "NEU" || u.owner == "SOV" || u.owner == "ITA")) ||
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

void campaign_1943(World& w) {
    int y = 0, m = 0, d = 0;
    from_days(w.day, y, m, d);
    if (y != 1943) return;
    const int md = m * 100 + d;
    War& war = w.war;
    if (md == 101 && !w.flag("war_1943")) {
        w.set_flag("war_1943");
        w.toast("1943 年");
        w.diary_add("一九四三年。阿拉曼之后的第一年。");
    }
    // 分支：国策写入的 flag 改变战局（1942 的分支继续生效）
    const bool atl = w.flag("branch_atlantic"), med = w.flag("branch_mediterranean"), bom = w.flag("branch_bomber");
    const bool emp = w.flag("branch_empire"), rus = w.flag("branch_russia"), sci = w.flag("branch_science"), soc = w.flag("branch_social");
    const bool tube = w.flag("branch_tube_alloys"), over = w.flag("branch_overlord"), balk = w.flag("branch_balkans");
    const bool area = w.flag("area_bombing_official"), bev = w.flag("branch_beveridge");
    const bool uncond = w.flag("branch_unconditional"), negot = w.flag("branch_negotiated"), over_may = w.flag("branch_overlord_may");
    const bool anvil = w.flag("branch_anvil"), pac_isl = w.flag("branch_pacific_islands"), pac_first = w.flag("branch_pacific_first");

#define ON(MD, FLAG) if (md == (MD) && !w.flag(FLAG))

    // ---------- 一月 ----------
    ON(114, "casablanca") {
        w.set_flag("casablanca");
        w.add_stat("usa", 3);
        w.mind.day_positive += 4;
        w.toast("卡萨布兰卡会议开幕");
        w.diary_add("安法。罗斯福来了，马歇尔和金也来了。");
    }
    ON(118, "unconditional_surrender") {
        w.set_flag("unconditional_surrender");
        w.add_stat("unconditional_surrender", 30);
        w.toast("“无条件投降”");
    }
    ON(123, "tripoli_taken") {
        w.set_flag("tripoli_taken");
        ctrl(w, "ly_west", "GBR");
        w.mind.day_positive += 8;
        w.add_stat("national_will", 3);
        w.toast("的黎波里被第 8 集团军攻占");
        w.diary_add("的黎波里。蒙哥马利在城里检阅了部队。");
    }

    // ---------- 二月 ----------
    ON(202, "stalingrad_surrender") {
        w.set_flag("stalingrad_surrender");
        ctrl(w, "su_volga", "SOV");
        WarSim::eastern_unit(w, "ger_east_16", "");
        WarSim::eastern_unit(w, "ger_east_13", "ua_east", 0.55);
        w.add_stat("ussr", 8);
        w.mind.day_positive += 6;
        th(w, "russia").morale += 0.10;
        w.toast("斯大林格勒：德军第 6 集团军投降");
        w.diary_add("斯大林格勒。保卢斯投降了。这一仗是俄国人的。");
    }
    ON(219, "kasserine") {
        w.set_flag("kasserine");
        th(w, "mediterranean").morale -= 0.05;
        w.mind.day_stress += 8;
        w.mind.day_loss += 0.5;
        w.toast("凯塞林山口：美军第 2 军被击溃");
        w.diary_add("凯塞林山口。美国人在山口里被隆美尔打穿了。");
    }

    // ---------- 三月 ----------
    ON(302, "bismarck_sea") {
        w.set_flag("bismarck_sea");
        th(w, "far_east").strength -= 0.2;
        w.mind.day_positive += 5;
        w.toast("俾斯麦海海战");
    }
    ON(306, "mareth") {
        w.set_flag("mareth");
        th(w, "mediterranean").strength -= 0.1;
        w.mind.day_stress += 5;
        w.toast("梅雷斯战役");
        if (w.flag("kasserine")) w.set_flag("kasserine", false);   // 北非战线重新稳住
    }
    ON(317, "atlantic_turn") {
        w.set_flag("atlantic_turn");
        war.escorts += 15;
        w.add_stat("atlantic_turn", 30);
        war.sinkings_week = std::max(0.0, war.sinkings_week - 0.01);
        w.add_stat("escort_carriers", 1);
        w.add_stat("vlr_liberators", 1);
        if (w.flag("uboat_crisis_1942")) w.set_flag("uboat_crisis_1942", false);
        w.toast("大西洋转折：护航航母与超远程“解放者”");
        w.diary_add("护航航母下水了，超远程的解放者也到了。大西洋开始转向。");
    }

    // ---------- 四月 ----------
    ON(407, "tunisia_offensive") {
        w.set_flag("tunisia_offensive");
        th(w, "mediterranean").strength += 0.1;
        w.toast("突尼斯攻势开始");
    }
    ON(413, "katyn") {
        w.set_flag("katyn");
        w.add_stat("ussr", -4);
        w.mind.day_stress += 6;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.02, 0, 1);
        w.toast("卡廷：德国公布波兰军官的万人坑");
        w.diary_add("卡廷。德国人说这是俄国人干的。俄国人说是德国人栽赃。");
    }

    // ---------- 五月 ----------
    // 突尼斯的胜利改由进度触发（见下方逐日推进）
    ON(516, "dams_raid") {
        w.set_flag("dams_raid");
        // stat.gomorrah_level += 0（事件表：鲁尔水坝不计入汉堡的道德代价）
        w.mind.day_positive += 4;
        war.losses_week += 8;
        w.toast("“惩戒”行动：鲁尔河三座水坝被炸");
        w.diary_add("水坝。摩恩、埃德、索尔珀。他们管这个叫惩戒。");
    }
    ON(524, "black_may") {
        w.set_flag("black_may");
        war.lose_shipping(0.4);
        w.mind.day_stress += 10;
        w.mind.day_loss += 0.6;
        w.add_stat("press", -2);
        w.toast("“黑色五月”：邓尼茨下令 U 艇撤出北大西洋");
        w.diary_add("五月沉了四十一艘潜艇。我们也沉了船。邓尼茨把人撤回去了。");
    }

    // ---------- 六月 ----------
    ON(611, "pantelleria") {
        w.set_flag("pantelleria");
        w.mind.day_positive += 4;
        w.toast("“拔塞”行动：潘泰莱里亚投降");
    }
    ON(617, "direct_bombing") {
        w.set_flag("direct_bombing");
        w.add_stat("bombing_area_level", -0.1);
        w.toast("“直瞄”指令：联合轰炸攻势");
        if (w.flag("black_may")) w.set_flag("black_may", false);   // U 艇 6 月重返北大西洋被击退
    }

    // ---------- 七月 ----------
    ON(705, "kursk") {
        w.set_flag("kursk");
        ctrl(w, "su_smolensk", "SOV");
        WarSim::eastern_unit(w, "ger_east_7", "by", 0.55);
        WarSim::eastern_unit(w, "sov_east_13", "ua_east");
        th(w, "russia").morale += 0.05;
        w.mind.day_positive += 5;
        w.add_stat("kursk_pressure", 0.3);
        w.toast("“堡垒”行动：库尔斯克战役开始");
    }
    ON(710, "husky") {
        w.set_flag("husky");
        unit(w, "uk_8army_italy", "英军第8集团军", "infantry", "GBR", "it_south", 1.0, 0.6);
        unit(w, "usa_7army_italy", "美军第7集团军", "infantry", "USA", "it_south", 0.9, 0.4);
        w.mind.day_stress += 8;
        w.toast("“哈士奇”行动：盟军登陆西西里");
        w.diary_add("西西里。我们第一次登上欧洲。");
    }
    ON(724, "gomorrah") {
        w.set_flag("gomorrah");
        w.add_stat("gomorrah_level", 0.5);
        w.mind.day_stress += 6;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.03, 0, 1);
        w.toast("“蛾摩拉”行动：汉堡大轰炸");
        w.diary_add("汉堡。火风暴。数字我没有问。");
    }
    ON(725, "mussolini_fallen") {
        w.set_flag("mussolini_fallen");
        w.mind.day_positive += 10;
        w.add_stat("italy_progress", 0.15);
        w.add_stat("italy_surrender_pressure", 0.3);
        w.toast("墨索里尼倒台");
        w.diary_add("墨索里尼倒了。巴多里奥组阁。");
    }

    // ---------- 八月 ----------
    ON(817, "marigold_1943") {
        // 玛丽戈德忌日：loss 由 mind.cpp 的纪念日逻辑内建，这里不重复加
        w.set_flag("marigold_1943");
        w.toast("玛丽戈德忌日");
        w.diary_add("玛丽戈德。");
    }
    ON(819, "quebec_atomic") {
        w.set_flag("quebec_atomic");
        w.add_stat("tube_alloys", 0.3);
        w.add_stat("quebec_atomic", 1);
        w.add_stat("usa", 4);
        w.toast("《魁北克协定》签署：英美核合作");
        w.diary_add("魁北克。合金管交给两家一起做。");
    }
    ON(824, "schweinfurt") {
        w.set_flag("schweinfurt");
        war.losses_week += 30;
        w.mind.day_stress += 8;
        w.toast("施韦因富特—雷根斯堡空袭：60 架 B-17 被击落");
    }

    // ---------- 九月 ----------
    ON(903, "italy_armistice_signed") {
        w.set_flag("italy_armistice_signed");
        w.add_stat("italy_progress", 0.1);
        w.add_stat("italy_surrender_pressure", 0.4);
        unit(w, "uk_8army_calabria", "英军第8集团军（卡拉布里亚）", "infantry", "GBR", "it_south", 0.9, 0.6);
        w.toast("《卡西比莱停战协定》签署");
    }
    ON(908, "italy_armistice") {
        w.set_flag("italy_armistice");
        ctrl(w, "it_south", "GBR");
        ctrl(w, "it_central", "GBR");
        w.mind.day_positive += 8;
        w.add_stat("italy_progress", 0.2);
        w.toast("意大利停战公布");
        w.diary_add("意大利投降了。艾森豪威尔在广播里念了声明。");
    }
    ON(909, "salerno") {
        w.set_flag("salerno");
        w.set_flag("salerno_crisis");
        unit(w, "usa_5army", "美军第5集团军", "infantry", "USA", "it_south", 0.9, 0.4);
        th(w, "mediterranean").strength -= 0.2;
        w.mind.day_stress += 12;
        w.mind.day_loss += 0.6;
        w.toast("“雪崩”行动：萨莱诺登陆");
        w.diary_add("萨莱诺。滩头上德军的炮打得像要把人赶下海。");
    }
    ON(909, "italy_north_occupied") {
        w.set_flag("italy_north_occupied");
        ctrl(w, "it_north", "GER");
        w.toast("德军占领意大利北部（“轴心”行动）");
    }
    ON(909, "leros_operation") {
        w.set_flag("leros_operation");
        w.set_flag("leros");
        unit(w, "uk_aegean", "英军爱琴海支队", "infantry", "GBR", "gr_dodecanese", 0.6, 0.3);
        th(w, "mediterranean").strength -= 0.2;
        w.toast("爱琴海行动：英军进驻多德卡尼斯群岛");
    }
    ON(916, "salerno_held") {
        // 09-16 第 5 集团军与第 8 集团军会师：萨莱诺危机结束
        w.set_flag("salerno_held");
        w.set_flag("salerno_crisis", false);
        if (w.flag("salerno")) w.set_flag("salerno", false);
        w.add_stat("italy_progress", 0.1);
        w.mind.day_positive += 4;
        w.toast("萨莱诺：第 5 集团军与第 8 集团军会师");
    }

    // ---------- 十月 ----------
    ON(1001, "naples") {
        w.set_flag("naples");
        w.mind.day_positive += 4;
        w.toast("那不勒斯解放");
    }
    ON(1013, "italy_war_on_germany") {
        w.set_flag("italy_war_on_germany");
        w.add_stat("italy_progress", 0.1);
        w.toast("巴多里奥政府向德国宣战");
    }
    ON(1018, "moscow_ministers") {
        w.set_flag("moscow_ministers");
        w.add_stat("second_front_pressure", 5);
        w.add_stat("ussr", 3);
        w.toast("莫斯科外长会议开幕");
        w.diary_add("艾登去了莫斯科。战后欧洲第一次摆上桌子。");
    }

    // ---------- 十一月 ----------
    ON(1106, "vichy_transfer") {
        // 事件表写作 darlan_deal，但该 flag 已由 1942-11-10 设置，这里用 vichy_transfer
        w.set_flag("vichy_transfer");
        w.add_stat("free_france", -3);
        w.mind.day_stress += 4;
        w.toast("维希法国在北非的行政权转交");
    }
    ON(1116, "leros_fallen") {
        // docs/12 §六：莱罗斯陷落是 1943 的负荷项之一（loss 0.8）
        w.set_flag("leros_fallen");
        if (w.flag("leros")) w.set_flag("leros", false);
        ctrl(w, "gr_dodecanese", "GER");
        w.add_stat("dodecanese_control", -1.0);
        w.add_stat("balkans_lobby", 5);
        w.mind.day_loss += 0.8;
        w.mind.day_stress += 10;
        w.add_stat("press", -2);
        w.toast("莱罗斯岛失守");
        w.diary_add("莱罗斯。英军和意大利守军一起被俘。爱琴海没有了。");
    }
    ON(1122, "cairo_conference") {
        w.set_flag("cairo_conference");
        w.add_stat("india", 2);
        th(w, "far_east").strength += 0.1;
        w.toast("开罗会议（“六分仪”）");
    }
    ON(1128, "tehran") {
        w.set_flag("tehran");
        w.set_flag("overlord_may_1944");
        w.add_stat("second_front_pressure", -15);
        w.add_stat("ussr", 5);
        w.add_stat("usa", 4);
        w.set_stat("overlord_date", 194405);
        w.mind.day_stress += 8;
        w.toast("德黑兰会议（“欧里卡”）");
        w.diary_add("德黑兰。三个人第一次坐在一张桌子上。我拿到了日期，丢掉了巴尔干。");
    }

    // ---------- 十二月 ----------
    ON(1202, "tehran_ends") {
        w.set_flag("tehran_ends");
        if (w.flag("tehran")) w.set_flag("tehran", false);
        w.toast("德黑兰会议结束：《开罗宣言》发表");
    }
    ON(1204, "tarawa") {
        w.set_flag("tarawa");
        th(w, "far_east").strength += 0.1;
        w.add_stat("central_pacific", 0.3);
        w.mind.day_stress += 4;
        w.toast("“电流”行动：塔拉瓦与马金");
    }
    ON(1211, "churchill_pneumonia") {
        w.set_flag("churchill_pneumonia");
        w.body.health = clampd(w.body.health - 0.08, 0, 1);
        w.body.heart = clampd(w.body.heart - 0.03, 0, 1);
        w.add_stat("pulmonary_episodes", 1);
        w.mind.day_stress += 10;
        w.toast("首相在开罗发烧：肺炎");
        w.diary_add("开罗。莫兰说是肺炎。磺胺。");
    }
    ON(1224, "darlan_legacy") {
        // 事件表写作 darlan_assassinated，但该 flag 已由 1942-12-24 设置，这里用 darlan_legacy
        w.set_flag("darlan_legacy");
        w.add_stat("free_france", 3);
        w.mind.day_stress += 4;
        w.toast("阿尔及尔：法兰西民族解放委员会接管维希遗留的行政体系");
    }
    ON(1231, "year_1943_done") {
        w.set_flag("year_1943_done");
        w.toast("1943 年结束");
        w.diary_add("一九四三年结束了。胜利的一年。");
    }

    // 突尼斯攻势：04-07 起逐日推进，进度到 1.0 即胜利（史实 05-13 前后）。
    // 加上马雷斯战役场景的加成，防御节奏下正好落在史实日期；方针决定快慢，06-01 是硬兜底。
    if (md >= 407 && w.flag("tunisia_offensive") && !w.flag("tunisia_won")) {
        w.add_stat("tunisia_progress", 0.0262 * WarSim::offensive_tempo(w, "mediterranean"));
        if (w.stat("tunisia_progress") >= 1.0 || md >= 601) {
            w.set_flag("tunisia_won");
            ctrl(w, "tn", "GBR");
            ctrl(w, "dz", "GBR");
            w.set_stat("tunisia_control", 1.0);
            w.set_stat("tunisia_progress", 1.0);
            w.mind.day_positive += 12;
            w.add_stat("national_will", 5);
            th(w, "mediterranean").morale += 0.10;
            {
                double e = WarSim::effort_of(w);
                if (e >= 0.7) {
                    w.toast("突尼斯与比塞大陷落：轴心国军队投降，比预计早了一周");
                    w.diary_add("突尼斯。二十五万人投降。登陆船一条没丢。");
                    w.add_stat("national_will", 2);
                } else if (e < 0.45) {
                    w.toast("突尼斯与比塞大陷落：轴心国军队投降。船队损失惨重");
                    w.diary_add("突尼斯。二十五万人投降。地中海的船队被打掉了一半。");
                    war.lose_shipping(0.4);
                } else {
                    w.toast("突尼斯与比塞大陷落：轴心国军队投降");
                    w.diary_add("突尼斯。二十五万人投降。阿拉曼之后的第一场大胜。");
                }
            }
        }
    }
    // 西西里：07-10 起逐日推进，进度到 1.0 即结束；快慢同样受地中海战区方针影响
    if (md >= 710 && md <= 831 && w.flag("husky") && !w.flag("husky_done")) {
        w.add_stat("husky_progress", 0.05 * WarSim::offensive_tempo(w, "mediterranean"));
        if (w.stat("husky_progress") >= 1.0) {
            w.set_flag("husky_done");
            th(w, "mediterranean").morale += 0.05;
            w.mind.day_positive += 8;
            w.add_stat("italy_progress", 0.1);
            w.toast("西西里战役结束：轴心国撤出西西里");
            w.diary_add("西西里拿下来了。");
        }
    }

    // ---------- 分支修正（每日） ----------
    if (atl) { war.escorts = std::max(war.escorts, 58); w.add_stat("uboat_intensity", -0.002); }
    if (med) th(w, "middle_east").morale = std::min(0.95, th(w, "middle_east").morale + 0.001);
    if (bom || area) war.bombers = std::max(war.bombers, 700.0);
    if (emp) w.add_stat("imperial_integrity", 0.01);
    if (rus) th(w, "russia").strength += 0.002;
    if (sci) w.add_stat("ultra", 0.01);
    if (soc) w.add_stat("postwar_vision", 0.01);
    if (tube) w.add_stat("tube_alloys", 0.002);
    if (over) w.add_stat("second_front_pressure", -0.01);
    if (balk) w.add_stat("second_front_pressure", -0.005);
    if (bev) w.add_stat("beveridge_support", 0.002);
    // 1943 的国策（docs/12 §五）
    if (uncond) w.add_stat("unconditional_surrender", 0.05);
    if (negot) { w.add_stat("unconditional_surrender", -0.05); w.add_stat("ussr", -0.01); }
    if (over_may) w.add_stat("second_front_pressure", -0.02);
    if (anvil) th(w, "mediterranean").strength += 0.001;
    if (pac_isl) th(w, "far_east").strength += 0.001;
    if (pac_first) { th(w, "far_east").strength += 0.002; w.add_stat("second_front_pressure", 0.01); }
#undef ON
}

}  // namespace dh
