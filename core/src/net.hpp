// net.hpp — 极简 HTTP/1.1 服务器（线程 per 连接）+ SSE + 命令分发
#pragma once
#include "sim.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace dh {

class Server {
public:
    bool start(int port, const std::string& project_root, std::string* err, bool prologue = true);
    /** 调试命令（改数值 / 跳日期 / 强制结局……）默认关闭：只有测试与截图脚本需要。 */
    void set_debug(bool on) { debug_ = on; }
    bool debug() const { return debug_; }
    void run();     // 阻塞：自动推进 + 接受连接
    void stop();
    Sim& sim() { return sim_; }

private:
    Sim sim_;
    int listen_fd_ = -1;
    int port_ = 0;
    std::string root_;
    bool prologue_ = true;   // 开局带不带序章（荒野岁月）：重开时要沿用，不能第二局就丢了
    bool debug_ = false;     // 调试命令开关（--debug / DH_DEBUG=1）
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> last_rev_{0};
    std::atomic<int> live_conns_{0};   // 当前在处理的连接数（防止连接风暴把线程堆爆）
    std::mutex mu_;

    void handle_client(int fd);
    void handle_client_impl(int fd);
    void route(int fd, const std::string& method, const std::string& path, const std::string& body, const std::string& range = "", const std::string& origin = "");
    void send_all(int fd, const std::string& data);
    void send_response(int fd, int code, const std::string& ctype, const std::string& body, const std::string& extra = "");
    void send_json(int fd, const std::string& body, int code = 200);
    bool serve_static(int fd, const std::string& path, const std::string& range = "");
    void sse_loop(int fd);
    std::string api_cmd(const std::string& body);
    std::string api_cmd_impl(const std::string& body);
};

}  // namespace dh
