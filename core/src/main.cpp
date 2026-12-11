// main.cpp — 入口：服务器 / 无头模拟 / 剧本检查
#include "net.hpp"

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace dh;

static std::string exe_dir() {
#ifdef _WIN32
    char buf[MAX_PATH];
    if (GetModuleFileNameA(nullptr, buf, MAX_PATH)) {
        std::string p = buf;
        size_t s = p.find_last_of("\\/");
        if (s != std::string::npos) return p.substr(0, s);
    }
#endif
    return ".";
}

static std::string find_root(const std::string& hint) {
    std::vector<std::string> cands;
    if (!hint.empty()) cands.push_back(hint);
    cands.push_back(".");
    cands.push_back("..");
    std::string ed = exe_dir();
    cands.push_back(path_join(ed, "../.."));
    cands.push_back(path_join(ed, ".."));
    for (auto& c : cands)
        if (file_exists(path_join(c, "content/data/people.json"))) return c;
    return hint.empty() ? "." : hint;
}

// 主动玩家：像真人一样用房间——批红盒子、下战区训令、调生产线、补科研、推国策、
// 每天用一次应对、花掉政权资本做外交与内阁行动。它和被动玩家的差距，就是这游戏
// 的"玩法"到底值多少钱。
static int g_campaign_actions = 0;
static bool g_lazy = false;
static bool g_no_propose = false;
static bool g_trace = false;
static bool g_humble = false;      // --humble：自大超过 0.45 就闭嘴（测"管住自己能不能赢大选"）
static int g_trace_step = 30;
static bool g_no_posture = false;  // --no-posture-propose：只关战区训令提案       // --trace：每月打一行战局/产线诊断   // --no-propose：只批呈文，从不下提案   // --lazy：每段只批一份、不核实情报、不下提案、不竞选、不用药
static std::string g_difficulty = "standard";  // --hard：至暗绝境困难模式
static int idle_phases = 0, idle_with_hours = 0, idle_anything = 0, with_box = 0, with_asm = 0, with_cab = 0, with_focus = 0;

static void active_turn(Sim& sim) {
    World& w = sim.w;
    std::string err;
    auto file_proposal = [&](const std::string& kind, const std::string& payload) {
        if (w.hours_left < 1 || w.stat("political_capital") < 35) return false;
        for (const auto& pending : w.proposals)
            if (pending.kind == kind && pending.payload == payload && (pending.created == w.day || pending.due > w.day)) return false;
        const Json preview = sim.proposal_preview(kind, payload);
        if (!preview["accepted"].boolean() || preview["queue_full"].boolean() ||
            w.stat("political_capital") - preview["cost"].i() < 30) return false;
        return sim.propose(kind, payload, 0, &err);
    };
    if (!g_lazy && !g_no_propose && w.phase == 0) {
        auto reinforce = [&](const std::string& id, const std::string& asset, int target, int home_reserve) {
            const auto* source = w.war.deployed("home");
            const auto* destination = w.war.deployed(id);
            if (!source || !destination) return;
            int existing = asset == "escorts" ? destination->escorts : asset == "air" ? destination->air : destination->divisions;
            int available = asset == "escorts" ? source->escorts : asset == "air" ? source->air : source->divisions;
            for (const auto& transfer : w.war.in_transit)
                if (transfer.to == id && transfer.asset == asset) existing += transfer.amount;
            const int amount = std::min({4, target - existing, available - home_reserve});
            if (amount > 0) sim.redeploy(asset, "home", id, amount, &err);
        };
        reinforce("atlantic", "escorts", WarSim::escort_need(w) + 2, 2);
        const bool home_crisis = w.flag("sealion_launched") || w.flag("britain_divided");
        if (home_crisis) {
            auto recall_home = [&](const std::string& from, const std::string& asset, int keep) {
                const auto* src = w.war.deployed(from);
                if (!src) return;
                int avail = asset == "air" ? src->air : src->divisions;
                int amt = std::min(4, avail - keep);
                if (amt > 0) sim.redeploy(asset, from, "home", amt, &err);
            };
            recall_home("middle_east", "divisions", 2);
            recall_home("mediterranean", "divisions", 2);
            recall_home("middle_east", "air", 2);
            recall_home("mediterranean", "air", 2);
        } else if (w.day >= parse_date("1941-01-15") && w.day <= parse_date("1942-11-07")) {
            reinforce("middle_east", "divisions", 8, 1);
            reinforce("mediterranean", "divisions", 6, 1);
            reinforce("middle_east", "air", 6, 6);
            reinforce("mediterranean", "air", 6, 6);
        }
        if (w.flag("overlord_landed") && !w.flag("reims_surrender")) reinforce("france", "air", 4, 3);
        if (w.stat("political_capital") >= (home_crisis ? 28 : 38)) {
            // 先把交战清单抄出来再迭代：battle_intervene 进去会重建 active_battles，
            // 原来那个数组当场释放——拿它接着迭代就是读已释放的内存，同一局两次跑结果会不一样。
            std::vector<std::pair<std::string, std::string>> battles;
            for (const auto& item : w.war.active_battles.items()) battles.emplace_back(item["theater_id"].str(), item["id"].str());
            for (const auto& [id, battle] : battles) {
                const auto* theater = w.war.theater(id);
                if (!theater) continue;
                const bool want_home = home_crisis && id == "home";
                const bool want_med = (id == "middle_east" || id == "mediterranean") &&
                                      WarSim::north_africa_offensive(w) && theater->control <= 0.60;
                if (!want_home && !want_med) continue;
                if (theater->readiness < 0.78 && sim.battle_intervene(battle, id, "rush_supply", &err)) break;
                if (sim.battle_intervene(battle, id, "air_support", &err)) break;
            }
        }
    }
    // 演说与竞选都有时段：下院演说在白天，炉边广播与竞选广播在傍晚，走访选区在白天。
    if (!g_lazy && !g_no_propose && w.day >= parse_date("1945-01-01") && w.stat("political_capital") >= 65) {
        if (w.phase == 1 && w.stat("commons") < 68) sim.pm_speech("defiant", &err);
        else if (w.phase == 2 && w.stat("public") < 72) sim.pm_speech("warmth", &err);
    }
    if (!g_lazy && sim.campaign_active() && w.stat("political_capital") > 15 && !w.stat("campaign_acted_today")) {
        bool did = false;
        if (w.mind.hubris > (g_humble ? 0.40 : 0.75) && w.hours_left >= 1) did = sim.campaign_action("silence", &err);
        else if (w.phase == 1 && w.hours_left >= 3) did = sim.campaign_action("tour", &err);
        else if (w.phase == 2 && w.hours_left >= 2) did = sim.campaign_action("broadcast", &err);
        if (did) ++g_campaign_actions;
    }
    // 红盒子：先批呈文（紧急的、期限近的优先），再点开待决的剧本场景
    {
        std::vector<std::string> order;
        for (auto& b : w.box) {
            if (b.options.empty()) continue;
            int pri = (b.urgent ? 0 : 10) + (b.due > 0 ? b.due - w.day : 30);
            order.push_back(std::to_string(pri) + "|" + b.id);
        }
        std::sort(order.begin(), order.end());
        if (g_lazy && w.phase != 0) order.clear();        // 懒人：每天只在第一段批一份
        else if (g_lazy && order.size() > 1) order.resize(1);
        for (auto& key : order) {
            std::string id = key.substr(key.find('|') + 1);
            for (auto& b : w.box) {
                if (b.id != id) continue;
                if (!b.options.empty()) {
                    // 主动玩家：资本低于 30 时只挑不花钱的批示，否则先攒着
                    std::string pick;
                    if (!g_lazy && b.id == "sub_chiefs" && w.stat("cabinet_unity") < 55 && w.stat("political_capital") >= 10)
                        pick = "convene";
                    if (!g_lazy && starts_with(b.id, "sub_personnel_") && w.stat("political_capital") >= 5)
                        pick = "persuade";
                    if (!g_lazy && b.id == "sub_divided_appeasers")
                        pick = w.stat("political_capital") >= 8 ? "crush" : "mobilize";
                    if (!g_lazy && b.id == "sub_us_emergency_aid")
                        pick = "accept";
                    for (const auto& option : b.options) {
                        if (!pick.empty()) break;
                        if (!sim.box_option_reason(b, option).empty()) continue;
                        if (starts_with(b.id, "sub_orders_") && option.id == "defend") {
                            const auto* theater = w.war.theater(b.id.substr(11));
                            if (theater && theater->posture == "defend" && theater->readiness > 0.75) continue;
                        }
                        if (starts_with(b.id, "sub_prod_") && option.id == "reallocate" &&
                            w.war.civilian_share - 2.0 / std::max(1, w.war.factories_total) < 0.16) continue;
                        // 主动玩家：资本低于 45 时只挑不花钱的批示，留出周转的余量
                        if (w.stat("political_capital") < 45 && option.effects.find("political_capital -=") != std::string::npos) continue;
                        // 管得住自己的那一位：自大已经偏高时，不挑"拍案强硬"的那条
                        if (g_humble && w.mind.hubris > 0.5 && (option.tone == "bold" || option.tone == "firm")) continue;
                        pick = option.id;
                        break;
                    }
                    // 勤勉的玩家不会因为"这一条不合心意"就整天不办公事：退而求其次，批一个此刻能批的。
                    // 怠政一天掉的资本（3 点起）比任何一份呈文的开支都贵。
                    if (pick.empty())
                        for (const auto& option : b.options)
                            if (sim.box_option_reason(b, option).empty()) { pick = option.id; break; }
                    if (pick.empty()) continue;   // 这份现在真批不了，看下一份
                    if (std::getenv("DH_LOG_SPEND")) {
                        for (auto& o : b.options)
                            if (o.id == pick && o.effects.find("political_capital") != std::string::npos)
                                std::printf("  [spend] %s %s | %s\n", date_str(w.day).c_str(), b.id.c_str(), o.effects.substr(0, 60).c_str());
                    }
                    if (!sim.decide_box(b.id, pick, &err)) break;   // 没时间了
                }
                break;
            }
        }
        // 情报：主动玩家先核实（花小时与资本），核实不了就直接采信
        if (!g_lazy) for (auto& a : w.intel.assessments) {
            // 核实过的：玩家会据此下训令（不采信就白白过期了）
            if (a.state == "verified") { if (w.hours_left >= 1) sim.intel_decide(a.id, "act", &err); continue; }
            if (a.state != "pending") continue;
            if (w.stat("political_capital") >= 60 && w.hours_left >= 2) sim.intel_decide(a.id, "verify", &err);
            else if (w.hours_left >= 1) sim.intel_decide(a.id, "act", &err);
        }
        for (size_t i = 0; i < w.box.size(); ++i) {
            BoxItem& b = w.box[i];
            if (b.read || b.options.size()) continue;
            if (b.requires_decision && !b.scene.empty()) {
                sim.open_box(b.id, &err);
                if (sim.nar.has_scene()) return;   // 场景已打开，交给场景循环
                break;                             // 没时间了
            }
        }
    }
    // 战区训令：士气低就守，准备足就打（走提案：参谋部当天就能传下去）
    if (!g_lazy && !g_no_propose && !g_no_posture) for (auto& t : w.war.theaters) {
        if (t.foreign || (t.control <= 0.1 && !WarSim::theater_forces(w, t.id).has_contact)) continue;
        std::string want = "defend";
        const bool threatened = (t.id == "middle_east" || t.id == "mediterranean") && WarSim::north_africa_offensive(w);
        if (threatened && t.control < 0.45 && t.readiness >= 0.70) want = "hold";
        const bool home_under_attack = t.id == "home" && (w.flag("sealion_launched") || w.flag("britain_divided"));
        if (home_under_attack) {
            if (t.readiness >= 0.45 && WarSim::posture_reason(w, t, "attack").empty()) want = "attack";
            else want = "hold";
        }
        if ((threatened || (t.id == "france" && w.flag("overlord_landed"))) &&
            t.readiness >= (t.posture == "attack" ? 0.52 : 0.88) &&
            WarSim::posture_reason(w, t, "attack").empty()) want = "attack";
        bool stale = w.day - t.last_order_day >= 18;
        if ((stale || (t.posture != want && w.day - t.last_order_day >= 7)) &&
            file_proposal("posture", "theater=" + t.id + ";posture=" + want)) break;
    }
    // 生产线：短缺的加一，充裕的减一（走提案：转产要过会、要等、可能被驳回）
    // 每段最多提一件转产，而且只在真的短缺/真的过剩时才提：提案要花资本，不能拿它当日常动作。
    if (!g_lazy && !g_no_propose && w.phase == 0 && w.stat("political_capital") >= 35) {
        const ProdLine* worst = nullptr;
        double worst_gap = 0;
        for (auto& p : w.war.production) {
            if (p.id == "civilian") continue;
            double gap = 0;
            if (p.stock < p.need * 0.6 && p.factories < 12 &&
                w.war.civilian_share - 1.0 / std::max(1, w.war.factories_total) >= 0.16) gap = (p.need - p.stock) / p.need;
            else if (p.stock > p.need * 3.0 && p.factories > 1) gap = (p.stock / p.need - 3.0) * 0.2;
            if (gap > worst_gap) { worst_gap = gap; worst = &p; }
        }
        if (worst) {
            int want = worst->factories + ((worst->stock < worst->need * 0.6) ? 1 : -1);
            file_proposal("production", "line=" + worst->id + ";factories=" + std::to_string(want));
        }
    }
    // 科研：空位补满
    for (auto& t : w.war.techs) {
        if (t.done || t.active) continue;
        int act = 0;
        for (auto& x : w.war.techs) if (x.active) ++act;
        if (act >= w.war.research_slots) break;
        WarSim::start_research(w, t.id);
    }
    // 国策：空着就开一个
    if (w.focus_active.empty())
        for (auto& f : w.focuses)
            if (w.focus_state(f) == 1) { sim.start_focus(f.id, &err); break; }
    // 应对：每天一次
    if (w.mind.coping_day != w.day) sim.coping(w.mind.ep.label == "depression" ? "walk" : "paint", &err);
    // 外交与内阁：资本富余就花
    if (!g_lazy && w.stat("cabinet_unity") < 55 && w.stat("political_capital") >= 10)
        sim.cabinet_action("appease_labour", &err);
    if (w.stat("political_capital") > 35) {
        for (auto& a : w.cabinet_actions)
            if (sim.cabinet_action(a.id, &err)) break;
        static const char* D[] = {"usa_convoys", "usa_lend", "usa_tech", "dom_consult", "spain_pressure", "turkey_pressure", "france_appeal"};
        if (!g_lazy && !g_no_propose && w.phase == 0 && w.stat("political_capital") >= 50)
            for (const auto* id : D) {
                if (w.day < w.stat(std::string("diplo_cd_") + id, -1)) continue;
                if (file_proposal("diplo", std::string("action=") + id)) break;
            }
    }
}

// 主动玩家的作息：不再通宵，23 点睡、6 点起
static void active_schedule(Sim& sim) {
    std::vector<ScheduleBlock> b = {
        {8, 9, "bath"}, {9, 10, "box"}, {10, 11, "cos"}, {11, 13, "cabinet"}, {13, 14, "lunch"},
        {14, 15, "nap"}, {15, 18, "work"}, {18, 19, "garden"}, {19, 20, "dinner"},
        {20, 22, "work"}, {22, 23, "reading"}, {23, 7, "sleep"}, {7, 8, "bath"},
    };
    sim.set_schedule(b);
}

// 无头自动玩家：遇到场景选第一个可用选项（可按策略过滤）
// 这是"被动玩家"基准：它从不进房间、不下训令、不点国策、不用应对。
// 它的结局就是"这游戏不玩也能走到哪"的答案——如果被动玩家也能顺利打完，
// 说明压力与取舍都不存在，玩法是空的。
static int headless(Sim& sim, int days, bool verbose, bool active = false) {
    int phases = days * 4;
    int guard = 0;
    if (active) active_schedule(sim);
    std::map<std::string, int> opens;          // 场景 id → 打开次数
    std::map<int, int> per_day;                // 当天第几场 → 场数
    std::map<std::string, int> scenes_on_day;  // "day" → 场数
    std::string last_id;
    bool fresh = true;
    int last_year = -1;
    while (sim.w.ending.empty() && guard++ < phases * 4) {
        if (sim.nar.has_scene()) {
            const std::string id = sim.nar.active().id;
            if (fresh || id != last_id) {
                opens[id]++;
                scenes_on_day[std::to_string(sim.w.day)]++;
                last_id = id;
                fresh = false;
            }
            // 翻到末页
            while (sim.nar.next_page(sim.w)) {}
            const auto& opts = sim.nar.active().options;
            std::string pick;
            for (auto& o : opts)
                if (!o.locked) { pick = o.id; break; }
            // 1945-05-23：主动玩家选择留任到大选（否则永远走辞职线，测不到胜选结局）
            for (auto& o : opts)
                if (!o.locked && o.id == "ask_to_stay_until_the_polls") { pick = o.id; break; }
            if (pick.empty()) { sim.nar.close(sim.w); fresh = true; continue; }
            std::string err;
            if (!sim.scene_choose(pick, &err)) { std::fprintf(stderr, "choose failed: %s\n", err.c_str()); sim.nar.close(sim.w); }
            fresh = true;
            if (verbose) std::printf("  [scene] %s -> %s\n", id.c_str(), pick.c_str());
            continue;
        }
        if (active) {
            // 诊断：这一段开始时，玩家手上有没有事可做
            {
                bool has_box = false, has_asm = false;
                for (auto& b : sim.w.box) if (!b.read && (!b.options.empty() || b.requires_decision)) has_box = true;
                for (auto& a : sim.w.intel.assessments) if (a.state == "pending" || a.state == "verified") has_asm = true;
                bool slots_free = (int)sim.w.proposals.size() < sim.w.proposal_slots;
                bool can_camp = sim.campaign_active() && !sim.w.stat("campaign_acted_today");
                // 阁员行动 / 国策 / 应对 / 医生：也算"有事可做"
                bool has_cab = false;
                for (auto& a : sim.w.cabinet_actions)
                    if (sim.w.day - (sim.w.cabinet_action_day.count(a.id) ? sim.w.cabinet_action_day[a.id] : -999) >= a.cooldown) has_cab = true;
                bool has_focus = false;
                for (auto& f : sim.w.focuses) if (sim.w.focus_state(f) == 1) has_focus = true;
                bool has_coping = sim.w.mind.coping_day != sim.w.day;
                bool idle = !has_box && !has_asm && !slots_free && !can_camp && sim.w.hours_left > 0;
                bool any_idle = idle && !has_cab && !has_focus && !has_coping;
                if (sim.w.hours_left > 0) {
                    idle_phases++;
                    if (idle) idle_with_hours++;
                    if (any_idle) idle_anything++;
                    if (has_box) with_box++;
                    if (has_asm) with_asm++;
                    if (has_cab) with_cab++;
                    if (has_focus) with_focus++;
                }
            }
            active_turn(sim);
        }
        if (sim.w.day == parse_date("1945-07-26") && sim.w.phase == 0)
            std::printf("  [竞选结算前] 竞选资本 %.1f，目标 %.1f，动作 %d 次，自大 %.2f\n",
                        sim.w.stat("election_support"), sim.campaign_target(), g_campaign_actions, sim.w.mind.hubris);
        sim.advance(nullptr);
        if (g_trace && sim.w.phase == 0 && sim.w.day % g_trace_step == 0) {
            const World& tw = sim.w;
            double eff = 0, air = tw.war.air_superiority, rd = 0;
            int n = 0, rn = 0;
            for (auto& pl : tw.war.production) { if (pl.id == "civilian") continue; eff += pl.efficiency; ++n; }
            for (auto& t : tw.war.theaters) if (!t.foreign) { rd += t.readiness; ++rn; }
            std::printf("  [trace] %s 努力 %.2f  产线效率 %.2f  制空 %.2f  准备度 %.2f  吨位 %.1f  停摆 %d 天  怠政 %d 天  资本 %.0f  内阁 %.0f  反对 %.0f  下院 %.0f  公众 %.0f  合法性 %.0f\n",
                        date_str(tw.day).c_str(), WarSim::effort_of(tw), n ? eff / n : 0.0, air,
                        rn ? rd / rn : 0.0, tw.war.tonnage, tw.war.stall_days, tw.idle_days,
                        tw.stat("political_capital"), tw.stat("cabinet_unity"), tw.stat("opposition_threat"),
                        tw.stat("commons"), tw.stat("public"), tw.cabinet_legitimacy());
            if (g_trace_step <= 30) {
                std::printf("          ");
                for (auto& t : tw.war.theaters)
                    if (!t.foreign) std::printf("%s[ctl %.2f rd %.2f %s %d] ", t.id.c_str(), t.control, t.readiness, t.posture.c_str(), tw.day - t.last_order_day);
                std::printf("\n");
            }
        }
        // 年度轨迹：一眼看出"什么都不做"会被带到哪里
        int year = 1900 + sim.w.day / 365;
        if (year != last_year && sim.w.phase == 0) {
            last_year = year;
            const World& w = sim.w;
            std::printf("  %d  意志 %5.1f  资本 %5.1f  吨位 %5.2f  内阁 %5.1f  下院 %5.1f  发作 %-12s  睡眠债 %4.1f  自大 %.2f  报界 %4.1f  损失 %.2f\n",
                        year, w.stat("national_will"), w.stat("political_capital"), w.war.tonnage,
                        w.stat("cabinet_unity"), w.stat("commons"), w.mind.ep.label.c_str(), w.mind.sleep_debt,
                        w.mind.hubris, w.stat("press"), w.mind.day_loss);
            if (sim.campaign_active()) std::printf("        %s 竞选 %.1f（目标 %.1f，动作 %d 次）\n", date_str(w.day).c_str(), w.stat("election_support"), sim.campaign_target(), g_campaign_actions);
        }
    }
    // 场景重复度：玩家真正会感觉到"机械"的地方
    int total = 0, repeats = 0;
    for (auto& kv : opens) { total += kv.second; if (kv.second > 1) repeats += kv.second - 1; }
    std::printf("  场景打开 %d 次，其中重复打开 %d 次（%.0f%%）\n", total, repeats, total ? 100.0 * repeats / total : 0.0);
    std::vector<std::pair<int, std::string>> top;
    for (auto& kv : opens) top.push_back({kv.second, kv.first});
    std::sort(top.begin(), top.end(), [](const std::pair<int, std::string>& a, const std::pair<int, std::string>& b) { return a.first > b.first; });
    for (size_t i = 0; i < top.size() && i < 8; ++i) std::printf("    ×%d %s\n", top[i].first, top[i].second.c_str());
    std::printf("  呈文：送达 %d，批示 %d，逾期 %d（批示率 %.0f%%）\n", sim.w.sub_delivered, sim.w.sub_decided, sim.w.sub_expired,
                sim.w.sub_delivered ? 100.0 * sim.w.sub_decided / sim.w.sub_delivered : 0.0);
    std::printf("  情报：评估 %zu 份，采信对了 %d，采信错了 %d，错失 %d；双面间谍 %d，Ultra 泄露 %.2f\n",
                sim.w.intel.assessments.size(), sim.w.intel.correct_acted, sim.w.intel.wrong_acted, sim.w.intel.missed,
                sim.w.intel.double_agents, sim.w.intel.ultra_leak);
    std::printf("  有时间可办公的阶段 %d 个：红盒子/情报/提案/竞选都空着 %d 个（%.0f%%）；连阁员行动、国策、应对都没有 %d 个（%.0f%%）\n",
                idle_phases, idle_with_hours, idle_phases ? 100.0 * idle_with_hours / idle_phases : 0.0,
                idle_anything, idle_phases ? 100.0 * idle_anything / idle_phases : 0.0);
    std::printf("  各来源：有呈文 %d，有情报待判 %d，有阁员行动 %d，有国策可选 %d\n", with_box, with_asm, with_cab, with_focus);
    std::printf("  竞选动作 %d 次；自大 %.2f（对判断的扭曲 %+.2f）；竞选资本 %.1f；公众 %.1f；报界 %.1f；下院 %.1f；战后愿景 %.1f；贝弗里奇 %.1f\n",
                g_campaign_actions, sim.w.mind.hubris, sim.hubris_bias(), sim.w.stat("election_support"), sim.w.stat("public"), sim.w.stat("press"),
                sim.w.stat("commons"), sim.w.stat("postwar_vision"), sim.w.stat("beveridge_support"));
    int maxd = 0, days_with = 0;
    for (auto& kv : scenes_on_day) { maxd = std::max(maxd, kv.second); if (kv.second > 0) days_with++; }
    std::printf("  有场景的日子 %d 天，单日最多 %d 场\n", days_with, maxd);
    (void)per_day;
    return 0;
}

// 平衡：真实模拟跑 N 局（跑到 1943-12-31 的切片终点），统计发作次数
static int mc(int runs) {
    Sim sim;
    std::vector<std::string> errs;
    std::string root = find_root("");
    double man = 0, hypo = 0, dep = 0, days_dep = 0, days_man = 0, will = 0, tonnage = 0, k = 0;
    for (int r = 0; r < runs; ++r) {
        sim.init(root, 19400510ULL + r * 7919ULL, &errs);
        sim.w.set_flag("skip_1940_end");
        sim.w.set_flag("skip_1941_end");
        sim.w.set_flag("skip_1942_end");
        sim.w.set_flag("skip_1943_end");
        sim.w.set_flag("skip_1944_end");
        size_t before = sim.w.mind.ep.onsets.size();
        int guard = 0;
        while (sim.w.ending.empty() && guard++ < 40000) {
            if (sim.nar.has_scene()) {
                while (sim.nar.next_page(sim.w)) {}
                const auto& opts = sim.nar.active().options;
                std::string pick;
                for (auto& o : opts)
                    if (!o.locked) { pick = o.id; break; }
                if (pick.empty()) { sim.nar.close(sim.w); continue; }
                std::string cerr;
                if (!sim.scene_choose(pick, &cerr)) {
                    std::printf("  choose failed @%s: %s\n", date_str(sim.w.day).c_str(), cerr.c_str());
                    sim.nar.close(sim.w);
                }
                continue;
            }
            bool adv = sim.advance(nullptr);
            if (guard > 39000 && guard < 39005) std::printf("  stuck? day=%s phase=%d adv=%d scene=%d ending=%s paused=%d\n", date_str(sim.w.day).c_str(), sim.w.phase, (int)adv, (int)sim.nar.has_scene(), sim.w.ending.c_str(), (int)sim.w.paused);
            if (sim.w.phase == 0) {
                if (sim.w.mind.ep.onsets.size() > before) {
                    before = sim.w.mind.ep.onsets.size();
                    if (sim.w.mind.ep.active == "mania") man += 1;
                    else if (sim.w.mind.ep.active == "hypomania") hypo += 1;
                    else dep += 1;
                }
                const std::string& l = sim.w.mind.ep.label;
                if (l == "depression" || l == "mixed") days_dep += 1;
                if (l == "mania" || l == "hypomania") days_man += 1;
            }
        }
        will += sim.w.stat("national_will");
        tonnage += sim.w.war.tonnage;
        k += sim.w.mind.kindling;
        std::printf("  run %d: 结束 %s 结局 %s 意志 %.0f 吨位 %.1f guard=%d scene=%d\n", r, date_str(sim.w.day).c_str(), sim.w.ending.c_str(), sim.w.stat("national_will"), sim.w.war.tonnage, guard, (int)sim.nar.has_scene());
    }
    std::printf("[mc] %d 局：躁狂 %.2f 轻躁狂 %.2f 抑郁 %.2f | 抑郁天数 %.0f 躁狂天数 %.0f | 意志 %.0f 吨位 %.1f 敏化 %.2f\n",
                runs, man / runs, hypo / runs, dep / runs, days_dep / runs, days_man / runs, will / runs, tonnage / runs, k / runs);
    return 0;
}

int main(int argc, char** argv) {
#ifdef _WIN32
    // 控制台按 UTF-8 输出，否则中文日志在 GBK 控制台里是乱码
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
#endif
    int port = 8787;
    bool open = false, do_headless = false, do_lint = false, verbose = false, no_prologue = false, active = false, cont1941 = false, cont1942 = false, cont1943 = false, cont1944 = false, cont1945 = false, do_mc = false;
    uint64_t seed = 19400510ULL;   // --seed：换一条随机流做平衡测试
    int days = 236;
    std::string root_hint;
    std::string dump_scene;   // --dump-scene <id>：用真实解析器打开一场戏并输出全部页的 blocks（泄漏巡检用）
    std::string dump_mood;    // --mood <mania|depressive|mixed|euthymia>：巡检时切情绪透镜，把条件分支也过一遍
    bool debug_api = std::getenv("DH_DEBUG") != nullptr;   // 调试命令（改数值 / 跳日期 / 强制结局）默认关闭
    std::string save_dir;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--port" && i + 1 < argc) port = std::atoi(argv[++i]);
        else if (a == "--debug") debug_api = true;
        else if (a == "--open") open = true;
        else if (a == "--no-prologue") no_prologue = true;
        else if (a == "--lazy") g_lazy = true;
        else if (a == "--no-propose") g_no_propose = true;
        else if (a == "--trace") g_trace = true;
        else if (a == "--humble") g_humble = true;
        else if (a == "--hard") g_difficulty = "hard";
        else if (a == "--trace-step" && i + 1 < argc) g_trace_step = std::atoi(argv[++i]);
        else if (a == "--no-posture-propose") g_no_posture = true;
        else if (a == "--continue-1941") cont1941 = true;
        else if (a == "--continue-1942") cont1942 = true;
        else if (a == "--continue-1943") cont1943 = true;
        else if (a == "--continue-1944") cont1944 = true;
        else if (a == "--continue-1945") cont1945 = true;
        else if (a == "--mc") do_mc = true;
        else if (a == "--active") active = true;
        else if (a == "--headless") do_headless = true;
        else if (a == "--lint") do_lint = true;
        else if (a == "--dump-scene" && i + 1 < argc) dump_scene = argv[++i];
        else if (a == "--mood" && i + 1 < argc) dump_mood = argv[++i];
        else if (a == "--seed" && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (a == "--verbose") verbose = true;
        else if (a == "--days" && i + 1 < argc) days = std::atoi(argv[++i]);
        else if (a == "--root" && i + 1 < argc) root_hint = argv[++i];
        else if (a == "--save-dir" && i + 1 < argc) save_dir = argv[++i];
        else if (a == "--help") {
            std::printf("用法: darkest_hour [--port 8787] [--open] [--debug] [--headless [--days N]] [--lint] [--root DIR] [--save-dir DIR]\n");
            return 0;
        }
    }
    std::string root = find_root(root_hint);
    std::printf("[至暗时刻] 项目根目录: %s\n", root.c_str());

    if (do_lint) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, seed, &errs);
        auto l = sim.nar.lint(sim.w);
        std::vector<std::string> intel_bad;
        sim.intel_selfcheck(&intel_bad);
        std::printf("[lint] 场景 %zu 个，加载错误 %zu，lint 问题 %zu，情报后果失效 %zu\n", sim.nar.scenes().size(), errs.size(), l.size(),
                    intel_bad.size());
        for (auto& e : errs) std::printf("  LOAD  %s\n", e.c_str());
        for (auto& e : l) std::printf("  LINT  %s\n", e.c_str());
        for (auto& e : intel_bad) std::printf("  INTEL %s\n", e.c_str());
        return (errs.empty() && l.empty() && intel_bad.empty()) ? 0 : 1;
    }

    if (!dump_scene.empty()) {
        // 泄漏巡检：把一场戏的全部页、全部 block 按最终渲染数据打出来（JSON）
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, seed, &errs, false);
        if (sim.nar.has_scene()) sim.nar.close(sim.w);
        if (!dump_mood.empty()) {
            // 只改情绪透镜：{mood:...} 条件分支要逐个过一遍
            const std::string& m = dump_mood;
            sim.w.mind.ep.label = m == "mania" ? "mania" : (m == "depressive" ? "depression" : (m == "mixed" ? "mixed" : ""));
        }
        std::string e;
        if (!sim.nar.open_scene(sim.w, dump_scene, &e)) {
            std::fprintf(stderr, "打开场景失败: %s\n", e.c_str());
            return 2;
        }
        Json j = Json::obj();
        j["id"] = dump_scene;
        Json pages = Json::arr();
        for (auto& pg : sim.nar.active().pages) {
            Json arr = Json::arr();
            for (auto& b : pg.blocks) {
                Json bj = Json::obj();
                bj["type"] = b.type;
                bj["text"] = b.text;
                if (!b.speaker.empty()) bj["speaker"] = b.speaker;
                if (!b.name.empty()) bj["name"] = b.name;
                arr.push(bj);
            }
            pages.push(arr);
        }
        j["pages"] = pages;
        std::printf("%s\n", j.dump().c_str());
        return 0;
    }

    if (do_mc) return mc(20);

    if (do_headless) {
        Sim sim;
        std::vector<std::string> errs;
        sim.init(root, seed, &errs, false, g_difficulty);
        if (cont1941 || cont1942 || cont1943 || cont1944 || cont1945) sim.w.set_flag("skip_1940_end");
        if (cont1942 || cont1943 || cont1944 || cont1945) sim.w.set_flag("skip_1941_end");
        if (cont1943 || cont1944 || cont1945) sim.w.set_flag("skip_1942_end");
        if (cont1944 || cont1945) sim.w.set_flag("skip_1943_end");
        if (cont1945) sim.w.set_flag("skip_1944_end");
        std::printf("[headless] 难度=%s  场景 %zu 个，日期 %s\n", sim.w.difficulty.c_str(), sim.nar.scenes().size(), date_str(sim.w.day).c_str());
        headless(sim, days, verbose, active);
        const World& w = sim.w;
        std::printf("[headless] 结束于 %s，结局: %s\n", date_str(w.day).c_str(), w.ending.empty() ? "（未结束）" : w.ending.c_str());
        std::printf("  国家意志 %.1f  政权资本 %.1f  吨位 %.2f  内阁 %.1f  下院 %.1f\n", w.stat("national_will"), w.stat("political_capital"),
                    w.war.tonnage, w.stat("cabinet_unity"), w.stat("commons"));
        double min_v = w.mind.valence, max_v = w.mind.valence;
        for (const auto& cp : w.chart) { min_v = std::min(min_v, cp.v); max_v = std::max(max_v, cp.v); }
        std::printf("  情绪 V=%.2f A=%.2f  波动=[%.2f, %.2f] 发作次数=%zu  发作=%s  敏化=%.2f  异态负荷=%.2f  认知=%.2f\n",
                    w.mind.valence, w.mind.activation, min_v, max_v, w.mind.ep.onsets.size(),
                    w.mind.ep.label.c_str(), w.mind.kindling, w.mind.allostatic, w.mind.cognition);
        std::printf("  已触发场景 %zu 个，日记 %zu 条\n", w.scene_fired_day.size(), w.diary.size());
        // 场景构成：回响 / 日常 / 日期场景 / 其他——回响权重调高以后要能一眼看出有没有挤掉日常片段。
        // 注意：日常片段大多不是 @once，只记在 daily_last_day 里，所以两边都要数。
        {
            std::set<std::string> echo, daily, dated, other;
            for (auto& kv : w.scene_fired_day) {
                const std::string& id = kv.first;
                if (id.compare(0, 5, "echo_") == 0) echo.insert(id);
                else if (id.compare(0, 6, "daily_") == 0) daily.insert(id);
                else if (id.size() > 10 && id[4] == '-' && id[7] == '-') dated.insert(id);
                else other.insert(id);
            }
            for (auto& kv : w.daily_last_day) daily.insert(kv.first);
            std::printf("  构成：回响 %zu，日常 %zu，日期场景 %zu，其他 %zu\n", echo.size(), daily.size(), dated.size(), other.size());
        }
        return 0;
    }

    Server srv;
    srv.set_debug(debug_api);
    std::string err;
    if (!save_dir.empty()) srv.sim().save_dir = save_dir;   // 测试用：别碰玩家自己的存档
    if (!srv.start(port, root, &err, !no_prologue)) {
        std::fprintf(stderr, "启动失败: %s\n", err.c_str());
        return 1;
    }
    std::string url = "http://127.0.0.1:" + std::to_string(port) + "/";
    std::printf("[至暗时刻] 服务已启动: %s\n", url.c_str());
    std::printf("[至暗时刻] 场景 %zu 个，人物 %zu 个，战略区 %zu 个\n", srv.sim().nar.scenes().size(), srv.sim().w.people.size(), srv.sim().w.war.regions.size());
    if (open) {
#ifdef _WIN32
        std::string cmd = "start \"\" \"" + url + "\"";
        std::system(cmd.c_str());
#else
        std::string cmd = "xdg-open \"" + url + "\" &";
        std::system(cmd.c_str());
#endif
    }
    srv.run();
    return 0;
}
