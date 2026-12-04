// sing-box 内核进程管理：定位 exe / 校验配置 / 启停 / 日志 / 端口占用
#pragma once
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "model.h"

namespace core {

struct Resolved {
    std::wstring path;
    std::string from;  // 来源说明："设置指定" / "程序同目录" / ...
    std::vector<std::wstring> tried;
    std::string error;
};

/** 定位 sing-box.exe：设置指定 -> 程序同目录 -> bin\ -> 内置内核 -> PATH */
Resolved resolveExe(const Settings& s, const std::wstring& appDir);

/** 取版本号（会起子进程，调用方应在工作线程里调） */
std::string version(const std::wstring& exe);

struct CheckResult {
    bool ok = false;
    std::string output;
};
/** sing-box check -c config.json */
CheckResult check(const std::wstring& exe, const std::wstring& cfg);

/** 端口是否已被别的程序占用 */
bool portInUse(const std::string& host, int port);

/** 从 from 开始找一个既不在 taken 里、也没被系统占用的端口 */
int freePort(int from, const std::vector<int>& taken, const std::string& listen);

/** 内核进程。所有方法线程安全 */
class Process {
public:
    using LogSink = std::function<void(const std::string& line, bool fromPanel)>;

    void setLogSink(LogSink sink);

    /** 先校验配置，重启时通过校验后才停止旧进程 */
    bool start(const std::wstring& exe, const std::wstring& cfg, const std::wstring& workDir,
               std::string& err, bool restart = false);
    void stop();

    bool running() const;
    unsigned long pid() const;
    long long startedAtMs() const;
    /** 上次退出码；没退出过返回 -1 */
    int lastExitCode() const;

private:
    void readLoop(void* readPipe);
    void waitLoop();

    mutable std::mutex mu_;
    void* process_ = nullptr;  // HANDLE
    void* job_ = nullptr;      // HANDLE
    unsigned long pid_ = 0;
    long long startedAt_ = 0;
    int lastExit_ = -1;
    bool stopping_ = false;
    std::thread reader_;
    std::thread waiter_;
    LogSink sink_;
};

}  // namespace core
