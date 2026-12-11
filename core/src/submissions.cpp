// 呈文：红盒子里由局势生成的那一类。
// 首相的日常就是批呈文。这里按当前局势生成呈文，每份都带期限与逾期后果：
//   战区告急 / 战区请战 / 产线短缺 / 科研立项 / 外交建议 / 医生 / 家人
// 呈文由局势生成，所以永远与当前局面相关，也不会像固定剧本那样反复重演。
#include "sim.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dh {

namespace {

std::string num(double v, int digits = 0) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", digits, v);
    return buf;
}

std::string pct(double v) { return num(v * 100.0, 0) + "%"; }

// 主管阁员的名字（用于呈文落款）
std::string post_holder(const World& w, const std::string& post_id) {
    for (auto& p : w.cabinet)
        if (p.id == post_id) {
            const Person* pp = w.person(p.holder);
            return pp ? pp->short_name : p.title;
        }
    return "";
}

const char* POSTURE_ZH(const std::string& p) {
    if (p == "defend") return "稳守整备";
    if (WarSim::canonical_posture(p) == "attack") return "主动攻势";
    if (p == "hold") return "死守要地";
    if (p == "retreat") return "有序撤退";
    return "尚无明确训令";
}

std::string submission_theater(const BoxItem& box) {
    for (const std::string prefix : {"sub_orders_", "sub_theater_", "sub_offensive_"})
        if (starts_with(box.id, prefix)) return box.id.substr(prefix.size());
    return "";
}

const std::map<std::string, std::string> production_names = {
    {"inf_eq", "步兵装备"}, {"artillery", "火炮"}, {"fighter", "战斗机"}, {"bomber", "轰炸机"},
    {"escort", "护航舰"}, {"merchant", "商船"}, {"civilian", "民用品"},
};

std::vector<std::pair<std::string, std::string>> derive_impacts(const std::string& effects) {
    static const std::map<std::string, std::string> metrics = {
        {"political_capital", "政治资本"}, {"public", "民心"}, {"commons", "下院支持"},
        {"cabinet_unity", "内阁团结"}, {"generals", "将领支持"}, {"national_will", "国家意志"},
        {"opposition_threat", "反对派压力"}, {"crown", "王室关系"}, {"dominions", "自治领支持"},
        {"press", "报界支持"}, {"ic", "工业产能"}, {"manpower", "补员储备"},
        {"readiness", "战区准备"}, {"control", "战区控制"}, {"morale", "战区士气"},
        {"stress", "压力"}, {"day_stress", "当日压力"}, {"sleep_debt", "睡眠亏空"},
        {"activation", "兴奋度"}, {"regularity", "作息规律"}, {"trust", "信任"},
        {"respect", "尊重"}, {"resentment", "怨气"}, {"tonnage", "商船运力"},
        {"civilization", "文明寄托"}, {"duty", "责任感"}, {"family", "家庭寄托"},
        {"barbiturate", "镇静剂用药"}, {"coping_day", "今日休息安排"},
    };
    std::vector<std::pair<std::string, std::string>> result;
    for (const auto& raw : split(effects, '\n')) {
        const auto line = trim(raw);
        const auto words = split(line, ' ');
        if (words.empty()) continue;
        const auto& command = words.front();
        if (command == "war.order") result.emplace_back("续行原训令", "neutral");
        else if (command == "war.order_ack") result.emplace_back("回复参谋长委员会", "neutral");
        else if (command == "war.posture" && words.size() > 2) result.emplace_back(POSTURE_ZH(words[2]), "neutral");
        else if (command == "war.tech.start") result.emplace_back("占用 1 个研究位", "neutral");
        else if (command == "diplo.go") result.emplace_back("启动外交谈判", "neutral");
        else if (words.size() >= 2 && production_names.contains(words[1])) {
            const auto& name = production_names.at(words[1]);
            if (command == "war.production_rush") result.emplace_back(name + "追加一轮产出", "up");
            else if (words.size() >= 3 && command == "war.production")
                result.emplace_back(name + "产线 " + words[2] + " 座工厂", "neutral");
            else if (words.size() >= 3 && command == "war.stock")
                result.emplace_back(name + " " + (words[2].starts_with("-") ? "−" + words[2].substr(1) : words[2]),
                                    words[2].starts_with("-") ? "down" : "up");
        } else if (words.size() >= 3 && command.find('.') != std::string::npos) {
            const auto field = command.substr(command.rfind('.') + 1);
            const auto metric = metrics.find(field);
            if (metric == metrics.end()) continue;
            const auto& op = words[1];
            char* end = nullptr;
            double value = std::strtod(words[2].c_str(), &end);
            if (end == words[2].c_str() || *end) {
                if (op == "=" && field == "coping_day") result.emplace_back("安排今日休息", "neutral");
                continue;
            }
            if (op == "-=") value = -value;
            const bool percent = starts_with(command, "war.theater.") || starts_with(command, "mind.meaning_sources.") ||
                                 field == "activation" || field == "regularity";
            const double amount = std::abs(value) * (percent ? 100 : 1);
            const std::string quantity = num(amount, amount == std::round(amount) ? 0 : amount < 0.1 ? 2 : 1) +
                                         (percent ? "%" : field == "tonnage" ? " 百万吨" : "");
            const bool lower = field == "stress" || field == "day_stress" || field == "sleep_debt" ||
                               field == "resentment" || field == "opposition_threat";
            if (op == "=") result.emplace_back(metric->second + "设为 " + quantity, "neutral");
            else result.emplace_back(metric->second + (value < 0 ? " −" : " +") + quantity,
                                     value == 0 ? "neutral" : (value > 0) != lower ? "up" : "down");
        }
    }
    if (result.empty()) result.emplace_back("呈文结案", "neutral");
    return result;
}

std::vector<BoxOption> theater_options(const BoxItem& box, const Theater& theater) {
    const std::string& id = theater.id;
    const auto path = "war.theater." + id;
    std::vector<BoxOption> options;
    if (starts_with(box.id, "sub_orders_"))
        options.emplace_back("keep", "维持旧训令", "按原训令继续行动。同一战区六十天内只能重申一次。",
                             "war.order " + id, std::vector<std::string>{"战区参谋部", "内阁秘书处"},
                             std::vector<std::string>{"前线机动部队"}, "bureaucratic");
    std::string rest = theater.posture == "defend" ? "" : "war.posture " + id + " defend\n";
    rest += path + ".readiness += 0.08\n" + path + ".control -= 0.02";
    options.push_back({"defend", "转入稳守休整", "前沿部队轮休并补充弹药，交出少量阵地，减少伤亡。",
                       rest, {"后勤部", "财政部"}, {"陆军进攻派"}, "polite"});
    options.back().impact = {{"战区准备 +8%", "up"}, {"战区控制 −2%", "down"}, {"转入低伤亡姿态", "neutral"}};
    options.push_back({"reinforce", "增派空军与弹药顶住前线", "动用战斗机和步兵装备储备，支撑前线士气与防线。",
                        "stat.political_capital -= 2\nwar.stock fighter -30\nwar.stock inf_eq -240\n" +
                        path + ".control += 0.04\n" + path + ".morale += 0.08",
                        {"陆军部", "前线司令"}, {"财政部", "本土防空"}, "bold"});
    // 候命呈文保留旧令入口，其余两类呈文供指挥官申请主动攻势。
    if (!starts_with(box.id, "sub_orders_")) {
        options.push_back({"attack", "授权主动攻势", "争取前沿阵地并提振士气，需要足够准备度，伤亡和装备消耗都会上升。",
                           "war.posture " + id + " attack\n" + path + ".morale += 0.04",
                           {"战区进攻派", "装甲部队"}, {"后勤司令部", "部队补充处"}, "firm"});
        options.back().impact = {{"转入主动攻势", "neutral"}, {"战区士气 +4%", "up"},
                                 {"伤亡与装备消耗上升", "down"}};
    }
    return options;
}

std::string submission_topic(const BoxItem& box) {
    const std::string& id = box.id;
    if (const auto theater = submission_theater(box); !theater.empty()) {
        if (theater == "middle_east" || theater == "mediterranean") return "med";
        if (theater == "france" || theater == "home") return "channel";
        return "";
    }
    if (id == "sub_chiefs" || id == "sub_spy" || id == "sub_us_emergency_aid") return "channel";
    if (starts_with(id, "sub_diplo_ussr_")) return "aid";
    if (id == "sub_prod_merchant" || id == "sub_prod_escort" || id == "sub_tech_asdic") return "sea";
    if (id == "sub_prod_fighter" || id == "sub_tech_radar" || id == "sub_tech_radar2") return "air";
    if (starts_with(id, "sub_diplo_") || starts_with(id, "sub_prod_") || starts_with(id, "sub_tech_")) return "sea";
    if (id == "sub_commons" || id == "sub_press" || id == "sub_divided_appeasers" || starts_with(id, "sub_routine_") || starts_with(id, "sub_followup_")) return "politics";
    return "";
}

void credit_submission(World& world, const BoxItem& box, double amount) {
    const std::string topic = submission_topic(box);
    if (topic.empty()) return;
    if (world.move_crises(topic, amount)) return;
    if (topic == "channel" || topic == "med" || topic == "sea") {
        if (world.move_crises("landing", amount)) return;
    }
    if (topic == "air" && world.move_crises("channel", amount)) return;
    if (topic != "sea" && world.move_crises("sea", amount)) return;
    world.move_crises("politics", amount);
}

Person* submission_delegate(World& world, const BoxItem& box) {
    const char* post = "deputy";
    if (starts_with(box.id, "sub_prod_")) post = "labour_service";
    else if (starts_with(box.id, "sub_tech_")) post = "pps";
    else if (starts_with(box.id, "sub_diplo_")) post = "foreign";
    else if (starts_with(box.id, "sub_orders_") || starts_with(box.id, "sub_theater_") ||
             starts_with(box.id, "sub_offensive_") || box.id == "sub_chiefs" || box.id == "sub_spy") post = "cgs";
    for (const auto& office : world.cabinet) {
        auto* member = world.person(office.holder);
        if (office.id == post && member && member->alive) return member;
    }
    return world.person("attlee");
}

bool scale_box_effect(World& world, const std::string& effect, double factor) {
    const auto op = effect.find_first_of("+-");
    if (op == std::string::npos || effect.compare(op + 1, 1, "=") != 0) return false;
    const std::string path = trim(effect.substr(0, op));
    const std::string value = trim(effect.substr(op + 2));
    char* end = nullptr;
    const double amount = std::strtod(value.c_str(), &end) * (effect[op] == '-' ? -1 : 1);
    if (end == value.c_str() || *end) return false;
    const bool lower_is_better = ends_with(path, ".stress") || ends_with(path, ".sleep_debt") ||
                                 ends_with(path, ".resentment") || ends_with(path, ".opposition_threat");
    if (path == "stat.political_capital" || (lower_is_better ? amount >= 0 : amount <= 0)) return false;
    return world.set_path(path, amount * factor, 1);
}

bool one_shot(const std::string& id) {
    return starts_with(id, "sub_routine_") || starts_with(id, "sub_followup_") || starts_with(id, "sub_family_letter_") ||
           id == "sub_us_emergency_aid";
}

struct Consequence {
    const char *key, *policy, *branch, *title, *from, *body;
    int delay;
    BoxOption first, second;
};

const Consequence consequences[] = {
    {"equal_audit", "women", "equal", "同酬核算表送到了财政部", "财政部", "同工同酬已上工资单，军费预测因此超支。伍德要求在战时预算表上补列来源。", 15,
     {"fund", "拨足专项经费", "保住工厂班次，也由内阁承担这笔代价。", "stat.political_capital -= 3\nstat.public += 3", {"贝文", "工党"}, {"伍德", "财政部"}, "bold"},
     {"levy", "以军工超额利润抵补", "省下一笔国库开支，合同商会要求重新议价。", "stat.ic -= 1\nstat.commons += 2", {"伍德", "财政部"}, {"军工承包商", "供应部"}, "bureaucratic"}},
    {"equal_output", "women", "equal", "夜班交出了产量红利", "供应部", "同酬后的夜班补齐了缺岗，厂方问新增产量是交前线还是先修设备。", 24,
     {"rush", "交付加班批次", "前线立刻宽裕，厂方得再撑一个轮班周期。", "stat.ic += 2\nstat.public -= 1", {"供应部", "陆军部"}, {"工会", "贝文"}, "bold"},
     {"refit", "用红利更换老机床", "产量兑现得慢些，班组能保住休息日。", "stat.political_capital -= 2\nstat.ic += 1\nstat.public += 2", {"工会", "劳工部"}, {"陆军部", "供应部"}, "bureaucratic"}},
    {"unequal_strike", "women", "unequal", "女工停了夜班", "劳工部", "扩编工资低于同岗男工，两座兵工厂的女工已停止夜班。", 15,
     {"settle", "补发差额换复工", "立即恢复交货，也承认此前定薪有误。", "stat.political_capital -= 4\nstat.ic += 2\nstat.public += 2", {"贝文", "工会"}, {"财政部", "军工承包商"}, "polite"},
     {"arbitrate", "承认工会仲裁并启用库存", "给工人独立申诉渠道，前线只能先吃库存。", "war.theater.home.readiness -= 0.04\nstat.commons += 2", {"工党", "内阁劳工派"}, {"陆军部", "供应部"}, "bureaucratic"}},
    {"unequal_caucus", "women", "unequal", "工党要求重开工资条款", "工党党鞭", "扩大征召却不改工资的方案在工党党团遭到质询。", 24,
     {"parity", "推出分期同酬法案", "用确定时程换同僚支持，战争预算再添一笔。", "stat.political_capital -= 3\nstat.cabinet_unity += 3", {"艾德礼", "工党"}, {"伍德", "财政部"}, "polite"},
     {"bonus", "签技能津贴与托儿补贴", "把钱定向投给缺人的岗位，全行业同酬派仍会反对。", "stat.political_capital -= 1\nstat.ic += 1\nstat.commons -= 1", {"供应部", "财政部"}, {"工会", "工党后座"}, "bureaucratic"}},
    {"bread_market", "bread", "ration", "配给券黑市", "粮食部", "配给券开始流进黑市，小面包铺担心紧查会先查到守规矩的人。", 18,
     {"inspect", "抽查批发登记簿", "砍掉倒卖链条，登记和稽核会挤占地方人手。", "war.ration_days -= 5\nstat.public -= 2", {"粮食部", "配给监督员"}, {"小商户", "地方议会"}, "bureaucratic"},
     {"relief", "给缺粮街区增发救济券", "先消掉黑市需求，再从公共预算补面粉。", "stat.political_capital -= 3\nstat.public += 3", {"工党", "地方议会"}, {"财政部", "粮食部"}, "warm"}},
    {"bread_cost", "bread", "subsidy", "补贴压住价格，仓库见底", "粮食部", "面包价稳住了，财政部和港务部门催问怎么弥补库存缺口。", 18,
     {"buy", "高价补购一季面粉", "保住供应，代价是让出一段海运运力。", "stat.political_capital -= 3\nstat.public += 3", {"粮食部", "面包商"}, {"海军部", "财政部"}, "bold"},
     {"quota", "给批发商设分区上限", "让缺货街区先拿货，批发商得交出定价权。", "war.ration_days -= 4\nstat.press -= 1", {"地方议会", "工党"}, {"批发商", "财政部"}, "bureaucratic"}},
    {"hospital_relocation", "hospital", "requisition", "疗养院搬迁风波", "克莱门汀", "被腾出的病人和军伤员都需要床位。克莱门汀问这笔搬迁费打算让谁付。", 17,
     {"restore", "出钱安置原有病人", "保住军用床位，也承担民用转运费用。", "stat.political_capital -= 3\npeople.clementine.trust += 4\nstat.public += 2", {"克莱门汀", "卫生部"}, {"财政部", "陆军部"}, "warm"},
     {"share", "恢复一翼民用病房", "病人可以就地留院，军医须用备用病房接收伤员。", "stat.public += 3\nwar.theater.home.readiness -= 0.06", {"卫生部", "地方议会"}, {"军医处", "陆军部"}, "polite"}},
    {"hospital_dispute", "hospital", "requisition", "疗养院业主提出赔偿", "内政部", "军医已入住，被征用院舍的维修费与赔偿申请堆到了郡议会。", 27,
     {"pay", "按独立估价补偿", "地方愿意继续供给维修工，国库当月列支。", "stat.political_capital -= 2\nstat.commons += 3", {"内政部", "郡议会"}, {"伍德", "财政部"}, "bureaucratic"},
     {"lease", "签订限期租约与修复担保", "花时间逐项核对，换取清楚的交还日期。", "stat.commons += 1\nstat.cabinet_unity -= 1", {"财政部", "卫生部"}, {"郡议会", "院舍业主"}, "polite"}},
    {"hospital_supplies", "hospital", "build", "野战医院挤兑医疗物资", "军医处", "新院先后领用了各郡预留的敷料和药品，民用医院发来缺货单。", 17,
     {"purchase", "征订应急医疗批次", "不撤新床位，把成本和运力记入军费。", "stat.political_capital -= 3\nstat.public += 2", {"军医处", "卫生部"}, {"伍德", "财政部"}, "bold"},
     {"triage", "共建军民药械调拨表", "保障急症，低优先级手术和军医配额会被压缩。", "stat.public += 3\nwar.theater.home.readiness -= 0.05", {"卫生部", "克莱门汀"}, {"军医处", "陆军部"}, "bureaucratic"}},
    {"hospital_staff", "hospital", "build", "新病房缺护士", "卫生部", "工兵搭好了病房，能排进夜班的护士不到编制一半。", 27,
     {"train", "出资训练志愿护士", "地方医院无需割人，助教和津贴都要另拨。", "stat.political_capital -= 2\nstat.public += 2", {"克莱门汀", "卫生部"}, {"伍德", "财政部"}, "warm"},
     {"rotate", "安排军民护士轮调", "新病房先开起来，地方医院要加一个轮班。", "war.theater.home.readiness += 0.06\nstat.public -= 2", {"军医处", "陆军部"}, {"卫生部", "地方医院"}, "bold"}},
    {"honours_roll", "honours", "", "授勋名单上的空白", "王宫侍从", "授勋批示传到王宫，后座议员要知道商船队与民防人员如何列功。", 23,
     {"publish", "公开军民两份提名标准", "一视同仁，但军部要公开说明几个落选案。", "stat.commons += 3\nstat.generals -= 2", {"民防志愿队", "工党"}, {"陆军部", "参谋长委员会"}, "bold"},
     {"review", "增设王室民防嘉奖名册", "军功标准不变，另请地方议会核查民防贡献。", "stat.crown += 3\nstat.political_capital -= 2", {"王宫", "军部"}, {"财政部", "地方议会"}, "polite"}},
    {"india_delegation", "india", "", "德里请派代表", "印度事务部", "国大党收到伦敦的批示，要求明确由谁谈征募与战后政治安排。", 21,
     {"invite", "邀请跨党派代表来伦敦", "谈判有了正式席位，总督会抗议失去议程控制。", "stat.political_capital -= 3\nstat.dominions += 3", {"工党", "印度事务部改革派"}, {"驻印总督", "保守党后座"}, "polite"},
     {"mission", "派联络团赴德里公开听证", "先保住征募合作，自治派仍会要求时间表。", "stat.manpower += 0.12\nstat.commons -= 1", {"印度事务部", "陆军部"}, {"工党后座", "国大党"}, "bureaucratic"}},
    {"pow_wages", "pow", "", "收成与工钱", "劳工部", "战俘劳役的批示改变了收割人手，农场主和工会要求一份共同的工资表。", 19,
     {"wages", "给英国季工设工资底线", "赢回工会合作，农场主得提高预支款。", "stat.public += 2\nstat.political_capital -= 2", {"贝文", "工会"}, {"农场主联合会", "财政部"}, "polite"},
     {"mechanize", "拨机械队补缺工农场", "保住收成，其他部门得再等一批设备。", "stat.manpower += 0.08\nstat.ic -= 1", {"粮食部", "农场主联合会"}, {"供应部", "陆军部"}, "bold"}},
    {"eastend_rebuild", "eastend", "", "水塔修好了，接下来修哪儿", "内政部", "东区的抢修批示已经执行，街坊在防空洞与住房之间争同一批砖。", 22,
     {"shelter", "把砖先拨给公共防空洞", "把危险挡在下次空袭前，仍有住户回不了家。", "stat.national_will += 2\nstat.public -= 1", {"民防司", "内政部"}, {"东区租户委员会", "地方议会"}, "bold"},
     {"homes", "拨砖抢修可入住住房", "先让人回家，防空洞仍要靠临时支撑。", "stat.public += 3\nstat.political_capital -= 2", {"东区租户委员会", "工党"}, {"民防司", "财政部"}, "warm"}},
};

std::string live_war_question(const Sim& sim) {
    const auto& world = sim.w;
    std::string text;
    for (auto change = world.war.territory_changes.rbegin(); change != world.war.territory_changes.rend(); ++change) {
        if (world.day - change->day > 12) break;
        if (change->fell) { text += change->summary; break; }
    }
    const bool yesterday = world.war.previous_bulletin_day >= 0 && world.war.previous_bulletin_day == world.day - 1;
    if (world.war.bulletin_day >= 0) text += date_str(yesterday ? world.war.previous_bulletin_day : world.war.bulletin_day) +
        "战报记载盟军伤亡约 " + std::to_string(yesterday ? world.war.casualties_yesterday : world.war.casualties_today) +
        " 人，平民伤亡约 " + std::to_string(yesterday ? world.war.civilian_yesterday : world.war.civilian_today) + " 人。";
    text += "大西洋商船运力剩 " + num(world.war.tonnage, 2) + " 百万吨，本次结算沉船 " + num(world.war.sunk_today_kt, 1) + " 千吨。";
    return text + sim.directive_snapshot()["title"].str() + "。";
}

}  // namespace

bool Sim::box_has(const std::string& key) const {
    if (one_shot(key) && (w.flag("policy_done_" + key) || w.flag("policy_closed_" + key))) return true;
    for (auto& b : w.box)
        if (b.id == key) return true;
    // 同类呈文的冷却：同一件事不要每隔几天就再递一次
    auto it = w.sub_last_day.find(key);
    if (it != w.sub_last_day.end()) {
        const int elapsed = w.day - it->second;
        const int cooldown = (key == "sub_commons" || key == "sub_divided_appeasers") ? 14 : key == "sub_press" ? 14 + (it->second & 7) : 7;
        if (elapsed < cooldown) return true;
    }
    return false;
}

void Sim::push_submission(BoxItem& it) {
    it.date = date_str(w.day);
    it.read = false;
    it.requires_decision = true;
    w.sub_delivered++;
    w.sub_today++;
    w.sub_last_day[it.id] = w.day;
    it.kind = it.kind.empty() ? "memo" : it.kind;
    prepare_submission(it);
    w.phase_fact(it.kind == "family" ? "family" : it.kind == "intel" ? "intel" : "box", "收到「" + it.title + "」。");
    w.box.push_back(it);
}

// 每阶段调用：把到期的呈文送进红盒子。红盒子里待决件超过 8 份就不再送。
void Sim::deliver_submissions() {
    if (w.day < parse_date("1940-05-10")) return;
    if (w.sub_day != w.day) { w.sub_day = w.day; w.sub_today = 0; }
    if (w.phase == 0) for (const auto& consequence : consequences) {
        const std::string key = std::string("sub_followup_") + consequence.key;
        const auto enacted = w.policy_enacted_day.find(std::string("sub_routine_") + consequence.policy);
        if (enacted == w.policy_enacted_day.end() || w.day < enacted->second + consequence.delay || box_has(key)) continue;
        if (*consequence.branch && !w.flag(std::string("policy_") + consequence.policy + "_" + consequence.branch)) continue;
        BoxItem it;
        it.id = key; it.title = consequence.title; it.from = consequence.from; it.body = consequence.body;
        it.due = w.day + 6;
        it.options = {consequence.first, consequence.second};
        it.on_expire = "stat.public -= 1\nstat.opposition_threat += 1";
        push_submission(it);
    }
    if (w.phase == 2) {
        for (const auto& report : w.intel.assessments) {
            if (report.day != w.day - 1 || report.state != "pending") continue;
            const std::string id = "intel_dispatch_" + report.id;
            if (box_has(id)) continue;
            BoxItem dispatch;
            dispatch.id = id;
            dispatch.title = "情报急电：" + report.question;
            dispatch.from = report.source_name;
            dispatch.date = date_str(w.day);
            dispatch.kind = "intel";
            dispatch.preview = report.claim;
            dispatch.body = report.claim + " 发报单位估计可信度为 " + confidence_word(report.confidence) + "，原件可在情报室核实。";
            w.phase_fact("intel", "收到" + dispatch.from + "的评估：" + report.question);
            w.box.insert(w.box.begin(), std::move(dispatch));
        }
    }
    if (w.phase == 0 && w.day - w.last_proposal_day >= 15 && w.proposals.empty() && w.day % 15 == 0) {
        w.toast("内阁已十五天没有收到新提案。参谋部还在等下一轮训令。");
        w.diary_add("半个月没有下过提案。阁员们在等我的意图。");
        w.phase_fact("politics", "内阁已十五天没有收到新提案。");
        w.add_stat("cabinet_unity", -1.0);
        w.add_stat("generals", -1.0);
    }
    int pending = 0;
    for (auto& b : w.box)
        if (b.requires_decision) ++pending;
    if (pending >= 8) return;   // 待决件满 8 份就先不递：开局就带 6 份，不能一上来就堵死
    if (w.sub_today >= 4) return;   // 每天最多送四份：忙，但不是洪水
    int budget = std::min({2, w.phase + 1 - w.sub_today, 8 - pending});

    // ---- 困难模式绝境呈文：主和派逼宫 & 罗斯福跨大西洋紧急驰援 ----
    if (w.flag("britain_divided") && !box_has("sub_divided_appeasers") && budget > 0) {
        BoxItem it;
        it.id = "sub_divided_appeasers";
        it.title = "投降派联合逼宫";
        it.from = "内阁秘书处（急呈）";
        it.urgent = true;
        it.due = w.day + 3;
        it.body = "伦敦失守后，哈利法克斯与数位保守党元老连夜递来联署备忘录，要求经中立国渠道探问体面停火条件。"
                  "工党阁员与北方选区议员则敦促下院通过紧急抗战决议。内阁与后座都在等你的表态。";
        it.options = {
            {"crush", "力压主和派，重申抗战到底",
             "动用首相威信把联署压下去，要求内阁一致签署北方继续抗战声明。",
             "stat.political_capital -= 4\nmind.stress += 10\nstat.cabinet_unity += 5\nstat.commons += 5\nstat.national_will += 4\nstat.opposition_threat -= 4\ndiary.add \"压下内阁里的停火联署。英国还在打，绝不递白旗。\"",
             {"艾德礼", "贝文", "布鲁克"}, {"哈利法克斯", "保守党元老"}, "bold"},
            {"mobilize", "赴北方议会演说，借民意顶住逼宫",
             "连夜北上向工业区议员与民众喊话，靠民间斗志迫使主和派收手，代价是透支精力。",
             "mind.stress += 14\nbody.health -= 2\nstat.public += 5\nstat.national_will += 6\nwar.theater.home.morale += 0.10\nwar.theater.home.readiness += 0.08\ndiary.add \"去北方发表了演说。嗓子哑了，但人们愿意继续顶着。\"",
             {"下院后座", "北方工会"}, {"莫兰", "保守党党鞭"}, "firm"},
            {"negotiate", "授权哈利法克斯试探停火条件",
             "同意经瑞士方面递话问询德方要价——一旦迈出这一步，战时内阁的抗战路线将就此终结。",
             "flag.halifax_peace = true\ndiary.add \"我点了头，让哈利法克斯去问停火条件。\"",
             {"哈利法克斯", "主和派"}, {"艾德礼", "艾登", "参谋长委员会"}, "polite"},
        };
        it.on_expire = "stat.cabinet_unity -= 6\nstat.commons -= 6\nstat.opposition_threat += 5\n"
                       "toast \"逼宫备忘录逾期未答复，议会内要求和谈的呼声大涨。\"\n"
                       "diary.add \"我没能及时压住主和派的联署。\"";
        push_submission(it);
        --budget;
    }
    if ((w.flag("sealion_launched") || w.flag("britain_divided")) &&
        !w.flag("us_emergency_airlift") && !box_has("sub_us_emergency_aid") && budget > 0) {
        BoxItem it;
        it.id = "sub_us_emergency_aid";
        it.title = "罗斯福跨大西洋紧急驰援";
        it.from = post_holder(w, "foreign") + "（外交大臣）";
        it.urgent = true;
        it.due = w.day + 5;
        it.body = "华盛顿急电：罗斯福愿动用总统特别权限，经加拿大紧急转运一批战斗机、护航驱逐舰与步兵军火直抵克莱德河口，"
                  "并协调海外英联邦守备师回防，条件是提前开放大西洋与加勒比海基地租约。";
        it.options = {
            {"accept", "签字接受全套紧急驰援",
             "让出基地租约，立刻换回 240 架战斗机、12 艘护航舰、大宗步兵军火与一支加拿大援英师。",
             "flag.us_emergency_airlift = true\nstat.imperial_integrity -= 4\nstat.political_capital -= 2\nstat.usa += 6\nwar.stock fighter 240\nwar.escorts += 12\nwar.stock inf_eq 600\nwar.theater.home.readiness += 0.25\nwar.theater.home.morale += 0.18\nmind.positive += 12\ndiary.add \"签了字。美国人的飞机和加拿大援兵正在跨过北大西洋。\"",
             {"参谋长委员会", "艾登"}, {"帝国事务部", "保守党帝国派"}, "bold"},
            {"bargain", "只取军火，暂缓基地租约",
             "保住帝国基地主权，但美方只能按常规配额减半拨付飞机与装备。",
             "flag.us_emergency_airlift = true\nstat.political_capital -= 4\nstat.usa -= 3\nwar.stock fighter 120\nwar.escorts += 6\nwar.stock inf_eq 300\nwar.theater.home.readiness += 0.12\nwar.theater.home.morale += 0.08\ndiary.add \"没把基地全交出去，换回来的军火少了一半。\"",
             {"帝国事务部", "自治领事务部"}, {"参谋长委员会", "财政部"}, "polite"},
        };
        it.on_expire = "stat.usa -= 3\ntoast \"华盛顿紧急驰援窗口已过，货轮改道常规航线。\"";
        push_submission(it);
        --budget;
    }

    static const bool orders_off = std::getenv("DH_NO_ORDERS") != nullptr;   // 诊断用
    // ---- 0a) 战区候命：训令过期 14 天，指挥官来要一道命令 ----
    // 一次最多递两份：五六个战区同时过期，也不能一天之内把红盒子塞满。
    int orders_pushed = 0;
    for (auto& t : w.war.theaters) {
        if (w.phase != 1 || orders_off) break;
        if (budget <= 0 || orders_pushed >= 2) break;
        if (t.foreign || t.control <= 0.1 || !WarSim::posture_reason(w, t, "defend").empty()) continue;
        int stale = w.day - t.last_order_day;
        if (stale < 14) continue;
        std::string key = "sub_orders_" + t.id;
        if (box_has(key)) continue;
        const Person* cm = w.person(t.commander);
        std::string who = cm ? cm->short_name : "值班指挥官";
        BoxItem it;
        it.id = key;
        it.title = t.name + "战区候命";
        it.from = who + "（战区指挥官）";
        it.due = w.day + 4;
        it.body = who + "来电：" + t.name + "战区已经 " + std::to_string(stale) + " 天没有新训令，现在执行的是「" +
                  POSTURE_ZH(t.posture) + "」。他问：还照这个打，还是换一套？";
        it.options = theater_options(it, t);
        it.on_expire = "stat.generals -= 2\n"
                       "toast \"" + t.name + "战区候命的呈文压了四天没人批：指挥官自己拿了主意。\"\n"
                       "diary.add \"" + t.name + "战区在等一道训令，红盒子里没人批。\"";
        push_submission(it);
        ++orders_pushed;
        --budget;
    }

    // ---- 0) 三军首长候命：十二天没有新的战区训令，参谋部会来要个说法 ----
    // 不作为的代价要看得见：不下训令等于让阁员替你捏一把汗。
    if (w.phase == 1 && budget > 0) {
        int worst_stale = 0, stale_n = 0;
        std::string worst_name;
        for (auto& t : w.war.theaters) {
            if (t.foreign || t.control <= 0.1) continue;
            int st = w.day - t.last_order_day;
            if (st >= 21) ++stale_n;
            if (st > worst_stale) { worst_stale = st; worst_name = t.name; }
        }
        // 两个以上战区都在等命令：首长们要一起发难了
        if (!orders_off && stale_n >= 2 && !box_has("sub_chiefs")) {
        BoxItem it;
        it.id = "sub_chiefs";
        it.title = "三军首长候命";
        it.from = "参谋长委员会";
        it.due = w.day + 4;
        it.body = worst_name + "战区已经 " + std::to_string(worst_stale) + " 天没有新训令。参谋部在等你的意图："
                  "哪条战线主守，哪条主攻，还是维持现状？首长们不反对你的判断，他们反对的是没有判断。";
        it.options = {
            {"acknowledge", "维持现状：各战区按现有训令",
             "我先叫他们照旧打。回头要是参谋部还来问，我就欠他们一道像样的训令。",
             "war.order_ack\ndiary.add \"告诉参谋部：各战区按现有训令。\""},
            {"convene", "召集参谋会议：把基调定下来",
             "我把三军首长都叫来，当面说清楚打算守哪儿，免得他们各自猜一套。",
             "war.order_ack\nstat.political_capital -= 2\nstat.generals += 3\nstat.cabinet_unity += 1\ndiary.add \"召集三军首长，把战区基调重新交代了一遍。\""},
        };
        it.on_expire = "stat.cabinet_unity -= 3\nstat.generals -= 4\n"
                       "toast \"三军首长候命的呈文压了四天没人批：他们在阁议上自己吵了起来。\"\n"
                       "diary.add \"参谋部要训令的呈文压在红盒子里没人批。\"";
        push_submission(it);
        --budget;
        }
    }

    // ---- 1) 战区告急：士气或控制吃紧，指挥官要个说法 ----
    for (auto& t : w.war.theaters) {
        if (w.phase != 1 || budget <= 0) break;
        if (t.foreign || !WarSim::posture_reason(w, t, "defend").empty()) continue;
        if (t.morale >= 0.45 && t.control >= 0.4) continue;
        std::string key = "sub_theater_" + t.id;
        if (box_has(key)) continue;
        const Person* cm = w.person(t.commander);
        std::string who = cm ? cm->short_name : "值班指挥官";
        BoxItem it;
        it.id = key;
        it.title = t.name + "战区告急";
        it.from = who + "（战区指挥官）";
        it.urgent = true;
        it.due = w.day + 3;
        it.body = who + "来电：" + t.name + "战区士气 " + pct(t.morale) + "，控制 " + pct(t.control) + "，准备度 " + pct(t.readiness) +
                  "。他请求增援，或者允许他收缩防线。";
        it.options = theater_options(it, t);
        it.on_expire = "war.theater." + t.id + ".morale -= 0.10\nwar.theater." + t.id + ".control -= 0.05\nstat.political_capital -= 2\ntoast \"" + t.name + "战区的请示过期了：指挥官自己拿了主意。\"\ndiary.add \"" + t.name + "战区的请示在红盒子里压了三天。指挥官自己拿了主意。\"";
        push_submission(it);
        --budget;
    }

    // ---- 2) 战区请战：准备度够了，指挥官想打 ----
    for (auto& t : w.war.theaters) {
        if (w.phase != 1 || budget <= 0) break;
        if (t.foreign) continue;
        if (t.readiness < WarSim::attack_readiness_gate() + 0.12 || t.morale < 0.55) continue;
        if (t.posture == "attack" || !WarSim::posture_reason(w, t, "attack").empty()) continue;
        std::string key = "sub_offensive_" + t.id;
        if (box_has(key)) continue;
        const Person* cm = w.person(t.commander);
        std::string who = cm ? cm->short_name : "值班指挥官";
        BoxItem it;
        it.id = key;
        it.title = t.name + "战区请战";
        it.from = who + "（战区指挥官）";
        it.due = w.day + 4;
        it.body = who + "报告：" + t.name + "战区准备度 " + pct(t.readiness) + "，士气 " + pct(t.morale) +
                  "。他认为现在可以转入攻势。进攻会消耗准备度，也会招来反扑。";
        it.options = theater_options(it, t);
        it.on_expire = "war.theater." + t.id + ".readiness -= 0.04\ntoast \"" + t.name + "战区的请战过期了。\"\ndiary.add \"" + t.name + "战区的请战压了四天，没有回音。\"";
        push_submission(it);
        --budget;
    }

    // ---- 11) 日常请示：首相的桌子永远有小事。小事里有人。 ----
    if (w.phase == 0 && budget > 0 && (w.day % 7 != 3 || box_has("sub_commons"))) {
        struct Routine {
            const char* key;
            const char* title;
            const char* from;
            const char* body;
            int due;
            std::vector<BoxOption> options;
            const char* on_expire;
        };
        static const std::vector<Routine> POOL = {
            {
                "sub_routine_pow", "战俘做工", "陆军部（战俘处）",
                "战俘处报告：现在关着四万德国俘虏，农场和矿场都缺人。战俘处问要不要让他们出来做工。"
                "工会反对——他们说那等于抢英国工人的饭碗。日内瓦公约允许战俘做工，但军官不能。",
                5,
                {
                    {"work", "放出来做工：农场和矿场",
                     "我能从营里调人去农场和矿上。工会问起原先说好的工钱，我得给个交代。",
                     "stat.manpower += 0.15\nstat.press -= 2\nstat.public -= 1\ndiary.add \"我批准让德国战俘出来做工。工会很不高兴。\""},
                    {"no", "不放：英国工人优先",
                     "我先守住答应英国工人的话。眼看收成要进仓，粮食部恐怕还会来找我。",
                     "stat.public += 1\ndiary.add \"战俘不放出来做工。\""},
                },
                "stat.manpower -= 0.02\ntoast \"战俘做工的事没人批：战俘处按惯例不放人。\"\ndiary.add \"战俘做工的事在红盒子里压了五天。\"",
            },
            {
                "sub_routine_women", "妇女辅助队扩编", "劳工部",
                "劳工部建议把妇女辅助服务队的征召年龄从 20 岁降到 18 岁，"
                "这样能多出三万人去开卡车、管电台、在军工厂三班倒。工会同意，但要求同工同酬。",
                5,
                {
                    {"expand", "扩编：降到 18 岁，同工同酬",
                     "我愿意让十八岁的姑娘来帮忙。既然做的是同一班活，我没脸叫她们少拿钱。",
                     "stat.manpower += 0.25\nstat.political_capital -= 2\nstat.public += 1\ndiary.add \"妇女辅助队扩编到 18 岁，同工同酬。\""},
                    {"expand_cheap", "扩编：降到 18 岁，不提同工同酬",
                     "我先把人招齐，工资以后再议。工会准会问我为什么不现在答复。",
                     "stat.manpower += 0.25\nstat.public -= 2\ndiary.add \"妇女辅助队扩编了，同工同酬没提。\""},
                },
                "diary.add \"妇女辅助队扩编的事我没有批。\"",
            },
            {
                "sub_routine_bread", "面包配给", "粮食部",
                "粮食部报告：小麦进口量比去年同期少了三成。面包铺排队排到了街角。"
                "粮食部问要不要现在就实行面包配给——每人每周六条，或者用补贴保住面包的零售价。",
                4,
                {
                    {"ration", "现在就配给：每人每周六条",
                     "我得趁面粉还在库里定下份额。面包铺门口那些人骂谁，我听着就是。",
                     "stat.public -= 3\nwar.ration_days = 0\nstat.national_will += 1\ndiary.add \"我批准了面包配给。\""},
                    {"subsidy", "补贴面包价格",
                     "我可以拨钱压住面包价。先问粮食大臣，他手里还有多少面粉可卖。",
                     "stat.political_capital -= 3\nstat.public += 2\ndiary.add \"我批了一笔面包补贴。\""},
                },
                "war.ration_days += 10\ntoast \"面包配给没人批：排队的人越来越多。\"\ndiary.add \"面包配给的事在红盒子里压了四天。\"",
            },
            {
                "sub_routine_hospital", "战地医院", "陆军部（军医处）",
                "军医处报告：贝德福德的军医院满了，伤兵睡在走廊里。军医处问能不能征用两所疗养院，"
                "那是给结核病人和老人住的——他们得挪地方。",
                4,
                {
                    {"requisition", "征用：伤兵优先",
                     "我想先把伤兵从走廊搬进病房。签字之前，我得问清疗养院原先的人要送到哪儿。",
                     "stat.national_will += 1\nstat.public -= 2\nmind.meaning_sources.duty += 0.02\ndiary.add \"我批准征用两所疗养院给伤兵。\""},
                    {"build", "新建野战医院：花钱花时间",
                     "我宁可另搭一所医院。贝德福德那条走廊还得挤几天，我得先拨人手过去。",
                     "stat.political_capital -= 3\nstat.national_will += 1\nstat.public += 1\ndiary.add \"我批了新建野战医院。\""},
                },
                "stat.national_will -= 1\ntoast \"战地医院的事没人批：伤兵还睡在走廊里。\"\ndiary.add \"战地医院的事在红盒子里压了四天。\"",
            },
            {
                "sub_routine_honours", "授勋名单", "陆军部（勋衔司）",
                "勋衔司送来一份名单：三十七个人，有的在敦刻尔克，有的在挪威，有的已经死了。"
                "名单按字母排，不按战功排。陆军部问要不要按战功重排——那要再等两周。",
                5,
                {
                    {"as_is", "照名单批",
                     "我可以今天签字。那几位姓氏排得靠前的人，倒未必真该先从国王手里接勋章。",
                     "stat.political_capital += 1\nstat.public += 1\ndiary.add \"照名单批了授勋。\""},
                    {"reorder", "按战功重排：等两周",
                     "我请陆军部把战功逐条查清。晚两周再发，总比让活着的战友替死人来争强。",
                     "stat.public += 2\nstat.political_capital -= 1\ndiary.add \"让勋衔司按战功重排授勋名单。\""},
                },
                "stat.public -= 1\ntoast \"授勋名单没人批：名单上的人还在等。\"\ndiary.add \"授勋名单在红盒子里压了五天。\"",
            },
            {
                "sub_routine_bereaved", "一位母亲的来信", "私人信件",
                "一位母亲写信来，说她儿子在法国失踪了，部队说‘可能阵亡’。她不要抚恤金，"
                "她只想知道：他最后是不是在岸上。信里附了一张照片，照片上的人穿着不合身的军装。",
                6,
                {
                    {"write", "亲自回信：把知道的都告诉她",
                     "我把照片翻过来看看有没有名字。要是能查到那天最后一班船，我就亲自告诉她。",
                     "mind.meaning_sources.family += 0.02\nstat.public += 1\ndiary.add \"给一位母亲回了信。她儿子最后是在岸上的。\""},
                    {"official", "让陆军部按格式回",
                     "我可以让陆军部照章答复。那张照片大概也会同一封印好的信原样退回去。",
                     "diary.add \"让陆军部按格式回了那封信。\""},
                },
                "diary.add \"那封信我没有回。它还在盒子里。\"",
            },
            {
                "sub_routine_constituency", "选区请愿", "选区党部",
                "选区来函：镇上要修一条被炸坏的路，学校屋顶漏了，还有一家工厂的工人因为停电停工。"
                "党部问首相能不能批一笔钱——战时预算里没有这一项。",
                5,
                {
                    {"fund", "批一笔：挤战时预算",
                     "这笔钱原来另有去处。可学校屋顶再漏一场雨，孩子们连一间干教室也没有了。",
                     "stat.political_capital -= 2\nstat.public += 2\nstat.commons += 1\ndiary.add \"给选区批了一笔钱修路。\""},
                    {"refer", "转给地方政府",
                     "我把事交回地方。得问清他们还能不能借到工人，否则信才寄到，屋顶又漏了。",
                     "stat.public -= 1\ndiary.add \"选区的请愿转给了地方政府。\""},
                },
                "stat.public -= 2\ntoast \"选区的请愿没人批。\"\ndiary.add \"选区的请愿在盒子里压了五天。\"",
            },
            {
                "sub_routine_soldier", "一名士兵的请求", "陆军部（人事）",
                "一份转呈：一名下士申请从后方调回前线，理由是他弟弟在同一个营。"
                "营长说这人枪法好，留着有用；人事司说规矩不许。",
                4,
                {
                    {"approve", "批准：让他去",
                     "我懂他为什么想和弟弟待在一处。签完这张调令，我恐怕就要替他们的母亲捏把汗。",
                     "stat.public += 1\nstat.political_capital -= 1\ndiary.add \"批准一名下士调回前线：他弟弟在那个营。\""},
                    {"deny", "不批：规矩就是规矩",
                     "我按人事司的规矩办。叫人告诉那下士，起码写清是谁不肯放他走。",
                     "diary.add \"没有批准那名下士的调动。\""},
                    {"commute", "改派：他弟弟调到他这一营",
                     "我问问能不能把弟弟调回来。前线少个熟手，至少两兄弟能照看彼此。",
                     "stat.political_capital -= 2\ndiary.add \"把那名下士的弟弟调到了后方。\""},
                },
                "diary.add \"那名下士的请求没有批。\"",
            },
            {
                "sub_routine_king", "国王的口信", "王宫侍从",
                "国王让人带话：他想请首相去王宫吃晚饭，‘不谈公事’。侍从说国王最近睡得不好。",
                3,
                {
                    {"go", "去：陪国王吃一顿晚饭",
                     "我叫秘书把晚上的事往后推一推。陛下若不愿说睡不着的缘故，我陪他吃完饭也好。",
                     "stat.crown += 3\nmind.sleep_debt -= 0.5\ndiary.add \"去王宫陪国王吃了晚饭。他没提公事。\""},
                    {"send_regards", "托人带话：今晚走不开",
                     "我托侍从说改日去。最好当场给个日子，别叫陛下也得等我的回话。",
                     "stat.crown -= 1\ndiary.add \"给王宫带话：今晚走不开。\""},
                },
                "stat.crown -= 2\ndiary.add \"国王的晚饭没有去。\"",
            },
            {
                "sub_routine_eastend", "东区的请愿", "内政部（民防）",
                "东区来了一份请愿书，三千人签名：防空洞太挤，街上的瓦砾没人清，"
                "还有一个区的水塔被炸了三天没修。请愿书末尾有一行铅笔字：‘我们知道首相也睡不着。’",
                4,
                {
                    {"visit", "亲自去一趟东区",
                     "我想去东区看看那座水塔。三天没水还能在请愿书上惦记我睡不睡得着，我得见见写字的人。",
                     "stat.political_capital -= 2\nstat.public += 4\nstat.national_will += 1\ndiary.add \"去了东区。防空洞里挤满了人，他们认得我。\""},
                    {"order", "下令抢修：不亲自去",
                     "我不必到场也能叫工程队开工。明早要秘书问一声，第一车配件送到了没有。",
                     "stat.public += 1\ndiary.add \"下令抢修东区的水塔。\""},
                },
                "stat.public -= 3\ntoast \"东区的请愿没人批。\"\ndiary.add \"东区的请愿书在盒子里压了四天。\"",
            },
            {
                "sub_routine_india", "印度的请愿", "印度事务部",
                "印度事务部转来一份备忘录：国大党要求在战后成立一个由印度人组成的临时政府，"
                "作为参战的交换。备忘录的页边有英国驻印总督的一行批注：‘现在谈这个，是把绳子递给人家。’",
                7,
                {
                    {"promise", "原则同意：战后谈",
                     "我肯答应把这事摆上战后的议程。总督会生气，我最好先想清楚到时候还能退几步。",
                     "stat.political_capital -= 2\ndiary.add \"对印度松了口：战后谈。\""},
                    {"consult", "先问一问总督和盟国",
                     "我先问问总督，再听听盟国怎么说。只求他们别把我这封询问函当作答复。",
                     "diary.add \"印度的备忘录转给了总督和盟国。\""},
                },
                "diary.add \"印度的请愿没有批。\"",
            },
            {
                "sub_routine_thanks", "一封孩子的信", "私人信件",
                "一个八岁的孩子写信来，说她把零花钱寄给了红十字会，问首相能不能告诉她"
                "‘我们会不会赢’。信是用铅笔写的，句号点得很重。",
                5,
                {
                    {"reply", "回信：告诉她会赢",
                     "我找张信纸亲自写。我可以告诉她我有信心，只是别顺手许她一个打完仗的日子。",
                     "mind.meaning_sources.family += 0.02\nstat.public += 1\ndiary.add \"给一个八岁的孩子回了信。\""},
                    {"no_reply", "不回：让秘书代复",
                     "我请秘书回信，记得把名字抄对。那孩子攒了好些日子的钱，准能看出这封信是不是我写的。",
                     "diary.add \"那封孩子的信交给秘书代复了。\""},
                },
                "diary.add \"那封孩子的信没有回。\"",
            },
        };
        // 轮着递：每次挑池子里当前能递的第一份（每份只结案一次）
        for (auto& r : POOL) {
            if (budget <= 0) break;
            std::string key = r.key;
            if (box_has(key)) continue;
            BoxItem it;
            it.id = key;
            it.title = r.title;
            it.from = r.from;
            it.due = w.day + r.due;
            it.body = r.body;
            it.options = r.options;
            it.on_expire = r.on_expire;
            push_submission(it);
            --budget;
            break;   // 一次只递一份日常请示
        }
    }

    // ---- 3) 产线短缺：供应大臣要转产 ----
    for (auto& p : w.war.production) {
        if (w.phase != 0 || budget <= 0) break;
        if (p.id == "civilian" || p.need <= 0) continue;
        if (p.stock >= p.need * 0.7) continue;
        std::string key = "sub_prod_" + p.id;
        if (box_has(key)) continue;
        std::string who = post_holder(w, "labour_service");
        if (who.empty()) who = "供应大臣";
        BoxItem it;
        it.id = key;
        it.title = p.name + "短缺";
        it.from = who + "（劳工与兵役）";
        it.due = w.day + 5;
        it.body = who + "呈报：" + p.name + "库存 " + num(p.stock) + "，需求 " + num(p.need) +
                  "。他建议从民用品线转两座工厂过来。转产要十天上下，产线效率会掉一截。";
        it.options = {
            {"reallocate", "批准转产：民用品线抽两座",
             "我可以拨两家厂去救急。粮食大臣下次来报配给，我也得听完。",
             "stat.political_capital -= 2\nwar.production " + p.id + " +2\ndiary.add \"批准转产：" + p.name + "从民用品线抽两座工厂。\""},
            {"defer", "签急单：用加班保住民线",
             "给现有产线补一轮班次，保住民用品工厂，但工会反对靠加班顶缺口。",
             "stat.political_capital -= 1\nstat.public -= 1\nwar.production_rush " + p.id},
        };
        it.on_expire = "toast \"" + p.name + "短缺的呈报过期了。\"\ndiary.add \"" + p.name + "短缺的呈报在红盒子里压了五天。\"";
        push_submission(it);
        --budget;
    }

    // ---- 4) 科研立项：科学家与部门把方案递上来 ----
    // 研究位满了就不递：递上来也立不了项，只会让人白花资本。
    // 失败过的课题要等一阵才重新递；被压下或驳回的方案过一段时间也会再递（不是永久作废）。
    int active_research = 0;
    for (const auto& tech : w.war.techs) if (tech.active) ++active_research;
    for (auto& t : w.war.techs) {
        if (w.phase != 0 || budget <= 0 || active_research >= w.war.research_slots) break;
        if (t.done || t.active || w.day < t.retry_day) continue;
        std::string key = "sub_tech_" + t.id;
        if (box_has(key)) continue;
        auto cooling = [&](const std::string& flag, int days) {
            auto it = w.flag_day.find(flag);
            return it != w.flag_day.end() && w.flag(flag) && w.day - it->second < days;
        };
        if (cooling("tech_deferred_" + t.id, 45) || cooling("tech_rejected_" + t.id, 120)) continue;
        std::string who = post_holder(w, "pps");
        if (who.empty()) who = "科学顾问";
        BoxItem it;
        it.id = key;
        it.title = "科研立项：" + t.name;
        it.from = who + "（转呈）";
        it.due = w.day + 6;
        it.body = who + "转呈一份方案：" + t.name + "。" + t.desc + "预计需要 " + std::to_string(t.days) + " 天，经费要财政部批。" +
                  (t.failed > 0 ? "此前失败过 " + std::to_string(t.failed) + " 次（" + t.failure_note + "），这次改了方案。" : "");
        it.options = {
            {"fund", "批准立项：拨款开工",
             "我愿意拨款试做。几班人都在等机床，这次得说清先给谁。",
             "stat.political_capital -= 3\nwar.tech.start " + t.id + "\ndiary.add \"批准立项：" + t.name + "。\""},
            {"reject", "驳回：经费另有用处",
             "我把钱留给眼下用得上的东西。林德曼若来争，我得亲口告诉他为什么。",
             "stat.political_capital += 1\nflag.tech_rejected_" + t.id + " = true\npeople.lindemann.resentment += 3\ndiary.add \"驳回：" + t.name + "。\""},
        };
        it.on_expire = "flag.tech_deferred_" + t.id + " = true\ntoast \"" + t.name + "的方案过期了。\"\ndiary.add \"" + t.name + "的方案在红盒子里压了六天，没有回音。\"";
        push_submission(it);
        --budget;
    }

    // ---- 5) 外交建议：外相递条子 ----
    if (w.phase == 1) {
        static const char* ORDER[] = {"usa_convoys", "usa_lend", "dom_consult", "usa_tech", "spain_pressure", "turkey_pressure", "france_appeal"};
        for (auto id : ORDER) {
            if (budget <= 0) break;
            std::string key = std::string("sub_diplo_") + id;
            if (box_has(key)) continue;
            int until = (int)w.stat(std::string("diplo_cd_") + id, -1);
            if (w.day < until) continue;
            if (w.stat("political_capital") < 6) continue;
            std::string who = post_holder(w, "foreign");
            if (who.empty()) who = "外交大臣";
            static const std::map<std::string, std::pair<const char*, const char*>> INFO = {
                {"usa_convoys", {"请求驱逐舰与护航", "美国海军派护航舰，大西洋的压力会小一点。"}},
                {"usa_lend", {"请求租借物资", "工业产能与吨位都会涨一点。"}},
                {"dom_consult", {"征询自治领", "自治领会觉得被尊重。"}},
                {"usa_tech", {"提议雷达技术共享", "雷达与对美关系都会推进。"}},
                {"spain_pressure", {"拉拢西班牙", "西班牙向盟国靠拢，代价是吨位。"}},
                {"turkey_pressure", {"拉拢土耳其", "土耳其向盟国靠拢。"}},
                {"france_appeal", {"呼吁法国殖民地归附", "自由法国会壮大。"}},
            };
            auto it2 = INFO.find(id);
            if (it2 == INFO.end()) continue;
            BoxItem it;
            it.id = key;
            it.title = std::string("外交：") + it2->second.first;
            it.from = who + "（外交大臣）";
            it.due = w.day + 4;
            it.body = who + "建议：" + it2->second.first + "。" + it2->second.second + "要花政权资本，成败看对方态度。";
            it.options = {
                {"go", "批准：让他去办",
                 "我让外相探一探口风，别先替我许下收不回来的话。",
                 std::string("stat.political_capital -= 2\ndiplo.go ") + id + "\ndiary.add \"批准外相去办：" + it2->second.first + "。\""},
                {"drop", "先争取自治领联合背书",
                 "以较慢的共同立场换谈判筹码，外相担心错过对方的窗口。",
                 "stat.dominions += 2\nstat.political_capital -= 1\nstat.cabinet_unity += 1"},
            };
            it.on_expire = "toast \"外相的建议过期了。\"\ndiary.add \"外相的那条建议在红盒子里压了四天。\"";
            push_submission(it);
            --budget;
        }
    }

    // ---- 6) 医生：出现先兆 ----
    if (w.phase == 3 && budget > 0 && (!w.mind.warning_signs.empty() || w.mind.sleep_debt >= 5.0)) {
        std::string key = "sub_doctor";
        if (!box_has(key) && w.day - w.mind.coping_day > 2) {
            BoxItem it;
            it.id = key;
            it.kind = "doctor";
            it.title = "医生的意见";
            it.from = "莫兰医生";
            it.urgent = true;
            it.due = w.day + 2;
            std::string signs;
            for (size_t i = 0; i < w.mind.warning_signs.size(); ++i) {
                if (i) signs += "、";
                signs += MindEngine::warning_zh(w.mind.warning_signs[i]);
            }
            it.body = signs.empty() ? "莫兰医生查看了睡眠记录，建议这几天提早收起红盒子。" :
                       "莫兰医生看过你最近一周的记录，圈出这些先兆：" + signs + "。他建议这几天早点睡。";
            it.options = {
                {"rest", "听他的：这几天早睡",
                 "莫兰算过我欠了多少觉。我今晚早点收盒子，电报到明早再拆。",
                 "mind.sleep_debt -= 2.5\nmind.stress -= 3\nmind.regularity += 0.08\nbody.energy += 0.05\ndiary.add \"莫兰要我早睡。我答应了。\""},
                {"meds", "用药：巴比妥助眠",
                 "我今晚肯吃这一回药。天天靠它睡，早上开会时我还剩几分清醒？",
                 "mind.meds.barbiturate += 0.4\nmind.sleep_debt -= 1.5\ndiary.add \"莫兰给了巴比妥。\""},
            };
            it.on_expire = "mind.stress += 5\ntoast \"医生的意见在红盒子里压了两天。\"\ndiary.add \"莫兰的意见我没有回。\"";
            push_submission(it);
            --budget;
        }
    }

    const std::string weekday = weekday_zh(w.day);
    if ((w.phase == 3 || (w.phase == 2 && weekday == "星期六")) && budget > 0 &&
        (weekday == "星期六" || weekday == "星期日" || w.day % 5 == 0) && !box_has("sub_family")) {
        static const struct FamilyLetter {
            const char* person;
            const char* since;
            const char* title;
            const char* body;
            const char* reply;
            const char* effect;
        } letters[] = {
            {"clementine", "1940-05-10", "克莱门汀来信问作息", "克莱门汀托秘书捎话，问你昨夜睡了几个钟头，周末哪天能赶上晚饭。",
             "约好通电话", "mind.sleep_debt -= 0.5"},
            {"sarah", "1940-05-10", "莎拉想约家里吃饭", "莎拉问周日午饭能否留两个位置。她还夹了一张要替家里取回的衣物清单。",
             "回信确认午饭", "mind.stress -= 2"},
            {"clementine", "1940-05-10", "查特韦尔修缮报价", "管家报了两笔价：修东墙漏水处，另换温室一排玻璃。克莱门汀建议先把漏水止住。",
             "请管家先修东墙", "mind.stress -= 2"},
            {"randolph", "1941-01-01", "伦道夫托来前线急信", "伦道夫请你替他问一问前线人员的调动手续。信末附上部队地址，请把答复寄到那里。",
             "说明须由部队逐级呈报", "people.randolph.respect += 2"},
            {"mary", "1942-01-01", "玛丽在防空连的来信", "玛丽说她在防空连领了制服，轮值时住营房。下次休假她想回家取一双旧靴。",
             "回信，叫家里备好靴子", "people.mary.trust += 2"},
        };
        for (size_t offset = 0; offset < std::size(letters); ++offset) {
            const auto number = (static_cast<size_t>(w.day / 7) + offset) % std::size(letters);
            const auto& letter = letters[number];
            Person* sender = w.person(letter.person);
            if (!sender || !sender->alive || w.flag("dead_" + sender->id) || w.day < parse_date(letter.since)) continue;
            BoxItem it;
            it.id = "sub_family_letter_" + std::to_string(number + 1);
            if (box_has(it.id) || std::any_of(w.box.begin(), w.box.end(), [](const auto& item) { return starts_with(item.id, "sub_family"); })) continue;
            it.kind = "family";
            it.title = letter.title;
            it.from = sender->short_name;
            it.due = w.day + 5;
            it.body = letter.body;
            const std::string path = "people." + sender->id + ".";
            it.options = {
                {"write", letter.reply, "我该自己回这封信。家里等的是我的一句话，秘书写得再周到也没用。", path + "intimacy += 3\nmind.stress -= 1\n" + letter.effect +
                 "\nmind.meaning_sources.family += 0.02\ndiary.add \"家里来信。" + letter.reply + "。\""},
                {"later", "由秘书先回话", "我让秘书先报个平安。等家里又问起，我不能老说今晚走不开。", path + "resentment += 1"},
            };
            it.on_expire = path + "resentment += 3\ntoast \"" + sender->short_name + "的来信已经五天没回。\"";
            sender->recent_note = it.body;
            push_submission(it);
            --budget;
            break;
        }
    }

    // ---- 8) 报界质询：支持率或报界关系走低时，记者会堵在唐宁街门口 ----
    if (w.phase == 2 && budget > 0 && (w.stat("press") < 55 || w.stat("public") < 55 || campaign_active())) {
        std::string key = "sub_press";
        if (!box_has(key)) {
            BoxItem it;
            it.id = key;
            it.title = "报界质询";
            it.from = "新闻大臣（报界）";
            it.due = w.day + 2;
            it.body = "记者堵在唐宁街门口。" + live_war_question(*this) + "他们追问政府能公布哪些细节、何时交代下一步。";
            it.options = {
                {"brief", "开记者会：把话说清楚",
                 "我去见记者，把现在能讲的说清楚。说错一句，明早各家报纸都能替我印出来。",
                 "stat.political_capital -= 2\nstat.press += 4\nstat.public += 3\ndiary.add \"开了记者会。\""},
                {"statement", "发一份书面声明",
                 "我拟一份短声明。记者多半要追问，至少今晚不用在台阶上答话。",
                 "stat.press += 1\nstat.public += 1\ndiary.add \"给报界发了一份书面声明。\""},
            };
            it.on_expire = "stat.press -= 3\nstat.public -= 2\ntoast \"报界的质询没人理：明天的报纸会自己找话说。\"\ndiary.add \"报界的质询在红盒子里压了两天。\"";
            push_submission(it);
            --budget;
        }
    }

    // ---- 9) 下院质询 ----
    if (w.phase == 0 && budget > 0 && w.day % 7 == 3) {
        std::string key = "sub_commons";
        if (!box_has(key)) {
            BoxItem it;
            it.id = key;
            it.title = "下院质询";
            it.from = "党鞭（下院）";
            it.due = w.day + 2;
            it.body = "党鞭递话：后座议员要求就战况质询。" + live_war_question(*this) + "他们要核对战时拨款与战地急需是否相符。";
            it.options = {
                {"attend", "亲自去答问",
                 "我自己去下院。后座那几位积了一星期的问题，我得让他们问出来。",
                 "stat.political_capital -= 1\nstat.commons += 4\nstat.opposition_threat -= 3\ndiary.add \"去下院答了问。\""},
                {"send_minister", "派一位大臣去顶",
                 "我请一位大臣替我回答。他若被追问到我的决定，散会以后还得我来解释。",
                 "stat.commons += 1\ndiary.add \"派大臣去下院答问。\""},
            };
            it.on_expire = "stat.commons -= 3\nstat.opposition_threat += 3\ntoast \"下院质询没人去：后座议员在走廊里骂。\"\ndiary.add \"下院质询没人去。\"";
            push_submission(it);
            --budget;
        }
    }

    // ---- 10b) 间谍：军情五处抓住德国间谍，首相决定怎么处置 ----
    if (w.phase == 2 && budget > 0 && w.day >= parse_date("1940-06-01") && !box_has("sub_spy")) {
        // 抓到间谍的概率随时间上升（双面间谍越多，德国人越敢派）
        double p = 0.012;   // 每阶段约 1%：军情五处一年抓不了几个
        if (w.rng.uniform() < p) {
            w.intel.spies_caught++;
            BoxItem it;
            it.id = "sub_spy";
            it.kind = "intel";
            it.title = "抓住一名德国间谍";
            it.from = "军情五处";
            it.urgent = true;
            it.due = w.day + 3;
            it.body = "军情五处报告：在南安普敦抓住一名德国间谍，随身带着一台电台和一本密码本。"
                      "他招了：还有两个人在伦敦。军情五处问首相怎么处置——处决会让德国人知道这条线断了，"
                      "策反则能让他替我们给德国人喂假情报。";
            it.options = {
                {"turn", "策反：让他替我们喂假情报",
                 "我想留他一命，让情报处试着用他。要是他两头说谎，我得先知道我们还能收手。",
                 "stat.political_capital -= 2\nintel.double_agents += 1\ndiary.add \"策反了一名德国间谍。\""},
                {"execute", "处决",
                 "我可以签字处决。下一批人还是会来，我也再问不出这个人的上家了。",
                 "intel.spies_executed += 1\nstat.public += 1\ndiary.add \"处决了一名德国间谍。\""},
                {"hold", "拘押审判：保全证词",
                 "我先把人关着，等情报处弄清他有没有用。线索也可能就此断了。",
                 "intel.spies_held += 1\ndiary.add \"把一名德国间谍关进了监狱。\""},
            };
            it.on_expire = "intel.spies_executed += 1\ntoast \"间谍的处置没人批：军情五处按惯例把人处决了。\"\ndiary.add \"那名间谍的处置我没有批。军情五处按惯例办了。\"";
            push_submission(it);
            --budget;
        }
    }

    // ---- 10) 人事：阁员信任或尊重见底时会递辞呈 ----
    if ((w.phase == 0 || w.phase == 2) && budget > 0) {
        for (auto& c : w.cabinet) {
            if (budget <= 0) break;
            const Person* pp = w.person(c.holder);
            if (!pp || (pp->trust > 35 && pp->respect > 35)) continue;
            std::string key = "sub_personnel_" + c.id;
            if (box_has(key)) continue;
            BoxItem it;
            it.id = key;
            it.title = pp->short_name + "的辞呈";
            it.from = pp->short_name + "（" + c.title + "）";
            it.urgent = true;
            it.due = w.day + 4;
            it.body = pp->short_name + "递了辞呈：信任 " + num(pp->trust) + "，尊重 " + num(pp->respect) +
                      "。他没写理由，只写了日期。";
            it.options = {
                {"persuade", "亲自挽留",
                 "我得同他关门谈一回。若我还指望他留任，就得听完他这几个月到底在气什么。",
                 "stat.political_capital -= 3\npeople." + pp->id + ".trust += 12\npeople." + pp->id + ".respect += 4\nstat.cabinet_unity += 2\ndiary.add \"挽留了" + pp->short_name + "。\""},
                {"accept", "签交接协议：留任主管，不再领衔议事",
                 "以书面协议限制他代内阁发言，本部门公务照办。改组容易过关，党内同僚却会把它当成降职。",
                 "stat.cabinet_unity -= 4\npeople." + pp->id + ".resentment += 10\nstat.commons -= 1\ndiary.add \"与" + pp->short_name + "签了交接协议，部门公务照办。\""},
            };
            it.on_expire = "stat.cabinet_unity -= 5\npeople." + pp->id + ".trust -= 10\npeople." + pp->id + ".resentment += 8\ntoast \"" + pp->short_name + "的辞呈没人批：他自己开了记者会。\"\ndiary.add \"" + pp->short_name + "的辞呈在红盒子里压了四天。\"";
            push_submission(it);
            --budget;
        }
    }
}

// 批示一份呈文
std::string Sim::box_option_reason(const BoxItem& box, const BoxOption& option) const {
    const auto id = submission_theater(box);
    if (id.empty()) return option.disabled ? option.disabled_reason : "";
    const auto* theater = w.war.theater(id);
    if (!theater || theater->foreign) return "该战区不能下训令";
    if (option.id == "keep") return WarSim::order_reason(w, *theater, theater->posture);
    if (option.id == "attack" && theater->posture == "attack") return "战区已经在执行攻势";
    const auto reason = WarSim::posture_reason(w, *theater, option.id == "attack" ? "attack" : "defend");
    if (!reason.empty()) return reason;
    if (option.id == "reinforce") {
        if (w.stat("political_capital") < 2) return "需要 2 点政治资本";
        const auto stock = [&](const std::string& line) {
            for (const auto& production : w.war.production)
                if (production.id == line) return production.stock;
            return 0.0;
        };
        if (stock("fighter") < 30 || w.war.fighters < 30) return "需要 30 架战斗机";
        if (stock("inf_eq") < 240) return "需要 240 套步兵装备";
    }
    return "";
}

bool is_personal_box(const BoxItem& box) {
    return box.kind == "family" || box.kind == "doctor" || box.kind == "personal" || starts_with(box.id, "sub_family") ||
           starts_with(box.id, "sub_doctor") || box.id == "sub_routine_bereaved" || box.id == "sub_routine_thanks" || box.id == "sub_routine_king";
}

bool Sim::allows_action_slip(const BoxItem& box) {
    if (box.options.empty() || is_personal_box(box) || box.id == "sub_commons" || box.id == "sub_press" || starts_with(box.id, "sub_personnel_")) return false;
    for (const char* prefix : {"sub_routine_", "sub_followup_", "sub_prod_", "sub_tech_", "sub_diplo_", "sub_orders_", "sub_theater_", "sub_offensive_"})
        if (starts_with(box.id, prefix)) return true;
    return box.id == "sub_chiefs" || box.id == "sub_spy" || box.id == "sub_divided_appeasers" || box.id == "sub_us_emergency_aid";
}

const Person* Sim::submission_correspondent(const BoxItem& box) const {
    if (box.from.empty()) return nullptr;
    for (const auto& person : w.people)
        if ((!person.short_name.empty() && starts_with(box.from, person.short_name)) || (!person.name.empty() && starts_with(box.from, person.name))) return &person;
    return nullptr;
}

void Sim::prepare_submission(BoxItem& box) const {
    const auto& id = box.id;
    const auto theater_id = submission_theater(box);
    if (!theater_id.empty()) {
        if (const auto* theater = w.war.theater(theater_id)) box.options = theater_options(box, *theater);
        for (auto& option : box.options) {
            option.disabled_reason = box_option_reason(box, option);
            option.disabled = !option.disabled_reason.empty();
            if (option.impact.empty()) option.impact = derive_impacts(option.effects);
        }
        return;
    }
    if (id == "sub_routine_bereaved" || id == "sub_routine_thanks" || id == "sub_routine_king") box.kind = "personal";
    std::erase_if(box.options, [&](const BoxOption& option) {
        const auto& key = option.id;
        return (id == "sub_press" && key == "no_comment") || (id == "sub_commons" && key == "decline") ||
               (starts_with(id, "sub_tech_") && key == "defer") || (starts_with(id, "sub_doctor") && key == "ignore") ||
               (starts_with(id, "sub_personnel_") && key == "ignore") ||
               ((id == "sub_routine_women" || id == "sub_routine_honours") && key == "hold") ||
               (id == "sub_routine_bread" && key == "hide") || (id == "sub_routine_hospital" && key == "wait") ||
               (id == "sub_routine_bereaved" && key == "later") || (id == "sub_routine_eastend" && key == "file") ||
               (id == "sub_routine_india" && key == "defer") || (id == "sub_routine_pow" && key == "officers_only") ||
               (id == "sub_routine_constituency" && key == "refuse");
    });
    auto decorate = [](BoxOption& opt, const char* tone, std::initializer_list<std::string> pros, std::initializer_list<std::string> cons) {
        opt.tone = tone; opt.pros = pros; opt.cons = cons;
    };
    for (auto& opt : box.options) {
        if (!opt.tone.empty() && !opt.pros.empty() && !opt.cons.empty()) continue;
        const auto& key = opt.id;
        if (starts_with(id, "sub_prod_")) {
            if (key == "reallocate") decorate(opt, "bold", {"贝文", "供应部"}, {"粮食部", "民用品工会"});
            else {
                opt.label = "签急单：用加班保住民线";
                opt.hint = "给现有产线补一轮班次，保住民用品工厂，但工会反对靠加班顶缺口。";
                opt.effects = "stat.political_capital -= 1\nstat.public -= 1\nwar.production_rush " + id.substr(9);
                decorate(opt, "polite", {"粮食部", "财政部"}, {"工会", "供应部"});
            }
        } else if (starts_with(id, "sub_tech_")) {
            if (key == "fund") decorate(opt, "bold", {"林德曼", "科学顾问组"}, {"伍德", "财政部"});
            else decorate(opt, "bureaucratic", {"伍德", "前线供应部"}, {"林德曼", "科学顾问组"});
        } else if (starts_with(id, "sub_diplo_")) {
            if (key == "go") decorate(opt, "bold", {"艾登", "外交部"}, {"财政部", "保守党后座"});
            else {
                opt.label = "先争取自治领联合背书";
                opt.hint = "以较慢的共同立场换谈判筹码，外相担心错过对方的窗口。";
                opt.effects = "stat.dominions += 2\nstat.political_capital -= 1\nstat.cabinet_unity += 1";
                decorate(opt, "polite", {"自治领事务部", "艾德礼"}, {"艾登", "外交部"});
            }
        } else if (id == "sub_chiefs") {
            if (key == "convene") decorate(opt, "bold", {"陆军部", "前线指挥官"}, {"财政部"});
            else decorate(opt, "bureaucratic", {"内阁秘书处"}, {"参谋长委员会"});
        } else if (id == "sub_commons" || id == "sub_press") {
            if (key == "attend" || key == "brief") decorate(opt, "bold", {"工党后座", "议会记者团"}, {"保守党党鞭", "战时审查处"});
            else decorate(opt, "polite", {"保守党党鞭", "战时审查处"}, {"工党后座", "议会记者团"});
        } else if (starts_with(id, "sub_personnel_")) {
            if (key == "persuade") decorate(opt, "polite", {"艾德礼", "内阁秘书处"}, {"保守党后座", "改组派阁员"});
            else decorate(opt, "bold", {"改组派阁员", "保守党后座"}, {"艾德礼", "内阁秘书处"});
        } else if (box.kind == "doctor" || starts_with(id, "sub_doctor")) {
            if (key == "rest") decorate(opt, "warm", {"克莱门汀", "莫兰"}, {"战时内阁秘书处"});
            else decorate(opt, "bureaucratic", {"莫兰", "战时内阁秘书处"}, {"克莱门汀"});
        } else if (id == "sub_routine_women") {
            if (key == "expand") decorate(opt, "bold", {"贝文", "工党", "女工工会"}, {"伍德", "财政部"});
            else decorate(opt, "bureaucratic", {"伍德", "军工承包商"}, {"贝文", "女工工会"});
        } else if (id == "sub_routine_bread") {
            if (key == "ration") decorate(opt, "bold", {"粮食部", "地方配给局"}, {"面包商", "保守党后座"});
            else decorate(opt, "polite", {"面包商", "工党后座"}, {"伍德", "财政部"});
        } else if (id == "sub_routine_hospital") {
            if (key == "requisition") decorate(opt, "bold", {"军医处", "陆军部"}, {"克莱门汀", "卫生部"});
            else decorate(opt, "warm", {"克莱门汀", "卫生部"}, {"伍德", "财政部"});
        } else if (id == "sub_routine_honours") {
            if (key == "as_is") decorate(opt, "bureaucratic", {"王宫", "陆军部"}, {"民防志愿队", "工党后座"});
            else decorate(opt, "bold", {"工党后座", "民防志愿队"}, {"陆军部", "王宫侍从"});
        } else if (id == "sub_routine_india") {
            if (key == "promise") decorate(opt, "polite", {"工党", "印度事务部改革派"}, {"驻印总督", "保守党后座"});
            else {
                opt.label = "签战时物资与征募协定";
                opt.hint = "先明确战时权益和军饷，以一笔拨款换稳定补员，国大党仍要政治时间表。";
                opt.effects = "stat.political_capital -= 2\nstat.manpower += 0.12\nstat.commons -= 1";
                decorate(opt, "bureaucratic", {"驻印总督", "陆军部"}, {"工党后座", "国大党"});
            }
        } else if (id == "sub_routine_pow") {
            if (key == "work") decorate(opt, "bold", {"粮食部", "农场主联合会"}, {"贝文", "工会"});
            else decorate(opt, "polite", {"贝文", "工会"}, {"粮食部", "农场主联合会"});
        } else if (id == "sub_routine_soldier") {
            if (key == "approve") decorate(opt, "bold", {"前线营长", "陆军补充兵办公室"}, {"人事司", "军医处"});
            else if (key == "commute") decorate(opt, "warm", {"军医处", "部队福利委员会"}, {"前线营长", "陆军人事司"});
            else {
                opt.label = "留任并批准兄弟轮休团聚";
                opt.hint = "保护亲属不在同一战斗序列，代价是同时签发两张休假单。";
                opt.effects = "stat.political_capital -= 1\nstat.generals += 1\nstat.public += 1";
                decorate(opt, "bureaucratic", {"人事司", "军医处"}, {"前线营长", "部队福利委员会"});
            }
        } else if (id == "sub_routine_constituency" || id == "sub_routine_eastend") {
            if (key == "fund" || key == "visit") decorate(opt, "warm", {"地方议会", "工党后座"}, {"伍德", "财政部"});
            else {
                if (id == "sub_routine_constituency" && key == "refer") {
                    opt.label = "拨军方工程班与地方合修";
                    opt.hint = "省下专项资金，代价是抽走一支可修复防空工事的工程班。";
                    opt.effects = "stat.public += 1\nwar.theater.home.readiness -= 0.04";
                }
                decorate(opt, "bureaucratic", {"伍德", "内政部"}, {"地方议会", "工党后座"});
            }
        } else if (id == "sub_spy") {
            if (key == "turn") decorate(opt, "bold", {"军情五处", "双十委员会"}, {"内政部", "军法署"});
            else decorate(opt, "bureaucratic", {"内政部", "军法署"}, {"军情五处", "双十委员会"});
        } else if (is_personal_box(box)) {
            const bool personal = key == "reply" || key == "write" || key == "go";
            if (id == "sub_routine_king" && key == "send_regards") {
                opt.label = "改为晨间短晤，保留晚间办公";
                opt.effects = "stat.crown += 1\nmind.stress += 2";
            }
            if (id == "sub_routine_thanks" && key == "no_reply") {
                opt.label = "由红十字会回信并附捐款收据";
                opt.effects = "stat.public += 1\nmind.meaning_sources.civilization += 0.01\ndiary.add \"那封孩子的信交给红十字会回了，附了捐款收据。\"";
            }
            if (id == "sub_routine_bereaved" && key == "official") {
                opt.label = "签陆军部查核函，保证可追问";
                opt.effects = "stat.political_capital -= 1\nstat.public += 2\nmind.stress += 1";
            }
            if (personal) decorate(opt, "warm", {"克莱门汀", "首相私人秘书"}, {"战时内阁秘书处"});
            else decorate(opt, "bureaucratic", {"战时内阁秘书处", "值班秘书"}, {"克莱门汀", "首相私人秘书"});
        } else {
            decorate(opt, "bureaucratic", {box.from.empty() ? "内阁秘书处" : box.from}, {"财政部"});
        }
    }
    static const std::vector<std::string> tones = {"bureaucratic", "polite", "warm", "bold", "firm"};
    static const std::vector<std::string> stakeholders = {"主管部门", "前线执行人员", "地方执行机构", "议会预算委员"};
    std::vector<std::string> used_tones;
    std::vector<std::vector<std::string>> used_pros, used_cons;
    auto distinguish = [&](std::vector<std::string>& names, std::vector<std::vector<std::string>>& used) {
        auto sorted = names;
        std::sort(sorted.begin(), sorted.end());
        for (const auto& stakeholder : stakeholders) {
            if (std::find(used.begin(), used.end(), sorted) == used.end()) break;
            if (std::find(names.begin(), names.end(), stakeholder) != names.end()) continue;
            names.push_back(stakeholder);
            sorted.push_back(stakeholder);
            std::sort(sorted.begin(), sorted.end());
        }
        used.push_back(std::move(sorted));
    };
    for (auto& option : box.options) {
        if (std::find(used_tones.begin(), used_tones.end(), option.tone) != used_tones.end()) {
            for (const auto& tone : tones)
                if (std::find(used_tones.begin(), used_tones.end(), tone) == used_tones.end()) {
                    option.tone = tone;
                    break;
                }
        }
        used_tones.push_back(option.tone);
        distinguish(option.pros, used_pros);
        distinguish(option.cons, used_cons);
        if (option.impact.empty()) option.impact = derive_impacts(option.effects);
    }
}

void Sim::migrate_submissions(const Json& save) {
    if (!save.has("policy_enacted_day")) {
        for (const auto& [id, day] : w.sub_last_day) {
            if (!one_shot(id) || w.flag("policy_done_" + id)) continue;
            const bool pending = std::any_of(w.box.begin(), w.box.end(), [&](const auto& item) { return item.id == id; });
            if (!pending) {
                w.flags["policy_closed_" + id] = true;
                w.flag_day["policy_closed_" + id] = day;
            }
        }
    }
    std::vector<std::string> seen;
    std::erase_if(w.box, [&](const auto& item) {
        if (!one_shot(item.id)) return false;
        if (w.flag("policy_done_" + item.id) || w.flag("policy_closed_" + item.id) ||
            std::find(seen.begin(), seen.end(), item.id) != seen.end()) return true;
        seen.push_back(item.id);
        return false;
    });
    for (auto& item : w.box) prepare_submission(item);
}

bool Sim::decide_box(const std::string& box_id, const std::string& option_id, const std::string& style, std::string* err) {
    const bool push = style == "push";
    const bool delegate = style == "delegate";
    for (size_t i = 0; i < w.box.size(); ++i) {
        BoxItem& b = w.box[i];
        if (b.id != box_id) continue;
        prepare_submission(b);
        if (is_personal_box(b) && style != "normal") {
            if (err) *err = "家书与医嘱只能亲自答复，不能朱笔督办或交阁员代办";
            return false;
        }
        if (!push && !delegate && style != "normal") { if (err) *err = "没有这种批示方式"; return false; }
        if (push && (!allows_action_slip(b) || w.action_slips_left < 1)) {
            if (err) *err = allows_action_slip(b) ? "今天的本日办结红签已用完" : "这份呈文不能贴本日办结红签";
            return false;
        }
        if (b.options.empty()) { if (err) *err = "这份文件不需要批示"; return false; }
        const BoxOption* pick = nullptr;
        for (auto& o : b.options)
            if (o.id == option_id) pick = &o;
        if (!pick) { if (err) *err = "没有这个批示"; return false; }
        const std::string blocked = box_option_reason(b, *pick);
        if (!blocked.empty()) { if (err) *err = blocked; return false; }
        double option_capital = 0;
        for (const auto& raw : split(pick->effects, '\n')) {
            const std::string line = trim(raw);
            if (starts_with(line, "stat.political_capital -= ")) option_capital += std::atof(line.c_str() + sizeof("stat.political_capital -= ") - 1);
        }
        if (push && w.stat("political_capital") < 1 + option_capital) {
            if (err) *err = "政治资本不足，本日办结须在原批示开支之外再付 1 点";
            return false;
        }
        if (!spend_hours(box_hours(b) - (delegate ? 1 : 0), err)) return false;
        // 办结一件呈文本身会巩固权威：批示花资本，但"把事办了"也回一点。
        // 这让勤勉的玩家资本是净流入的，而拖延（逾期）仍然是净流出。
        // （朱笔督办与交阁员代办不享受：前者已经额外放大收益，后者是别人办的。）
        const bool theater_memo = !submission_theater(b).empty();
        if (!push && !delegate && !(theater_memo && pick->id == "reinforce")) w.add_stat("political_capital", 0.8);
        Person* member = push || delegate ? submission_delegate(w, b) : nullptr;
        const Person* correspondent = submission_correspondent(b);
        const auto before = correspondent ? std::optional<Person>(*correspondent) : std::nullopt;
        const double loyalty = member ? member->trust * 0.75 + member->respect * 0.25 - member->resentment * 0.35 : 45;
        const double backing = w.stat("cabinet_unity") * 0.60 + loyalty * 0.40;
        double factor = push ? (w.mind.is_elevated() ? 1.50 : 1.40) : delegate && backing < 55 ? 0.55 : 1.0;
        if (push) {
            --w.action_slips_left;
            w.add_stat("political_capital", -1);
            if (member) member->resentment = clampd(member->resentment + 2, 0, 100);
            w.mind.day_stress += 3;
            w.mind.activation = clampd(w.mind.activation + 0.04, 0, 1);
        }
        std::string title = b.title;
        bool tech_failed = false;
        bool partial_order = false;
        for (auto& line : split(pick->effects, '\n')) {
            std::string one = trim(line);
            if (one.empty()) continue;
            if (delegate && factor < 1 && !theater_memo) {
                if (starts_with(one, "diary.add") || starts_with(one, "toast ")) continue;
                if (starts_with(one, "war.production ") && ends_with(one, " +2")) {
                    one.replace(one.size() - 2, 2, "+1");
                    partial_order = true;
                } else if (backing < 38 && (starts_with(one, "war.posture ") || starts_with(one, "war.order ") ||
                                             starts_with(one, "war.tech.start ") || starts_with(one, "diplo.go "))) {
                    partial_order = true;
                    if (starts_with(one, "war.tech.start ")) tech_failed = true;
                    continue;
                }
            }
            double effect_factor = theater_memo ? 1.0 : factor;
            if (w.mind.is_low() && is_personal_box(b) && starts_with(one, "mind.stress")) effect_factor *= 1.40;
            if (effect_factor != 1 && scale_box_effect(w, one, effect_factor)) continue;
            if (!Narrative::apply_effect(w, one)) {
                // 研究位满了：立项失败，资本退回来，方案压 30 天再提
                if (one.compare(0, 15, "war.tech.start ") == 0) tech_failed = true;
                else w.toast("这份呈文有一项批示未能落实。");
            } else {
                const auto words = split(one, ' ');
                if (words.size() >= 3 && words.front() == "war.production" && starts_with(words[2], "+")) credit_deals("production", words[1]);
                if (words.size() >= 2 && words.front() == "war.production_rush") credit_deals("production", words[1]);
                if (words.size() >= 2 && words.front() == "war.tech.start") credit_deals("research", words[1]);
            }
        }
        if (tech_failed) {
            w.add_stat("political_capital", 3);
            std::string tech = trim(pick->effects.substr(pick->effects.find("war.tech.start ") + 15));
            size_t nl = tech.find('\n');
            if (nl != std::string::npos) tech = tech.substr(0, nl);
            w.set_flag("tech_deferred_" + tech, true);
            w.toast("研究位已经满了：立项没成，方案先压三十天。");
            w.diary_add("研究位满了，有一份方案没能立项。");
        }
        if (one_shot(b.id)) {
            w.set_flag("policy_done_" + b.id);
            w.policy_enacted_day[b.id] = w.day;
            if (starts_with(b.id, "sub_routine_")) {
                const auto policy = b.id.substr(std::string("sub_routine_").size());
                const auto branch = policy == "women" ? (pick->id == "expand" ? "equal" : "unequal") : pick->id;
                w.set_flag("policy_done_" + policy);
                w.set_flag("policy_" + policy + "_" + branch);
            }
            if (b.id == "sub_routine_women") settle_deals("labour_budget");
            if (b.id == "sub_us_emergency_aid") {
                const bool full_aid = pick->id == "accept";
                std::string landing_zone = "uk_scotland";
                for (const char* cand : {"uk_north", "uk_midlands", "uk_scotland"}) {
                    const auto* reg = w.war.region(cand);
                    if (reg && reg->controller == "GBR") { landing_zone = cand; break; }
                }
                const double relief_str = full_aid ? 1.0 : 0.6;
                bool exists = false;
                for (auto& u : w.war.units) {
                    if (u.id == "home_can_relief") {
                        u.active = true; u.region = landing_zone; u.strength = std::min(1.0, u.strength + relief_str);
                        exists = true;
                    } else if (u.active && u.owner == "GBR" && u.type != "fleet" && starts_with(u.region, "uk_")) {
                        u.strength = std::min(1.0, u.strength + (full_aid ? 0.25 : 0.12));
                    }
                }
                if (!exists) {
                    Unit relief;
                    relief.id = "home_can_relief";
                    relief.name = "加拿大第1援英师";
                    relief.type = "infantry";
                    relief.owner = "GBR";
                    relief.region = landing_zone;
                    relief.strength = relief_str;
                    relief.org = 0.85;
                    relief.exp = 0.3;
                    relief.active = true;
                    w.war.units.push_back(relief);
                }
                if (auto* hd = w.war.deployed("home")) hd->divisions += full_aid ? 2 : 1;
                WarSim::refresh_fronts(w);
            }
        }
        if (before && starts_with(b.id, "sub_personnel_") && pick->id == "persuade") settle_deals("cabinet_voice", before->id);
        if (!theater_memo || pick->id != "keep")
            credit_submission(w, b, (tech_failed ? -3 : 5 * factor) + (push && !tech_failed ? (w.mind.is_elevated() ? 12.5 : 10) : 0));
        if (theater_memo) { WarSim::refresh_fronts(w); WarSim::report_battles(w); }
        std::string result = "批示「" + title + "」：" + pick->label + "。";
        if (push) {
            result += "我贴了「本日办结」红签。";
            w.diary_add(result);
        } else if (delegate) {
            result += "交给" + (member ? member->short_name : "值班阁员") + "代办，省下一小时。";
            if (tech_failed || partial_order) result += "回报上来，有些事没按原批示办成。";
            else if (factor < 1) result += "阁里有分歧，办法照办了，收效打了折。";
            else result += "按原批示办妥。";
            if (factor < 1 && member) member->resentment = clampd(member->resentment + 2, 0, 100);
            w.diary_add(result);
        }
        w.toast(result);
        w.phase_fact(b.kind == "family" ? "family" : "box", result);
        resonate(pick->tone, before ? &*before : nullptr);
        w.sub_decided++;
        w.box.erase(w.box.begin() + i);
        w.bump();
        return true;
    }
    if (err) *err = "红盒子里没有这份文件";
    return false;
}

// 每天结算：过期的呈文自己结案（后果照付），没有决策的待阅件自动阅讫
void Sim::settle_box() {
    bool changed = false;
    for (size_t i = 0; i < w.box.size();) {
        BoxItem& b = w.box[i];
        if (b.requires_decision && b.due > 0 && w.day > b.due) {
            if (one_shot(b.id)) w.set_flag("policy_closed_" + b.id);
            std::string title = b.title;
            for (auto& line : split(b.on_expire, '\n')) {
                std::string one = trim(line);
                if (one.empty()) continue;
                if (!Narrative::apply_effect(w, one)) w.toast("这份呈文逾期，有一项后续安排未能落实。");
            }
            credit_submission(w, b, -2);
            // 逾期不批的政治代价：反对派会拿"首相不决"做文章
            w.add_stat("opposition_threat", 1.0);
            w.add_stat("commons", -0.20);
            w.add_stat("press", -0.15);
            w.sub_expired++;
            w.box.erase(w.box.begin() + i);
            changed = true;
            continue;
        }
        if (!b.requires_decision && !b.read) {
            b.read = true;   // 待阅件不必手动点"已阅"：过一天就算看过
            changed = true;
        }
        ++i;
    }
    // 积压：待决件堆得太多，报界与下院都看得见
    int pending = 0;
    for (auto& b : w.box)
        if (b.requires_decision) ++pending;
    if (pending > 6) {
        double over = pending - 6;
        w.add_stat("press", -0.25 * over);
        w.add_stat("commons", -0.15 * over);
        w.add_stat("opposition_threat", 0.5 * over);
        if (w.day % 5 == 0) {
            w.toast("红盒子积压了 " + std::to_string(pending) + " 份待决件。报界在问首相为什么不批。");
            w.diary_add("红盒子积压了 " + std::to_string(pending) + " 份待决件。");
        }
    }
    if (changed) w.bump();
}

}  // namespace dh
