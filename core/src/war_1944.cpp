// war_1944.cpp — 1944 年战役脚本（每日一次）
// 事件表见 docs/13_1944-1945时间线与场景清单.md §三。区域 id 不存在的事件自动跳过（地图未覆盖）。
// 1944 是"消耗年"：胜利（D 日、巴黎、罗马）属于别人，代价（安齐奥、卡西诺、市场花园、阿登、雅典）落在丘吉尔的桌子上。
// 全年不安排 >=1.5 的单日 loss（唯一例外是 12-25 雅典 1.2）。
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

// 1944–45 的接管：GER → GBR/USA/FFL/SOV、ITA → GBR/GER、GBR → GER（阿登初期）
void ctrl(World& w, const char* id, const std::string& c) {
    Region* r = w.war.region(id);
    if (!r || !w.change_controller(*r, c)) return;
    r->front = true;
    for (auto& u : w.war.units) {
        if (!u.active || u.region != id || u.owner == c) continue;
        if ((c == "GER" && (u.owner == "GBR" || u.owner == "FRA" || u.owner == "NEU" || u.owner == "SOV" || u.owner == "ITA" || u.owner == "USA" || u.owner == "FFL")) ||
            (c == "GBR" && (u.owner == "ITA" || u.owner == "GER" || u.owner == "FRA")) ||
            (c == "USA" && (u.owner == "GER" || u.owner == "ITA")) ||
            (c == "FFL" && (u.owner == "GER" || u.owner == "ITA")) ||
            (c == "SOV" && (u.owner == "GER" || u.owner == "POL")) ||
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

void campaign_1944(World& w) {
    int y = 0, m = 0, d = 0;
    from_days(w.day, y, m, d);
    if (y != 1944) return;
    const int md = m * 100 + d;
    War& war = w.war;

    // 每日循环（docs/13 §三）：U 艇兵力 1 月约 50 艘 → 12 月约 30 艘；进口需求 0.85
    war.import_need = 0.85;
    {
        static const int tbl_1944[12] = {50, 48, 46, 44, 42, 40, 38, 36, 35, 33, 32, 30};
        if (d == 1) war.u_boats = tbl_1944[m - 1];
    }

    if (md == 101 && !w.flag("war_1944")) {
        w.set_flag("war_1944");
        w.toast("1944 年");
        w.diary_add("一九四四年。登陆的一年。");
    }

    // 分支：国策写入的 flag 改变战局
    const bool over_june = w.flag("branch_overlord_june"), balk = w.flag("branch_balkans_1944");
    const bool area = w.flag("branch_area_1944"), tube = w.flag("branch_tube_1944");
    const bool bev = w.flag("branch_beveridge_1944"), emp = w.flag("branch_empire_1944");

#define ON(MD, FLAG) if (md == (MD) && !w.flag(FLAG))

    // ---------- 一月 ----------
    ON(117, "garigliano") {
        w.set_flag("garigliano");
        w.add_stat("cassino_progress", 0.05);
        w.mind.day_stress += 4;
        w.toast("英军第 10 军渡过加里利亚诺河：第一次卡西诺战役开始");
    }
    ON(122, "anzio_landing") {
        w.set_flag("anzio_landing");
        ctrl(w, "it_central", "GBR");
        unit(w, "usa_6corps_anzio", "美军第6军（安齐奥）", "infantry", "USA", "it_central", 0.8, 0.4);
        w.add_stat("anzio_progress", 0.2);
        w.mind.day_stress += 8;
        w.toast("“鹅卵石”行动：安齐奥登陆");
        w.diary_add("安齐奥。滩头站住了，却没有往前。");
    }
    ON(125, "zhitomir") {
        w.set_flag("zhitomir");
        th(w, "russia").morale += 0.05;
        w.add_stat("ussr", 2);
        w.toast("苏军日托米尔—基辅攻势收尾");
    }

    // ---------- 二月 ----------
    ON(215, "cassino_abbey_destroyed") {
        w.set_flag("cassino_abbey_destroyed");
        w.add_stat("cassino_progress", 0.1);
        w.mind.day_stress += 8;
        w.mind.day_loss += 0.3;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.05, 0, 1);
        w.toast("“复仇者”行动：卡西诺修道院被炸毁");
        w.diary_add("修道院炸平了。传单撒下去过。");
    }
    ON(218, "cassino_two_failed") {
        w.set_flag("cassino_two_failed");
        w.mind.day_loss += 0.5;
        th(w, "mediterranean").morale -= 0.05;
        w.toast("第二次卡西诺战役失败");
    }

    // ---------- 三月 ----------
    ON(315, "cassino_three") {
        w.set_flag("cassino_three");
        w.add_stat("cassino_progress", 0.05);
        w.mind.day_stress += 6;
        w.toast("第三次卡西诺战役开始");
    }
    ON(322, "cassino_three_failed") {
        w.set_flag("cassino_three_failed");
        w.mind.day_loss += 0.5;
        w.add_stat("press", -2);
        w.toast("第三次卡西诺战役失败");
    }
    ON(331, "nuremberg_raid") {
        w.set_flag("nuremberg_raid");
        war.losses_week += 40;
        w.add_stat("bomber_crew_loss_1944", 0.05);
        w.mind.day_loss += 0.8;
        w.mind.day_stress += 10;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.04, 0, 1);
        w.toast("纽伦堡夜袭：96 架轰炸机被击落");
        w.diary_add("纽伦堡。没有月亮的夜晚。");
    }

    // ---------- 四月 ----------
    ON(416, "belgrade_raid") {
        w.set_flag("belgrade_raid");
        war.raids_week += 5;
        w.mind.day_stress += 6;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.02, 0, 1);
        w.toast("盟军轰炸贝尔格莱德");
    }
    ON(417, "ichigo") {
        w.set_flag("ichigo");
        w.add_stat("ichigo_pressure", 0.2);
        th(w, "far_east").strength -= 0.1;
        w.toast("“一号作战”开始：日军打通大陆交通线");
    }
    ON(428, "exercise_tiger") {
        w.set_flag("exercise_tiger");
        w.mind.day_loss += 0.6;
        w.mind.day_stress += 8;
        w.toast("“老虎”演习：斯拉普顿沙地遭德国鱼雷艇袭击");
        w.diary_add("斯拉普顿。演习被打穿了。");
    }

    // ---------- 五月 ----------
    ON(511, "diadem") {
        w.set_flag("diadem");
        w.toast("“戴亚德姆”行动开始：第四次卡西诺战役");
    }
    ON(518, "cassino_won") {
        w.set_flag("cassino_won");
        w.set_stat("cassino_progress", 1.0);
        w.set_stat("diadem_progress", 1.0);
        w.mind.day_positive += 8;
        w.add_stat("national_will", 3);
        w.toast("波兰第 2 军攻占卡西诺修道院");
        w.diary_add("卡西诺。旗插在废墟上，是波兰人的旗。");
    }
    ON(523, "gustav_abandoned") {
        w.set_flag("gustav_abandoned");
        ctrl(w, "it_central", "GBR");
        th(w, "mediterranean").morale += 0.05;
        w.toast("德军撤出古斯塔夫防线");
    }

    // ---------- 六月 ----------
    ON(604, "rome_liberated") {
        w.set_flag("rome_liberated");
        w.set_stat("rome_liberated", 1.0);
        w.mind.day_positive += 10;
        w.add_stat("public", 3);
        w.toast("罗马解放");
        w.diary_add("罗马。第一个轴心国首都。");
    }
    ON(606, "overlord_landed") {
        w.set_flag("overlord_landed");
        ctrl(w, "fr_normandy", "GBR");
        unit(w, "uk_2army_normandy", "英军第2集团军", "infantry", "GBR", "fr_normandy", 1.0, 0.7);
        unit(w, "usa_1army_normandy", "美军第1集团军", "infantry", "USA", "fr_normandy", 1.0, 0.6);
        unit(w, "ger_7army_normandy", "德军第7集团军", "infantry", "GER", "fr_north", 1.2, 0.6);
        th(w, "france").control = std::max(0.2, th(w, "france").control);
        w.add_stat("overlord_progress", 0.2);
        w.mind.day_positive += 14;
        w.mind.activation = clampd(w.mind.activation + 0.04, 0, 1);
        w.add_stat("national_will", 5);
        w.add_stat("public", 5);
        th(w, "france").morale += 0.1;
        w.toast("“霸王”行动：D 日");
        w.diary_add("一九四四年六月六日。四年零一个月。海峡上有七千艘船。");
    }
    ON(613, "v1_first") {
        w.set_flag("v1_first");
        w.add_stat("v1_intensity", 0.2);
        w.add_stat("public", -2);
        w.mind.day_stress += 5;
        w.toast("第一枚 V-1 命中伦敦");
    }
    ON(619, "channel_storm") {
        w.set_flag("channel_storm");
        war.tonnage = clampd(war.tonnage - 0.3, 0, 40);
        w.mind.day_stress += 6;
        w.toast("英吉利海峡四天风暴：“桑树 A”人工港被毁");
    }
    ON(623, "bagration_front") {
        w.set_flag("bagration_front");
        ctrl(w, "by", "SOV");
        WarSim::eastern_unit(w, "ger_east_7", "pl_east", 0.48);
        WarSim::eastern_unit(w, "sov_east_1", "by", 0.92);
        w.toast("苏军在白俄罗斯发动巴格拉季昂攻势");
    }
    ON(627, "cherbourg") {
        w.set_flag("cherbourg");
        w.add_stat("normandy_control", 0.1);
        w.mind.day_positive += 4;
        w.toast("瑟堡陷落");
    }

    // ---------- 七月 ----------
    ON(709, "caen") {
        w.set_flag("caen");
        w.add_stat("normandy_control", 0.1);
        w.mind.day_positive += 3;
        w.toast("“燧发枪”行动：卡昂被占领");
    }
    ON(720, "july_plot") {
        w.set_flag("july_plot");
        w.mind.day_stress += 8;
        w.add_stat("unconditional_surrender", 5);
        w.toast("“瓦尔基里”行动：施陶芬贝格刺杀希特勒失败");
        w.diary_add("狼穴的炸弹。希特勒活了下来。柏林的电台在放军乐。");
    }
    ON(721, "alexander_21st") {
        w.set_flag("alexander_21st");
        th(w, "france").strength += 0.1;
        w.toast("亚历山大接管第 21 集团军群");
    }
    ON(724, "majdanek") {
        w.set_flag("majdanek");
        w.mind.day_stress += 6;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.02, 0, 1);
        w.toast("马伊达内克灭绝营被苏军解放");
    }
    ON(725, "cobra") {
        w.set_flag("cobra");
        w.add_stat("normandy_control", 0.15);
        w.mind.day_positive += 5;
        w.toast("“眼镜蛇”行动：美军突破圣洛");
    }

    // ---------- 八月 ----------
    ON(801, "patton_third") {
        w.set_flag("patton_third");
        th(w, "france").strength += 0.1;
        w.toast("巴顿第 3 集团军成立");
    }
    ON(808, "falaise") {
        w.set_flag("falaise");
        w.toast("法莱斯口袋开始");
    }
    ON(815, "dragoon") {
        w.set_flag("dragoon");
        ctrl(w, "fr_south", "USA");
        unit(w, "usa_7army_dragoon", "美军第7集团军（龙骑兵）", "infantry", "USA", "fr_south", 0.9, 0.6);
        th(w, "mediterranean").strength += 0.2;
        w.mind.day_positive += 4;
        w.toast("“龙骑兵”行动：盟军登陆南法");
    }
    ON(821, "falaise_closed") {
        w.set_flag("falaise_closed");
        for (auto& force : war.units) if (force.id == "ger_7army_normandy") force.active = false;
        w.set_stat("falaise_pocket", 1.0);
        w.mind.day_positive += 10;
        w.add_stat("public", 3);
        w.toast("法莱斯口袋闭合");
    }
    ON(825, "paris_liberated") {
        w.set_flag("paris_liberated");
        ctrl(w, "fr_paris", "FFL");
        w.add_stat("free_france", 6);
        w.mind.day_positive += 8;
        w.add_stat("public", 4);
        w.toast("巴黎解放");
        w.diary_add("巴黎。戴高乐走在香榭丽舍大街上。");
    }

    // ---------- 九月 ----------
    ON(903, "brussels") {
        w.set_flag("brussels");
        ctrl(w, "be_flanders", "GBR");
        w.mind.day_positive += 4;
        w.toast("布鲁塞尔解放");
    }
    ON(904, "antwerp") {
        w.set_flag("antwerp");
        ctrl(w, "be_flanders", "GBR");
        w.add_stat("malta_supply", 10);
        w.mind.day_positive += 4;
        w.toast("安特卫普解放");
    }
    ON(908, "v2_first") {
        w.set_flag("v2_first");
        w.add_stat("v2_intensity", 0.2);
        w.add_stat("public", -2);
        w.toast("第一枚 V-2 命中伦敦");
    }
    ON(913, "octagon") {
        w.set_flag("octagon");
        w.add_stat("usa", 3);
        w.add_stat("tube_alloys", 0.2);
        w.toast("“八边形”会议（魁北克）开幕");
    }
    ON(917, "market_garden") {
        w.set_flag("market_garden");
        ctrl(w, "nl_east", "GBR");
        w.toast("“市场花园”行动开始");
    }
    ON(925, "arnhem_failed") {
        w.set_flag("arnhem_failed");
        double k = WarSim::loss_scale(w);
        w.mind.day_loss += 0.9 * k;
        w.mind.day_stress += 10 * k;
        w.add_stat("press", -3 * k);
        w.toast("阿纳姆的桥没有拿下：英第 1 空降师撤离");
        w.diary_add(k < 0.85 ? "阿纳姆。一座太远的桥。补给跟上了，撤下来的人比预想的多。"
                             : (k > 1.1 ? "阿纳姆。一座太远的桥。补给没跟上，撤下来的路上还在挨打。" : "阿纳姆。一座太远的桥。"));
    }

    // ---------- 十月 ----------
    ON(1002, "warsaw_fallen") {
        w.set_flag("warsaw_fallen");
        w.set_stat("warsaw_uprising", 0.0);
        w.add_stat("polish_trust_1944", -10);
        w.mind.day_stress += 8;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.04, 0, 1);
        w.toast("华沙起义投降");
        w.diary_add("华沙。两个月。斯大林没有动。");
    }
    ON(1009, "percentages_deal") {
        w.set_flag("percentages_deal");
        w.add_stat("percentages_deal", 30);
        w.add_stat("ussr", 6);
        w.mind.day_stress += 10;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.06, 0, 1);
        w.toast("莫斯科会议：“百分比协定”");
        w.diary_add("一张纸，一支蓝铅笔。波兰不在纸上。");
    }
    ON(1021, "aachen") {
        w.set_flag("aachen");
        ctrl(w, "de_west", "USA");
        w.mind.day_positive += 4;
        w.toast("亚琛被美军攻占：第一座被攻占的德国城市");
    }
    ON(1023, "leyte") {
        w.set_flag("leyte");
        th(w, "far_east").strength += 0.2;
        w.add_stat("pacific_1944", 0.2);
        w.toast("莱特湾海战");
    }

    // ---------- 十一月 ----------
    ON(1107, "fdr_fourth") {
        w.set_flag("fdr_fourth");
        w.add_stat("usa", 2);
        w.toast("罗斯福第四次当选美国总统");
    }
    ON(1124, "mikolajczyk_resigns") {
        w.set_flag("mikolajczyk_resigns");
        w.add_stat("polish_trust_1944", -5);
        w.toast("米科瓦伊奇克辞去波兰流亡政府总理");
    }
    ON(1128, "scheldt_clear") {
        w.set_flag("scheldt_clear");
        w.add_stat("malta_supply", 15);
        war.tonnage = clampd(war.tonnage + 0.2, 0, 40);
        w.mind.day_positive += 5;
        w.toast("斯海尔德河口肃清：安特卫普开港");
    }

    // ---------- 十二月 ----------
    ON(1203, "dekemvriana") {
        w.set_flag("dekemvriana");
        w.add_stat("athens_crisis", 20);
        w.mind.day_stress += 8;
        w.mind.day_loss += 0.6;
        w.toast("雅典“十二月事件”");
        w.diary_add("雅典。英国兵在向希腊人开枪，而希腊人是我们的盟友。");
    }
    ON(1216, "bulge") {
        w.set_flag("bulge");
        ctrl(w, "be_wallonia", "GER");
        w.add_stat("bulge_pressure", 0.3);
        w.mind.day_stress += 12;
        w.mind.day_loss += 0.6;
        w.toast("阿登战役开始：“监视莱茵河”行动");
        w.diary_add("阿登。德军最后一次反扑。");
    }
    // 圣诞赴雅典：只有玩家在 A7（1944-12-25-athens）选了"亲自去"才结算躯体与负荷。
    // 当天脚本先跑、场景后开，所以放到第二天；派艾登去的那条路不背这份疲劳。
    // （注意：不能用 ON(1226,"athens_visit")——那个宏要求 flag 未置位，与这里的语义正好相反，
    //   写在一起会让本块永不执行、并且提前 return 把当天的巴斯托涅解围一起吞掉。）
    if (md == 1226 && w.flag("athens_visit") && !w.flag("athens_visit_settled")) {
        w.set_flag("athens_visit_settled");
        w.add_stat("athens_crisis", 5);
        w.mind.day_loss += 0.2;
        w.mind.day_stress += 6;
        w.mind.sleep_debt = clampd(w.mind.sleep_debt + 1.5, 0, 12);
        w.toast("首相与艾登飞往雅典");
    }
    ON(1226, "bastogne_relieved") {
        w.set_flag("bastogne_relieved");
        ctrl(w, "be_wallonia", "USA");
        w.add_stat("bulge_pressure", -0.2);
        w.mind.day_positive += 6;
        w.toast("巴斯托涅解围");
    }
    ON(1231, "year_1944_done") {
        w.set_flag("year_1944_done");
        w.toast("1944 年结束");
        w.diary_add("一九四四年结束了。登陆了，巴黎回来了，希腊和比利时还在流血。");
    }

    // ---------- 逐日推进 ----------
    // 戴亚德姆：05-11 → 05-18
    if (md >= 511 && md <= 518 && w.flag("diadem") && !w.flag("cassino_won")) {
        w.add_stat("diadem_progress", 0.05);
    }
    // 诺曼底：06-06 → 08-25 逐日推进；normandy_control 由 overlord_progress 派生。
    // 推进速度受法国战区的方针、准备度与全局努力度影响：准备得好，滩头扩大得快。
    if (md >= 606 && md <= 825 && w.flag("overlord_landed")) {
        w.add_stat("overlord_progress", 0.02 * WarSim::offensive_tempo(w, "france"));
    }
    if (w.flag("overlord_landed")) w.set_stat("normandy_control", clampd(w.stat("overlord_progress") * 0.8, 0, 1));
    // 法莱斯口袋：08-08 → 08-21
    if (md >= 808 && md <= 821 && w.flag("falaise") && !w.flag("falaise_closed")) {
        w.add_stat("falaise_pocket", 0.1);
    }
    // 市场花园：09-17 → 09-25
    if (md >= 917 && md <= 925 && w.flag("market_garden") && !w.flag("arnhem_failed")) {
        w.add_stat("market_garden", 0.1);
    }

    // ---------- 分支修正（每日） ----------
    if (over_june) w.add_stat("overlord_progress", 0.002);
    if (balk) { th(w, "balkans").strength += 0.002; w.add_stat("second_front_pressure", 0.01); }
    if (area) war.bombers = std::max(war.bombers, 900.0);
    if (tube) w.add_stat("tube_alloys", 0.003);
    if (bev) w.add_stat("postwar_vision", 0.01);
    if (emp) w.add_stat("imperial_integrity", 0.01);
#undef ON
}

}  // namespace dh
