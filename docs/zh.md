# Meridian Index · 带时间过滤的球面空间索引

[返回项目首页](../README.md) · [算法与文件格式](design.md) · [基准实验](../bench/README.md)

给定一个经纬度、时间段和震级范围，找最近的 5 次地震。如果时间只取 1 小时，直接扫描这段时间的数据可能最快。如果要查全年，空间树可以一次跳过大片区域。这个项目让你在同一份数据上比较两种方法和时空混合索引，看到每种方法实际检查了多少条记录。

![2024 年地震目录与查询计划](explorer.png)

## 直接体验

[下载单文件地图](https://github.com/Okhffrdsdvbb/meridian-index/releases/latest/download/meridian-offline.html)，保存后用新版 Edge、Chrome 或 Firefox 打开。无需安装 Python 或编译器。浏览器通过 WebAssembly 执行同一套 C++ 查询代码。打开文件、切换筛选条件都不需要联网，点击事件编号会跳转到 USGS 网站。

原生版和浏览器版会对照运行 256 组查询。每组都检查最近邻、半径计数、计划选择和行数统计。详见[构建与对照测试](browser.md)。

## 在 Windows 上编译原生版本

安装 Git、CMake、支持 C++20 的编译器、Ninja 和 Python 3.10 以上版本。在已配置 MinGW 的 PowerShell 中执行以下命令。MSVC 用户可省略 `-G Ninja`，并在构建和测试时指定 Release 配置。

~~~powershell
git clone https://github.com/Okhffrdsdvbb/meridian-index.git
Set-Location meridian-index
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
python demo/server.py
~~~

浏览器打开 [127.0.0.1:8765](http://127.0.0.1:8765)，用完在终端按 Ctrl+C。演示所需的 24,954 条地震记录、事件 ID 和低分辨率陆地轮廓都已经随仓库提供。只有主动点击事件链接时才需要访问 USGS 网站。

- 保持默认位置和 30 天窗口，时间过滤后有 2,087 条记录。再加震级条件后，全球范围剩 1,477 条。半径 1,000 公里内有 207 条。
- 右侧的圆形范围控制计数。下方最近邻只受时间和震级限制，所以即使圆内为零也可能有最近邻。
- 点 `Date line`，再点 `Year`，检查计划是否变成 `spatial`。切换到 `1 h` 后，观察 `time_slice` 跳过了多少事件。

## 从一个能手算的例子开始

~~~powershell
.\build\meridian.exe build examples/dateline.csv build/check.mri 2
.\build\meridian.exe knn build/check.mri 180 0 2 10 30
.\build\meridian.exe count build/check.mri 180 0 40 10 30
~~~

构建命令拒绝覆盖已有文件，重复实验时换一个输出文件名。时间区间是左闭右开。编号 13 的点在时间 30，距离再近也不参与。编号 5 与 9 分别在 180° 经线两侧，距离约 11.12 和 33.36 公里，计数结果为 2。

向量映射避免了直接相减经度的错误。给两个球面单位向量，球心夹角 θ 与弦长 d 满足 `d² = 2 − 2cos θ`。在 0 到 π 之间，弦长与球面距离的顺序一致。把三维点按中位数划分，给每个子树保存包围盒、时间和测量值范围。查询时可以提前排除不可能比当前第 k 名更近的子树。下界等于第 k 名时仍要继续，因为距离相同的点按编号打破平局。

## 读代码与复刻

| 顺序 | 入口 | 独立完成后的验收方法 |
|---|---|---|
| 1 | [样本与接口](../include/meridian/index.hpp) | 只保留数组和排序，手写按时间过滤的暴力 kNN |
| 2 | [几何和查询](../src/index.cpp) | 手推点到包围盒的最短距离，画出一棵 8 点树 |
| 3 | [边界测试](../tests/test_index.cpp) | 在自己版本中验证极点、跨日界线、等距和空窗口 |
| 4 | [二进制快照](../src/storage.cpp) | 写入后翻转一个字节，解释为何读取器拒绝它 |
| 5 | [性能实验](../bench/benchmark.cpp) | 改变时间窗、数据分布和 k，找出启发式选错的例子 |

实验结果只适用于给定机器和查询分布。百万点的 30 天窗口，自适应查询中位数是 3.3 微秒，时间排序扫描是 216 微秒。1 小时窗口则是 4.5 微秒对 2.8 微秒。自适应方案需要更多内存，也增加了启动成本。详细环境和全部结果见[实验报告](../bench/README.md)。

## 能力边界

模型按平均半径球面计算，忽略高程、震源深度和椭球扁率。浮点精度会影响几乎等距的排序。索引适合批量构建、反复读取的点目录，不支持事务或在线增删。内置地震目录用于历史数据检索实验，不能据此推断地震风险。

代码与文档由 OpenAI Codex 辅助开发。[数据来源和追溯方法](../demo/assets/SOURCES.md)与实现分开说明。
