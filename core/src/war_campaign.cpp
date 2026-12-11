// war_campaign.cpp — 战争 tick、每日结算与 1940 年战役脚本
#include "war.hpp"

#include <cmath>

namespace dh {

namespace {

int mmdd(int day) {
    int y, m, d;
    from_days(day, y, m, d);
    (void)y;
    return m * 100 + d;
}

bool recent_operation(const World& world, const std::string& flag) {
    const auto started = world.flag_day.find(flag);
    return started != world.flag_day.end() && world.flag(flag) && world.day >= started->second && world.day - started->second < 6;
}

void set_ctrl(World& w, const std::string& id, const std::string& ctrl) {
    Region* r = w.war.region(id);
    if (!r) return;
    if (!w.change_controller(*r, ctrl)) return;
    r->front = true;
    // 区内守军：撤退、被俘或被歼
    for (auto& u : w.war.units) {
        if (!u.active || u.region != id || u.owner == ctrl) continue;
        if (ctrl == "GER" && (u.owner == "GBR" || u.owner == "FRA" || u.owner == "NEU")) {
            if (w.flag("bef_pocket") && u.owner == "GBR" && (id == "be_flanders" || id == "fr_north")) continue;  // 口袋中的英军等待撤离
            if (u.owner == "GBR") {
                // 英军不凭空消失：带着残员与骨干撤下去整补
                Logistics::retreat_unit(w, u, id);
            } else {
                // 法军与低地国家军队：整建制被俘（不计入英军的伤亡与抚恤账）
                u.state = "pow";
                u.state_day = w.day;
                u.active = false;
            }
        } else if (ctrl == "GBR" && (u.owner == "ITA" || u.owner == "GER" || u.owner == "FRA")) {
            u.state = "lost";   // 1942：火炬的 FRA/VIC → GBR 接管、阿拉曼追击的 ITA/GER → GBR
            u.state_day = w.day;
            u.active = false;
        }
    }
}

double pocket_strength(World& w) {
    double s = 0;
    for (auto& u : w.war.units) {
        if (!u.active) continue;
        if (u.owner != "GBR" && u.owner != "FRA") continue;
        const Region* r = w.war.region(u.region);
        if (!r) continue;
        if (r->id == "be_flanders" || r->id == "fr_north") s += u.strength;
    }
    return s;
}

double posture_factor(const World& w, const std::string& theater, double defend, double attack, double hold, double retreat) {
    const auto* front = w.war.theater(theater);
    if (!front) return defend;
    if (front->posture == "attack") return attack * (0.6 + 0.8 * front->readiness);
    if (front->posture == "hold") return hold;
    if (front->posture == "retreat") return retreat;
    return defend;
}

void settle_contested_theater(World& w, Theater& theater, const TheaterForces& force) {
    auto& war = w.war;
    const auto* deployment = war.deployed(theater.id);
    const int air = deployment ? deployment->air : 0;
    const bool critical_front = WarSim::north_africa_offensive(w) &&
                                (theater.id == "middle_east" || theater.id == "mediterranean");
    const double boost = theater.battle_boost_days > 0 ? theater.battle_boost_val : 0;
    const double power = WarSim::theater_power(w, theater, force.allied);
    // 高脚柜炸弹：铁路枢纽和桥被炸断，前线的德军补给变差。
    const double enemy_eff = force.enemy * (w.is_hard() ? 1.18 : 1.0) * (WarSim::tech_done(w, "tallboy") ? 0.94 : 1.0);
    const double ratio = power / std::max(0.3, enemy_eff);
    double movement = clampd(ratio - 1.0, -1.0, 1.0) * (critical_front ? 0.012 : 0.004);
    double loss_factor = 1.0, equipment = 18;
    if (theater.posture == "hold") {
        if (movement < 0) movement *= 0.5;
        loss_factor = 1.22;
        equipment = 36;
    } else if (theater.posture == "attack") {
        movement += 0.004 * clampd(ratio - 0.70, -0.5, 1.0);
        loss_factor = 2.0;
        equipment = 52;
    } else if (theater.posture == "retreat") {
        movement = -0.009;
        loss_factor = 0.35;
        equipment = 8;
        w.add_stat("public", -0.10);
        w.add_stat("commons", -0.08);
    } else {
        movement = std::min(0.0, movement);
    }
    theater.control = clampd(theater.control + movement, 0, 1);
    if (movement > 0 && theater.posture == "attack") w.add_stat("national_will", std::min(0.09, movement * 12));
    const double pressure = clampd(enemy_eff / std::max(1.0, power), 0.35, w.is_hard() ? 2.3 : 2.0);
    const double cover = (air == 0 ? 1.25 : 1.0 / (1.0 + 0.055 * air)) / (1.0 + 2 * boost);
    const int losses = static_cast<int>(std::round((critical_front ? 160 : 68) * pressure * loss_factor * cover * (w.is_hard() ? 1.12 : 1.0)));
    const int enemy_losses = static_cast<int>(std::round((critical_front ? 140 : 60) * clampd(ratio, 0.05, 2.0)));
    auto& today = war.theater_losses_today[theater.id];
    today.first += losses;
    today.second += enemy_losses;
    war.casualties_today += losses;
    war.enemy_losses_today += enemy_losses;
    // 伤亡去向：阵亡抚恤、伤员进医院、被俘进战俘营、失踪待查
    Logistics::record_casualties(w, theater.id, losses, enemy_losses, "land");
    if (!theater.foreign) for (auto& line : war.production) {
        if (line.id == "inf_eq") line.stock = std::max(0.0, line.stock - equipment * pressure);
        if (line.id == "artillery") line.stock = std::max(0.0, line.stock - equipment * 0.2 * pressure);
    }
    if (!critical_front || movement >= 0 || theater.control > 0.18) return;
    const bool suez = theater.id == "middle_east";
    const std::string flag = suez ? "suez_lost" : "malta_fallen";
    if (w.flag(flag)) return;
    const auto* region = war.region(suez ? "eg_canal" : "mt");
    if (!region || region->controller != "GBR") return;
    w.set_flag(flag);
    set_ctrl(w, region->id, suez ? "GER" : "ITA");
    w.add_stat("national_will", suez ? -15 : -8);
    w.add_stat("imperial_integrity", suez ? -15 : -5);
    w.add_stat("commons", suez ? -10 : -5);
    const std::string report = suez ? "苏伊士运河失守，帝国航线被切断。" : "马耳他失守，地中海护航线被迫改道。";
    w.toast(report);
    w.diary_add(report);
}

}  // namespace

// ======================= 每日结算 =======================
void WarSim::daily(World& w) {
    War& war = w.war;
    refresh_factory_pool(w);
    for (auto& theater : war.theaters) WarSim::refresh_battle_boost(theater, w.day);

    // ---- 原料与进口：工厂开工率跟着大西洋走 ----
    // 橡胶、石油、机床、铝都要靠海运。吨位吃紧，工厂就吃不饱。
    {
        double ratio = war.tonnage / std::max(0.5, war.import_need * 16.0);
        war.raw_eff = clampd(0.45 + 0.55 * clampd((ratio - 0.6) / 0.5, 0, 1), 0.45, 1.0);
        if (w.flag("lend_lease")) war.raw_eff = std::min(1.0, war.raw_eff + 0.08);
        if (war.tonnage < 13.5)
            war.raw_eff *= clampd(0.75 - (13.5 - war.tonnage) * 0.045, 0.35, 0.75);
    }

    // ---- 民用品挤压：民线占比过低 → 配给恶化 ----
    {
        double share = war.civilian_share;
        if (share < 0.16) {
            war.ration_days++;
            double sev = clampd((0.16 - share) / 0.16, 0, 1);
            w.add_stat("public", -0.35 * (0.5 + sev));
            w.add_stat("national_will", -0.18 * (0.5 + sev));
            if (war.ration_days % 7 == 1) {
                w.toast("民用品产线被抽干了：配给收紧，黑市抬头。");
                w.diary_add("民用品产线被抽干了。配给收紧，黑市抬头。");
            }
            if (war.ration_days >= 21) {
                // 连续三周：罢工与怠工
                w.add_stat("political_capital", -0.4);
                for (auto& p : war.production) p.efficiency = std::max(0.3, p.efficiency - 0.01);
                if (war.ration_days % 21 == 0) w.toast("工人罢工：产线效率下滑。");
            }
        } else if (war.ration_days > 0) {
            war.ration_days--;
        }
    }

    // ---- 训令会过期 ----
    // 二十一天没有新命令的战区，部队不知道该干什么：准备度与士气慢慢流失。
    // 参谋部会来要说法（sub_chiefs），但首长们要的是命令，安慰话他们听不进去。
    for (auto& t : war.theaters) {
        if (t.foreign) continue;
        if (t.control <= 0.1) continue;   // 已经丢掉的战区不用再等命令
        int stale = w.day - t.last_order_day;
        if (stale <= 21) continue;
        t.readiness = clampd(t.readiness - 0.004, 0, 1);
        t.morale = clampd(t.morale - 0.002, 0, 1);
        if (stale == 22) w.toast(t.name + "战区已经三个星期没有新训令：部队在等命令。");
    }
    // ---- 溃散计数：首相没管的战区，准备度长期见底 ----
    // 只统计"训令已过期且还在手里"的战区（剧本推进的法国战役不算首相失职）。
    // 不额外扣数值（那会误伤主动玩家），只在满 120 天时判「溃散」结局；途中给三次提醒。
    {
        double sum = 0;
        int n = 0;
        for (auto& t : war.theaters) {
            if (t.foreign || t.control <= 0.1) continue;
            if (w.day - t.last_order_day <= 21) continue;
            sum += t.readiness;
            ++n;
        }
        if (n > 0 && sum / n < 0.2) {
            war.unready_days++;
            if (war.unready_days == 30) {
                w.toast("没人管的战区准备度已经见底：部队不知道该干什么。");
                w.diary_add("几个战区已经一个月没人管，准备度见底。");
            } else if (war.unready_days == 60) {
                w.toast("前线在自行其是。再不管，部队会自己垮掉。");
                w.diary_add("前线在自行其是。再不管，部队会自己垮掉。");
            } else if (war.unready_days == 90) {
                w.toast("还有三十天。给它们下一道训令。");
                w.diary_add("还有三十天。给它们下一道训令。");
            }
        } else if (war.unready_days > 0) {
            war.unready_days = std::max(0, war.unready_days - 2);
        }
    }
    // ---- 战争的胃口在长大 ----
    // 部队在扩编、战线在拉长，装备需求跟着涨（每年约 +18%，上限 2.4 倍）。
    // 没人盯着库存，短缺就会自己冒出来——这是"产线要人照看"的另一半。
    {
        double scale = clampd(1.0 + 0.00045 * (w.day - 130), 1.0, 2.4);
        for (auto& p : war.production) {
            if (p.id == "civilian" || p.base_need <= 0) continue;
            p.need = p.base_need * (p.id == "fighter" ? scale * 1.15 : scale);
        }
    }
    // ---- 生产 ----
    for (auto& p : war.production) {
        double out = p.output * p.efficiency * war.raw_eff;
        // 产线不会自己变好：首相不照看（60 天内没批过转产、没提过提案），效率就慢慢往下掉。
        // 战时的机器要人天天盯着——这是"什么都不做也会输"的那一半。
        if (p.id == "civilian") p.efficiency = clampd(p.efficiency + 0.002, 0.3, 1.0);
        else if (w.day - p.tended_day <= 60) p.efficiency = clampd(p.efficiency + 0.002, 0.3, 1.0);
        else p.efficiency = clampd(p.efficiency - 0.0008, 0.45, 1.0);
        credit_output(w, p, out);
    }
    // ---- 短缺的代价：库存低于需求，那条能力就掉 ----
    {
        for (auto& p : war.production) {
            if (p.need <= 0 || p.id == "civilian") continue;
            double short_ratio = clampd((p.need - p.stock) / p.need, 0, 1);
            if (short_ratio <= 0) continue;
            if (p.id == "fighter") {
                war.air_superiority = clampd(war.air_superiority - 0.006 * short_ratio, 0, 1);
            } else if (p.id == "artillery" || p.id == "inf_eq") {
                for (auto& t : war.theaters)
                    if (!t.foreign) t.readiness = clampd(t.readiness - 0.005 * short_ratio, 0, 1);
            } else if (p.id == "merchant") {
                war.tonnage = clampd(war.tonnage - 0.004 * short_ratio, 0, 40);
            }
            if (w.day % 14 == 0 && short_ratio > 0.15)
                w.toast(p.name + "短缺：" + std::to_string((int)(short_ratio * 100)) + "% 的需求没有补上。");
        }
    }
    // 盟国建造的商船交付：租借法案之后逐年增加，1943 年美国船坞产能爆发
    if (w.flag("lend_lease")) war.tonnage = clampd(war.tonnage + 0.0025 + 0.00015 * w.stat("lend_lease"), 0, 40);
    if (w.day >= parse_date("1943-01-01")) war.tonnage = clampd(war.tonnage + 0.006, 0, 40);
    for (auto& p : war.production) {
        if (p.id == "merchant") p.stock = war.tonnage;
    }
    w.set_stat("tonnage", war.tonnage);   // 剧本里的 {var:stat.tonnage} 必须跟真实吨位一致（否则年末回顾显示的是一个月前的数）
    // 装备补充：本土师员额恢复
    double inf = 0;
    for (auto& p : war.production)
        if (p.id == "inf_eq") inf = p.stock;
    if (inf > 0) {
        double used = 0;
        for (auto& u : war.units) {
            if (!u.active || u.owner != "GBR" || u.strength >= 1.0 || !starts_with(u.region, "uk_")) continue;
            if (u.state == "refit") continue;   // 整补池里的师由 war_logistics 按库存与人力池补
            // 战区在进攻时部队在前线，来不及按部就班补员
            const Theater* ht = war.theater("home");
            if (ht && ht->posture == "attack") continue;
            double add = std::min(0.02, 1.0 - u.strength);
            u.strength += add; used += add * 3000;
        }
        for (auto& p : war.production)
            if (p.id == "inf_eq") p.stock = std::max(0.0, p.stock - used);
    }

    // ---- 科研 ----
    for (auto& tech : war.techs) advance_research(w, tech, 1);

    // ---- 海军：大西洋吨位战 ----
    {
        int yy, mm, dd;
        from_days(w.day, yy, mm, dd);
        if (yy == 1942) war.import_need = 0.9;   // 1942 上半年吨位压力全年最高（PQ-17、鱼叉、支座）
        if (yy == 1943) war.import_need = 0.85;  // 1943：护航体系成形，进口需求回落（docs/12 §三）
    }
    const auto* atlantic = war.deployed("atlantic");
    const auto* naval_order = war.theater("atlantic");
    const int assigned_escorts = atlantic ? atlantic->escorts : 0;
    const int needed = escort_need(w);
    const double coverage = static_cast<double>(std::min(assigned_escorts, war.escorts)) / needed;
    const double deficit = std::max(0.0, 1.0 - coverage);
    const double air_patrols = atlantic ? atlantic->air : 0;
    const double boost = naval_order ? naval_order->battle_boost_val : 0;
    double escort_factor = clampd(war.escorts / 60.0, 0.3, 1.6);
    double tech = 1.0;
    for (auto& t : war.techs) {
        if (t.id == "hedgehog" && t.done) tech *= 0.85;
        if (t.id == "asdic" && t.done) tech *= 0.9;
        if (t.id == "escort_carrier" && t.done) tech *= 0.7;
    }
    // 吨位是运力存量：+ 新造 − 击沉（1940 年实际：U 艇约每周 0.03 百万吨）
    double sunk = war.u_boats * 0.0005 * (1.35 - 0.55 * escort_factor) * tech;
    sunk *= (1.0 + 4.5 * deficit) * std::pow(0.95, assigned_escorts - 18);
    // 漏出护航网的船团在狼群出动时会成批沉没。
    const double wolfpack = clampd((war.u_boats - 8.0) / 24.0, 0, 1.0);
    sunk += 1.35 * wolfpack * deficit * deficit;
    sunk /= 1.0 + 0.06 * air_patrols + 2.0 * boost;
    if (air_patrols == 0) sunk /= 0.82;
    if (naval_order && naval_order->posture == "hold") sunk *= 0.76;
    if (naval_order && naval_order->posture == "attack") sunk *= 0.65;
    if (naval_order && naval_order->posture == "retreat") sunk *= 0.85;
    if (w.flag("reims_surrender")) sunk = 0;
    if (w.is_hard()) sunk *= 1.22;
    if (recent_operation(w, "desk_convoy_decoy")) sunk *= 0.75;
    {
        // 1942 的击沉曲线：1–8 月“第二次幸福时光”（美国东海岸无护航）上调，9 月起随美国护航体系成形回落，11–12 月中大西洋再涨
        int yy, mm, dd;
        from_days(w.day, yy, mm, dd);
        if (yy == 1942) {
            double k = 1.0;
            if (mm <= 8) k = 1.05;
            else if (mm <= 10) k = 0.7;
            else k = 0.9;
            sunk *= k;
        }
        if (yy == 1943) {
            // 1943 的击沉曲线：3 月是 U 艇战果的峰值，之后逐季下降（黑色五月 → 大西洋转折）
            double k = 1.0;
            if (mm <= 3) k = 1.0;
            else if (mm <= 6) k = 0.8;
            else if (mm <= 9) k = 0.6;
            else k = 0.45;
            sunk *= k;
        }
    }
    sunk = std::max(0.0, sunk);
    double imports = war.import_need / 7.0 * clampd(war.tonnage / 18.2, 0.3, 1.2);
    if (naval_order && naval_order->posture == "retreat") {
        imports *= 0.55;
        war.tonnage = std::max(0.0, war.tonnage - 0.006);
    }
    war.lose_shipping(sunk);
    war.wk_import += imports;
    if (sunk > 0 && coverage >= 0.85) {
        const double chance = clampd(war.u_boats * 0.0006 * coverage * (1.0 + 2.0 * boost) / tech, 0, 0.22);
        if (w.rng.uniform() < chance) {
            ++war.submarines_sunk_today;
            --war.u_boats;
        }
    }
    // 运力不足 → 物资短缺
    if (war.tonnage < 14.0) { w.add_stat("national_will", -0.12); w.mind.day_stress += 0.5; }

    // ---- U 艇兵力：1940 年每月约 +2 艘；1941 / 1942 按月表 ----
    {
        int y, m, d;
        from_days(w.day, y, m, d);
        static const int tbl_1941[12] = {2, 3, 3, 4, 4, 4, 3, 3, 4, 4, 3, 3};
        // 1942：1 月海上约 40 艘 → 6 月约 80 艘 → 12 月约 100 艘（TODO-VERIFY 具体数字）
        static const int tbl_1942[12] = {2, 2, 3, 3, 4, 3, 2, 2, 2, 2, 3, 3};
        const int hard_uboat = w.is_hard() ? 1 : 0;
        if (y == 1941) {
            if (d == 1) war.u_boats += tbl_1941[m - 1] + hard_uboat;
        } else if (y == 1942) {
            if (d == 1) war.u_boats += tbl_1942[m - 1] + hard_uboat;
        } else if (y == 1943) {
            // 1943：1 月约 100 艘 → 12 月约 60 艘（兵力见顶回落，docs/12 §三）
            static const int tbl_1943[12] = {100, 96, 93, 89, 85, 82, 78, 75, 71, 67, 64, 60};
            if (d == 1) war.u_boats = tbl_1943[m - 1];
        } else if (d == 1 && m >= 6) war.u_boats += 2 + hard_uboat;
    }

    w.set_stat("tonnage", war.tonnage);

    // ---- 补给 ----
    for (auto& r : war.regions) {
        double target = (r.controller == "GBR" || r.controller == "GER") ? 1.0 : 0.85;
        if (r.front) target = 0.75;
        r.supply = lerpd(r.supply, target, 0.3);
    }

    // ---- 战区 ----
    for (auto& t : war.theaters) {
        const auto force = WarSim::theater_forces(w, t.id);
        t.strength = force.allied;
        if (!force.has_contact && t.posture != "defend" && !(t.id == "home" && t.posture == "hold"))
            t.posture = "defend";
        if (!t.foreign && (t.id == "france" || t.id == "home" || t.id == "mediterranean" || t.id == "middle_east")) {
            if (recent_operation(w, "desk_enemy_delayed"))
                t.control = clampd(t.control + 0.004, 0, 1);
            if (recent_operation(w, "desk_front_exposed"))
                t.control = clampd(t.control - 0.004, 0, 1);
        }
        if (t.id == "france" && w.flag("war_france_lost") && !w.flag("overlord_landed")) { t.morale = lerpd(t.morale, 0.2, 0.2); t.control = lerpd(t.control, 0.0, 0.2); }
        else t.morale = lerpd(t.morale, clampd(0.5 + 0.4 * (w.stat("national_will") / 100.0), 0.2, 0.95), 0.05);
        // 准备度：防御整备时积累（挖工事、囤弹药、练协同），进攻时消耗；补给好的战区积累更快
        double sup = 0;
        int n = 0;
        for (auto& r : war.regions)
            if (r.controller == "GBR" && WarSim::theater_of(r.id) == t.id) { sup += r.supply; ++n; }
        sup = n ? clampd(sup / n, 0.4, 1.0) : 0.7;
        double d = -0.018;
        if (t.posture == "defend") d = 0.014;
        else if (t.posture == "hold") d = -0.008;
        else if (t.posture == "retreat") d = 0.019;
        if (d > 0) d *= war.tonnage < 13.5 ? 0.12 * sup : sup;
        t.readiness = clampd(t.readiness + d, 0.0, 1.0);
        if (t.id == "atlantic") {
            t.control = clampd(war.tonnage / 18.2, 0, 1);
        } else if (force.has_contact && (force.allied > 0.05 || t.id == "middle_east" || t.id == "mediterranean")) {
            settle_contested_theater(w, t, force);
        }
    }

    // ---- 训令的日常影响：防御整备时部队补员、恢复建制；长期进攻则在消耗人 ----
    // 这是准备度在 1941 年以后仍然有用的地方：年度脚本只按历史事件表推进，
    // 但玩家的战区训令会一直作用在驻军身上。
    for (auto& u : war.units) {
        if (!u.active || u.owner != "GBR") continue;
        if (u.state != "front") continue;   // 整补池里的师不吃训令的日常补员
        const std::string th = WarSim::theater_of(u.region);
        const Theater* t = th.empty() ? nullptr : war.theater(th);
        if (!t || t->foreign) continue;
        if (t->posture == "defend") {
            if (u.strength < 1.0) u.strength = std::min(1.0, u.strength + 0.003 * (0.4 + 0.6 * t->readiness));
        } else if (t->posture == "attack") {
            u.strength = std::max(0.35, u.strength - 0.0015);   // 进攻的磨损
        }
    }

    // ---- 战局停摆：努力度长期过低，前线真的会被推回来 ----
    {
        war.effort = effort_of(w);
        if (war.effort < 0.32) {
            war.stall_days++;
            // 每 30 天一次：德军趁虚推进
            if (war.stall_days % 30 == 1) {
                for (auto& t : war.theaters) {
                    if (t.foreign) continue;
                    t.control = clampd(t.control - 0.06, 0, 1);
                    t.morale = clampd(t.morale - 0.05, 0.1, 1);
                }
                w.add_stat("national_will", -4);
                w.mind.day_loss += 1.5;
                w.mind.day_stress += 8;
                w.toast("战局停摆：补给和制空权撑不住前线，德军推进了。");
                w.diary_add("战局停摆。补给和制空权撑不住前线。");
            }
            if (war.stall_days == 90) {
                w.toast("再这样下去，战争会输在补给上。");
                w.diary_add("再这样下去，战争会输在补给上。");
            }
        } else if (war.stall_days > 0) {
            war.stall_days = std::max(0, war.stall_days - 2);   // 恢复得比恶化慢
        }
    }

    // ---- 人力、抚恤与补给线 ----
    Logistics::daily(w);
}

void War::lose_shipping(double million_tons) {
    const double actual = clampd(million_tons, 0, tonnage);
    tonnage -= actual;
    wk_sunk += actual;
    sunk_today_kt += actual * 1000;
    const int men = static_cast<int>(std::round(actual * 2000));
    casualties_today += men;
}

// ======================= 战役脚本（每日一次） =======================
static void campaign(World& w) {
    const int md = mmdd(w.day);
    War& war = w.war;

    // ---------- 法国战役 ----------
    if (md == 510 && !w.flag("war_begun")) {
        w.set_flag("war_begun");
        w.mind.day_stress += 10;
        w.toast("德军越过荷比卢边境");
        w.diary_add("德军入侵低地国家与法国。");
        for (auto& r : war.regions)
            if (r.id == "be_wallonia" || r.id == "lu" || r.id == "nl_east" || r.id == "fr_east") r.front = true;
    }
    if (md == 512 && !w.flag("meuse_crossed")) { w.set_flag("meuse_crossed"); w.toast("德军强渡默兹河"); w.mind.day_stress += 6; }
    if (md == 515 && !w.flag("dutch_surrender")) {
        w.set_flag("dutch_surrender");
        set_ctrl(w, "nl_west", "GER"); set_ctrl(w, "nl_east", "GER");
        w.mind.day_stress += 12; w.mind.day_loss += 0.5;
        w.add_stat("national_will", -3);
        w.toast("荷兰投降");
        w.diary_add("荷兰投降。鹿特丹被炸成废墟。");
    }
    if (md == 516 && !w.flag("oise_reached")) { w.set_flag("oise_reached"); w.toast("德军抵达瓦兹河"); w.mind.day_stress += 8; }
    if (md == 520 && !w.flag("channel_reached")) {
        w.set_flag("channel_reached"); w.set_flag("bef_pocket");
        w.mind.day_stress += 14; w.mind.day_loss += 1.0;
        w.add_stat("national_will", -4);
        w.toast("德军抵达英吉利海峡——远征军被切断");
        w.diary_add("德军抵达海峡。远征军与本土的联系被切断。");
    }
    if (md == 524 && !w.flag("halt_order")) { w.set_flag("halt_order"); w.toast("德军停止前进（Haltebefehl）"); }
    if (md == 528 && !w.flag("belgium_surrender")) {
        w.set_flag("belgium_surrender");
        set_ctrl(w, "be_wallonia", "GER");
        if (!w.flag("dynamo_done")) w.toast("比利时投降");
        w.mind.day_stress += 6; w.mind.day_loss += 0.4;
    }

    // ---------- 发电机行动 ----------
    if (w.flag("bef_pocket") && md >= 526 && md <= 604) {
        if (md == 526 && !w.flag("dynamo_started")) {
            w.set_flag("dynamo_started");
            w.toast("发电机行动开始");
            w.diary_add("发电机行动开始。敦刻尔克。");
        }
        double pocket = pocket_strength(w);
        if (pocket > 0.01) {
            double cover = w.flag("dynamo_air_cover") ? 1.25 : 1.0;
            double ships = clampd(0.7 + war.escorts / 120.0, 0.7, 1.6);
            double evac = std::min(pocket, std::min(1.8, pocket * 0.16 * cover * ships));
            // 撤离：整建制撤下的师保留番号与骨干，人几乎全回来，装备丢在滩头；
            // 撤不完的残部留在口袋里，行动结束时被俘。
            int left_today = 0;
            for (auto& u : war.units) {
                if (!u.active || u.owner != "GBR") continue;
                if (u.region != "be_flanders" && u.region != "fr_north") continue;
                const double take = std::min(u.strength, evac);
                if (take <= 0) break;
                u.strength -= take;
                evac -= take;
                if (u.strength <= 0.02) {
                    Logistics::evacuate_unit(w, u, take);
                    ++left_today;
                }
                if (evac <= 0) break;
            }
            if (left_today > 0) {
                const std::string text = "敦刻尔克：今天撤下 " + std::to_string(left_today) +
                                         " 个师。人上了船，装备留在了滩头。";
                w.toast(text);
                w.phase_fact("war", text);
            }
            w.set_stat("dynamo_evacuated", w.stat("dynamo_evacuated") + 1.0);
        }
    }
    if (md == 604 && !w.flag("dynamo_done")) {
        w.set_flag("dynamo_done");
        w.set_flag("bef_pocket", false);   // 口袋关闭：没撤干净的部队要么被俘、要么已经在英国
        // 口袋中未撤走的法军被俘；没撤走的英军残部也被切断（进战俘营，而不是凭空消失）
        for (auto& u : war.units) {
            if (!u.active || (u.owner != "FRA" && u.owner != "GBR")) continue;
            if (u.region != "be_flanders" && u.region != "fr_north") continue;
            if (u.owner == "GBR") {
                const int men = static_cast<int>(std::lround(u.strength * 10000));
                war.split_today.captured += men;
                war.split_total.captured += men;
                war.theater_split_today["france"].captured += men;
                war.split_recorded_today += men;
                war.pows_ours += men;
            }
            u.state = "pow";
            u.state_day = w.day;
            u.active = false;
        }
        set_ctrl(w, "be_flanders", "GER"); set_ctrl(w, "fr_north", "GER");
        double saved = w.stat("dynamo_evacuated");
        w.mind.day_positive += 14; w.mind.day_stress -= 4;
        w.add_stat("national_will", 8);
        w.add_stat("war_support", 4);
        const std::string text = "发电机行动结束：撤下 " + std::to_string(war.dynamo_divisions) + " 个师、约 " +
                                 std::to_string(war.evacuated_men) + " 人；装备丢光了。";
        w.toast(text);
        w.diary_add("敦刻尔克。撤下 " + std::to_string(war.dynamo_divisions) + " 个师，约 " +
                    std::to_string(war.evacuated_men) + " 人。重装备尽失。");
        (void)saved;
    }

    // ---------- 法国陷落 ----------
    if (md >= 605 && md <= 622 && !w.flag("war_france_lost")) {
        if (md == 605) { w.toast("德军发动第二轮攻势（红色方案）"); w.mind.day_stress += 8; }
        if (md == 614 && !w.flag("paris_fallen")) {
            w.set_flag("paris_fallen");
            set_ctrl(w, "fr_paris", "GER"); set_ctrl(w, "fr_east", "GER"); set_ctrl(w, "fr_west", "GER");
            w.mind.day_stress += 25; w.mind.day_loss += 2.0;
            w.add_stat("national_will", -8); w.add_stat("war_support", -5);
            w.toast("巴黎陷落");
            w.diary_add("巴黎陷落。法国政府迁往波尔多。");
        }
        if (md == 622) {
            w.set_flag("war_france_lost");
            set_ctrl(w, "fr_normandy", "GER"); set_ctrl(w, "fr_brittany", "GER");
            set_ctrl(w, "fr_southwest", "VIC"); set_ctrl(w, "fr_south", "VIC");
            set_ctrl(w, "tn", "VIC"); set_ctrl(w, "dz", "VIC"); set_ctrl(w, "ma", "VIC"); set_ctrl(w, "sy", "VIC");
            for (auto& u : war.units)
                if (u.active && u.owner == "FRA") u.active = false;
            w.mind.day_stress += 20; w.mind.day_loss += 2.0;
            w.add_stat("national_will", -6);
            w.add_stat("free_france", -10);
            w.toast("贡比涅停战：法国退出战争");
            w.diary_add("法国停战。贝当在贡比涅签字。");
        }
    }

    // ---------- 海狮与不列颠空战 ----------
    if (md == 710 && !w.flag("battle_of_britain")) {
        w.set_flag("battle_of_britain");
        w.toast("不列颠空战开始");
        w.diary_add("不列颠空战开始。");
    }
    if (w.flag("battle_of_britain") && !w.flag("sealion_decided") && md >= 710 && md <= 1031) {
        double intensity = 0.55;
        if (md >= 813 && md <= 831) intensity = 0.9;
        if (md >= 901 && md <= 915) intensity = 1.0;
        if (md >= 916) intensity = 0.7;
        double raids = 260.0 * intensity * (w.is_hard() ? 1.28 : 1.0);
        double radar = w.stat("radar");
        double def = w.stat("air_defense");
        double pf = posture_factor(w, "home", 1.0, 0.9, 1.22, 0.85);
        const auto* home = war.deployed("home");
        const auto* home_order = war.theater("home");
        const double airborne_support = home_order && home_order->battle_boost_days > 0 ? home_order->battle_boost_val : 0.0;
        const double stationed = std::max(0.0, war.fighters + (home ? home->air - 12 : 0) * 18.0) *
                                  ((home && home->air == 0 ? 0.82 : 1.0) + airborne_support);
        double defense = stationed * (0.5 + 0.5 * radar / 100.0) * (0.5 + 0.5 * def / 100.0) * pf;
        if (WarSim::tech_done(w, "jet_engine")) defense *= 1.12;   // 喷气式：拦截效率高一头
        double ratio = defense / std::max(1.0, raids * 1.6);
        double r2 = clampd(ratio, 0.5, 1.6);
        double ger_loss = raids * 0.015 * r2;
        double raf_loss = raids * 0.009 / r2 * (home && home->air == 0 ? 1.25 : 1.0) / (1.0 + airborne_support);
        if (WarSim::tech_done(w, "mosquito")) raf_loss *= 0.88;   // 蚊式：木质机体，补充快，损失少
        war.fighters = std::max(0.0, war.fighters - raf_loss);
        war.bombers = std::max(0.0, war.bombers - ger_loss * 0.25);
        war.wk_air_losses += raf_loss;
        war.wk_raids += raids / 10.0;
        war.air_casualties_today += static_cast<int>(std::round(raf_loss * 1.4));
        war.theater_losses_today["home"].second += static_cast<int>(std::round(ger_loss * 2.0));
        war.civilian_today += static_cast<int>(std::round(raids * 0.08 / r2 * (pf > 1.0 ? 0.65 : 1.0)));
        double edge = ger_loss / std::max(1.0, raf_loss);   // 交换比
        // 制空权不会自己涨满：它向"战斗机库存 vs 需求"决定的水位回归，
        // 并且有逐年上限——1940 年英国本土上空是挨打的一方，1944 年才真正压过去。
        {
            double cover = clampd(stationed / 1200.0, 0, 1.6);
            double target = clampd(0.22 + 0.50 * cover, 0, 1);
            if (edge > 2.5) target += 0.08;
            else if (edge < 1.5) target -= 0.15;
            int yy = 1900 + w.day / 365;
            double cap = yy <= 1940 ? 0.58 : yy == 1941 ? 0.66 : yy == 1942 ? 0.74 : yy == 1943 ? 0.82 : 0.90;
            target = clampd(target, 0, cap);
            war.air_superiority = clampd(war.air_superiority + (target - war.air_superiority) * 0.03, 0, 1);
        }
        w.mind.day_stress += 1.5 * intensity * (w.is_hard() ? 1.35 : 1.0);
        const double bob_gate = w.is_hard() ? 0.54 : 0.45;
        if (md == 813 && !w.flag("adlertag")) { w.set_flag("adlertag"); w.toast("鹰日：德国空军发动最大规模空袭"); w.mind.day_stress += 8; }
        if (md == 915 && !w.flag("bob_day")) {
            w.set_flag("bob_day");
            if (war.air_superiority >= bob_gate) {
                w.mind.day_positive += 12;
                w.add_stat("national_will", 5);
                w.toast("不列颠战役日：德国空军损失惨重");
                w.diary_add("不列颠战役日。德国空军损失惨重。");
            } else {
                w.mind.day_stress += 15; w.mind.day_loss += 1.0;
                w.toast("不列颠战役日：本土防空吃紧");
            }
        }
        if (md == 917 && !w.flag("sealion_decided")) {
            w.set_flag("sealion_decided");
            if (war.air_superiority >= bob_gate) {
                w.set_flag("sealion_postponed");
                w.mind.day_positive += 8;
                w.toast("海狮计划无限期推迟");
                w.diary_add("海狮计划无限期推迟。");
            } else {
                w.set_flag("sealion_launched");
                w.toast("警报：德军开始渡海——海狮行动");
                w.diary_add("德军渡海。海狮行动。");
            }
        }
    }
    if (w.day >= parse_date("1940-09-18") && w.day <= parse_date("1941-06-21") &&
        !w.flag("sealion_launched") && !w.flag("sealion_repelled") && !w.flag("sealion_cancelled") &&
        war.air_superiority < 0.42) {
        w.set_flag("sealion_decided");
        w.set_flag("sealion_launched");
        w.toast("急报：本土制空失守，德军借浓雾强渡海峡——海狮行动！");
        w.diary_add("本土制空权跌破底线。德军趁势强渡英吉利海峡。");
    }
    if (md == 1012 && w.flag("sealion_postponed") && !w.flag("sealion_cancelled") && !w.flag("sealion_launched")) {
        w.set_flag("sealion_cancelled");
        w.set_flag("battle_of_britain_won");
        w.mind.day_positive += 10;
        w.add_stat("national_will", 6); w.add_stat("war_support", 5); w.add_stat("usa", 8);
        w.toast("海狮计划取消：不列颠守住了");
        w.diary_add("海狮计划取消。不列颠守住了。");
    }

    // 海狮渡海（全难度统一：按战局实况分阶段沦陷、伦敦失守后政府北迁并引发主和派逼宫，留出绝处逢生反推通道）
    if (w.flag("sealion_launched") && !w.flag("uk_fallen")) {
        double home = WarSim::theater_strength(w, "home");
        double fort = 0;
        for (auto& r : war.regions)
            if ((r.id == "uk_southeast" || r.id == "uk_london" || r.id == "uk_midlands") && r.controller == "GBR")
                fort += r.fort;
        double german = 0;
        for (auto& u : war.units)
            if (u.active && u.owner == "GER") german += u.strength;
        {
            static const std::vector<std::vector<std::string>> kSealionStages = {
                {"uk_southeast"},
                {"uk_east", "uk_southwest"},
                {"uk_london"},
                {"uk_midlands"},
                {"uk_north", "uk_northeast", "uk_wales"},
                {"uk_scotland"},
            };
            auto stage_occupied = [&](size_t idx) {
                for (const auto& rid : kSealionStages[idx]) {
                    const auto* reg = war.region(rid);
                    if (reg && reg->controller == "GER") return true;
                }
                return false;
            };
            auto relocate_landing = [&](const std::string& rid, double str) {
                Unit* landing_u = nullptr;
                for (auto& u : war.units)
                    if (u.id == "sealion_landing") { landing_u = &u; break; }
                if (!landing_u) {
                    war.units.push_back({"sealion_landing", "德军登陆部队", "infantry", "GER", rid, str});
                    for (auto& u : war.units)
                        if (u.id == "sealion_landing") { u.amphibious = true; break; }
                } else {
                    landing_u->active = true;
                    landing_u->amphibious = true;
                    landing_u->region = rid;
                    landing_u->strength = str;
                }
            };
            auto retreat_british_from = [&](const std::vector<std::string>& lost_ids, size_t next_stage) {
                std::string fallback = "uk_scotland";
                for (size_t k = next_stage + 1; k < kSealionStages.size(); ++k) {
                    const auto* reg = war.region(kSealionStages[k][0]);
                    if (reg && reg->controller == "GBR") { fallback = reg->id; break; }
                }
                for (auto& u : war.units) {
                    if (!u.active || u.owner != "GBR" || u.type == "fleet") continue;
                    if (std::find(lost_ids.begin(), lost_ids.end(), u.region) != lost_ids.end()) {
                        u.region = fallback;
                        u.strength = std::max(0.25, u.strength * 0.82);
                    }
                }
            };

            size_t stage = 0;
            for (size_t i = 0; i < kSealionStages.size(); ++i)
                if (stage_occupied(i)) stage = i + 1;

            double landing = clampd(german * (w.is_hard() ? 0.06 : 0.05), w.is_hard() ? 2.5 : 1.8, 4.5);
            if (recent_operation(w, "desk_enemy_delayed")) landing *= 0.80;
            if (recent_operation(w, "desk_front_exposed")) landing *= 1.15;

            if (stage == 0) {
                retreat_british_from(kSealionStages[0], 0);
                set_ctrl(w, "uk_southeast", "GER");
                relocate_landing("uk_southeast", landing);
                stage = 1;
                w.mind.day_stress += 16;
                w.mind.day_loss += 1.2;
                w.add_stat("national_will", -6);
                w.toast("德军在肯特滩头站稳脚跟，本土进入反登陆苦战。");
                w.diary_add("德军在英格兰东南建立滩头。本土保卫战开始了。");
            }

            if (w.flag("britain_divided")) {
                w.add_stat("commons", -0.25);
                w.add_stat("cabinet_unity", -0.20);
                w.add_stat("national_will", -0.25);
                w.mind.day_stress += 4.5;
            }

            const auto* home_theater = war.theater("home");
            double home_power = home_theater ? WarSim::theater_power(w, *home_theater, home) : home;
            home_power += fort * 0.8 + war.air_superiority * 2.2 + (w.flag("us_emergency_airlift") ? 0.6 : 0.0);
            if (home_theater && home_theater->posture == "attack") home_power *= 1.18;
            else if (home_theater && home_theater->posture == "hold") home_power *= 1.08;

            double landing_eff = landing;
            if (stage >= 3) landing_eff *= std::max(0.75, 1.0 - 0.04 * static_cast<double>(stage - 2));
            // 补给线是登陆作战的生命线：船团被我方海空切住，滩头就失血；断粮则不战而退。
            const bool starved = Logistics::landing_starved(w);
            landing_eff *= 0.55 + 0.45 * Logistics::landing_factor(w);
            if (starved) landing_eff *= 0.5;
            if (starved && w.day % 4 == 0)
                w.toast("德军滩头断粮：没有船团，登陆部队在挨饿。");

            const int launched_day = w.flag_day.count("sealion_launched") ? w.flag_day["sealion_launched"] : w.day;
            const int elapsed = w.day - launched_day;
            if (elapsed > 0 && elapsed % 4 == 0) {
                if (home_power >= landing_eff * 2.15 || starved) {
                    // 逐阶段光复失地
                    const size_t clear_idx = stage - 1;
                    for (const auto& rid : kSealionStages[clear_idx]) set_ctrl(w, rid, "GBR");
                    if (stage == 1) {
                        for (auto& unit : war.units) if (unit.id == "sealion_landing") unit.active = false;
                        w.set_flag("sealion_launched", false);
                        w.set_flag("britain_divided", false);
                        w.set_flag("sealion_repelled");
                        w.set_flag("battle_of_britain_won");
                        w.mind.day_positive += 25;
                        w.add_stat("national_will", 14);
                        w.add_stat("commons", 10);
                        w.add_stat("cabinet_unity", 10);
                        w.add_stat("usa", 8);
                        w.toast("滩头肃清！德军海狮登陆被彻底击溃，议会主和派哑口无言。");
                        w.diary_add("我们将德军赶回了海峡。不列颠没有屈服。");
                    } else {
                        const std::string prev_front = kSealionStages[clear_idx - 1][0];
                        double next_str = std::max(1.2, landing * 0.78);
                        for (auto& u : war.units)
                            if (u.id == "sealion_landing") next_str = std::max(1.2, u.strength * 0.85);
                        relocate_landing(prev_front, next_str);
                        if (stage == 3) {
                            w.add_stat("national_will", 6);
                            w.add_stat("commons", 5);
                            w.mind.day_positive += 15;
                            w.toast("英军反攻收复伦敦！政府准备迁回白厅。");
                            w.diary_add("伦敦光复了。街道满是瓦砾，但旗帜又升起来了。");
                        } else {
                            w.add_stat("national_will", 3);
                            w.mind.day_positive += 8;
                            w.toast("本土守军发起反推，收复一段失守战线。");
                        }
                    }
                } else if (home_power < landing_eff * 1.75) {
                    // 德军推进下一阶段
                    if (stage < kSealionStages.size()) {
                        const size_t next_idx = stage;
                        retreat_british_from(kSealionStages[next_idx], next_idx);
                        for (const auto& rid : kSealionStages[next_idx]) set_ctrl(w, rid, "GER");
                        relocate_landing(kSealionStages[next_idx][0], std::max(landing, 2.5));
                        w.mind.day_stress += 18;
                        w.mind.day_loss += 1.6;
                        w.add_stat("national_will", -6);
                        if (next_idx == 2) {
                            w.set_flag("britain_divided");
                            w.add_stat("national_will", -6);
                            w.add_stat("commons", -6);
                            w.toast("伦敦陷落！政府北迁，议会内主和派借机串联逼宫。");
                            w.diary_add("伦敦失守。我们退往北方继续抵抗，白厅已成前线。");
                        } else if (next_idx == 3) {
                            w.toast("米德兰兹失守，半壁英伦沦陷——但北方工业区仍在坚持。");
                            w.diary_add("半个英国落在敌手，内阁里要求和谈的声音越来越响。");
                        } else if (next_idx == 4) {
                            w.toast("英格兰北部与威尔士告警，防线退至苏格兰高地边缘。");
                        } else if (next_idx == 5) {
                            w.set_flag("uk_fallen");
                            w.toast("苏格兰失守，不列颠全岛陷落。");
                            w.diary_add("最后的防线塌了。不列颠全岛陷落。");
                        }
                    }
                } else {
                    // 拉锯消耗
                    w.mind.day_stress += 6;
                    w.add_stat("national_will", -0.8);
                }
            }
        }
    }

    // ---------- 1941 ----------
    {
        int yy = 0, mo = 0, dd = 0;
        from_days(w.day, yy, mo, dd);
        if (yy >= 1941) campaign_1941(w);
        if (yy >= 1942) campaign_1942(w);
        if (yy >= 1943) campaign_1943(w);
        if (yy >= 1944) campaign_1944(w);
        if (yy >= 1945) campaign_1945(w);
    }

    // ---------- 闪电战 ----------
    if (md == 907 && !w.flag("blitz") && w.day < parse_date("1941-01-01")) {
        w.set_flag("blitz");
        w.toast("闪电战开始：伦敦东区遭到轰炸");
        w.diary_add("闪电战开始。");
    }
    {
        int yy = 0, mo = 0, dd = 0;
        from_days(w.day, yy, mo, dd);
        if (w.flag("blitz") && md >= 907 && yy == 1940) {
        double raids = 180.0 * (w.is_hard() ? 1.25 : 1.0);
        war.wk_raids += raids / 10.0;
        const auto* home = war.theater("home");
        const double shelter = home && home->posture == "hold" ? 0.60 : 1.0;
        war.civilian_today += static_cast<int>(std::round(raids * (1.25 - war.air_superiority) * 0.4 * shelter));
        double spirit = w.flag("blitz_spirit") ? 0.12 : 0.0;
        w.add_stat("national_will", -0.15 + spirit);
        w.mind.day_stress += w.is_hard() ? 0.95 : 0.6;
        if (md == 1114 && !w.flag("coventry_bombed")) {
            w.set_flag("coventry_bombed");
            w.mind.day_stress += 15; w.mind.day_loss += 1.0;
            w.add_stat("national_will", -6);
            w.toast("考文垂大轰炸");
            w.diary_add("考文垂大轰炸。");
        }
        if (md == 1229 && !w.flag("second_great_fire")) {
            w.set_flag("second_great_fire");
            w.mind.day_stress += 8;
            w.add_stat("national_will", 3);
            w.toast("伦敦第二次大火——圣保罗大教堂幸存");
            w.diary_add("伦敦第二次大火。圣保罗大教堂幸存。");
        }
        }
    }

    // ---------- 外交与科技事件 ----------
    if (md == 905 && !w.flag("destroyers_bases")) {
        w.set_flag("destroyers_bases");
        war.escorts += 50;
        w.add_stat("usa", 10);
        w.mind.day_positive += 6;
        w.toast("驱逐舰换基地：50 艘美国驱逐舰移交英国");
        w.diary_add("驱逐舰换基地。五十艘美国驱逐舰。");
    }
    if (md == 914 && !w.flag("tizard_mission")) {
        w.set_flag("tizard_mission");
        w.add_stat("radar", 8); w.add_stat("usa", 5);
        w.toast("蒂泽德使团抵达美国：磁控管");
        w.diary_add("蒂泽德使团把磁控管带到了美国。");
    }
    if (md == 714 && !w.flag("home_guard")) {
        w.set_flag("home_guard");
        w.add_stat("manpower", 0.6);
        w.toast("地方防卫志愿军成立");
        w.diary_add("地方防卫志愿军成立。");
    }
    if (md == 703 && !w.flag("mers_el_kebir")) {
        w.set_flag("mers_el_kebir");
        if (w.flag("mers_negotiate")) {
            // 谈判路线：法国舰队解除武装（亚历山大模式的推广）
            w.mind.day_stress += 2;
            w.add_stat("free_france", 6); w.add_stat("national_will", 1);
            w.toast("法国舰队解除武装");
            w.diary_add("法国舰队解除武装。没有开火。");
        } else if (w.flag("mers_stand_aside")) {
            w.mind.day_stress += 4;
            w.add_stat("free_france", -4); w.add_stat("national_will", -2);
            w.toast("法国舰队驶往土伦");
            w.diary_add("法国舰队驶往土伦。");
        } else {
            w.mind.day_stress += 8; w.mind.day_loss += 0.6;
            w.add_stat("free_france", -12); w.add_stat("national_will", 2);
            w.toast("凯比尔海战：法国舰队被击毁");
            w.diary_add("凯比尔。法国舰队被击毁。");
        }
    }
    if (md == 1111 && !w.flag("taranto")) {
        w.set_flag("taranto");
        w.mind.day_positive += 8;
        w.add_stat("national_will", 3);
        for (auto& u : war.units)
            if (u.active && u.owner == "ITA" && starts_with(u.region, "it_")) u.strength *= 0.8;
        w.toast("塔兰托夜袭：意大利主力舰队瘫痪");
        w.diary_add("塔兰托。意大利主力舰队瘫痪。");
    }
    if (md == 1005 && !w.flag("italy_greece")) {
        w.set_flag("italy_greece");
        w.toast("意大利入侵希腊");
        w.diary_add("意大利入侵希腊。");
    }

    // ---------- 指南针行动 ----------
    if (md == 1209 && !w.flag("compass")) {
        w.set_flag("compass");
        w.toast("指南针行动开始：英军反攻北非");
        w.diary_add("指南针行动开始。");
    }
    if (w.flag("compass") && !w.flag("compass_done")) {
        Theater* t = war.theater("middle_east");
        double pf = posture_factor(w, "middle_east", 1.0, 1.6, 0.9, 0.7);
        double str = t ? t->strength : 3.0;
        double prog = w.stat("compass_progress") + 0.05 * str * pf / 3.0;
        w.set_stat("compass_progress", prog);
        if (prog >= 1.0) {
            w.set_flag("compass_done");
            set_ctrl(w, "ly_east", "GBR");
            w.mind.day_positive += 10;
            w.add_stat("national_will", 5);
            w.toast("英军攻占昔兰尼加：图卜鲁格解围");
            w.diary_add("指南针行动大捷。");
        }
    }
}

// ======================= 空中与海上（每 tick） =======================
static void air_step(World& w) {
    // 战区间接影响：空优对国家意志的缓慢作用
    if (w.flag("battle_of_britain") && !w.flag("battle_of_britain_won")) {
        if (w.war.air_superiority < 0.3) w.add_stat("national_will", -0.05);
    }
}

void WarSim::tick(World& w) {
    if (w.phase == 0 && w.war.bulletin_day != w.day) {
        auto& war = w.war;
        war.previous_bulletin_day = war.bulletin_day;
        war.casualties_yesterday = war.casualties_today;
        war.civilian_yesterday = war.civilian_today;
        war.bulletin_day = w.day;
        war.casualties_today = war.civilian_today = war.enemy_losses_today = 0;
        war.sunk_today_kt = 0;
        war.submarines_sunk_today = war.air_casualties_today = 0;
        war.theater_losses_today.clear();
        war.split_today = CasualtySplit{};
        war.enemy_split_today = CasualtySplit{};
        war.theater_split_today.clear();
        war.split_recorded_today = war.enemy_split_recorded_today = 0;
        tick_deployment(w);
        daily(w);
        const double air_losses = war.losses_week;
        campaign(w);
        const double campaign_air_losses = std::max(0.0, war.losses_week - air_losses);
        war.wk_air_losses += campaign_air_losses;
        war.losses_week = air_losses;
        war.air_casualties_today += static_cast<int>(std::round(campaign_air_losses * 1.4));
        war.casualties_today += war.air_casualties_today;
        war.enemy_losses_today += war.theater_losses_today["home"].second;
        // 伤亡去向：空军与海员各按自己的比例拆，剩下的是年度脚本直接写的部分
        if (war.air_casualties_today > 0) Logistics::record_casualties(w, "home", war.air_casualties_today, 0, "air");
        const int sea_men = static_cast<int>(std::lround(war.sunk_today_kt * 2));
        if (sea_men > 0) Logistics::record_casualties(w, "atlantic", sea_men, 0, "sea");
        Logistics::reconcile(w);
        Logistics::daily_report(w);
        init_deployment(w);
        refresh_fronts(w);
        war.atlantic_shortage_days = war.tonnage < 9.0 ? war.atlantic_shortage_days + 1 : 0;
        if (war.atlantic_shortage_days == 1) w.toast("商船运力已跌破九百万吨，维持六十天就会断供。");
        if (war.casualties_today >= 900 && war.casualties_yesterday >= 900) {
            w.add_stat("commons", -0.45);
            w.add_stat("public", -0.60);
            w.mind.day_stress += 2;
        }
        war.casualties_total += war.casualties_today;
        war.civilian_total += war.civilian_today;
        if ((w.day - w.start_day) % 7 == 0) {
            war.sinkings_week = war.wk_sunk;
            war.losses_week = war.wk_air_losses;
            war.raids_week = war.wk_raids;
            war.wk_sunk = war.wk_import = war.wk_air_losses = war.wk_raids = 0;
        }
    }
    air_step(w);
}

void WarSim::advance_research(World& w, Tech& tech, double days) {
    if (!tech.active || tech.done) return;
    tech.progress += days / std::max(1, tech.days);
    if (tech.progress < 1.0 - 1e-9) return;
    // 做到头不等于做成：掷一次骰子。成了才有成果；没成就退回四分之一进度，方案压一阵才能再提。
    if (w.rng.uniform() >= research_odds(w, tech)) {
        tech.active = false;
        tech.progress = 0.25;
        tech.failed++;
        tech.retry_day = w.day + 20 + 10 * tech.failed;
        static const char* kWhy[] = {"关键部件不过关，试验被迫中止。", "经费见底，试验室停了工。", "方案在评审会上被推翻，要从头再来。"};
        tech.failure_note = kWhy[(int)(w.rng.uniform() * 3) % 3];
        const std::string text = "科研受挫：" + tech.name + "。" + tech.failure_note + "进度退回四分之一，" +
                                 std::to_string(tech.retry_day - w.day) + " 天后才能再提。";
        w.toast(text);
        w.diary_add(text);
        w.phase_fact("war", text);
        // 研究失败也是政治：科学顾问脸上不好看。
        if (Person* lindemann = w.person("lindemann")) lindemann->resentment = clampd(lindemann->resentment + 3, 0, 100);
        // 失败过的课题可以重新递方案（之前的"压下""驳回"作废）
        w.set_flag("tech_deferred_" + tech.id, false);
        w.set_flag("tech_rejected_" + tech.id, false);
        return;
    }
    tech.done = true;
    tech.active = false;
    tech.progress = 1.0;
    w.toast("科研完成：" + tech.name);
    if (tech.id == "radar_chain_home") w.add_stat("radar", 15);
    else if (tech.id == "magnetron") { w.add_stat("radar", 10); w.add_stat("usa", 5); }
    else if (tech.id == "shadow_factories") w.add_stat("ic", 8);
    else if (tech.id == "penicillin") { w.body.health = clampd(w.body.health + 0.03, 0, 1); w.war.hospital_beds += 15000; }   // 感染不再等于死亡：伤员多活下来一批
    else if (tech.id == "bombe" || tech.id == "colossus") w.add_stat("ultra", 15);   // 破译更准 → 情报可信度上升（见 intel.cpp）
    else if (tech.id == "operations_research") w.add_stat("air_defense", 10);
    else if (tech.id == "synthetic_rubber") w.add_stat("ic", 3);
    else if (tech.id == "home_guard_pike") w.add_stat("manpower", 0.2);
    else if (tech.id == "tube_alloys") w.add_stat("postwar_vision", 5);
    else if (tech.id == "jet_engine") w.add_stat("air_defense", 6);
    else if (tech.id == "mosquito") w.add_stat("air_defense", 4);
    else if (tech.id == "churchill_tank") w.add_stat("generals", 2);
    else if (tech.id == "tallboy") w.add_stat("national_will", 1);
}

void WarSim::credit_output(World& w, ProdLine& line, double output, bool emergency) {
    auto& war = w.war;
    if (line.id == "fighter") {
        war.fighters += output * 0.9;
        line.stock = war.fighters;
        line.need = std::max(line.need, 1200.0);
    } else if (line.id == "bomber") {
        war.bombers += output * 0.6;
        line.stock = war.bombers;
    } else if (line.id == "escort") {
        // 护航舰是整数，但产出是小数：按小数部分掷骰（否则三座工厂永远一条也造不出来）
        const double made = output * 0.25;
        int n = static_cast<int>(std::floor(made));
        if (w.rng.uniform() < made - n) ++n;
        war.escorts += std::max(emergency ? 1 : 0, n);
        line.stock = war.escorts;
    } else if (line.id == "merchant") {
        war.tonnage = clampd(war.tonnage + output * 0.003, 0, 40);
        line.stock = war.tonnage;
    } else if (line.id == "civilian") {
        if (emergency) line.stock += output;
        else line.stock = 100.0 * war.civilian_share / 0.2;
        line.need = 100.0;
    } else {
        line.stock += output * 30;
    }
}

}  // namespace dh

namespace dh {

double WarSim::effort_of(const World& w) {
    const War& war = w.war;
    double ton = clampd((war.tonnage - 12.0) / 14.0, 0, 1);
    double air = clampd(war.air_superiority, 0, 1);
    double rd = 0, rn = 0;
    for (auto& t : war.theaters)
        if (!t.foreign) { rd += t.readiness; ++rn; }
    rd = rn ? rd / rn : 0.5;
    int eq = 0, eqn = 0;
    for (auto& p : war.production) {
        if (p.id == "civilian") continue;
        ++eqn;
        if (p.stock >= p.need * 0.8) ++eq;
    }
    double equip = eqn ? (double)eq / eqn : 0.5;
    return clampd(0.3 * ton + 0.2 * air + 0.25 * rd + 0.25 * equip, 0, 1);
}

}  // namespace dh
