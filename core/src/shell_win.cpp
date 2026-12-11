// shell_win.cpp — 独立游戏窗口：Win32 + WebView2，外壳内嵌 C++ 服务。
// 双击 exe 就开一个游戏窗口，不经过浏览器。浏览器版（--port）仍保留给开发调试。
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <objidl.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "WebView2.h"
#include "net.hpp"

using namespace dh;

// WebView2LoaderStatic.lib 是 MSVC 编译的：补上 /GS 相关的符号


namespace {

HWND g_hwnd = nullptr;
ICoreWebView2Controller* g_ctrl = nullptr;
ICoreWebView2Environment* g_env = nullptr;
Server* g_srv = nullptr;
bool g_fullscreen = false;
bool g_nav_done = false;
std::string g_fallback_url;
std::string g_url;
std::string g_url_suffix;
std::string g_shot;
WINDOWPLACEMENT g_place{sizeof(WINDOWPLACEMENT)};

std::string exe_dir();

// 消息框：源码是 UTF-8，窗口标题与正文都要转成宽字符，否则中文显示成乱码
void msgbox_utf8(HWND hwnd, const char* text, UINT flags) {
    wchar_t wtext[2048] = L"";
    wchar_t wtitle[64] = L"";
    MultiByteToWideChar(CP_UTF8, 0, text ? text : "", -1, wtext, 2048);
    MultiByteToWideChar(CP_UTF8, 0, "至暗时刻", -1, wtitle, 64);
    MessageBoxW(hwnd, wtext, wtitle, flags);
}

void logf(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::string p = path_join(exe_dir(), "dh_game.log");
    FILE* f = std::fopen(p.c_str(), "a");
    if (!f) return;
    std::fprintf(f, "%s\n", buf);
    std::fclose(f);
}

std::string exe_dir() {
    char buf[MAX_PATH];
    if (GetModuleFileNameA(nullptr, buf, MAX_PATH)) {
        std::string p = buf;
        size_t s = p.find_last_of("\\/");
        if (s != std::string::npos) return p.substr(0, s);
    }
    return ".";
}

std::string find_root() {
    std::vector<std::string> cands = {".", "..", path_join(exe_dir(), "../.."), path_join(exe_dir(), ".."), exe_dir()};
    for (auto& c : cands)
        if (file_exists(path_join(c, "content/data/people.json"))) return c;
    return ".";
}

void toggle_fullscreen() {
    if (!g_hwnd) return;
    DWORD style = (DWORD)GetWindowLongW(g_hwnd, GWL_STYLE);
    if (!g_fullscreen) {
        MONITORINFO mi{sizeof(mi)};
        if (GetWindowPlacement(g_hwnd, &g_place) && GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLongW(g_hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            g_fullscreen = true;
        }
    } else {
        SetWindowLongW(g_hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g_hwnd, &g_place);
        SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_fullscreen = false;
    }
}

void capture_now();
void self_check();

// WebView2 的创建入口与参数：浏览器进程崩溃后要原样重建
using PFN_CreateEnv = HRESULT(STDMETHODCALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
PFN_CreateEnv g_create_env = nullptr;
std::wstring g_udir;
struct EnvOptions;
EnvOptions* g_env_opts = nullptr;   // 生命周期覆盖整个进程（create 只是借用）
bool g_use_opts = false;
int g_wv_restarts = 0;
bool g_browser_fallback = false;
void start_webview();

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            if (g_ctrl) {
                RECT r;
                GetClientRect(hwnd, &r);
                g_ctrl->put_Bounds(r);
            }
            return 0;
        case WM_HOTKEY:
            if (wp == 1) { toggle_fullscreen(); return 0; }   // F11（全局热键）
            break;
        case WM_KEYDOWN:
            if (wp == VK_F11) { toggle_fullscreen(); return 0; }
            if (wp == VK_ESCAPE && g_fullscreen) { toggle_fullscreen(); return 0; }
            break;
        case WM_APP + 2:
            // WebView2 环境创建失败（多半是没装运行时）：退回默认浏览器，保证游戏能玩
            if (!g_browser_fallback) {
                g_browser_fallback = true;
                logf("webview env failed -> fallback to browser");
                ShellExecuteA(nullptr, "open", g_fallback_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                msgbox_utf8(hwnd, "这台电脑的 WebView2 没能启动，已改用默认浏览器打开游戏。\n\n请保持这个窗口开着：它在后台提供游戏服务。关闭它会退出游戏。", MB_ICONINFORMATION | MB_OK);
            }
            return 0;
        case WM_APP + 1:
            // 浏览器进程崩了：两秒后重建 WebView2（最多三次，避免无限重启）
            if (g_wv_restarts < 3) { ++g_wv_restarts; logf("webview restart #%d scheduled", (int)g_wv_restarts); SetTimer(hwnd, 20, 2000, nullptr); }
            else logf("webview restart limit reached; giving up");
            return 0;
        case WM_TIMER:
            if (wp == 20) { KillTimer(hwnd, 20); start_webview(); return 0; }
            if (wp == 1 || wp == 2) { KillTimer(hwnd, (UINT_PTR)wp); capture_now(); }
            if (wp == 3) { KillTimer(hwnd, 3); self_check(); }
            if (wp == 9) {
                KillTimer(hwnd, 9);
                if (!g_nav_done) {
                    // 独立窗口没加载出来：退回默认浏览器，保证游戏能玩
                    logf("navigation timeout -> fallback to browser");
                    ShellExecuteA(nullptr, "open", g_fallback_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    msgbox_utf8(hwnd, "独立窗口没能加载出来，已改用默认浏览器打开游戏。\n\n请保持这个窗口开着：它在后台提供游戏服务。关闭它会退出游戏。", MB_ICONINFORMATION | MB_OK);
                }
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// 环境选项：只用到 AdditionalBrowserArguments。loader DLL 没导出官方的创建函数，自己实现。
struct EnvOptions : ICoreWebView2EnvironmentOptions {
    LONG ref = 1;
    std::wstring args, lang, ver;
    BOOL sso = FALSE;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2EnvironmentOptions)) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&ref);
        if (!r) delete this;
        return r;
    }
    // 取值时给一份拷贝。旧实现返回 nullptr，新版运行时会当成非法参数（E_INVALIDARG）。
    static LPWSTR dup(const std::wstring& s) {
        auto* p = (LPWSTR)CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t));
        if (p) std::memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
        return p;
    }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* v) override { *v = dup(args); return S_OK; }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR v) override { args = v ? v : L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) override { *v = dup(lang); return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR v) override { lang = v ? v : L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* v) override { *v = dup(ver); return S_OK; }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR v) override { ver = v ? v : L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* v) override { *v = sso; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL v) override { sso = v; return S_OK; }
};

struct CtrlHandler : ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
    LONG ref = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&ref);
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT res, ICoreWebView2Controller* ctrl) override;
};

ICoreWebView2* g_wv = nullptr;   // 截图用；UI 线程上访问

void capture_now() {
    if (!g_wv || g_shot.empty()) return;
    IStream* stream = nullptr;
    if (SUCCEEDED(SHCreateStreamOnFileA(g_shot.c_str(), STGM_WRITE | STGM_CREATE, &stream)) && stream) {
        HRESULT hr = g_wv->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream, nullptr);
        logf("preview hr=0x%08lx -> %s", (unsigned long)hr, g_shot.c_str());
        stream->Release();
    }
}

struct NavHandler : ICoreWebView2NavigationCompletedEventHandler {
    LONG ref = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2NavigationCompletedEventHandler)) {
            *ppv = static_cast<ICoreWebView2NavigationCompletedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&ref);
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* wv, ICoreWebView2NavigationCompletedEventArgs* args) override {
        BOOL ok = FALSE;
        if (args) args->get_IsSuccess(&ok);
        logf("navigation completed success=%d", (int)ok);
        g_nav_done = ok ? true : g_nav_done;
        if (ok && !g_shot.empty() && g_hwnd) SetTimer(g_hwnd, 1, 2500, nullptr);   // 等首屏画完再截图（UI 线程）
        return S_OK;
    }
};

// 诊断用的事件回调：导航开始、内容加载、进程失败、执行脚本结果
#define DH_EV_HANDLER(Name, Iface, ArgT)                                                                              \
    struct Name : Iface {                                                                                             \
        LONG ref = 1;                                                                                                 \
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {                                  \
            if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_##Iface)) {                                    \
                *ppv = static_cast<Iface*>(this);                                                                     \
                AddRef();                                                                                            \
                return S_OK;                                                                                          \
            }                                                                                                         \
            *ppv = nullptr;                                                                                           \
            return E_NOINTERFACE;                                                                                     \
        }                                                                                                             \
        ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }                       \
        ULONG STDMETHODCALLTYPE Release() override {                                                                  \
            ULONG r = (ULONG)InterlockedDecrement(&ref);                                                              \
            if (!r) delete this;                                                                                      \
            return r;                                                                                                 \
        }                                                                                                             \
        HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ArgT* args) override;                                        \
    }
DH_EV_HANDLER(NavStartHandler, ICoreWebView2NavigationStartingEventHandler, ICoreWebView2NavigationStartingEventArgs);
DH_EV_HANDLER(ContentHandler, ICoreWebView2ContentLoadingEventHandler, ICoreWebView2ContentLoadingEventArgs);
DH_EV_HANDLER(ProcessFailedHandler, ICoreWebView2ProcessFailedEventHandler, ICoreWebView2ProcessFailedEventArgs);
DH_EV_HANDLER(MsgHandler, ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2WebMessageReceivedEventArgs);

struct ScriptHandler : ICoreWebView2ExecuteScriptCompletedHandler {
    LONG ref = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2ExecuteScriptCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2ExecuteScriptCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&ref);
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, LPCWSTR res) override {
        logf("script hr=0x%08lx result=%ls", (unsigned long)hr, res ? res : L"(null)");
        return S_OK;
    }
};

HRESULT NavStartHandler::Invoke(ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) {
    LPWSTR uri = nullptr;
    if (args) args->get_Uri(&uri);
    logf("navigation starting uri=%ls", uri ? uri : L"(null)");
    if (uri) CoTaskMemFree(uri);
    return S_OK;
}
HRESULT ContentHandler::Invoke(ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs*) {
    logf("content loading");
    return S_OK;
}
// 网页发来的消息：目前只有"全屏"（WebView2 不支持 Fullscreen API，必须由宿主窗口切）
HRESULT MsgHandler::Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
    LPWSTR msg = nullptr;
    if (args && SUCCEEDED(args->TryGetWebMessageAsString(&msg)) && msg) {
        std::wstring m = msg;
        CoTaskMemFree(msg);
        if (m.find(L"fullscreen") != std::wstring::npos) { logf("web message: fullscreen"); toggle_fullscreen(); }
    }
    return S_OK;
}
HRESULT ProcessFailedHandler::Invoke(ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
    COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
    if (args) args->get_ProcessFailedKind(&kind);
    logf("PROCESS FAILED kind=%d", (int)kind);
    // 浏览器进程退出：窗口会永久空白，玩家只能强杀。
    // 丢掉失效的指针，交给 UI 线程重建环境与控制器（最多三次，间隔两秒）。
    if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED && g_hwnd) {
        g_wv = nullptr;
        g_ctrl = nullptr;
        g_nav_done = false;
        PostMessageW(g_hwnd, WM_APP + 1, 0, 0);
    }
    return S_OK;
}

// 5 秒后自查：页面到底加载到哪一步了
void self_check() {
    if (!g_wv) return;
    LPWSTR src = nullptr;
    if (SUCCEEDED(g_wv->get_Source(&src)) && src) {
        logf("self check source=%ls", src);
        CoTaskMemFree(src);
    }
    ScriptHandler* sh = new ScriptHandler();
    g_wv->ExecuteScript(L"document.readyState + '|' + document.title + '|' + document.body.innerText.length", sh);
    sh->Release();
}

struct EnvHandler : ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
    LONG ref = 1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler)) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = (ULONG)InterlockedDecrement(&ref);
        if (!r) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT res, ICoreWebView2Environment* env) override {
        logf("env callback hr=0x%08lx env=%p", (unsigned long)res, (void*)env);
        if (FAILED(res) || !env) {
            // 运行时缺失/创建失败是异步回调的：在这里退回默认浏览器（只退一次）
            if (g_hwnd) PostMessageW(g_hwnd, WM_APP + 2, 0, 0);
            return res;
        }
        g_env = env;
        env->AddRef();   // 同上：环境对象也要自己留一份引用
        CtrlHandler* ch = new CtrlHandler();
        HRESULT hr = env->CreateCoreWebView2Controller(g_hwnd, ch);
        ch->Release();
        return hr;
    }
};

inline HRESULT CtrlHandler::Invoke(HRESULT res, ICoreWebView2Controller* ctrl) {
    logf("controller callback hr=0x%08lx ctrl=%p", (unsigned long)res, (void*)ctrl);
    if (FAILED(res) || !ctrl) return res;
    // 回调给的指针是借用的：回调返回后运行时就释放它。必须自己 AddRef，否则控制器被销毁，
    // WebView 随之关闭，浏览器进程退出——表现就是黑屏、Navigate 没反应。
    g_ctrl = ctrl;
    ctrl->AddRef();
    RECT r;
    GetClientRect(g_hwnd, &r);
    ctrl->put_Bounds(r);
    ICoreWebView2* wv = nullptr;
    if (SUCCEEDED(ctrl->get_CoreWebView2(&wv)) && wv) {
        ICoreWebView2Settings* st = nullptr;
        if (SUCCEEDED(wv->get_Settings(&st)) && st) {
            st->put_AreDefaultContextMenusEnabled(FALSE);
            st->put_IsZoomControlEnabled(TRUE);
            st->put_AreDevToolsEnabled(FALSE);
            st->put_IsStatusBarEnabled(FALSE);
            st->Release();
        }
        NavHandler* nh = new NavHandler();
        EventRegistrationToken tok{};
        HRESULT ehr = wv->add_NavigationCompleted(nh, &tok);
        nh->Release();
        logf("add_NavigationCompleted hr=0x%08lx", (unsigned long)ehr);
        NavStartHandler* ns = new NavStartHandler();
        wv->add_NavigationStarting(ns, &tok);
        ns->Release();
        ContentHandler* cl = new ContentHandler();
        wv->add_ContentLoading(cl, &tok);
        cl->Release();
        MsgHandler* mh = new MsgHandler();
        HRESULT mhr = wv->add_WebMessageReceived(mh, &tok);
        mh->Release();
        logf("add_WebMessageReceived hr=0x%08lx", (unsigned long)mhr);
        ProcessFailedHandler* pf = new ProcessFailedHandler();
        wv->add_ProcessFailed(pf, &tok);
        pf->Release();
        std::wstring wurl(g_url.begin(), g_url.end());
        HRESULT nhr = wv->Navigate(wurl.c_str());
        logf("Navigate hr=0x%08lx url=%s", (unsigned long)nhr, g_url.c_str());
        g_wv = wv;   // 保留引用，供截图用
        // 兜底：即使导航事件没回调，也在 6 秒后截一次
        if (!g_shot.empty() && g_hwnd) SetTimer(g_hwnd, 2, 6000, nullptr);
        if (g_hwnd) SetTimer(g_hwnd, 3, 5000, nullptr);
    }
    return S_OK;
}

// 创建 WebView2 环境（首次启动与浏览器进程崩溃后的重建都走这里）
void start_webview() {
    if (!g_create_env) return;
    EnvHandler* eh = new EnvHandler();
    const HRESULT hr = g_use_opts ? g_create_env(nullptr, g_udir.empty() ? nullptr : g_udir.c_str(), g_env_opts, eh)
                                  : g_create_env(nullptr, g_udir.empty() ? nullptr : g_udir.c_str(), nullptr, eh);
    eh->Release();
    logf("webview create hr=0x%08lx", (unsigned long)hr);
}

void fail(const char* msg, const char* detail) {
    std::string s = std::string(msg) + "\n\n" + (detail ? detail : "");
    msgbox_utf8(nullptr, s.c_str(), MB_ICONERROR | MB_OK);
}

// 单实例：第二个实例不许抢端口、不许抢存档。把已有窗口拉到前面，自己立即退出。
bool focus_existing_instance() {
    HWND h = FindWindowW(L"DarkestHourGame", nullptr);   // 先按窗口类名找
    if (!h) {
        struct Ctx { HWND found; } ctx{nullptr};
        EnumWindows(
            [](HWND w, LPARAM lp) -> BOOL {
                auto* c = (Ctx*)lp;
                if (!IsWindowVisible(w)) return TRUE;
                wchar_t t[256] = L"";
                GetWindowTextW(w, t, 255);
                if (wcsstr(t, L"至暗时刻")) { c->found = w; return FALSE; }
                return TRUE;
            },
            (LPARAM)&ctx);
        h = ctx.found;
    }
    if (!h) return false;
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    else ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    return true;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    // 单实例锁：必须最早做——早于 CoInitialize、窗口、内嵌服务与 WebView2，
    // 这样第二个实例既不占端口也不碰存档。
    // 注意：mutex 句柄故意不关（进程退出时由系统回收），持有者还活着时不能提前释放。
    HANDLE h_single = CreateMutexW(nullptr, TRUE, L"Global\\DarkestHourSingleInstance");
    if (h_single && GetLastError() == ERROR_ALREADY_EXISTS) {
        bool focused = focus_existing_instance();
        logf("second instance: already running, focused=%d, exit", focused ? 1 : 0);
        return 1;
    }
    // WebView2 的事件靠 COM 跨套间回调到 UI 线程：必须先把线程初始化成 STA，否则 Navigate 不启动、事件也不回调。
    HRESULT hr_co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    logf("CoInitializeEx hr=0x%08lx", (unsigned long)hr_co);
    // --shot <path>：加载完成后把网页内容存成 PNG（开发用，用来在独立窗口里验收画面）
    std::string shot_path;
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i + 1 < argc; ++i) {
                if (wcscmp(argv[i], L"--url") == 0) {
                    std::wstring w(argv[i + 1]);
                    g_url_suffix.assign(w.begin(), w.end());
                }
                if (wcscmp(argv[i], L"--shot") == 0) {
                    std::wstring w(argv[i + 1]);
                    shot_path.assign(w.begin(), w.end());
                }
            }
            LocalFree(argv);
        }
    }
    if (!shot_path.empty()) _putenv("DH_ACCESS_LOG=1");
    // 1) 启动内嵌服务（端口被占用就顺延）
    static Server srv;
    g_srv = &srv;
    std::string root = find_root();
    std::string err;
    int port = 0;
    for (int p = 8787; p <= 8807; ++p) {
        if (srv.start(p, root, &err, false)) { port = p; break; }
    }
    if (!port) {
        fail("无法启动本地服务。", err.c_str());
        return 1;
    }
    std::string url = "http://127.0.0.1:" + std::to_string(port) + "/";
    g_url = url;
    g_fallback_url = url;
    if (!g_url_suffix.empty()) {
        if (g_url_suffix.rfind("http", 0) == 0) g_url = g_url_suffix;
        else g_url += g_url_suffix.substr(g_url_suffix[0] == '/' ? 1 : 0);
    }
    g_shot = shot_path;
    static std::thread srv_thread;
    srv_thread = std::thread([&srv]() { srv.run(); });   // 服务循环跑在后台线程，退出时 join

    // 2) 窗口
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"DarkestHourGame";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));   // 黑狗图标（res/dh.rc）
    wc.hbrBackground = CreateSolidBrush(RGB(26, 23, 20));
    RegisterClassW(&wc);
    int w = 1600, h = 900;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, sy = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"至暗时刻 · The Black Dog", WS_OVERLAPPEDWINDOW, sx, sy, w, h, nullptr, nullptr, hInst, nullptr);
    if (!g_hwnd) {
        // 静态 srv_thread 还是 joinable：直接 return 会让它的析构调 std::terminate（弹崩溃框），
        // 而且后台服务还在监听。先停服务、join 线程再退出。
        srv.stop();
        if (srv_thread.joinable()) srv_thread.join();
        fail("无法创建窗口。", nullptr);
        return 1;
    }
    ShowWindow(g_hwnd, SW_MAXIMIZE);   // 启动即铺满屏幕（不用 nCmdShow：从命令行启动时它可能是 SW_HIDE）
    UpdateWindow(g_hwnd);
    // F11 全屏用全局热键：焦点在网页里时窗口收不到 WM_KEYDOWN，只有 RegisterHotKey 一定收得到
    RegisterHotKey(g_hwnd, 1, 0, VK_F11);

    // 3) WebView2（手写 COM 回调：MinGW 没有 wrl/implements.h 的 Callback<>）
    // 用 WebView2Loader.dll（静态库是 MSVC 编译的，MinGW 链接不上）
    // 新版运行时（158 起）把集成 DLL 改名为 webview2_integration.dll，旧 SDK 的 WebView2Loader.dll 认不出来：
    // 环境能建起来，但 Navigate 不启动、事件不回调。所以先直接加载运行时自带的集成 DLL，不行再退回随游戏分发的 loader。
    std::wstring rtver;
    {
        const wchar_t* keys[] = {L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
                                 L"SOFTWARE\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"};
        for (auto key : keys) {
            HKEY k = nullptr;
            LSTATUS st = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &k);
            if (st != ERROR_SUCCESS) continue;
            wchar_t buf[64] = L"";
            DWORD cb = sizeof buf, type = 0;
            if (RegQueryValueExW(k, L"pv", nullptr, &type, (LPBYTE)buf, &cb) == ERROR_SUCCESS && type == REG_SZ) rtver = buf;
            RegCloseKey(k);
            if (!rtver.empty()) break;
        }
    }
    std::wstring integ;
    if (!rtver.empty()) {
        const wchar_t* roots[] = {L"C:\\Program Files (x86)\\Microsoft\\EdgeWebView\\Application\\",
                                  L"C:\\Program Files\\Microsoft\\EdgeWebView\\Application\\"};
        const wchar_t* dlls[] = {L"webview2_integration.dll", L"embeddedbrowserwebview.dll"};
        for (auto root : roots) {
            for (auto d : dlls) {
                std::wstring p = std::wstring(root) + rtver + L"\\" + d;
                if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) { integ = p; break; }
            }
            if (!integ.empty()) break;
        }
    }
    // 调试开关：DH_WEBVIEW_ARGS 环境变量原样作为浏览器参数（loader 会读 WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS）
    if (const char* wa = std::getenv("DH_WEBVIEW_ARGS")) {
        std::string v = std::string("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS=") + wa;
        _putenv(v.c_str());
    }
    // 直接加载集成 DLL 在这台机器上会让创建失败，默认仍用随游戏分发的 loader（DH_WEBVIEW_INTEG=1 才试直连）
    if (!std::getenv("DH_WEBVIEW_INTEG")) integ.clear();
    std::string dll = path_join(exe_dir(), "WebView2Loader.dll");
    HMODULE mod = integ.empty() ? LoadLibraryA(dll.c_str()) : LoadLibraryW(integ.c_str());
    logf("webview2 module=%ls", integ.empty() ? L"(bundled loader)" : integ.c_str());
    using PFN = HRESULT(STDMETHODCALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    PFN create = mod ? (PFN)GetProcAddress(mod, "CreateCoreWebView2EnvironmentWithOptions") : nullptr;
    if (!create) {
        fail("找不到 Microsoft Edge WebView2 运行时。\n\n点“确定”后改用默认浏览器打开。", nullptr);
        ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        msgbox_utf8(nullptr, "游戏已在默认浏览器中打开。请保持这个窗口开着：它在后台提供游戏服务。关闭它会退出游戏。", MB_ICONINFORMATION | MB_OK);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        srv.stop();
        if (srv_thread.joinable()) srv_thread.join();
        return 0;
    }
    std::wstring udir;
    if (const char* la = std::getenv("LOCALAPPDATA")) {
        std::string d = std::string(la) + "\\DarkestHour\\WebView2";
        udir.assign(d.begin(), d.end());
    }
    // 环境选项：--disable-gpu 走软件合成（虚拟机/无显卡机器上黑屏多半是 GPU 进程起不来）；
    // TargetCompatibleBrowserVersion 填本机运行时的版本，免得运行时把旧 SDK 的默认值当成不兼容。
    static EnvOptions opts;   // static：浏览器进程崩溃后重建时还要用同一份选项
    const char* gpu = std::getenv("DH_WEBVIEW_GPU");
    if (!gpu || !*gpu) opts.put_AdditionalBrowserArguments(L"--disable-gpu --disable-gpu-compositing");
    if (!rtver.empty()) opts.put_TargetCompatibleBrowserVersion(rtver.c_str());
    logf("runtime version=%ls", rtver.c_str());
    const char* dbg = std::getenv("DH_WEBVIEW_OPTS");
    g_create_env = create;
    g_udir = udir;
    g_env_opts = &opts;
    g_use_opts = !(dbg && *dbg);
    logf("server port=%d root=%s", port, root.c_str());
    start_webview();
    const HRESULT hr = S_OK;
    if (FAILED(hr)) {
        // 没装 WebView2 运行时：提示并退回默认浏览器
        fail("这台电脑没有安装 Microsoft Edge WebView2 运行时。\n请到 microsoft.com/edge/webview2 下载安装后重试。\n\n点“确定”后改用默认浏览器打开。", nullptr);
        ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        msgbox_utf8(nullptr, "游戏已在默认浏览器中打开。请保持这个窗口开着：它在后台提供游戏服务。关闭它会退出游戏。", MB_ICONINFORMATION | MB_OK);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        srv.stop();
        if (srv_thread.joinable()) srv_thread.join();
        return 0;
    }

    SetTimer(g_hwnd, 9, 12000, nullptr);   // 看门狗
    // 4) 消息循环
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    if (g_ctrl) { g_ctrl->Close(); g_ctrl->Release(); g_ctrl = nullptr; }
    if (g_env) { g_env->Release(); g_env = nullptr; }
    srv.stop();
    if (srv_thread.joinable()) srv_thread.join();
    return 0;
}
#endif
