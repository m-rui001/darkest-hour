// 提案制：首相不能直接下令。
// 本文件提供"提案"的评估、提交、落地与撤销。原则：
//   推动力 = 投入的政权资本 + 首相权威（合法性 + 意志 + 意义）
//   阻力   = 事项难度 + 主管阁员对你的尊重/信任 + 其所属派系的好感 + 反对派威胁 − 合法性加成
//   推动力 ≥ 阻力 → 受理，排队 lead_days 天后落地；否则被驳回，资本只退一半。
//   同时在办的提案数受 proposal_slots 限制（内阁带宽）。
#include "sim.hpp"

#include <cmath>
#include <cstdio>

namespace dh {

bool sim_diplo_go(World& w, const std::string& id, std::string* err);   // 定义在 sim.cpp：不经钟点校验的外交执行

namespace {

struct KindSpec {
    const char* kind;
    double base_resist;   // 事项本身的难度
    int lead_days;        // 落地天数
    const char* post;     // 主管职位
};

const KindSpec KINDS[] = {
    {"production", 5.0, 10, "labour_service"},   // 转产要工人、要原料、要财政部点头
    {"research", 4.0, 5, "pps"},                  // 科研要经费与三军配合
    {"diplo", 6.0, 14, "foreign"},                // 外交要外相与驻外使馆去跑
    {"posture", 2.0, 0, "cgs"},                   // 战区训令：参谋部当天就能传下去
};

const KindSpec* spec_of(const std::string& kind) {
    for (auto& k : KINDS)
        if (kind == k.kind) return &k;
    return nullptr;
}

std::string kv_get(const std::string& payload, const std::string& key) {
    size_t pos = 0;
    while (pos < payload.size()) {
        size_t semi = payload.find(';', pos);
        std::string part = payload.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
        size_t eq = part.find('=');
        if (eq != std::string::npos && part.substr(0, eq) == key) return part.substr(eq + 1);
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return "";
}

// 主管阁员：职位 → 在任者
const CabinetPost* post_of(const World& w, const std::string& post_id) {
    for (auto& p : w.cabinet)
        if (p.id == post_id) return &p;
    return nullptr;
}

}  // namespace

double Sim::proposal_authority() const {
    // 首相权威：合法性档位 + 意志力 + 意义感。发病时权威下降。
    double a = 2.0 * w.legitimacy_tier();
    a += 2.0 * clampd(w.mind.willpower, 0, 1);
    a += 1.5 * clampd(w.mind.meaning, 0, 1);
    if (w.mind.is_elevated()) return a + 8;
    if (w.mind.ep.active == "mania" || w.mind.ep.active == "psychotic") a -= 2.0;   // 躁狂时阁员会防着你
    if (w.mind.ep.active == "depression") a -= 1.0;
    return a;
}

double Sim::proposal_resist(const std::string& kind, std::string* why, const std::string& payload) const {
    const KindSpec* s = spec_of(kind);
    if (!s) return 99.0;
    double r = s->base_resist;
    std::string reason;
    const CabinetPost* post = post_of(w, s->post);
    if (post && !post->holder.empty()) {
        const Person* p = w.person(post->holder);
        if (p) {
            double d = (50.0 - p->respect) / 50.0 * 4.0 + (50.0 - p->trust) / 50.0 * 2.0;
            r += d;
            if (d > 1.0) reason = p->short_name + "不认同你";
            auto it = w.factions.find(post->faction);
            if (it != w.factions.end()) {
                double f = (50.0 - it->second.approval) / 50.0 * 4.0;
                r += f;
                if (f > 1.0 && reason.empty()) reason = std::string("「") + post->title + "」所属派系不满";
            }
        }
    } else {
        r += 3.0;   // 职位出缺：没人替你办
        reason = "主管职位出缺";
    }
    r += clampd(w.stat("opposition_threat") / 50.0, 0, 2) * 2.0;
    r -= clampd((w.cabinet_legitimacy() - 50.0) / 50.0, -1, 1) * 3.0;
    // 自大：你不觉得阁员的反对有什么道理——阻力变小，你更敢压过去。
    // （压过去了不一定对：硬压失败的代价也更大，见 propose。）
    double hb = clampd((w.mind.hubris - 0.45) * 0.5, -0.1, 0.3);
    r *= 1.0 - hb;
    for (const auto& deal : w.cabinet_deals) {
        if (deal.broken || w.day < deal.opened || w.day >= deal.opened + 10) continue;
        r -= 12;
        reason = "阁员按私下承诺支持提案";
        break;
    }
    if (why) *why = reason;
    return std::max(0.0, r);
}

int Sim::proposal_cost(const std::string& kind, const std::string& payload) const {
    if (kind == "production") {
        // 转产越多越贵：动 1 座工厂 1 点，超过 6 座每座 2 点
        std::string line = kv_get(payload, "line");
        int want = std::atoi(kv_get(payload, "factories").c_str());
        for (auto& p : w.war.production)
            if (p.id == line) {
                int moved = std::abs(want - p.factories);
                return 1 + (moved > 6 ? (moved - 6) * 2 : 0);
            }
        return 1;
    }
    if (kind == "research") return 3;
    if (kind == "diplo") return 2;   // 外交行动本身还要花资本（见 diplo_action）
    if (kind == "posture") return 1;
    return 2;
}

std::string Sim::proposal_title(const std::string& kind, const std::string& payload) const {
    if (kind == "production") {
        std::string line = kv_get(payload, "line");
        int want = std::atoi(kv_get(payload, "factories").c_str());
        for (auto& p : w.war.production)
            if (p.id == line) return p.name + "：" + std::to_string(p.factories) + " → " + std::to_string(want) + " 座工厂";
        return "调整生产线";
    }
    if (kind == "research") {
        std::string id = kv_get(payload, "tech");
        for (auto& t : w.war.techs)
            if (t.id == id) return "立项：" + t.name;
        return "科研立项";
    }
    if (kind == "diplo") {
        std::string id = kv_get(payload, "action");
        for (auto& x : w.cabinet_actions) (void)x;
        return "外交行动：" + id;
    }
    if (kind == "posture") {
        std::string th = kv_get(payload, "theater");
        for (auto& t : w.war.theaters)
            if (t.id == th) return t.name + "：改下「" + kv_get(payload, "posture") + "」训令";
        return "战区训令";
    }
    return kind;
}

Json Sim::proposal_preview(const std::string& kind, const std::string& payload, int extra) const {
    Json o = Json::obj();
    o["rev"] = static_cast<double>(w.rev);
    const KindSpec* s = spec_of(kind);
    if (!s) { o["ok"] = false; o["error"] = "未知提案类型"; return o; }
    int base = proposal_cost(kind, payload);
    int cost = base + std::max(0, extra);
    std::string why;
    double resist = proposal_resist(kind, &why, payload);
    double push = cost + proposal_authority();
    o["ok"] = true;
    o["kind"] = kind;
    o["title"] = proposal_title(kind, payload);
    o["cost"] = cost;
    o["base_cost"] = base;
    o["push"] = std::round(push * 10) / 10;
    o["resist"] = std::round(resist * 10) / 10;
    o["authority"] = std::round(proposal_authority() * 10) / 10;
    o["lead_days"] = s->lead_days;
    o["accepted"] = push >= resist;
    o["why"] = why;
    int in_flight = 0;
    for (auto& p : w.proposals) if (p.due > w.day) ++in_flight;
    o["slots"] = w.proposal_slots;
    o["in_flight"] = in_flight;
    o["queue_full"] = in_flight >= w.proposal_slots;
    o["can_afford"] = w.stat("political_capital") >= cost;
    const CabinetPost* post = post_of(w, s->post);
    o["sponsor_name"] = "";
    if (post) {
        o["sponsor_post"] = post->title;
        const Person* pp = w.person(post->holder);
        o["sponsor"] = pp ? pp->short_name : "";
        o["sponsor_name"] = pp ? pp->short_name : post->title;
    }
    return o;
}

bool Sim::propose(const std::string& kind, const std::string& payload, int extra, std::string* err) {
    const KindSpec* s = spec_of(kind);
    if (!s) { if (err) *err = "未知提案类型"; return false; }
    // 载荷校验：现在就查，别等落地时才发现做不到
    if (kind == "production") {
        std::string line = kv_get(payload, "line");
        int want = std::atoi(kv_get(payload, "factories").c_str());
        ProdLine* target = nullptr;
        int others = 0;
        for (auto& p : w.war.production) {
            if (p.id == line) target = &p;
            else others += p.factories;
        }
        if (!target) { if (err) *err = "没有这条生产线"; return false; }
        if (want < 0) { if (err) *err = "工厂数不能为负"; return false; }
        if (want == target->factories) { if (err) *err = "工厂数没有变化"; return false; }
        if (others + want > w.war.factories_total) {
            if (err) *err = "没有那么多工厂：全英国只有 " + std::to_string(w.war.factories_total) + " 座，其余生产线占着 " + std::to_string(others) + " 座";
            return false;
        }
    } else if (kind == "research") {
        std::string id = kv_get(payload, "tech");
        const Tech* t = nullptr;
        for (auto& x : w.war.techs) if (x.id == id) t = &x;
        if (!t) { if (err) *err = "没有这个科研项目"; return false; }
        if (t->done) { if (err) *err = "已经研究完了"; return false; }
        if (t->active) { if (err) *err = "已经在研究"; return false; }
        if (w.day < t->retry_day) { if (err) *err = "这项课题刚失败过，" + std::to_string(t->retry_day - w.day) + " 天后才能再提"; return false; }
        int act = 0;
        for (auto& x : w.war.techs) if (x.active) ++act;
        for (auto& p : w.proposals)
            if (p.kind == "research" && p.due > w.day) ++act;
        if (act >= w.war.research_slots) { if (err) *err = "研究位已满（" + std::to_string(w.war.research_slots) + " 个）"; return false; }
    } else if (kind == "posture") {
        std::string th = kv_get(payload, "theater");
        const std::string po = WarSim::canonical_posture(kv_get(payload, "posture"));
        const Theater* t = nullptr;
        for (auto& x : w.war.theaters) if (x.id == th) t = &x;
        if (!t) { if (err) *err = "没有这个战区"; return false; }
        const auto reason = WarSim::order_reason(w, *t, po);
        if (!reason.empty()) { if (err) *err = reason; return false; }
        if (t->posture == po && w.day - t->last_order_day < 14) {
            if (err) *err = "现有训令仍在执行期内";
            return false;
        }
    }

    int cost = proposal_cost(kind, payload) + std::max(0, extra);
    if (w.stat("political_capital") < cost) { if (err) *err = "政权资本不够（需要 " + std::to_string(cost) + " 点）"; return false; }
    int in_flight = 0;
    for (auto& p : w.proposals) if (p.due > w.day) ++in_flight;
    if (in_flight >= w.proposal_slots) {
        if (err) *err = "内阁已经压着 " + std::to_string(in_flight) + " 件事了，先撤掉一件或等它落地";
        return false;
    }
    if (!spend_hours(1, err)) return false;

    std::string why;
    double resist = proposal_resist(kind, &why, payload);
    double push = cost + proposal_authority();
    w.add_stat("political_capital", -cost);

    Proposal p;
    p.id = "p" + std::to_string(++w.proposal_seq);
    p.kind = kind;
    p.payload = payload;
    p.title = proposal_title(kind, payload);
    p.cost = cost;
    p.push = push;
    p.resist = resist;
    p.created = w.day;
    w.last_proposal_day = w.day;
    p.due = w.day + s->lead_days;
    const CabinetPost* post = post_of(w, s->post);
    if (post) {
        p.sponsor = post->holder;
        const Person* pp = w.person(post->holder);
        p.sponsor_name = pp ? pp->short_name : "";
    }

    if (push < resist) {
        // 被驳回：资本只退一半，理由写清楚是谁挡的
        w.add_stat("political_capital", cost / 2.0);
        p.due = w.day;   // 立即结案
        p.note = why.empty() ? std::string("阻力太大（") + fmt_num(push) + " / " + fmt_num(resist) + "）" : why + "（推动力 " + fmt_num(push) + "，阻力 " + fmt_num(resist) + "）";
        w.toast("提案被驳回：" + p.title + "。" + p.note);
        w.diary_add("提案被驳回：" + p.title + "。" + p.note);
        w.proposals.push_back(p);
        trim_proposals();
        w.bump();
        return false;
    }
    p.note = "已受理，" + std::to_string(s->lead_days) + " 天后落地";
    w.proposals.push_back(p);
    w.toast("提案受理：" + p.title + (s->lead_days > 0 ? "（" + std::to_string(s->lead_days) + " 天后落地）" : ""));
    if (s->lead_days == 0) apply_proposal(p);
    trim_proposals();
    w.bump();
    return true;
}

bool Sim::cancel_proposal(const std::string& id, std::string* err) {
    for (size_t i = 0; i < w.proposals.size(); ++i) {
        if (w.proposals[i].id != id) continue;
        if (w.proposals[i].due <= w.day) { if (err) *err = "这件事已经结案了"; return false; }
        w.toast("撤回提案：" + w.proposals[i].title + "（投入的 " + std::to_string(w.proposals[i].cost) + " 点资本不退）");
        w.proposals.erase(w.proposals.begin() + i);
        w.bump();
        return true;
    }
    if (err) *err = "找不到这件提案";
    return false;
}

void Sim::apply_proposal(Proposal& p) {
    std::string err;
    if (p.kind == "production") {
        std::string line = kv_get(p.payload, "line");
        int want = std::atoi(kv_get(p.payload, "factories").c_str());
        p.note = WarSim::set_production(w, line, want) ? "已转产" : "生产线已不可用";
    } else if (p.kind == "research") {
        p.note = WarSim::start_research(w, kv_get(p.payload, "tech")) ? "已立项" : "项目已不可立项";
    } else if (p.kind == "diplo") {
        // 提案落地走外相的渠道，不受首相直接发起时的钟点限制
        bool ok = sim_diplo_go(w, kv_get(p.payload, "action"), &err);
        p.note = ok ? "已执行" : ("未能执行：" + err);
    } else if (p.kind == "posture") {
        p.note = WarSim::set_posture(w, kv_get(p.payload, "theater"), kv_get(p.payload, "posture"), &err) ? "已下达" : err;
    }
    if (p.note == "已转产") credit_deals("production", kv_get(p.payload, "line"));
    if (p.note == "已立项") credit_deals("research", kv_get(p.payload, "tech"));
    w.toast("提案落地：" + p.title + "。" + p.note);
    w.phase_fact("politics", "提案落地：" + p.title + "。" + p.note);
    w.diary_add("提案落地：" + p.title + "。");
}

void Sim::tick_proposals() {
    bool any = false;
    for (auto& p : w.proposals) {
        if (p.due <= w.day && starts_with(p.note, "已受理")) { apply_proposal(p); any = true; }
    }
    if (any) trim_proposals();
}

void Sim::trim_proposals() {
    // 只保留最近的 12 条结案记录（给玩家看结果），在办的永远保留
    if (w.proposals.size() <= 12) return;
    size_t drop = w.proposals.size() - 12;
    std::vector<Proposal> keep;
    for (auto& p : w.proposals) {
        if (drop > 0 && p.due <= w.day) { --drop; continue; }
        keep.push_back(p);
    }
    w.proposals.swap(keep);
}

}  // namespace dh
