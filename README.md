# 终南山 · 江湖轮回（C++17 权威游戏与 AI Agent 网关服务端）

[![C++ Server CI](https://github.com/yuexihuanchen/jianghu-agent-town/actions/workflows/ci.yml/badge.svg)](https://github.com/yuexihuanchen/jianghu-agent-town/actions/workflows/ci.yml)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus)
![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)

**C++17 跨平台高并发权威服务端 + 异步 gRPC AI Agent 网关原型。** Linux 采用原生 `epoll + eventfd + signalfd` Reactor，Windows/macOS 复用同一核心状态机对接 `Boost.Asio`；C++ 端负责零拷贝协议帧解析、会话与单 IP 连接限流、超时提交门闩（`RequestControl`）、SQLite WAL 读写分离事务、FK 安全幂等重放、AOI 主动事件推送与工具权限裁决；Python Agent 通过非阻塞 `grpc::CompletionQueue` 提供 NPC 自由对话与结构化工具提议；Godot 4 负责 2D 呈现。

- **C++17 架构与性能优化详述**：[docs/architecture-cpp.md](docs/architecture-cpp.md) · [优化前后原始压测数据](benchmarks/runs/cpp-upgrade-linux-before-after.json)
- **核心亮点一览**：
  - **跨平台 Reactor + 边界防护**：零拷贝 `ByteBuffer`、`EPOLLRDHUP` 半关闭尾帧排空、`idle_fd_` 抵御 `EMFILE`、单 IP 限流与背压丢弃式 AOI `push_event()`。
  - **SQLite WAL + 语句缓存 + 读写分离**：只读连接池 `ReadPool` 与单写线程隔离、`CachedStatement` 预编译复用、稳态 `look` 快照零写盘；400 QPS 叠加慢聊天 P99 从 **39.70 ms → 2.94 ms（-92.6%）**，1,000 QPS 从 **648 QPS / 170.8 ms / 1,758 丢弃 → 1,000 QPS / 2.44 ms / 0 丢弃**，2,000 QPS 稳定达 **1,999.8 QPS（P99 2.56 ms）**。
  - **异步 gRPC `CompletionQueue` + `TryCancel()` 取消传播**：单 CQ 线程驱动 64 并发在途 RPC，80/96 人混合压测对话成功率从 **0/40（100% `busy`）→ 40/40、48/48（0 失败）**，16 人移动/快照 P99 分别提速 **70× / 220×**。
  - **模块化领域设计与质量门禁**：拆解单体服务为 `world_config` / `idempotency_store`（Schema v5 自动裁剪）/ `single_player_service` / `multiplayer_world`；补齐 6 套 C++ 单元测试（29 用例）、**ASan+LSan+UBSan（6/6 零泄漏）**、**TSan（6/6 零数据竞争）**、GitHub Actions CI 与 Docker 一键复现。

[C++ 服务端架构与压测](#服务端实现) · [江湖轮回多人玩法](#江湖轮回多人玩法) · [本地运行](#本地运行) · [Windows 试玩包](#windows-试玩包) · [使用自己的 AI 模型](#使用自己的-ai-模型) · [存档与验收](#存档与验收)

本仓库已将单人与多人统一为同一「江湖轮回」共享世界入口与角色建模：直接运行 `python -m jianghu` 即以单人进入统一世界，加 `--players N`（兼容 `--two-lives`）可在本机一次开启任意多窗口共游，加 `--host-world 0.0.0.0 --players 0` 与 `--join-world <主机或IP>` 支持局域网/公网任意多人在线联机（详见[多人试玩与存档说明](docs/two-lives-play.md)）。默认使用离线 Mock，无需模型密钥即可在本机完整体验。

## Windows 试玩包

本节下载包对应《全真学艺》v0.2.3。江湖轮回多人版使用上面的源码启动命令。

从 [GitHub Release v0.2.3](https://github.com/yuexihuanchen/jianghu-agent-town/releases/tag/v0.2.3) 下载 `Jianghu-Windows-x64-tls-fix.zip`，将整个 ZIP 解压到可写目录，双击 `Play.exe`。包内带有游戏客户端、C++ 服务、Python Agent 和中文字体。Release 中附有同名 SHA-256 校验文件。

默认离线试玩，走近师兄或场景路标后按 **E**。可以从全真教练剑、切磋，也可以直接出山探访古墓、市集及各地。原版各区域的玩法与截图见下方的单人剧情入口。退出游戏后后台进程会自动关闭，存档位于解压目录下的 `.local/play/save/`。

要使用自己的模型，在解压目录打开 PowerShell，运行 `.\Play.exe --model`，按提示填入模型地址、名称和 API 密钥。[模型设置说明](#使用自己的-ai-模型)

这是 Windows x64 预览包。本机隔离验收已通过，独立干净 Windows 机器验收仍待完成。[构建与验收说明](docs/windows-package.md)

## 统一世界与任意多人玩法

单人与多人共用同一套角色建模与共享世界：在全真教从少年杨过起步，可以学剑、下山采药交易或出游；死亡后会在山下一户人家开启新一世，已经发生的共享事件、同屏玩家外观与同伴进度会实时保留（服务端支持 AOI 实时推送 `peer_moved`/`peer_entered`/`peer_left`/`peer_weapon`）。左右方向键或 **A / D** 移动，**↑ / ↓** 切换当前可选动作，**E** 互动。交谈后按 **T** 输入，**Enter** 发送，**Esc** 收起输入或离开对话。

统一入口内置 **F3 行旅手札**，C++ 按当前世数读取修习与历练记录并返回章节进度；顶部状态栏实时显示当前世界在线人数。如需显式打开历史旧版单人界面，可使用 `python -m jianghu --legacy-story`。

| NPC 对话 | 行旅手札 |
| --- | --- |
| ![全真教的 NPC 对话与练剑提示](docs/gameplay/reincarnation/dialogue.png) | ![多人模式的行旅手札](docs/gameplay/reincarnation/chapter-guide.png) |

### 断肠崖与绝情谷底

从绝情谷东侧上断肠崖。到临崖标记处可跃入深潭，再经水洞到谷底石屋。小龙女会在古墓和谷底等地活动。研读《玉女心经》后，可在庭院切磋中使用古墓行步。

| 断肠崖 | 深潭水洞 | 玉蜂谷底 |
| --- | --- | --- |
| ![断肠崖跳入深潭的入口](docs/gameplay/reincarnation/heartbreak-cliff.png) | ![深潭的水洞入口](docs/gameplay/reincarnation/cliff-pool.png) | ![绝情谷底的石屋与蜂巢](docs/gameplay/reincarnation/hidden-vale.png) |

### 深林、神雕与剑冢

从襄阳城外进深林，沿山道上绝壁石台。玄铁重剑在同一世界只有一把，可以拾取、装备和放下，同伴能看到你手中的兵器。携剑到溪谷练习可学到收势。

| 深林神雕 | 绝壁剑冢 |
| --- | --- |
| ![襄阳城外深林中的神雕](docs/gameplay/reincarnation/divine-condor.png) | ![绝壁石台的剑冢与拾取位置](docs/gameplay/reincarnation/sword-tomb.png) |

### 襄阳守城

首次登城墙会触发共享守城事件。玩家可协守城段、接应守军或交付物资。战事结果会保留在当前世界。

![襄阳城墙的守城支援和共享战况](docs/gameplay/reincarnation/xiangyang-siege.png)

## 单人剧情入口

运行 `python -m jianghu` 可进入五章剧情，查看章节手札、任务引导和对话选项。单人剧情的玩法与截图可在 [GitHub 默认分支的原版 README](https://github.com/yuexihuanchen/jianghu-agent-town/blob/main/README.md) 查看。

## 服务端实现

```text
Godot / TCP ── 4B 长度帧 (支持 Push) ── C++17 Reactor (epoll / Boost.Asio + ByteBuffer)
                                         ├─ ReadPool (db_read_, 2 线程) ── SQLite WAL 只读快照
                                         ├─ Single Writer (db_, 1 线程) ── SQLite WAL 事务 / 幂等重放
                                         └─ Async gRPC CompletionQueue  ── Python Agent (32w/64c)
```

### C++17 核心模块（详述见 [docs/architecture-cpp.md](docs/architecture-cpp.md)）

- **Reactor、零拷贝缓冲与连接防护**。Linux 使用 `epoll + eventfd + signalfd + idle_fd_`（优雅抵御 `EMFILE`/`ENFILE` 并在 `EPOLLRDHUP` 半关闭时排空尾帧），Windows/macOS 通过 `Boost.Asio` 适配同一 `ReactorPlatform` 接口；收发缓冲采用读写指针 `ByteBuffer`，支持单 IP 连接上限防护与背压丢弃式 AOI 主动推送。[ByteBuffer](server/src/byte_buffer.cpp) · [Reactor 核心](server/src/reactor_core.cpp) · [epoll](server/src/reactor.cpp) · [Boost.Asio](server/src/reactor_portable.cpp)
- **SQLite WAL 读写分离、权威状态与幂等裁剪**。引入 `DbConnection`（WAL + `synchronous=NORMAL` + 可重入 `CachedStatement` 预编译缓存）与 `ReadPool` 只读连接池；将领域逻辑拆分为 `world_config`（外置 `data/world_config.json`）、`idempotency_store`（Schema v5 FK 安全自动裁剪）、`single_player_service` 与 `multiplayer_world`（稳态 `look` 零写盘快路径 + AOI 推送）。[存储层](server/src/db_connection.cpp) · [幂等存储](server/src/idempotency_store.cpp) · [多人世界](server/src/multiplayer_world.cpp)
- **异步 gRPC 与可观测性**。`AgentClient` 基于 `grpc::CompletionQueue` 单线程驱动 64 并发非阻塞 RPC，通过 `RequestControl::on_cancel()` 将客户端断线、请求超时与停机信号实时传播至 `grpc::ClientContext::TryCancel()`；配合防换行注入结构化日志 `Logger` 与无锁原子指标 `ServerMetrics`（回环 `op: "metrics"`）。[异步 gRPC](server/src/agent_client.cpp) · [日志](server/src/logger.hpp) · [指标](server/src/metrics.hpp)

### AI Agent

- **角色提示、局部记忆和结构化决策**。C++ 经 gRPC 把 NPC 标识、最近四轮同角色对话及可知的事件见闻交给 Python，由 Python 加载对应角色设定。Agent 可以生成台词或返回结构化工具提议，模型适配器校验 JSON。不同 NPC 使用各自的见闻，例如公孙绿萼可以听旅人说起获救，公孙止只记得自己拦过内院访客。[角色和离线逻辑](agent/rpc_server.py) · [模型适配](agent/model_adapter.py)
- **工具权限、事实回复和降级**。Python 可提议查修习进度或发试帖，C++ 再校验发帖权限与资格并生成档案相关指引。手札的明确操作可直接走同一确定性工具流程。模型服务异常时有降级回复，离线 Mock 可完整体验主玩法。[协议与模型配置](docs/backend.md) · [模型诊断](docs/npc-agent-improvement-plan.md)

## 性能与模型评测

### WSL2 Linux Release 优化前后同机对比（2026-12-09，[原始 JSON](benchmarks/runs/cpp-upgrade-linux-before-after.json)）

| 压测场景 | 优化前 (`88382ba`) | 优化后 (`243aec1`) | 提升 |
|---|---:|---:|---|
| 400 QPS 纯状态 (`load.py`) | 400.0 QPS，P99 **6.78 ms** | 400.0 QPS，P99 **2.88 ms** | P99 **-57.5%** |
| 400 QPS + 1/s 慢聊天 350ms (`load.py`) | 400.0 QPS，P99 **39.70 ms** | 400.0 QPS，P99 **2.94 ms** | P99 **-92.6%（13.5× 降低）** |
| 1,000 QPS 状态查询 (`load.py`) | 648.4 QPS，P99 **170.77 ms**（丢弃 1,758） | **1,000.0 QPS**，P99 **2.44 ms**（**0 丢弃**） | P99 **70× 降低** |
| 2,000 QPS 状态查询 (`load.py`) | *（648 QPS 饱和）* | **1,999.8 QPS**，P99 **2.56 ms** | 吞吐上限 **>3.08×** |
| 16 人多人混合 (`two-lives.py`) | 50.5 QPS，移动 P99 **1,099.5 ms**，快照 **1,086.9 ms** | **57.1 QPS**，移动 P99 **15.6 ms**，快照 **4.9 ms** | 移动 **70×**、快照 **220×** 提速 |
| 64 人多人混合 (`two-lives.py`) | 53.4 QPS，移动 P99 **25,413 ms** | **214.9 QPS**，移动 P99 **609.3 ms** | 吞吐 **4.02×**，移动 **41.7×** 提速 |
| 80 / 96 人多人混合 (`two-lives.py`) | 80 人 58.8 QPS，对话 **0/40（100% `busy`）**，246 次失败 | **201.8 / 196.2 QPS**，对话 **40/40、48/48（100%）**，**0 失败** | 对话 **0% → 100%**，零拒绝 |
| 本机模型评测 (`Qwen2.5 1.5B`) | Windows CPU **58/60** 格式合法，P95 **1.78 秒**，原生工具选择 **0/15** | 保持离线 Mock 默认 + 显式意图工具流兜底 | 规避小模型工具调用幻觉 |

[压测方法、历史基线与复现命令](benchmarks/README.md) · [C++ 架构与 Sanitizer 验收](docs/architecture-cpp.md)

## 本地运行

下载安装到你选择的盘符或目录。在 Windows、macOS、Linux 的图形桌面准备一次原生依赖后，从解压后的项目根目录运行：

```sh
python -m jianghu
```

如果系统把 Python 3 命名为 `python3`，用 `python3 -m jianghu`。首次运行需要网络下载 Python 依赖，会在项目内建立 Python 环境、安装锁定的 RPC 依赖、构建 C++、导入 Godot 素材，然后打开游戏。退出窗口会收起两个服务。后续可以加 `--skip-build` 复用构建。

### 首次准备

- 安装 Python 3.10–3.13 和 [Godot 4.5.1 标准版](https://godotengine.org/download/archive/4.5.1-stable/)。Godot 可以直接解压到项目所在盘。将 `godot` 加入 PATH，或启动时传 `--godot <完整路径>`。macOS 安装在默认应用目录时可自动找到。
- **Windows** 使用 MSYS2 UCRT64 的 GCC、CMake、Ninja 与 C++ 依赖。安装 MSYS2 时可选用 D 盘等非系统盘。在 UCRT64 终端安装下列软件包，再把该 UCRT64 的 `bin` 加入启动终端 PATH。依赖装在单独前缀时加 `--prefix <前缀路径>`。[MSYS2 UCRT64 gRPC 包](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-grpc)
- **Linux** 安装 C++ 原生依赖和中文字体。下面示例适用于 Ubuntu 24.04。[Ubuntu gRPC 软件包](https://packages.ubuntu.com/en/source/jammy/grpc)
- **macOS** 使用 Xcode Command Line Tools、Homebrew 和适合本机架构的 Godot。用 `python3.12 -m jianghu` 启动。非默认 Homebrew 前缀可用 `--prefix` 指定。[Homebrew gRPC 软件包](https://formulae.brew.sh/formula/grpc)

<details>
<summary>各平台依赖安装命令</summary>

Windows 的 MSYS2 UCRT64 终端：

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,boost,grpc,protobuf,sqlite,nlohmann-json}
```

Ubuntu：

```bash
sudo apt install build-essential cmake pkg-config python3-venv libsqlite3-dev \
  nlohmann-json3-dev libgrpc++-dev libprotobuf-dev protobuf-compiler protobuf-compiler-grpc fonts-noto-cjk
```

macOS：

```bash
brew install cmake python@3.12 boost grpc protobuf nlohmann-json
```

</details>

### 使用自己的 AI 模型

直接运行 `python -m jianghu` 即可离线试玩。使用 **v0.2.1 或更新版本**时，可以在项目根目录运行以下命令，把 NPC 自由对话接到自己的模型服务：

```bash
python -m jianghu --model
```

启动时在终端依次填写：

| 提示 | 填什么 |
| --- | --- |
| 模型 API 基地址 | 模型服务提供的 OpenAI 兼容 API 基地址。如服务文档给出的地址以 `/v1` 结尾，就保留 `/v1`，模型适配器会自动附加 `/chat/completions`。 |
| 模型名称 | 服务商给出的完整模型 ID。该模型需支持 OpenAI 兼容的 Chat Completions JSON 响应模式。 |
| API 密钥 | 使用自己账户的密钥。输入时终端会隐藏字符，按回车确认。密钥只传给这次启动的 Agent 进程。 |

启用后，NPC 自由对话及该角色的近期上下文会发往你配置的服务，费用由该服务的账户承担。发帖、领奖等操作仍由游戏服务端校验。[环境变量与模型协议](docs/backend.md#可选真实模型)

### 存档与验收

- 推荐从[本仓库 Releases](https://github.com/yuexihuanchen/jianghu-agent-town/releases) 下载 ZIP，再在原目录保留 `.local/play/save/`。目录中配套保存 `guest.token` 和 `world.sqlite3`，迁移时请一并复制。旧版档案可以复制到另一个目录，数据库改名为 `world.sqlite3`，使用 `--save-dir <目录>` 打开。
- 游戏服务和 Agent 监听本机回环地址，端口自动选择。
- `python -m jianghu --verify` 用临时档案进行连通性、取名、远行、对话、奖励和战斗验收。服务端测试可运行 `ctest --test-dir build/play --output-on-failure`。
- 更新前备份存档目录。回到旧源码版本时使用与旧版本配套的备份，避免让旧程序打开新版本迁移过的数据库。

[全真学艺实现计划与接口](docs/quanzhen-training-plan.md) · [后端协议与开发入口](docs/backend.md) · [源码导览](.tours/new-joiner-zhongnan-local.tour)

## 致谢与素材

- 感谢 [Datawhale 社区、Hello-Agents 作者及贡献者](https://github.com/datawhalechina/hello-agents)。项目的虚拟小镇与 NPC Agent 思路来自[第 15 章《构建赛博小镇》](https://github.com/datawhalechina/hello-agents/blob/main/docs/chapter15/Chapter15-Building-Cyber-Town.md)。原案例的代码和素材可在其[案例目录](https://github.com/datawhalechina/hello-agents/tree/main/code/chapter15/Helloagents-AI-Town)查看。
- 感谢 [markparticle 与 WebServer 贡献者](https://github.com/markparticle/WebServer)。本项目参考了其 epoll、缓冲区、线程和定时器的设计思路。参考仓库遵循其自身的 Apache-2.0 许可。
- 院落、门外驿道、古墓内外、市街和四处远行场景背景为本项目生成插画，角色由本项目绘制。参考仓库的本地副本和素材保存在 Git 忽略目录。

## 粉丝作品说明

本人是金庸《神雕侠侣》的忠实粉丝。这个项目仅供本人试玩。如果涉及任何版权信息，本人将第一时间整改。
