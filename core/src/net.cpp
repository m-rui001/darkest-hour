// net.cpp — HTTP/1.1 + SSE + API
#include "net.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define CLOSE_SOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSE_SOCK close
#endif

namespace dh {

namespace {

const char* mime_for(const std::string& p) {
    if (ends_with(p, ".html")) return "text/html; charset=utf-8";
    if (ends_with(p, ".js") || ends_with(p, ".mjs")) return "text/javascript; charset=utf-8";
    if (ends_with(p, ".css")) return "text/css; charset=utf-8";
    if (ends_with(p, ".json")) return "application/json; charset=utf-8";
    if (ends_with(p, ".jpg") || ends_with(p, ".jpeg")) return "image/jpeg";
    if (ends_with(p, ".png")) return "image/png";
    if (ends_with(p, ".svg")) return "image/svg+xml";
    if (ends_with(p, ".webp")) return "image/webp";
    if (ends_with(p, ".woff2")) return "font/woff2";
    if (ends_with(p, ".ico")) return "image/x-icon";
    if (ends_with(p, ".mp3")) return "audio/mpeg";
    if (ends_with(p, ".ogg")) return "audio/ogg";
    if (ends_with(p, ".wav")) return "audio/wav";
    if (ends_with(p, ".m4a")) return "audio/mp4";
    if (ends_with(p, ".txt") || ends_with(p, ".md")) return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

std::string url_decode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int v = std::stoi(s.substr(i + 1, 2), nullptr, 16);
            out += (char)v;
            i += 2;
        } else if (s[i] == '+') out += ' ';
        else out += s[i];
    }
    return out;
}

}  // namespace

bool Server::start(int port, const std::string& project_root, std::string* err, bool prologue) {
    root_ = project_root;
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { if (err) *err = "WSAStartup 失败"; return false; }
#endif
    port_ = port;
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);   // 客户端中途断开不能让整个游戏进程被杀
#endif
    listen_fd_ = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) { if (err) *err = "socket 失败"; return false; }
    int yes = 1;
#ifdef _WIN32
    // Windows 上 SO_REUSEADDR 允许抢占已占用端口，改用 SO_EXCLUSIVEADDRUSE 才能真正检测冲突
    setsockopt(listen_fd_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&yes, sizeof yes);
#else
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)port);
    if (bind(listen_fd_, (sockaddr*)&addr, sizeof addr) != 0) { CLOSE_SOCK(listen_fd_); listen_fd_ = -1; if (err) *err = "端口被占用: " + std::to_string(port); return false; }
    if (listen(listen_fd_, 16) != 0) { CLOSE_SOCK(listen_fd_); listen_fd_ = -1; if (err) *err = "listen 失败"; return false; }
    std::vector<std::string> errs;
    prologue_ = prologue;
    sim_.init(root_, 19400510ULL, &errs, prologue);
    for (auto& e : errs) std::fprintf(stderr, "[content] %s\n", e.c_str());
    running_ = true;
    return true;
}

void Server::stop() {
    running_ = false;
    if (listen_fd_ >= 0) { CLOSE_SOCK(listen_fd_); listen_fd_ = -1; }
}

void Server::send_all(int fd, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = (int)send(fd, data.data() + sent, (int)(data.size() - sent), 0);
        if (n <= 0) return;
        sent += (size_t)n;
    }
}

void Server::send_response(int fd, int code, const std::string& ctype, const std::string& body, const std::string& extra) {
    const char* reason = code == 200 ? "OK" : (code == 206 ? "Partial Content" : (code == 404 ? "Not Found" : (code == 400 ? "Bad Request" : (code == 416 ? "Range Not Satisfiable" : "Error"))));
    std::string h = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\n";
    h += "Content-Type: " + ctype + "\r\n";
    h += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    h += "Cache-Control: no-store\r\n";
    // 不发 CORS 头：前端与本服务同源，跨站页面不应读写本机游戏状态
    h += extra;
    h += "Connection: close\r\n\r\n";
    send_all(fd, h + body);
}

void Server::send_json(int fd, const std::string& body, int code) { send_response(fd, code, "application/json; charset=utf-8", body); }

bool Server::serve_static(int fd, const std::string& path, const std::string& range) {
    std::string p = path;
    if (p.find("..") != std::string::npos) { send_response(fd, 404, "text/plain", "not found"); return true; }
    std::string file;
    if (p == "/" || p.empty()) file = path_join(root_, "frontend/dist/index.html");
    else if (starts_with(p, "/assets/")) file = path_join(root_, "assets/" + p.substr(8));
    else file = path_join(root_, "frontend/dist" + p);
    bool ok = false;
    std::string data = read_file(file, &ok);
    if (!ok) {
        // SPA 回退
        data = read_file(path_join(root_, "frontend/dist/index.html"), &ok);
        if (!ok) { send_response(fd, 404, "text/plain; charset=utf-8", "前端尚未构建：请先在 frontend/ 执行 npm run build"); return true; }
        send_response(fd, 200, "text/html; charset=utf-8", data);
        return true;
    }
    // Range 请求（音频循环与拖动）：单段 bytes=A-B / bytes=A- / bytes=-N；多段回全量；无法解析回 416
    if (range.size() > 6 && range.compare(0, 6, "bytes=") == 0) {
        std::string spec = range.substr(6);
        if (spec.find(',') == std::string::npos) {
            const long long sz = (long long)data.size();
            size_t dash = spec.find('-');
            bool okr = dash != std::string::npos;
            long long a = 0, b = sz - 1;
            auto num = [](const std::string& t, long long* out) {
                if (t.empty()) return false;
                char* end = nullptr;
                long long v = std::strtoll(t.c_str(), &end, 10);
                if (!end || *end != '\0') return false;
                *out = v;
                return true;
            };
            if (okr) {
                std::string sa = spec.substr(0, dash), sb = spec.substr(dash + 1);
                if (sa.empty()) {            // 后缀区间：最后 N 字节
                    long long n = 0;
                    okr = num(sb, &n) && n > 0;
                    if (okr) { a = std::max(0LL, sz - n); b = sz - 1; }
                } else {
                    okr = num(sa, &a) && (sb.empty() || num(sb, &b));
                    if (okr && sb.empty()) b = sz - 1;
                }
            }
            if (okr && a >= 0) {
                if (b >= sz) b = sz - 1;
                if (a <= b && a < sz) {
                    std::string part = data.substr((size_t)a, (size_t)(b - a + 1));
                    std::string extra = "Accept-Ranges: bytes\r\nContent-Range: bytes " + std::to_string(a) + "-" + std::to_string(b) + "/" + std::to_string(data.size()) + "\r\n";
                    send_response(fd, 206, mime_for(file), part, extra);
                    return true;
                }
            }
            send_response(fd, 416, "text/plain", "range not satisfiable", "Content-Range: bytes */" + std::to_string(data.size()) + "\r\n");
            return true;
        }
    }
    std::string extra = "Accept-Ranges: bytes\r\n";
    // 音频明确 inline，避免浏览器把它当下载
    if (ends_with(file, ".mp3") || ends_with(file, ".ogg") || ends_with(file, ".wav") || ends_with(file, ".m4a"))
        extra += "Content-Disposition: inline\r\n";
    send_response(fd, 200, mime_for(file), data, extra);
    return true;
}

void Server::sse_loop(int fd) {
    std::string h = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n";
    send_all(fd, h);
    uint64_t last = 0;
    int idle = 0;
    while (running_) {
        uint64_t rev = last_rev_.load();
        if (rev != last) {
            std::string ev = "event: rev\ndata: " + std::to_string(rev) + "\n\n";
            if (send(fd, ev.data(), (int)ev.size(), 0) <= 0) return;
            last = rev;
            idle = 0;
        } else if (++idle >= 40) {
            if (send(fd, ": ping\n\n", 8, 0) <= 0) return;
            idle = 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
    }
}

std::string Server::api_cmd(const std::string& body) {
    try {
        return api_cmd_impl(body);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[net] 指令处理失败: %s\n", e.what());
        return "{\"ok\":false,\"error\":\"server error\"}";
    } catch (...) {
        std::fprintf(stderr, "[net] 指令处理失败: 未知异常\n");
        return "{\"ok\":false,\"error\":\"server error\"}";
    }
}

std::string Server::api_cmd_impl(const std::string& body) {
    std::string perr;
    auto j = Json::parse(body, &perr);
    if (!j) {
        Json r = Json::obj();
        r["ok"] = false; r["error"] = "JSON 解析失败: " + perr;
        return r.dump();
    }
    std::string cmd = (*j)["cmd"].str();
    std::string err;
    std::string toast;
    uint64_t rev = 0;
    bool ok = true;
    {
        std::lock_guard<std::mutex> lk(mu_);
        Sim& s = sim_;
        World& w = s.w;
        if (cmd == "advance") ok = s.advance(&err);
        else if (cmd == "next") ok = s.scene_next();
        else if (cmd == "pause") w.paused = true;
        else if (cmd == "resume") w.paused = false;
        else if (cmd == "speed") w.speed = std::max(1, std::min(3, (*j)["value"].i(1)));
        else if (cmd == "choose") ok = s.scene_choose((*j)["option"].str(), &err);
        else if (cmd == "skip_scene") ok = s.scene_skip();
        else if (cmd == "open_box") ok = s.open_box((*j)["box"].str(), &err);
        else if (cmd == "person_action") ok = s.person_action((*j)["person"].str(), (*j)["action"].str(), &err);
        else if (cmd == "pet_interact") ok = s.pet_interact((*j)["pet"].str(), &err);
        else if (cmd == "cabinet_action") ok = s.cabinet_action((*j)["id"].str(), &err);
        else if (cmd == "mark_read") s.mark_read((*j)["box"].str());
        else if (cmd == "set_schedule") {
            std::vector<ScheduleBlock> blocks;
            if ((*j).has("blocks"))
                for (auto& b : (*j)["blocks"].items()) {
                    ScheduleBlock x;
                    x.start = b["start"].i(); x.end = b["end"].i(); x.activity = b["activity"].str();
                    // 小时必须在 0..23：越界值会让"补睡眠缺口"的取模算错，作息表整个乱掉
                    if (x.activity.empty()) continue;
                    if (x.start < 0 || x.start > 23 || x.end < 0 || x.end > 23) { ok = false; err = "作息时间必须在 0–23 点之间"; break; }
                    blocks.push_back(x);
                }
            if (ok) s.set_schedule(blocks);
        }
        else if (cmd == "set_posture") ok = s.set_posture((*j)["theater"].str(), (*j)["posture"].str(), &err);
        else if (cmd == "battle_intervene")
            ok = s.battle_intervene((*j)["battle_id"].str(), (*j)["theater_id"].str(), (*j)["action"].str(), &err);
        else if (cmd == "propose") ok = s.propose((*j)["kind"].str(), (*j)["payload"].str(), (*j).has("extra") ? (*j)["extra"].i(0) : 0, &err);
        else if (cmd == "decide_box") ok = s.decide_box((*j)["box"].str(), (*j)["option"].str(), (*j)["action_slip"].boolean() ? "push" : (*j)["style"].str("normal"), &err);
        else if (cmd == "use_action_slip") ok = s.use_action_slip((*j)["target_kind"].str(), (*j)["target_id"].str(), &err);
        else if (cmd == "redeploy") ok = s.redeploy((*j)["asset"].str(), (*j)["from_theater"].str(), (*j)["to_theater"].str(), (*j)["amount"].i(), &err);
        else if (cmd == "cabinet_deal") ok = s.cabinet_deal((*j)["person"].str(), (*j)["promise"].str(), &err);
        else if (cmd == "launch_gambit") ok = s.launch_gambit((*j)["id"].str(), &err);
        else if (cmd == "pm_speech") ok = s.pm_speech((*j)["tone"].str(), &err);
        else if (cmd == "pm_inspect") ok = s.pm_inspect((*j)["target"].str(), &err);
        else if (cmd == "spy_op") ok = s.spy_op((*j)["op"].str(), &err);
        else if (cmd == "cancel_proposal") ok = s.cancel_proposal((*j)["id"].str(), &err);
        else if (cmd == "intel_decide") ok = s.intel_decide((*j)["id"].str(), (*j)["action"].str(), &err);
        else if (cmd == "intel_ultra") ok = s.intel_set_ultra((*j)["on"].boolean(), &err);
        else if (cmd == "intel_fund") ok = s.intel_fund((*j)["target"].str(), &err);
        else if (cmd == "intel_spy") ok = s.intel_spy((*j)["action"].str(), &err);
        else if (cmd == "campaign") ok = s.campaign_action((*j)["kind"].str(), &err);
        else if (cmd == "proposal_preview") {
            Json pv = s.proposal_preview((*j)["kind"].str(), (*j)["payload"].str(), (*j).has("extra") ? (*j)["extra"].i(0) : 0);
            return pv.dump();
        }
        else if (cmd == "start_focus") ok = s.start_focus((*j)["id"].str(), &err);
        else if (cmd == "diplo") ok = s.diplo_action((*j)["id"].str(), &err);
        else if (cmd == "set_production") ok = WarSim::set_production(w, (*j)["line"].str(), (*j)["factories"].i());
        else if (cmd == "start_research") ok = WarSim::start_research(w, (*j)["tech"].str());
        else if (cmd == "set_med") {
            // 剂量只有 0/1/2 三档：越界值直接拒绝（dose=1000 会在一次点击里把认知和肝功能打到下限）
            const std::string drug = (*j)["drug"].str();
            const int dose = (*j)["dose"].i(-1);
            if (dose < 0 || dose > 2) { ok = false; err = "剂量只能是 0（停用）、1（小剂量）或 2（大剂量）"; }
            else if (drug != "barbiturate" && drug != "amphetamine") { ok = false; err = "没有这种药"; }
            else MindEngine::prescribe(w, drug, dose);
        }
        else if (cmd == "doctor") ok = s.doctor_action((*j)["action"].str(), &err);
        else if (cmd == "coping") ok = s.coping((*j)["kind"].str(), &err);
        else if (cmd == "save") ok = s.save((*j)["slot"].str("auto"), &err, *j);
        else if (cmd == "load") ok = s.load((*j)["slot"].str("auto"), &err);
        else if (cmd == "delete_save") ok = s.delete_save((*j)["slot"].str(), &err);
        else if (cmd == "rename_save") ok = s.rename_save((*j)["slot"].str(), *j, &err);
        else if (cmd == "set_config") {
            std::string k = (*j)["key"].str();
            bool v = (*j)["value"].boolean();
            if (k == "safe_mode") w.safe_mode = v;
            else if (k == "auto_daily") w.auto_daily = v;
            else if (k == "reduce_motion") w.reduce_motion = v;
            else ok = false, err = "未知配置: " + k;
        }
        else if (cmd == "restart") {
            // 玩家自己点"重新开始 / 新游戏"：正式命令，不走调试开关
            uint64_t seed = 19400510ULL + (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch()).count() % 1000000ULL;
            bool with_prologue = prologue_;
            if ((*j).has("prologue")) with_prologue = (*j)["prologue"].boolean();
            std::string diff = (*j).has("difficulty") ? (*j)["difficulty"].str("standard") : "standard";
            s.init(root_, seed, nullptr, with_prologue, diff);
        }
        else if (cmd == "debug") {
            if (!debug_) { ok = false; err = "调试命令没有启用（启动时加 --debug 或设 DH_DEBUG=1）"; }
            else {
            std::string a = (*j)["action"].str();
            if (a == "skip_1940_end") w.set_flag("skip_1940_end");
            else if (a == "jump_date") { int d = parse_date((*j)["date"].str()); if (d >= 0) { w.day = d; w.phase = 0; sim_.normalize(); } else ok = false, err = "日期无效"; }
            else if (a == "set_mind") {
                Mind& m = w.mind;
                if ((*j).has("valence")) m.valence = clampd((*j)["valence"].num(), -1, 1);
                if ((*j).has("activation")) m.activation = clampd((*j)["activation"].num(), 0, 1);
                if ((*j).has("kindling")) m.kindling = clampd((*j)["kindling"].num(), 0, 1);
                if ((*j).has("allostatic")) m.allostatic = clampd((*j)["allostatic"].num(), 0, 1);
                if ((*j).has("sleep_debt")) m.sleep_debt = (*j)["sleep_debt"].num();
                if ((*j).has("hubris")) m.hubris = clampd((*j)["hubris"].num(), 0, 1);
                if ((*j).has("insight")) m.insight = clampd((*j)["insight"].num(), 0, 1);
                if ((*j).has("force_episode")) {
                    std::string k = (*j)["force_episode"].str();
                    w.mind.ep.active = k;
                    w.mind.ep.days = 0;
                    w.mind.ep.planned = k == "mania" ? 30 : (k == "hypomania" ? 14 : 60);
                    if (k == "depression") w.mind.ep.last_dep_start = w.day; else w.mind.ep.last_mania_start = w.day;
                    w.mind.ep.onsets.push_back(w.day);
                }
                MindEngine::classify(w);
            }
            else if (a == "seed_intel") {
                // 冒烟 / 截图用：塞一份待判评估（truth 可指定），走和正常生成一样的字段
                ok = s.intel_seed((*j)["topic"].str("sealion"), (*j).has("truth") ? (*j)["truth"].boolean() : true,
                                  (*j).has("confidence") ? (*j)["confidence"].num() : 0.8, &err);
            }
            else if (a == "trigger_scene") ok = s.nar.open_scene(w, (*j)["scene"].str(), &err);
            else if (a == "grant") { w.add_stat((*j)["stat"].str(), (*j)["value"].num()); }
            else if (a == "set_flag") { w.set_flag((*j)["name"].str(), (*j).has("value") ? (*j)["value"].boolean() : true); }
            else if (a == "restart") {
                uint64_t seed = 19400510ULL + (uint64_t)std::chrono::duration_cast<std::chrono::seconds>(
                                    std::chrono::system_clock::now().time_since_epoch()).count() % 1000000ULL;
                // 重开沿用开局的序章与难度设置；调试可以显式指定（截图/冒烟脚本要跳过序章）
                bool with_prologue = prologue_;
                if ((*j).has("prologue")) with_prologue = (*j)["prologue"].boolean();
                std::string diff = (*j).has("difficulty") ? (*j)["difficulty"].str("standard") : w.difficulty;
                s.init(root_, seed, nullptr, with_prologue, diff);
            }
            else if (a == "set_ending") {
                w.ending = (*j)["ending"].str();
                s.nar.close(w);
                s.nar.open_for_phase(w);
            }
            else if (a == "reload") {
                std::vector<std::string> errs;
                s.nar.load(path_join(root_, "content"), &errs);
                err = errs.empty() ? "" : errs[0];
            }
            else ok = false, err = "未知 debug 动作: " + a;
            }   // debug_ 开关
        }
        else { ok = false; err = "未知命令: " + cmd; }
        if (ok) w.bump();
        if (ok && (cmd == "pet_interact" || cmd == "person_action" || cmd == "open_box" || cmd == "battle_intervene") && !w.toasts.empty()) toast = w.toasts.back();
        rev = w.rev;
        last_rev_.store(w.rev);
    }
    Json r = Json::obj();
    r["ok"] = ok;
    r["rev"] = static_cast<double>(rev);
    if (!toast.empty()) r["toast"] = toast;
    if (!err.empty()) r["error"] = err;
    return r.dump();
}

void Server::route(int fd, const std::string& method, const std::string& path, const std::string& body, const std::string& range, const std::string& origin) {
    // 跨站请求一律拒绝：只有本机页面能读写游戏状态。
    // 必须全等比较：子串匹配会被 http://127.0.0.1.evil.com / https://localhost.attacker.net 绕过。
    if (!origin.empty() && origin != "null") {
        const std::string a = "http://127.0.0.1:" + std::to_string(port_);
        const std::string b = "http://localhost:" + std::to_string(port_);
        if (origin != a && origin != b) {
            send_json(fd, "{\"ok\":false,\"error\":\"forbidden origin\"}", 403);
            return;
        }
    }
    if (std::getenv("DH_ACCESS_LOG")) {
        static FILE* lf = std::fopen(path_join(root_, "dh_access.log").c_str(), "a");
        if (lf) { std::fprintf(lf, "%s %s\n", method.c_str(), path.c_str()); std::fflush(lf); }
    }
    if (method == "OPTIONS") { send_response(fd, 200, "text/plain", ""); return; }
    std::string p = path;
    size_t q = p.find('?');
    if (q != std::string::npos) p = p.substr(0, q);
    p = url_decode(p);
    if (p == "/api/ping") { send_json(fd, "{\"ok\":true}"); return; }
    if (p == "/api/state") {
        std::string s;
        {
            std::lock_guard<std::mutex> lk(mu_);
            s = sim_.snapshot().dump();
            last_rev_.store(sim_.w.rev);
        }
        send_json(fd, s);
        return;
    }
    if (p == "/api/cmd" && method == "POST") { send_json(fd, api_cmd(body)); return; }
    if (p == "/api/saves" && method == "GET") {
        std::string saves;
        { std::lock_guard<std::mutex> guard(mu_); saves = sim_.list_saves().dump(); }
        send_json(fd, saves);
        return;
    }
    if (p == "/api/credits") {
        Json r = Json::obj();
        auto section = [&](const char* key, const char* file, const char* title) {
            bool ok = false;
            std::string data = read_file(path_join(root_, file), &ok);
            Json sec = Json::obj();
            sec["title"] = title;
            Json rows = Json::arr();
            if (ok) {
                size_t pos = 0;
                while (pos < data.size()) {
                    size_t nl = data.find('\n', pos);
                    std::string line = data.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
                    pos = nl == std::string::npos ? data.size() : nl + 1;
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (line.empty()) continue;
                    Json row = Json::arr();
                    size_t st = 0;
                    for (;;) {
                        size_t t = line.find('\t', st);
                        row.push(line.substr(st, t == std::string::npos ? std::string::npos : t - st));
                        if (t == std::string::npos) break;
                        st = t + 1;
                    }
                    rows.push(row);
                }
            }
            sec["rows"] = rows;
            r[key] = sec;
        };
        // Markdown 表格（fetch_treat.py 写的资产授权登记）：| id | 路径 | 来源 | 作者 | 授权 | 日期 |
        {
            bool ok = false;
            std::string data = read_file(path_join(root_, "assets/ASSETS_LICENSES.md"), &ok);
            Json sec = Json::obj();
            sec["title"] = "照片";
            Json rows = Json::arr();
            if (ok) {
                size_t pos = 0;
                while (pos < data.size()) {
                    size_t nl = data.find('\n', pos);
                    std::string line = data.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
                    pos = nl == std::string::npos ? data.size() : nl + 1;
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (line.size() < 4 || line[0] != '|') continue;
                    Json row = Json::arr();
                    size_t st = 1;
                    for (;;) {
                        size_t t = line.find('|', st);
                        std::string cell = line.substr(st, t == std::string::npos ? std::string::npos : t - st);
                        size_t b0 = cell.find_first_not_of(" 	");
                        size_t b1 = cell.find_last_not_of(" 	");
                        row.push(b0 == std::string::npos ? std::string() : cell.substr(b0, b1 - b0 + 1));
                        if (t == std::string::npos) break;
                        st = t + 1;
                    }
                    rows.push(row);
                }
            }
            // 背景图与肖像共用一张登记表：按路径列拆成两段
            Json bg_rows = Json::arr();
            Json ph_rows = Json::arr();
            for (auto& row : rows.a) {
                bool is_bg = row.a.size() > 1 && row.a[1].s.find("assets/backgrounds/") != std::string::npos;
                (is_bg ? bg_rows : ph_rows).push(row);
            }
            sec["rows"] = ph_rows;
            r["photos"] = sec;
            Json bsec = Json::obj();
            bsec["title"] = "背景";
            bsec["rows"] = bg_rows;
            r["backgrounds"] = bsec;
        }
        section("portraits", "assets/raw/portraits/LICENSES.tsv", "肖像（Wikidata 公有领域照片 + AI 合成）");
        section("illust", "assets/illust/LICENSES.tsv", "关键场景插画（AI 合成）");
        section("music", "assets/raw/music/LICENSES.tsv", "配乐");
        section("map", "assets/map/LICENSES.tsv", "地图底图（Natural Earth）");
        section("fonts", "assets/fonts/LICENSES.tsv", "字体");
        send_json(fd, r.dump());
        return;
    }
    if (p == "/api/gallery") {
        // CG 收藏：全部插画（读授权表）+ 已看过的
        Json r = Json::obj();
        Json all = Json::arr();
        bool ok = false;
        std::string data = read_file(path_join(root_, "assets/illust/LICENSES.tsv"), &ok);
        if (ok) {
            size_t pos = 0;
            bool first = true;
            while (pos < data.size()) {
                size_t nl = data.find('\n', pos);
                std::string line = data.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
                pos = nl == std::string::npos ? data.size() : nl + 1;
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                if (first) { first = false; continue; }   // 表头
                std::vector<std::string> cells;
                size_t st = 0;
                for (;;) {
                    size_t t = line.find('	', st);
                    cells.push_back(line.substr(st, t == std::string::npos ? std::string::npos : t - st));
                    if (t == std::string::npos) break;
                    st = t + 1;
                }
                if (cells[0].empty()) continue;
                Json o = Json::obj();
                o["id"] = cells[0];
                o["title"] = cells.size() > 2 && !cells[2].empty() ? cells[2] : cells[0];
                all.push(o);
            }
        }
        r["all"] = all;
        Json seen = Json::arr();
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& x : sim_.w.seen_illusts) seen.push(x);
        }
        r["seen"] = seen;
        send_json(fd, r.dump());
        return;
    }
    if (p == "/api/events") { sse_loop(fd); return; }
    if (starts_with(p, "/api/")) { send_json(fd, "{\"ok\":false,\"error\":\"unknown endpoint\"}", 404); return; }
    serve_static(fd, p, range);
}

void Server::handle_client(int fd) {
    // 整个连接处理都包在 try 里：读头阶段的 bad_alloc 逃出去会 std::terminate，把整个游戏带走
    try {
        handle_client_impl(fd);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[net] 连接处理失败: %s\n", e.what());
    } catch (...) {
        std::fprintf(stderr, "[net] 连接处理失败: 未知异常\n");
    }
    CLOSE_SOCK(fd);
}

void Server::handle_client_impl(int fd) {
    // 慢连接/半开连接要能被回收：否则几十个"只发头不发体"的连接就能把服务占满
#ifdef _WIN32
    DWORD tv = 15000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof tv);
#else
    timeval tv{15, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
    std::string buf;
    char tmp[8192];
    size_t header_end = std::string::npos;
    int content_len = 0;
    for (;;) {
        int n = (int)recv(fd, tmp, sizeof tmp, 0);
        if (n <= 0) { CLOSE_SOCK(fd); return; }
        buf.append(tmp, (size_t)n);
        header_end = buf.find("\r\n\r\n");
        if (header_end != std::string::npos) {
            std::string head = buf.substr(0, header_end);
            std::string lower = head;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            size_t cl = lower.find("content-length:");
            if (cl != std::string::npos) content_len = std::atoi(lower.c_str() + cl + 15);
            if (buf.size() >= header_end + 4 + (size_t)content_len) break;
        }
        if (buf.size() > 4 * 1024 * 1024) { CLOSE_SOCK(fd); return; }
    }
    std::string head = buf.substr(0, header_end);
    std::string body = buf.substr(header_end + 4, (size_t)content_len);
    std::string method, path;
    {
        size_t sp1 = head.find(' '), sp2 = head.find(' ', sp1 + 1);
        if (sp1 != std::string::npos && sp2 != std::string::npos) { method = head.substr(0, sp1); path = head.substr(sp1 + 1, sp2 - sp1 - 1); }
    }
    std::string range;
    {
        std::string lower = head;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        size_t rp = lower.find("range:");
        if (rp != std::string::npos) {
            size_t e = head.find("\r\n", rp);
            std::string v = head.substr(rp + 6, e == std::string::npos ? std::string::npos : e - rp - 6);
            size_t b0 = v.find_first_not_of(" \t");
            if (b0 != std::string::npos) range = v.substr(b0);
        }
    }
    std::string origin;
    {
        std::string lower = head;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
        size_t op = lower.find("origin:");
        if (op != std::string::npos) {
            size_t e = head.find("\r\n", op);
            std::string v = head.substr(op + 7, e == std::string::npos ? std::string::npos : e - op - 7);
            size_t b0 = v.find_first_not_of(" \t");
            if (b0 != std::string::npos) origin = v.substr(b0);
        }
    }
    // 任何异常（内存不足、坏请求）都只影响这一个连接，不能让整个服务退出
    try {
        route(fd, method, path, body, range, origin);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[net] %s %s 处理失败: %s\n", method.c_str(), path.c_str(), e.what());
        send_response(fd, 500, "application/json", "{\"ok\":false,\"error\":\"server error\"}");
    } catch (...) {
        std::fprintf(stderr, "[net] %s %s 处理失败: 未知异常\n", method.c_str(), path.c_str());
        send_response(fd, 500, "application/json", "{\"ok\":false,\"error\":\"server error\"}");
    }
}

void Server::run() {
    auto last = std::chrono::steady_clock::now();
    double accum = 0;
    while (running_) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(listen_fd_, &rd);
        timeval tv{0, 100000};
        int n = select(listen_fd_ + 1, &rd, nullptr, nullptr, &tv);
        if (n > 0 && FD_ISSET(listen_fd_, &rd)) {
            sockaddr_in ca{};
            socklen_t len = sizeof ca;
            int cfd = (int)accept(listen_fd_, (sockaddr*)&ca, &len);
            // 连接上限：每个连接一个线程，浏览器正常只用两三条（SSE + fetch），
            // 真被刷爆时直接拒掉，别让线程把内存吃光（曾经的 bad_alloc 就是内存耗尽时的受害者）
            if (cfd >= 0) {
                if (live_conns_.load() >= 96) { CLOSE_SOCK(cfd); }
                else {
                    live_conns_.fetch_add(1);
                    std::thread([this, cfd]() {
                        try { handle_client(cfd); } catch (...) {}
                        live_conns_.fetch_sub(1);
                    }).detach();
                }
            }
        }
        // 自动推进
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        try {
            std::lock_guard<std::mutex> lk(mu_);
            World& w = sim_.w;
            if (w.auto_daily && sim_.nar.has_scene() && sim_.nar.active().options.empty()) {
                // 自动日常：读完即关
                if (!sim_.scene_next()) sim_.nar.close(w);
                last_rev_.store(w.rev);
            } else if (!w.paused && !sim_.nar.has_scene() && w.ending.empty()) {
                accum += dt;
                double interval = 6.0 / std::max(1, w.speed);
                if (accum >= interval) {
                    accum = 0;
                    sim_.advance(nullptr);
                    last_rev_.store(w.rev);
                }
            } else accum = 0;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "[net] 自动推进失败: %s\n", e.what());
        } catch (...) {
            std::fprintf(stderr, "[net] 自动推进失败: 未知异常\n");
        }
    }
}

}  // namespace dh
