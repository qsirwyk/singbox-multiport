// 应用状态与动作。界面只读写这里，耗时操作都丢到工作线程
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "config.h"
#include "core.h"
#include "model.h"
#include "netinfo.h"
#include "store.h"
#include "system_proxy.h"

enum LogKind { LOG_PLAIN = 0, LOG_OK, LOG_WARN, LOG_ERR, LOG_DIM, LOG_CORE };

struct LogLine {
    std::string time;
    std::string text;
    int kind = LOG_PLAIN;
};

class App {
public:
    bool init();
    void shutdown();

    /* ---- 状态（读写前先锁 mu） ---- */
    std::mutex mu;
    store::Profile profile;
    std::map<std::string, ProbeResult> probes;  // nodeId -> 出口探测结果
    std::map<std::string, SpeedResult> speeds;  // nodeId -> 真连接延迟测速结果
    std::map<std::string, DownloadSpeedResult> downloadSpeeds;  // nodeId -> 峰值下载测速结果 (MB/s)
    std::deque<LogLine> panelLogs;
    std::deque<LogLine> coreLogs;

    /* ---- 环境信息 ---- */
    std::wstring appDir, dataDir, profilesPath, configPath;
    std::wstring coreExe;
    std::string coreFrom, coreVersion;
    std::vector<std::wstring> coreTried;
    std::vector<netinfo::ListenOption> listenOptions;

    core::Process proc;

    /* ---- 标志 ---- */
    std::atomic<bool> busy{false};         // 启停/校验进行中
    std::atomic<bool> probing{false};
    std::atomic<bool> speedTesting{false};
    std::atomic<bool> downloadSpeedTesting{false};
    std::atomic<bool> downloadSpeedCancel{false};
    std::atomic<bool> coreConfigFailed{false};
    std::atomic<bool> quitRequested{false};
    std::atomic<bool> subUpdating{false};  // 订阅更新进行中

    /* ---- 动作（内部自己开线程，不会卡界面） ---- */
    void importLinks(const std::string& text);
    void importFromClipboard(void* hwnd);
    /* 订阅 */
    /** 新建订阅并立即拉取一次；返回新订阅 id */
    std::string addSubscription(const std::string& name, const std::string& url, bool viaProxy);
    void editSubscription(const std::string& id, const std::string& name, const std::string& url,
                          bool viaProxy);
    /** 删除订阅及其下所有节点 */
    void deleteSubscription(const std::string& id);
    /** 拉取并合并订阅。ids 为空＝全部 */
    void updateSubscriptions(const std::vector<std::string>& ids);

    void startCore();
    void stopCore();
    void restartCore();
    void configureSystemProxy();
    void clearSystemProxy();
    bool systemProxyEnabled();
    /** 探测出口。ids 为空＝全部生效的入站；不生效的 id 会被跳过 */
    void probeNodes(const std::vector<std::string>& ids);
    void probeAll() { probeNodes({}); }
    /** 真连接延迟测速（HTTP 204 URL-Test）。ids 为空＝全部生效的入站 */
    void speedTestNodes(const std::vector<std::string>& ids);
    void speedTestAll() { speedTestNodes({}); }
    /** 节点峰值下载速度测试（MB/s，逐个串行测试避免互抢带宽） */
    void downloadSpeedTestNodes(const std::vector<std::string>& ids);
    void downloadSpeedTestAll() { downloadSpeedTestNodes({}); }
    void stopDownloadSpeedTest() { downloadSpeedCancel = true; }
    /** 复制任意文本到剪贴板并记录一条日志 */
    void copyTextToClipboard(const std::string& text, const std::string& okLog, void* hwnd);
    /** 批量启停节点的独立端口 */
    void setEnabledFor(const std::vector<std::string>& ids, bool on);
    void deleteNodes(const std::vector<std::string>& ids);
    /** 把这些节点的分享链接（一行一条）写进剪贴板 */
    void copyLinksToClipboard(const std::vector<std::string>& ids, void* hwnd);
    void copyProbeCommandToClipboard(const std::string& id, void* hwnd);

    /** 标记有改动，稍后自动落盘。affectsCore=false 表示不影响内核配置（备注、置顶等） */
    void markDirty(bool affectsCore = true);
    /** 每帧处理延迟保存和自动重启 */
    void tick();
    bool coreConfigPending() const { return coreChangedAt.load() != 0; }
    /** 立刻落盘（退出前调） */
    void saveNow();

    void log(const std::string& text, int kind = LOG_PLAIN);
    void logCore(const std::string& text, int kind = LOG_CORE);

    /** 当前生效的入站数量 */
    int activeCount();
    /** 刷新每个节点的可用性判定（改了参数后调） */
    void refreshSupported();

private:
    void applyCore(bool restart, bool automatic = false);
    bool doStart(bool restart, bool automatic);
    void updateSystemProxy();
    void restoreSystemProxy();

    // 核心线程在 mu 锁内更新已生效的默认监听地址。
    std::string runningDefaultListen;
    std::optional<system_proxy::Settings> previousSystemProxy;
    system_proxy::Settings appliedSystemProxy;
    unsigned long systemProxyCorePid = 0;
    long long systemProxyCheckedAt = -500;
    bool systemProxyOn = false;

    std::thread coreWorker;
    std::thread probeWorker;
    std::thread speedWorker;
    std::thread downloadSpeedWorker;
    std::thread subWorker;
    std::atomic<long long> coreChangedAt{0};
    std::atomic<long long> dirtyAt{0};
    std::atomic<bool> dirty{false};
};

extern App g_app;
