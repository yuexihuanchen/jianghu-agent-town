# C++17 权威游戏与 AI Agent 网关服务端架构说明

本文档面向服务端工程师与技术评审，系统说明 `server/` 目录的 C++17 架构设计、核心并发与存储优化，以及同机同盘的优化前后实测对比。

## 1. 总体架构

```mermaid
flowchart LR
    subgraph Clients["客户端 (Godot / TCP Clients)"]
        C1["长度帧客户端\n(4B Big-Endian + UTF-8 JSON)"]
    end

    subgraph CPP["C++17 权威服务端 (zhongnan_server)"]
        PLAT["ReactorPlatform\nLinux: epoll + eventfd + signalfd + idle_fd\nWin/macOS: Boost.Asio"]
        CORE["Reactor Core\nByteBuffer 零拷贝读写缓冲\nstd::set 定时器 / 单 IP 限流 / Opt-in Push"]
        BE["Backend 调度层 (main.cpp)\nLogger + ServerMetrics (op:metrics)"]
        READ["ReadPool + db_read_ (2 线程)\nSQLite WAL 只读连接池"]
        WRITE["db_ (单写线程)\nQuest 门面 -> SinglePlayer / MultiplayerWorld\nIdempotencyStore (Schema v5 FK 安全裁剪)"]
        GRPC["AgentClient\ngRPC CompletionQueue 异步单线程事件循环\nRequestControl -> TryCancel() 取消传播"]

        PLAT <--> CORE <--> BE
        BE --> READ
        BE --> WRITE
        BE --> GRPC
        READ -. "reactor_.post()" .-> CORE
        WRITE -. "reactor_.post() + AOI Push" .-> CORE
        GRPC -. "reactor_.post()" .-> CORE
    end

    subgraph Data["存储与配置"]
        DB[("SQLite3 (WAL + NORMAL)\nPrepared Statement Cache")]
        CFG["data/world_config.json"]
    end

    subgraph Agent["Python Agent (gRPC)"]
        PY["gRPC Server (32 workers / 64 concurrent)\n离线规则 Mock / OpenAI 兼容 JSON 适配器"]
    end

    C1 <-->|"TCP 长度帧 (支持 Push 帧)"| PLAT
    READ <-->|"WAL 并发快照读"| DB
    WRITE <-->|"BEGIN IMMEDIATE 事务"| DB
    WRITE -.-> CFG
    GRPC <-->|"HTTP/2 gRPC Async"| PY
```

## 2. 模块职责划分 (`server/src/`)

| 模块 | 文件 | 核心职责 |
|---|---|---|
| **零拷贝缓冲** | `byte_buffer.hpp/.cpp` | `read_idx_`/`write_idx_` 读写指针缓冲，惰性 compact + 溢出防护，取代 `std::string::erase(0, n)` 的 O(N) 拷贝 |
| **跨平台 Reactor** | `reactor_platform.hpp`, `reactor.cpp`, `reactor_portable.cpp`, `reactor_core.cpp` | Linux `epoll`/`eventfd`/`signalfd` 与 Boost.Asio 统一接口；区分 `EPOLLRDHUP`（半关闭排空尾帧）与 `EPOLLERR\|EPOLLHUP`；预留 `idle_fd_` 抵御 `EMFILE`/`ENFILE`；单 IP 连接上限；背压丢弃式 `push_event()` |
| **并发与取消控制** | `work_queue.hpp`, `request_control.hpp` | 有界任务队列 + 提交前原子门闩（`begin_commit()`/`cancel()`）+ `on_cancel()` 回调传播至 gRPC `TryCancel()` |
| **异步 gRPC 客户端** | `agent_client.hpp/.cpp` | 基于 `grpc::CompletionQueue`（兼容 gRPC 1.30–1.85）的异步非阻塞客户端，单 CQ 线程驱动 64 并发在途 RPC，析构安全排空 |
| **SQLite WAL 存储引擎** | `db_connection.hpp/.cpp` | `journal_mode=WAL`、`synchronous=NORMAL`、只读连接池 `ReadPool`、支持同 SQL 嵌套重入保护的 `CachedStatement` 预编译缓存 |
| **幂等重放存储** | `idempotency_store.hpp/.cpp` | Schema v5 `seq` 单调序号 + `(player, request_id)` 精确重放与 `id_conflict` 校验 + 周期自动裁剪（受 `quest_memory` 外键安全保护） |
| **配置与领域服务** | `world_config.*`, `single_player_service.*`, `multiplayer_world.*`, `quest.*` | 外置 `data/world_config.json`；单人五章状态机与多人轮回世界解耦；稳态 `look` 零写盘快路径；AOI 视野裁剪与增量事件推送 |
| **可观测性** | `logger.hpp`, `metrics.hpp` | 线程安全防换行注入结构化日志（完整输出 `e.what()`）+ 无锁 `std::atomic` 指标及本机回环 `op: "metrics"` 查询 |

## 3. 核心性能优化与实测对比（Before vs After）

测试环境：WSL2 Ubuntu 22.04（Linux 6.6.114，GCC 11.4 Release，数据库位于 `/mnt/d` 同机同盘）。原始记录见 [`benchmarks/runs/cpp-upgrade-linux-before-after.json`](../benchmarks/runs/cpp-upgrade-linux-before-after.json)。

### 3.1 单人状态查询与慢 Agent 混合负载 (`benchmarks/load.py`)

| 压测场景 | 优化前 (`88382ba`) | 优化后 (`243aec1`) | 提升 |
|---|---:|---:|---|
| 400 QPS 纯状态查询 | 400.0 QPS，P95 4.40 ms，**P99 6.78 ms** | 400.0 QPS，P95 2.21 ms，**P99 2.88 ms** | P99 **-57.5%** |
| 400 QPS + 1/s 慢聊天 (350ms) | 400.0 QPS，P95 22.83 ms，**P99 39.70 ms** | 400.0 QPS，P95 2.19 ms，**P99 2.94 ms** | P99 **-92.6%（13.5× 降低，消除写盘队头阻塞）** |
| 1,000 QPS 状态查询 | **648.4 QPS**，P99 **170.77 ms**，丢弃 1,758 | **1,000.0 QPS**，P99 **2.44 ms**，**0 丢弃** | P99 **70× 降低**，0 丢包 |
| 2,000 QPS 状态查询 | *（648 QPS 已饱和）* | **1,999.8 QPS**，P99 **2.56 ms**（9,999/10,000） | 吞吐上限 **>3.08×** |

### 3.2 多人共享世界混合负载 (`benchmarks/two-lives.py --mixed`，8s/档，每 8 人含 1 个 350ms 慢对话)

| 并发人数 | 指标 | 优化前 (`88382ba`) | 优化后 (`243aec1`) | 提升 |
|---:|---|---:|---:|---|
| **16 人** | 吞吐 / 移动 P99 / 快照 P99 | 50.5 QPS / **1,099.5 ms** / **1,086.9 ms** | **57.1 QPS** / **15.6 ms** / **4.9 ms** | 移动 **70×**、快照 **220×** 提速 |
| **64 人** | 吞吐 / 移动 P99 / 对话 P99 | 53.4 QPS / **25,413 ms** / **5,032 ms** | **214.9 QPS** / **609.3 ms** / **1,122 ms** | 吞吐 **4.02×**，移动 **41.7×** 提速 |
| **80 人** | 吞吐 / 对话成功率 / `busy` 失败数 | 58.8 QPS / **0/40 (0%)** / **246 次** | **201.8 QPS** / **40/40 (100%)** / **0 次** | 吞吐 **3.43×**，对话 **0% → 100%** |
| **96 人** | 吞吐 / 对话成功率 / `busy` 失败数 | *（80 人已雪崩）* | **196.2 QPS** / **48/48 (100%)** / **0 次** | 96 并发零拒绝 |

## 4. 质量保障与复现命令

- **C++ 单元测试（6 套 / 29 用例）**：`byte_buffer_test`、`reactor_edge_test`（含 250KB 突发半关闭、`EMFILE`、背压丢弃推送、单 IP 限流）、`sqlite_wal_test`（WAL、语句复用、重入、`look` 零写盘、并发读写）、`async_agent_test`（32 并发非阻塞、`TryCancel`、回调异常、析构排空）、`world_engine_test`（Schema v4→v5、FK 安全裁剪、默认同行者名、轮回规则）、`observability_test`。
- **Sanitizer 门禁**：本地 WSL2 Linux 与 GitHub Actions CI 均覆盖 **ASan + LeakSanitizer + UBSan**（6/6 通过，0 泄漏 / 0 UB）与 **TSan**（6/6 通过，0 数据竞争）。

```bash
# 使用 CMakePresets 本地构建与运行（Linux）
cmake --preset linux-release -S server && cmake --build --preset linux-release && ctest --preset linux-release
cmake --preset linux-asan -S server && cmake --build --preset linux-asan && ctest --preset linux-asan
setarch "$(uname -m)" -R sh -c 'cmake --preset linux-tsan -S server && cmake --build --preset linux-tsan && ctest --preset linux-tsan'

# Docker 一键复现
docker build -t jianghu-server . && docker run --rm jianghu-server
```
