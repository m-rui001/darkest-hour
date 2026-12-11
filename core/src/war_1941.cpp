// war_1941.cpp — 1941 年战役脚本（每日一次）
// 事件表见 docs/08_1941时间线与场景清单.md §三。区域 id 不存在的事件自动跳过（地图未覆盖）。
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

void ctrl(World& w, const char* id, const std::string& c) {
    Region* r = w.war.region(id);
    if (!r || !w.change_controller(*r, c)) return;
    r->front = true;
    for (auto& u : w.war.units) {
        if (!u.active || u.region != id || u.owner == c) continue;
        if ((c == "GER" && (u.owner == "GBR" || u.owner == "FRA" || u.owner == "NEU" || u.owner == "GRE" || u.owner == "YUG")) ||
            (c == "GBR" && (u.owner == "ITA" || u.owner == "GER")) || (c == "SOV" && u.owner == "GER") || (c == "JPN" && (u.owner == "GBR" || u.owner == "NLD")))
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

void campaign_1941(World& w) {
    int y = 0, m = 0, d = 0;
    from_days(w.day, y, m, d);
    if (y != 1941) return;
    const int md = m * 100 + d;
    War& war = w.war;
    if (md == 101 && !w.flag("war_1941")) {
        w.set_flag("war_1941");
        w.toast("1941 年");
        w.diary_add("一九四一年。伦敦的废墟上还有雪。");
    }
    // 分支：国策写入的 flag 改变战局
    const bool atl = w.flag("branch_atlantic"), med = w.flag("branch_mediterranean"), bom = w.flag("branch_bomber");
    const bool emp = w.flag("branch_empire"), rus = w.flag("branch_russia"), sci = w.flag("branch_science"), soc = w.flag("branch_social");

#define ON(MD, FLAG) if (md == (MD) && !w.flag(FLAG))

    // ---------- 一月 ----------
    ON(105, "b41_bardia") {
        w.set_flag("b41_bardia");
        ctrl(w, "ly_east", "GBR");
        th(w, "middle_east").morale += 0.05;
        w.mind.day_positive += 6;
        w.add_stat("national_will", 2);
        w.toast("巴迪亚被英军攻占");
        w.diary_add("巴迪亚。意军三万余人被俘。");
    }
    ON(110, "lend_lease_bill") {
        w.set_flag("lend_lease_bill");
        w.add_stat("usa", 4);
        w.mind.day_positive += 3;
        w.toast("租借法案提交美国国会");
    }
    ON(110, "b41_illustrious") {
        w.set_flag("b41_illustrious");
        th(w, "mediterranean").strength -= 0.2;
        w.mind.day_stress += 6;
        w.mind.day_loss += 0.3;
        w.toast("“光辉”号航母在西西里外海被重创");
    }
    ON(122, "tobruk_taken") {
        w.set_flag("tobruk_taken");
        w.add_stat("prisoners_italy", 30000);
        w.mind.day_positive += 8;
        w.add_stat("national_will", 3);
        w.toast("图卜鲁格被英军攻占");
        w.diary_add("图卜鲁格。港口和机场都完好。");
    }
    ON(127, "women_conscription_announced") {
        w.set_flag("women_conscription_announced");
        w.add_stat("manpower", 0.4);
        w.toast("下院宣布征召妇女");
    }

    // ---------- 二月 ----------
    ON(201, "b41_us_atlantic_fleet") {
        w.set_flag("b41_us_atlantic_fleet");
        w.add_stat("usa", 3);
        war.sinkings_week = std::max(0.0, war.sinkings_week - 0.005);
    }
    ON(207, "benghazi_taken") {
        w.set_flag("benghazi_taken");
        w.mind.day_positive += 10;
        w.add_stat("national_will", 4);
        w.toast("班加西被英军占领");
        w.diary_add("班加西。指南针行动到了头。");
    }
    ON(209, "b41_genoa") {
        w.set_flag("b41_genoa");
        w.mind.day_positive += 4;
        w.mind.day_loss += 0.2;
        w.toast("H 舰队炮击热那亚");
    }
    ON(212, "rommel_arrived") {
        w.set_flag("rommel_arrived");
        th(w, "middle_east").morale -= 0.05;
        w.mind.day_stress += 6;
        w.toast("隆美尔抵达的黎波里");
        w.diary_add("隆美尔到了的黎波里。");
    }
    ON(214, "b41_rommel_landing") {
        w.set_flag("b41_rommel_landing");
        unit(w, "ger_5leicht", "德军第5轻装师", "armored", "GER", "ly_west", 1.0, 0.4);
        unit(w, "ger_15panzer", "德军第15装甲师", "armored", "GER", "ly_west", 1.0, 0.4);
        th(w, "middle_east").strength -= 0.2;
    }
    ON(219, "attlee_deputy") {
        w.set_flag("attlee_deputy");
        w.add_stat("cabinet_unity", 3);
        w.mind.day_stress -= 2;
        w.toast("艾德礼出任副首相");
    }
    ON(224, "agheila") {
        w.set_flag("agheila");
        w.mind.day_stress += 10;
        w.mind.day_loss += 0.6;
        w.add_stat("national_will", -2);
        w.toast("隆美尔在埃尔阿格海拉发动进攻");
        w.diary_add("隆美尔动了。三周之内，昔兰尼加丢了。");
    }

    // ---------- 三月 ----------
    ON(301, "bulgaria_axis") {
        w.set_flag("bulgaria_axis");
        th(w, "balkans").morale -= 0.05;
        w.toast("保加利亚加入三国同盟");
    }
    ON(306, "b41_atlantic_memo") {
        w.set_flag("b41_atlantic_memo");
        war.escorts += 8;
        w.mind.day_stress += 4;
    }
    ON(307, "lustre") {
        w.set_flag("lustre");
        unit(w, "uk_aus6", "澳大利亚第6师", "infantry", "GBR", "gr_north", 1.0, 0.3);
        unit(w, "uk_nz2", "新西兰第2师", "infantry", "GBR", "gr_north", 1.0, 0.3);
        th(w, "middle_east").strength -= 0.4;
        th(w, "balkans").strength += 0.3;
        w.toast("“闪光”行动：英军先头部队在比雷埃夫斯登陆");
        w.diary_add("部队在比雷埃夫斯登陆。希腊人欢迎我们。");
    }
    ON(311, "lend_lease") {
        w.set_flag("lend_lease");
        w.add_stat("usa", 10);
        w.add_stat("ic", 5);
        w.add_stat("lend_lease", 20);
        war.tonnage += 0.3;
        w.mind.day_positive += 10;
        w.mind.activation = clampd(w.mind.activation + 0.04, 0, 1);
        w.toast("罗斯福签署《租借法案》");
        w.diary_add("租借法案签署。美国的工厂现在是我们的了。");
    }
    ON(324, "b41_agedabia") {
        w.set_flag("b41_agedabia");
        w.mind.day_stress += 8;
        w.mind.day_loss += 0.5;
        w.toast("阿杰达比亚失守");
    }
    ON(327, "yugoslav_coup") {
        w.set_flag("yugoslav_coup");
        w.mind.day_positive += 5;
        th(w, "balkans").morale += 0.05;
        w.toast("南斯拉夫政变");
    }
    ON(328, "matapan") {
        w.set_flag("matapan");
        for (auto& u : war.units)
            if (u.owner == "ITA" && u.type == "fleet") u.strength *= 0.7;
        w.mind.day_positive += 8;
        w.mind.activation = clampd(w.mind.activation + 0.02, 0, 1);
        w.add_stat("national_will", 3);
        w.toast("马塔潘角海战");
        w.diary_add("马塔潘角。意大利海军在一天里丢了三艘重巡。");
    }
    ON(329, "b41_fireside") {
        w.set_flag("b41_fireside");
        w.add_stat("usa", 4);
    }

    // ---------- 四月 ----------
    ON(402, "women_conscription") {
        w.set_flag("women_conscription");
        w.add_stat("manpower", 0.3);
        w.add_stat("ic", 2);
    }
    ON(403, "iraq_coup") {
        w.set_flag("iraq_coup");
        th(w, "middle_east").morale -= 0.05;
        w.mind.day_stress += 5;
        w.toast("伊拉克政变");
    }
    ON(404, "b41_benghazi_lost") {
        w.set_flag("b41_benghazi_lost");
        ctrl(w, "ly_east", "GER");
        w.mind.day_stress += 12;
        w.mind.day_loss += 0.8;
        w.add_stat("national_will", -4);
        w.add_stat("press", -3);
        w.toast("班加西陷落");
        w.diary_add("班加西丢了。两个月前我们是在这里庆祝的。");
    }
    ON(406, "balkans_invaded") {
        w.set_flag("balkans_invaded");
        w.mind.day_stress += 14;
        w.mind.day_loss += 0.8;
        w.toast("德军入侵南斯拉夫与希腊");
        w.diary_add("德军进了南斯拉夫和希腊。贝尔格莱德被炸。");
    }
    ON(410, "tobruk_siege") {
        w.set_flag("tobruk_siege");
        w.mind.day_stress += 8;
        w.toast("图卜鲁格围城开始");
    }
    ON(411, "b41_pan_american_zone") {
        w.set_flag("b41_pan_american_zone");
        w.add_stat("usa", 4);
        war.sinkings_week = std::max(0.0, war.sinkings_week - 0.01);
    }
    ON(415, "belfast_blitz") {
        w.set_flag("belfast_blitz");
        w.mind.day_stress += 14;
        w.mind.day_loss += 0.8;
        w.add_stat("national_will", -3);
        w.add_stat("eire", -3);
        w.toast("贝尔法斯特闪电战");
        w.diary_add("贝尔法斯特。复活节星期二夜。");
    }
    ON(416, "b41_london_heaviest") {
        w.set_flag("b41_london_heaviest");
        w.mind.day_stress += 12;
        w.add_stat("national_will", -2);
        w.toast("伦敦遭战时最重的一次空袭");
    }
    ON(417, "b41_yugoslavia_surrender") {
        w.set_flag("b41_yugoslavia_surrender");
        ctrl(w, "yu_north", "GER");
        ctrl(w, "yu_south", "GER");
        w.mind.day_loss += 0.8;
    }
    ON(423, "b41_greece_surrender") {
        w.set_flag("b41_greece_surrender");
        // 只改控制者：英联邦部队留给"恶魔行动"逐日撤走
        for (const char* rid : {"gr_north", "gr_south"}) {
            Region* r = w.war.region(rid);
            if (r && w.change_controller(*r, "GER")) r->front = true;
        }
        w.mind.day_stress += 10;
        w.mind.day_loss += 1.0;
        w.toast("希腊军队投降");
    }
    // 恶魔行动：4-24 → 5-01 逐日撤走希腊的英联邦部队
    if (md >= 424 && md <= 501 && w.flag("b41_greece_surrender") && !w.flag("b41_greece_evacuated")) {
        // 每天撤走一个英联邦单位（仿 1940 发电机）
        for (auto& u : war.units)
            if (u.active && u.owner == "GBR" && starts_with(u.region, "gr_")) { u.active = false; break; }
        w.add_stat("greece_evacuated", 1);
        if (md == 501) {
            w.set_flag("b41_greece_evacuated");
            w.mind.day_loss += 1.2;
            w.toast("英军撤离希腊");
            w.diary_add("从希腊撤出。克里特还在我们手里。");
        }
    }

    // ---------- 五月 ----------
    ON(502, "habbaniya") {
        w.set_flag("habbaniya");
        w.mind.day_stress += 6;
        w.toast("伊拉克军进攻哈巴尼亚机场");
    }
    ON(505, "b41_haile_selassie") {
        w.set_flag("b41_haile_selassie");
        w.mind.day_positive += 5;
        w.toast("塞拉西返回亚的斯亚贝巴");
    }
    ON(509, "u110") {
        w.set_flag("u110");
        w.add_stat("ultra", 10);
        w.mind.day_positive += 8;
        w.mind.day_stress += 6;
    }
    ON(510, "hess") {
        w.set_flag("hess");
        w.mind.day_stress += 5;
        w.toast("鲁道夫·赫斯飞抵苏格兰");
        w.diary_add("赫斯落在苏格兰。他们说他是来谈和平的。");
    }
    ON(511, "b41_blitz_ends") {
        w.set_flag("b41_blitz_ends");
        w.set_flag("blitz", false);
        w.mind.day_positive += 6;
        w.add_stat("national_will", 3);
        w.mind.regularity = clampd(w.mind.regularity + 0.05, 0, 1);
        w.toast("伦敦最后一次大规模空袭——闪电战结束");
        w.diary_add("夜里没有警报了。");
    }
    if (md >= 515 && md <= 517 && !w.flag("battleaxe_failed")) {
        if (md == 517) {
            w.set_flag("battleaxe_failed");
            th(w, "middle_east").strength -= 0.3;
            w.mind.day_stress += 12;
            w.mind.day_loss += 0.7;
            w.add_stat("generals", -3);
            w.toast("“战斧”行动失败");
        }
    }
    ON(520, "b41_crete_begins") {
        w.set_flag("b41_crete_begins");
        w.mind.day_stress += 14;
        w.toast("德军伞兵空降克里特");
        w.diary_add("克里特。伞兵从天上来。");
    }
    ON(524, "hood_sunk") {
        w.set_flag("hood_sunk");
        w.mind.day_loss += 1.2;
        w.mind.day_stress += 14;
        w.add_stat("national_will", -3);
        w.toast("“胡德”号被“俾斯麦”号击沉");
        w.diary_add("胡德号。丹麦海峡。一千四百一十五人。");
    }
    ON(527, "bismarck_sunk") {
        w.set_flag("bismarck_sunk");
        w.mind.day_positive += 10;
        w.mind.activation = clampd(w.mind.activation + 0.03, 0, 1);
        w.add_stat("national_will", 4);
        w.add_stat("public", 3);
        w.toast("“俾斯麦”号被击沉");
        w.diary_add("俾斯麦号沉了。");
    }
    ON(528, "b41_crete_evacuation") {
        w.set_flag("b41_crete_evacuation");
        w.mind.day_loss += 1.5;
        th(w, "mediterranean").strength -= 0.4;
    }
    ON(601, "b41_crete_settlement") {
        w.set_flag("b41_crete_settlement");
        w.add_stat("crete_evacuated", 16);
        w.toast("克里特撤离结束：约一万六千人撤出");
        w.diary_add("克里特。撤出一万六千人，一万一千人被俘。");
    }
    ON(531, "b41_iraq_armistice") {
        w.set_flag("b41_iraq_armistice");
        ctrl(w, "iq", "GBR");
        w.mind.day_positive += 5;
        w.toast("伊拉克停战");
    }

    // ---------- 六月 ----------
    ON(601, "clothes_rationing") {
        w.set_flag("clothes_rationing");
        w.add_stat("public", -1);
        w.add_stat("ic", 1);
        w.toast("服装配给制开始");
    }
    ON(608, "syria_invaded") {
        w.set_flag("syria_invaded");
        w.mind.day_stress += 7;
        w.mind.day_loss += 0.4;
        w.add_stat("free_france", 6);
        w.toast("英军与自由法国进入叙利亚—黎巴嫩");
    }
    ON(614, "b41_syria_armistice") {
        w.set_flag("b41_syria_armistice");
        ctrl(w, "sy", "GBR");
        w.mind.day_positive += 4;
    }
    ON(622, "barbarossa") {
        w.set_flag("barbarossa");
        ctrl(w, "pl_east", "GER");
        ctrl(w, "baltic", "GER");
        WarSim::eastern_unit(w, "ger_east_7", "pl_east");
        WarSim::eastern_unit(w, "ger_east_1", "baltic");
        WarSim::eastern_unit(w, "sov_east_70", "su_leningrad");
        WarSim::eastern_unit(w, "sov_east_1", "su_moscow");
        w.add_stat("ussr", 10);
        w.mind.day_stress += 10;
        w.mind.day_positive += 6;
        w.mind.activation = clampd(w.mind.activation + 0.05, 0, 1);
        w.add_stat("national_will", 3);
        th(w, "russia").morale = 0.75;
        w.toast("德军越过苏联边境");
        w.diary_add("巴巴罗萨。今天夜里我要对全国讲话。");
    }
    // 东线推进（象征性）：7-09 明斯克、8-05 斯摩棱斯克、9-19 基辅
    ON(709, "b41_minsk") { w.set_flag("b41_minsk"); ctrl(w, "by", "GER"); WarSim::eastern_unit(w, "ger_east_7", "by"); w.mind.day_stress += 6; w.mind.day_loss += 0.4; }
    ON(805, "b41_smolensk") { w.set_flag("b41_smolensk"); ctrl(w, "su_smolensk", "GER"); WarSim::eastern_unit(w, "ger_east_7", "su_smolensk", 0.85); w.mind.day_stress += 8; w.mind.day_loss += 0.5; th(w, "russia").morale -= 0.05; }
    ON(919, "b41_kiev") { w.set_flag("b41_kiev"); ctrl(w, "ua_west", "GER"); w.mind.day_stress += 10; w.mind.day_loss += 0.8; th(w, "russia").morale -= 0.08; w.toast("基辅陷落"); }
    ON(629, "b41_beaverbrook_supply") {
        w.set_flag("b41_beaverbrook_supply");
        w.add_stat("ic", 4);
    }

    // ---------- 七月 ----------
    ON(701, "auchinleck") {
        w.set_flag("auchinleck");
        w.add_stat("generals", -2);
        w.mind.day_stress += 5;
        w.toast("奥金莱克接任中东总司令");
    }
    ON(712, "anglo_soviet") {
        w.set_flag("anglo_soviet");
        w.add_stat("ussr", 10);
        th(w, "russia").strength += 0.3;
        w.mind.day_positive += 5;
        w.toast("英苏协定在莫斯科签署");
    }
    ON(720, "v_campaign") {
        w.set_flag("v_campaign");
        w.add_stat("public", 3);
        w.mind.day_positive += 4;
    }
    ON(726, "us_freezes_japan") {
        w.set_flag("us_freezes_japan");
        w.add_stat("usa", 4);
        th(w, "far_east").morale -= 0.05;
        w.mind.day_stress += 5;
        w.toast("美国冻结日本在美资产");
    }

    // ---------- 八月 ----------
    ON(809, "b41_placentia") {
        w.set_flag("b41_placentia");
        w.add_stat("usa", 4);
        w.mind.day_positive += 6;
        w.toast("大西洋会议：丘吉尔与罗斯福在纽芬兰会面");
    }
    ON(814, "atlantic_charter") {
        w.set_flag("atlantic_charter");
        w.add_stat("usa", 8);
        w.add_stat("postwar_vision", 10);
        w.add_stat("imperial_integrity", -4);
        w.mind.day_positive += 12;
        w.mind.activation = clampd(w.mind.activation + 0.05, 0, 1);
        w.toast("《大西洋宪章》发表");
    }
    ON(818, "butt_report") {
        w.set_flag("butt_report");
        w.mind.day_stress += 8;
        war.losses_week += 5;
    }
    ON(825, "iran_invaded") {
        w.set_flag("iran_invaded");
        ctrl(w, "ir", "GBR");
        w.add_stat("ussr", 5);
        w.mind.day_stress += 5;
        w.toast("英苏联军进入伊朗");
    }

    // ---------- 九月 ----------
    ON(904, "b41_greer") { w.set_flag("b41_greer"); w.add_stat("usa", 3); w.mind.day_stress += 4; }
    ON(908, "leningrad_siege") { w.set_flag("leningrad_siege"); w.mind.day_stress += 6; w.mind.day_loss += 0.5; w.toast("列宁格勒围城开始"); }
    ON(911, "b41_shoot_on_sight") { w.set_flag("b41_shoot_on_sight"); w.add_stat("usa", 5); war.sinkings_week = std::max(0.0, war.sinkings_week - 0.01); }
    ON(916, "reza_abdicated") { w.set_flag("reza_abdicated"); w.mind.day_positive += 3; }
    ON(928, "moscow_mission") {
        w.set_flag("moscow_mission");
        w.add_stat("ussr", 8);
        th(w, "russia").strength += 0.3;
        w.mind.day_positive += 6;
    }
    ON(930, "typhoon") {
        w.set_flag("typhoon");
        WarSim::eastern_unit(w, "ger_east_7", "su_moscow", 0.72);
        w.mind.day_stress += 12;
        th(w, "russia").morale -= 0.08;
        w.toast("德军进攻莫斯科");
    }

    // ---------- 十月 ----------
    ON(1017, "b41_kearny") { w.set_flag("b41_kearny"); w.add_stat("usa", 4); w.mind.day_stress += 4; }
    ON(1021, "action_this_day_1941") { w.set_flag("action_this_day_1941"); w.add_stat("ultra", 5); w.add_stat("intelligence", 4); }
    ON(1031, "b41_reuben_james") { w.set_flag("b41_reuben_james"); w.mind.day_stress += 6; w.mind.day_loss += 0.3; w.add_stat("usa", 3); }

    // ---------- 十一月 ----------
    ON(1113, "ark_royal_sunk") {
        w.set_flag("ark_royal_sunk");
        th(w, "mediterranean").strength -= 0.3;
        war.escorts = std::max(0, war.escorts - 4);
        w.mind.day_loss += 0.6;
        w.mind.day_stress += 8;
        w.toast("“皇家方舟”号被鱼雷击中");
    }
    // 11-18 的选择由场景写入（当天脚本先跑，所以放到第二天）。
    // "全力进攻"与"有限进攻"都算批准了进攻；"等到春天"那条路脚本不再强行发动。
    // （不能写成 ON(1119,"crusader"){ if(!flag) return; }：那样 11-19 当天的其余结算会被提前 return 吞掉。）
    if (md == 1119 && (w.flag("crusader") || w.flag("crusader_limited")) && !w.flag("crusader_stress")) {
        w.set_flag("crusader_stress");
        w.mind.day_stress += 8;
    }
    // 十字军：11-18 起逐日推进，进度到 1.0 即解图卜鲁格之围（史实 12-10）；方针决定快慢，12-25 是硬兜底。
    // "全力进攻"每天 0.0455（22 天正好到 12-10），"有限进攻"每天 0.040。
    if (md >= 1118 && (w.flag("crusader") || w.flag("crusader_limited")) && !w.flag("tobruk_relieved")) {
        w.add_stat("crusader_progress", (w.flag("crusader") ? 0.0455 : 0.040) * WarSim::offensive_tempo(w, "middle_east"));
        if (w.stat("crusader_progress") >= 1.0 || md >= 1225) {
            w.set_flag("tobruk_relieved");
            ctrl(w, "ly_east", "GBR");
            w.mind.day_positive += 8;
            w.toast("图卜鲁格解围");
        }
    }
    ON(1126, "hull_outline") { w.set_flag("hull_outline"); w.mind.day_stress += 4; }

    // ---------- 十二月 ----------
    ON(1201, "japan_decides_war") { w.set_flag("japan_decides_war"); w.mind.day_stress += 6; }
    ON(1205, "sov_winter_offensive") {
        w.set_flag("sov_winter_offensive");
        th(w, "russia").morale += 0.10;
        w.mind.day_positive += 8;
        w.toast("苏军冬季反攻");
    }
    ON(1207, "pearl_harbor") {
        w.set_flag("pearl_harbor");
        w.set_flag("far_east_war");
        w.add_stat("usa", 15);
        w.mind.day_positive += 14;
        w.mind.activation = clampd(w.mind.activation + 0.10, 0, 1);
        w.add_stat("national_will", 5);
        w.mind.day_stress += 6;
        th(w, "far_east").morale -= 0.1;
        w.toast("珍珠港");
        w.diary_add("珍珠港。美国人来了。");
    }
    ON(1208, "us_at_war") { w.set_flag("us_at_war"); w.add_stat("usa", 8); }
    ON(1210, "force_z_sunk") {
        w.set_flag("force_z_sunk");
        th(w, "far_east").strength -= 0.5;
        w.mind.day_loss += 1.5;
        w.mind.day_stress += 16;
        w.add_stat("national_will", -5);
        w.add_stat("imperial_integrity", -6);
        w.toast("“威尔士亲王”号与“反击”号被击沉");
        w.diary_add("威尔士亲王号和反击号。关丹外海。");
    }
    ON(1211, "germany_us_war") { w.set_flag("germany_us_war"); w.add_stat("usa", 5); }
    ON(1219, "churchill_heart_1941") {
        w.set_flag("churchill_heart_1941");
        w.body.heart = clampd(w.body.heart - 0.08, 0, 1);
        w.body.health = clampd(w.body.health - 0.04, 0, 1);
        w.mind.day_stress += 8;
    }
    ON(1222, "arcadia") {
        w.set_flag("arcadia");
        w.add_stat("usa", 6);
        w.add_stat("dominions", -8);
        th(w, "russia").strength += 0.4;
        th(w, "far_east").strength -= 0.2;
        w.toast("阿卡迪亚会议：“先欧后亚”");
    }
    ON(1225, "hong_kong_fallen") {
        w.set_flag("hong_kong_fallen");
        w.mind.day_loss += 1.5;
        w.mind.day_stress += 14;
        w.add_stat("imperial_integrity", -5);
        w.add_stat("public", -4);
        w.toast("香港陷落");
        w.diary_add("香港陷落。圣诞夜。");
    }

    // ---------- 分支修正（每日） ----------
    if (atl) { war.escorts = std::max(war.escorts, 56); w.add_stat("uboat_intensity", -0.002); }
    if (w.flag("branch_germany_first")) w.add_stat("usa", 0.01);
    if (w.flag("branch_fight_on")) w.add_stat("national_will", 0.005);
    if (med) th(w, "middle_east").morale = std::min(0.95, th(w, "middle_east").morale + 0.001);
    if (bom) war.bombers = std::max(war.bombers, 620.0);
    if (emp) w.add_stat("imperial_integrity", 0.01);
    if (rus) th(w, "russia").strength += 0.002;
    if (sci) w.add_stat("ultra", 0.01);
    if (soc) w.add_stat("postwar_vision", 0.01);
    // 3–6 月：狼群高峰
    if (md >= 301 && md <= 630 && !w.flag("uboat_crisis")) w.set_flag("uboat_crisis");
    if (md > 701 && w.flag("uboat_crisis")) w.set_flag("uboat_crisis", false);
#undef ON
}

}  // namespace dh
