// narrative.cpp — .scn 解析、表达式求值、场景引擎
#include "narrative.hpp"

#include "mind.hpp"
#include "war.hpp"

#include <cctype>
#include <cstring>

namespace dh {

// 安全模式下隐藏的成瘾性用药选项（剧本里的 @option id）。
// 只藏"吃下去"的那几个：拒绝服药、停药这类选项必须留着，
// 否则安全模式下整场戏一个选项都没有，玩家只能跳过。
bool is_substance_option(const std::string& id) {
    static const char* ids[] = {"take_red", "take_stimulant", "take_pills", "add_red", "ask_for_stimulant"};
    for (auto x : ids)
        if (id == x) return true;
    return false;
}
namespace {

const char* kPageMark = "\x01PAGE";

// ---------------- 词法 ----------------
struct Tok {
    enum T { End, Num, Str, Id, Op } t = End;
    double n = 0;
    std::string s;
};

struct Lexer {
    std::string src;
    size_t p = 0;
    std::vector<Tok> toks;
    std::string err;

    explicit Lexer(const std::string& s) : src(s) { run(); }

    void run() {
        while (p < src.size()) {
            char c = src[p];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { ++p; continue; }
            if (std::isdigit((unsigned char)c) || (c == '.' && p + 1 < src.size() && std::isdigit((unsigned char)src[p + 1]))) {
                size_t b = p;
                while (p < src.size() && (std::isdigit((unsigned char)src[p]) || src[p] == '.')) ++p;
                Tok t; t.t = Tok::Num; t.n = std::atof(src.substr(b, p - b).c_str());
                toks.push_back(t);
                continue;
            }
            if (c == '"' || c == '\'') {
                char q = c; ++p;
                std::string v;
                while (p < src.size() && src[p] != q) {
                    if (src[p] == '\\' && p + 1 < src.size()) { ++p; v += src[p]; }
                    else v += src[p];
                    ++p;
                }
                if (p >= src.size()) { err = "unterminated string"; return; }
                ++p;
                Tok t; t.t = Tok::Str; t.s = v;
                toks.push_back(t);
                continue;
            }
            if (std::isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 0x80) {
                size_t b = p;
                while (p < src.size()) {
                    unsigned char u = (unsigned char)src[p];
                    if (std::isalnum(u) || u == '_' || u == '.' || u >= 0x80) ++p;
                    else break;
                }
                Tok t; t.t = Tok::Id; t.s = src.substr(b, p - b);
                toks.push_back(t);
                continue;
            }
            // 运算符
            static const char* ops2[] = {"&&", "||", "==", "!=", ">=", "<="};
            bool matched = false;
            for (auto o : ops2)
                if (p + 1 < src.size() && src[p] == o[0] && src[p + 1] == o[1]) {
                    Tok t; t.t = Tok::Op; t.s = o; toks.push_back(t); p += 2; matched = true; break;
                }
            if (matched) continue;
            if (std::strchr("+-*/()<>!=", c)) {
                Tok t; t.t = Tok::Op; t.s = std::string(1, c); toks.push_back(t); ++p; continue;
            }
            err = std::string("unexpected char: ") + c;
            return;
        }
        Tok e; e.t = Tok::End; toks.push_back(e);
    }
};

struct Val {
    enum T { N, S, B } t = N;
    double n = 0;
    std::string s;
    bool b = false;
    bool truthy() const { return t == B ? b : (t == N ? n != 0 : !s.empty()); }
};

struct Parser {
    const World& w;
    std::vector<Tok>& toks;
    size_t i = 0;
    std::string err;
    Parser(const World& ww, std::vector<Tok>& t) : w(ww), toks(t) {}

    const Tok& cur() { return toks[i]; }
    bool is_op(const char* o) { return toks[i].t == Tok::Op && toks[i].s == o; }
    bool eat(const char* o) { if (is_op(o)) { ++i; return true; } return false; }

    Val parse_or() {
        Val l = parse_and();
        while (eat("||")) { Val r = parse_and(); Val v; v.t = Val::B; v.b = l.truthy() || r.truthy(); l = v; }
        return l;
    }
    Val parse_and() {
        Val l = parse_not();
        while (eat("&&")) { Val r = parse_not(); Val v; v.t = Val::B; v.b = l.truthy() && r.truthy(); l = v; }
        return l;
    }
    Val parse_not() {
        if (eat("!")) { Val r = parse_not(); Val v; v.t = Val::B; v.b = !r.truthy(); return v; }
        return parse_cmp();
    }
    Val parse_cmp() {
        Val l = parse_add();
        for (;;) {
            std::string op;
            if (is_op("==")) op = "=="; else if (is_op("!=")) op = "!="; else if (is_op(">=")) op = ">=";
            else if (is_op("<=")) op = "<="; else if (is_op(">")) op = ">"; else if (is_op("<")) op = "<";
            else break;
            ++i;
            Val r = parse_add();
            Val v; v.t = Val::B;
            if (l.t == Val::S || r.t == Val::S) {
                std::string a = l.t == Val::S ? l.s : fmt_num(l.n);
                std::string b = r.t == Val::S ? r.s : fmt_num(r.n);
                if (op == "==") v.b = a == b; else if (op == "!=") v.b = a != b;
                else if (op == ">") v.b = a > b; else if (op == "<") v.b = a < b;
                else if (op == ">=") v.b = a >= b; else v.b = a <= b;
            } else {
                if (op == "==") v.b = l.n == r.n; else if (op == "!=") v.b = l.n != r.n;
                else if (op == ">") v.b = l.n > r.n; else if (op == "<") v.b = l.n < r.n;
                else if (op == ">=") v.b = l.n >= r.n; else v.b = l.n <= r.n;
            }
            l = v;
        }
        return l;
    }
    Val parse_add() {
        Val l = parse_mul();
        for (;;) {
            if (eat("+")) { Val r = parse_mul(); if (l.t == Val::S || r.t == Val::S) { Val v; v.t = Val::S; v.s = (l.t == Val::S ? l.s : fmt_num(l.n)) + (r.t == Val::S ? r.s : fmt_num(r.n)); l = v; } else l.n += r.n; }
            else if (eat("-")) { Val r = parse_mul(); l.n -= r.n; }
            else break;
        }
        return l;
    }
    Val parse_mul() {
        Val l = parse_unary();
        for (;;) {
            if (eat("*")) { Val r = parse_unary(); l.n *= r.n; }
            else if (eat("/")) { Val r = parse_unary(); l.n = r.n == 0 ? 0 : l.n / r.n; }
            else break;
        }
        return l;
    }
    Val parse_unary() {
        if (eat("-")) { Val r = parse_unary(); r.n = -r.n; return r; }
        return parse_primary();
    }
    Val parse_primary() {
        const Tok& t = cur();
        if (t.t == Tok::Num) { Val v; v.t = Val::N; v.n = t.n; ++i; return v; }
        if (t.t == Tok::Str) { Val v; v.t = Val::S; v.s = t.s; ++i; return v; }
        if (t.t == Tok::Op && t.s == "(") {
            ++i; Val v = parse_or();
            if (!eat(")")) err = "expected )";
            return v;
        }
        if (t.t == Tok::Id) {
            std::string id = t.s; ++i;
            Val v;
            if (id == "true") { v.t = Val::B; v.b = true; return v; }
            if (id == "false") { v.t = Val::B; v.b = false; return v; }
            if (id == "date") { v.t = Val::S; v.s = date_str(w.day); return v; }
            if (id == "day") { v.t = Val::N; v.n = w.day; return v; }
            if (id == "phase") { v.t = Val::S; v.s = phase_name(w.phase); return v; }
            if (id == "episode") { v.t = Val::S; v.s = w.mind.ep.label; return v; }
            if (id == "attack") { v.t = Val::S; v.s = w.mind.ep.active; return v; }   // 发作类型：none|mania|hypomania|depression
            if (id == "mood") { v.t = Val::S; v.s = MindEngine::mood_lens(w); return v; }
            if (id == "ending") { v.t = Val::S; v.s = w.ending; return v; }
            if (starts_with(id, "flag.")) { v.t = Val::B; v.b = w.flag(id.substr(5)); return v; }
            // flagdays.<名字>：这个标记被设置后过了多少天（没设过 = -1）。分支回响用它卡"决定后 N 天"
            if (starts_with(id, "flagdays.")) {
                std::string n = id.substr(9);   // "flagdays." 是 9 个字符
                auto it = w.flag_day.find(n);
                v.t = Val::N;
                v.n = (it == w.flag_day.end() || !w.flag(n)) ? -1.0 : (double)(w.day - it->second);
                return v;
            }
            double n = 0;
            if (w.get_path(id, n)) { v.t = Val::N; v.n = n; return v; }
            std::string s;
            if (w.get_path_str(id, s)) { v.t = Val::S; v.s = s; return v; }
            if (id == "stat") { v.t = Val::N; v.n = 0; return v; }
            // 未知标识符：宽松处理为 0，但记录错误
            if (err.empty()) err = "unknown identifier: " + id;
            v.t = Val::N; v.n = 0;
            return v;
        }
        if (err.empty()) err = "unexpected token";
        if (i < toks.size() && toks[i].t != Tok::End) ++i;   // 末尾的 End 哨兵不能越过（否则后续 is_op()/cur() 越界读）
        return Val{};
    }
};

bool eval_val(const World& w, const std::string& expr, Val& out, std::string* err) {
    Lexer lx(expr);
    if (!lx.err.empty()) { if (err) *err = lx.err; return false; }
    Parser ps(w, lx.toks);
    Val v = ps.parse_or();
    if (!ps.err.empty()) { if (err) *err = ps.err; return false; }
    if (ps.cur().t != Tok::End) { if (err) *err = "trailing tokens"; return false; }
    out = v;
    return true;
}

std::string unquote(const std::string& s) {
    std::string t = trim(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) return t.substr(1, t.size() - 2);
    return t;
}

}  // namespace

bool Narrative::eval_num(const World& w, const std::string& expr, double& out, std::string* err) {
    Val v;
    if (!eval_val(w, expr, v, err)) return false;
    out = v.t == Val::N ? v.n : (v.t == Val::B ? (v.b ? 1.0 : 0.0) : std::atof(v.s.c_str()));
    return true;
}

bool Narrative::eval_bool(const World& w, const std::string& expr, bool& out, std::string* err) {
    Val v;
    if (!eval_val(w, expr, v, err)) return false;
    out = v.truthy();
    return true;
}

std::string Narrative::eval_str(const World& w, const std::string& expr) {
    Val v;
    if (!eval_val(w, expr, v, nullptr)) return "";
    if (v.t == Val::S) return v.s;
    if (v.t == Val::B) return v.b ? "true" : "false";
    return fmt_num(v.n);
}

bool Narrative::apply_effect(World& w, const std::string& line, std::string* err) {
    std::string s = trim(line);
    if (s.empty() || s[0] == '#') return true;
    // 动作
    auto args = [&](const char* kw, std::string& rest) {
        size_t n = std::strlen(kw);
        if (s.compare(0, n, kw) != 0) return false;
        rest = trim(s.substr(n));
        return true;
    };
    std::string rest;
    if (args("diary.add", rest)) { w.diary_add(unquote(rest)); return true; }
    if (args("diary.pick", rest)) { w.diary_pick(unquote(rest)); return true; }
    if (args("toast", rest)) { w.toast(unquote(rest)); return true; }
    if (args("scene.open", rest)) { w.set_flag("open_scene_" + unquote(rest)); return true; }
    if (args("unlock", rest)) { w.set_flag("unlocked_" + unquote(rest)); return true; }
    if (args("ending", rest)) { w.ending = unquote(rest); return true; }
    if (args("jump", rest)) {
        int d = parse_date(unquote(rest));
        if (d == -1) { if (err) *err = "jump: 日期无效 " + rest; return false; }
        // 跳跃前若正在发作，按发作结束结算（敏化累加）
        if (w.mind.ep.active != "none") {
            w.mind.kindling = clampd(w.mind.kindling + 0.015 + 0.0008 * w.mind.ep.days, 0, 1);
            w.mind.ep.active = "none";
            w.mind.ep.recovery_days = 0;
            w.mind.ep.days = 0;
        }
        // 跨年跳跃后重新分类：否则 label 会停在跳跃前的躁狂/抑郁上，
        // 发作相关场景与治疗可用性全部对不上（直到下一次 end_day 才恢复）
        w.mind.ep.mania_streak = w.mind.ep.hypo_streak = w.mind.ep.dep_streak = 0;
        w.mind.ep.mixed_streak = w.mind.ep.psych_streak = 0;
        MindEngine::classify(w);
        w.day = d;
        w.phase = 0;
        return true;
    }
    if (args("box.add", rest)) { w.set_flag("box_" + unquote(rest)); return true; }
    // ---- 呈文专用效果 ----
    // war.production <线 id> <+N|-N|=>N  ：按提案转产（受工厂总数限制，带转产损耗）
    if (args("war.production", rest)) {
        auto parts = split(rest, ' ');
        if (parts.size() < 2) { if (err) *err = "war.production 需要：<线 id> <+N|-N|=N>"; return false; }
        ProdLine* target = nullptr;
        for (auto& p : w.war.production) if (p.id == parts[0]) target = &p;
        if (!target) { if (err) *err = "没有这条生产线: " + parts[0]; return false; }
        int want = target->factories;
        const std::string& v = parts[1];
        if (!v.empty() && (v[0] == '+' || v[0] == '-')) want += std::atoi(v.c_str());
        else want = std::atoi(v.c_str());
        return WarSim::set_production(w, parts[0], want);
    }
    if (args("war.stock", rest)) {
        const auto parts = split(rest, ' ');
        if (parts.size() != 2) return false;
        const double delta = std::atof(parts[1].c_str());
        for (auto& line : w.war.production) if (line.id == parts[0]) {
            if (line.stock + delta < 0 || (line.id == "fighter" && w.war.fighters + delta < 0)) return false;
            line.stock += delta;
            if (line.id == "fighter") w.war.fighters += delta;
            return true;
        }
        return false;
    }
    if (args("war.production_rush", rest)) {
        for (auto& line : w.war.production) if (line.id == rest && line.factories > 0) {
            line.tended_day = w.day;
            WarSim::credit_output(w, line, std::max(1.0, line.output * line.efficiency * w.war.raw_eff), true);
            return true;
        }
        return false;
    }
    // war.order <战区 id>：重申现有训令（战区的训令计时清零）
    if (starts_with(s, "war.order ") && args("war.order", rest)) return WarSim::reaffirm_order(w, rest, err);
    // war.posture <战区 id> <姿态>：直接下训令（红盒子里的呈文已经算首相拍过板）
    if (args("war.posture", rest)) {
        auto parts = split(rest, ' ');
        if (parts.size() < 2) { if (err) *err = "war.posture 需要：<战区 id> <姿态>"; return false; }
        if (!WarSim::set_posture(w, parts[0], parts[1], err)) return false;
        return true;
    }
    // war.order_ack：告诉参谋部"按现有训令"——只让首长们暂时不再追问。
    // 各战区的训令计时不清零：口头的交代不是训令，部队还在等一道真正的命令。
    if (args("war.order_ack", rest)) {
        w.war.last_order_day = w.day;
        return true;
    }
    // war.tech.start <科技 id>
    if (args("war.tech.start", rest)) {
        if (!WarSim::start_research(w, trim(rest))) { if (err) *err = "无法立项: " + rest; return false; }
        return true;
    }
    // diplo.go <行动 id>：走外交渠道（成败看对方态度）
    if (args("diplo.go", rest)) {
        extern bool sim_diplo_go(World & w, const std::string & id, std::string * err);
        std::string e2;
        if (!sim_diplo_go(w, trim(rest), &e2)) { if (err) *err = e2; return false; }
        return true;
    }
    // ---- 衰减修正（借鉴 Vic3）：modifier.add <stat> <数值> <天数> [来源]；modifier.clear <stat> [来源] ----
    // 取下一个以空格分隔的词（允许连续空格），p 前进到词尾
    auto nextTok = [&](size_t& p) -> std::string {
        while (p < rest.size() && rest[p] == ' ') p++;
        size_t e = rest.find(' ', p);
        std::string t = rest.substr(p, e == std::string::npos ? std::string::npos : e - p);
        p = (e == std::string::npos) ? rest.size() : e;
        return t;
    };
    if (args("modifier.add", rest)) {
        size_t p = 0;
        std::string key = nextTok(p), val = nextTok(p), days = nextTok(p);
        if (key.empty() || val.empty() || days.empty()) { if (err) *err = "modifier.add 需要：<stat> <数值> <天数> [来源]"; return false; }
        std::string src = unquote(trim(rest.substr(p)));
        w.add_modifier(key, std::atof(val.c_str()), std::atoi(days.c_str()), src);
        return true;
    }
    if (args("modifier.clear", rest)) {
        size_t p = 0;
        std::string key = nextTok(p);
        if (key.empty()) { if (err) *err = "modifier.clear 需要：<stat> [来源]"; return false; }
        w.clear_modifier(key, unquote(trim(rest.substr(p))));
        return true;
    }
    // ---- 内阁与派系（借鉴 Vic3）----
    // cabinet.appoint <职位 id> <人物 id>；cabinet.dismiss <职位 id>
    if (args("cabinet.appoint", rest)) {
        auto parts = split(rest, ' ');
        if (parts.size() < 2) { if (err) *err = "cabinet.appoint 需要两个参数"; return false; }
        for (auto& p : w.cabinet)
            if (p.id == parts[0]) { p.holder = parts[1]; return true; }
        if (err) *err = "没有这个职位: " + parts[0];
        return false;
    }
    if (args("cabinet.dismiss", rest)) {
        std::string id = trim(rest);
        for (auto& p : w.cabinet)
            if (p.id == id) { p.holder.clear(); return true; }
        if (err) *err = "没有这个职位: " + id;
        return false;
    }
    // faction.<id>.approve <来源 key> <数值> <周数>
    if (starts_with(s, "faction.")) {
        auto parts = split(s, ' ');
        if (parts.size() >= 3) {
            auto ids = split(parts[0], '.');
            if (ids.size() == 3 && ids[2] == "approve") {
                w.faction_approve(ids[1], parts[1], std::atof(parts[2].c_str()), parts.size() >= 4 ? std::atoi(parts[3].c_str()) : 0);
                return true;
            }
        }
        if (err) *err = "faction 效果格式: faction.<id>.approve <key> <数值> [周数]";
        return false;
    }

    // 赋值
    size_t eq = std::string::npos;
    int mode = 0;  // 0 =, 1 +=, 2 -=
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '=' && (i == 0 || (s[i - 1] != '!' && s[i - 1] != '<' && s[i - 1] != '>'))) { eq = i; break; }
        if (s[i] == '+' && i + 1 < s.size() && s[i + 1] == '=') { eq = i; mode = 1; break; }
        if (s[i] == '-' && i + 1 < s.size() && s[i + 1] == '=') { eq = i; mode = 2; break; }
    }
    if (eq == std::string::npos) { if (err) *err = "bad effect: " + s; return false; }
    std::string lhs = trim(s.substr(0, eq));
    std::string rhs = trim(s.substr(eq + (mode ? 2 : 1)));
    if (lhs.empty() || rhs.empty()) { if (err) *err = "bad effect: " + s; return false; }

    if (starts_with(lhs, "flag.")) {
        bool b = false;
        if (!eval_bool(w, rhs, b, err)) return false;
        w.set_flag(lhs.substr(5), b);
        return true;
    }
    Val v;
    if (!eval_val(w, rhs, v, err)) return false;
    if (v.t == Val::S) {
        if (w.set_path_str(lhs, v.s)) return true;
        if (err) *err = "unknown string path: " + lhs;
        return false;
    }
    double n = v.t == Val::N ? v.n : (v.t == Val::B ? (v.b ? 1.0 : 0.0) : 0.0);
    if (!w.set_path(lhs, n, mode)) { if (err) *err = "unknown path: " + lhs; return false; }
    return true;
}

// ---------------- 条件文本块 ----------------
void filter_conditional_lines(const World& w, const std::vector<std::string>& in, std::vector<std::string>& out) {
    struct Frame { bool parent; bool cur; bool taken; };
    std::vector<Frame> st;
    auto on = [&]() { bool v = true; for (auto& f : st) v = v && f.cur; return v; };
    for (const std::string& raw : in) {
        std::string s = trim(raw);
        if (starts_with(s, "{mood:")) {
            std::string m = s.substr(6, s.find('}') - 6);
            bool v = MindEngine::mood_lens(w) == m;
            st.push_back({on(), v, v});
            continue;
        }
        if (starts_with(s, "{flag:")) {
            std::string f = s.substr(6, s.find('}') - 6);
            bool v = w.flag(f);
            st.push_back({on(), v, v});
            continue;
        }
        if (starts_with(s, "{if ")) {
            std::string e = s.substr(4);
            if (!e.empty() && e.back() == '}') e.pop_back();
            bool v = false;
            Narrative::eval_bool(w, e, v, nullptr);
            st.push_back({on(), v, v});
            continue;
        }
        if (s == "{/mood}" || s == "{/flag}" || s == "{/if}" || s == "{endif}") {
            if (!st.empty()) st.pop_back();
            continue;
        }
        if (s == "{else}") {
            if (!st.empty()) { Frame& f = st.back(); f.cur = !f.taken && f.parent; f.taken = true; }
            continue;
        }
        if (on()) out.push_back(raw);
    }
}

// ---------------- 剧本注释剥离 ----------------
// 剧本里给历史顾问的待核实标记（# TODO-VERIFY: …）是史料备注，必须留在文件里，
// 但绝不能渲染给玩家。规则：
//   · 行首（允许前导空白）以 # 开头，且 # 后是空白 / 汉字 / 已知标记词 —— 整行跳过；
//   · 行尾出现「# + 可选空白 + 标记词」—— 从 # 起剥离到行尾（# 前不一定有空白）；
//   · 正文里合法的 # 不动（番号 "#12"、"第#3 号"）：行尾剥离只在 # 后紧跟标记词时才生效。
// 标记词大小写不敏感；标记词后面不能再接字母数字下划线（"NOTES" 不算标记）。
static bool comment_marker_at(const std::string& s, size_t pos) {
    static const char* marks[] = {"TODO-VERIFY", "TODO", "FIXME", "NOTE", "史料", "史实", "说明"};
    for (auto m : marks) {
        size_t n = std::strlen(m);
        if (pos + n > s.size()) continue;
        bool eq = true;
        for (size_t k = 0; k < n; ++k) {
            unsigned char a = (unsigned char)s[pos + k], b = (unsigned char)m[k];
            if (a == b) continue;
            if (a < 0x80 && b < 0x80 && std::tolower(a) == std::tolower(b)) continue;
            eq = false;
            break;
        }
        if (!eq) continue;
        if (pos + n == s.size()) return true;
        unsigned char c = (unsigned char)s[pos + n];
        if (std::isalnum(c) || c == '_') continue;   // "NOTEBOOK" / "TODO2" 不算标记
        return true;
    }
    return false;
}

// s 已 trim
static bool is_comment_line(const std::string& s) {
    if (s.empty() || s[0] != '#') return false;
    if (s.size() == 1) return true;
    unsigned char c = (unsigned char)s[1];
    if (c == ' ' || c == '\t' || c >= 0x80) return true;   // "# " 或 "#汉字"
    size_t p = 1;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
    return comment_marker_at(s, p);
}

static std::string strip_inline_comment(const std::string& raw) {
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '#') continue;
        size_t p = i + 1;
        while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t')) ++p;
        if (!comment_marker_at(raw, p)) continue;
        size_t e = i;
        while (e > 0 && (raw[e - 1] == ' ' || raw[e - 1] == '\t')) --e;
        return raw.substr(0, e);
    }
    return raw;
}

// ---------------- 解析 .scn ----------------
static bool parse_scn(const std::string& path, const std::string& text, SceneDef& d, std::vector<std::string>& errors) {
    auto lines = split(text, '\n');
    int section = 0;  // 0 头, 1 文本, 2 选项头, 3 效果
    SceneOptionDef* opt = nullptr;
    d.file = path;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string raw = lines[i];
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        std::string s = trim(raw);
        if (section == 1) {
            if (s == "@end") { section = 0; continue; }
            if (starts_with(s, "@option")) {
                // 作者漏写 @end：不能直接 break（那会把后面的选项与效果整片吞掉），要报错并接着解析
                errors.push_back(path + ":" + std::to_string(i + 1) + ": @text 段没有 @end 就出现了 @option（已按结束处理）");
                section = 0;
                // 不 continue：让这一行按指令继续解析
            } else {
                if (s == "@page") { d.lines.push_back(kPageMark); continue; }
                // 未识别的 @ 指令：报错并跳过，绝不能当正文渲染给玩家
                if (!s.empty() && s[0] == '@') {
                    errors.push_back(path + ":" + std::to_string(i + 1) + ": @text 段里出现未知指令（已跳过）: " + s);
                    continue;
                }
                // 给历史顾问的备注：只跳过，不改剧本文件
                if (is_comment_line(s)) continue;
                d.lines.push_back(strip_inline_comment(raw));
                continue;
            }
        }
        if (s.empty() || s[0] == '#') continue;
        if (s[0] != '@') {
            if (section == 3 && opt) opt->effects.push_back(s);
            else errors.push_back(path + ":" + std::to_string(i + 1) + ": 指令之外的内容: " + s);
            continue;
        }
        // 指令
        std::string key, val;
        size_t sp = s.find(' ');
        if (sp == std::string::npos) { key = s.substr(1); }
        else { key = s.substr(1, sp - 1); val = trim(s.substr(sp + 1)); }
        if (key == "when" && opt) { opt->when = val; opt->has_when = true; continue; }
        if (key == "scene") d.id = val;
        else if (key == "kind") d.kind = val;
        else if (key == "level") d.level = val;
        else if (key == "date") d.date = val;
        else if (key == "phase") d.phase = val;
        else if (key == "place") d.place = val;
        else if (key == "cg") d.cg = val;
        else if (key == "illust") d.illust = val;
        else if (key == "music") d.music = val;
        else if (key == "title") d.title = val;
        else if (key == "from") d.from = val;
        else if (key == "preview") d.preview = val;
        else if (key == "box") d.box_kind = val;
        else if (key == "when") d.when = val;
        else if (key == "once") { d.once = true; d.once_set = true; }
        else if (key == "once_episode") { d.once_episode = true; d.once = false; }
        else if (key == "weight") d.weight = std::atof(val.c_str());
        else if (key == "cooldown") d.cooldown = std::atoi(val.c_str());
        else if (key == "repeat") { d.repeat = std::atoi(val.c_str()); d.once_set = true; d.once = false; }
        // @loop：可以被 scene.open 反复打开（"再想想"式的分支：偏离主线的选项把玩家带回同一场戏，直到他回到主线）
        else if (key == "loop") { d.once = false; d.once_set = true; }
        else if (key == "priority") d.priority = std::atoi(val.c_str());
        else if (key == "cast") { d.cast = split(val, ' '); }
        else if (key == "brief") { d.briefs.push_back(unquote(val)); }
        else if (key == "text") { section = 1; d.line_no = (int)i + 1; }
        else if (key == "option") {
            d.options.push_back(SceneOptionDef{});
            opt = &d.options.back();
            opt->id = val;
            section = 2;
        }
        else if (key == "end") { section = 0; opt = nullptr; }
        else if (key == "label") { if (opt) opt->label = val; }
        else if (key == "hint") { if (opt) opt->hint = val; }
        else if (key == "tone") { if (opt) opt->tone = val; }
        else if (key == "locked") { if (opt) opt->lock_reason = val; }
        else if (key == "effects") { section = 3; }
        else {
            errors.push_back(path + ":" + std::to_string(i + 1) + ": 未知指令 @" + key);
        }
    }
    if (d.id.empty()) { errors.push_back(path + ": 缺少 @scene id"); return false; }
    d.is_daily = d.kind == "daily" || starts_with(d.id, "daily_");
    // 日常场景默认一生只演一次（重复弹同一段文字是机械感的头号来源）。
    // 需要反复出现的（沐浴、午睡这类纯例行）显式写 @repeat N。
    if (d.is_daily && !d.once_set) d.once = true;
    return true;
}

bool Narrative::load(const std::string& content_dir, std::vector<std::string>* errors) {
    std::vector<std::string> errs;
    scenes_.clear();
    places_.clear();
    known_flags_.clear();

    // 引擎（战役脚本）设置的 flag：content/data/engine_flags.txt，每行一个，由 tools/gen_engine_flags.py 生成
    {
        bool ok = false;
        std::string txt = read_file(path_join(content_dir, "data/engine_flags.txt"), &ok);
        if (ok) {
            size_t pos = 0;
            while (pos < txt.size()) {
                size_t nl = txt.find('\n', pos);
                std::string f = trim(txt.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
                pos = nl == std::string::npos ? txt.size() : nl + 1;
                if (!f.empty() && f[0] != '#') known_flags_.insert(f);
            }
        }
    }

    // places
    {
        bool ok = false;
        std::string txt = read_file(path_join(content_dir, "data/places.json"), &ok);
        if (ok) {
            auto j = Json::parse(txt, nullptr);
            if (j && j->find("places"))
                for (auto& pj : j->find("places")->items()) {
                    PlaceDef p;
                    p.id = pj["id"].str(); p.zh = pj["zh"].str(); p.en = pj["en"].str(); p.background = pj["background"].str(p.id);
                    places_.push_back(p);
                }
        }
    }

    std::vector<std::string> files;
    for (auto& f : list_files(path_join(content_dir, "scenes"), ".scn", true)) files.push_back(f);
    for (auto& f : list_files(path_join(content_dir, "daily"), ".scn", true)) files.push_back(f);
    std::set<std::string> ids;
    for (auto& f : files) {
        bool ok = false;
        std::string txt = read_file(f, &ok);
        if (!ok) continue;
        // 一个文件可含多个场景：以 @scene 行为界切块
        auto lines = split(txt, '\n');
        std::string block;
        int block_start = 1;
        bool block_has_scene = false;
        auto flush = [&](int end_line) {
            if (!block_has_scene) return;
            SceneDef d;
            d.file = f + ":" + std::to_string(block_start);
            if (!parse_scn(f, block, d, errs)) return;
            if (ids.count(d.id)) { errs.push_back(f + ": 场景 id 重复: " + d.id); return; }
            ids.insert(d.id);
            for (auto& o : d.options)
                for (auto& e : o.effects) {
                    std::string t = trim(e);
                    if (starts_with(t, "flag.")) {
                        size_t eq = t.find('=');
                        if (eq != std::string::npos) known_flags_.insert(trim(t.substr(5, eq - 5)));
                    }
                }
            scenes_.push_back(std::move(d));
        };
        for (size_t i = 0; i < lines.size(); ++i) {
            std::string s = trim(lines[i]);
            if (starts_with(s, "@scene ") && block_has_scene) {
                flush((int)i);
                block.clear();
                block_start = (int)i + 1;
                block_has_scene = false;
            }
            if (starts_with(s, "@scene ")) block_has_scene = true;
            block += lines[i];
            block += '\n';
        }
        flush((int)lines.size());
    }
    if (errors) *errors = errs;
    return errs.empty();
}

const SceneDef* Narrative::def(const std::string& id) const {
    for (auto& s : scenes_)
        if (s.id == id) return &s;
    return nullptr;
}

const PlaceDef* Narrative::place(const std::string& id) const {
    for (auto& p : places_)
        if (p.id == id) return &p;
    return nullptr;
}

std::string Narrative::person_display(const World& w, const std::string& name_or_id) const {
    for (auto& p : w.people)
        if (p.id == name_or_id || p.short_name == name_or_id || p.name == name_or_id) return p.short_name;
    return name_or_id;
}

// ---------------- 场景构建 ----------------
void Narrative::resolve_lines(const World& w, const std::vector<std::string>& in, std::vector<std::string>& out) const {
    std::vector<std::string> filtered;
    filter_conditional_lines(w, in, filtered);
    for (auto& raw : filtered) {
        std::string s = raw;
        // {var:path}
        size_t pos = 0;
        while ((pos = s.find("{var:", pos)) != std::string::npos) {
            size_t end = s.find('}', pos);
            if (end == std::string::npos) break;
            std::string path = s.substr(pos + 5, end - pos - 5);
            std::string rep = eval_str(w, path);
            s = s.substr(0, pos) + rep + s.substr(end + 1);
            pos += rep.size();
        }
        out.push_back(s);
    }
}

const std::vector<std::string>* Narrative::pick_brief(World& w, const SceneDef& d) {
    if (d.briefs.empty() || !w.daily_last_day.count(d.id)) return nullptr;   // 第一次触发：全文
    brief_buf_.clear();
    int n = (int)d.briefs.size();
    int last = w.daily_brief_last.count(d.id) ? w.daily_brief_last[d.id] : -1;
    int idx = (int)(w.rng.uniform() * n) % n;
    if (n > 1 && idx == last) idx = (idx + 1) % n;
    w.daily_brief_last[d.id] = idx;
    brief_buf_.push_back(d.briefs[idx]);
    return &brief_buf_;
}

void Narrative::mark_illust(World& w, const SceneDef& d) {
    if (d.illust.empty()) return;
    for (auto& x : w.seen_illusts) if (x == d.illust) return;
    w.seen_illusts.push_back(d.illust);
}

void Narrative::build_pages(const World& w, const SceneDef& d, const std::vector<std::string>* brief) {
    active_.pages.clear();
    active_.options.clear();
    active_.id = d.id;
    active_.step = 0;
    active_.can_skip = d.level == "C";   // build_pages 末尾会在"一个可选项都没有"时再放开

    std::vector<std::string> lines;
    resolve_lines(w, (brief && !brief->empty()) ? *brief : d.lines, lines);
    ScenePage page;
    auto flush = [&]() {
        // 合并：连续旁白行各自成段；空行丢弃
        if (!page.blocks.empty()) { active_.pages.push_back(page); page.blocks.clear(); }
    };
    for (auto& raw : lines) {
        if (raw == kPageMark) { flush(); continue; }
        std::string s = trim(raw);
        if (s.empty()) continue;
        if (s[0] == '@') continue;   // 兜底：未识别的 DSL 指令一律不渲染给玩家
        SceneBlock b;
        if (s[0] == '>') {
            std::string body = trim(s.substr(1));
            size_t c1 = body.find("："), c2 = body.find(":");
            size_t c = (c1 != std::string::npos && (c2 == std::string::npos || c1 < c2)) ? c1 : c2;
            if (c != std::string::npos) {
                bool wide = (c == c1);   // 全角冒号 3 字节
                std::string nm = trim(body.substr(0, c));
                b.type = "dialogue";
                b.name = nm;
                b.text = trim(body.substr(c + (wide ? 3 : 1)));
                for (auto& p : w.people)
                    if (p.short_name == nm || p.name == nm || p.id == nm) b.speaker = p.id;
                if (b.speaker.empty()) {
                    for (auto& cid : d.cast) {
                        const Person* p = w.person(cid);
                        if (p && (p->short_name == nm || p->name == nm)) b.speaker = p->id;
                    }
                }
                if (nm == "丘吉尔" || nm == "首相") b.speaker = "churchill";
            } else {
                b.type = "narration";
                b.text = body;
            }
        } else if ((unsigned char)s[0] == 0xEF && s.size() > 2 && (unsigned char)s[1] == 0xBC && (unsigned char)s[2] == 0x81) {
            b.type = "direction";
            b.text = s.substr(3);
        } else if (s.front() == '(' && s.back() == ')') {
            b.type = "direction";
            b.text = s.substr(1, s.size() - 2);
        } else {
            b.type = "narration";
            b.text = s;
        }
        page.blocks.push_back(b);
    }
    flush();
    if (active_.pages.empty()) {
        ScenePage p;
        p.blocks.push_back({"narration", "……", "", ""});
        active_.pages.push_back(p);
    }

    for (auto& o : d.options) {
        OptionView v;
        v.id = o.id; v.label = o.label; v.hint = o.hint; v.tone = o.tone; v.lock_reason = o.lock_reason;
        if (o.has_when && !o.when.empty()) {
            bool ok = false;
            if (!eval_bool(w, o.when, ok, nullptr)) ok = false;
            if (!ok) { v.locked = true; if (v.lock_reason.empty()) v.lock_reason = "当前状态无法选择"; }
        }
        if (!v.locked && !o.lock_reason.empty()) v.locked = true;
        if (w.safe_mode && is_substance_option(o.id)) { v.locked = true; if (v.lock_reason.empty()) v.lock_reason = "安全模式下不提供这项用药"; }
        active_.options.push_back(v);
    }
    // 死局保护：有选项但一个都选不了（全部被 @when 锁住），或者干脆没有选项——
    // 玩家既点不了也跳不过。放开跳过，并在界面上给出理由。
    bool any_open = false;
    for (auto& v : active_.options)
        if (!v.locked) any_open = true;
    if (!any_open) {
        active_.can_skip = true;
        active_.dead_end = true;
    } else {
        active_.dead_end = false;
    }
}

void Narrative::add_box(World& w, const SceneDef& d) {
    for (auto& b : w.box)
        if (b.scene == d.id) return;
    BoxItem it;
    it.id = "box_" + d.id;
    it.title = d.title.empty() ? d.id : d.title;
    const PlaceDef* p = place(d.place);
    it.from = d.from.empty() ? (p ? p->zh : "唐宁街十号") : d.from;
    it.date = date_str(w.day);
    it.kind = d.box_kind;
    it.urgent = d.level == "A";
    it.requires_decision = d.level != "C";
    it.scene = d.id;
    it.read = false;
    if (!d.preview.empty()) it.preview = d.preview;
    else {
        for (auto& l : d.lines) {
            std::string s = trim(l);
            if (s.empty() || s == kPageMark || s[0] == '{' || s[0] == '#') continue;
            if (s[0] == '>') s = trim(s.substr(1));
            if (s.size() > 3 && (unsigned char)s[0] == 0xEF) s = s.substr(3);
            it.preview = utf8_prefix(s, 45) + (s.size() > 45 ? "……" : "");
            break;
        }
    }
    w.box.push_back(it);
}

void Narrative::finalize(World& w, const SceneDef& d) {
    // 标记已触发
    if (d.once) w.scene_fired_day[d.id] = w.day;
    if (d.once_episode) w.scene_fired_episode[d.id] = (int)w.mind.ep.onsets.size();
    w.daily_last_day[d.id] = w.day;
    w.scene_count[d.id]++;
    for (size_t i = 0; i < w.box.size(); ++i)
        if (w.box[i].scene == d.id) { w.box.erase(w.box.begin() + i); break; }
    active_.pages.clear();
    active_.options.clear();
    active_id_.clear();
    w.bump();
}

bool Narrative::open_scene(World& w, const std::string& id, std::string* err) {
    if (has_scene()) { if (err) *err = "已有场景打开"; return false; }
    const SceneDef* d = def(id);
    if (!d) { if (err) *err = "场景不存在: " + id; return false; }
    if (w.scene_fired_day.count(d->id) && d->once) { if (err) *err = "场景已触发"; return false; }
    if (d->once_episode && w.scene_fired_episode.count(d->id) && w.scene_fired_episode[d->id] == (int)w.mind.ep.onsets.size()) { if (err) *err = "这次发作已经演过"; return false; }
    build_pages(w, *d, pick_brief(w, *d));
    mark_illust(w, *d);
    active_id_ = d->id;
    w.paused = true;
    w.bump();
    return true;
}

static bool scheduled_phase(const SceneDef& scene, const World& w) {
    if (!scene.phase.empty()) return scene.phase == phase_name(w.phase);
    if (!scene.is_daily && !scene.date.empty()) return true;
    uint32_t hash = 2166136261u;
    for (unsigned char ch : scene.id) hash = (hash ^ ch) * 16777619u;
    return ((hash + static_cast<uint32_t>(w.day)) & 3u) == static_cast<unsigned>(w.phase);
}

bool Narrative::open_for_phase(World& w) {
    if (has_scene()) return false;
    // 结局场景。结局 id 多数不带前缀（"victory" → ending_victory）；个别沿用带前缀的 id
    // （"ending_starvation"），场景 id 就是它本身——两种都要能找到戏。
    const std::string ending_key = starts_with(w.ending, "ending_") ? w.ending : "ending_" + w.ending;
    if (!w.ending.empty() && !w.scene_fired_day.count(ending_key)) {
        const SceneDef* ed = def(ending_key);
        if (ed) {
            build_pages(w, *ed);
            mark_illust(w, *ed);
            active_id_ = ed->id;
            w.scene_fired_day[ending_key] = w.day;
            w.scene_fired_day[ed->id] = w.day;
            w.paused = true;
            w.bump();
            return true;
        }
    }
    std::string today = date_str(w.day);
    const bool in_prologue = w.day < parse_date("1940-01-01");   // 序章年份：只有带日期的序章场景可触发
    std::vector<const SceneDef*> cands;
    for (auto& d : scenes_) {
        if (d.is_daily) continue;
        if (d.kind == "ending" || starts_with(d.id, "ending_")) continue;   // 结局场景只由结局分支打开
        if (d.date.empty() && in_prologue) continue;
        if (!d.date.empty() && d.date != today) continue;
        if (!scheduled_phase(d, w)) continue;
        if (w.daily_last_day.count(d.id) && w.daily_last_day.at(d.id) == w.day) continue;
        if (d.once && w.scene_fired_day.count(d.id)) continue;
        if (d.once_episode && w.scene_fired_episode.count(d.id) && w.scene_fired_episode[d.id] == (int)w.mind.ep.onsets.size()) continue;
        if (!d.when.empty()) {
            bool ok = false;
            if (!eval_bool(w, d.when, ok, nullptr) || !ok) continue;
        }
        cands.push_back(&d);
    }
    std::stable_sort(cands.begin(), cands.end(), [](const SceneDef* a, const SceneDef* b) {
        if (a->priority != b->priority) return a->priority > b->priority;
        if (a->level != b->level) return a->level < b->level;   // A < B < C
        if (a->date != b->date) return a->date < b->date;
        return a->id < b->id;
    });
    if (!cands.empty()) {
        const SceneDef* top = cands[0];
        build_pages(w, *top);
        mark_illust(w, *top);
        active_id_ = top->id;
        if (top->once_episode) w.scene_fired_episode[top->id] = (int)w.mind.ep.onsets.size();
        w.paused = true;
        for (size_t i = 1; i < cands.size() && i < 3; ++i) add_box(w, *cands[i]);
        w.bump();
        return true;
    }
    // 日常（序章年份没有日常片段）
    if (in_prologue) return false;
    std::vector<const SceneDef*> pool;
    double total = 0;
    for (auto& d : scenes_) {
        if (!d.is_daily) continue;
        if (d.kind == "ending" || starts_with(d.id, "ending_")) continue;
        if (!d.date.empty() && d.date != today) continue;
        if (!scheduled_phase(d, w)) continue;
        if (d.once_episode && w.scene_fired_episode.count(d.id) && w.scene_fired_episode[d.id] == (int)w.mind.ep.onsets.size()) continue;
        if (d.once && w.scene_fired_day.count(d.id)) continue;
        auto it = w.daily_last_day.find(d.id);
        if (it != w.daily_last_day.end() && w.day - it->second < std::max(1, d.cooldown)) continue;
        if (d.repeat > 0) {
            auto c = w.scene_count.find(d.id);
            if (c != w.scene_count.end() && c->second >= d.repeat) continue;
        }
        if (!d.when.empty()) {
            bool ok = false;
            if (!eval_bool(w, d.when, ok, nullptr) || !ok) continue;
        }
        pool.push_back(&d);
        total += std::max(0.0, d.weight);
    }
    if (pool.empty() || total <= 0) return false;
    if (w.daily_scene_day == w.day) return false;   // 每天最多一场日常
    if (!w.rng.chance(0.102)) return false;
    double r = w.rng.uniform() * total, acc = 0;
    const SceneDef* pick = pool.back();
    for (auto* d : pool) {
        acc += std::max(0.0, d->weight);
        if (r <= acc) { pick = d; break; }
    }
    build_pages(w, *pick, pick_brief(w, *pick));
    mark_illust(w, *pick);
    active_id_ = pick->id;
    if (pick->once_episode) w.scene_fired_episode[pick->id] = (int)w.mind.ep.onsets.size();
    if (pick->once) w.scene_fired_day[pick->id] = w.day;
    w.daily_last_day[pick->id] = w.day;
    w.daily_scene_day = w.day;
    w.scene_count[pick->id]++;
    w.paused = true;
    w.bump();
    return true;
}

bool Narrative::daily_eligible(World& w, const std::string& id) {
    const SceneDef* d = def(id);
    if (!d || !d->is_daily) return false;
    if (w.day < parse_date("1940-01-01")) return false;   // 序章年份没有日常片段
    if (d->kind == "ending" || starts_with(d->id, "ending_")) return false;
    const std::string today = date_str(w.day);
    if (!d->date.empty() && d->date != today) return false;
    if (!scheduled_phase(*d, w)) return false;
    if (d->once_episode && w.scene_fired_episode.count(d->id) && w.scene_fired_episode[d->id] == (int)w.mind.ep.onsets.size()) return false;
    if (d->once && w.scene_fired_day.count(d->id)) return false;
    auto it = w.daily_last_day.find(d->id);
    if (it != w.daily_last_day.end() && w.day - it->second < std::max(1, d->cooldown)) return false;
    if (d->repeat > 0) {
        auto c = w.scene_count.find(d->id);
        if (c != w.scene_count.end() && c->second >= d->repeat) return false;
    }
    if (!d->when.empty()) {
        bool ok = false;
        if (!eval_bool(w, d->when, ok, nullptr) || !ok) return false;
    }
    return true;
}

bool Narrative::next_page(World& w) {
    if (!has_scene()) return false;
    if (active_.step + 1 < (int)active_.pages.size()) { ++active_.step; w.bump(); return true; }
    return false;
}

void Narrative::skip(World& w) {
    if (!has_scene() || !active_.can_skip) return;
    const SceneDef* d = def(active_id_);
    if (!d) { close(w); return; }
    // C 级：直接结束，无效果。但"已经演过"必须留下记录：
    // 否则 @once / @repeat N 的场景跳过一次之后冷却期一过又会抽中（而且可能仍然没有可选项）。
    w.daily_last_day[d->id] = w.day;
    if (d->once) w.scene_fired_day[d->id] = w.day;
    if (d->once_episode) w.scene_fired_episode[d->id] = (int)w.mind.ep.onsets.size();
    w.scene_count[d->id]++;
    for (size_t i = 0; i < w.box.size(); ++i)
        if (w.box[i].scene == d->id) { w.box.erase(w.box.begin() + i); break; }
    active_.pages.clear(); active_.options.clear(); active_id_.clear();
    w.bump();
}

void Narrative::close(World& w) {
    active_.pages.clear();
    active_.options.clear();
    active_id_.clear();
    w.bump();
}

bool Narrative::choose(World& w, const std::string& option_id, std::string* err) {
    if (!has_scene()) { if (err) *err = "没有打开的场景"; return false; }
    const SceneDef* d = def(active_id_);
    if (!d) { close(w); return false; }
    const SceneOptionDef* o = nullptr;
    for (auto& x : d->options)
        if (x.id == option_id) o = &x;
    if (!o) { if (err) *err = "选项不存在: " + option_id; return false; }
    if (w.safe_mode && is_substance_option(option_id)) { if (err) *err = "安全模式下没有这个选项"; return false; }
    for (auto& v : active_.options)
        if (v.id == option_id && v.locked) { if (err) *err = "选项不可用：" + v.lock_reason; return false; }
    // 必须翻到最后一页才能选
    if (active_.step + 1 < (int)active_.pages.size()) { if (err) *err = "请先读完"; return false; }
    int day_before = w.day;
    for (auto& e : o->effects) {
        std::string e2;
        if (!apply_effect(w, e, &e2)) {
            w.toast("剧本错误：" + e2);
            if (err) *err = e2;
        }
    }
    if (w.day != day_before) {
        // 剧本内时间跳跃（序章）：立刻尝试打开新日期的场景
        w.purge_stale_box();   // 跳了年份：旧年份的晨报不带过来
        finalize(w, *d);
        open_for_phase(w);
        return true;
    }
    // 场景链：scene.open <id> 留下一个 open_scene_<id> 标记，这里消费掉它并当场打开下一场。
    // 下一场打不开（id 写错、这场戏只能演一次）时不能一声不响：标记清掉，给玩家一句提示。
    for (auto& f : w.flags) {
        if (!f.second) continue;
        if (starts_with(f.first, "open_scene_")) {
            std::string nid = f.first.substr(11);
            f.second = false;
            finalize(w, *d);
            std::string chain_err;
            if (open_scene(w, nid, &chain_err)) return true;
            w.toast("剧本错误：接不下去的场景 " + nid + "（" + chain_err + "）");
            break;
        }
    }
    finalize(w, *d);
    // 选项直接定了结局（比如"让贤"）：结局场景当场打开，不必等下一次推进
    if (!w.ending.empty()) open_for_phase(w);
    return true;
}

Json Narrative::scene_json(const World& w) const {
    if (!has_scene()) return Json();
    const SceneDef* d = def(active_id_);
    Json j = Json::obj();
    j["id"] = active_.id;
    j["kind"] = d ? d->kind : "decision";
    j["level"] = d ? d->level : "B";
    const PlaceDef* p = d ? place(d->place) : nullptr;
    j["title"] = d && !d->title.empty() ? d->title : ((p ? p->zh : std::string("唐宁街十号")) + " · " + phase_zh(w.phase));
    j["date"] = date_str(w.day);
    j["place"] = d ? d->place : "";
    const PlaceDef* p2 = p;
    (void)p2;
    j["place_zh"] = p ? p->zh : "";
    std::string cg = d && !d->cg.empty() ? d->cg : (p ? p->background : "");
    j["cg"] = cg;
    j["illust"] = d ? d->illust : std::string();
    j["music"] = d ? d->music : "";
    Json cast = Json::arr();
    if (d) {
        // 丘吉尔本人始终在左侧，其余人物依次在右侧
        Json c = Json::obj();
        c["id"] = "churchill"; c["name"] = "丘吉尔"; c["portrait"] = "churchill"; c["side"] = "left";
        cast.push(c);
        for (size_t i = 0; i < d->cast.size(); ++i) {
            if (d->cast[i] == "churchill") continue;
            const Person* pp = w.person(d->cast[i]);
            Json c2 = Json::obj();
            c2["id"] = d->cast[i];
            c2["name"] = pp ? pp->short_name : d->cast[i];
            c2["portrait"] = pp ? pp->portrait : d->cast[i];
            c2["side"] = "right";
            cast.push(c2);
        }
    }
    j["cast"] = cast;
    Json blocks = Json::arr();
    int idx = std::min(active_.step, (int)active_.pages.size() - 1);
    if (idx >= 0)
        for (auto& b : active_.pages[idx].blocks) {
            Json bj = Json::obj();
            bj["type"] = b.type;
            bj["text"] = b.text;
            if (!b.speaker.empty()) bj["speaker"] = b.speaker;
            if (!b.name.empty()) bj["name"] = b.name;
            blocks.push(bj);
        }
    j["blocks"] = blocks;
    Json opts = Json::arr();
    for (auto& o : active_.options) {
        Json oj = Json::obj();
        oj["id"] = o.id; oj["label"] = o.label; oj["hint"] = o.hint; oj["tone"] = o.tone;
        oj["locked"] = o.locked; oj["lock_reason"] = o.lock_reason;
        opts.push(oj);
    }
    j["options"] = opts;
    j["step"] = active_.step;
    j["steps"] = (int)active_.pages.size();
    j["can_skip"] = active_.can_skip;
    j["dead_end"] = active_.dead_end;
    return j;
}

// ---------------- Lint ----------------
std::vector<std::string> Narrative::lint(const World& w) const {
    std::vector<std::string> out;
    std::set<std::string> ids;
    for (auto& d : scenes_) {
        auto P = [&](const std::string& m) { out.push_back(d.file + " [" + d.id + "]: " + m); };
        if (d.id.empty()) { out.push_back(d.file + ": 缺少 id"); continue; }
        if (ids.count(d.id)) P("id 重复");
        ids.insert(d.id);
        bool is_ending = d.kind == "ending" || starts_with(d.id, "ending_");
        if (d.lines.empty()) P("没有 @text");
        if (d.options.empty() && d.level != "C" && !is_ending) P("没有选项");
        if (!d.date.empty() && parse_date(d.date) == -1) P("日期格式错误: " + d.date);
        if (!d.phase.empty() && d.phase != "morning" && d.phase != "day" && d.phase != "evening" && d.phase != "night") P("未知阶段: " + d.phase);
        if (!d.place.empty() && !place(d.place)) P("未知地点: " + d.place);
        for (auto& c : d.cast)
            if (!w.person(c)) P("未知人物: " + c);
        if (!d.when.empty()) {
            bool b = false; std::string e;
            if (!eval_bool(w, d.when, b, &e)) P("when 表达式错误: " + e + " / " + d.when);
        }
        int pages = 1;
        for (auto& l : d.lines)
            if (l == kPageMark) ++pages;
        if (d.level == "A" && pages < 2 && !is_ending) P("A 级场景建议至少 2 页");
        bool has_mood = false;
        for (auto& l : d.lines)
            if (l.find("{mood:") != std::string::npos) has_mood = true;
        if (d.level == "A" && !has_mood && !is_ending) P("A 级场景缺少情绪透镜变体（{mood:...}）");
        // 条件块配对
        int depth = 0;
        for (auto& l : d.lines) {
            std::string s = trim(l);
            if (starts_with(s, "{mood:") || starts_with(s, "{flag:") || starts_with(s, "{if ")) ++depth;
            if (s == "{/mood}" || s == "{/flag}" || s == "{/if}" || s == "{endif}") --depth;
        }
        if (depth != 0) P("条件文本块未配对");
        std::set<std::string> oids;
        for (auto& o : d.options) {
            if (o.id.empty()) P("选项缺少 id");
            if (oids.count(o.id)) P("选项 id 重复: " + o.id);
            oids.insert(o.id);
            if (o.label.empty()) P("选项缺少 @label: " + o.id);
            if (o.effects.empty()) P("选项缺少 @effects: " + o.id);
            if (!o.when.empty()) {
                bool b = false; std::string e;
                if (!eval_bool(w, o.when, b, &e)) P("选项 when 错误: " + e);
            }
            for (auto& e : o.effects) {
                std::string err;
                World tmp = w;
                if (!apply_effect(tmp, e, &err)) P("效果错误（" + o.id + "）: " + err + " / " + e);
                const std::string t = trim(e);
                // scene.open 的目标必须存在：这条链是"偏离主线的选项 → 再想想 → 回到主线"的骨架，写错 id 整条链就断了
                if (starts_with(t, "scene.open ")) {
                    const std::string target = unquote(trim(t.substr(11)));
                    if (!def(target)) P("scene.open 指向不存在的场景（" + o.id + "）: " + target);
                    else if (def(target)->once) P("scene.open 指向只能演一次的场景（" + o.id + "）: " + target + "（加 @loop）");
                }
            }
        }
        // 文本中引用的 flag 是否在任何地方被设置
        for (auto& l : d.lines) {
            std::string s = trim(l);
            if (starts_with(s, "{flag:")) {
                std::string f = s.substr(6, s.find('}') - 6);
                if (!known_flags_.count(f)) P("条件 flag 从未被设置: " + f);
            }
        }
        // 泄漏防护：给历史顾问的待核实标记绝不能进正文（解析时已剥离，这里是兜底拦截）
        for (auto& l : d.lines)
            if (l.find("TODO-VERIFY") != std::string::npos || l.find("FIXME") != std::string::npos || l.find("TODO:") != std::string::npos)
                P("@text 正文里出现待核实标记（会渲染给玩家）: " + l);
        for (auto& b : d.briefs)
            if (b.find("TODO-VERIFY") != std::string::npos || b.find("FIXME") != std::string::npos || b.find("TODO:") != std::string::npos)
                P("@brief 里出现待核实标记（会渲染给玩家）: " + b);
        // 泄漏防护：未识别的 {…} 标记会被原样渲染
        for (auto& l : d.lines) {
            std::string s = trim(l);
            if (s.find('{') == std::string::npos) continue;
            if (starts_with(s, "{mood:") || starts_with(s, "{flag:") || starts_with(s, "{if ") || s == "{/mood}" || s == "{/flag}" ||
                s == "{/if}" || s == "{endif}" || s == "{else}")
                continue;
            if (s.find("{var:") != std::string::npos) continue;
            P("正文里有未识别的 {…} 标记（会原样渲染）: " + l);
        }
    }
    return out;
}

}  // namespace dh
