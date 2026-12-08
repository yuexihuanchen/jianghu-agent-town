# 终南山 · 江湖轮回

**C++17 服务端项目。** Linux 使用 epoll Reactor，Windows 和 macOS 使用 Boost.Asio。C++ 负责会话、超时、权威状态、武器归属、SQLite 事务和幂等重放。Godot 客户端负责呈现，Python Agent 通过有界 gRPC 队列提供 NPC 对话。

本分支提供双人像素玩法。准备下文列出的依赖后，从项目根目录运行 `python -m jianghu --two-lives`，会打开两个连接同一世界的窗口。也可以在可信局域网创建并加入世界。见[多人试玩与存档说明](docs/two-lives-play.md)。

[江湖轮回多人玩法](#江湖轮回多人玩法) · [C++ 服务端实现](#服务端实现) · [GitHub 默认分支](https://github.com/yuexihuanchen/jianghu-agent-town/tree/main) · [原版 Windows 试玩包](#windows-试玩包)

从全真教内院起步的 2D 武侠原型。玩家穿越成断臂前的杨过，可以在行旅手札填写或修改江湖化名，可随师父和师兄学重阳剑法，也可直接走出山门，沿驿道前往活死人墓或山下市街，也可从市集探访华山、绝情谷、襄阳和桃花岛。Godot 负责行走与切磋，C++ 服务端维护成长、出山和档案，Python Agent 负责当地人物对话、个别见闻和工具调用提议。默认使用离线 Mock，下载源码后可以在本机试玩，无需模型密钥。

[Windows 试玩包](#windows-试玩包) · [本地运行](#本地运行) · [使用自己的 AI 模型](#使用自己的-ai-模型) · [试玩流程](#试玩流程) · [服务端实现](#服务端实现) · [性能与模型评测](#性能与模型评测) · [存档与验收](#存档与验收)

## Windows 试玩包

本节下载包对应《全真学艺》v0.2.3。江湖轮回多人版使用上面的源码启动命令。

从 [GitHub Release v0.2.3](https://github.com/yuexihuanchen/jianghu-agent-town/releases/tag/v0.2.3) 下载 `Jianghu-Windows-x64-tls-fix.zip`，将整个 ZIP 解压到可写目录，双击 `Play.exe`。包内带有游戏客户端、C++ 服务、Python Agent 和中文字体。Release 中附有同名 SHA-256 校验文件。

默认离线试玩，走近师兄或场景路标后按 **E**。可以从全真教练剑、切磋，也可以直接出山探访古墓、市集及各地。各区域介绍与实机截图见下文。退出游戏后后台进程会自动关闭，存档位于解压目录下的 `.local/play/save/`。

要使用自己的模型，在解压目录打开 PowerShell，运行 `.\Play.exe --model`，按提示填入模型地址、名称和 API 密钥。[模型设置说明](#使用自己的-ai-模型)

这是 Windows x64 预览包。本机隔离验收已通过，独立干净 Windows 机器验收仍待完成。[构建与验收说明](docs/windows-package.md)

## 江湖轮回多人玩法

在全真教从少年杨过起步，可以学剑、下山采药交易或出游。死亡后会在山下一户人家开启新一世，已经发生的共享事件和同伴进度会保留。左右方向键或 **A / D** 移动，**↑ / ↓** 切换当前可选动作，**E** 互动。交谈后按 **T** 输入，**Enter** 发送，**Esc** 收起输入或离开对话。

合并版在多人入口增加 **F3 行旅手札**。C++ 按当前世数读取修习与历练记录并返回章节进度，客户端只在打开手札时读取。章节是探索提示，地图仍可自由访问。默认启动的单人入口保留原版的五章剧情和任务引导。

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

## 试玩流程

以下为默认启动入口 `python -m jianghu` 对应的《全真学艺》玩法与截图。

**WASD / 方向键**移动，**E** 与附近的人物、物件或路标交互。行旅手札会显示当前可参与的行动，也可以在这里填写江湖化名。

### 全真教内院

找师父或清和师兄习练重阳剑法，依次选择左、右、确认式。初试合格可向师父请帖，靠近师父也可查修习进度。兵器架可拾取木剑，随身保留后可以佩戴与卸下。手札可打坐或服培元丹，在线打坐时内力以三倍速增加。

![全真教内院、师兄和兵器架](docs/gameplay/courtyard.png)

与明远师兄切磋时用 **J** 出招、**K** 格挡、**空格**闪避、**Esc** 退出。学会玉女剑式后佩剑普攻可触发剑式，学会华山掌式后可卸剑试招。

![明远师兄切磋和战斗操作](docs/gameplay/sparring.png)

### 山门外驿道

从内院南门出山，走下石阶后左往古墓、右往市集，北侧可回全真教。新档也可以直接远行，试帖用于修习与墓内验帖。

![山门外通往古墓和市集的岔路](docs/gameplay/trail.png)

### 活死人墓

墓外靠近石门按 **E** 进入内室，可从门口沿原路退回驿道。走近内室的小龙女可以交谈、验帖、在寒玉床打坐或研习《玉女心经》。寒玉床打坐以五倍速增长内力，退出后暂停累计。

| 古墓外 | 石室内 |
| --- | --- |
| ![古墓入口及推开石门标记](docs/gameplay/tomb-entrance.png) | ![古墓石室中的小龙女与寒玉床](docs/gameplay/tomb-chamber.png) |

### 山下市集

在茶铺歇脚，或接下脚夫的委托，到货架找货单再交给行商。遇到金轮法王可在蓄势期间离开，开战后也可按 **Esc** 脱身。五处出口在街缘，从其他区域返回时会回到对应出口一侧。

| 西侧 | 西北 | 北侧 | 南侧 | 东南 |
| --- | --- | --- | --- | --- |
| 回终南山 | 华山驿道 | 绝情谷山路 | 襄阳官道 | 桃花岛渡口 |

![山下市集、街缘出口和赶集的人](docs/gameplay/market.png)

### 华山之巅

可观摩洪七公、欧阳锋出招，再向欧阳锋代演一式，习得华山掌式。初访可遇到两位前辈，重访时也可能只遇见其中一位。

![华山雪脊与洪七公、欧阳锋](docs/gameplay/huashan.png)

### 绝情谷

可扶受伤的旅人离开情花径，再向公孙绿萼询问药径。试图进内院时，公孙止会拦路并记住这次相遇。问得药径后可绕行。

![绝情谷中的旅人、公孙绿萼和内院路标](docs/gameplay/jueqing-valley.png)

### 襄阳城

到郭靖处领药箱，在医棚点验，再交给黄蓉。NPC 的后续对话会依据自己接手的环节回应。

![襄阳城的郭靖、黄蓉和医棚](docs/gameplay/xiangyang.png)

### 桃花岛

从渡口登岛，找艄公问路，查看桃林刻石，再向黄药师说明走法。原路可返回市集。

![桃花岛的桃林、艄公和黄药师](docs/gameplay/peach-island.png)

截图使用项目的 Godot 预览入口渲染。剧情与取景参考见[开放江湖设计稿](docs/open-jianghu-design.md)。

## 服务端实现

```text
Godot ── TCP 长度帧 ── C++17 Reactor
                        ├─ 有界 RPC 工作队列 ── gRPC / Protobuf ── Python Agent
                        └─ 独立数据库队列 ── SQLite
```

### C++17

- **Reactor 与跨平台 I/O**。Linux 使用 LT epoll 和 eventfd，Windows 和 macOS 使用 Boost.Asio 接入共享 Reactor 核心。核心处理 TCP 长度帧解析、收发缓冲、请求截止时间和非阻塞回写。RPC 与数据库操作交给有界队列，避免慢调用阻塞网络事件循环。[Reactor 核心](server/src/reactor_core.cpp) · [epoll](server/src/reactor.cpp) · [Boost.Asio](server/src/reactor_portable.cpp)
- **权威状态、事务和重放**。服务端校验场景邻接、修习、传功条件和委托步骤。SQLite 以玩家 ID 区分同名档案，并在事务内保存状态、交付记录和请求结果。断线重发可按请求 ID 重放，换请求 ID 重复交付也只奖励一次。旧库通过版本迁移保留原凭证、试帖和古墓落点。[存档与请求处理](server/src/quest.cpp)

### AI Agent

- **角色提示、局部记忆和结构化决策**。C++ 经 gRPC 把 NPC 标识、最近四轮同角色对话及可知的事件见闻交给 Python，由 Python 加载对应角色设定。Agent 可以生成台词或返回结构化工具提议，模型适配器校验 JSON。不同 NPC 使用各自的见闻，例如公孙绿萼可以听旅人说起获救，公孙止只记得自己拦过内院访客。[角色和离线逻辑](agent/rpc_server.py) · [模型适配](agent/model_adapter.py)
- **工具权限、事实回复和降级**。Python 可提议查修习进度或发试帖，C++ 再校验发帖权限与资格并生成档案相关指引。手札的明确操作可直接走同一确定性工具流程。模型服务异常时有降级回复，离线 Mock 可完整体验主玩法。[协议与模型配置](docs/backend.md) · [模型诊断](docs/npc-agent-improvement-plan.md)

## 性能与模型评测

合并版在同一台 Windows 机器上，以 16 个模拟客户端交叉复测合并前后版本。移动、快照、切磋和 350 ms Mock 对话混合运行，每版三轮共 2,052 次请求均成功，吞吐为 57.0–57.1 QPS。移动 P99 的三轮中位数由 15.88 ms 变为 16.50 ms，合并版最高一轮为 31.13 ms。此处是短时多人负载，下面的 WSL2 状态查询是另一组历史实验。[原始对照记录](benchmarks/runs/jianghu-story-integration-windows.json)

| 场景 | 已记录结果 |
|---|---|
| WSL2 状态查询 | 2026-11-26 全真学艺养成阶段的 Release 构建，48 条长连接，三轮 **9,600/9,600** 成功，**400 QPS**，P95 **3.22–3.30 ms**，P99 **3.74–3.78 ms**。统计含客户端排队。 |
| 状态查询与慢 Agent 并行 | 同负载叠加每秒一次 350 ms Mock 对话，状态查询 **400 QPS**，P95 **3.61–4.07 ms**，P99 **15.33–16.86 ms**。分段计时将混合负载尾延迟定位到共享数据库工作线程的排队段。 |
| 本机模型评测 | Qwen2.5 1.5B 在 Windows CPU 上 **58/60** 次输出格式有效，合法输出 P95 **1.78 秒**。查进度工具选择 **0/12**，发帖工具选择 **0/3**，试玩默认使用 Mock。 |

[方法、测试范围、原始记录和复现命令](benchmarks/README.md)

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
