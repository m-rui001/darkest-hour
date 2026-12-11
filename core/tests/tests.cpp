// tests.cpp — 无头测试：JSON/日期/表达式、发作分类阈值、蒙特卡洛校准、战役、lint、存档
#include "mind.hpp"
#include "sim.hpp"

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <map>
#include <set>

using namespace dh;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) ++g_pass;                                                   \
        else { ++g_fail; std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, msg); } \
    } while (0)

static void test_core() {
    std::printf("[core]\n");
    Json j = Json::obj();
    j["a"] = 1; j["b"] = "你好，世界"; j["c"] = Json::arr(); j["c"].push(1.5); j["c"].push(true);
    std::string s = j.dump();
    auto p = Json::parse(s, nullptr);
    CHECK(p && (*p)["a"].num() == 1 && (*p)["b"].str() == "你好，世界" && (*p)["c"].items().size() == 2, "JSON roundtrip");
    auto p2 = Json::parse("{\"x\":1,/*c*/\"y\":[1,2,],//t\n\"z\":\"\\u4e2d\"}", nullptr);
    CHECK(p2 && (*p2)["z"].str() == "中" && (*p2)["y"].items().size() == 2, "JSONC + \\u");
    CHECK(parse_date("1940-05-10") == 130, "1940-05-10 = day 130");
    CHECK(date_str(130) == "1940-05-10", "date_str");
    CHECK(weekday_zh(130) == "星期五", "1940-05-10 是星期五");
    int y, m, d;
    from_days(parse_date("1945-08-15"), y, m, d);
    CHECK(y == 1945 && m == 8 && d == 15, "from_days");
}

static World make_world();

static void test_expr() {
    std::printf("[expr]\n");
    World w = make_world();
    double n = 0;
    bool b = false;
    CHECK(Narrative::eval_num(w, "1 + 2 * 3", n) && n == 7, "arith");
    CHECK(Narrative::eval_bool(w, "mind.valence > 0 && mind.activation < 1", b) && b, "paths");
    CHECK(Narrative::eval_bool(w, "!flag.x", b) && b, "flag false");
    w.set_flag("x");
    CHECK(Narrative::eval_bool(w, "flag.x && !flag.y", b) && b, "flag true");
    CHECK(Narrative::eval_bool(w, "date == \"1940-05-10\"", b) && b, "date");
    CHECK(Narrative::eval_num(w, "people.clementine.trust", n) && n == 72, "people path");
    std::string err;
    CHECK(!Narrative::apply_effect(w, "mind.nope += 1", &err), "unknown path rejected");
    CHECK(Narrative::apply_effect(w, "mind.stress += 8", &err), "effect ok");
    CHECK(w.mind.day_stress == 8, "stress accumulated");
    CHECK(Narrative::apply_effect(w, "headline.national_will -= 3", &err) && w.stat("national_will") == 59, "headline");
    CHECK(Narrative::apply_effect(w, "flag.halifax_peace = true", &err) && w.flag("halifax_peace"), "flag set");
    CHECK(Narrative::apply_effect(w, "diary.add \"测试。\"", &err) && w.diary_today.size() == 1, "diary.add");
}

static World make_world() {
    World w;
    w.init_defaults();
    w.load_people("content/data/people.json");
    return w;
}

static void test_classifier() {
    std::printf("[classifier]\n");
    auto run = [](double v, double a, int days) {
        World w = make_world();
        w.mind.ep.active = "none";
        for (int i = 0; i < days; ++i) {
            w.mind.valence = v; w.mind.activation = a;
            MindEngine::classify(w);
        }
        return w.mind.ep.label;
    };
    CHECK(run(0.7, 0.8, 6) != "mania", "躁狂 6 天未达阈值");
    CHECK(run(0.7, 0.8, 7) == "mania", "躁狂 7 天达标");
    CHECK(run(0.45, 0.65, 3) != "hypomania", "轻躁狂 3 天未达阈值");
    CHECK(run(0.45, 0.65, 4) == "hypomania", "轻躁狂 4 天达标");
    CHECK(run(-0.6, 0.3, 13) != "depression", "抑郁 13 天未达阈值");
    CHECK(run(-0.6, 0.3, 14) == "depression", "抑郁 2 周达标");
    CHECK(run(-0.6, 0.7, 7) == "mixed", "混合特征 7 天");
    CHECK(run(0.9, 0.9, 3) == "psychotic", "精神病性");
    CHECK(run(0.1, 0.5, 10) == "euthymia", "正常");
}

struct Stats {
    int mania = 0, hypo = 0, dep = 0, rapid = 0, psych = 0;
    double dep_days = 0, man_days = 0, kindling = 0;
};

static Stats monte_carlo(bool chaotic, int runs, int days) {
    Stats st;
    for (int r = 0; r < runs; ++r) {
        World w = make_world();
        w.rng.seed(1000 + r * 7919ULL + (chaotic ? 500000ULL : 0));
        std::string prev = "euthymia";
        int ep_kind = 0;   // 0 none, 1 man, 2 dep
        for (int d = 0; d < days; ++d) {
            DayInputs in;
            in.sleep_hours = chaotic ? (w.rng.chance(0.6) ? 3.0 : 5.0) : 6.5;
            in.sleep_quality = chaotic ? 0.6 : 0.8;
            in.stress = chaotic ? 28 + w.rng.uniform() * 20 : 11 + w.rng.uniform() * 8;
            in.loss = w.rng.chance(0.05) ? 1.0 : 0.0;
            in.positive = w.rng.chance(0.15) ? 6.0 : 0.0;
            in.routine_regularity = chaotic ? (w.rng.chance(0.5) ? 0.25 : 0.6) : 0.8;
            in.control = chaotic ? 0.35 : 0.6;
            in.support = chaotic ? 0.3 : 0.6;
            in.rest = chaotic ? 0.2 : 0.5;
            in.alcohol = chaotic ? 0.6 : 0.2;
            in.creative = chaotic ? 0.0 : 2.0;
            in.spring_summer = (d % 365) < 180;
            in.autumn_winter = !in.spring_summer;
            if (chaotic && w.rng.chance(0.12)) w.mind.meds.amphetamine = 0.5;
            int before = (int)w.mind.ep.onsets.size();
            MindEngine::step_day(w, in);
            if ((int)w.mind.ep.onsets.size() > before) {
                if (w.mind.ep.active == "mania") { ++st.mania; ep_kind = 1; }
                else if (w.mind.ep.active == "hypomania") { ++st.hypo; ep_kind = 1; }
                else { ++st.dep; ep_kind = 2; }
            }
            const std::string& l = w.mind.ep.label;
            if (l == "depression" || l == "mixed") st.dep_days += 1;
            if (l == "mania" || l == "hypomania") st.man_days += 1;
            if (l == "psychotic") ++st.psych;
            if (w.mind.ep.rapid) st.rapid = 1;
            (void)prev; (void)ep_kind;
        }
        st.kindling += w.mind.kindling;
    }
    st.kindling /= runs;
    st.dep_days /= runs; st.man_days /= runs;
    st.mania /= runs; st.hypo /= runs; st.dep /= runs;
    return st;
}

static void test_monte_carlo() {
    std::printf("[monte-carlo] 5 年 × 40 次\n");
    Stats hist = monte_carlo(false, 40, 1900);
    Stats chaos = monte_carlo(true, 40, 1900);
    std::printf("  历史政策: 躁狂 %.1f 轻躁狂 %.1f 抑郁 %.1f | 抑郁天数 %.0f 躁狂天数 %.0f | 敏化 %.2f\n",
                (double)hist.mania, (double)hist.hypo, (double)hist.dep, hist.dep_days, hist.man_days, hist.kindling);
    std::printf("  混乱政策: 躁狂 %.1f 轻躁狂 %.1f 抑郁 %.1f | 抑郁天数 %.0f 躁狂天数 %.0f | 敏化 %.2f\n",
                (double)chaos.mania, (double)chaos.hypo, (double)chaos.dep, chaos.dep_days, chaos.man_days, chaos.kindling);
    CHECK(hist.dep >= 1 && hist.dep <= 9, "历史政策抑郁发作 1–9 次/5 年");
    CHECK(hist.hypo + hist.mania >= 1, "历史政策至少一次轻躁狂/躁狂");
    CHECK(chaos.mania >= hist.mania, "混乱政策躁狂不少于历史政策");
    CHECK(chaos.kindling > hist.kindling, "混乱政策敏化更高");
}

static void test_campaign(const std::string& root) {
    std::printf("[campaign]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    CHECK(!sim.w.people.empty(), "人物已加载");
    CHECK(sim.w.war.regions.size() >= 20, "战略区已加载");
    int guard = 0;
    std::string err;
    while (sim.w.ending.empty() && guard++ < 60000) {   // 年度里程碑不再终局：整场战争要跑到 1945 年
        if (sim.nar.has_scene()) {
            while (sim.nar.next_page(sim.w)) {}
            if (sim.nar.active().options.empty()) { sim.nar.close(sim.w); continue; }
            std::string pick;
            for (auto& o : sim.nar.active().options)
                if (!o.locked) { pick = o.id; break; }
            if (pick.empty()) { sim.nar.close(sim.w); continue; }
            if (!sim.scene_choose(pick, &err)) { std::printf("  choose 失败: %s\n", err.c_str()); sim.nar.close(sim.w); }
            continue;
        }
        // 像真人一样批红盒子：先批呈文（资本低于 30 时只挑不花钱的），再点开待决场景
        for (size_t i = 0; i < sim.w.box.size();) {
            BoxItem& b = sim.w.box[i];
            if (b.read || b.options.empty()) { ++i; continue; }
            std::string pick = b.options[0].id;
            if (sim.w.stat("political_capital") < 30) {
                pick.clear();
                for (auto& o : b.options)
                    if (o.effects.find("political_capital -=") == std::string::npos) { pick = o.id; break; }
            }
            if (pick.empty() || !sim.decide_box(b.id, pick, &err)) { ++i; continue; }
        }
        for (size_t i = 0; i < sim.w.box.size(); ++i) {
            BoxItem& b = sim.w.box[i];
            if (b.read || !b.options.empty() || b.scene.empty()) continue;
            if (sim.open_box(b.id, &err) && sim.nar.has_scene()) break;
        }
        if (sim.w.phase == 0 && sim.w.day % 3 == 0) {
            const auto* atlantic = sim.w.war.deployed("atlantic");
            if (atlantic->escorts < WarSim::escort_need(sim.w) + 1)
                sim.redeploy("escorts", "home", "atlantic", 2, &err);
        }
        // 仍在执行的战区训令按冷却期限重申。
        if (sim.w.day % 10 == 0)
            for (auto& t : sim.w.war.theaters) {
                if (t.foreign || t.control <= 0.1) continue;
                WarSim::set_posture(sim.w, t.id, t.posture, &err);
            }
        sim.advance(nullptr);
    }
    std::printf("  结束于 %s 结局=%s 触发场景=%zu 日记=%zu\n", date_str(sim.w.day).c_str(), sim.w.ending.c_str(),
                sim.w.scene_fired_day.size(), sim.w.diary.size());
    CHECK(!sim.w.ending.empty(), "战役抵达结局");
    CHECK(sim.w.day >= parse_date("1940-12-30"), "战役跑到 1940 年底");
    CHECK(sim.w.flag("milestone_1940"), "1940 年度里程碑已记");
    CHECK(sim.w.flag("milestone_1941"), "1941 年度里程碑已记");
    CHECK(sim.w.scene_fired_day.count("1940-05-10-night") == 1, "开场场景已触发");

    // 存档往返（写临时目录，不碰玩家的 saves/）
    sim.save_dir = path_join(root, "core/build/test_saves");
    CHECK(sim.save("1", &err), "存档写入");
    double will = sim.w.stat("national_will");
    int day = sim.w.day;
    sim.w.set_stat("national_will", 1);
    CHECK(sim.load("1", &err), "存档读取");
    if (!(sim.w.day == day && std::fabs(sim.w.stat("national_will") - will) < 1e-3))
        std::printf("  存档: day %d vs %d, will %.3f vs %.3f\n", sim.w.day, day, sim.w.stat("national_will"), will);
    CHECK(sim.w.day == day && std::fabs(sim.w.stat("national_will") - will) < 1e-3, "存档往返一致");
}

static void test_lint(const std::string& root) {
    std::printf("[lint]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    auto l = sim.nar.lint(sim.w);
    std::printf("  场景 %zu，加载错误 %zu，lint 问题 %zu\n", sim.nar.scenes().size(), errs.size(), l.size());
    for (auto& e : errs) std::printf("  LOAD %s\n", e.c_str());
    for (auto& e : l) std::printf("  LINT %s\n", e.c_str());
    CHECK(sim.nar.scenes().size() >= 1, "至少一个场景");
    CHECK(errs.empty(), "加载零错误");
    CHECK(l.empty(), "lint 零问题");
}

static void test_cabinet(const std::string& root) {
    std::printf("[cabinet]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    // 合法性：席位覆盖 100、军人入阁 4、最大分歧 4 → 60 + 40 − 20 − 24 = 56
    double cov = 0, appr = 0;
    int excess = 0, spread = 0;
    double leg = sim.w.cabinet_legitimacy(&cov, &excess, &spread, &appr);
    std::printf("  合法性 %.1f（覆盖 %.0f%% 军人 %d 分歧 %d 好感 %.0f）\n", leg, cov, excess, spread, appr);
    CHECK(std::fabs(leg - 56.0) < 0.5, "开局合法性约 56（争议档）");
    CHECK(sim.w.legitimacy_tier() == 2, "开局处于争议档");
    CHECK(sim.w.cabinet.size() >= 15, "内阁职位已加载");
    CHECK(sim.w.cabinet_actions.size() >= 6, "阁员行动已加载");

    // 阁员行动：执行成功 → 扣资本、进冷却；冷却内再执行被拒
    double pc = sim.w.stat("political_capital");
    std::string err;
    CHECK(sim.cabinet_action("appease_labour", &err), "执行安抚工党");
    CHECK(sim.w.stat("political_capital") < pc, "行动消耗政权资本");
    CHECK(!sim.cabinet_action("appease_labour", &err), "冷却内不能重复执行");
    CHECK(!sim.cabinet_action("no_such_action", &err), "不存在的行动被拒");

    // 职位出缺 → 行动不可用
    for (auto& p : sim.w.cabinet)
        if (p.id == "labour") p.holder.clear();
    sim.w.cabinet_action_day.clear();
    CHECK(!sim.cabinet_action("appease_labour", &err), "职位出缺时行动被拒");

    // 合法性濒临瓦解 → 不能推国策
    for (auto& p : sim.w.cabinet)
        if (p.id != "pm") p.holder.clear();
    CHECK(sim.w.cabinet_legitimacy() < 25, "阁员全部出缺后合法性跌破 25");
    CHECK(sim.w.legitimacy_tier() == 0, "处于濒临瓦解档");
    CHECK(!sim.start_focus("war_cabinet_reform", &err) || sim.w.legitimacy_tier() != 0, "濒临瓦解时推不动国策");
}

// 衰减修正：一次性加减，按天线性回收，到期归零
static void test_modifiers(const std::string& root) {
    std::printf("[modifiers]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    World& w = sim.w;
    double base = w.stat("press");
    w.add_modifier("press", -10, 10, "新闻检查");
    CHECK(std::fabs(w.stat("press") - (base - 10)) < 0.01, "修正立刻全额生效");
    CHECK(std::fabs(w.modifier_sum("press") + 10) < 0.01, "modifier_sum 报告当前生效量");
    for (int i = 0; i < 5; i++) { w.day++; w.tick_modifiers(); }
    CHECK(std::fabs(w.stat("press") - (base - 5)) < 0.2, "五天后衰减到一半");
    for (int i = 0; i < 6; i++) { w.day++; w.tick_modifiers(); }
    CHECK(std::fabs(w.stat("press") - base) < 0.01, "到期后回到原值");
    CHECK(w.modifiers.empty(), "到期的修正被移除");
    // 同一来源覆盖：旧的撤回、新的生效
    w.add_modifier("press", -8, 20, "新闻检查");
    w.add_modifier("press", -4, 20, "新闻检查");
    CHECK(std::fabs(w.stat("press") - (base - 4)) < 0.01, "同来源的新修正覆盖旧的");
    // clear 立刻撤回
    w.clear_modifier("press", "新闻检查");
    CHECK(std::fabs(w.stat("press") - base) < 0.01, "clear 立刻撤回");
    // 存档往返
    w.add_modifier("public", 6, 30, "民防演练");
    double pub = w.stat("public");
    std::string err;
    CHECK(sim.save("2", &err), "存档");
    Sim sim2;
    sim2.save_dir = sim.save_dir;
    sim2.init(root, 19400510ULL, &errs);
    CHECK(sim2.load("2", &err), "读档");
    CHECK(sim2.w.modifiers.size() == 1, "读档后修正还在");
    CHECK(std::fabs(sim2.w.stat("public") - pub) < 0.01, "读档后数值一致");
    CHECK(sim2.w.modifiers[0].source == "民防演练", "来源文字保留");
}

// 战区准备度：防御整备时积累、进攻时消耗；准备不足不能下进攻训令；准备度进存档
static void test_readiness(const std::string& root) {
    std::printf("[readiness]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    World& w = sim.w;
    Theater* t = w.war.theater("middle_east");
    CHECK(t != nullptr, "中东战区存在");
    if (!t) return;
    CHECK(std::fabs(t->readiness - 0.5) < 1e-6, "初始准备度 0.5");

    // 防御 10 天：准备度上升
    double r0 = t->readiness;
    for (int i = 0; i < 40; ++i) WarSim::daily(w);   // 一天四个阶段，daily 每日跑一次
    CHECK(t->readiness > r0, "防御整备让准备度上升");

    // 准备不足时不能下进攻令
    t->readiness = 0.2;
    std::string err;
    CHECK(!WarSim::set_posture(w, "middle_east", "attack", &err), "准备不足时拒绝进攻训令");
    CHECK(!err.empty(), "拒绝时给出原因");
    CHECK(WarSim::set_posture(w, "middle_east", "defend", &err), "防御训令不受准备度限制");
    CHECK(!WarSim::set_posture(w, "middle_east", "counter", &err), "旧局部反击指令也要通过进攻门槛");

    // 过线之后可以进攻，且进攻消耗准备度
    t->readiness = 0.8;
    CHECK(WarSim::set_posture(w, "middle_east", "counter", &err) && t->posture == "attack", "准备充分且接敌时兼容旧进攻指令");
    double r1 = t->readiness;
    for (int i = 0; i < 20; ++i) WarSim::daily(w);
    CHECK(t->readiness < r1, "进攻消耗准备度");

    // 外国战区不能下训令
    CHECK(!WarSim::set_posture(w, "russia", "defend", &err), "外国战区不能下训令");

    // 训令的日常影响：防御整备让驻军恢复，进攻则磨损
    Unit* hu = nullptr;
    for (auto& u : w.war.units)
        if (u.active && u.owner == "GBR" && u.id == "home_1") { hu = &u; break; }
    CHECK(hu != nullptr, "找到本土第 1 师");
    if (hu) {
        hu->strength = 0.60;
        t->readiness = 0.9;
        WarSim::set_posture(w, "middle_east", "defend", &err);
        Theater* home = w.war.theater("home");
        if (home) home->posture = "defend";
        for (int i = 0; i < 10; ++i) WarSim::daily(w);
        CHECK(hu->strength > 0.60, "防御整备让驻军恢复");
        double before = hu->strength;
        w.war.units.push_back({"landing_test", "登陆敌军", "infantry", "GER", hu->region});
        hu = &*std::find_if(w.war.units.begin(), w.war.units.end(), [](const auto& unit) { return unit.id == "home_1"; });
        CHECK(WarSim::set_posture(w, "home", "attack", &err), "本土接敌后可以反攻");
        for (int i = 0; i < 10; ++i) WarSim::daily(w);
        CHECK(hu->strength < before, "进攻让驻军磨损");
        if (home) home->posture = "defend";
    }

    // 存档往返
    WarSim::set_posture(w, "middle_east", "attack", &err);
    sim.save_dir = path_join(root, "core/build/test_saves");
    double rr = t->readiness;
    CHECK(sim.save("3", &err), "存档");
    Sim sim2;
    sim2.save_dir = sim.save_dir;   // 不设的话 sim2 会去 saves/ 找，测试就成了"恰好有个旧文件"
    sim2.init(root, 19400510ULL, &errs);
    if (!sim2.load("3", &err)) std::printf("  读档失败: %s\n", err.c_str());
    CHECK(sim2.load("3", &err), "读档");
    Theater* t2 = sim2.w.war.theater("middle_east");
    CHECK(t2 && std::fabs(t2->readiness - rr) < 1e-6, "读档后准备度一致");
    CHECK(t2 && t2->posture == "attack", "读档后训令一致");
}

// 回响触发回归（不需要浏览器）：在进程内把场景 @when 里要求的 flag 置位，
// 然后像玩家一样推进若干天，看它会不会被日常场景池抽中。
// 这条测试替代了以前要开无头 Chromium 的 tools/_echo_trigger_test.mjs。
static void test_echo(const std::string& root) {
    std::printf("[echo]\n");
    Sim probe;
    std::vector<std::string> errs;
    probe.init(root, 19400510ULL, &errs);
    int total = 0, fired = 0, skipped = 0;
    std::vector<std::string> missed;
    Sim sim;   // 所有回响共用：场景文件只加载一次
    sim.init(root, 19400510ULL, &errs);
    const World baseline = sim.w;

    // 清掉开场场景的辅助函数
    auto clear_scene = [](Sim& sim) {
        for (int guard = 0; guard < 40 && sim.nar.has_scene(); ++guard) {
            const auto& sc = sim.nar.active();
            if (sc.step + 1 < (int)sc.pages.size()) sim.nar.next_page(sim.w);
            else if (!sc.options.empty()) {
                std::string pick;
                for (auto& o : sc.options)
                    if (!o.locked) { pick = o.id; break; }
                if (pick.empty()) { sim.nar.close(sim.w); break; }
                sim.nar.choose(sim.w, pick, nullptr);
            } else sim.nar.close(sim.w);
        }
    };

    for (const auto& d : probe.nar.scenes()) {
        if (d.id.compare(0, 5, "echo_") != 0) continue;
        // 只测"纯 flag + flagdays"（可带绝对日期窗口）条件的回响；带发作期条件的另算
        // 带发作期条件的（目前只有对克莱门汀的承诺那一场）：每一步都把发作状态按在窗口里
        const bool needEpisode = d.when.find("attack ==") != std::string::npos;
        if (d.when.find("mind.") != std::string::npos && !needEpisode) { ++skipped; continue; }
        // 绝对日期窗口（序章那几场）：把日期拨到窗口中间
        int dayLo = -1, dayHi = -1;
        {
            size_t p1 = d.when.find("day >=");
            if (p1 != std::string::npos) dayLo = std::atoi(d.when.c_str() + p1 + 6);
            size_t p2 = d.when.find("day <=");
            if (p2 != std::string::npos) dayHi = std::atoi(d.when.c_str() + p2 + 6);
        }

        // 解析 flag.X 与 flagdays.X >= N
        std::vector<std::string> flags;
        std::map<std::string, int> lower;
        for (size_t i = 0; i + 5 <= d.when.size(); ++i) {
            if (d.when.compare(i, 5, "flag.") != 0) continue;
            size_t j = i + 5;
            while (j < d.when.size() && (isalnum((unsigned char)d.when[j]) || d.when[j] == '_')) ++j;
            std::string name = d.when.substr(i + 5, j - i - 5);
            if (std::find(flags.begin(), flags.end(), name) == flags.end()) flags.push_back(name);
        }
        for (size_t i = 0; i + 9 <= d.when.size(); ++i) {
            if (d.when.compare(i, 9, "flagdays.") != 0) continue;
            size_t j = i + 9;
            while (j < d.when.size() && (isalnum((unsigned char)d.when[j]) || d.when[j] == '_')) ++j;
            std::string name = d.when.substr(i + 9, j - i - 9);
            // 往后找 ">= N"
            size_t k = d.when.find(">=", j);
            int lb = 0;
            if (k != std::string::npos && k < j + 12) lb = std::atoi(d.when.c_str() + k + 2);
            lower[name] = lb;
        }
        if (flags.empty()) { ++skipped; continue; }
        ++total;

        World& w = sim.w;
        clear_scene(sim);
        w = baseline;
        w.day = (dayLo >= 0 && dayHi > dayLo) ? (dayLo + dayHi) / 2 : 130;
        w.phase = 0; w.ending.clear(); w.paused = false;
        w.flags.clear(); w.flag_day.clear();
        w.scene_fired_day.clear(); w.daily_last_day.clear(); w.scene_fired_episode.clear();
        for (auto& f : flags) {
            w.set_flag(f, true);
            w.flag_day[f] = w.day - (lower.count(f) ? lower[f] : 0);   // 让 flagdays 直接落在窗口里
            w.flag_day[f] = w.day - (lower.count(f) ? lower[f] : 0);
        }
        // 条件可满足（不被冷却/已触发/发作期挡住）+ 场景真的能打开。
        // 不再等抽签：权重 420 的回响在几百场的池子里可能几十天都抽不到，那是概率，不是 bug。
        bool ok = false;
        for (int step = 0; step < 4 * 90 && !ok; ++step) {
            clear_scene(sim);
            if (needEpisode) { w.mind.ep.active = "depression"; w.mind.ep.days = 3; }
            // 这里只验"回响的条件能成立、场景打得开"，不验玩家能不能活到那一天：
            // 这个循环从不办公事，怠政会把资本耗光、触发不信任案。垫上资本、清掉结局，
            // 让日历照常往前走。
            w.set_stat("political_capital", 60);
            w.ending.clear();
            sim.advance(nullptr);
            if (sim.nar.has_scene() && sim.nar.active().id == d.id) { ok = true; break; }   // 抽到了
            clear_scene(sim);
            if (!sim.nar.daily_eligible(w, d.id)) continue;
            std::string e;
            if (sim.nar.open_scene(w, d.id, &e)) { ok = true; break; }
            if (e.find("已触发") != std::string::npos) { ok = true; break; }   // 前面已经自然触发过
        }
        if (ok) ++fired;
        else missed.push_back(d.id);
    }

    std::printf("  回响 %d 个，触发 %d 个，跳过（发作期/日期条件）%d 个\n", total, fired, skipped);
    for (auto& m : missed) std::printf("  未触发：%s\n", m.c_str());
    CHECK(missed.empty(), "所有纯 flag 条件的回响都能自然触发");
}

// 重开一局必须是一张白纸：上一局留下的情报余波、在办提案、国策进度、阁员交易、奇谋冷却、
// 红签、衰减修正都不能带进新的一局（init_defaults 漏清过一次，界面上表现为"新开局还挂着上一局的旗"）。
static void test_restart_is_clean(const std::string& root) {
    std::printf("[restart]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    World& w = sim.w;
    w.proposals.push_back(Proposal{"p_old", "production", "line=inf_eq;factories=5", "旧提案", "", "", 1, 1, 1, w.day, w.day + 5, "已受理"});
    w.cabinet_deals.push_back(CabinetDeal{"d_old", "bevin", "labour_budget", w.day, false, false});
    w.gambit_day["norway_raid"] = w.day;
    w.cabinet_action_day["appease_labour"] = w.day;
    w.focus_done["fight_on"] = true;
    w.focus_active = "war_production";
    w.focus_progress = 12;
    w.action_slips_left = 0;
    w.policy_enacted_day["sub_routine_bread"] = w.day;
    w.modifiers.push_back({"public", "旧修正", 3, w.day, w.day + 10, 0});
    w.intel.assessments.push_back(Assessment{});
    w.intel.marks.push_back(IntelMark{"home", "sealion", "旧的余波", true, w.day + 12});
    w.intel.double_agents = 5;
    w.intel.source("mi6")->trust = 0.9;
    w.intel.ultra_leak = 0.8;
    w.intel.correct_acted = 3;
    w.scene_count["daily_x"] = 2;
    w.pending_milestone = "slice_1940";

    sim.init(root, 19400510ULL, &errs);
    const World& n = sim.w;
    CHECK(n.proposals.empty() && n.cabinet_deals.empty() && n.gambit_day.empty() && n.cabinet_action_day.empty() &&
          n.focus_done.empty() && n.focus_active.empty() && n.focus_progress == 0 && n.action_slips_left == 2 &&
          n.policy_enacted_day.empty() && n.modifiers.empty() && n.scene_count.empty() && n.pending_milestone.empty(),
          "重开后：在办提案、交易、冷却、国策进度、红签、衰减修正、待播里程碑全部清零");
    CHECK(n.intel.assessments.empty() && n.intel.marks.empty() && n.intel.double_agents == 0 &&
          std::fabs(n.intel.source("mi6")->trust - 0.45) < 1e-9 && std::fabs(n.intel.ultra_leak - 0.1) < 1e-9 &&
          n.intel.correct_acted == 0 && n.intel.sources.size() == 6,
          "重开后：情报评估、余波、双面间谍、来源信任、泄露风险全部回到开局值");
}

// 结局可达性：13 个结局各自的触发条件都能真的把结局场景打开（不是"写在表里但永远触发不了"）。
static void test_endings(const std::string& root) {
    std::printf("[endings]\n");
    struct Case { const char* id; const char* zh; int kind; };
    // kind: 0 = 标记，1 = 数值，2 = 日期，3 = 战局计数
    const std::vector<Case> cases = {
        {"defeat", "深渊", 0}, {"resigned", "辞职", 0}, {"halifax_peace", "哈利法克斯的和平", 0},
        {"no_confidence", "弹劾", 1}, {"black_dog", "黑狗", 1}, {"death", "殉道者", 1},
        {"victory", "胜利者", 2}, {"election_defeat", "历史的丘吉尔", 2},
        {"starvation", "大西洋断供", 3},   // 引擎里存的是 ending_starvation（带前缀），场景 id 同名
    };
    int ok = 0;
    for (auto& c : cases) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        World& w = sim.w;
        // 清掉开场场景
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(w);
        w.ending.clear();
        if (c.kind == 0) {
            if (std::string(c.id) == "defeat") w.set_flag("uk_fallen", true);
            else if (std::string(c.id) == "resigned") w.set_flag("churchill_resigned", true);
            else w.set_flag("halifax_peace", true);
        } else if (c.kind == 1) {
            if (std::string(c.id) == "no_confidence") { w.set_stat("political_capital", 0); w.set_stat("capital_zero_days", 4); }
            else if (std::string(c.id) == "black_dog") {
                // 黑狗结局要求"精神病性发作"连续 14 天：先摆好标签和计数
                w.mind.ep.label = "psychotic";
                w.set_stat("psych_days", 13);
            } else w.body.health = 0.0;
        } else if (c.kind == 3) {
            w.war.atlantic_shortage_days = 60;   // 断供连续六十天
        } else {
            // 年度里程碑先记掉，否则跳到 1945 年会先被里程碑截住
            for (const char* f : {"milestone_1940", "milestone_1941", "milestone_1942", "milestone_1943"}) w.set_flag(f, true);
            if (std::string(c.id) == "victory") w.day = parse_date("1945-09-03");
            else { w.day = parse_date("1945-11-06"); w.set_flag("election_lost", true); }
        }
        sim.check_endings();
        // 大西洋断供在引擎里存成 ending_starvation（沿用的 id），场景 id 也是它
        const bool set = (w.ending == (c.kind == 3 ? "ending_starvation" : c.id));
        std::string err;
        // 走游戏里真正会走的那条路：推进时由 open_for_phase 打开结局场景
        const bool opened = sim.nar.open_for_phase(w) && sim.nar.active().id == (c.kind == 3 ? "ending_starvation" : std::string("ending_") + c.id);
        if (!opened) err = sim.nar.active().id.empty() ? "结局场景没有打开" : "打开的是 " + sim.nar.active().id;
        const bool hasText = opened && !sim.nar.active().pages.empty();
        if (set && opened && hasText) ++ok;
        else std::printf("  %s：结局标记=%d 场景打开=%d 有正文=%d %s\n", c.id, (int)set, (int)opened, (int)hasText, err.c_str());
    }
    std::printf("  引擎结局 %d/%d 可达\n", ok, (int)cases.size());
    CHECK(ok == (int)cases.size(), "所有引擎结局都能触发并打开结局场景");

    // 年度里程碑（切片结局）：五个都要能打开
    int slices = 0;
    for (const char* id : {"slice_survived", "slice_lost", "slice_1941", "slice_1942", "slice_1943"}) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
        std::string err;
        if (sim.nar.open_scene(sim.w, std::string("ending_") + id, &err) && !sim.nar.active().pages.empty()) ++slices;
        else std::printf("  %s 打开失败：%s\n", id, err.c_str());
    }
    std::printf("  年度切片结局 %d/5 可达\n", slices);
    CHECK(slices == 5, "五个年度切片结局都能打开");

    // 偏离主线的选项 → "再想想" → 回到主线：偏离的选项用 scene.open 打开一场 @loop 场景，
    // 这场戏只有"回主线"和"再来一遍"两条路，选"再来一遍"会当场重开同一场戏（措辞随次数变化）。
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        World& w = sim.w;
        // 清掉开场早晨那场，单独打开 5 月 10 日夜里那场
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(w);
        w.day = parse_date("1940-05-10");
        w.phase = 3;
        std::string err;
        CHECK(sim.nar.open_scene(w, "1940-05-10-night", &err), "5 月 10 日夜场可以打开");
        while (sim.nar.next_page(w)) {}
        CHECK(sim.scene_choose("defer_halifax", &err), "选「请国王改任哈利法克斯」");
        CHECK(sim.nar.active().id == "1940-05-10-night-second-thought", "偏离的选项当场打开「再想想」那场戏");
        CHECK(!w.flag("pm_appointed") && w.ending.empty(), "推辞一次：不结束游戏，也没有当成首相");
        // 整页正文（开头两段是固定的，变化的是中间按推辞次数换的那一段）
        auto page_text = [&]() {
            std::string t;
            for (auto& b : sim.nar.active().pages[0].blocks) t += b.text;
            return t;
        };
        const auto first_text = page_text();
        CHECK(first_text.find("第一个回话") != std::string::npos, "第一次推辞：正文说的是哈利法克斯回绝");
        for (int round = 0; round < 3; ++round) {
            while (sim.nar.next_page(w)) {}
            CHECK(sim.scene_choose("insist", &err), "选「让贤」");
            CHECK(sim.nar.active().id == "1940-05-10-night-second-thought", "「让贤」当场重开同一场戏");
            CHECK(!w.flag("pm_appointed") && w.ending.empty(), "一直让贤：不结束游戏，也没有当成首相");
        }
        const auto fourth_text = page_text();
        CHECK(fourth_text != first_text && fourth_text.find("侍从官直接打来") != std::string::npos, "每次重开措辞不同：第四次是侍从官来电");
        CHECK(std::fabs(w.stat("pm_refusals") - 4.0) < 1e-9, "推辞次数累计到 4");
        while (sim.nar.next_page(w)) {}
        CHECK(sim.scene_choose("accept_after_all", &err), "选「接下任命」");
        CHECK(!sim.nar.has_scene() && w.flag("pm_appointed") && w.ending.empty(), "接下任命：戏演完，游戏继续");
    }
}

// 战区方针决定战役推进快慢：阿拉曼的胜利日期随方针变化（防御 = 史实节奏，进攻提前，撤退拖后）
// 压力测试：首相不能为所欲为，不作为要付代价。
// 这些是"游戏性"的回归门禁——如果哪天又能"想生产就生产""不批红盒子也通关"，这里会红。
static void test_pressure(const std::string& root) {
    std::printf("[pressure]\n");
    // 1) 工厂总数是硬上限：不能凭空变出工厂
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
        int total = sim.w.war.factories_total;
        int assigned = 0;
        for (auto& p : sim.w.war.production) assigned += p.factories;
        CHECK(assigned <= total, "开局分配不超过工厂总数");
        std::string err;
        // 直接调 set_production：会被总数卡住
        WarSim::set_production(sim.w, "fighter", 40);
        int after = 0;
        for (auto& p : sim.w.war.production) after += p.factories;
        CHECK(after <= total, "超配被工厂总数卡住");
        // 走提案：超配直接被拒
        CHECK(!sim.propose("production", "line=fighter;factories=40", 0, &err), "超配的转产提案被拒");
        CHECK(!err.empty(), "被拒时给出理由");
    }
    // 2) 转产有效率损耗
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
        // 先从民用品线腾出两座（工厂总数是固定的），再转给战斗机
        WarSim::set_production(sim.w, "civilian", 4);
        double before = 0;
        for (auto& p : sim.w.war.production) if (p.id == "fighter") before = p.efficiency;
        WarSim::set_production(sim.w, "fighter", 8);
        double after = 0;
        for (auto& p : sim.w.war.production) if (p.id == "fighter") after = p.efficiency;
        CHECK(after < before, "转产会掉效率");
        CHECK(std::fabs(sim.w.war.civilian_share - 4.0 / sim.w.war.factories_total) < 0.01, "民用品占比随之下降");
    }
    // 3) 提案：推动力不够会被驳回，资本只退一半
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
        std::string err;
        sim.w.set_stat("political_capital", 60);
        // 把阻力抬到极高：主管阁员尊重清零、反对派拉满
        for (auto& c : sim.w.cabinet)
            if (c.id == "labour_service") {
                Person* p = sim.w.person(c.holder);
                if (p) { p->respect = 0; p->trust = 0; }
            }
        sim.w.set_stat("opposition_threat", 100);
        // 先腾出工厂，否则提案会在校验阶段就被拒（那不是"被驳回"）
        WarSim::set_production(sim.w, "civilian", 2);
        double pc = sim.w.stat("political_capital");
        bool ok = sim.propose("production", "line=fighter;factories=9", 0, &err);
        CHECK(!ok, "阻力远大于推动力时提案被驳回");
        double cost = sim.proposal_cost("production", "line=fighter;factories=9");
        CHECK(std::fabs((pc - sim.w.stat("political_capital")) - cost / 2.0) < 0.01, "被驳回只退一半资本");
        CHECK(sim.w.proposals.size() == 1 && !sim.w.proposals[0].note.empty(), "被驳回的提案留下理由");
        // 加码到够：能受理
        Json pv = sim.proposal_preview("production", "line=fighter;factories=9", 40);
        CHECK(pv["accepted"].boolean(), "加码到推动力够时显示可受理");
    }
    // 4) 时间预算：小时用完就不能再批示
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
        sim.w.hours_left = 1;
        std::string err;
        CHECK(sim.spend_hours(1, &err), "有小时时可以花");
        CHECK(!sim.spend_hours(1, &err), "小时用完被拒");
        CHECK(err.find("没有时间") != std::string::npos, "被拒时说明是时间不够");
    }
    // 5) 作息决定办公时间：夜里工作换小时，睡觉就没小时
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        int night_work = sim.phase_work_hours(2);
        std::vector<ScheduleBlock> early = {
            {8, 9, "bath"}, {9, 10, "box"}, {10, 11, "cos"}, {11, 13, "cabinet"}, {13, 14, "lunch"},
            {14, 15, "nap"}, {15, 18, "work"}, {18, 19, "garden"}, {19, 20, "dinner"},
            {20, 22, "work"}, {22, 23, "reading"}, {23, 7, "sleep"},
        };
        sim.set_schedule(early);
        int night_sleep = sim.phase_work_hours(2);
        CHECK(night_work > night_sleep, "把夜晚让给睡眠会少掉办公时间");
        CHECK(sim.phase_work_hours(3) == 0, "夜里睡觉没有办公时间");
    }
    // 6) 不批红盒子会被推翻（不作为的代价）
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        int guard = 0;
        while (sim.w.ending.empty() && guard++ < 20000) {
            if (sim.nar.has_scene()) {
                while (sim.nar.next_page(sim.w)) {}
                const auto& opts = sim.nar.active().options;
                std::string pick;
                for (auto& o : opts) if (!o.locked) { pick = o.id; break; }
                if (pick.empty()) { sim.nar.close(sim.w); continue; }
                std::string err;
                if (!sim.scene_choose(pick, &err)) sim.nar.close(sim.w);
                continue;
            }
            sim.advance(nullptr);   // 只推进，从不批呈文
        }
        std::printf("  被动玩家：结束于 %s，结局 %s，逾期呈文 %d\n", date_str(sim.w.day).c_str(), sim.w.ending.c_str(), sim.w.sub_expired);
        CHECK(sim.w.sub_expired > 20, "被动玩家确实有大量呈文逾期");
        CHECK(!sim.w.ending.empty() && sim.w.ending != "victory" && sim.w.ending != "election_defeat", "被动玩家拿不到好结局");
    }
    // 7) 日常片段不重复：同一场戏不会演第二遍
    {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        int guard = 0;
        std::map<std::string, int> seen;
        while (sim.w.ending.empty() && guard++ < 8000) {
            if (sim.nar.has_scene()) {
                std::string id = sim.nar.active().id;
                if (id.compare(0, 6, "daily_") == 0) seen[id]++;
                while (sim.nar.next_page(sim.w)) {}
                const auto& opts = sim.nar.active().options;
                std::string pick;
                for (auto& o : opts) if (!o.locked) { pick = o.id; break; }
                if (pick.empty()) { sim.nar.close(sim.w); continue; }
                std::string err;
                if (!sim.scene_choose(pick, &err)) sim.nar.close(sim.w);
                continue;
            }
            sim.advance(nullptr);
        }
        int rep = 0;
        for (auto& kv : seen) if (kv.second > 1) rep += kv.second - 1;
        std::printf("  日常片段 %zu 种，重复演出 %d 次\n", seen.size(), rep);
        CHECK(rep == 0, "日常片段不重复演出");
    }
}

// 情报：断言可能是假的；采信假的要吃亏；核实要花小时；Ultra 会泄露。
static void test_intel(const std::string& root) {
    std::printf("[intel]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    std::string err;
    // 1) 来源初始化
    CHECK(sim.w.intel.sources.size() >= 5, "情报来源已加载");
    CHECK(sim.w.intel.source("ultra") != nullptr, "有 Ultra 这个来源");
    // 2) 跑一段日子：会生成评估，而且真假混杂
    // 评估一旦处理完（或过期）满 12 天就会从面板归档，所以不能靠"当前列表里有几份"来数：
    // 用生成序号 intel.seq 计数，并在评估还在架上时把它的真假记下来。
    int guard = 0;
    std::map<std::string, bool> seen_asm;
    size_t peak = 0;
    while (guard++ < 6000 && sim.w.intel.seq < 16 && sim.w.ending.empty()) {
        for (auto& a : sim.w.intel.assessments) seen_asm.emplace(a.id, a.truth);
        peak = std::max(peak, sim.w.intel.assessments.size());
        if (sim.nar.has_scene()) {
            while (sim.nar.next_page(sim.w)) {}
            const auto& opts = sim.nar.active().options;
            std::string pick;
            for (auto& o : opts) if (!o.locked) { pick = o.id; break; }
            if (pick.empty()) { sim.nar.close(sim.w); continue; }
            if (!sim.scene_choose(pick, &err)) sim.nar.close(sim.w);
            continue;
        }
        // 批掉呈文，别被推翻（这里只测情报）
        for (size_t i = 0; i < sim.w.box.size();) {
            BoxItem& b = sim.w.box[i];
            if (b.read || b.options.empty()) { ++i; continue; }
            std::string pick = b.options[0].id;
            for (auto& o : b.options)
                if (o.effects.find("political_capital -=") == std::string::npos) { pick = o.id; break; }
            if (!sim.decide_box(b.id, pick, &err)) ++i;
        }
        sim.advance(nullptr);
    }
    int n = sim.w.intel.seq;
    int t = 0, f = 0;
    for (auto& kv : seen_asm) (kv.second ? t : f)++;
    std::printf("  生成评估 %d 份：真 %d，假 %d；同时在架最多 %zu 份，现存 %zu 份；结束于 %s 结局=%s\n",
                n, t, f, peak, sim.w.intel.assessments.size(), date_str(sim.w.day).c_str(), sim.w.ending.c_str());
    CHECK(n >= 16 && !seen_asm.empty(), "会生成情报评估");
    CHECK(t >= 1 && f >= 1, "情报真假混杂：不能全信");
    CHECK(sim.w.intel.assessments.size() < (size_t)n, "处理完的评估会归档，不在面板里堆着");
    // 3) 采信假情报要吃亏：构造一份必假的评估
    {
        Assessment a;
        a.id = "asm_test_false";
        a.topic = "sealion";
        a.question = "测试：德国会不会渡海？";
        a.claim = "德国正在集结船队，渡海在即。";
        a.source = "mi6";
        a.source_name = "军情六处";
        a.confidence = 0.8;
        a.day = sim.w.day;
        a.expires = sim.w.day + 5;
        a.truth = false;
        a.state = "pending";
        a.if_true = "stat.political_capital += 5";
        a.if_false = "stat.political_capital -= 4\nwar.theater.home.morale -= 0.05";
        sim.w.intel.assessments.push_back(a);
        sim.w.hours_left = 5;
        sim.w.set_stat("political_capital", 50);   // 被动玩家跑到这里资本已经见底，先垫上才能看出"下降"
        double pc = sim.w.stat("political_capital");
        double mor = sim.w.war.theater("home")->morale;
        CHECK(sim.intel_decide("asm_test_false", "act", &err), "可以采信");
        CHECK(sim.w.stat("political_capital") < pc, "采信假情报：政权资本下降");
        CHECK(sim.w.war.theater("home")->morale < mor, "采信假情报：战区士气下降");
        CHECK(sim.w.intel.wrong_acted == 1, "记一次采信错误");
        CHECK(!sim.intel_decide("asm_test_false", "act", &err), "同一份不能采信两次");
        // 采信错了会在那个战区留下一段余波：地图上看得见，之后几天继续还账
        const IntelMark* mark = nullptr;
        for (auto& m : sim.w.intel.marks) if (m.topic == "sealion") mark = &m;
        CHECK(mark && mark->theater == "home" && !mark->good && mark->until > sim.w.day, "假情报在本土战区留下一段亏空");
        const Json intel = sim.snapshot()["intel"];
        bool shown = false;
        for (auto& m : intel["marks"].items())
            if (m["theater_id"].str() == "home" && m["theater_name"].str() == "本土" && !m["good"].boolean() && m["days_left"].i() > 0) shown = true;
        CHECK(shown, "快照把余波挂到战区上（战区名、方向、剩余天数）");
        sim.w.intel.assessments.clear();
        const double morale_before = sim.w.war.theater("home")->morale;
        sim.intel_daily();
        CHECK(sim.w.war.theater("home")->morale < morale_before, "亏空没补上之前，那个战区的士气每天继续掉");
        // 情报只给档位，不给精确数字
        const Json src = intel["sources"].items().front();
        CHECK(!src.has("reliability") && src.has("reliability_band") && src.has("trust_band") && src.has("funding_steps") &&
              !intel.has("ultra_leak") && intel.has("ultra_leak_band") && !intel.has("soe_funding") && intel.has("soe_steps") &&
              !intel.has("hubris") && !intel.has("hubris_bias"), "情报快照只给档位与档数，不给精确数值");
    }
    // 4) 核实要花小时与资本；核实之后还能采信
    {
        Assessment a;
        a.id = "asm_test_verify";
        a.topic = "barbarossa";
        a.question = "测试：德国会不会打苏联？";
        a.claim = "德军主力正在东调。";
        a.source = "ultra";
        a.source_name = "布莱切利园";
        a.confidence = 0.9;
        a.day = sim.w.day;
        a.expires = sim.w.day + 5;
        a.truth = true;
        a.state = "pending";
        a.if_true = "stat.political_capital += 3\nwar.theater.home.readiness += 0.04\ndiary.add \"按情报加强了本土。\"";
        a.if_false = "stat.political_capital -= 3";
        sim.w.intel.assessments.push_back(a);
        sim.w.hours_left = 1;
        sim.w.phase = 1;   // 核实只能在晨间与白天
        CHECK(!sim.intel_decide("asm_test_verify", "verify", &err), "小时不够时不能核实");
        sim.w.phase = 3;
        CHECK(!sim.intel_decide("asm_test_verify", "verify", &err) && err.find("现在不是时候") != std::string::npos && sim.w.hours_left == 1,
              "深夜不能核实：被挡回且不扣时间");
        sim.w.phase = 1;
        sim.w.hours_left = 5;
        sim.w.set_stat("political_capital", 20);
        CHECK(sim.intel_decide("asm_test_verify", "verify", &err), "小时够时可以核实");
        CHECK(sim.w.hours_left == 3, "核实花掉 2 小时");
        CHECK(sim.w.intel.find("asm_test_verify")->state == "verified", "核实后状态是已核实");
        CHECK(!sim.w.intel.find("asm_test_verify")->verdict.empty(), "核实后给出一句结论");
        double pc = sim.w.stat("political_capital");
        CHECK(sim.intel_decide("asm_test_verify", "act", &err), "核实之后还可以采信");
        CHECK(sim.w.stat("political_capital") > pc, "采信真情报有好处");
        bool good_mark = false;
        for (auto& m : sim.w.intel.marks)
            if (m.topic == "barbarossa" && m.good && m.theater == "home" && m.note == "按情报加强了本土。") good_mark = true;
        CHECK(good_mark, "采信对了：本土战区留下一段余利");
    }
    // 5) Ultra 泄露到顶会失效
    {
        sim.w.intel.ultra_leak = 0.99;
        sim.w.intel.ultra_down_days = 0;
        sim.w.intel.ultra_enabled = true;
        sim.w.intel.topic_asked.clear();
        sim.w.intel.topic_truth.clear();
        for (auto& a : sim.w.intel.assessments) a.state = "acted";   // 清掉待判件，让生成器能跑
        sim.w.day = parse_date("1940-06-15");
        sim.w.intel.last_gen_day = -10;
        sim.intel_daily();
        CHECK(sim.w.intel.ultra_down_days > 0, "Ultra 泄露到顶会失效一段时间");
        std::string e2;
        CHECK(!sim.intel_set_ultra(true, &e2), "失效期间不能启用 Ultra");
    }
    // 6) 揭晓日：到了历史上见分晓的那天，日记会写"你当时信对了没有"
    {
        sim.w.day = parse_date("1940-11-30");
        sim.w.set_flag("intel_settled_sealion", false);
        sim.intel_daily();
        CHECK(sim.w.flag("intel_settled_sealion"), "到揭晓日会结算这个主题");
        bool found = false;
        for (auto& d : sim.w.diary_today)
            if (d.find("海狮行动没有发生") != std::string::npos) found = true;
        CHECK(found, "日记里写下历史结局");
        // 采信对了的那份应当被点名
        sim.w.diary_today.clear();
        sim.w.set_flag("intel_settled_sealion", false);
        sim.w.intel.assessments.push_back(Assessment{});
        Assessment& a = sim.w.intel.assessments.back();
        a.id = "asm_settle"; a.topic = "sealion"; a.truth = true; a.state = "acted";
        a.day = sim.w.day - 5; a.expires = sim.w.day - 1;
        sim.intel_daily();
        bool praised = false;
        for (auto& d : sim.w.diary_today)
            if (d.find("你当时采信的那份情报是对的") != std::string::npos) praised = true;
        CHECK(praised, "采信对了会被点名");
    }
    // 7) 双面间谍封顶
    {
        sim.w.intel.double_agents = 12;
        sim.w.intel.spies_caught = 20;
        sim.w.intel.spies_executed = 0;
        sim.w.intel.spies_held = 0;
        sim.w.hours_left = 5;
        sim.w.phase = 1;
        sim.w.set_stat("political_capital", 50);
        CHECK(!sim.intel_spy("turn", &err), "双面间谍到 12 个就策反不动了");
    }
}

// 战局停摆：努力度长期过低 → 前线被推回来 → 120 天战败。
static void test_war_stall(const std::string& root) {
    std::printf("[stall]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    World& w = sim.w;
    // 把家底砸掉：吨位见底、制空权丢光、产线没库存、战区没准备
    auto ruin = [&]() {
        w.war.tonnage = 8.0;
        w.war.air_superiority = 0.1;
        for (auto& p : w.war.production) p.stock = 0;
        for (auto& t : w.war.theaters)
            if (!t.foreign) { t.readiness = 0.1; t.posture = "attack"; }
    };
    ruin();
    double mor0 = w.war.theater("home")->morale;
    for (int i = 0; i < 3; ++i) { ruin(); WarSim::daily(w); }
    std::printf("  努力度 %.2f，停摆 %d 天\n", w.war.effort, w.war.stall_days);
    CHECK(w.war.effort < 0.32, "家底砸掉后努力度很低");
    CHECK(w.war.stall_days >= 1, "开始累计停摆天数");
    for (int i = 0; i < 32; ++i) { ruin(); WarSim::daily(w); }
    std::printf("  继续停摆：%d 天，本土士气 %.2f → %.2f\n", w.war.stall_days, mor0, w.war.theater("home")->morale);
    CHECK(w.war.stall_days >= 30, "停摆天数在累加");
    CHECK(w.war.theater("home")->morale < mor0, "停摆会打击战区士气");
    // 恢复到健康水平：停摆天数应当回落
    auto heal = [&]() {
        w.war.tonnage = 30.0;
        w.war.air_superiority = 0.8;
        for (auto& p : w.war.production) p.stock = std::max(p.stock, p.need);
        for (auto& t : w.war.theaters)
            if (!t.foreign) { t.readiness = 0.8; t.posture = "defend"; }
    };
    for (int i = 0; i < 6; ++i) { heal(); WarSim::daily(w); }
    std::printf("  恢复后：努力度 %.2f，停摆 %d 天\n", w.war.effort, w.war.stall_days);
    CHECK(w.war.effort > 0.6, "恢复后努力度回升");
    CHECK(w.war.stall_days < 30, "停摆天数回落（但比恶化慢）");
    // 连续 120 天 → 战败
    w.war.stall_days = 119;
    ruin();
    WarSim::daily(w);
    CHECK(w.war.stall_days >= 120, "停摆到 120 天");
    sim.check_endings();
    CHECK(w.ending == "defeat", "停摆四个月：战败");
}

// 1945 竞选：玩家可以花时间与资本竞选；胜选线 62 真的能打上去。
static void test_election_1945(const std::string& root) {
    std::printf("[campaign]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    World& w = sim.w;
    std::string err;
    CHECK(!sim.campaign_active(), "1940 年不是竞选期");
    CHECK(!sim.campaign_action("tour", &err), "非竞选期不能竞选");
    w.day = parse_date("1945-05-20");
    CHECK(sim.campaign_active(), "1945-05-20 是竞选期");
    // 执政记录好 → 目标高
    w.set_stat("public", 80); w.set_stat("commons", 65); w.set_stat("press", 60);
    w.set_stat("postwar_vision", 90); w.set_stat("national_will", 70);
    double good = sim.campaign_target();
    w.set_stat("public", 45); w.set_stat("commons", 45); w.set_stat("press", 40);
    w.set_stat("postwar_vision", 20); w.set_stat("national_will", 45);
    double bad = sim.campaign_target();
    std::printf("  执政记录好 → 目标 %.1f；记录差 → 目标 %.1f\n", good, bad);
    CHECK(good > bad + 10, "执政记录决定竞选的基本盘");
    // 恢复好的记录，开始竞选
    w.set_stat("public", 80); w.set_stat("commons", 65); w.set_stat("press", 60);
    w.set_stat("postwar_vision", 90); w.set_stat("national_will", 70);
    w.set_stat("election_support", 50);
    w.hours_left = 5;
    w.set_stat("political_capital", 30);
    w.phase = 1;   // 走访选区只能在白天
    double before = w.stat("election_support");
    CHECK(sim.campaign_action("tour", &err), "走访选区");
    CHECK(w.hours_left == 2, "走访花 3 小时");
    CHECK(w.stat("political_capital") < 30, "走访花资本");
    CHECK(w.stat("election_support") > before, "走访涨竞选资本");
    CHECK(!sim.campaign_action("broadcast", &err), "一天只能跑一场");
    // 越接近 72 越难涨
    w.set_stat("campaign_acted_today", 0);
    w.hours_left = 5;
    w.set_stat("election_support", 70);
    double b2 = w.stat("election_support");
    sim.campaign_action("tour", &err);
    double gain_high = w.stat("election_support") - b2;
    w.set_stat("campaign_acted_today", 0);
    w.hours_left = 5;
    w.set_stat("election_support", 50);
    double b3 = w.stat("election_support");
    sim.campaign_action("tour", &err);
    double gain_low = w.stat("election_support") - b3;
    std::printf("  50 分时一次走访 +%.2f，70 分时 +%.2f\n", gain_low, gain_high);
    CHECK(gain_low > gain_high, "越接近上限越难涨");
    // 每天向"按记录应当拿到"靠拢
    w.set_stat("election_support", 40);
    double t0 = w.stat("election_support");
    sim.campaign_daily();
    CHECK(w.stat("election_support") > t0, "竞选期每天向执政记录靠拢");
    // 整个竞选期几乎天天在跑，才应当能过线（记录好的前提下）：
    // 竞选成果会被"按记录应当拿到多少"每天拉回 6%，所以临门一脚不够，要靠持续投入
    w.set_stat("election_support", 50);
    for (int i = 0; i < 80; ++i) {
        w.hours_left = 5;
        w.set_stat("political_capital", 30);
        w.set_stat("campaign_acted_today", 0);
        w.phase = i % 2 ? 1 : 2;   // 走访在白天，广播在傍晚
        sim.campaign_action(i % 2 ? "tour" : "broadcast", &err);
        sim.campaign_daily();
    }
    std::printf("  记录好 + 每天竞选 80 天 → %.1f（胜选线 62）\n", w.stat("election_support"));
    CHECK(w.stat("election_support") >= 62, "记录好又肯跑：能过胜选线");
}

// 战败的成色与诺曼底推进：都受玩家的杠杆影响。
static void test_loss_scale(const std::string& root) {
    std::printf("[loss]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    World& w = sim.w;
    // 努力度低 → 同样的败仗亏得多
    w.war.tonnage = 12.0; w.war.air_superiority = 0.1;
    for (auto& p : w.war.production) p.stock = 0;
    for (auto& t : w.war.theaters) if (!t.foreign) t.readiness = 0.1;
    double poor = WarSim::loss_scale(w);
    w.war.tonnage = 30.0; w.war.air_superiority = 0.9;
    for (auto& p : w.war.production) p.stock = p.need;
    for (auto& t : w.war.theaters) if (!t.foreign) t.readiness = 0.9;
    double rich = WarSim::loss_scale(w);
    std::printf("  战败成色：补给差 ×%.2f，补给好 ×%.2f\n", poor, rich);
    CHECK(poor > 1.0 && rich < 1.0, "努力度决定败仗亏多少");
    CHECK(poor > rich + 0.3, "差距要明显");
    // 诺曼底推进速度随法国战区方针变化
    auto overlord_day = [&](const char* posture) {
        World& ww = sim.w;
        ww.day = parse_date("1944-06-06");
        ww.set_flag("overlord_landed", true);
        ww.set_stat("overlord_progress", 0.2);
        std::string err;
        WarSim::set_posture(ww, "france", posture, &err);
        for (int i = 0; i < 30; ++i) { ww.day++; campaign_1944(ww); }
        return ww.stat("overlord_progress");
    };
    double def = overlord_day("defend"), att = overlord_day("attack");
    std::printf("  诺曼底 30 天推进：防御 %.2f，进攻 %.2f\n", def, att);
    CHECK(att > def, "进攻方针下诺曼底推进更快");
}

// 情报留痕 → 剧本场景：玩家当时怎么处置情报，会写进后来的历史场景里。
static void test_intel_scene_crossref(const std::string& root) {
    std::printf("[intel-scene]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    for (int g = 0; g < 40 && sim.nar.has_scene(); ++g) sim.nar.close(sim.w);
    World& w = sim.w;
    const SceneDef* d = sim.nar.def("1941-06-22-barbarossa");
    CHECK(d != nullptr, "巴巴罗萨场景存在");
    if (!d) return;
    auto text_has = [&](const char* needle) {
        std::vector<std::string> out;
        filter_conditional_lines(w, d->lines, out);
        for (auto& l : out) if (l.find(needle) != std::string::npos) return true;
        return false;
    };
    CHECK(!text_has("你采信了它"), "没留痕时不出现");
    w.set_flag("intel_true_barbarossa");
    CHECK(text_has("你采信了它，把地中海方向的兵力压住没动"), "采信对了：出现对应的段落");
    CHECK(!text_has("那份情报是错的"), "不会同时出现两种");
    w.set_flag("intel_true_barbarossa", false);
    w.set_flag("intel_false_barbarossa");
    CHECK(text_has("那份情报是错的"), "采信错了：出现对应的段落");
    w.set_flag("intel_false_barbarossa", false);
    w.set_flag("intel_missed_barbarossa");
    CHECK(text_has("在盒子里过期了"), "错失：出现对应的段落");
    // 决策时就会留痕（不依赖揭晓日）
    w.set_flag("intel_missed_barbarossa", false);
    Assessment a;
    a.id = "asm_x"; a.topic = "barbarossa"; a.truth = true; a.state = "pending";
    a.day = w.day; a.expires = w.day + 6; a.source = "ultra";
    w.intel.assessments.push_back(a);
    w.hours_left = 5;
    std::string err;
    CHECK(sim.intel_decide("asm_x", "act", &err), "采信一份评估");
    CHECK(w.flag("intel_true_barbarossa"), "采信对了会留痕");
    CHECK(!w.flag("intel_false_barbarossa"), "不会同时标成错的");
}

static void test_offensive_tempo(const std::string& root) {
    std::printf("[tempo]\n");
    auto won_day = [&](const char* posture, double effort = -1) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        World& w = sim.w;
        w.day = parse_date("1942-10-22");
        w.set_flag("lightfoot", true);
        w.set_stat("alamein_progress", 0.3);   // 场景里"放手让蒙哥马利打"给的加成
        std::string err;
        WarSim::set_posture(w, "middle_east", posture, &err);
        // 指定努力度：把补给/制空/库存/准备度摆成那个样子
        if (effort >= 0) {
            double ton = clampd(effort, 0, 1);   // 直接用吨位这一项近似
            w.war.tonnage = 12.0 + 14.0 * ton;
            w.war.air_superiority = ton;
            for (auto& p : w.war.production) p.stock = p.need * (ton > 0.5 ? 1.0 : 0.2);
            for (auto& t : w.war.theaters) if (!t.foreign) t.readiness = ton;
        }
        for (int i = 0; i < 70; ++i) {
            w.day++;
            campaign_1942(w);
            if (w.flag("el_alamein_won")) return w.day;
        }
        return -1;
    };
    int def = won_day("defend"), att = won_day("attack"), ret = won_day("retreat");
    std::printf("  阿拉曼胜利：防御 %s，进攻 %s，撤退 %s\n",
                def > 0 ? date_str(def).c_str() : "未触发",
                att > 0 ? date_str(att).c_str() : "未触发",
                ret > 0 ? date_str(ret).c_str() : "未触发");
    CHECK(def > 0 && att > 0 && ret > 0, "三种方针下阿拉曼都会打赢");
    CHECK(att < def, "进攻比防御更早打赢");
    CHECK(ret > def, "撤退比防御更晚打赢");
    // 防御节奏应落在史实的 11-11 前后（场景加成会略微提前）
    CHECK(def >= parse_date("1942-11-01") && def <= parse_date("1942-11-15"), "防御节奏接近史实日期");

    // 同样的方针，补给/制空/库存不同 → 胜利日期不同（玩家把仗打好了会早赢）
    int poor = won_day("defend", 0.25), rich = won_day("defend", 0.9);
    std::printf("  同样防御方针：补给差 %s，补给好 %s\n",
                poor > 0 ? date_str(poor).c_str() : "未触发",
                rich > 0 ? date_str(rich).c_str() : "未触发");
    CHECK(poor > 0 && rich > 0, "两种补给条件下阿拉曼都会打赢");
    CHECK(rich < poor, "补给好的一方更早打赢");
    CHECK(poor - rich >= 3, "补给差距至少带来三天的差别");

    // 突尼斯同理（地中海战区）
    auto tunisia_day = [&](const char* posture) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, 19400510ULL, &errs);
        World& w = sim.w;
        w.day = parse_date("1943-04-06");
        w.set_flag("tunisia_offensive", true);
        w.set_stat("tunisia_progress", 0.05);   // 马雷斯战役场景的加成
        std::string err;
        WarSim::set_posture(w, "mediterranean", posture, &err);
        for (int i = 0; i < 90; ++i) {
            w.day++;
            campaign_1943(w);
            if (w.flag("tunisia_won")) return w.day;
        }
        return -1;
    };
    int tdef = tunisia_day("defend"), tatt = tunisia_day("attack"), tret = tunisia_day("retreat");
    std::printf("  突尼斯胜利：防御 %s，进攻 %s，撤退 %s\n",
                tdef > 0 ? date_str(tdef).c_str() : "未触发",
                tatt > 0 ? date_str(tatt).c_str() : "未触发",
                tret > 0 ? date_str(tret).c_str() : "未触发");
    CHECK(tdef > 0 && tatt > 0 && tret > 0, "三种方针下突尼斯都会打赢");
    CHECK(tatt < tdef && tret > tdef, "突尼斯也是进攻提前、撤退拖后");
}

static void test_phase_contract(const std::string& root) {
    std::printf("[phase-contract]\n");
    Sim sim;
    sim.init(root);
    const auto has_box = [&](const std::string& prefix) {
        return std::any_of(sim.w.box.begin(), sim.w.box.end(), [&](const BoxItem& item) { return starts_with(item.id, prefix); });
    };
    const double hours[] = {8, 13, 19, 23.5};
    const std::string times[] = {"08:00", "13:00", "19:00", "23:30"};
    sim.w.day = parse_date("1940-06-14");
    sim.w.phase = 3;
    sim.w.mind.warning_signs.clear();
    sim.w.box.clear();
    for (int phase = 0; phase < 4; ++phase) {
        sim.nar.close(sim.w);
        sim.w.phase_fact("box", "old entry");
        CHECK(sim.advance(), "four phases advance");
        const Json snap = sim.snapshot();
        CHECK(snap["time"]["date"].str() == "1940-06-15", "morning through night share one date");
        CHECK(snap["time"]["time"].str() == times[phase], "phase clock display");
        CHECK(snap["phase_clock"]["hour"].num() == hours[phase], "phase clock hour");
        CHECK(snap["phase_clock"]["day_progress"].num() == (phase + 1) * 0.25, "phase progress");
        const auto& facts = snap["phase_summary"].items();
        CHECK(!facts.empty() && facts.size() <= 5, "one to five facts each advance");
        CHECK(std::none_of(facts.begin(), facts.end(), [](const Json& fact) { return fact["text"].str() == "old entry"; }), "stale facts cleared");
        if (phase == 0) CHECK(!has_box("sub_orders_") && !has_box("sub_spy") && !has_box("sub_family"), "morning does not deliver evening or theater memos");
        if (phase == 1) CHECK(has_box("sub_orders_"), "theater dispatch arrives at midday");
        if (phase == 2) CHECK(has_box("sub_spy") || has_box("sub_family"), "evening intel or weekend family dispatch");
        if (phase == 3) CHECK(has_box("night_report_") && has_box("sub_family"), "night report and family mail arrive");
    }
}

static Json find_action(const Json& snapshot, const std::string& person, const std::string& action) {
    for (const auto& p : snapshot["people"].items())
        if (p["id"].str() == person)
            for (const auto& a : p["actions"].items())
                if (a["id"].str() == action) return a;
    return {};
}

static void test_people_and_pets(const std::string& root) {
    std::printf("[people-and-pets]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    auto& world = sim.w;
    world.hours_left = 8;
    world.mind.day_stress = 12;
    world.phase = 2;   // 倾诉与邀宴都在晚上
    std::string error;
    const auto* spouse = world.person("clementine");
    const double intimacy = spouse->intimacy;
    CHECK(sim.person_action("clementine", "letter", &error), "write to Clementine");
    CHECK(world.hours_left == 7 && spouse->intimacy > intimacy && !spouse->recent_note.empty(), "writing costs time and affects relationship");
    CHECK(!sim.person_action("clementine", "letter", &error) && world.hours_left == 7, "cooldown does not consume time");
    CHECK(sim.person_action("clementine", "confide", &error) && spouse->mood == "worried", "Clementine confiding exemption and concern");
    auto* colleague = world.person("beaverbrook");
    CHECK(colleague && colleague->route, "Beaverbrook has a route");
    if (colleague) CHECK(!sim.person_action("beaverbrook", "letter", &error), "family actions excluded from colleague routes");
    const double stress = world.mind.day_stress;
    const int remaining = world.hours_left;
    CHECK(!sim.pet_interact("unknown", &error), "unknown pet refused");
    CHECK(sim.pet_interact("rufus", &error), "pet command succeeds");
    CHECK(world.hours_left == remaining && world.mind.day_stress == std::max(0.0, stress - 1.5), "pet reduces stress without spending time");
    CHECK(!sim.pet_interact("nelson", &error), "one combined pet interaction per day");
    const Json state = sim.to_json();
    CHECK(sim.from_json(state, &error) && world.hours_left == remaining, "time budget round trip");
    CHECK(!sim.pet_interact("toby", &error) && !sim.person_action("clementine", "letter", &error), "pet and action cooldowns round trip");
    const Json snap = sim.snapshot();
    for (const auto& person : snap["people"].items()) {
        if (person["id"].str() != "clementine") continue;
        CHECK(person["is_family"].boolean() && !person["recent_note"].str().empty() && person["actions"].items().size() == 4, "family snapshot fields");
        for (const auto& action : person["actions"].items())
            if (action["id"].str() == "letter")
                CHECK(!action["available"].boolean() && action["cooldown_left"].i() == 3, "snapshot reflects cooldown");
    }
    world.day += 3;
    CHECK(sim.pet_interact("nelson", &error) && sim.person_action("clementine", "letter", &error), "cooldowns unlock on calendar boundary");

    // 邀约可以被推掉：推掉不占时间、不花资本，当天再请会被挡回；答应下来才照常生效。
    // 掷骰结果用"把随机数拨到下一次必然如此"来固定，测试不靠运气。
    colleague = world.person("beaverbrook");
    if (colleague) {
        auto next_draw_below = [&](double p) { auto r = world.rng; while (r.uniform() >= p) {} world.rng = r; };
        auto next_draw_at_least = [&](double p) { auto r = world.rng; while (r.uniform() < p) {} world.rng = r; };
        const double p = invite_odds(*colleague, "dinner");
        CHECK(p > 0.5 && p < 0.95, "交情好的人多半会来，但并非一定");
        const Json dinner = find_action(sim.snapshot(), "beaverbrook", "dinner");
        CHECK(dinner["invite"].boolean() && dinner["window"].str() == "暮" && !dinner["odds"].str().empty(), "邀约在快照里标明是邀约、时段与把握");

        world.phase = 2;
        world.hours_left = 8;
        const double capital = world.stat("political_capital");
        next_draw_at_least(p);
        CHECK(sim.person_action("beaverbrook", "dinner", &error), "对方推掉了邀约：这一步仍然算办过");
        CHECK(world.hours_left == 8 && world.stat("political_capital") == capital && !colleague->recent_note.empty() &&
              world.toasts.back().find("比弗布鲁克") != std::string::npos, "被推掉：不占时间、不花资本，只留一句回话");
        CHECK(!sim.person_action("beaverbrook", "dinner", &error) && error.find("推了") != std::string::npos, "当天再请会被挡回");

        ++world.day;   // 隔天再请
        next_draw_below(p);
        CHECK(sim.person_action("beaverbrook", "dinner", &error) && world.hours_left == 7 && world.stat("political_capital") == capital - 2,
              "对方答应：照常花一小时与两点资本");
        CHECK(!sim.person_action("beaverbrook", "summon", &error) && error.find("现在不是时候") != std::string::npos && world.hours_left == 7,
              "召见私谈只能在晨间与白天：傍晚被挡回且不扣时间");
    }
}

static void test_save_slots(const std::string& root) {
    std::printf("[save-slots]\n");
    Sim sim;
    sim.save_dir = path_join(root, "core/build/test_saves/contract");
    sim.init(root);
    const Json slots = sim.list_saves();
    CHECK(slots.items().size() == 14, "exactly 14 slots");
    const std::vector<std::string> expected = {"auto", "quick", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};
    Json meta = Json::obj();
    meta["label"] = "开战"; meta["note"] = "测试存档"; meta["room"] = "map";
    std::string error;
    sim.w.day += 16;
    sim.w.phase = 2;
    for (size_t index = 0; index < expected.size(); ++index) {
        const auto& slot = expected[index];
        CHECK(slots.items().at(index)["slot"].str() == slot, "known slot order");
        CHECK(sim.save(slot, &error, meta), "slot writable");
    }
    const auto written = sim.list_saves();
    for (const auto& item : written.items()) {
        CHECK(!item["empty"].boolean() && item["label"].str() == "开战" && item["room"].str() == "map", "custom directory and metadata visible");
        CHECK(item["saved_at"].str().size() == 19 && item["date"].str() == "1940-05-26" && item["phase"].str() == "evening", "save timestamp and game time");
        CHECK(item["day_num"].i() == 16 && item["headline"].num() > 0 && item["effort"].num() > 0 &&
              item["episode"].str() == "euthymia" && item.has("pending_box") && item["political_capital"].num() > 0, "war metadata complete");
    }
    Json rename = Json::obj();
    rename["label"] = "敦刻尔克";
    CHECK(sim.rename_save("12", rename, &error), "rename existing slot");
    const Json edited = sim.list_saves().items().back();
    CHECK(edited["label"].str() == "敦刻尔克" && edited["note"].str() == "测试存档" &&
          edited["saved_at"].str() == written.items().back()["saved_at"].str(), "rename preserves unspecified note and original time");
    sim.w.day++;
    CHECK(sim.load("12", &error) && date_str(sim.w.day) == "1940-05-26", "load slot 12");
    for (const auto& slot : expected) CHECK(sim.delete_save(slot, &error), "delete slot");
    CHECK(!sim.load("12", &error) && !sim.rename_save("12", rename, &error), "deleted slot cannot be loaded or renamed");
    CHECK(!sim.save("../12", &error) && !sim.load("13", &error) && !sim.delete_save("../12", &error), "invalid slots rejected");
    Json legacy = sim.to_json();
    std::erase_if(legacy["war"].o, [](const auto& field) { return field.first == "effort"; });
    CHECK(write_file(path_join(sim.save_dir, "quick.json"), legacy.dump()), "version one save without metadata");
    const Json legacy_item = sim.list_saves().items()[1];
    CHECK(!legacy_item["empty"].boolean() && legacy_item["saved_at"].str().size() == 19 &&
          legacy_item["effort"].num() > 0 && legacy_item["episode"].str() == "euthymia", "legacy summary reconstructed");
    CHECK(sim.load("quick", &error) && sim.delete_save("quick", &error), "legacy save load and delete");
}

static void test_red_box_contract(const std::string& root) {
    std::printf("[red-box-contract]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    auto& world = sim.w;
    world.box.clear();
    BoxItem memo;
    memo.id = "test-read"; memo.title = "测试呈文"; memo.scene = "1940-05-10-night";
    world.box.push_back(memo);
    std::string error;
    world.hours_left = 0;
    CHECK(!sim.open_box(memo.id, &error) && error == "这一段剩余时间不足" && !world.box.back().read, "scene memo checks time without side effects");
    world.hours_left = 2;
    CHECK(sim.open_box(memo.id, &error) && world.box.back().read && world.hours_left == 1 && sim.nar.has_scene(), "scene memo opens, reads, and costs time");
    sim.nar.close(world);
    memo.scene.clear();
    world.box.back() = memo;
    CHECK(sim.open_box(memo.id, &error) && world.box.back().read && world.hours_left == 1, "text memo reads with no time fee");
    const Json preview = sim.proposal_preview("production", "line=inf_eq;factories=9");
    CHECK(preview["ok"].boolean() && !preview["sponsor_name"].str().empty() && preview.has("rev") && preview.has("push") &&
          preview.has("resist") && preview.has("cost") && preview.has("lead_days") && preview.has("accepted") && preview.has("why"), "proposal preview complete");
    Proposal delayed;
    delayed.kind = "production"; delayed.payload = "line=inf_eq;factories=7";
    delayed.title = "步兵装备转产"; delayed.note = "已受理，10 天后落地"; delayed.due = world.day;
    world.proposals.push_back(delayed);
    sim.tick_proposals();
    CHECK(world.proposals.back().note == "已转产" && world.war.production.front().factories == 7,
          "delayed production proposal takes effect on due date");

    BoxItem orders;
    orders.id = "sub_orders_home";
    orders.options = {{"keep", "维持", "", "war.order home"}, {"defend", "防御", "", "war.posture home defend"}};
    world.box.assign(1, orders);
    CHECK(sim.decide_box(orders.id, "keep", &error), "first reaffirm accepted");
    world.day += 59;
    world.hours_left = 2;
    world.box.push_back(orders);
    CHECK(sim.from_json(sim.to_json(), &error), "wait-order memo restored from save");
    CHECK(!sim.decide_box(orders.id, "keep", &error) && world.hours_left == 2, "reaffirm blocked after 59 days without charging time");
    CHECK(!sim.set_posture("home", "defend", &error) && world.hours_left == 2, "重复下达当前姿态也受六十天冷却限制");
    CHECK(WarSim::reaffirm_order(world, "middle_east", &error), "cooldown independent per theater");
    world.day++;
    CHECK(sim.decide_box(orders.id, "keep", &error), "reaffirm allowed at 60 days");
}

static void test_eastern_map(const std::string& root) {
    std::printf("[eastern-map]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    const auto assets = Json::parse(read_file(path_join(root, "assets/map/regions.json")));
    CHECK(assets && (*assets)["meta"]["width"].i() == 3200 && (*assets)["meta"]["height"].i() == 2000, "expanded map dimensions");
    for (const auto* id : {"su_russia", "su_leningrad", "su_moscow", "su_volga", "su_caucasus", "su_ural"}) {
        const auto* region = world.war.region(id);
        CHECK(region && region->cx > 0 && region->cx < 3200 && region->cy > 0 && region->cy < 2000 &&
              !region->neighbors.empty() && WarSim::theater_of(id) == "russia", "Soviet region visible and adjacent");
    }
    world.day = parse_date("1941-06-22");
    campaign_1941(world);
    CHECK(world.war.unit("ger_east_7") && world.war.unit("sov_east_70"), "eastern divisions spawn in 1941");
    world.day = parse_date("1942-06-28");
    campaign_1942(world);
    world.war.tonnage = 8;
    world.war.air_superiority = 0.1;
    for (auto& line : world.war.production) line.stock = 0;
    world.war.theater("russia")->morale = 0.5;
    world.day = parse_date("1942-08-23");
    campaign_1942(world);
    WarSim::refresh_fronts(world);
    const auto* spearhead = world.war.unit("ger_east_16");
    CHECK(spearhead && spearhead->active && spearhead->region == "su_ural", "weak eastern defense exposes Urals on map");
    CHECK(std::any_of(world.war.fronts.begin(), world.war.fronts.end(), [](const Front& front) {
        return front.a == "su_volga" && front.b == "su_ural" && front.attacker == "GER" && front.active;
    }), "front line visible between Volga and Urals");
    world.day = parse_date("1943-02-02");
    campaign_1943(world);
    CHECK(world.war.region("su_volga")->controller == "SOV" && !world.war.unit("ger_east_16")->active, "Stalingrad counteroffensive restores Soviet line");
}

static const Crisis* active_crisis(const World& world, const std::string& id) {
    for (const auto& crisis : world.crises) if (crisis.id == id) return &crisis;
    return nullptr;
}

static void test_v2_crises(const std::string& root) {
    std::printf("[v2 crises]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    const auto opening = sim.snapshot()["crises"];
    CHECK(opening.items().size() == 3, "May 1940 opens with three crises");
    const auto& dunkirk = opening.items().front();
    CHECK(dunkirk["id"].str() == "dunkirk_window" && dunkirk["days_left"].i() == 26 && dunkirk["target"].i() == 100, "crisis snapshot fields");
    CHECK(!dunkirk["summary"].str().empty() && !dunkirk["stakes"].str().empty() && dunkirk["room_hint"].str() == "map", "crisis contains directions and stakes");
    const double initial = active_crisis(world, "dunkirk_window")->progress;
    CHECK(WarSim::set_posture(world, "france", "retreat") && active_crisis(world, "dunkirk_window")->progress > initial, "evacuation posture advances Dunkirk");
    world.move_crises("dunkirk_window", -10);
    CHECK(active_crisis(world, "dunkirk_window")->trend < 0, "negative progress is visible immediately");
    const auto changed = sim.snapshot()["crises"].dump();
    CHECK(sim.from_json(sim.to_json()) && sim.snapshot()["crises"].dump() == changed, "crisis progress, dates and trend round trip");
    const auto first_day = parse_date("1940-05-10");
    bool all_days_covered = true;
    for (int day = first_day; day < parse_date("1946-01-01"); ++day) {
        world.day = day;
        world.sync_crises();
        all_days_covered &= world.crises.size() >= 2 && world.crises.size() <= 3;
        for (const auto& crisis : world.crises) all_days_covered &= crisis.deadline > day;
    }
    CHECK(all_days_covered, "every playable war day has two or three live countdowns");
    for (const auto& [date, id] : std::map<std::string, std::string>{{"1940-07-15", "battle_of_britain"}, {"1941-08-01", "eastern_aid"},
             {"1942-10-01", "north_africa_offensive"}, {"1943-08-01", "second_front"}, {"1944-07-01", "western_advance"},
             {"1945-05-20", "general_election"}, {"1945-08-15", "war_end"}}) {
        auto old = sim.to_json();
        std::erase_if(old.o, [](const auto& field) { return field.first == "crises"; });
        old["day"] = parse_date(date);
        CHECK(sim.from_json(old) && active_crisis(world, id) && world.crises.size() >= 2, "legacy save starts in its own crisis stage");
    }
    world.day = parse_date("1940-06-04");
    world.sync_crises();
    world.move_crises("dunkirk_window", -125);
    world.move_crises("atlantic_lifeline", 125);
    world.phase = 3;
    CHECK(sim.advance() && !active_crisis(world, "dunkirk_window") && active_crisis(world, "invasion_watch"), "crossing the deadline rolls to the next stage");
    CHECK(std::any_of(world.phase_summary.begin(), world.phase_summary.end(), [](const PhaseFact& fact) {
        return fact.kind == "crisis" && fact.text.find("敦刻尔克撤退窗口到期未能办成") != std::string::npos;
    }), "crisis failure is reported in the phase summary");
    CHECK(!world.diary.empty() && world.diary.back().text.find("敦刻尔克撤退窗口到期未能办成") != std::string::npos, "crisis failure is written to the diary");
    auto forecast = world;
    const int sea_deadline = active_crisis(forecast, "atlantic_lifeline")->deadline;
    forecast.day = sea_deadline - 1;
    forecast.sync_crises();
    auto failure = forecast;
    forecast.move_crises("sea", 125);
    failure.move_crises("sea", -125);
    forecast.tick_crises();
    failure.tick_crises();
    CHECK(forecast.war.tonnage > failure.war.tonnage && forecast.stat("national_will") > failure.stat("national_will"), "crisis success and failure have concrete opposing consequences");
}

static void test_v2_desk(const std::string& root) {
    std::printf("[v2 desk]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    auto& world = sim.w;
    world.hours_left = 8;
    world.phase = 1;   // 白天：下院演说与视察
    world.mind.ep.label = "hypomania";
    const auto before = sim.snapshot()["desk"];
    CHECK(before["speeches"].items().size() == 4 && before["inspections"].items().size() == 4 && before["spy_ops"].items().size() == 4, "all desk choices are exposed");
    CHECK(before["speeches"].items().front()["available"].boolean(), "availability matches phase resources");
    CHECK(before["speeches"].items().front()["window"].str() == "昼" && before["inspections"].items().front()["window"].str() == "昼·暮" &&
          before["spy_ops"].items().front()["window"].str() == "暮·夜", "每项亲决都标出它只能在哪个时段办");
    std::string error;
    CHECK(!sim.pm_speech("warmth", &error) && error.find("现在不是时候") != std::string::npos && world.hours_left == 8, "炉边广播只能傍晚：白天被挡回且不扣时间");
    const double will = world.stat("national_will");
    const double capital = world.stat("political_capital");
    const double debt = world.mind.sleep_debt;
    const double stress = world.mind.day_stress;
    const double crisis = active_crisis(world, "dunkirk_window")->progress;
    CHECK(sim.pm_speech("defiant") && std::abs(world.stat("national_will") - will - 5.2) < 1e-8 && world.stat("political_capital") == capital - 2, "elevated speech has 30 percent more impact and pays capital");
    CHECK(world.hours_left == 6 && world.mind.sleep_debt > debt && world.mind.day_stress > stress && active_crisis(world, "dunkirk_window")->progress > crisis, "speech consumes time, adds strain, and advances a crisis");
    world.phase = 2;
    CHECK(!sim.pm_speech("warmth", &error) && world.hours_left == 6 && !error.empty(), "speeches share a cooldown without charging again");
    const double energy = world.body.energy;
    const double air = world.war.air_superiority;
    world.phase = 1;
    CHECK(sim.pm_inspect("fighter_cmd") && world.hours_left == 4 && world.body.energy < energy && world.war.air_superiority > air, "inspection consumes energy and strengthens air cover");
    const double uboats = world.stat("uboat_intensity");
    const double original_leak = world.intel.ultra_leak;
    auto unprotected = world;
    world.phase = 2;
    CHECK(sim.spy_op("decoy_convoy") && world.stat("uboat_intensity") < uboats && std::abs(world.intel.ultra_leak - original_leak - 0.06) < 1e-8, "convoy decoy trades code security for lower submarine threat");
    auto diverted = world;
    WarSim::daily(unprotected);
    WarSim::daily(diverted);
    CHECK(diverted.war.sinkings_week + diverted.war.wk_sunk < unprotected.war.sinkings_week + unprotected.war.wk_sunk, "convoy decoy lowers actual sinkings");

    auto saved = sim.to_json();
    CHECK(sim.from_json(saved), "desk state loads");
    const auto restored = sim.snapshot()["desk"];
    CHECK(restored["speech_cd"].i() == 7 && restored["inspect_cd"].i() == 5 && restored["spy_cd"].i() == 6 &&
          !restored["spy_ops"].items().front()["available"].boolean(), "all cooldowns survive save and load");
    world.day += 5;
    CHECK(sim.snapshot()["desk"]["inspect_cd"].i() == 0 && sim.snapshot()["desk"]["spy_cd"].i() == 1, "cooldowns count actual days");
    std::erase_if(saved.o, [](const auto& field) { return field.first == "desk_ready_day"; });
    CHECK(sim.from_json(saved) && sim.snapshot()["desk"]["speech_cd"].i() == 0 && sim.snapshot()["desk"]["spy_cd"].i() == 0, "legacy saves reset cooldowns");
    world.hours_left = 5;
    world.body.energy = 0;
    world.phase = 1;
    CHECK(!sim.pm_inspect("shipyard") && world.hours_left == 5 && sim.snapshot()["desk"]["inspect_cd"].i() == 0, "unavailable inspection changes nothing");
    world.phase = 2;
    CHECK(sim.spy_op("fake_landing") && world.flag("desk_enemy_delayed"), "fake landing delays enemy pressure");
    world.war.theater("home")->control = 0.5;
    auto delayed = world;
    delayed.set_flag("desk_enemy_delayed", false);
    auto tricked = world;
    WarSim::daily(delayed);
    WarSim::daily(tricked);
    CHECK(tricked.war.theater("home")->control > delayed.war.theater("home")->control, "enemy delay affects daily front control");
    world.day += 6;
    const double leak = world.intel.ultra_leak;
    CHECK(sim.spy_op("protect_ultra") && world.intel.ultra_leak < leak && world.flag("desk_front_exposed"), "code security sacrifices temporary front cover");
    world.day += 6;
    world.phase = 1;
    const int agents = world.intel.double_agents;
    CHECK(sim.spy_op("double_cross") && world.intel.double_agents == agents + 1, "double cross recruits a double agent");
    world.day += 6;
    world.phase = 2;
    world.hours_left = 2;
    world.intel.ultra_leak = 0.95;
    CHECK(sim.spy_op("fake_landing") && world.intel.ultra_down_days == 90, "crossing the leak threshold disables codebreaking immediately");
}

static void test_v2_styles_and_mind(const std::string& root) {
    std::printf("[v2 styles and mind]\n");
    Sim normal;
    normal.init(root);
    normal.nar.close(normal.w);
    auto& world = normal.w;
    BoxItem memo;
    memo.id = "sub_commons";
    memo.title = "下院质询";
    memo.options = {{"attend", "亲自答问", "我去听听他们要问什么。", "stat.commons += 4", {"工党"}, {"党鞭"}, "bureaucratic"}};
    world.box = {memo};
    world.hours_left = 3;
    const auto original = world;
    const double commons = world.stat("commons");
    const double crisis = active_crisis(world, "cabinet_peace")->progress;
    CHECK(normal.decide_box(memo.id, "attend") && world.hours_left == 2 && world.stat("commons") == commons + 4, "normal is the original one-hour decision");
    CHECK(active_crisis(world, "cabinet_peace")->progress > crisis, "normal memo advances its crisis");
    world = original;
    std::string error;
    CHECK(!normal.decide_box(memo.id, "attend", "push", &error) && world.hours_left == 3 && world.action_slips_left == 2,
          "Commons questioning cannot take a red slip");
    world = original;
    world.set_stat("cabinet_unity", 100);
    world.hours_left = 0;
    CHECK(normal.decide_box(memo.id, "attend", "delegate") && world.hours_left == 0 && world.stat("commons") == commons + 4, "reliable delegate lands the memo without prime-ministerial time");
    world = original;
    world.set_stat("cabinet_unity", 0);
    CHECK(normal.decide_box(memo.id, "attend", "delegate") && world.hours_left == 3 && world.stat("commons") < commons + 4 &&
          world.phase_summary.back().text.find("打了折") != std::string::npos && world.diary_today.back() == world.phase_summary.back().text, "low-unity delegation discounts benefits and reports why");

    world = original;
    world.schedule = {{8, 11, "work"}};
    const int normal_hours = normal.phase_work_hours(0);
    const double authority = normal.proposal_authority();
    for (const char* episode : {"hypomania", "mania"}) {
        world.mind.ep.label = episode;
        const auto effects = normal.snapshot()["mind"]["play_effects"];
        CHECK(normal.phase_work_hours(0) == normal_hours + 1 && std::abs(normal.proposal_authority() - authority - 8) < 1e-8 &&
              effects.items().size() >= 2 && effects.items().front()["text"].str().find("演说") != std::string::npos, "elevated play effects match hours and authority");
    }
    for (const char* episode : {"depression", "mixed"}) {
        world.mind.ep.label = episode;
        world.mind.hubris = 0.9;
        CHECK(normal.phase_work_hours(0) == normal_hours - 1 && normal.phase_work_hours(3) == 1 && normal.hubris_bias() == 0, "low or mixed mood costs time with a floor and clears intel bias");
        const auto effects = normal.snapshot()["mind"]["play_effects"];
        CHECK(effects.items().size() == 2 && effects.items().back()["text"].str().find("核实假情报") != std::string::npos, "low mood exposes localized intel and support tradeoffs");
    }
    world.mind.day_stress = 20;
    world.hours_left = 3;
    world.phase = 2;   // 倾诉与卧床休养都在晚上
    CHECK(normal.person_action("clementine", "confide") && world.mind.day_stress < 13, "low mood amplifies family support");
    const double before_doctor = world.mind.day_stress;
    world.mind.ep.active = "depression";
    CHECK(normal.doctor_action("rest") && world.mind.day_stress < before_doctor - 4, "low mood amplifies doctor support");
    Assessment false_report;
    false_report.id = "false_report";
    false_report.state = "pending";
    false_report.truth = false;
    world.hours_left = 2;
    world.phase = 1;   // 核实在白天
    world.intel.assessments = {false_report};
    while (true) {
        auto next = world.rng;
        if (next.uniform() >= 0.85) break;
        world.rng.uniform();
    }
    CHECK(normal.intel_decide(false_report.id, "verify") && world.intel.assessments.front().verdict.find("是假的") != std::string::npos, "low mood can catch false intel that normal verification would miss");
}

static void test_v3_treatments(const std::string& root) {
    std::printf("[v3-treatments]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    auto& world = sim.w;
    auto& mind = world.mind;
    mind = Mind{};
    world.body.energy = 0.9;
    world.hours_left = 5;
    world.hours_used_today = 0;
    world.phase = 2;   // 卧床休养与心理疏导在白天或傍晚；胰岛素与电休克在晨间或白天
    std::string error;
    const auto treatment = [&](const std::string& id) {
        const Json snapshot = sim.snapshot();
        for (const auto& item : snapshot["mind"]["treatments"].items())
            if (item["id"].str() == id) return item;
        return Json{};
    };
    const auto rejects = [&](const std::string& id, const std::string& reason) {
        const auto before = sim.to_json().dump();
        return !sim.doctor_action(id, &error) && error.find(reason) != std::string::npos && sim.to_json().dump() == before &&
               !treatment(id)["available"].boolean() && treatment(id)["reason"].str() == error;
    };
    CHECK(sim.snapshot()["mind"]["treatments"].items().size() == 4, "snapshot exports all four treatment choices");
    CHECK(rejects("rest", "精力尚可") && rejects("therapy", "心境平稳") && rejects("insulin", "中重度") && rejects("ect", "最后手段"),
          "stable, rested player fails all four medical gates with matching reasons");
    CHECK(!sim.doctor_action("invalid", &error) && error == "没有这种治疗方式" && world.hours_left == 5, "unknown treatment does not consume time");

    world.body.energy = 0.78;
    world.hours_left = 0;
    CHECK(rejects("rest", "时间不足"), "rest needs an hour at the qualifying energy threshold");
    world.hours_left = 5;
    CHECK(sim.doctor_action("rest") && world.hours_left == 4 && world.hours_used_today == 1 && mind.meds.rest_sessions == 1,
          "rest spends one hour and records an integer session");
    CHECK(rejects("rest", "再等 1 天"), "rest cannot be repeated the same day");
    ++world.day;
    CHECK(treatment("rest")["available"].boolean() && treatment("rest")["cooldown_days"].i(-1) == 0, "rest returns next day");

    mind.ep.recovery_days = 1;
    world.hours_left = 1;
    CHECK(rejects("therapy", "时间不足"), "recovery qualifies for therapy but still needs two hours");
    mind.ep.recovery_days = 0;
    mind.warning_signs = {"sleep_short"};
    world.hours_left = 5;
    CHECK(sim.doctor_action("therapy") && world.hours_left == 3 && world.hours_used_today == 3 && mind.meds.therapy_sessions == 1 &&
          mind.meds.therapy == 0.2 && treatment("therapy")["cooldown_days"].i() == 5, "therapy records two hours, one session, alliance and five-day cooldown");
    world.day += 4;
    CHECK(rejects("therapy", "再等 1 天"), "therapy blocked after four days");
    const int first_therapy_day = mind.meds.last_therapy_day;
    for (int session = 2; session <= 6; ++session) {
        world.day = first_therapy_day + (session - 1) * 5;
        world.hours_left = 2;
        CHECK(sim.doctor_action("therapy") && world.hours_left == 0 && mind.meds.therapy_sessions == session, "therapy reopens at five days and keeps counting");
    }
    const Json meds = sim.snapshot()["mind"]["meds"];
    CHECK(meds["therapy_count"].num() == 6 && meds["rest_count"].num() == 1 && meds["therapy"].num() == 1 &&
          treatment("therapy")["count"].num() == 6, "snapshot exports integer counts independent of capped therapy alliance");

    world.hours_left = 5;
    world.phase = 1;
    mind.ep.active = "mania";
    mind.ep.days = 20;
    mind.ep.severity = 1;
    CHECK(rejects("insulin", "中重度") && rejects("ect", "最后手段"), "severe mania alone qualifies for neither intensive treatment");
    mind.ep.label = "mixed";
    mind.ep.severity = 0.35;
    mind.ep.days = 4;
    mind.ep.planned = 45;
    world.hours_left = 1;
    CHECK(rejects("insulin", "时间不足"), "insulin accepts the mixed classification and severity boundary but needs two hours");
    world.hours_left = 5;
    CHECK(rejects("ect", "重度抑郁") && treatment("insulin")["hours"].i() == 5 && treatment("insulin")["all_phase_hours"].boolean(), "mixed does not qualify for ECT and insulin advertises all remaining hours");
    const double health = world.body.health;
    const double valence = mind.valence;
    world.set_stat("political_capital", 50);
    CHECK(sim.doctor_action("insulin") && world.hours_left == 0 && mind.meds.insulin == 1 && mind.ep.planned < 45 &&
          mind.valence > valence && world.body.health < health && world.stat("political_capital") == 49, "insulin spends all remaining hours and applies costs and benefits");
    world.day += 13;
    world.hours_left = 2;
    mind.ep.days = 5;
    mind.ep.severity = 0.34;
    CHECK(rejects("insulin", "再等 1 天"), "insulin is blocked on day 13");
    ++world.day;
    CHECK(sim.doctor_action("insulin") && world.hours_left == 0 && mind.meds.insulin == 2, "insulin reopens after 14 days and accepts the five-day medical threshold");

    world.hours_left = 4;
    mind.ep.active = "depression";
    mind.ep.label = "depression";
    mind.ep.days = 9;
    mind.ep.planned = 16;
    mind.ep.severity = 0.54;
    CHECK(rejects("ect", "最后手段"), "ECT rejects depression below both thresholds");
    mind.ep.days = 10;
    world.hours_left = 1;
    CHECK(rejects("ect", "时间不足"), "ECT qualifies at ten days but needs two hours");
    world.hours_left = 4;
    const double cognition = mind.cognition;
    const double capital = world.stat("political_capital");
    CHECK(sim.doctor_action("ect") && world.hours_left == 0 && mind.meds.ect == 1 && mind.ep.active == "none" &&
          mind.ep.recovery_days > 0 && mind.cognition < cognition && world.stat("political_capital") == capital - 3,
          "ECT spends all remaining hours, charges cognition and capital, and can end depression early");
    world.day += 20;
    world.hours_left = 2;
    mind.ep.active = "mania";
    mind.ep.label = "psychotic";
    mind.ep.severity = 0.55;
    CHECK(rejects("ect", "再等 1 天"), "ECT remains blocked on day 20");
    ++world.day;
    CHECK(sim.doctor_action("ect") && world.hours_left == 0 && mind.meds.ect == 2, "ECT reopens at day 21 and accepts psychotic severity threshold");

    const MindMeds saved = mind.meds;
    Json save = sim.to_json();
    CHECK(sim.from_json(save, &error) && mind.meds.therapy_sessions == 6 && mind.meds.rest_sessions == 1 &&
          mind.meds.last_ect_day == saved.last_ect_day && mind.meds.last_insulin_day == saved.last_insulin_day &&
          mind.meds.last_rest_day == saved.last_rest_day && mind.meds.last_therapy_day == saved.last_therapy_day,
          "save round trip preserves counts and all four cooldowns");
    auto& archived_mind = save["mind"];
    std::erase_if(archived_mind.o, [](const auto& entry) {
        return entry.first == "therapy_sessions" || entry.first == "rest_sessions" || starts_with(entry.first, "last_");
    });
    archived_mind["med_therapy"] = 0.59;
    CHECK(sim.from_json(save, &error) && mind.meds.therapy_sessions == 3 && mind.meds.rest_sessions == 0 &&
          mind.meds.last_ect_day == -999 && mind.meds.last_insulin_day == -999 && mind.meds.last_rest_day == -999 && mind.meds.last_therapy_day == -999,
          "old saves round fractional alliance into sessions and start with no cooldowns");

    world.hours_left = 0;
    CHECK(!sim.coping("walk", &error) && error == "这一段剩余时间不足，先推进到下一段", "coping requires an hour");
    world.hours_left = 2;
    world.safe_mode = true;
    CHECK(!sim.coping("invalid", &error) && !sim.coping("drink", &error) && world.hours_left == 2, "blocked coping actions do not spend time");
    CHECK(sim.coping("walk", &error) && !sim.coping("walk", &error) && world.hours_left == 1 && mind.coping_day == world.day,
          "valid coping costs one hour and repeats do not charge time");
}

static void test_v3_personal_box(const std::string& root) {
    std::printf("[v3-personal-box]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    auto& world = sim.w;
    world.day = parse_date("1940-06-15");
    world.phase = 3;
    world.mind.warning_signs = {"sleep_short", "old_warning_key"};
    world.box.clear();
    sim.deliver_submissions();
    for (const auto& kind : {"family", "doctor"}) {
        const Json snapshot = sim.snapshot();
        const auto& box = snapshot["box"].items();
        const std::string id = std::string("sub_") + kind;
        const auto item = std::find_if(box.begin(), box.end(), [&](const Json& entry) { return starts_with(entry["id"].str(), id); });
        CHECK(item != box.end() && (*item)["kind"].str() == kind && !(*item)["allow_styles"].boolean(true) &&
              (*item)["body"].str().find("sleep_short") == std::string::npos && (*item)["body"].str().find("old_warning_key") == std::string::npos,
              "generated personal memos have localized prose, the right kind and no styles");
    }

    std::string error;
    const auto check_personal = [&](const std::string& id, const std::string& kind) {
        BoxItem memo;
        memo.id = id;
        memo.kind = kind;
        memo.title = "私人来函";
        memo.options = {{"reply_key", "亲自回复", "", ""}};
        world.box = {memo};
        world.hours_left = 2;
        const auto capital = world.stat("political_capital");
        CHECK(!sim.snapshot()["box"].items().front()["allow_styles"].boolean(true), "personal kind or ID prefix disables styles");
        for (const char* style : {"push", "delegate", "invalid"}) {
            CHECK(!sim.decide_box(id, "reply_key", style, &error) && error == "家书与医嘱只能亲自答复，不能朱笔督办或交阁员代办" &&
                  world.hours_left == 2 && world.stat("political_capital") == capital && world.box.size() == 1,
                  "all non-normal styles fail without spending resources or consuming the memo");
        }
        CHECK(sim.decide_box(id, "reply_key", "normal", &error) && world.hours_left == 1 && world.box.empty() &&
              world.toasts.back() == "批示「私人来函」：亲自回复。", "personal reply works and the toast uses the displayed option label");
    };
    check_personal("family_by_kind", "family");
    check_personal("doctor_by_kind", "doctor");
    check_personal("sub_family_legacy", "memo");
    check_personal("sub_doctor_legacy", "memo");

    BoxItem legacy;
    legacy.id = "sub_doctor_legacy";
    legacy.kind = "memo";
    world.box = {legacy};
    CHECK(sim.from_json(sim.to_json(), &error) && world.box.front().kind == "doctor", "old medical memo kind is repaired when loading");
    world.box.front().id = "sub_commons";
    world.box.front().kind = "memo";
    CHECK(!sim.snapshot()["box"].items().front()["allow_styles"].boolean(), "Commons has no accelerated style");
}

static void test_v4_policy(const std::string& root) {
    std::printf("[v4 policy chains and questioning]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    sim.nar.close(world);
    world.box.clear();
    for (auto& line : world.war.production) line.stock = line.need;
    for (auto& tech : world.war.techs) tech.done = true;
    const int first_day = world.day;
    std::map<std::string, int> delivered;
    std::map<std::string, int> consequences;
    for (int elapsed = 0; elapsed < 95; ++elapsed) {
        world.day = first_day + elapsed;
        world.phase = 0;
        world.hours_left = 24;
        world.set_stat("political_capital", 45);
        sim.deliver_submissions();
        while (!world.box.empty()) {
            const auto memo = world.box.front();
            if (starts_with(memo.id, "sub_routine_")) ++delivered[memo.id];
            if (starts_with(memo.id, "sub_followup_")) ++consequences[memo.id];
            CHECK(memo.options.size() >= 2, "each generated memo has a real choice");
            for (const auto& option : memo.options)
                CHECK(!option.pros.empty() && !option.cons.empty() && !option.tone.empty(), "each option discloses support, opposition and tone");
            if (memo.options.empty() || !sim.decide_box(memo.id, memo.options.front().id)) world.box.erase(world.box.begin());
        }
    }
    CHECK(delivered.size() == 12 && std::all_of(delivered.begin(), delivered.end(), [](const auto& entry) { return entry.second == 1; }), "all routine laws and private letters appear once");
    CHECK(consequences.size() >= 8 && std::all_of(consequences.begin(), consequences.end(), [](const auto& entry) { return entry.second == 1; }), "at least eight different consequences fire once in one campaign");
    CHECK(world.flag("policy_women_equal") && world.flag("policy_done_women") && world.flag("policy_done_sub_routine_thanks"), "law branch and letters leave permanent flags");
    CHECK(world.sub_last_day["sub_followup_equal_audit"] - world.policy_enacted_day["sub_routine_women"] == 15 &&
          world.sub_last_day["sub_followup_equal_output"] - world.policy_enacted_day["sub_routine_women"] == 24, "consequences observe their enactment delays");
    const Json saved = sim.to_json();
    CHECK(sim.from_json(saved) && sim.box_has("sub_routine_women") && sim.box_has("sub_routine_bereaved"), "reload preserves permanent deduplication");

    world.phase = 2;
    world.set_stat("press", 35);
    world.sub_last_day["sub_press"] = world.day - 7;
    CHECK(sim.box_has("sub_press"), "press is still cooling down after seven days");
    world.sub_last_day["sub_press"] = world.day - 21;
    world.war.bulletin_day = world.day - 1;
    world.war.casualties_today = 640;
    sim.deliver_submissions();
    const auto press = std::find_if(world.box.begin(), world.box.end(), [](const BoxItem& item) { return item.id == "sub_press"; });
    CHECK(press != world.box.end() && press->body.find("640") != std::string::npos && press->body.find("大西洋") != std::string::npos && !Sim::allows_action_slip(*press),
          "press cites live war evidence and disallows red slips");
}

static void test_v4_slips(const std::string& root) {
    std::printf("[v4 red slips and old saves]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    sim.nar.close(world);
    world.hours_left = 4;
    world.set_stat("political_capital", 0);
    BoxItem memo;
    memo.id = "sub_routine_eastend";
    memo.title = "东区的请愿";
    memo.options = {{"order", "抢修", "", "stat.commons += 4"}};
    world.box = {memo};
    CHECK(!sim.decide_box(memo.id, "order", "push") && world.hours_left == 4 && world.action_slips_left == 2, "failed push does not spend resources");
    world.set_stat("political_capital", 30);
    const auto commons = world.stat("commons");
    const auto crisis = active_crisis(world, "cabinet_peace")->progress;
    CHECK(sim.decide_box(memo.id, "order", "push") && std::abs(world.stat("commons") - commons - 5.6) < 1e-8 &&
          world.stat("political_capital") == 29 && world.action_slips_left == 1 && world.hours_left == 3 &&
          active_crisis(world, "cabinet_peace")->progress >= crisis + 17, "push costs one slip and capital and amplifies benefits and crisis progress");
    auto& line = world.war.production.front();
    const auto stock = line.stock;
    const auto efficiency = line.efficiency;
    CHECK(sim.use_action_slip("production", line.id, nullptr) && line.stock > stock && std::abs(line.efficiency - efficiency - 0.08) < 1e-8 &&
          line.tended_day == world.day && world.hours_left == 3 && world.action_slips_left == 0, "production slip adds emergency stock and efficiency without hours");
    CHECK(!sim.use_action_slip("production", line.id, nullptr) && world.stat("political_capital") == 28, "a third daily slip is rejected");
    CHECK(sim.from_json(sim.to_json()) && world.action_slips_left == 0 && world.war.production.front().tended_day == world.day, "red slips and line attendance persist");
    ++world.day;
    sim.start_day();
    CHECK(world.action_slips_left == 2 && sim.snapshot()["action_slips_max"].i() == 2, "new 08:00 day replenishes both slips");
    auto& tech = world.war.techs.front();
    tech.active = true;
    tech.progress = 1.0 - 10.0 / tech.days;
    { auto r = world.rng; while (r.uniform() >= 0.15) {} world.rng = r; }   // 做到头要掷骰：把下一次掷骰钉成必然成功
    CHECK(sim.use_action_slip("research", tech.id, nullptr) && tech.done && !tech.active && tech.rushed == 1, "twelve research days can finish a project immediately");
    Proposal proposal;
    proposal.id = "v4_proposal";
    proposal.kind = "production";
    proposal.payload = "line=inf_eq;factories=5";
    proposal.note = "已受理";
    proposal.due = world.day + 4;
    world.proposals.push_back(proposal);
    CHECK(sim.use_action_slip("proposal", proposal.id, nullptr) && world.proposals.back().note == "已转产", "five-day proposal acceleration applies any due work immediately");
    ++world.day;
    sim.start_day();
    Assessment report;
    report.id = "v4_report";
    report.state = "pending";
    report.expires = world.day + 3;
    world.intel.assessments.push_back(report);
    CHECK(sim.use_action_slip("intel", report.id, nullptr) && world.intel.find(report.id)->verdict.find("失实") != std::string::npos &&
          !sim.use_action_slip("intel", report.id, nullptr), "forced intel verification reveals exact truth once");
    Json legacy = sim.to_json();
    auto erase_key = [](Json& value, const std::string& key) { std::erase_if(value.o, [&](const auto& entry) { return entry.first == key; }); };
    erase_key(legacy, "action_slips_left"); erase_key(legacy, "policy_enacted_day"); erase_key(legacy, "cabinet_deals");
    erase_key(legacy["war"], "deployment"); erase_key(legacy["war"], "bulletin");
    CHECK(sim.from_json(legacy) && world.action_slips_left == 2 && world.war.deployed("home")->air == 12 && world.war.casualties_total == 0,
          "old saves default to two slips, baseline deployment and zero known casualties");
}

// 科研不是必定做成的：做到头要掷一次骰子；没成就退回四分之一进度，过一阵才能再提。
static void test_research_odds(const std::string& root) {
    std::printf("[research odds]\n");
    Sim sim;
    sim.init(root);
    sim.nar.close(sim.w);
    World& w = sim.w;
    Tech* tech = nullptr;
    for (auto& t : w.war.techs) if (t.id == "jet_engine") tech = &t;   // 150 天的大课题
    CHECK(tech != nullptr, "有喷气发动机这个课题");
    if (!tech) return;
    tech->active = true;
    const double base = WarSim::research_odds(w, *tech);
    CHECK(base > 0.15 && base < 0.95, "大课题的把握既不是十拿九稳，也不是毫无希望");
    CHECK(WarSim::research_band(base) == "多半能成" || WarSim::research_band(base) == "五五开", "把握只给档位词");
    Tech rushed = *tech;
    rushed.rushed = 1;
    CHECK(WarSim::research_odds(w, rushed) < base, "红签催办是赶工：把握下降");
    Person* lindemann = w.person("lindemann");
    CHECK(lindemann && lindemann->trust >= 60, "科学顾问林德曼在");
    if (lindemann) {
        const double trust = lindemann->trust;
        lindemann->trust = 20;
        CHECK(WarSim::research_odds(w, *tech) < base, "林德曼不再信任你：把握下降");
        lindemann->trust = trust;
    }

    // 做到头，掷骰失败：退回四分之一进度，记一次失败，方案压一阵
    tech->progress = 0.999;
    { auto r = w.rng; while (r.uniform() < 0.95) {} w.rng = r; }   // 钉成必然失败
    WarSim::advance_research(w, *tech, 1);
    CHECK(!tech->active && !tech->done && tech->failed == 1 && std::fabs(tech->progress - 0.25) < 1e-9 &&
          tech->retry_day > w.day && !tech->failure_note.empty() && w.toasts.back().find("科研受挫") != std::string::npos,
          "失败的课题：退回四分之一进度、记下原因、给出再提的日子");
    CHECK(!WarSim::start_research(w, "jet_engine"), "冷却期内不能再立项");
    std::string err;
    CHECK(!sim.propose("research", "tech=jet_engine", 0, &err) && err.find("失败过") != std::string::npos, "冷却期内的科研提案被拒并说明原因");
    CHECK(WarSim::research_odds(w, *tech) > base, "失败过的课题改过方案：把握更高");
    const Json rs = sim.snapshot()["war"]["research"];
    bool listed = false, banded = false;
    for (auto& f : rs["failed"].items()) if (f["id"].str() == "jet_engine" && f["failed"].i() == 1 && !f["note"].str().empty()) listed = true;
    for (auto& a : rs["available"].items())
        if (a["id"].str() == "jet_engine") banded = !a["band"].str().empty() && a["retry_in"].i() > 0 && !a["note"].str().empty();
    CHECK(listed && banded && !rs.has("odds"), "快照给出失败清单、再提倒计时与档位，不给精确概率");
    w.day = tech->retry_day;
    CHECK(WarSim::start_research(w, "jet_engine"), "冷却期过后可以再立项");
    const Json saved = sim.to_json();
    const int failed = tech->failed;
    CHECK(sim.from_json(saved) && tech->failed == failed && tech->active && tech->retry_day == w.day, "失败记录与再提日期入档");
}

static void test_v4_war(const std::string& root) {
    std::printf("[v4 war bulletin, directive and deployment]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    sim.nar.close(world);
    world.day = parse_date("1940-05-15");
    sim.start_day();
    WarSim::tick(world);
    WarSim::report_battles(world);
    const auto battle_state = sim.snapshot();
    CHECK(battle_state["bulletin"]["casualties_today"].i() > 0 && battle_state["bulletin"]["sunk_today_kt"].num() > 0 &&
          !battle_state["bulletin"]["active_battles"].items().empty(), "sea and front operations produce a dated bulletin");
    CHECK(battle_state["bulletin"]["territory_changes"].items().size() >= 2 && world.war.region("nl_west")->controller == "GER", "campaign captures are recorded");
    CHECK(battle_state["directive"]["steps"].items().size() == 3 && !battle_state["directive"]["why"].str().empty(), "directive publishes three actionable steps");
    auto* region = world.war.region("nl_west");
    for (int turn = 0; turn < 15; ++turn) world.change_controller(*region, turn % 2 == 0 ? "GBR" : "GER");
    CHECK(world.war.territory_changes.size() == 12 && !world.war.territory_changes.back().fell &&
          world.war.territory_changes.back().summary.find("光复") != std::string::npos, "same-day recaptures are retained and history is capped");
    world.hours_left = 4;
    const auto air = world.war.air_superiority;
    CHECK(sim.redeploy("air", "home", "middle_east", 2, nullptr) && world.war.deployed("home")->air == 10 &&
          world.war.air_superiority < air && world.hours_left == 3 && world.war.in_transit.front().arrival == world.day + 4, "air leaves home immediately and reaches the destination in four days");
    CHECK(sim.redeploy("escorts", "atlantic", "home", 4, nullptr) && world.war.deployed("atlantic")->escorts == 14, "escorts are removed while in transit");
    const Json saved = sim.to_json();
    CHECK(sim.from_json(saved) && world.war.in_transit.size() == 2 && world.war.territory_changes.size() == 12 && world.war.casualties_total > 0,
          "active transfers, territory and cumulative casualties survive a round trip");
    World baseline = world;
    baseline.war.deployed("atlantic")->escorts = 18;
    const auto casualties = world.war.casualties_today;
    ++world.day;
    baseline.day = world.day;
    WarSim::tick(world); WarSim::tick(baseline);
    CHECK(world.war.sunk_today_kt > baseline.war.sunk_today_kt && world.war.wk_sunk > baseline.war.wk_sunk, "stripping escorts worsens daily and rolling weekly shipping losses");
    CHECK(world.war.previous_bulletin_day == world.day - 1 && world.war.casualties_yesterday == casualties, "yesterday's casualty figures survive the daily report rollover");
    world.day += 3;
    const double readiness = world.war.theater("middle_east")->readiness;
    WarSim::tick_deployment(world);
    CHECK(world.war.in_transit.empty() && world.war.deployed("middle_east")->air == 5 && world.war.theater("middle_east")->readiness > readiness,
          "arrivals increase destination resources and readiness");
    world.day = parse_date("1940-09-15");
    world.set_flag("battle_of_britain");
    world.set_flag("blitz");
    WarSim::tick(world);
    CHECK(world.war.civilian_today > 0 && world.war.civilian_total >= world.war.civilian_today && world.war.enemy_losses_today > 0,
          "actual air raids update civilian and air losses");
    world.day = parse_date("1942-07-04");
    WarSim::tick(world);
    CHECK(world.flag("pq17") && world.war.sunk_today_kt >= 600, "yearly campaign convoy losses feed the same bulletin as simulated sinkings");
}

static void test_v4_politics(const std::string& root) {
    std::printf("[v4 deals, gambits and temperament]\n");
    Sim sim;
    sim.init(root);
    auto& world = sim.w;
    sim.nar.close(world);
    world.set_stat("political_capital", 60);
    world.hours_left = 12;
    world.mind.ep.label = "euthymia";
    world.mind.activation = 0.55;
    auto* bevin = world.person("bevin");
    auto* halifax = world.person("halifax");
    auto* pound = world.person("pound");
    CHECK(bevin && halifax && pound, "cabinet fixtures exist");
    if (!bevin || !halifax || !pound) return;
    const double resistance = sim.proposal_resist("production");
    const double bevin_trust = bevin->trust;
    CHECK(sim.cabinet_deal("bevin", "labour_budget", nullptr) && bevin->trust > bevin_trust &&
          sim.proposal_resist("production") <= std::max(0.0, resistance - 12), "a signed deal buys ten days of backing immediately");
    const double stress = world.mind.day_stress;
    CHECK(sim.cabinet_deal("halifax", "navy_escort", nullptr) && world.mind.day_stress == stress + 5 &&
          !sim.cabinet_deal("bevin", "air_priority", nullptr), "disliked cabinet bargaining adds stress and the promise cap is two");
    CHECK(sim.use_action_slip("production", "inf_eq", nullptr) && world.cabinet_deals.front().fulfilled && bevin->trust >= bevin_trust + 12, "matching production action fulfills a promise");
    CHECK(sim.from_json(sim.to_json()) && world.cabinet_deals.size() == 2 && world.cabinet_deals.front().fulfilled, "deal status persists");
    halifax = world.person("halifax");
    pound = world.person("pound");
    const double trust = halifax->trust;
    const double resentment = halifax->resentment;
    const double unity = world.stat("cabinet_unity");
    world.day += 14;
    sim.start_day();
    CHECK(world.cabinet_deals.back().broken && halifax->trust == trust - 15 && halifax->resentment == resentment + 18 &&
          world.stat("cabinet_unity") == unity - 5, "unfulfilled promise applies all three penalties at the deadline");
    CHECK(!sim.launch_gambit("norway_raid", nullptr), "ordinary mood cannot launch a gambit");
    world.mind.ep.label = "hypomania";
    world.phase = 2;   // 奇谋要在傍晚或深夜发
    const double chief_trust = pound->trust;
    const double debt = world.mind.sleep_debt;
    CHECK(sim.gambits_snapshot().items().size() == 4 && sim.gambits_snapshot().items().front()["available"].boolean() &&
          sim.launch_gambit("norway_raid", nullptr) && pound->trust < chief_trust && world.mind.sleep_debt > debt &&
          !sim.launch_gambit("norway_raid", nullptr), "hypomania unlocks gambits with real costs and cooldown");
    auto* clementine = world.person("clementine");
    CHECK(clementine && sim.churchill_feel(*clementine) == "favored" && sim.churchill_feel(*halifax) == "disliked", "character affinities are exposed consistently");
    world.mind.ep.label = "euthymia";
    world.mind.day_stress = 12;
    CHECK(sim.person_action("clementine", "letter") && world.mind.day_stress < 9, "favored company gives extra relief on a real person action");
    BoxItem memo;
    memo.id = "sub_press";
    memo.from = halifax->short_name;
    memo.options = {{"statement", "声明", "", ""}};
    world.box = {memo};
    world.mind.ep.label = "mania";
    const auto option = sim.snapshot()["box"].items().front()["options"].items().front();
    const double before = world.mind.day_stress;
    CHECK(option["tone"].str() == "polite" && option["mood_fit"].str() == "clash" && !option["mood_fit_note"].str().empty() &&
          sim.decide_box(memo.id, "statement") && world.mind.day_stress == before + 8 && world.diary_today.back().find("违心憋火") != std::string::npos,
          "manic polite compromise shows the clash and records increased stress");
    memo.options = {{"brief", "直言", "", ""}};
    world.box = {memo};
    world.mind.ep.label = "depression";
    const double energy = world.body.energy;
    CHECK(sim.decide_box(memo.id, "brief") && std::abs(world.body.energy - energy + 0.04) < 1e-8, "bold decisions in depression cost extra energy");
}

static Json find_json_id(const Json& rows, const std::string& id) {
    for (const auto& row : rows.items()) if (row["id"].str() == id) return row;
    return {};
}

static void test_v5_orders_and_cabinet(const std::string& root) {
    std::printf("[v5 红盒子、战区训令与本人]\n");
    Sim sim;
    CHECK(sim.init(root), "启动测试世界");
    auto& w = sim.w;
    w.hours_left = 6;
    const auto snapshot = sim.snapshot();
    const auto home = find_json_id(snapshot["war"]["theaters"], "home");
    CHECK(!home["has_contact"].boolean() && home["enemy_strength"].num() == 0 &&
          home["allowed_postures"].items().size() == 4 && !home["region_ids"].items().empty(), "本土快照实时提供战区和四档姿态");
    CHECK(find_json_id(home["allowed_postures"], "defend")["enabled"].boolean() &&
          find_json_id(home["allowed_postures"], "hold")["enabled"].boolean() &&
          !find_json_id(home["allowed_postures"], "attack")["enabled"].boolean() &&
          !find_json_id(home["allowed_postures"], "retreat")["enabled"].boolean(), "本土无接敌时仅可防空整备和全国戒备");
    const auto atlantic = find_json_id(snapshot["war"]["theaters"], "atlantic");
    CHECK(atlantic["is_naval"].boolean() && atlantic["unit_label"].str() == "18 支护航舰队" &&
          !find_json_id(atlantic["allowed_postures"], "attack")["enabled"].boolean(), "大西洋使用护航编队并验证猎潜兵力");

    std::string err;
    CHECK(!sim.set_posture("home", "all_out", &err) && !err.empty() && w.hours_left == 6,
          "本土旧攻势指令拒绝且不扣工作时间");
    CHECK(sim.set_posture("home", "hold", &err) && w.hours_left == 5, "本土全国戒备走正常指令入口");
    w.set_flag("war_france_lost");
    for (auto& unit : w.war.units)
        if (WarSim::theater_of(unit.region) == "france") unit.active = false;
    auto* france = w.war.theater("france");
    const auto withdrawn = WarSim::theater_snapshot(w, *france);
    CHECK(withdrawn["threat_level"].str() == "vacant" && !withdrawn["has_contact"].boolean() &&
          std::none_of(withdrawn["allowed_postures"].items().begin(), withdrawn["allowed_postures"].items().end(),
                       [](const Json& row) { return row["enabled"].boolean(); }), "撤空后的法国锁定全部姿态");
    CHECK(!WarSim::set_posture(w, "france", "defend") && !WarSim::reaffirm_order(w, "france"),
          "撤空后拒绝地图训令和重申");
    auto* middle_east = w.war.theater("middle_east");
    middle_east->control = 0.85;
    CHECK(!WarSim::set_posture(w, "middle_east", "retreat"), "优势战区不可撤退");
    middle_east->control = 0.50;
    CHECK(WarSim::set_posture(w, "middle_east", "retreat"), "控制走低后可以撤退");

    CHECK(WarSim::reaffirm_order(w, "home"), "首次重申旧令");
    BoxItem orders;
    orders.id = "sub_orders_home"; orders.title = "本土候命";
    orders.options = {{"keep", "维持", "", "war.order home"}};
    w.box.push_back(orders);
    auto verify_options = [&](const Json& options) {
        std::set<std::string> pros, cons, tones;
        CHECK(options.items().size() == 3, "战区呈文有三条互斥选项");
        for (const auto& option : options.items()) {
            CHECK(pros.insert(option["pros"].dump()).second && cons.insert(option["cons"].dump()).second &&
                  tones.insert(option["tone"].str()).second, "同呈文内赞成方、反对方和语气各自有区分");
            CHECK(!option["impact"].items().empty(), "每项都有结构化效果");
            for (const auto& impact : option["impact"].items())
                CHECK(!impact["text"].str().empty() && (impact["dir"].str() == "up" ||
                      impact["dir"].str() == "down" || impact["dir"].str() == "neutral"), "效果文本及方向符合契约");
        }
    };
    auto options = find_json_id(sim.snapshot()["box"], orders.id)["options"];
    verify_options(options);
    const auto keep = find_json_id(options, "keep");
    CHECK(keep["disabled"].boolean() && keep["disabled_reason"].str().find("60天") != std::string::npos,
          "冷却中的旧训令保留禁用原因");
    const auto saved = sim.to_json();
    const auto saved_keep = find_json_id(find_json_id(saved["box"], orders.id)["options"], "keep");
    CHECK(saved_keep["disabled"].boolean() && saved_keep["impact"].dump() == keep["impact"].dump(), "禁用原因与结构化效果入档");
    CHECK(sim.from_json(saved) && w.war.theater("home")->reaffirm_cooldown(w.day) == 60, "旧令冷却从存档还原");
    w.set_stat("political_capital", 15);
    w.hours_left = 6;
    const double fighters = w.war.fighters;
    CHECK(sim.decide_box(orders.id, "reinforce", &err) && w.stat("political_capital") == 13 &&
          w.war.fighters == fighters - 30, "批准增援实扣两点政治资本和三十架战机");
    CHECK(w.war.theater("home")->posture == "hold", "增援保留现行战区姿态");
    BoxItem offensive;
    offensive.id = "sub_offensive_middle_east";
    w.box.push_back(offensive);
    w.war.theater("middle_east")->readiness = 0.44;
    auto low_ready = find_json_id(sim.snapshot()["box"], offensive.id);
    verify_options(low_ready["options"]);
    CHECK(find_json_id(low_ready["options"], "attack")["disabled"].boolean(), "准备不足时红盒子也拒绝批准攻势");
    w.war.theater("middle_east")->readiness = 0.45;
    const auto ready = find_json_id(sim.snapshot()["box"], offensive.id);
    CHECK(!find_json_id(ready["options"], "attack")["disabled"].boolean() &&
          sim.decide_box(offensive.id, "attack", &err) && w.war.theater("middle_east")->posture == "attack",
          "达到门槛且接敌时红盒子可以批准攻势");

    BoxItem generic;
    generic.id = "test_memo"; generic.from = "内阁秘书处";
    generic.options = {{"accept", "同意", "", "stat.public += 2\nmind.stress -= 3"},
                       {"decline", "拒绝", "", "stat.commons -= 1"}};
    sim.prepare_submission(generic);
    CHECK(generic.options[0].pros != generic.options[1].pros && generic.options[0].cons != generic.options[1].cons &&
          (generic.options[0].impact == decltype(BoxOption::impact){{"民心 +2", "up"}, {"压力 −3", "up"}}) &&
          generic.options[1].impact.front().second == "down", "通用 DSL 生成胶囊并区分通用呈文选项");

    const auto self = find_json_id(sim.snapshot()["people"], "churchill");
    const auto hours = w.hours_left;
    const auto toasts = w.toasts.size();
    CHECK(self["churchill_feel"].str() == "self" && self["churchill_feel_zh"].str() == "本人", "丘吉尔快照标为本人");
    CHECK(!sim.cabinet_deal("churchill", "air_priority", &err) && err == "不能与自己做政治交易" &&
          !sim.person_action("churchill", "talk", &err) && w.hours_left == hours && w.toasts.size() == toasts &&
          w.cabinet_deals.empty(), "自交易和自互动拒绝且没有后续效果");
}

static void test_v5_battle_interventions(const std::string& root) {
    std::printf("[v5 战地干预]\n");
    Sim sim;
    sim.init(root);
    auto& w = sim.w;
    w.hours_left = 4;
    w.action_slips_left = 2;
    WarSim::report_battles(w);
    const std::string id = "battle_sea_atlantic_north";
    const auto battle = find_json_id(w.war.active_battles, id);
    CHECK(battle["region_id"].str() == "sea_atlantic_north" && battle["kind"].str() == "sea" &&
          battle["theater_id"].str() == "atlantic", "海战挂在地图中的北大西洋海区");
    CHECK(battle["intensity"].type == Json::Num && battle["intensity"].num() >= 0.2 && battle["intensity"].num() <= 1 &&
          !battle["intensity_key"].str().empty() && battle["allied_power"].i() + battle["axis_power"].i() == 100 &&
          !battle["note"].str().empty() && !battle["modifiers"].items().empty() &&
          !battle["attacker_name"].str().empty() && !battle["defender_name"].str().empty() &&
          !battle["allied_loss_today"].str().empty() && !battle["axis_loss_today"].str().empty() &&
          battle["interventions"].items().size() == 3, "交战战报包含战力、损失和三种干预");
    CHECK(!sim.battle_intervene(id, "home", "air_support") && !sim.battle_intervene(id, "atlantic", "other") &&
          w.hours_left == 4, "指令验证交战归属及干预类型");
    const auto fighters = w.war.fighters;
    CHECK(sim.battle_intervene(id, "atlantic", "air_support") && w.hours_left == 3 && w.war.fighters == fighters - 25 &&
          find_json_id(w.war.active_battles, id)["allied_power"].num() > battle["allied_power"].num(),
          "空中干预消耗时间与库存并即时提高海战战力");
    const double capital = w.stat("political_capital");
    const double readiness = w.war.theater("atlantic")->readiness;
    CHECK(sim.battle_intervene(id, "atlantic", "rush_supply") && w.hours_left == 3 && w.action_slips_left == 1 &&
          w.stat("political_capital") == capital - 1 && w.war.theater("atlantic")->readiness >= readiness + 0.099,
          "急运补给扣红签和资本并立即恢复准备");
    CHECK(sim.battle_intervene(id, "atlantic", "hold_order") && w.war.theater("atlantic")->posture == "hold" &&
          w.hours_left == 2, "死守电令立即生效");
    CHECK(sim.from_json(sim.to_json()), "战地干预状态可以读档");
    auto* theater = w.war.theater("atlantic");
    CHECK(theater && theater->battle_boost_days == 5 && std::abs(theater->battle_boost_val - 0.25) < 0.001 &&
          theater->intervene_cd.size() == 3, "三类干预的独立冷却与叠加效果入档");
    w.day += 4;
    w.hours_left = 3;
    CHECK(!sim.battle_intervene(id, "atlantic", "air_support") && w.hours_left == 3, "四天时仍在冷却且无扣费");
    ++w.day;
    WarSim::refresh_battle_boost(*theater, w.day);
    CHECK(theater->battle_boost_val == 0 && theater->battle_boost_days == 0 &&
          sim.battle_intervene(id, "atlantic", "air_support"), "第五天效果到期且可再次下令");

    auto legacy = sim.to_json();
    for (auto& item : legacy["war"]["theaters"].a)
        if (item["id"].str() == "atlantic") item["posture"] = "all_out";
    CHECK(sim.from_json(legacy) && w.war.theater("atlantic")->posture == "attack", "旧存档全面攻势迁移至主动攻势");
}

static void test_v5_deployment_pressure(const std::string& root) {
    std::printf("[v5 护航与关键战区结算]\n");
    Sim sim;
    sim.init(root);
    auto& w = sim.w;
    w.day = parse_date("1942-05-10");
    w.phase = 0;
    w.war.u_boats = 55;
    w.war.deployed("atlantic")->escorts = 16;
    auto* theater = w.war.theater("middle_east");
    theater->control = 0.181;
    w.war.deployed("middle_east")->air = 0;
    w.war.deployed("middle_east")->divisions = 0;
    World reinforced = w;
    auto* supported = reinforced.war.theater("middle_east");
    CHECK(WarSim::set_posture(reinforced, "middle_east", "hold"), "接敌时可以下达死守训令");
    reinforced.war.deployed("middle_east")->air = 8;
    reinforced.war.deployed("middle_east")->divisions = 9;
    supported->intervene_cd["air_support"] = w.day + 5;
    reinforced.war.deployed("atlantic")->escorts = 32;
    const double will = w.stat("national_will");
    WarSim::tick(w);
    WarSim::tick(reinforced);
    CHECK(w.war.sunk_today_kt > reinforced.war.sunk_today_kt * 3, "护航缺口使商船沉没显著加快");
    CHECK(w.flag("suez_lost") && w.war.region("eg_canal")->controller == "GER" && w.stat("national_will") <= will - 15 &&
          !reinforced.flag("suez_lost"), "弱势防线丢失苏伊士，增援和死守守住运河");
    CHECK(supported->control > theater->control &&
          reinforced.war.theater_losses_today["middle_east"].first < w.war.theater_losses_today["middle_east"].first,
          "调防和干预压低战区伤亡并维持控制度");

    w.war.tonnage = 8;
    w.war.atlantic_shortage_days = 58;
    ++w.day;
    WarSim::tick(w);
    sim.check_endings();
    CHECK(w.war.atlantic_shortage_days == 59 && w.ending.empty() && w.war.raw_eff < 0.55, "断供前一日压低工业且未触发结局");
    ++w.day;
    WarSim::tick(w);
    sim.check_endings();
    CHECK(w.war.atlantic_shortage_days == 60 && w.ending == "ending_starvation", "连续六十天低于九百万吨触发断供失败");
}

static void test_hard_mode(const std::string& root) {
    std::printf("[难度与全难度统一海狮沦陷/反攻剧情、情绪波动]\n");

    // 1) difficulty 存档/读档往返 + 老存档默认回退 standard
    {
        Sim hard_sim;
        hard_sim.init(root, 42, nullptr, false, "hard");
        CHECK(hard_sim.w.is_hard() && hard_sim.w.difficulty == "hard", "困难模式初始化生效");
        Json saved = hard_sim.to_json();

        Sim loaded;
        loaded.init(root, 42, nullptr, false, "standard");
        CHECK(loaded.from_json(saved) && loaded.w.is_hard(), "困难模式存档读档保留 difficulty=hard");

        Json legacy = saved;
        std::erase_if(legacy.o, [](const auto& kv) { return kv.first == "difficulty"; });
        Sim legacy_loaded;
        legacy_loaded.init(root, 42, nullptr, false, "hard");
        CHECK(legacy_loaded.from_json(legacy) && !legacy_loaded.w.is_hard() && legacy_loaded.w.difficulty == "standard",
              "老存档缺少 difficulty 字段时回退 standard");
    }

    // 2) 全难度统一由局面驱动：普通模式打崩同样分阶段沦陷，伦敦失守政府北迁+主和派逼宫，苏格兰失守才亡国
    for (const std::string& diff : {std::string("standard"), std::string("hard")}) {
        Sim sim;
        sim.init(root, 77, nullptr, false, diff);
        auto& w = sim.w;
        w.day = parse_date("1940-09-18");
        w.set_flag("sealion_launched");
        w.flag_day["sealion_launched"] = w.day;
        w.war.air_superiority = 0.20;
        w.war.deployed("home")->divisions = 0;
        w.war.deployed("home")->air = 0;
        for (auto& p : w.war.production) if (p.id == "inf_eq") p.stock = 0;
        for (auto& u : w.war.units) {
            if (u.owner == "GBR" && u.type != "fleet") u.active = false;
        }
        for (auto& r : w.war.regions) r.fort = 0;

        WarSim::tick(w);  // stage 0 -> 1 (uk_southeast)
        CHECK(w.war.region("uk_southeast")->controller == "GER" && !w.flag("britain_divided") && !w.flag("uk_fallen"),
              "海狮第一阶段仅失守英格兰东南");

        bool saw_divided_without_fallen = false;
        for (int i = 1; i <= 24; ++i) {
            ++w.day;
            WarSim::tick(w);
            if (w.flag("britain_divided") && !w.flag("uk_fallen")) {
                saw_divided_without_fallen = true;
            }
            if (w.flag("uk_fallen")) break;
        }
        CHECK(saw_divided_without_fallen, "伦敦失守后进入政府北迁与主和派逼宫危局而不直接亡国");
        CHECK(w.flag("uk_fallen") && w.war.region("uk_scotland")->controller == "GER",
              "推进至苏格兰沦陷后触发 uk_fallen");
    }

    // 3) 本土反攻逐阶段光复并彻底击退登陆（以困难模式校验）
    {
        Sim sim;
        sim.init(root, 88, nullptr, false, "hard");
        auto& w = sim.w;
        w.day = parse_date("1940-09-20");
        w.set_flag("sealion_launched");
        w.flag_day["sealion_launched"] = w.day;
        w.war.region("uk_southeast")->controller = "GER";
        w.war.region("uk_east")->controller = "GER";
        w.war.region("uk_southwest")->controller = "GER";
        w.war.region("uk_london")->controller = "GER";
        w.set_flag("britain_divided");
        w.war.air_superiority = 0.85;
        w.war.theater("home")->posture = "attack";
        w.war.deployed("home")->divisions = 18;
        w.war.deployed("home")->air = 12;
        for (auto& u : w.war.units) {
            if (u.owner == "GBR" && u.type != "fleet") {
                u.active = true;
                u.strength = 3.0;
            }
        }
        for (int i = 1; i <= 20; ++i) {
            ++w.day;
            WarSim::tick(w);
            if (w.flag("sealion_repelled")) break;
        }
        CHECK(w.flag("sealion_repelled") && !w.flag("sealion_launched") && !w.flag("britain_divided"),
              "本土战力占优时可逐阶段光复并击退海狮登陆");
        CHECK(w.war.region("uk_london")->controller == "GBR" && w.war.region("uk_southeast")->controller == "GBR",
              "反攻成功后伦敦与东南滩头恢复英方控制");
    }

    // 4) 困难模式情绪日波动幅度显著大于标准模式
    {
        Sim std_sim, hard_sim;
        std_sim.init(root, 123, nullptr, false, "standard");
        hard_sim.init(root, 123, nullptr, false, "hard");
        double std_swing = 0.0, hard_swing = 0.0;
        for (int d = 0; d < 60; ++d) {
            double pv_s = std_sim.w.mind.valence;
            double pv_h = hard_sim.w.mind.valence;
            bool stress_wave = (d / 6) % 2 == 0;
            DayInputs in;
            in.stress = stress_wave ? 26.0 : 4.0;
            in.positive = stress_wave ? 0.0 : 18.0;
            in.sleep_hours = stress_wave ? 5.0 : 6.5;
            MindEngine::step_day(std_sim.w, in);
            MindEngine::step_day(hard_sim.w, in);
            std_swing += std::fabs(std_sim.w.mind.valence - pv_s);
            hard_swing += std::fabs(hard_sim.w.mind.valence - pv_h);
        }
        CHECK(hard_swing > std_swing * 1.25, "困难模式 60 天情绪累计波动幅度显著大于标准模式");
    }
}

// 撤退的师不凭空消失：进整补池，保留员额与骨干，装备丢光；整补够了就归建。
static void test_v6_retreat_and_refit(const std::string& root) {
    std::printf("[v6 撤退与整补]\n");
    Sim sim;
    sim.init(root);
    World& w = sim.w;
    Unit* target = nullptr;
    for (auto& u : w.war.units)
        if (u.active && u.owner == "GBR" && u.type != "fleet" && u.region == "fr_north") { target = &u; break; }
    CHECK(target != nullptr, "法国北部有英军师");
    if (!target) return;
    const double men0 = target->strength, exp0 = target->exp, eq0 = target->equipment;
    Logistics::retreat_unit(w, *target, "fr_north");
    CHECK(target->state == "refit" && starts_with(target->region, "uk_"), "撤下来的师进本土整补池");
    CHECK(target->strength < men0 && target->strength >= men0 * 0.6, "保留 60% 以上的员额");
    CHECK(target->equipment <= eq0 * 0.6, "丢掉四成以上的装备");
    CHECK(target->exp == exp0, "骨干（经验）原样保留");
    CHECK(w.war.retreated_divisions == 1 && Logistics::refit_divisions(w) >= 1, "撤下师数与整补池记账");
    // 整补：吃装备库存与人力池，补满就归建
    for (auto& p : w.war.production)
        if (p.id == "inf_eq") p.stock = 20000;
    const double stock0 = w.war.production.front().stock;
    for (int i = 0; i < 60 && target->state == "refit"; ++i) { ++w.day; Logistics::daily(w); }
    CHECK(target->state == "front", "整补完成后重新列入战斗序列");
    CHECK(target->strength >= 0.94 && target->equipment >= 0.89, "员额与装备补到位");
    CHECK(w.war.production.front().stock < stock0, "整补吃掉装备库存");
}

// 伤亡拆成四个去向；抚恤金真的从国库出。
static void test_v6_casualty_split(const std::string& root) {
    std::printf("[v6 伤亡去向与抚恤]\n");
    Sim sim;
    sim.init(root);
    World& w = sim.w;
    const double treasury0 = Logistics::treasury(w);
    Logistics::record_casualties(w, "home", 1000, 600, "land");
    const CasualtySplit s = w.war.split_today;
    CHECK(s.total() == 1000, "四个去向加起来等于伤亡总数");
    CHECK(s.killed > 0 && s.wounded > 0 && s.captured > 0 && s.missing > 0, "阵亡/负伤/被俘/失踪都有数");
    CHECK(w.war.hospital == s.wounded, "伤员进医院");
    CHECK(w.war.pows_ours == s.captured, "被俘者进战俘营");
    CHECK(w.war.missing_ours == s.missing, "失踪者立案待查");
    CHECK(w.war.dependents > 0, "阵亡者留下遗属");
    CHECK(w.war.enemy_split_today.total() == 600 && w.war.pows_theirs > 0, "敌军伤亡同样拆分，敌俘入账");
    CHECK(Logistics::treasury(w) < treasury0, "一次性阵亡抚恤从国库扣");
    // 一个月后发遗属抚恤；出院后一部分归队、一部分领伤残抚恤
    const double before = Logistics::treasury(w);
    w.day = (w.day / 30 + 1) * 30;
    Logistics::daily(w);
    CHECK(w.war.pension_monthly > 0 && Logistics::treasury(w) < before + 0.2, "遗属抚恤按月从国库扣");
    const double pool0 = w.stat("manpower");
    w.day += 60;
    Logistics::daily(w);
    CHECK(w.war.recovered_total > 0 && w.war.disabled > 0, "伤员出院：一部分康复归队，一部分永久伤残");
    CHECK(w.war.hospital == 0, "医院清空");
    CHECK(w.stat("manpower") > pool0, "康复者回到人力池");
}

// 补给线是登陆作战的生命线：船团被切，登陆部队的补给存量与战力一起垮。
static void test_v6_landing_supply(const std::string& root) {
    std::printf("[v6 登陆补给线]\n");
    Sim sim;
    sim.init(root);
    World& w = sim.w;
    Unit landing;
    landing.id = "test_landing"; landing.name = "测试登陆部队"; landing.type = "infantry";
    landing.owner = "GER"; landing.region = "uk_southeast"; landing.strength = 3.0;
    landing.amphibious = true; landing.active = true;
    w.war.units.push_back(landing);
    Logistics::daily(w);
    CHECK(w.war.landing_active && w.war.landing_supply > 8, "登陆部队带着随行补给上岸");
    const double factor0 = Logistics::landing_factor(w);
    // 玩家手里有牌：海空兵力越强，船团被切得越狠
    const double strike0 = w.war.landing_interdiction;
    if (auto* home = w.war.deployed("home")) home->air += 8;
    if (auto* atl = w.war.deployed("atlantic")) atl->escorts += 10;
    Logistics::daily(w);
    CHECK(w.war.landing_interdiction > strike0, "加派海空兵力加大对敌船团的打击");
    // 持续消耗：补给存量下降 → 战力系数下降 → 断粮
    int days = 0;
    while (!Logistics::landing_starved(w) && days < 90) { ++w.day; Logistics::daily(w); ++days; }
    CHECK(Logistics::landing_starved(w), "补给线被切断后登陆部队断粮");
    CHECK(Logistics::landing_factor(w) < factor0, "断粮后登陆部队战力衰减");
    CHECK(w.war.landing_supply < 1.0, "随行补给见底");
    // 我方战区的补给线同样是存量：切断后前线失血
    auto* line = w.war.supply_line("middle_east");
    CHECK(line != nullptr && line->stock > 0, "战区有补给存量");
    if (line) {
        line->stock = 0.5;
        w.war.tonnage = 6.0;
        for (int i = 0; i < 5; ++i) { ++w.day; Logistics::daily(w); }
        CHECK(line->status == 0.0 && line->cut_days > 0, "吨位见底时补给线中断并累计天数");
    }
}

// 胜败有别：同样 1,000 人阵亡，胜仗、僵持、败仗推高的厌战必须明显不同。
static void test_v7_outcome_weighting(const std::string& root) {
    std::printf("[v7 胜败有别]\n");
    // 同一个开局、同一个战区、同样 1,000 人伤亡；只改当日敌方损失
    auto run = [&](int enemy_losses) {
        Sim sim;
        sim.init(root);
        World& w = sim.w;
        w.war.theater_losses_today["home"] = {1000, enemy_losses};
        w.war.casualties_today = 1000;
        Logistics::record_casualties(w, "home", 1000, enemy_losses, "land");
        Logistics::reconcile(w);
        return w.stat("ww_delta_today");
    };
    const double win = run(2000);    // 敌我损失比 2.0：胜仗
    const double even = run(1000);   // 1.0：僵持
    const double lose = run(400);    // 0.4：败仗
    CHECK(win < even && even < lose, "胜仗 < 僵持 < 败仗：同样阵亡，败仗最伤民心");
    CHECK(lose > win * 3.0, "败仗的厌战远高于胜仗（不只是差一点）");
    CHECK(win > 0, "胜仗的牺牲仍然要还账，不能当成没死过人");

    // 撤退中的战区一律算败仗：哪怕敌方损失相当
    {
        Sim sim;
        sim.init(root);
        World& w = sim.w;
        Theater* t = w.war.theater("home");
        CHECK(t != nullptr, "本土战区存在");
        if (t) {
            t->posture = "retreat";
            w.war.theater_losses_today["home"] = {1000, 1000};
            w.war.casualties_today = 1000;
            Logistics::record_casualties(w, "home", 1000, 1000, "land");
            Logistics::reconcile(w);
            CHECK(static_cast<int>(std::lround(w.stat("ww_outcome"))) == 2, "下令撤退的战区算败仗");
            CHECK(static_cast<int>(std::lround(w.stat("ww_cause"))) == 5, "主因记为败仗");
            CHECK(w.stat("ww_delta_today") > even, "撤退中的伤亡比僵持更伤民心");
        }
    }
    // 海战：击沉了潜艇算胜仗，沉船多又一艘没打沉算败仗
    {
        Sim sim;
        sim.init(root);
        World& w = sim.w;
        w.war.sunk_today_kt = 0.02; w.war.submarines_sunk_today = 2;
        Logistics::record_casualties(w, "atlantic", 40, 0, "sea");
        Logistics::reconcile(w);
        const double sea_win = w.stat("ww_delta_today");
        Sim sim2;
        sim2.init(root);
        World& w2 = sim2.w;
        w2.war.sunk_today_kt = 0.12; w2.war.submarines_sunk_today = 0;
        Logistics::record_casualties(w2, "atlantic", 240, 0, "sea");
        Logistics::reconcile(w2);
        CHECK(sea_win < w2.stat("ww_delta_today"), "海战：击沉潜艇比光挨打少伤民心");
    }
    // 平民伤亡不受胜败影响：轰炸里死的就是死了
    {
        Sim sim;
        sim.init(root);
        World& w = sim.w;
        w.war.civilian_today = 300;
        w.war.theater_losses_today["home"] = {0, 5000};
        Logistics::reconcile(w);
        CHECK(static_cast<int>(std::lround(w.stat("ww_cause"))) == 2, "平民伤亡的主因不因前线胜仗而改");
    }
}

// 厌战：阵亡推高、单日增量封顶；平民伤亡比军人阵亡更伤民心。
static void test_v7_weariness_rise(const std::string& root) {
    std::printf("[v7 厌战上升与封顶]\n");
    Sim sim;
    sim.init(root);
    World& w = sim.w;
    const double start = w.stat("war_weariness");
    CHECK(start > 0 && start < 15, "开局厌战很低（1940 年 5 月刚宣战）");
    // 一天：1000 人伤亡（陆军拆分里约 240 人阵亡）
    w.war.casualties_today = 1000;
    Logistics::record_casualties(w, "home", 1000, 0, "land");
    Logistics::reconcile(w);
    const double after_small = w.stat("war_weariness");
    CHECK(after_small > start, "阵亡推高厌战");
    CHECK(w.stat("ww_delta_today") > 0, "今日变化为正");
    CHECK(static_cast<int>(std::lround(w.stat("ww_cause"))) == 1, "主因记为阵亡");
    // 一天：30 万人的灭顶之灾——单日增量仍然封顶
    ++w.day;
    w.war.split_today = CasualtySplit{}; w.war.split_recorded_today = 0; w.war.casualties_today = 300000;
    Logistics::record_casualties(w, "home", 300000, 0, "land");
    Logistics::reconcile(w);
    const double delta = w.stat("ww_delta_today");
    CHECK(delta > 0 && delta <= 1.2 + 1e-6, "单日增量封顶 1.2，一次战役不能把厌战顶满");
    CHECK(w.stat("war_weariness") <= 100 && w.stat("war_weariness") < after_small + 1.3, "厌战没有顶满");
    // 平民：同样 1000 人，轰炸的杀伤力高于前线阵亡
    Sim sim2;
    sim2.init(root);
    World& w2 = sim2.w;
    w2.war.civilian_today = 50;
    Logistics::reconcile(w2);
    const double civ = w2.stat("ww_delta_today");
    Sim sim3;
    sim3.init(root);
    World& w3 = sim3.w;
    w3.war.casualties_today = 50;
    Logistics::record_casualties(w3, "home", 50, 0, "land");
    Logistics::reconcile(w3);
    const double mil = w3.stat("ww_delta_today");
    CHECK(civ > mil, "平民伤亡推高厌战的权重高于军人阵亡");
    CHECK(static_cast<int>(std::lround(w2.stat("ww_cause"))) == 2, "主因记为平民");
    // 欠饷：抚恤发不出去时厌战额外加速
    Sim sim4;
    sim4.init(root);
    World& w4 = sim4.w;
    Logistics::reconcile(w4);
    const double calm = w4.stat("ww_delta_today");
    ++w4.day;
    w4.war.pension_arrears_days = 5;
    Logistics::reconcile(w4);
    CHECK(w4.stat("ww_delta_today") > calm + 0.1, "欠饷期间厌战加速");
    // 胜利旗标与自然衰减：没有任何伤亡的一天，厌战下降
    Sim sim5;
    sim5.init(root);
    World& w5 = sim5.w;
    const double s5 = w5.stat("war_weariness");
    Logistics::reconcile(w5);
    CHECK(w5.stat("war_weariness") < s5, "平静的日子厌战自然衰减");
    ++w5.day;
    w5.set_flag("battle_of_britain_won");
    Logistics::reconcile(w5);
    CHECK(w5.stat("ww_delta_today") < -1.0, "胜利大幅拉低厌战");
    CHECK(static_cast<int>(std::lround(w5.stat("ww_cause"))) == 4, "主因记为胜利");
}

// 厌战的后果：阈值分明的每日拖累。
static void test_v7_weariness_consequences(const std::string& root) {
    std::printf("[v7 厌战后果]\n");
    auto probe = [&](double weariness, double& d_public, double& d_opp, double& d_unity, double& stress) {
        Sim sim;
        sim.init(root);
        World& w = sim.w;
        w.set_stat("war_weariness", weariness);
        const double p0 = w.stat("public"), o0 = w.stat("opposition_threat"), u0 = w.stat("cabinet_unity");
        w.mind.day_stress = 0;
        Logistics::reconcile(w);
        d_public = w.stat("public") - p0;
        d_opp = w.stat("opposition_threat") - o0;
        d_unity = w.stat("cabinet_unity") - u0;
        stress = w.mind.day_stress;
    };
    double dp = 0, dops = 0, du = 0, st = 0;
    probe(10, dp, dops, du, st);
    CHECK(dp == 0 && dops == 0 && du == 0 && st == 0, "低于 30：没有任何拖累");
    probe(40, dp, dops, du, st);
    CHECK(dp < 0 && dops == 0 && du == 0, "30–50：轻微拖累民心，不动反对派与内阁");
    probe(60, dp, dops, du, st);
    CHECK(dp < 0 && dops > 0 && du == 0, "50–70：反对派每天抬升");
    probe(80, dp, dops, du, st);
    CHECK(dp < 0 && dops > 0 && du < 0 && st > 0, "70 以上：内阁分裂、首相承压");
    double dp1 = 0, dp2 = 0, dops1 = 0, dops2 = 0, du1 = 0, du2 = 0, st1 = 0, st2 = 0;
    probe(40, dp1, dops1, du1, st1);
    probe(80, dp2, dops2, du2, st2);
    CHECK(dp2 < dp1 && dops2 > dops1, "越高拖得越狠");
    // 快照里看得见
    Sim sim;
    sim.init(root);
    Logistics::reconcile(sim.w);
    const Json snap = Logistics::snapshot(sim.w);
    CHECK(snap.find("war_weariness") && snap.find("weariness_delta_today") && snap.find("weariness_top_cause"),
          "快照输出 war_weariness / weariness_delta_today / weariness_top_cause");
}

// 校准：1940 全年（像真人一样批红盒子、下训令）厌战时间序列，再接 1941。
static void test_v7_weariness_calibration(const std::string& root) {
    std::printf("[v7 厌战校准]\n");
    Sim sim;
    std::vector<std::string> errs;
    sim.init(root, 19400510ULL, &errs);
    World& w = sim.w;
    w.set_flag("skip_1940_end");
    std::printf("  %s  厌战 %.1f\n", date_str(w.day).c_str(), w.stat("war_weariness"));
    double peak = w.stat("war_weariness");
    std::string err;
    int guard = 0, last_dump = w.day;
    bool printed_1940 = false;
    double peak_1940 = peak;
    const int end_1940 = parse_date("1940-12-31"), end_1941 = parse_date("1941-12-31");
    while (w.ending.empty() && guard++ < 40000 && w.day < end_1941) {
        if (sim.nar.has_scene()) {
            while (sim.nar.next_page(w)) {}
            const auto& opts = sim.nar.active().options;
            std::string pick;
            for (auto& o : opts)
                if (!o.locked) { pick = o.id; break; }
            if (pick.empty()) { sim.nar.close(w); continue; }
            if (!sim.scene_choose(pick, &err)) sim.nar.close(w);
            continue;
        }
        for (size_t i = 0; i < w.box.size();) {
            BoxItem& b = w.box[i];
            if (b.read || b.options.empty()) { ++i; continue; }
            std::string pick = b.options[0].id;
            if (w.stat("political_capital") < 30) {
                pick.clear();
                for (auto& o : b.options)
                    if (o.effects.find("political_capital -=") == std::string::npos) { pick = o.id; break; }
            }
            if (pick.empty() || !sim.decide_box(b.id, pick, &err)) { ++i; continue; }
        }
        for (size_t i = 0; i < w.box.size(); ++i) {
            if (w.box[i].read || !w.box[i].options.empty() || w.box[i].scene.empty()) continue;
            if (sim.open_box(w.box[i].id, &err) && sim.nar.has_scene()) break;
        }
        if (w.phase == 0 && w.day % 3 == 0) {
            const auto* atlantic = w.war.deployed("atlantic");
            if (atlantic && atlantic->escorts < WarSim::escort_need(w) + 1)
                sim.redeploy("escorts", "home", "atlantic", 2, &err);
        }
        if (w.day % 10 == 0)
            for (auto& t : w.war.theaters) {
                if (t.foreign || t.control <= 0.1) continue;
                WarSim::set_posture(w, t.id, t.posture, &err);
            }
        const int before = w.day;
        sim.advance(nullptr);
        peak = std::max(peak, w.stat("war_weariness"));
        if (w.day - last_dump >= 30) {
            last_dump = w.day;
            std::printf("  %s  厌战 %.1f  累计阵亡 %d  平民 %d  欠饷 %d 天\n", date_str(w.day).c_str(),
                        w.stat("war_weariness"), w.war.split_total.killed, w.war.civilian_total,
                        w.war.pension_arrears_days);
        }
        if (before == end_1940 && !printed_1940) { printed_1940 = true; peak_1940 = peak; std::printf("  —— 1940 全年峰值 %.1f ——\n", peak); }
    }
    std::printf("  结束于 %s  峰值 %.1f  结局: %s\n", date_str(w.day).c_str(), peak, w.ending.empty() ? "（未结束）" : w.ending.c_str());
    CHECK(peak_1940 >= 55 && peak_1940 <= 80, "1940 全年峰值落在 55–80");
    CHECK(peak < 95, "1941 也不贴 100");
    CHECK(w.ending.empty(), "1940–41 不出现因厌战导致的强制结局");
}

int main(int argc, char** argv) {
    std::string root = argc > 1 ? argv[1] : ".";
    test_modifiers(root);
    test_core();
    test_expr();
    test_classifier();
    test_monte_carlo();
    test_lint(root);
    test_cabinet(root);
    test_campaign(root);
    test_pressure(root);
    test_intel(root);
    test_war_stall(root);
    test_election_1945(root);
    test_loss_scale(root);
    test_intel_scene_crossref(root);
    test_readiness(root);
    test_echo(root);
    test_endings(root);
    test_restart_is_clean(root);
    test_offensive_tempo(root);
    test_phase_contract(root);
    test_people_and_pets(root);
    test_save_slots(root);
    test_red_box_contract(root);
    test_eastern_map(root);
    test_v2_crises(root);
    test_v2_desk(root);
    test_v2_styles_and_mind(root);
    test_v3_treatments(root);
    test_v3_personal_box(root);
    test_v4_policy(root);
    test_v4_slips(root);
    test_research_odds(root);
    test_v4_war(root);
    test_v4_politics(root);
    test_v5_orders_and_cabinet(root);
    test_v5_battle_interventions(root);
    test_v5_deployment_pressure(root);
    test_hard_mode(root);
    test_v6_retreat_and_refit(root);
    test_v6_casualty_split(root);
    test_v6_landing_supply(root);
    test_v7_outcome_weighting(root);
    test_v7_weariness_rise(root);
    test_v7_weariness_consequences(root);
    test_v7_weariness_calibration(root);
    std::printf("\n通过 %d，失败 %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
