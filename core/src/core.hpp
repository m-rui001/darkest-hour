// core.hpp — 基础层：JSON、PCG32 随机、日期、字符串工具。零第三方依赖。
#pragma once
#include <cstdint>
#include <cmath>
#include <string>
#include <vector>
#include <utility>
#include <optional>
#include <algorithm>

namespace dh {

// ======================= JSON =======================
struct Json;
using JsonArray = std::vector<Json>;
using JsonObject = std::vector<std::pair<std::string, Json>>;

struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    JsonArray a;
    JsonObject o;

    Json() = default;
    Json(bool v) : type(Bool), b(v) {}
    Json(int v) : type(Num), n(v) {}
    Json(long long v) : type(Num), n((double)v) {}
    Json(unsigned long long v) : type(Num), n((double)v) {}
    Json(double v) : type(Num), n(v) {}
    Json(const char* v) : type(Str), s(v) {}
    Json(std::string v) : type(Str), s(std::move(v)) {}

    static Json arr() { Json j; j.type = Arr; return j; }
    static Json obj() { Json j; j.type = Obj; return j; }

    Json& operator[](const std::string& k);
    const Json& operator[](const std::string& k) const;   // 未找到返回 null
    const Json* find(const std::string& k) const;
    bool has(const std::string& k) const { return find(k) != nullptr; }
    void push(Json v) { if (type != Arr) { type = Arr; a.clear(); } a.push_back(std::move(v)); }

    double num(double def = 0) const { return type == Num ? n : def; }
    // 超出 int 范围的值先夹住：直接 lround 后转 int 是 UB（前端传 1e30 就能触发）
    int i(int def = 0) const {
        if (type != Num) return def;
        if (!(n == n)) return def;   // NaN
        if (n > 2147483647.0) return 2147483647;
        if (n < -2147483648.0) return -2147483647 - 1;
        return (int)std::lround(n);
    }
    bool boolean(bool def = false) const { return type == Bool ? b : def; }
    std::string str(const std::string& def = "") const { return type == Str ? s : def; }
    const JsonArray& items() const { return a; }

    std::string dump() const;
    // 允许 // 与 /* */ 注释和尾逗号（内容数据文件用）
    static std::optional<Json> parse(const std::string& text, std::string* err = nullptr);
};

// ======================= 随机（PCG32，确定性） =======================
struct Rng {
    uint64_t state = 0x853c49e6748fea9bULL;
    uint64_t inc = 0xda3e39cb94b95bdbULL;
    void seed(uint64_t s, uint64_t seq = 0xda3e39cb94b95bdbULL);
    uint32_t next();
    double uniform();                       // [0,1)
    double normal();                        // 均值 0 方差 1
    int range(int lo, int hi);              // [lo,hi]
    bool chance(double p) { return uniform() < p; }
    template <class T> const T& pick(const std::vector<T>& v) { return v[range(0, (int)v.size() - 1)]; }
};

// ======================= 日期 =======================
// 内部天数：1940-01-01 = 0（格里高利历）
int to_days(int y, int m, int d);
void from_days(int days, int& y, int& m, int& d);
std::string date_str(int days);             // "1940-05-10"
int parse_date(const std::string& s);       // "YYYY-MM-DD" → 天数；失败返回 -1
std::string weekday_zh(int days);
std::string phase_name(int phase);          // morning/day/evening/night
std::string phase_time(int phase);          // "08:00" ...
std::string phase_zh(int phase);

// ======================= 工具 =======================
double clampd(double v, double lo, double hi);
double lerpd(double a, double b, double t);
double sigmoid(double z);
std::string trim(const std::string& s);
std::vector<std::string> split(const std::string& s, char sep);
bool starts_with(const std::string& s, const std::string& p);
bool ends_with(const std::string& s, const std::string& p);
std::string fmt_num(double v);              // 最多 3 位小数，去掉尾 0
std::string utf8_prefix(const std::string& s, size_t max_bytes);   // 按字节截断但不切断 UTF-8 字符
std::string read_file(const std::string& path, bool* ok = nullptr);
bool write_file(const std::string& path, const std::string& data);
std::vector<std::string> list_files(const std::string& dir, const std::string& ext, bool recursive);
std::string path_join(const std::string& a, const std::string& b);
bool file_exists(const std::string& path);
void make_dirs(const std::string& path);

}  // namespace dh
