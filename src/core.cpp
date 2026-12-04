#include "core.h"

#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <set>

#include "util.h"

namespace core {

namespace {

/** 跑一个短命令收集输出；返回退出码，失败返回 -1 */
int runCapture(const std::wstring& exe, const std::wstring& args, std::string& out,
                int timeoutMs) {
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmd = L"\"" + exe + L"\" " + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi = {};

    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi)) {
        CloseHandle(rd);
        CloseHandle(wr);
        return -1;
    }
    CloseHandle(wr);  // 父进程这端必须关，否则 ReadFile 不会 EOF

    out.clear();
    char chunk[4096];
    DWORD got = 0;
    while (ReadFile(rd, chunk, sizeof(chunk), &got, nullptr) && got > 0) out.append(chunk, got);
    CloseHandle(rd);

    DWORD code = 0;
    if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        code = (DWORD)-1;
    } else {
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
}

std::wstring whichExe(const wchar_t* name) {
    DWORD need = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (!need) return L"";
    std::wstring path(need, L'\0');
    GetEnvironmentVariableW(L"PATH", &path[0], need);
    size_t start = 0;
    while (start < path.size()) {
        size_t sep = path.find(L';', start);
        std::wstring dir = path.substr(start, sep == std::wstring::npos ? std::wstring::npos
                                                                       : sep - start);
        if (!dir.empty()) {
            if (dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
            std::wstring cand = dir + name;
            if (util::fileExists(cand)) return cand;
        }
        if (sep == std::wstring::npos) break;
        start = sep + 1;
    }
    return L"";
}

std::string_view embeddedResource(const wchar_t* name) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(module, name, RT_RCDATA);
    if (!resource) return {};
    HGLOBAL loaded = LoadResource(module, resource);
    const auto* bytes = static_cast<const char*>(loaded ? LockResource(loaded) : nullptr);
    return bytes ? std::string_view(bytes, SizeofResource(module, resource)) : std::string_view{};
}

bool extractResource(const std::wstring& path, std::string_view bytes) {
    WIN32_FILE_ATTRIBUTE_DATA file = {};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &file) &&
        !(file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && file.nFileSizeHigh == 0 &&
        file.nFileSizeLow == bytes.size())
        return true;

    return util::writeFileAtomic(path, bytes);
}

std::wstring resolveEmbeddedCore(const std::wstring& appDir, std::string& error) {
    static const auto exe = embeddedResource(L"SING_BOX_EXE");
    static const auto cronet = embeddedResource(L"SING_BOX_CRONET");
    if (exe.empty() && cronet.empty()) return {};
    if (exe.empty() || cronet.empty()) {
        error = "内置内核资源不完整";
        return {};
    }

    static const auto bundle = util::toWide(util::shortHash(exe) + "-" + util::shortHash(cronet));
    const std::wstring dataDir = appDir + L"\\data";
    const std::wstring coreDir = dataDir + L"\\core";
    const std::wstring bundleDir = coreDir + L"\\" + bundle;
    const std::wstring exePath = bundleDir + L"\\sing-box.exe";
    static std::mutex extractMu;
    std::lock_guard<std::mutex> lock(extractMu);
    if (util::ensureDir(dataDir) && util::ensureDir(coreDir) && util::ensureDir(bundleDir) &&
        extractResource(bundleDir + L"\\libcronet.dll", cronet) && extractResource(exePath, exe))
        return exePath;

    error = "无法释放内置内核到 " + util::toUtf8(bundleDir);
    return {};
}

}  // namespace

Resolved resolveExe(const Settings& s, const std::wstring& appDir) {
    Resolved r;
    struct Cand {
        std::wstring path;
        std::string from;
    };
    std::vector<Cand> cands;
    if (!s.corePath.empty()) cands.push_back({util::toWide(s.corePath), "设置指定"});
    cands.push_back({appDir + L"\\sing-box.exe", "程序同目录"});
    cands.push_back({appDir + L"\\bin\\sing-box.exe", "bin\\ 目录"});
    for (const Cand& c : cands) {
        r.tried.push_back(c.path);
        if (util::fileExists(c.path)) {
            r.path = c.path;
            r.from = c.from;
            return r;
        }
    }
    r.path = resolveEmbeddedCore(appDir, r.error);
    if (!r.path.empty()) {
        r.from = "内置内核";
        return r;
    }
    r.path = whichExe(L"sing-box.exe");
    if (!r.path.empty()) {
        r.from = "PATH";
        r.tried.push_back(r.path);
    }
    return r;
}

std::string version(const std::wstring& exe) {
    if (exe.empty()) return "";
    std::string out;
    if (runCapture(exe, L"version", out, 15000) != 0) return "";
    const std::string marker = "sing-box version ";
    size_t pos = out.find(marker);
    if (pos == std::string::npos) {
        std::vector<std::string> lines = util::splitLines(out);
        return lines.empty() ? "" : util::trim(lines[0]);
    }
    std::string rest = out.substr(pos + marker.size());
    size_t end = rest.find_first_of(" \t\r\n");
    return util::trim(end == std::string::npos ? rest : rest.substr(0, end));
}

CheckResult check(const std::wstring& exe, const std::wstring& cfg) {
    CheckResult r;
    if (exe.empty()) {
        r.output = "找不到 sing-box.exe";
        return r;
    }
    std::string out;
    int code = runCapture(exe, L"check -c \"" + cfg + L"\"", out, 20000);
    out = util::trim(out);
    if (code < 0) {
        r.output = out.empty() ? "执行校验失败（超时或无法启动）" : out;
        return r;
    }
    r.ok = code == 0;
    r.output = out.empty() ? (r.ok ? "配置校验通过" : "exit=" + std::to_string(code)) : out;
    return r;
}

bool portInUse(const std::string& host, int port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return false;

    // 不设 SO_REUSEADDR：要的就是"能不能独占绑定"这个语义
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    const std::string h = (host.empty() || host == "0.0.0.0") ? "0.0.0.0" : host;
    if (InetPtonA(AF_INET, h.c_str(), &addr.sin_addr) != 1) addr.sin_addr.s_addr = INADDR_ANY;

    bool used = bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR;
    closesocket(s);
    return used;
}

int freePort(int from, const std::vector<int>& taken, const std::string& listen) {
    std::set<int> used(taken.begin(), taken.end());
    int p = from < 1 ? 10810 : from;
    for (int i = 0; i < 300 && p <= 65535; ++i, ++p) {
        if (used.count(p)) continue;
        if (portInUse(listen, p)) continue;
        return p;
    }
    return from;  // 实在找不到就按原样，生成时会给出占用告警
}

/* ---------------- 进程 ---------------- */

void Process::setLogSink(LogSink sink) {
    std::lock_guard<std::mutex> lk(mu_);
    sink_ = std::move(sink);
}

bool Process::running() const {
    std::lock_guard<std::mutex> lk(mu_);
    return process_ != nullptr;
}

unsigned long Process::pid() const {
    std::lock_guard<std::mutex> lk(mu_);
    return pid_;
}

long long Process::startedAtMs() const {
    std::lock_guard<std::mutex> lk(mu_);
    return startedAt_;
}

int Process::lastExitCode() const {
    std::lock_guard<std::mutex> lk(mu_);
    return lastExit_;
}

void Process::readLoop(void* readPipe) {
    HANDLE rd = (HANDLE)readPipe;
    std::string pending;
    char chunk[4096];
    DWORD got = 0;
    while (ReadFile(rd, chunk, sizeof(chunk), &got, nullptr) && got > 0) {
        pending.append(chunk, got);
        size_t start = 0;
        while (true) {
            size_t nl = pending.find('\n', start);
            if (nl == std::string::npos) break;
            std::string line = pending.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) {
                LogSink sink;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    sink = sink_;
                }
                if (sink) sink(line, false);
            }
            start = nl + 1;
        }
        pending.erase(0, start);
        if (pending.size() > 64 * 1024) pending.clear();  // 防跑飞
    }
    CloseHandle(rd);
}

void Process::waitLoop() {
    HANDLE proc = nullptr;
    {
        std::lock_guard<std::mutex> lk(mu_);
        proc = (HANDLE)process_;
    }
    if (!proc) return;
    WaitForSingleObject(proc, INFINITE);

    DWORD code = 0;
    GetExitCodeProcess(proc, &code);

    LogSink sink;
    bool wasStopping = false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        lastExit_ = (int)code;
        wasStopping = stopping_;
        sink = sink_;
        CloseHandle((HANDLE)process_);
        process_ = nullptr;
        pid_ = 0;
        startedAt_ = 0;
        if (job_) {
            CloseHandle((HANDLE)job_);
            job_ = nullptr;
        }
    }
    if (sink && !wasStopping)
        sink("<<< sing-box 退出 code=" + std::to_string((int)code), true);
}

bool Process::start(const std::wstring& exe, const std::wstring& cfg, const std::wstring& workDir,
                    std::string& err, bool restart) {
    if (running() && !restart) {
        err = "sing-box 已在运行";
        return false;
    }
    if (exe.empty()) {
        err = "找不到 sing-box.exe，把它放到本程序同目录，或在设置里手填路径";
        return false;
    }
    if (!util::fileExists(cfg)) {
        err = "还没有生成配置";
        return false;
    }

    CheckResult chk = check(exe, cfg);
    if (!chk.ok) {
        err = "配置校验未通过，已拒绝启动：\n" + chk.output;
        return false;
    }

    if (restart) stop();

    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        err = "创建管道失败";
        return false;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmd = L"\"" + exe + L"\" run -c \"" + cfg + L"\" -D \"" + workDir +
                       L"\" --disable-color";
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi = {};

    // CREATE_SUSPENDED：先塞进 Job 再放行，保证它一定被 Job 管着
    if (!CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, workDir.c_str(), &si,
                        &pi)) {
        DWORD e = GetLastError();
        CloseHandle(rd);
        CloseHandle(wr);
        err = "启动失败，错误码 " + std::to_string((int)e);
        return false;
    }
    CloseHandle(wr);

    // Job 对象：本程序一旦退出（哪怕崩了），sing-box 也跟着被干掉，不留野进程
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
        AssignProcessToJobObject(job, pi.hProcess);
    }

    {
        std::lock_guard<std::mutex> lk(mu_);
        process_ = pi.hProcess;
        job_ = job;
        pid_ = pi.dwProcessId;
        startedAt_ = util::nowMs();
        lastExit_ = -1;
        stopping_ = false;
    }

    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    if (reader_.joinable()) reader_.join();
    if (waiter_.joinable()) waiter_.join();
    reader_ = std::thread(&Process::readLoop, this, (void*)rd);
    waiter_ = std::thread(&Process::waitLoop, this);

    {
        LogSink sink;
        {
            std::lock_guard<std::mutex> lk(mu_);
            sink = sink_;
        }
        if (sink)
            sink(">>> 启动 " + util::toUtf8(exe) + " (PID " + std::to_string((int)pi.dwProcessId) +
                     ")",
                 true);
    }

    // 给它一点时间暴露"端口被占用"这类立即失败
    Sleep(900);
    if (!running()) {
        err = "sing-box 启动后立即退出（看下面的内核日志）";
        return false;
    }
    return true;
}

void Process::stop() {
    LogSink sink;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (process_) {
            stopping_ = true;
            if (job_) TerminateJobObject((HANDLE)job_, 0);
            else TerminateProcess((HANDLE)process_, 0);
            sink = sink_;
        }
    }
    if (sink) sink(">>> 停止 sing-box", true);

    if (waiter_.joinable()) waiter_.join();
    if (reader_.joinable()) reader_.join();
}

}  // namespace core
