// war_1945.cpp — 1945 年战役脚本（每日一次）
// 事件表见 docs/13_1944-1945时间线与场景清单.md §三。区域 id 不存在的事件自动跳过（地图未覆盖）。
// 1945 是"胜利与失落"：05-08 欧洲胜利日是两年里最大的正性事件，05-23 下台是全作最大的丧失事件。
// 注意：flag.churchill_out / flag.election_lost 由 A12（1945-05-23-resign）与 A13（1945-07-26-election）场景写入，
// 这里只结算数值与日记——结局判定（sim.cpp check_endings）依赖这两个 flag。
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

// 与 war_1944.cpp 相同的接管表：GER → GBR/USA/FFL/SOV、ITA → GBR/GER、GBR → GER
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

}  // namespace

void campaign_1945(World& w) {
    int y = 0, m = 0, d = 0;
    from_days(w.day, y, m, d);
    if (y != 1945) return;
    const int md = m * 100 + d;
    War& war = w.war;

    // 每日循环（docs/13 §三）：U 艇基本退出（1 月约 25 艘 → 5 月 0）；进口需求 0.8
    war.import_need = 0.8;
    {
        static const int tbl_1945[12] = {25, 22, 18, 14, 0, 0, 0, 0, 0, 0, 0, 0};
        if (d == 1) war.u_boats = tbl_1945[m - 1];
    }
    // 05-08 之后欧洲空袭归零
    if (md >= 508) war.raids_week = 0;

    if (md == 101 && !w.flag("war_1945")) {
        w.set_flag("war_1945");
        w.toast("1945 年");
        w.diary_add("一九四五年。结束的一年。");
    }

    const bool yalta_b = w.flag("branch_yalta_terms"), atomic_use = w.flag("branch_atomic_use");
    const bool atomic_no = w.flag("branch_atomic_no_use"), prom = w.flag("branch_election_promise");
    const bool delay = w.flag("branch_election_delay"), iron = w.flag("branch_iron_curtain");

#define ON(MD, FLAG) if (md == (MD) && !w.flag(FLAG))

    // ---------- 一月 ----------
    ON(112, "vistula_oder") {
        w.set_flag("vistula_oder");
        ctrl(w, "pl_east", "SOV");
        WarSim::eastern_unit(w, "sov_east_1", "pl_east", 0.9);
        WarSim::eastern_unit(w, "ger_east_7", "de_berlin", 0.4);
        th(w, "russia").strength += 0.3;
        w.mind.day_stress += 6;
        w.toast("苏军维斯瓦河—奥得河攻势开始");
        w.diary_add("俄国人从维斯瓦河冲向奥得河。欧洲的形状由他们决定。");
    }
    ON(117, "warsaw_liberated") {
        w.set_flag("warsaw_liberated");
        ctrl(w, "pl_gov", "SOV");
        w.add_stat("polish_trust_1944", -5);
        w.toast("华沙解放");
    }
    ON(125, "bulge_over") {
        w.set_flag("bulge_over");
        w.set_stat("bulge_pressure", 0.0);
        w.mind.day_positive += 6;
        w.toast("阿登战役结束");
    }
    ON(127, "auschwitz_liberated") {
        w.set_flag("auschwitz_liberated");
        w.mind.day_stress += 8;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.03, 0, 1);
        w.toast("奥斯维辛—比克瑙被苏军解放");
    }

    // ---------- 二月 ----------
    ON(204, "yalta") {
        w.set_flag("yalta");
        w.add_stat("yalta_terms", 10);
        w.toast("雅尔塔会议开幕");
    }
    ON(211, "yalta_done") {
        w.set_flag("yalta_done");
        w.add_stat("ussr", 4);
        w.add_stat("usa", 3);
        w.toast("雅尔塔会议结束");
    }
    ON(213, "dresden_raid") {
        w.set_flag("dresden_raid");
        w.add_stat("dresden_level", 0.5);
        w.mind.day_stress += 12;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.05, 0, 1);
        w.toast("德累斯顿大轰炸");
        w.diary_add("德累斯顿。战争还剩三个月。");
    }
    ON(219, "iwo_jima") {
        w.set_flag("iwo_jima");
        w.add_stat("pacific_1944", 0.2);
        th(w, "far_east").strength += 0.1;
        w.toast("硫磺岛战役开始");
    }

    // ---------- 三月 ----------
    ON(304, "churchill_broadcast_1945") {
        w.set_flag("churchill_broadcast_1945");
        w.add_stat("ussr", -2);
        w.add_stat("press", 2);
        w.toast("首相广播：谈雅尔塔与波兰");
    }
    ON(307, "remagen") {
        w.set_flag("remagen");
        ctrl(w, "de_west", "USA");
        w.set_stat("remagen_bridge", 1.0);
        w.add_stat("rhineland_crossed", 0.3);
        w.mind.day_positive += 8;
        w.toast("雷马根：鲁登道夫桥被美军夺取");
    }
    ON(323, "plunder") {
        w.set_flag("plunder");
        w.set_stat("rhineland_crossed", 1.0);
        w.mind.day_positive += 10;
        w.add_stat("public", 3);
        w.toast("“掠夺”行动：蒙哥马利强渡莱茵河");
    }
    ON(328, "dresden_minute") {
        w.set_flag("dresden_minute");
        w.add_stat("dresden_level", -0.1);
        w.mind.sources.civilization = clampd(w.mind.sources.civilization + 0.03, 0, 1);
        w.toast("首相关于“摧毁城市”的备忘录");
    }

    // ---------- 四月 ----------
    ON(412, "roosevelt_dead") {
        w.set_flag("roosevelt_dead");
        w.mind.day_loss += 1.5;
        w.mind.day_stress += 10;
        w.add_stat("usa", -2);
        w.toast("罗斯福在沃姆斯普林斯去世");
        w.diary_add("罗斯福死了。");
    }
    ON(425, "torgau") {
        w.set_flag("torgau");
        ctrl(w, "de_central", "USA");
        w.set_stat("elbe_linkup", 1.0);
        w.mind.day_positive += 8;
        w.toast("图尔高会师：德国被一分为二");
    }
    ON(425, "san_francisco") {
        w.set_flag("san_francisco");
        w.add_stat("usa", 3);
        w.add_stat("public", 2);
        w.toast("旧金山联合国成立大会开幕");
    }
    ON(428, "mussolini_dead") {
        w.set_flag("mussolini_dead");
        w.mind.day_positive += 4;
        w.toast("墨索里尼被游击队处决");
    }
    ON(430, "hitler_dead") {
        w.set_flag("hitler_dead");
        w.mind.day_positive += 6;
        w.add_stat("public", 3);
        w.toast("希特勒在元首地堡自杀");
    }

    // ---------- 五月 ----------
    ON(504, "luneburg") {
        w.set_flag("luneburg");
        ctrl(w, "dk", "GBR");
        ctrl(w, "nl_west", "GBR");
        w.mind.day_positive += 6;
        w.toast("吕讷堡石楠地：蒙哥马利接受德国西北部投降");
    }
    ON(507, "reims_surrender") {
        w.set_flag("reims_surrender");
        WarSim::eastern_unit(w, "ger_east_7", "");
        WarSim::eastern_unit(w, "ger_east_1", "");
        WarSim::eastern_unit(w, "ger_east_13", "");
        w.mind.day_positive += 4;
        w.toast("兰斯：约德尔签署无条件投降书");
    }
    ON(508, "ve_day") {
        w.set_flag("ve_day");
        w.mind.day_positive += 16;
        w.mind.activation = clampd(w.mind.activation + 0.04, 0, 1);
        w.add_stat("national_will", 8);
        w.add_stat("public", 8);
        w.add_stat("commons", 4);
        th(w, "france").morale += 0.2;
        w.toast("欧洲胜利日");
        w.diary_add("德国战争结束了。");
    }
    ON(522, "unthinkable") {
        w.set_flag("unthinkable");
        w.mind.day_stress += 6;
        w.add_stat("ussr", -3);
        w.toast("“不可思议行动”：对苏作战预案");
    }
    // 05-23 的选择由 A12 场景写入（当天脚本先跑、场景后开，所以放到第二天结算）。
    // 数值、提示条、日记都由场景的选项负责，这里只补一个"确实辞职了"的标记。
    // （不能用 ON(524,"resign_day") 包一层 if(!flag) return：玩家不辞职时会把当天其余结算吞掉。）
    if (md == 524 && w.flag("churchill_out") && !w.flag("resign_day")) w.set_flag("resign_day");

    // ---------- 六月 ----------
    ON(604, "gestapo_broadcast") {
        w.set_flag("gestapo_broadcast");
        w.add_stat("election_support", -8);
        w.add_stat("public", -4);
        w.toast("竞选广播：“某种形式的盖世太保”");
    }

    // ---------- 七月 ----------
    ON(705, "polling_day") {
        w.set_flag("polling_day");
        w.toast("大选投票日");
    }
    ON(716, "trinity") {
        w.set_flag("trinity");
        w.set_stat("atomic_ready", 1.0);
        w.mind.day_stress += 6;
        w.toast("“三一”核试验成功");
    }
    ON(717, "potsdam") {
        w.set_flag("potsdam");
        w.add_stat("potsdam_terms", 10);
        w.toast("波茨坦会议开幕");
    }
    ON(727, "election_result") {
        // 07-26 大选结果公布：胜负由 A13 / A13b 场景写入（当天脚本先跑，所以放到第二天结算）
        w.set_flag("election_result");
        if (w.flag("election_won")) {   // 架空：保守党以微弱多数胜出
            w.set_stat("labour_seats", 359.0);
            w.mind.day_positive += 6;
            w.add_stat("political_capital", 4);
            w.toast("大选结果公布：保守党以微弱多数胜出");
            w.diary_add("我们多出十一个席位。");
        } else {
            w.set_stat("labour_seats", 393.0);
            w.mind.day_loss += 1.5;
            w.mind.day_stress += 10;
            w.add_stat("political_capital", -10);
            w.toast("大选结果公布：工党 393 席");
            w.diary_add("工党三百九十三席。");
        }
    }
    ON(802, "potsdam_done") {
        w.set_flag("potsdam_done");
        w.add_stat("potsdam_terms", 10);
        w.add_stat("ussr", 2);
        w.toast("波茨坦会议结束");
    }

    // ---------- 八月 ----------
    ON(806, "hiroshima") {
        w.set_flag("hiroshima");
        w.add_stat("atomic_used", 1);
        w.mind.day_stress += 12;
        w.mind.sources.civilization = clampd(w.mind.sources.civilization - 0.08, 0, 1);
        w.toast("广岛");
        w.diary_add("广岛。");
    }
    ON(808, "soviet_japan") {
        w.set_flag("soviet_japan");
        th(w, "far_east").strength += 0.2;
        w.toast("苏联对日宣战");
    }
    ON(809, "nagasaki") {
        w.set_flag("nagasaki");
        w.add_stat("atomic_used", 1);
        w.mind.day_stress += 8;
        w.toast("长崎");
    }
    ON(815, "vj_day") {
        w.set_flag("vj_day");
        w.set_stat("japan_surrender_progress", 0.9);
        w.mind.day_positive += 10;
        w.add_stat("public", 6);
        w.toast("日本宣布接受《波茨坦公告》");
    }

    // ---------- 九月 ----------
    ON(902, "missouri") {
        w.set_flag("missouri");
        w.set_stat("japan_surrender_progress", 1.0);
        w.mind.day_positive += 8;
        w.add_stat("national_will", 5);
        w.toast("东京湾：密苏里号受降仪式");
        w.diary_add("战争结束了。");
    }

    // ---------- 分支修正（每日） ----------
    if (yalta_b) w.add_stat("yalta_terms", 0.01);
    if (atomic_use) w.add_stat("atomic_used", 0.01);
    if (atomic_no) w.add_stat("atomic_ready", 0.01);
    if (prom) w.add_stat("postwar_vision_1945", 0.02);
    if (delay) w.add_stat("election_support", 0.01);
    if (iron) { w.add_stat("ussr", -0.02); w.add_stat("usa", 0.01); }
#undef ON
}

}  // namespace dh
