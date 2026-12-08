# singbox-multiport-gui

基于 sing-box 的 Windows 多端口代理工具：**一个内核进程，多个本地 SOCKS5/HTTP 端口，每个端口固定走一个出口节点**。
原生 ImGui 界面，单文件便携版，带托盘和全局热键。

> 非官方第三方项目，与 SagerNet / sing-box 官方无关。

![界面截图](eg.png)

```
                        ┌──────────────── sing-box（单进程）────────────────┐
127.0.0.1:10808 ──────► │ 默认入口  ──┐                     ┌─► 当前默认节点   │
127.0.0.1:10810 ──────► │ in-10810  ──┤  route.rules        ├─► vless   香港   │
127.0.0.1:10811 ──────► │ in-10811  ──┤  按 inbound 定向    ├─► vmess   美国   │
127.0.0.1:10812 ──────► │ in-10812  ──┘                     └─► hy2     日本   │
                        └──────────────────────────────────────────────────┘
```

入站使用 `mixed`：同一个端口同时支持 SOCKS5 和 HTTP 代理。

## 下载

到 [Releases](../../releases) 下载 `singbox-multiport-gui-*-windows-amd64-portable.zip`，解压后双击
`singbox-multiport-gui.exe` 即可，内核已内置。

- 系统要求：Windows 10 / 11 x64
- 首次运行会把内置的 sing-box 释放到 exe 旁的 `data\core\`，节点和设置保存在 `data\profiles.json`，
  所以所在目录需要可写。迁移时连同 `data\profiles.json` 一起拷走即可
- 如果 exe 同目录或 `bin\` 下有 `sing-box.exe`，或者在设置里指定了内核路径，会优先使用它们
- exe 未签名，首次运行可能被 SmartScreen 拦截，点「更多信息 → 仍要运行」

## 用法

1. 复制分享链接，在窗口里按 **Ctrl+V** 导入，每条链接一行，端口自动分配
2. 勾选要启用独立端口的节点，点 **启动**
3. 点 **测出口**，确认每个端口的出口 IP 和地区

| 操作 | 说明 |
| --- | --- |
| **Home** / **End** | 显示/隐藏窗口 / 退出程序（全局热键，可在设置里修改） |
| 标题栏 × | 收进托盘，不退出 |
| 标题栏图钉 | 窗口置顶 |
| 托盘左键双击 / 右键 | 显示/隐藏 / 启动、停止、重启、测出口、系统代理、导入、退出 |
| **Ctrl+V** | 从剪贴板导入分享链接 |
| 单击 / Ctrl 单击 / Shift 单击 | 选中 / 加选 / 连续选；**Ctrl+A** 全选，**Esc** 取消 |
| 右键 | 对所选行批量操作：启用、停用、测试、复制分享链接、编辑、删除 |
| 双击行 | 设为 10808 的默认出口 |
| **Ctrl+C** / **Delete** | 复制所选行的分享链接 / 删除所选行 |

### 关于 Home / End 热键

默认热键不带修饰键，注册后会被本程序全局独占，其他程序里的 Home/End 会失效。
可在设置里改成 `Ctrl+Alt+H`、`Alt+Shift+Q`、`F9` 这类组合；留空表示不注册。修改后需要重启程序。

支持的键名：`Home End Insert Delete PgUp PgDn Space Esc Tab Up Down Left Right Pause ScrollLock F1-F24`、
单个字母和数字；修饰键 `Ctrl Alt Shift Win`。

## 默认代理与独立端口

- **10808** 是默认入口，指向当前默认节点。双击节点或右键「设为默认节点」切换
- 每个节点的**独立端口**通过行内开关启用，默认从 `10810` 起分配，导入时自动跳过已被占用的端口
- 工具栏的「系统代理」开关会把当前用户的系统代理指向 10808；停止内核或退出时恢复原来的设置
- 设置里可开启「开机启动」（写入 `HKCU\...\CurrentVersion\Run`）
- 监听地址可选 `127.0.0.1`、`0.0.0.0` 或本机局域网地址。**选非回环地址时务必设置认证**，否则同网段的人都能用
- 内核运行时修改配置，约 400 ms 后自动校验并重启内核；校验失败则保留当前运行的内核，原因见日志

## 导入节点

支持 `vmess://` `vless://` `trojan://` `hysteria2://` `hy2://` `ss://` 分享链接，一次可贴多条。
按连接参数去重：重复导入只更新连接参数，已配置的端口、备注、启用状态不变。

从 v2rayN 迁移：全选节点 → 右键「导出所选服务器为分享链接」→ 回到本程序按 Ctrl+V。

sing-box 不支持的节点会标明原因并禁止启用：

| 情况 | 原因 |
| --- | --- |
| `xhttp` / `splithttp` / `mKCP` 传输 | Xray 独有 |
| TCP + HTTP 伪装（`headerType: http`） | sing-box 不支持 |
| `flow` 不是 `xtls-rprx-vision` | sing-box 只支持 vision |
| `ssr://`、带 `plugin=` 的 `ss://` | 不支持 |

reality 受支持（含 `public_key` / `short_id` / uTLS 指纹）。

## 订阅

节点列表上方是分组栏：**全部 · 本地 · 订阅1 · 订阅2 …**。手动粘贴导入的节点归入「本地」，每个订阅单独一组。

- 点右侧 **＋ 添加订阅**，填订阅地址（名称可留空，会优先用机场返回的 `profile-title`，否则取域名）
- 支持明文或整体 base64 的分享链接列表（v2rayN / 通用格式）；Clash YAML、sing-box JSON 格式暂不支持
- **更新全部订阅**，或在订阅标签上右键：更新 / 编辑 / 复制订阅地址 / 删除
- 更新时按连接参数合并：已有节点保留本地端口、备注、启用状态；订阅里已下架的节点会被移除；解析失败时保留原有节点不动
- 订阅新增的节点**默认不启用**独立端口（订阅往往有几十个节点），切到该分组按 Ctrl+A 全选后右键「启用所选独立端口」即可
- 订阅地址被墙时可勾选「经代理更新」，内核运行时会通过默认代理 10808 拉取
- 鼠标悬停订阅标签可看上次更新时间、已用流量 / 总流量、到期时间（来自 `subscription-userinfo` 响应头）
- 删除订阅会一并删除其下所有节点

## 出口测试

测试结果显示出口 IP、延迟和国家，并优先通过 [IPPure](https://ippure.com) 查询 IP 类型（住宅/机房、原生/广播）
和欺诈评分；IPPure 不可用时回退到设置里的备用接口（默认 `ip-api.com`）。
延迟可选 TCP 握手延迟或 HTTP 真连接延迟。国旗图标来自 [Flagpedia](https://flagpedia.net/download/icons)。

## 使用端口

```bash
curl --socks5-hostname 127.0.0.1:10810 https://api.ipify.org   # SOCKS5
curl -x http://127.0.0.1:10810 https://api.ipify.org           # 同一端口，HTTP 代理
```

UDP 可用：`mixed` 入站支持 SOCKS5 UDP ASSOCIATE，vmess/vless 出站启用了 `packet_encoding: xudp`。

## 从源码构建

需要 [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases)（UCRT x86_64 版）。
编译器按以下顺序查找：环境变量 `CLANG` → `C:\llvm-mingw\bin\clang++.exe` → PATH 中的 `clang++.exe`。

```bat
build.bat                    :: 普通版 build\singbox-multiport-gui.exe（需要另外放 sing-box.exe）
build_portable.bat           :: 单文件便携版 build\portable\singbox-multiport-gui.exe
tools\build-unittest.bat && build\unittest.exe   :: 单元测试
```

便携版需要先把 [sing-box Release](https://github.com/SagerNet/sing-box/releases) 中 windows-amd64 包里的
`sing-box.exe` 和 `libcronet.dll` 放进 `build\`。生成的配置使用 sing-box **1.12+** 的语法。

> `.bat` 文件只用 ASCII 字符：cmd.exe 按系统代码页读取 .bat，UTF-8 中文会被当成命令执行。

### 发布

推送 `v*` 标签（如 `git tag v1.0.0 && git push origin v1.0.0`）后，GitHub Actions 会自动跑单元测试、下载
`.github/workflows/release.yml` 中指定版本的 sing-box、编译便携版，并把 zip 和 SHA256 发布到 Releases。

## 目录结构

```
src/
  main.cpp          窗口、DX11、托盘消息、全局热键、消息循环
  ui.cpp            ImGui 界面
  app.cpp           应用状态与动作，耗时操作放在工作线程
  core.cpp          内核定位 / 释放内置内核 / check / 启停 / 日志 / 端口探测
  probe.cpp         出口探测、IP 质量、测速
  config.cpp        sing-box 配置生成
  outbound.cpp      节点模型 -> sing-box 出站（含可用性判定）
  links.cpp         分享链接解析与节点指纹
  subscription.cpp  订阅内容解码、流量信息解析
  store.cpp         profiles.json 读写与端口分配
  system_proxy.cpp  Windows 系统代理
  startup.cpp       开机启动
  tray.cpp          托盘图标与菜单
  json.cpp util.cpp netinfo.cpp hotkey.cpp theme.cpp ...
third_party/        Dear ImGui、qrcodegen
tools/              单元测试
```

实现要点：

- 内核进程放进带 `KILL_ON_JOB_CLOSE` 的 Job 对象，主程序被强杀时 sing-box 也会退出，不残留端口
- 窗口隐藏时不渲染，消息循环改为等待消息，托盘常驻几乎不占 CPU/GPU
- 启停内核、配置校验、出口探测都在工作线程，界面不会卡住
- 静态链接，除系统组件外不依赖运行库

## 常见问题

**找不到 sing-box.exe？** 便携版无需处理；普通版需把它放到程序同目录，或在设置里填路径。
查找顺序：设置指定 → 程序同目录 → `bin\` → 内置内核 → PATH。

**端口起不来？** 启动前会预检端口，被占用会警告并在日志中指明端口。若 10808 被其他代理软件占用，请先释放。

**某个端口测不通？** 查看「sing-box 日志」：`i/o timeout` 或 `connectex` 通常是节点不可用；
`handshake failed`、`authentication failed` 一般是参数问题。

**DNS 会泄漏吗？** 不会。业务域名交给远端节点解析，本地 DNS 只用于解析节点服务器自己的域名。

## 安全

- `data\profiles.json` 含节点凭据（UUID、密码），不要分享整个 `data` 目录
- 代理端口默认只监听 `127.0.0.1`；改为 `0.0.0.0` 或局域网地址时务必配置认证
- 程序不监听任何管理端口（没有本地 HTTP 服务）

## 🌈 Community

[Linux.Do](https://linux.do) — 本项目非常认可 LinuxDo 社区！

## 许可证

[GPL-3.0](LICENSE)。第三方组件见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
