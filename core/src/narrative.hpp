// narrative.hpp — 剧本 DSL（.scn）解析、表达式求值、事件与场景引擎
#pragma once
#include "world.hpp"

#include <set>

namespace dh {

bool is_substance_option(const std::string& id);   // 安全模式下隐藏的成瘾性用药选项

struct SceneOptionDef {
    std::string id, label, hint, tone = "normal", when, lock_reason;
    std::vector<std::string> effects;
    bool has_when = false;
};

struct SceneDef {
    std::string id, kind = "decision", level = "B", date, phase, place, cg, music;
    std::string illust;   // 关键场景的插画（CG）：有它时背景换成插画、肖像卡收起
    std::string title, from, preview, box_kind = "memo";
    std::vector<std::string> cast;
    std::string when;
    bool once = true, is_daily = false;
    bool once_set = false;       // 剧本里显式写了 @once
    bool once_episode = false;   // @once_episode：每次发作只演一次
    double weight = 10;
    int cooldown = 0, priority = 0;
    int repeat = 0;                 // @repeat N：一生最多演 N 次（默认 1）
    std::vector<std::string> lines;   // 文本行；分页符为 "\x01PAGE"
    std::vector<std::string> briefs;  // 重复触发时轮换的短版正文（@brief）
    std::vector<SceneOptionDef> options;
    std::string file;
    int line_no = 0;
};

struct SceneBlock {
    std::string type;   // narration | dialogue | direction
    std::string text, speaker, name;
};
struct ScenePage {
    std::vector<SceneBlock> blocks;
};
struct OptionView {
    std::string id, label, hint, tone, lock_reason;
    bool locked = false;
};
struct ActiveScene {
    std::string id;
    int step = 0;
    std::vector<ScenePage> pages;
    std::vector<OptionView> options;
    bool can_skip = false;
    bool dead_end = false;   // 一个可选项都没有（全部被锁）：已放开跳过，界面要说明原因
};

struct PlaceDef {
    std::string id, zh, en, background;
};

class Narrative {
public:
    bool load(const std::string& content_dir, std::vector<std::string>* errors = nullptr);
    std::vector<std::string> lint(const World& w) const;

    bool open_for_phase(World& w);                  // 为当前阶段挑一个场景
    // 这场日常场景现在是否在抽签池里（条件可满足）。抽签本身是概率事件，测试要的是这个。
    bool daily_eligible(World& w, const std::string& id);
    bool open_scene(World& w, const std::string& id, std::string* err = nullptr);
    bool next_page(World& w);
    bool choose(World& w, const std::string& option_id, std::string* err = nullptr);
    void skip(World& w);
    void close(World& w);
    bool has_scene() const { return !active_.pages.empty(); }
    const ActiveScene& active() const { return active_; }
    const SceneDef* def(const std::string& id) const;
    Json scene_json(const World& w) const;
    const std::vector<SceneDef>& scenes() const { return scenes_; }
    const std::vector<PlaceDef>& places() const { return places_; }
    const PlaceDef* place(const std::string& id) const;
    std::string person_display(const World& w, const std::string& name_or_id) const;

    // 表达式（也供 sim 使用）
    static bool eval_num(const World& w, const std::string& expr, double& out, std::string* err = nullptr);
    static bool eval_bool(const World& w, const std::string& expr, bool& out, std::string* err = nullptr);
    static std::string eval_str(const World& w, const std::string& expr);
    static bool apply_effect(World& w, const std::string& line, std::string* err = nullptr);

private:
    std::vector<SceneDef> scenes_;
    std::vector<PlaceDef> places_;
    std::set<std::string> known_flags_;
    ActiveScene active_;
    std::string active_id_;

    void resolve_lines(const World& w, const std::vector<std::string>& in, std::vector<std::string>& out) const;
    void build_pages(const World& w, const SceneDef& d, const std::vector<std::string>* brief = nullptr);
    static void mark_illust(World& w, const SceneDef& d);   // 登记看过的插画（CG 收藏）
    const std::vector<std::string>* pick_brief(World& w, const SceneDef& d);
    std::vector<std::string> brief_buf_;
    void finalize(World& w, const SceneDef& d);
    void add_box(World& w, const SceneDef& d);
};

// 文本条件块的行过滤（{mood:x} {flag:x} {if expr}）
void filter_conditional_lines(const World& w, const std::vector<std::string>& in, std::vector<std::string>& out);

}  // namespace dh
