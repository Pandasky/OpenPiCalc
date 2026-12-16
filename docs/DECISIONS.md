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

## 从输入到答案的整题对照

以下两题从空计算行开始，光标在行首，菜单关闭。分别用 Tab5 触屏和实体键盘验证。

### 分解 x²−1

假设 x 未赋值。先观察插入函数后的草稿，再填入参数，最后应得到两个因子 `(x−1)(x+1)`，因子顺序可不同。

| 输入方式 | 选函数 | 填入参数并求值 |
|---|---|---|

| Tab5 触屏 | Menu → Algebra → Factor。显示 `factor(│)`，没有新增历史 | x、幂键、2、Next、−、1、Enter |
| Tab5 配 A164 | Ctrl+K，松开 Ctrl，F、Enter。光标同样在参数格 | x、幂键、2、Tab、−、1、Enter |

触屏可直接点分类和条目，A164 用 Ctrl+K 代替专用目录键。两条路径在提交前应形成同一条可编辑表达式，只新增一条历史。

### 先求近似值，再调回原式求精确值

输入 `1/3+1/6`，光标在 6 后。先得到 `0.5`，再调回原式，最后得到精确分数 `1/2`。中途若误选小数答案，第二次计算无法用来检验原式的精确求值。

| 输入方式 | 近似求值 | 选择与调回 | 再求值 |
|---|---|---|---|

| Tab5 触屏 | 点顶栏 ≈ | 点历史原式选中，再点同一项插入 | 点 Enter |
| Tab5 配 A164 | Ctrl+Enter，松开两键 | ↑ 选答案，再 ↑ 选原式，Enter 插入。也可直接在横屏点原式后按 Enter | Enter |

Tab5 的 ≈ 和历史点选便于没有修饰键的触屏操作。调回时两处分数都恢复上下排版，光标在整式末尾，历史仍只有本题的首条记录。再次 Enter 后才多一条。Tab5 有选区时阻止近似提交，空撤销栈下两种输入的差异见[输入回归](ARCHITECTURE.md#输入回归)。

## M2 编辑与纠错对照

### 指定底数的对数

目标是算出以 2 为底、8 的对数。

OpenPiCalc 经用户确认，纠错也遵循底数在先的顺序。竖屏从空稿点 Functions → logBase，A164 用 Ctrl+K、L 和方向键选 `log(value,base)` 后按 Enter 插入。此时再按 Enter 或使用单次近似，提示 `Fill the base or press Next`，光标留在底数小格，不新增历史。填 2 后点 Next 或按 Tab，填 8，Enter 得 3。也可以在只填好底数后按 Enter，提示会指向真数。直接跳过空底数仍默认 10。该顺序独立于 Giac 调用的参数顺序。

### 历史调回时保留数学含义

Tab5 触屏可直接点原式再点一次，或在选中后横拖选范围并按 Enter。A164 用 ↑↓ 选中，Aa 加左右键调整范围，Enter 插入。再次 Enter 才求值。以下是 OpenPiCalc 的电脑回归，尚待真机复测。

- 假设 `x1e` 已赋值为 5，输入 `x1e-2/3+4` 并求值。旧版 `7b12ae8` 首次得到 `25/3`，调回却把 `x1e-2` 整段放入分子，再算得到 5。现在排版和提交共用同一套数字与变量名识别规则，恢复后的分子只有 2。整题重算仍为 `25/3`，只调回去掉 `+4` 的部分则得到 `13/3`。真正的科学记数法如 `1e-3/4` 仍将 `1e-3` 视为一个数。
- 输入普通除法 `2/3` 并提交。A164 选中原式后用 Aa+← 缩短一格，内部选区是 `2/`。旧版插入了错位的括号。现在残缺的 `2/` 和 `/3` 均提示 `Select a complete expression`，保留草稿、光标、历史和已有撤销步骤，重新选取即可。

### 草稿选区与历史误删恢复

**从草稿删除 34**。从 `12+34│` 开始，触屏直接从 3 横拖到 4，A164 用 Aa+← 两次。按 Del 后光标在加号右侧。撤销会恢复 34 和选区，按 9 一步替换，Enter 得到 21。直接横拖无需在触屏上同时按住修饰键。

**恢复误删的历史**。先算出 7，再起草分式 1/2，光标在分母 2 后。Tab5 点选上方的 7，或用 A164 的 ↑ 选中上一答案，按 Del 删除。点撤销或按 Ctrl+Z 恢复 7，分母 2 和光标不动。再撤销一步才回到空分母。Ctrl+Y 可重做。故意使用相同的撤销入口，避免用户先判断焦点在哪一层。继续输入或删除会放弃可重做的步骤。
