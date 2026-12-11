// sim.hpp — 时钟、一天循环、跨日结算、存档、状态快照
#pragma once
#include "mind.hpp"
#include "narrative.hpp"
#include "war.hpp"
#include "world.hpp"

#include <array>

namespace dh {

// ---------- 时段窗口与档位词（快照、呈文正文、界面共用） ----------
// 一天四段：晨 08:00 / 昼 13:00 / 暮 19:00 / 夜 23:30。有些事只有白天才办得成，有些事只能留到晚上。
// 窗口是位掩码：1 晨、2 昼、4 暮、8 夜，15 = 随时。
constexpr int PH_MORNING = 1, PH_DAY = 2, PH_EVENING = 4, PH_NIGHT = 8, PH_ANY = 15;
int action_window(const std::string& id);                 // 查不到的行动按「随时」
std::string window_zh(int mask);                          // "晨·昼" / "随时"
std::string window_block(const World& w, const std::string& id, const std::string& label);   // 不在窗口内时给玩家的理由，否则空串
// 情报与竞选只给档位，不给精确数字：玩家看到的是「可信度 高」，不是 72%。
int confidence_band(double v);                            // 0 低 / 1 中 / 2 高
std::string confidence_word(double v);                   // 低 / 中 / 高
int leak_band(double v);                                 // 0 低 / 1 中 / 2 高 / 3 极高
int steps_of(double v);                                  // 经费档 0..5
double invite_odds(const Person& person, const std::string& id);   // 对方答应邀约的把握（0..1）

struct Sim {
    World w;
    Narrative nar;
    std::string root;
    std::string save_dir;                            // 存档目录；默认 <root>/saves，测试可用 --save-dir 另指
    std::vector<std::array<int, 5>> anchor_hist;   // 近 7 天五锚点（起床/入睡/午餐/晚餐/工作开始）

    void normalize();   // 校正与日期矛盾的状态（如残留的序章标记）

    bool init(const std::string& project_root, uint64_t seed = 19400510ULL, std::vector<std::string>* errors = nullptr, bool prologue = false, const std::string& difficulty = "standard");
    bool start_focus(const std::string& id, std::string* err = nullptr);
    std::string focus_reason(const Focus& f) const;       // 现在不能开始的原因（空串 = 可以）
    bool diplo_action(const std::string& id, std::string* err = nullptr);
    std::string diplo_reason(const std::string& id) const;   // 直接发起这项外交行动现在不能做的原因（空串 = 可以）
    std::string cabinet_action_reason(const CabinetActionDef& a) const;
    void tick_focus();

    // 玩家动作
    bool advance(std::string* err = nullptr);
    bool scene_next();
    bool scene_choose(const std::string& option, std::string* err = nullptr);
    bool scene_skip();
    bool open_box(const std::string& box_id, std::string* err = nullptr);
    bool set_posture(const std::string& theater, const std::string& posture, std::string* err = nullptr);
    bool battle_intervene(const std::string& battle, const std::string& theater, const std::string& action, std::string* err = nullptr);
    bool person_action(const std::string& person, const std::string& action, std::string* err = nullptr);
    bool pet_interact(const std::string& pet, std::string* err = nullptr);
    bool doctor_action(const std::string& action, std::string* err = nullptr);
    bool coping(const std::string& kind, std::string* err = nullptr);
    bool cabinet_action(const std::string& id, std::string* err = nullptr);   // 阁员行动（EU5 式）
    void set_schedule(const std::vector<ScheduleBlock>& blocks);
    void mark_read(const std::string& box_id);

    // 提案制（首相不能直接下令）：评估、提交、撤销、落地
    double proposal_authority() const;
    double proposal_resist(const std::string& kind, std::string* why = nullptr, const std::string& payload = "") const;
    int proposal_cost(const std::string& kind, const std::string& payload) const;
    std::string proposal_title(const std::string& kind, const std::string& payload) const;
    Json proposal_preview(const std::string& kind, const std::string& payload, int extra = 0) const;
    bool propose(const std::string& kind, const std::string& payload, int extra, std::string* err = nullptr);
    bool cancel_proposal(const std::string& id, std::string* err = nullptr);
    void apply_proposal(Proposal& p);
    void tick_proposals();
    void trim_proposals();

    // 呈文（红盒子里由局势生成的那一类）
    bool box_has(const std::string& key) const;
    void push_submission(BoxItem& it);
    void deliver_submissions();
    bool decide_box(const std::string& box_id, const std::string& option_id, const std::string& style, std::string* err = nullptr);
    bool decide_box(const std::string& box_id, const std::string& option_id, std::string* err = nullptr) {
        return decide_box(box_id, option_id, "normal", err);
    }
    std::string box_option_reason(const BoxItem& box, const BoxOption& option) const;
    void settle_box();
    static bool allows_action_slip(const BoxItem& box);
    void prepare_submission(BoxItem& box) const;
    const Person* submission_correspondent(const BoxItem& box) const;
    void migrate_submissions(const Json& save);
    bool use_action_slip(const std::string& kind, const std::string& id, std::string* err);
    bool redeploy(const std::string& asset, const std::string& from, const std::string& to, int amount, std::string* err);
    bool cabinet_deal(const std::string& person, const std::string& promise, std::string* err);
    void settle_deals(const std::string& fulfilled = {}, const std::string& person = {});
    void credit_deals(const std::string& kind, const std::string& payload);
    bool launch_gambit(const std::string& id, std::string* err);
    Json gambits_snapshot() const;
    Json deals_snapshot() const;
    Json bulletin_snapshot() const;
    Json directive_snapshot() const;
    std::string churchill_feel(const Person& person) const;
    std::string mood_fit(const std::string& tone, const Person* person = nullptr) const;
    std::string mood_fit_note(const std::string& tone, const Person* person = nullptr) const;
    void resonate(const std::string& tone, const Person* person);

    // 情报（首相不知道什么是真的）
    void intel_init();
    void intel_daily();
    void change_ultra_leak(double amount);
    bool intel_decide(const std::string& id, const std::string& action, std::string* err = nullptr);
    bool intel_set_ultra(bool on, std::string* err = nullptr);
    bool intel_fund(const std::string& target, std::string* err = nullptr);
    bool intel_spy(const std::string& action, std::string* err = nullptr);
    std::string intel_action_reason(const std::string& key) const;   // verify / act / doubt / fund / spy / ultra 现在不能做的原因
    bool intel_seed(const std::string& topic, bool truth, double confidence, std::string* err = nullptr);   // 调试：塞一份待判评估
    void intel_mark(const std::string& effect, bool good, const std::string& topic);   // 情报的余波落在哪个战区
    int intel_selfcheck(std::vector<std::string>* bad = nullptr);   // 逐行试跑所有情报后果，返回失败条数
    bool pm_speech(const std::string& tone, std::string* err = nullptr);
    bool pm_inspect(const std::string& target, std::string* err = nullptr);
    bool spy_op(const std::string& op, std::string* err = nullptr);
    // 1945 竞选：玩家可以花时间与资本去竞选（首相也是候选人）
    bool campaign_active() const;
    std::string campaign_reason(const std::string& kind) const;   // 现在不能做的原因（空串 = 可以）
    double campaign_target() const;                    // 按执政记录算出的"应当拿到"的竞选资本
    void campaign_daily();
    bool campaign_action(const std::string& kind, std::string* err = nullptr);

    void hubris_daily();          // 自大：顺境养傲慢
    double hubris_bias() const;   // 自大对判断的扭曲（抬高你看到的情报可信度）

    // 时间预算：这一段能办公的小时数由作息决定
    int phase_work_hours(int phase) const;
    bool spend_hours(int h, std::string* err = nullptr, bool governing = true);   // governing=false：休整与治病不算办公
    static int box_hours(const BoxItem& b);

    // 内部
    void start_day();
    void end_day();
    DayInputs build_day_inputs();
    double compute_regularity(const std::array<int, 5>& anchors) const;
    void step_people();
    void step_politics();
    void tick_idle();             // 怠政：压着待决件不办，资本与声望逐日流失
    int actionable_submissions() const;   // 红盒子里此刻能批的呈文数（剧本场景与私人件不算）
    void push_diary();
    void check_endings();
    void push_reports();

    Json snapshot() const;
    bool save(const std::string& slot, std::string* err = nullptr, const Json& metadata = {}) const;
    bool load(const std::string& slot, std::string* err = nullptr);
    bool delete_save(const std::string& slot, std::string* err = nullptr) const;
    bool rename_save(const std::string& slot, const Json& metadata, std::string* err = nullptr) const;
    Json list_saves() const;
    Json to_json() const;
    bool from_json(const Json& j, std::string* err = nullptr);
};

}  // namespace dh
