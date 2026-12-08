#include "app.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <set>
#include <thread>

#include "links.h"
#include "outbound.h"
#include "probe.h"
#include "subscription.h"
#include "util.h"

App g_app;

namespace {

const size_t kMaxLogLines = 800;

std::wstring exeDir() {
    std::wstring buf(MAX_PATH, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, &buf[0], (DWORD)buf.size());
    buf.resize(n);
    size_t slash = buf.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : buf.substr(0, slash);
}

bool writeClipboard(const std::string& text, HWND hwnd) {
    const std::wstring w = util::toWide(text);
    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();
    bool ok = false;
    const size_t bytes = (w.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* dst = GlobalLock(h)) {
            memcpy(dst, w.c_str(), bytes);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

}  // namespace

bool App::init() {
    appDir = exeDir();
    dataDir = appDir + L"\\data";
    profilesPath = dataDir + L"\\profiles.json";
    configPath = dataDir + L"\\config.json";
    util::ensureDir(dataDir);

    probe::init();
    listenOptions = netinfo::listenOptions();

    std::string notice;
    {
        std::lock_guard<std::mutex> lk(mu);
        if (!store::load(profilesPath, profile, notice)) {
            store::normalize(profile);  // 用默认值
        }
    }
    if (!notice.empty()) log(notice, LOG_WARN);

    core::Resolved r = core::resolveExe(profile.settings, appDir);
    coreExe = r.path;
    coreFrom = r.from;
    coreTried = r.tried;

    proc.setLogSink([this](const std::string& line, bool fromPanel) {
        logCore(line, fromPanel ? LOG_OK : LOG_CORE);
    });

    log("就绪。Ctrl+V 粘贴分享链接导入，勾选节点后点「启动」。", LOG_PLAIN);
    if (!r.error.empty()) log(r.error, LOG_ERR);
    if (coreExe.empty()) {
        log("没找到 sing-box.exe —— 把它放到本程序同目录，或在设置里手填路径", LOG_ERR);
        for (const auto& t : coreTried) log("    试过：" + util::toUtf8(t), LOG_DIM);
    } else {
        // 取版本号要起子进程，放后台
        std::thread([this, r] {
            std::string v = core::version(r.path);
            {
                std::lock_guard<std::mutex> lk(mu);
                if (coreExe == r.path) coreVersion = v;
            }
            log("内核 " + util::toUtf8(r.path) + "（" + r.from + "）" +
                    (v.empty() ? "" : "  sing-box " + v),
                LOG_DIM);
        }).detach();
    }

    size_t nodeCount;
    bool autoStart;
    {
        std::lock_guard<std::mutex> lk(mu);
        nodeCount = profile.nodes.size();
        autoStart = profile.settings.autoStartCore;
    }
    if (nodeCount == 0) log("节点列表是空的 —— 复制几条分享链接，在窗口里按 Ctrl+V", LOG_WARN);
    else if (autoStart && activeCount() > 0 && !coreExe.empty()) {
        log("按设置自动启动内核 …", LOG_DIM);
        startCore();
    }
    return true;
}

void App::shutdown() {
    quitRequested = true;
    downloadSpeedCancel = true;
    if (coreWorker.joinable()) coreWorker.join();
    restoreSystemProxy();
    saveNow();
    proc.stop();
    if (probeWorker.joinable()) probeWorker.join();
    if (speedWorker.joinable()) speedWorker.join();
    if (downloadSpeedWorker.joinable()) downloadSpeedWorker.join();
    if (subWorker.joinable()) subWorker.join();
    probe::shutdown();
}

/* ---------------- 日志 ---------------- */

void App::log(const std::string& text, int kind) {
    std::lock_guard<std::mutex> lk(mu);
    panelLogs.push_back({util::nowClock(), text, kind});
    while (panelLogs.size() > kMaxLogLines) panelLogs.pop_front();
}

void App::logCore(const std::string& text, int kind) {
    std::lock_guard<std::mutex> lk(mu);
    coreLogs.push_back({util::nowClock(), text, kind});
    while (coreLogs.size() > kMaxLogLines) coreLogs.pop_front();
}

/* ---------------- 保存 ---------------- */

void App::markDirty(bool affectsCore) {
    const auto now = util::nowMs();
    dirtyAt = now;
    dirty = true;
    if (affectsCore && (proc.running() || busy)) coreChangedAt = now;
}

void App::tick() {
    const auto now = util::nowMs();
    if (dirty && now - dirtyAt >= 400) saveNow();
    if (!busy && previousSystemProxy && proc.pid() != systemProxyCorePid)
        updateSystemProxy();
    auto changed = coreChangedAt.load();
    if (!changed || now - changed < 400 || busy || probing || speedTesting || downloadSpeedTesting)
        return;
    if (proc.running()) applyCore(true, true);
    else coreChangedAt.compare_exchange_strong(changed, 0);
}

void App::saveNow() {
    if (!dirty.exchange(false)) return;
    store::Profile copy;
    {
        std::lock_guard<std::mutex> lk(mu);
        copy = profile;
    }
    if (!store::save(profilesPath, copy)) log("保存配置失败（磁盘只读？）", LOG_ERR);
}

void App::refreshSupported() {
    std::lock_guard<std::mutex> lk(mu);
    for (Node& n : profile.nodes) {
        std::string reason;
        n.supported = outbound::check(n, reason);
        n.reason = n.supported ? "" : reason;
    }
}

int App::activeCount() {
    std::lock_guard<std::mutex> lk(mu);
    return (int)config::activeEntries(profile.nodes, profile.settings).size();
}

/* ---------------- 导入 ---------------- */

void App::importLinks(const std::string& text) {
    std::thread([this, text] {
        links::ParseResult parsed = links::parseMany(text);
        if (parsed.nodes.empty() && parsed.errors.empty()) {
            log("没解析出任何节点 —— 粘贴的内容里没有分享链接", LOG_WARN);
            return;
        }

        // 先取已有指纹和已占端口（短暂持锁）
        std::set<std::string> existing;
        std::vector<int> taken{kDefaultProxyPort};
        int cursor;
        std::string listen;
        {
            std::lock_guard<std::mutex> lk(mu);
            for (const Node& n : profile.nodes) {
                if (n.subId.empty()) existing.insert(n.srcKey);  // 只和本地节点去重
                taken.push_back(n.localPort);
            }
            cursor = profile.settings.basePort;
            listen = profile.settings.defaultListen;
        }

        int added = 0, updated = 0;
        std::vector<Node> fresh;
        std::vector<std::pair<std::string, Node>> updates;  // srcKey -> 新参数

        for (Node& n : parsed.nodes) {
            n.srcKey = links::fingerprint(n);
            if (existing.count(n.srcKey)) {
                updates.emplace_back(n.srcKey, n);
                ++updated;
                continue;
            }
            // 自动分配端口：既避开已有节点，也避开系统上别的程序（会做 bind 探测，所以在后台线程）
            if (cursor == kDefaultProxyPort) ++cursor;
            if (cursor > 65535) cursor = 10810;
            int port = core::freePort(cursor, taken, listen);
            taken.push_back(port);
            cursor = port + 1;

            n.id = util::randomId("n");
            n.localPort = port;
            n.localListen = listen;
            n.enabled = true;  // 新导入默认启用，省得再逐个勾
            std::string reason;
            n.supported = outbound::check(n, reason);
            n.reason = n.supported ? "" : reason;
            existing.insert(n.srcKey);
            fresh.push_back(n);
            ++added;
        }

        {
            std::lock_guard<std::mutex> lk(mu);
            // 重复导入：只更新连接参数，保留本地端口/启用状态/备注
            for (auto& up : updates) {
                for (Node& old : profile.nodes) {
                    if (!old.subId.empty() || old.srcKey != up.first) continue;
                    Node merged = up.second;
                    merged.id = old.id;
                    merged.srcKey = old.srcKey;
                    merged.localPort = old.localPort;
                    merged.localListen = old.localListen;
                    merged.localAuth = old.localAuth;
                    merged.enabled = old.enabled;
                    merged.remark = old.remark;
                    std::string reason;
                    merged.supported = outbound::check(merged, reason);
                    merged.reason = merged.supported ? "" : reason;
                    old = merged;
                    break;
                }
            }
            for (Node& n : fresh) profile.nodes.push_back(n);
            store::ensureDefaultNode(profile);
        }
        markDirty();

        log("已导入并保存：新增 " + std::to_string(added) + " 条" +
                (updated ? "，已存在并更新 " + std::to_string(updated) + " 条" : ""),
            added || updated ? LOG_OK : LOG_WARN);
        for (const Node& n : fresh) {
            log("    " + std::to_string(n.localPort) + "  ->  " + n.name +
                    (n.supported ? "" : "（用不了：" + n.reason + "）"),
                LOG_DIM);
        }
        for (const auto& e : parsed.errors) log("    x " + e.line + " —— " + e.error, LOG_ERR);
        if (added && !proc.running()) log("端口已自动分配，点「启动」即可生效。", LOG_DIM);
    }).detach();
}

void App::importFromClipboard(void* hwndRaw) {
    HWND hwnd = (HWND)hwndRaw;
    if (!OpenClipboard(hwnd)) {
        log("打不开剪贴板（别的程序正占着）", LOG_WARN);
        return;
    }
    std::string text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* w = (const wchar_t*)GlobalLock(h)) {
            text = util::toUtf8(w);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();

    if (util::trim(text).empty()) {
        log("剪贴板是空的 —— 先去复制几条分享链接", LOG_WARN);
        return;
    }
    if (!links::looksLikeLinks(text)) {
        log("剪贴板里没有分享链接（支持 vmess:// vless:// trojan:// hysteria2:// ss://）",
            LOG_WARN);
        return;
    }
    importLinks(text);
}

/* ---------------- 订阅 ---------------- */

std::string App::addSubscription(const std::string& name, const std::string& url, bool viaProxy) {
    Subscription sub;
    sub.id = util::randomId("s");
    sub.url = util::trim(url);
    sub.name = util::trim(name);
    sub.viaProxy = viaProxy;
    {
        std::lock_guard<std::mutex> lk(mu);
        profile.subscriptions.push_back(sub);
    }
    markDirty(false);
    log("已添加订阅「" + (sub.name.empty() ? subscription::nameFromUrl(sub.url) : sub.name) + "」",
        LOG_OK);
    updateSubscriptions({sub.id});
    return sub.id;
}

void App::editSubscription(const std::string& id, const std::string& name, const std::string& url,
                           bool viaProxy) {
    {
        std::lock_guard<std::mutex> lk(mu);
        for (Subscription& sub : profile.subscriptions) {
            if (sub.id != id) continue;
            sub.name = util::trim(name);
            sub.url = util::trim(url);
            sub.viaProxy = viaProxy;
        }
    }
    markDirty(false);
}

void App::deleteSubscription(const std::string& id) {
    std::string name;
    int removed = 0;
    bool affectsCore = false;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto& subs = profile.subscriptions;
        auto it = std::find_if(subs.begin(), subs.end(),
                               [&](const Subscription& s) { return s.id == id; });
        if (it == subs.end()) return;
        name = it->name.empty() ? subscription::nameFromUrl(it->url) : it->name;
        subs.erase(it);
        auto& nodes = profile.nodes;
        for (const Node& n : nodes) {
            if (n.subId != id) continue;
            if (n.enabled || n.id == profile.settings.defaultNodeId) affectsCore = true;
            probes.erase(n.id);
            speeds.erase(n.id);
            downloadSpeeds.erase(n.id);
            ++removed;
        }
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                                   [&](const Node& n) { return n.subId == id; }),
                    nodes.end());
        store::ensureDefaultNode(profile);
    }
    markDirty(affectsCore);
    log("已删除订阅「" + name + "」及其 " + std::to_string(removed) + " 个节点", LOG_OK);
}

void App::updateSubscriptions(const std::vector<std::string>& ids) {
    if (subUpdating.exchange(true)) {
        log("已有订阅正在更新，请稍候…", LOG_WARN);
        return;
    }
    if (subWorker.joinable()) subWorker.join();
    subWorker = std::thread([this, ids] {
        std::vector<std::string> todo = ids;
        {
            std::lock_guard<std::mutex> lk(mu);
            if (todo.empty())
                for (const Subscription& sub : profile.subscriptions) todo.push_back(sub.id);
            for (Subscription& sub : profile.subscriptions)
                if (std::find(todo.begin(), todo.end(), sub.id) != todo.end()) sub.updating = true;
        }
        if (todo.empty()) log("还没有订阅 —— 先点「添加订阅」", LOG_WARN);

        for (const std::string& sid : todo) {
            if (quitRequested) break;
            // ---- 1. 取订阅参数和代理信息 ----
            Subscription sub;
            bool found = false;
            std::string proxyListen;
            Auth proxyAuth;
            {
                std::lock_guard<std::mutex> lk(mu);
                for (const Subscription& s : profile.subscriptions)
                    if (s.id == sid) {
                        sub = s;
                        found = true;
                    }
                proxyListen = runningDefaultListen.empty() ? profile.settings.defaultProxyListen
                                                           : runningDefaultListen;
                proxyAuth = profile.settings.defaultProxyAuth;
            }
            if (!found) continue;
            std::string label = sub.name.empty() ? subscription::nameFromUrl(sub.url) : sub.name;
            const auto finish = [&](const std::string& error) {
                std::lock_guard<std::mutex> lk(mu);
                for (Subscription& s : profile.subscriptions)
                    if (s.id == sid) {
                        s.updating = false;
                        s.lastError = error;
                    }
            };

            int proxyPort = 0;
            if (sub.viaProxy) {
                if (proc.running()) proxyPort = kDefaultProxyPort;
                else log("订阅「" + label + "」设为经代理更新，但内核没在运行，改为直连", LOG_WARN);
            }
            log("正在更新订阅「" + label + "」" + (proxyPort ? "（经 10808 代理）" : "") + " …",
                LOG_DIM);

            // ---- 2. 下载 + 解码 + 解析（不持锁） ----
            const probe::FetchResult fr =
                probe::fetchUrl(sub.url, proxyListen, proxyPort, proxyAuth, 20000);
            if (!fr.ok) {
                log("  × 订阅「" + label + "」下载失败：" + fr.error, LOG_ERR);
                finish(fr.error);
                continue;
            }
            std::string text, err;
            if (!subscription::decodeBody(fr.body, text, err)) {
                log("  × 订阅「" + label + "」：" + err, LOG_ERR);
                finish(err);
                continue;
            }
            links::ParseResult parsed = links::parseMany(text);
            if (parsed.nodes.empty()) {
                err = "没有解析出任何节点";
                log("  × 订阅「" + label + "」：" + err + "，保留原有节点", LOG_ERR);
                finish(err);
                continue;
            }

            // 订阅内去重（保留首次出现的顺序）
            std::vector<Node> incoming;
            {
                std::set<std::string> seen;
                for (Node& n : parsed.nodes) {
                    n.srcKey = links::fingerprint(n);
                    if (seen.insert(n.srcKey).second) incoming.push_back(std::move(n));
                }
            }

            // ---- 3. 为新节点预分配端口（bind 探测，不持锁） ----
            std::set<std::string> oldKeys;
            std::vector<int> taken{kDefaultProxyPort};
            int cursor;
            std::string listen;
            {
                std::lock_guard<std::mutex> lk(mu);
                for (const Node& n : profile.nodes) {
                    if (n.subId == sid) oldKeys.insert(n.srcKey);
                    taken.push_back(n.localPort);
                }
                cursor = profile.settings.basePort;
                listen = profile.settings.defaultListen;
            }
            std::map<std::string, int> plannedPort;
            for (const Node& n : incoming) {
                if (oldKeys.count(n.srcKey)) continue;
                if (cursor == kDefaultProxyPort) ++cursor;
                if (cursor > 65535) cursor = 10810;
                const int port = core::freePort(cursor, taken, listen);
                taken.push_back(port);
                cursor = port + 1;
                plannedPort[n.srcKey] = port;
            }

            // ---- 4. 合并：保留已有节点的本地端口/启用/备注，移除订阅里已没有的 ----
            int added = 0, updated = 0, removed = 0;
            bool affectsCore = false;
            bool applied = false;
            {
                std::lock_guard<std::mutex> lk(mu);
                Subscription* live = nullptr;
                for (Subscription& s : profile.subscriptions)
                    if (s.id == sid) live = &s;
                if (live) {
                    std::map<std::string, Node> old;
                    std::set<int> used{kDefaultProxyPort};
                    std::vector<Node> others;
                    size_t insertAt = SIZE_MAX;  // 订阅节点原来所在的位置
                    for (Node& n : profile.nodes) {
                        if (n.subId == sid) {
                            if (insertAt == SIZE_MAX) insertAt = others.size();
                            old.emplace(n.srcKey, n);
                        } else {
                            used.insert(n.localPort);
                            others.push_back(n);
                        }
                    }
                    if (insertAt == SIZE_MAX) insertAt = others.size();

                    std::vector<Node> fresh;
                    for (Node& n : incoming) {
                        auto it = old.find(n.srcKey);
                        if (it != old.end()) {
                            const Node& o = it->second;
                            n.id = o.id;
                            n.localPort = o.localPort;
                            n.localListen = o.localListen;
                            n.localAuth = o.localAuth;
                            n.enabled = o.enabled;
                            n.remark = o.remark;
                            if (n.enabled || n.id == profile.settings.defaultNodeId)
                                affectsCore = true;
                            old.erase(it);
                            ++updated;
                        } else {
                            n.id = util::randomId("n");
                            auto pp = plannedPort.find(n.srcKey);
                            int port = pp != plannedPort.end() ? pp->second : 0;
                            // 预分配期间端口被别处占了：退回不做 bind 探测的顺延分配
                            if (port <= 0 || used.count(port)) {
                                port = cursor;
                                while (used.count(port)) port = port % 65535 + 1;
                                cursor = port + 1;
                            }
                            n.localPort = port;
                            n.localListen = listen;
                            n.enabled = false;  // 订阅节点往往很多，默认不开独立端口
                            ++added;
                        }
                        used.insert(n.localPort);
                        n.subId = sid;
                        std::string reason;
                        n.supported = outbound::check(n, reason);
                        n.reason = n.supported ? "" : reason;
                        fresh.push_back(std::move(n));
                    }
                    for (const auto& kv : old) {  // 订阅里已经没有的节点
                        if (kv.second.enabled || kv.second.id == profile.settings.defaultNodeId)
                            affectsCore = true;
                        probes.erase(kv.second.id);
                        speeds.erase(kv.second.id);
                        downloadSpeeds.erase(kv.second.id);
                        ++removed;
                    }
                    others.insert(others.begin() + (std::ptrdiff_t)insertAt,
                                  std::make_move_iterator(fresh.begin()),
                                  std::make_move_iterator(fresh.end()));
                    profile.nodes = std::move(others);
                    const std::string prevDefault = profile.settings.defaultNodeId;
                    store::ensureDefaultNode(profile);
                    if (profile.settings.defaultNodeId != prevDefault) affectsCore = true;

                    live->updating = false;
                    live->lastError.clear();
                    live->updatedAt = (long long)time(nullptr);
                    live->upload = live->download = live->total = live->expire = 0;
                    if (!fr.userInfo.empty()) subscription::parseUserInfo(fr.userInfo, *live);
                    if (live->name.empty()) {
                        const std::string title = subscription::parseProfileTitle(fr.profileTitle);
                        live->name = title.empty() ? subscription::nameFromUrl(live->url) : title;
                    }
                    label = live->name;
                    applied = true;
                }
            }
            if (!applied) continue;  // 更新途中订阅被删了
            markDirty(affectsCore);

            log("  √ 订阅「" + label + "」：共 " + std::to_string(incoming.size()) + " 个节点，新增 " +
                    std::to_string(added) + "，更新 " + std::to_string(updated) + "，移除 " +
                    std::to_string(removed),
                LOG_OK);
            if (!parsed.errors.empty())
                log("    有 " + std::to_string(parsed.errors.size()) + " 行无法识别，已跳过",
                    LOG_WARN);
            if (added) log("    新节点默认未启用独立端口，可选中后右键「启用所选独立端口」", LOG_DIM);
        }
        {
            std::lock_guard<std::mutex> lk(mu);
            for (Subscription& s : profile.subscriptions) s.updating = false;
        }
        subUpdating = false;
    });
}

/* ---------------- 内核 ---------------- */

bool App::doStart(bool restart, bool automatic) {
    config::Result gen;
    Settings settings;
    std::wstring previousExe;
    bool hasDefault;
    {
        std::lock_guard<std::mutex> lk(mu);
        settings = profile.settings;
        hasDefault = config::defaultNode(profile.nodes, settings) != nullptr;
        gen = config::generate(profile.nodes, settings);
        previousExe = coreExe;
    }
    if (automatic && restart && !hasDefault) {
        proc.stop();
        log("已没有可用节点，sing-box 已停止", LOG_WARN);
        return true;
    }
    for (const auto& w : gen.warnings) log("! " + w, LOG_WARN);
    if (!gen.ok) {
        for (const auto& e : gen.errors) log("x " + e, LOG_ERR);
        return false;
    }

    const core::Resolved resolved = core::resolveExe(settings, appDir);
    if (!resolved.error.empty()) log(resolved.error, LOG_ERR);
    const std::string configText = gen.config.dump(2) + "\n";
    const bool wasRunning = proc.running();
    if (!restart && wasRunning) {
        log("sing-box 已在运行", LOG_DIM);
        return true;
    }
    std::string previousConfig;
    if (restart && wasRunning && !util::readFile(configPath, previousConfig)) {
        log("无法读取当前的 config.json，已保留正在运行的内核", LOG_ERR);
        return false;
    }
    if (automatic && wasRunning && configText == previousConfig && resolved.path == previousExe)
        return true;
    if (!wasRunning) {
        for (const auto& entry : gen.summary) {
            if (core::portInUse(entry.listen, entry.port))
                log("! 端口 " + entry.listen + ":" + std::to_string(entry.port) +
                        " 已被其它程序占用，启动会失败", LOG_WARN);
        }
    }
    if (!util::writeFileAtomic(configPath, configText)) {
        log("x 写入 config.json 失败", LOG_ERR);
        return false;
    }

    std::string err;
    if (automatic) log("配置已更新，正在校验并自动重启 sing-box", LOG_DIM);
    if (!proc.start(resolved.path, configPath, dataDir, err, restart)) {
        log("x " + err, LOG_ERR);
        if (restart && wasRunning) {
            if (!util::writeFileAtomic(configPath, previousConfig)) {
                log("x 恢复上一次的 config.json 失败", LOG_ERR);
            } else if (!proc.running()) {
                std::string restoreError;
                if (proc.start(previousExe, configPath, dataDir, restoreError))
                    log("已用上一次的配置恢复 sing-box", LOG_WARN);
                else
                    log("x 恢复上一次的配置后启动失败：" + restoreError, LOG_ERR);
            }
        }
        // sing-box 的端口占用报错是英文的，补一句中文提示
        std::lock_guard<std::mutex> lk(mu);
        int remaining = 12;
        for (auto it = coreLogs.rbegin(); it != coreLogs.rend() && remaining > 0;
             ++it, --remaining) {
            size_t pos = it->text.find("listen tcp ");
            if (pos != std::string::npos && it->text.find(": bind") != std::string::npos) {
                std::string tail = it->text.substr(pos + 11);
                size_t sp = tail.find(':');
                size_t sp2 = tail.find(':', sp + 1);
                if (sp2 != std::string::npos) {
                    panelLogs.push_back({util::nowClock(),
                                         "-> 端口 " + tail.substr(0, sp2) +
                                             " 已被其它程序占用，把这个节点的端口改掉再启动",
                                         LOG_WARN});
                }
                break;
            }
        }
        return false;
    }

    {
        std::lock_guard<std::mutex> lk(mu);
        runningDefaultListen = hasDefault ? gen.summary.front().listen : "";
    }
    if (resolved.path != previousExe) {
        const std::string version = core::version(resolved.path);
        std::lock_guard<std::mutex> lk(mu);
        coreExe = resolved.path;
        coreFrom = resolved.from;
        coreVersion = version;
        coreTried = resolved.tried;
    }
    log("已启动 sing-box (PID " + std::to_string((int)proc.pid()) + ")，" +
            std::to_string(gen.summary.size()) + " 个端口：",
        LOG_OK);
    for (const auto& s : gen.summary) {
        log("    " + s.listen + ":" + std::to_string(s.port) + "  ->  " +
                (s.remark.empty() ? "" : s.remark + " / ") + s.node,
            LOG_DIM);
    }
    return true;
}

void App::startCore() {
    applyCore(false);
}

void App::applyCore(bool restart, bool automatic) {
    if (busy.exchange(true)) return;
    if (coreWorker.joinable()) coreWorker.join();
    coreChangedAt = 0;
    coreConfigFailed = false;
    coreWorker = std::thread([this, restart, automatic] {
        coreConfigFailed = !doStart(restart, automatic);
        busy = false;
    });
}

void App::stopCore() {
    if (busy.exchange(true)) return;
    if (coreWorker.joinable()) coreWorker.join();
    coreChangedAt = 0;
    coreWorker = std::thread([this] {
        if (!proc.running()) {
            log("sing-box 本来就没在运行", LOG_DIM);
        } else {
            proc.stop();
            log("已停止 sing-box", LOG_OK);
        }
        coreConfigFailed = false;
        busy = false;
    });
}

void App::restartCore() {
    applyCore(true);
}

void App::configureSystemProxy() {
    if (busy || !proc.running()) {
        log("请先启动 sing-box，再配置系统代理", LOG_WARN);
        return;
    }
    std::string listen;
    {
        std::lock_guard<std::mutex> lk(mu);
        listen = runningDefaultListen;
    }
    const auto setting = system_proxy::local(listen, kDefaultProxyPort);
    if (listen.empty() || setting.server.empty()) {
        log("默认代理的监听地址不可用", LOG_WARN);
        return;
    }
    system_proxy::Settings current;
    auto error = system_proxy::read(current);
    if (error == 0) error = system_proxy::write(setting);
    systemProxyCheckedAt = -500;
    if (error != 0) {
        log("配置系统代理失败（Windows 错误 " + std::to_string(error) + "）", LOG_ERR);
        return;
    }
    if (!previousSystemProxy || !(current == appliedSystemProxy))
        previousSystemProxy = current;
    appliedSystemProxy = setting;
    systemProxyCorePid = proc.pid();
    log("已配置系统代理 " + util::toUtf8(setting.server), LOG_OK);
}

void App::clearSystemProxy() {
    const auto error = system_proxy::write(system_proxy::direct());
    systemProxyCheckedAt = -500;
    if (error != 0) {
        log("清除系统代理失败（Windows 错误 " + std::to_string(error) + "）", LOG_ERR);
        return;
    }
    previousSystemProxy.reset();
    log("已清除系统代理", LOG_OK);
}

bool App::systemProxyEnabled() {
    const auto now = util::nowMs();
    if (now - systemProxyCheckedAt < 500) return systemProxyOn;
    systemProxyCheckedAt = now;
    const bool running = proc.running();
    std::string listen;
    {
        std::lock_guard<std::mutex> lk(mu);
        listen = running && !runningDefaultListen.empty() ? runningDefaultListen
                                                          : profile.settings.defaultProxyListen;
    }
    systemProxyOn = system_proxy::isEnabledFor(system_proxy::local(listen, kDefaultProxyPort).server);
    return systemProxyOn;
}

void App::updateSystemProxy() {
    systemProxyCheckedAt = -500;
    systemProxyCorePid = proc.pid();
    if (!systemProxyCorePid) {
        restoreSystemProxy();
        return;
    }

    std::string listen;
    {
        std::lock_guard<std::mutex> lk(mu);
        listen = runningDefaultListen;
    }
    const auto setting = system_proxy::local(listen, kDefaultProxyPort);
    if (setting == appliedSystemProxy) return;
    if (listen.empty() || setting.server.empty()) {
        restoreSystemProxy();
        return;
    }

    system_proxy::Settings current;
    auto error = system_proxy::read(current);
    if (error == 0 && !(current == appliedSystemProxy)) {
        previousSystemProxy.reset();
        return;
    }
    if (error == 0) error = system_proxy::write(setting);
    if (error != 0) {
        log("更新系统代理失败（Windows 错误 " + std::to_string(error) + "）", LOG_ERR);
        restoreSystemProxy();
        return;
    }
    appliedSystemProxy = setting;
    log("系统代理已切换至 " + util::toUtf8(setting.server), LOG_OK);
}

void App::restoreSystemProxy() {
    if (!previousSystemProxy) return;
    systemProxyCheckedAt = -500;
    system_proxy::Settings current;
    auto error = system_proxy::read(current);
    if (error == 0 && current == appliedSystemProxy) {
        error = system_proxy::write(*previousSystemProxy);
        if (error == 0) log("已恢复启用前的系统代理配置", LOG_OK);
    }
    if (error != 0) {
        log("恢复系统代理失败（Windows 错误 " + std::to_string(error) + "）", LOG_ERR);
        return;
    }
    previousSystemProxy.reset();
}

/* ---------------- 出口探测 ---------------- */

void App::probeNodes(const std::vector<std::string>& ids) {
    if (busy || coreConfigPending() || coreConfigFailed) return;
    if (!proc.running()) {
        log("sing-box 没在运行，先启动再测", LOG_WARN);
        return;
    }
    if (probing.exchange(true)) return;

    if (probeWorker.joinable()) probeWorker.join();
    probeWorker = std::thread([this, ids] {
        const std::set<std::string> want(ids.begin(), ids.end());
        std::vector<Entry> entries;
        std::string url, speedUrl, latencyMode;
        int timeoutMs, speedTimeoutMs;
        {
            std::lock_guard<std::mutex> lk(mu);
            // 默认入站优先，每个节点只在列表里显示一份测试结果。
            std::set<std::string> seen;
            for (Entry& e : config::activeEntries(profile.nodes, profile.settings))
                if ((want.empty() || want.count(e.node.id)) && seen.insert(e.node.id).second)
                    entries.push_back(std::move(e));
            url = profile.settings.probeUrl;
            timeoutMs = profile.settings.probeTimeoutMs;
            speedUrl = profile.settings.speedTestUrl;
            speedTimeoutMs = profile.settings.speedTestTimeoutMs;
            latencyMode = profile.settings.latencyMode;
            if (want.empty()) probes.clear();  // 全测才清空；单测只覆盖这几行
            for (const Entry& e : entries) probes[e.node.id] = ProbeResult();  // done=false＝测试中
        }
        if (entries.empty()) {
            log("所选节点都没有生效的本地端口，没东西可测", LOG_WARN);
            probing = false;
            return;
        }
        log("开始测试 " + std::to_string(entries.size()) + " 个端口的出口 IP …");

        const auto runBatch = [&](size_t count, const auto& run) {
            constexpr size_t kConcurrency = 5;
            std::atomic<size_t> next{0};
            std::vector<std::thread> workers;
            for (size_t w = 0; w < std::min(kConcurrency, count); ++w) {
                workers.emplace_back([&] {
                    while (!quitRequested) {
                        const size_t i = next++;
                        if (i >= count) return;
                        run(i);
                    }
                });
            }
            for (auto& worker : workers) worker.join();
        };
        runBatch(entries.size(), [&](size_t i) {
            const Entry& e = entries[i];
            ProbeResult r = probe::one(e.listen, e.port, url, e.auth, timeoutMs);
            if (r.ok) {
                const auto measureRealDelay = [&]() {
                    SpeedResult lat =
                        probe::speedOne(e.listen, e.port, speedUrl, e.auth, speedTimeoutMs);
                    if (!lat.ok && speedUrl != "http://cp.cloudflare.com/generate_204")
                        lat = probe::speedOne(e.listen, e.port,
                                              "http://cp.cloudflare.com/generate_204", e.auth,
                                              speedTimeoutMs);
                    if (lat.ok) {
                        r.ms = lat.ms;
                        r.tcpLatency = false;
                    }
                };
                if (latencyMode == "tcp") {
                    SpeedResult tcp =
                        probe::tcpPingOne(e.node.server, e.node.port, std::min(speedTimeoutMs, 4000));
                    if (tcp.ok) {
                        r.ms = tcp.ms;
                        r.tcpLatency = true;
                    } else {
                        // UDP 协议节点（如 Hysteria2）TCP 握手不通时自动回退真连接延迟
                        measureRealDelay();
                    }
                } else {
                    measureRealDelay();
                }
            }
            {
                std::lock_guard<std::mutex> lk(mu);
                probes[e.node.id] = r;
            }
            const std::string label = std::to_string(e.port) + " " +
                                      (e.node.remark.empty() ? e.node.name : e.node.remark);
            if (r.ok) {
                std::string where = r.countryCode;
                if (!r.city.empty()) where += " " + r.city;
                std::string attr;
                if (r.quality.type == IpQuality::Type::Residential) attr += " 住宅";
                else if (r.quality.type == IpQuality::Type::Datacenter) attr += " 机房";
                if (r.quality.broadcast) attr += *r.quality.broadcast ? " 广播" : " 原生";
                if (r.quality.fraudScore) attr += " 风险" + std::to_string(*r.quality.fraudScore);
                log("  √ " + label + "  出口 " + r.ip + " " + where + attr + "  " +
                        std::to_string(r.ms) + "ms",
                    LOG_OK);
            } else {
                log("  × " + label + "  " + r.error, LOG_ERR);
            }
        });

        // 统计（只统计本轮测的这些）
        std::map<std::string, int> ipCount;
        int okCount = 0;
        {
            std::lock_guard<std::mutex> lk(mu);
            for (const Entry& e : entries) {
                auto it = probes.find(e.node.id);
                if (it != probes.end() && it->second.done && it->second.ok &&
                    !it->second.ip.empty()) {
                    ++ipCount[it->second.ip];
                    ++okCount;
                }
            }
        }
        int dup = okCount - (int)ipCount.size();
        log("测完：" + std::to_string(okCount) + "/" + std::to_string(entries.size()) +
                " 个端口可用，" + std::to_string(ipCount.size()) + " 个不同出口 IP",
            okCount ? LOG_OK : LOG_WARN);
        if (dup > 0)
            log("注意：有 " + std::to_string(dup) +
                    " 个端口的出口 IP 和别的端口相同（可能是同一台机器的不同节点）",
                LOG_WARN);
        probing = false;
    });
}

void App::speedTestNodes(const std::vector<std::string>& ids) {
    if (busy || coreConfigPending() || coreConfigFailed) return;
    if (!proc.running()) {
        log("sing-box 没在运行，先启动再测速", LOG_WARN);
        return;
    }
    if (speedTesting.exchange(true)) return;

    if (speedWorker.joinable()) speedWorker.join();
    speedWorker = std::thread([this, ids] {
        const std::set<std::string> want(ids.begin(), ids.end());
        std::vector<Entry> entries;
        std::string url;
        int timeoutMs;
        {
            std::lock_guard<std::mutex> lk(mu);
            std::set<std::string> seen;
            for (Entry& e : config::activeEntries(profile.nodes, profile.settings))
                if ((want.empty() || want.count(e.node.id)) && seen.insert(e.node.id).second)
                    entries.push_back(std::move(e));
            url = profile.settings.speedTestUrl;
            timeoutMs = profile.settings.speedTestTimeoutMs;
            if (want.empty()) speeds.clear();
            for (const Entry& e : entries) speeds[e.node.id] = SpeedResult();  // done=false＝测速中
        }
        if (entries.empty()) {
            log("所选节点都没有生效的本地端口，没东西可测速", LOG_WARN);
            speedTesting = false;
            return;
        }
        log("开始真连接测速（" + std::to_string(entries.size()) + " 个端口）…");

        constexpr size_t kConcurrency = 8;
        std::atomic<size_t> next{0};
        std::vector<std::thread> workers;
        const size_t nWorkers = std::min(kConcurrency, entries.size());
        for (size_t w = 0; w < nWorkers; ++w) {
            workers.emplace_back([&] {
                while (!quitRequested) {
                    const size_t i = next++;
                    if (i >= entries.size()) return;
                    const Entry& e = entries[i];
                    SpeedResult r = probe::speedOne(e.listen, e.port, url, e.auth, timeoutMs);
                    {
                        std::lock_guard<std::mutex> lk(mu);
                        speeds[e.node.id] = r;
                    }
                    const std::string label =
                        std::to_string(e.port) + " " +
                        (e.node.remark.empty() ? e.node.name : e.node.remark);
                    if (r.ok) {
                        log("  ⚡ " + label + "  " + std::to_string(r.ms) + " ms", LOG_OK);
                    } else {
                        log("  × " + label + "  " + r.error, LOG_ERR);
                    }
                }
            });
        }
        for (auto& worker : workers) worker.join();

        int okCount = 0;
        int bestMs = -1;
        std::string bestLabel;
        {
            std::lock_guard<std::mutex> lk(mu);
            for (const Entry& e : entries) {
                auto it = speeds.find(e.node.id);
                if (it != speeds.end() && it->second.done && it->second.ok) {
                    ++okCount;
                    if (bestMs < 0 || it->second.ms < bestMs) {
                        bestMs = it->second.ms;
                        bestLabel = e.node.remark.empty() ? e.node.name : e.node.remark;
                    }
                }
            }
        }
        std::string summary = "测速完成：" + std::to_string(okCount) + "/" +
                              std::to_string(entries.size()) + " 个节点连通";
        if (bestMs >= 0)
            summary += "，最快「" + bestLabel + "」(" + std::to_string(bestMs) + " ms)";
        log(summary, okCount ? LOG_OK : LOG_WARN);
        speedTesting = false;
    });
}

void App::downloadSpeedTestNodes(const std::vector<std::string>& ids) {
    if (busy || coreConfigPending() || coreConfigFailed) return;
    if (!proc.running()) {
        log("sing-box 没在运行，先启动再测速", LOG_WARN);
        return;
    }
    if (downloadSpeedTesting.exchange(true)) {
        log("已有峰值下载测速正在进行，请稍候…", LOG_WARN);
        return;
    }

    if (downloadSpeedWorker.joinable()) downloadSpeedWorker.join();
    downloadSpeedCancel = false;
    downloadSpeedWorker = std::thread([this, ids] {
        const std::set<std::string> want(ids.begin(), ids.end());
        std::vector<Entry> entries;
        std::string url;
        int maxMs;
        {
            std::lock_guard<std::mutex> lk(mu);
            std::set<std::string> seen;
            for (Entry& e : config::activeEntries(profile.nodes, profile.settings))
                if ((want.empty() || want.count(e.node.id)) && seen.insert(e.node.id).second)
                    entries.push_back(std::move(e));
            url = profile.settings.downloadSpeedUrl;
            maxMs = profile.settings.downloadSpeedMaxMs;
            if (want.empty()) downloadSpeeds.clear();
            for (const Entry& e : entries)
                downloadSpeeds[e.node.id] = DownloadSpeedResult();  // done=false＝测速中
        }
        if (entries.empty()) {
            log("所选节点都没有生效的本地端口，没东西可测速", LOG_WARN);
            downloadSpeedTesting = false;
            return;
        }
        log("开始峰值下载测速（" + std::to_string(entries.size()) + " 个节点，MB/s）…");

        int okCount = 0;
        double bestPeak = -1.0;
        std::string bestLabel;
        bool cancelled = false;
        for (size_t idx = 0; idx < entries.size(); ++idx) {
            if (quitRequested || downloadSpeedCancel) {
                cancelled = true;
                std::lock_guard<std::mutex> lk(mu);
                for (size_t j = idx; j < entries.size(); ++j)
                    downloadSpeeds.erase(entries[j].node.id);
                break;
            }
            const Entry& e = entries[idx];
            const std::string nodeId = e.node.id;
            const std::string label =
                std::to_string(e.port) + " " +
                (e.node.remark.empty() ? e.node.name : e.node.remark);
            DownloadSpeedResult r = probe::downloadSpeedOne(
                e.listen, e.port, url, e.auth, maxMs, &downloadSpeedCancel,
                [this, nodeId](double curMBps, double peakMBps, size_t bytes) {
                    std::lock_guard<std::mutex> lk(mu);
                    auto& dst = downloadSpeeds[nodeId];
                    dst.done = false;
                    dst.currentMBps = curMBps;
                    dst.peakMBps = peakMBps;
                    dst.bytes = bytes;
                });
            if (downloadSpeedCancel && !r.ok) {
                cancelled = true;
                std::lock_guard<std::mutex> lk(mu);
                for (size_t j = idx; j < entries.size(); ++j)
                    downloadSpeeds.erase(entries[j].node.id);
                break;
            }
            {
                std::lock_guard<std::mutex> lk(mu);
                downloadSpeeds[nodeId] = r;
            }
            if (r.ok) {
                ++okCount;
                if (r.peakMBps > bestPeak) {
                    bestPeak = r.peakMBps;
                    bestLabel = e.node.remark.empty() ? e.node.name : e.node.remark;
                }
                char buf[160];
                snprintf(buf, sizeof(buf), "  ⚡ %s  峰值 %.2f MB/s（平均 %.2f MB/s，%.1fs）",
                         label.c_str(), r.peakMBps, r.avgMBps, r.ms / 1000.0);
                log(buf, LOG_OK);
            } else {
                log("  × " + label + "  峰值测速失败：" + r.error, LOG_ERR);
            }
        }
        if (cancelled) {
            log("已停止峰值下载测速", LOG_WARN);
        } else if (entries.size() > 1) {
            char buf[200];
            if (bestPeak >= 0.0)
                snprintf(buf, sizeof(buf),
                         "峰值测速完成：%d/%zu 个节点测通，最快「%s」(%.2f MB/s)", okCount,
                         entries.size(), bestLabel.c_str(), bestPeak);
            else
                snprintf(buf, sizeof(buf), "峰值测速完成：0/%zu 个节点测通", entries.size());
            log(buf, okCount ? LOG_OK : LOG_WARN);
        }
        downloadSpeedTesting = false;
    });
}

void App::copyTextToClipboard(const std::string& text, const std::string& okLog, void* hwndRaw) {
    if (text.empty()) return;
    if (!writeClipboard(text, (HWND)hwndRaw)) {
        log("写剪贴板失败（别的程序正占着）", LOG_WARN);
        return;
    }
    if (!okLog.empty()) log(okLog, LOG_OK);
}

/* ---------------- 节点操作 ---------------- */
// 注意：log() 自己也要锁 mu，所以日志一律在解锁之后写

void App::deleteNodes(const std::vector<std::string>& ids) {
    const std::set<std::string> del(ids.begin(), ids.end());
    std::vector<std::string> names;
    {
        std::lock_guard<std::mutex> lk(mu);
        auto& nodes = profile.nodes;
        for (const Node& n : nodes)
            if (del.count(n.id)) names.push_back(n.remark.empty() ? n.name : n.remark);
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(),
                                   [&](const Node& n) { return del.count(n.id) > 0; }),
                    nodes.end());
        store::ensureDefaultNode(profile);
        for (const auto& id : ids) {
            probes.erase(id);
            speeds.erase(id);
            downloadSpeeds.erase(id);
        }
    }
    if (names.empty()) return;
    markDirty();
    if (names.size() == 1)
        log("已删除节点「" + names[0] + "」", LOG_OK);
    else
        log("已删除 " + std::to_string(names.size()) + " 个节点", LOG_OK);
}

void App::setEnabledFor(const std::vector<std::string>& ids, bool on) {
    const std::set<std::string> want(ids.begin(), ids.end());
    int changed = 0, skipped = 0;
    {
        std::lock_guard<std::mutex> lk(mu);
        for (Node& n : profile.nodes) {
            if (!want.count(n.id)) continue;
            if (on && !n.supported) {
                ++skipped;
                continue;
            }
            if (n.enabled != on) {
                n.enabled = on;
                ++changed;
            }
        }
    }
    if (changed) markDirty();
    log((on ? "已启用 " : "已停用 ") + std::to_string(changed) + " 个节点" +
            (skipped ? "（" + std::to_string(skipped) + " 个不可用，跳过）" : ""),
        LOG_OK);
}

void App::copyLinksToClipboard(const std::vector<std::string>& ids, void* hwndRaw) {
    const std::set<std::string> want(ids.begin(), ids.end());
    std::string text;
    int count = 0, skipped = 0;
    {
        std::lock_guard<std::mutex> lk(mu);
        for (const Node& n : profile.nodes) {  // 按列表顺序输出
            if (!want.count(n.id)) continue;
            std::string link = links::toShareLink(n);
            if (link.empty()) {
                ++skipped;
                continue;
            }
            if (count++) text += "\r\n";
            text += link;
        }
    }
    if (count == 0) {
        log("所选节点的协议不支持导出分享链接", LOG_WARN);
        return;
    }

    if (!writeClipboard(text, (HWND)hwndRaw)) {
        log("写剪贴板失败（别的程序正占着）", LOG_WARN);
        return;
    }
    log("已复制 " + std::to_string(count) + " 条分享链接到剪贴板" +
            (skipped ? "（" + std::to_string(skipped) + " 条协议不支持导出）" : ""),
        LOG_OK);
}

void App::copyProbeCommandToClipboard(const std::string& id, void* hwndRaw) {
    std::string cmd;
    {
        std::lock_guard<std::mutex> lk(mu);
        for (const Entry& entry : config::activeEntries(profile.nodes, profile.settings)) {
            if (entry.node.id != id || !entry.node.supported) continue;
            cmd = probe::curlCommand(entry, profile.settings.probeUrl);
            break;
        }
    }
    if (cmd.empty()) {
        log("无法生成出口测试命令，请检查节点的本地端口、监听地址和 HTTP 探测地址", LOG_WARN);
        return;
    }
    if (!writeClipboard(cmd, (HWND)hwndRaw)) {
        log("写剪贴板失败（别的程序正占着）", LOG_WARN);
        return;
    }
    log("已复制出口测试 curl 命令到剪贴板", LOG_OK);
}
