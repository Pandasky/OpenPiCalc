# OpenPiCalc 架构决策记录

## 2026-12-16 · 参考项目的分工（已确认）

| 参考 | 用途 | 在 OpenPiCalc 中的取舍 |
|---|---|---|

| [NumWorks Epsilon](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/docs/README.md) | 分层、事件传递、数学对象复用、缓存 | 研究实现思路，沿用现有 Giac、M5GFX 和 Tab5 适配 |
| [Giac](https://www-fourier.ujf-grenoble.fr/~parisse/giac.html) 与 [KhiCAS](https://www-fourier.ujf-grenoble.fr/~parisse/khicas.html) | CAS 语义、资源受限设备移植 | 继续使用当前 Giac 源码裁剪。构建差异与移植依据见 [README](../README.md) |

## 可复核的 Epsilon 设计与适用条件

研究版本为 `ea4d93bac83ccdf2ab7bc562e994408f3be11d60`。以下是设计参考，各项实现均需在本项目验证。

- [事件处理](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/escher/src/app.cpp#L14-L24)从焦点向上交给父组件。优先复用“动作只消费一次”的规则，避免一次确认同时调回并求值。
- [布局光标](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/poincare/src/layout/layout_cursor.cpp)沿结构移动和选择。借鉴其跨模板操作的测试场景，保留现有已验收的编辑语义。
- [函数存储](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/apps/shared/continuous_function_store.cpp)和[采样缓存](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/apps/shared/continuous_function_cache.cpp)分离。缓存需要随函数定义、依赖、角度或采样间距变化而失效。
- [绘图视图](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/apps/graph/graph/graph_view.cpp#L98-L145)区分点值与区间连续性。仅检查两个端点是否为有限数无法识别夹在中间的极点。
- [历史存储](https://github.com/numworks/epsilon/blob/ea4d93bac83ccdf2ab7bc562e994408f3be11d60/epsilon/apps/calculation/calculation_store.cpp#L324-L345)按实际字节控制容量。先测本项目长结果的内存开销，再评估容量策略。保留当前已验收的上限。

## 历史调回的回归例子

起始状态为历史中已有原式 `2·x`，草稿为空，光标在输入行起点。

- Tab5 竖屏点选原式，再点同一项。A164 用 ↑ 选中原式后按 Enter。预期均为 `2·x│`，保留中点，光标在末尾。再次 Enter 才求值。触屏允许直接定位原式，省去按方向键逐项移动。模拟按键和实体键盘验收分开记录。
