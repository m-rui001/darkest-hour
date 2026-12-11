// core.cpp — JSON 解析/生成、PCG32、日期、文件工具
#include "core.hpp"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace dh {

// ======================= JSON =======================
const Json* Json::find(const std::string& k) const {
    if (type != Obj) return nullptr;
    for (auto& kv : o)
        if (kv.first == k) return &kv.second;
    return nullptr;
}

const Json& Json::operator[](const std::string& k) const {
    static const Json null_json;
    const Json* f = find(k);
    return f ? *f : null_json;
}

Json& Json::operator[](const std::string& k) {
    if (type != Obj) { type = Obj; o.clear(); }
    for (auto& kv : o)
        if (kv.first == k) return kv.second;
    o.emplace_back(k, Json());
    return o.back().second;
}

static void dump_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
                else out += (char)c;  // UTF-8 原样输出
        }
    }
    out += '"';
}

static void dump_value(std::string& out, const Json& j) {
    switch (j.type) {
        case Json::Null: out += "null"; break;
        case Json::Bool: out += j.b ? "true" : "false"; break;
        case Json::Num: {
            double v = j.n;
            if (std::isfinite(v) && std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
                char buf[32]; std::snprintf(buf, sizeof buf, "%lld", (long long)std::llround(v)); out += buf;
            } else if (!std::isfinite(v)) {
                out += "0";   // NaN/Inf 不是合法 JSON：写出去会让整个快照无法解析
            } else {
                char buf[40]; std::snprintf(buf, sizeof buf, "%.4f", v);
                std::string t = buf;
                while (t.size() > 1 && t.back() == '0') t.pop_back();
                if (!t.empty() && t.back() == '.') t.pop_back();
                out += t;
            }
            break;
        }
        case Json::Str: dump_string(out, j.s); break;
        case Json::Arr: {
            out += '[';
            for (size_t i = 0; i < j.a.size(); ++i) { if (i) out += ','; dump_value(out, j.a[i]); }
            out += ']';
            break;
        }
        case Json::Obj: {
            out += '{';
            for (size_t i = 0; i < j.o.size(); ++i) {
                if (i) out += ',';
                dump_string(out, j.o[i].first);
                out += ':';
                dump_value(out, j.o[i].second);
            }
            out += '}';
            break;
        }
    }
}

std::string Json::dump() const {
    std::string out;
    out.reserve(256);
    dump_value(out, *this);
    return out;
}

namespace {

struct Parser {
    const std::string& t;
    size_t p = 0;
    std::string err;
    explicit Parser(const std::string& text) : t(text) {}

    void skip() {
        for (;;) {
            while (p < t.size() && (t[p] == ' ' || t[p] == '\t' || t[p] == '\n' || t[p] == '\r')) ++p;
            if (p + 1 < t.size() && t[p] == '/' && t[p + 1] == '/') {
                while (p < t.size() && t[p] != '\n') ++p;
                continue;
            }
            if (p + 1 < t.size() && t[p] == '/' && t[p + 1] == '*') {
                p += 2;
                while (p + 1 < t.size() && !(t[p] == '*' && t[p + 1] == '/')) ++p;
                p = std::min(t.size(), p + 2);
                continue;
            }
            break;
        }
    }
    bool fail(const std::string& m) { if (err.empty()) err = m + " @" + std::to_string(p); return false; }

    static void utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
    }
    bool hex4(unsigned& out) {
        if (p + 4 > t.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = t[p + i]; unsigned v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            else return false;
            out = out * 16 + v;
        }
        p += 4;
        return true;
    }
    bool string(std::string& out) {
        if (p >= t.size() || t[p] != '"') return fail("expected string");
        ++p;
        while (p < t.size()) {
            char c = t[p++];
            if (c == '"') return true;
            if (c == '\\') {
                if (p >= t.size()) return fail("bad escape");
                char e = t[p++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        unsigned cp;
                        if (!hex4(cp)) return fail("bad \\u");
                        if (cp >= 0xD800 && cp <= 0xDBFF && p + 1 < t.size() && t[p] == '\\' && t[p + 1] == 'u') {
                            p += 2; unsigned lo;
                            if (!hex4(lo)) return fail("bad \\u");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        }
                        utf8(out, cp);
                        break;
                    }
                    default: return fail("bad escape");
                }
            } else out += c;
        }
        return fail("unterminated string");
    }
    int depth = 0;   // 嵌套深度：恶意/损坏的输入可以靠几万层嵌套把线程栈打爆（try/catch 拦不住）
    bool value(Json& out) {
        skip();
        if (p >= t.size()) return fail("unexpected end");
        if (++depth > 64) return fail("nesting too deep");
        struct Pop { int& d; ~Pop() { --d; } } pop{depth};
        char c = t[p];
        if (c == '{') {
            ++p; out = Json::obj(); skip();
            if (p < t.size() && t[p] == '}') { ++p; return true; }
            for (;;) {
                skip();
                std::string k;
                if (!string(k)) return false;
                skip();
                if (p >= t.size() || t[p] != ':') return fail("expected :");
                ++p;
                Json v;
                if (!value(v)) return false;
                out.o.emplace_back(std::move(k), std::move(v));
                skip();
                if (p < t.size() && t[p] == ',') { ++p; skip(); if (p < t.size() && t[p] == '}') { ++p; return true; } continue; }
                if (p < t.size() && t[p] == '}') { ++p; return true; }
                return fail("expected , or }");
            }
        }
        if (c == '[') {
            ++p; out = Json::arr(); skip();
            if (p < t.size() && t[p] == ']') { ++p; return true; }
            for (;;) {
                Json v;
                if (!value(v)) return false;
                out.a.push_back(std::move(v));
                skip();
                if (p < t.size() && t[p] == ',') { ++p; skip(); if (p < t.size() && t[p] == ']') { ++p; return true; } continue; }
                if (p < t.size() && t[p] == ']') { ++p; return true; }
                return fail("expected , or ]");
            }
        }
        if (c == '"') { out = Json(); out.type = Json::Str; return string(out.s); }
        if (t.compare(p, 4, "true") == 0) { p += 4; out = Json(true); return true; }
        if (t.compare(p, 5, "false") == 0) { p += 5; out = Json(false); return true; }
        if (t.compare(p, 4, "null") == 0) { p += 4; out = Json(); return true; }
        // number
        const char* b = t.c_str() + p;
        char* e = nullptr;
        double v = std::strtod(b, &e);
        if (e == b) return fail("bad number");
        if (!std::isfinite(v)) return fail("non-finite number");   // strtod 会收下 nan/inf：存档里不该有
        p += (size_t)(e - b);
        out = Json(v);
        return true;
    }
};

}  // namespace

std::optional<Json> Json::parse(const std::string& text, std::string* err) {
    Parser ps(text);
    Json j;
    if (!ps.value(j)) { if (err) *err = ps.err; return std::nullopt; }
    ps.skip();
    if (ps.p != text.size()) { if (err) *err = "trailing characters @" + std::to_string(ps.p); return std::nullopt; }
    return j;
}

// ======================= PCG32 =======================
void Rng::seed(uint64_t s, uint64_t seq) {
    state = 0; inc = (seq << 1u) | 1u;
    next(); state += s; next();
}
uint32_t Rng::next() {
    uint64_t old = state;
    state = old * 6364136223846793005ULL + inc;
    uint32_t xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
    uint32_t rot = (uint32_t)(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((-rot) & 31));
}
double Rng::uniform() { return (next() >> 8) * (1.0 / 16777216.0); }
double Rng::normal() {
    double u1 = std::max(1e-12, uniform()), u2 = uniform();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
}
int Rng::range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (int)(uniform() * (hi - lo + 1));
}

// ======================= 日期 =======================
int to_days(int y, int m, int d) {
    // 格里高利历 → 自 1940-01-01 起的天数
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = (long long)era * 146097 + (long long)doe - 719468;  // 自 1970-01-01
    static const long long base = 0;  // 1940-01-01 的 Unix 天数 = -10958
    (void)base;
    return (int)(days - (-10958LL));
}
void from_days(int days, int& y, int& m, int& d) {
    long long z = (long long)days + (-10958LL) + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp + (mp < 10 ? 3 : -9));
    y = (int)(yy + (m <= 2));
}
std::string date_str(int days) {
    int y, m, d; from_days(days, y, m, d);
    char buf[16]; std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", y, m, d);
    return buf;
}
int parse_date(const std::string& s) {
    if (s.size() < 10 || s[4] != '-' || s[7] != '-') return -1;
    int y = std::atoi(s.substr(0, 4).c_str()), m = std::atoi(s.substr(5, 2).c_str()), d = std::atoi(s.substr(8, 2).c_str());
    if (m < 1 || m > 12 || d < 1 || d > 31) return -1;
    return to_days(y, m, d);
}
std::string weekday_zh(int days) {
    static const char* w[] = {"星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日"};
    long long unix_days = (long long)days + (-10958LL);
    int idx = (int)(((unix_days % 7) + 7 + 3) % 7);  // 1970-01-01 是星期四
    return w[idx];
}
std::string phase_name(int phase) { static const char* p[] = {"morning", "day", "evening", "night"}; return p[phase & 3]; }
std::string phase_time(int phase) { static const char* p[] = {"08:00", "13:00", "19:00", "23:30"}; return p[phase & 3]; }
std::string phase_zh(int phase) { static const char* p[] = {"晨", "昼", "暮", "夜"}; return p[phase & 3]; }

// ======================= 工具 =======================
double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double lerpd(double a, double b, double t) { return a + (b - a) * t; }
double sigmoid(double z) { return 1.0 / (1.0 + std::exp(-clampd(z, -40.0, 40.0))); }
std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur);
    return out;
}
bool starts_with(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
bool ends_with(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
std::string fmt_num(double v) {
    char buf[40]; std::snprintf(buf, sizeof buf, "%.3f", v);
    std::string t = buf;
    while (t.size() > 1 && t.back() == '0') t.pop_back();
    if (!t.empty() && t.back() == '.') t.pop_back();
    return t;
}
std::string utf8_prefix(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t n = max_bytes;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;   // 退到字符起始字节
    return s.substr(0, n);
}

std::string read_file(const std::string& path, bool* ok) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { if (ok) *ok = false; return {}; }
    std::ostringstream ss; ss << f.rdbuf();
    if (ok) *ok = true;
    return ss.str();
}
bool write_file(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}
std::vector<std::string> list_files(const std::string& dir, const std::string& ext, bool recursive) {
    std::vector<std::string> out;
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return out;
    auto accept = [&](const std::filesystem::directory_entry& e) {
        if (!e.is_regular_file()) return;
        if (!ext.empty() && !ends_with(e.path().string(), ext)) return;
        out.push_back(e.path().string());
    };
    if (recursive) {
        for (auto& e : std::filesystem::recursive_directory_iterator(dir, ec)) accept(e);
    } else {
        for (auto& e : std::filesystem::directory_iterator(dir, ec)) accept(e);
    }
    std::sort(out.begin(), out.end());
    return out;
}
std::string path_join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    char last = a.back();
    if (last == '/' || last == '\\') return a + b;
    return a + "/" + b;
}
bool file_exists(const std::string& path) { std::error_code ec; return std::filesystem::exists(path, ec); }
void make_dirs(const std::string& path) { std::error_code ec; std::filesystem::create_directories(path, ec); }

}  // namespace dh
