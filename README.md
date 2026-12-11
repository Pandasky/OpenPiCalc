# OpenPiCalc · Tab5 离线 CAS 计算器

## M2 触屏数学编辑

上半屏是可滚动的计算记录，下半屏是触屏键盘。当前行靠左，按 Enter 后答案在下一行靠右，下方出现新的输入光标。刚完成的一题按 32 像素排版，开始输入下一题时缩为 26 像素，历史指数最小 20 像素。分式保留上下排版。切换键盘页不会让刚提交的题提前缩小。Tab5 的草稿行至少高 84 像素，单行输入和空光标在行内垂直居中。历史填满时，嵌套分式等较高的算式向上扩展，仍可上下滑动查看历史。

编辑时光标标出下一字符的插入位置。例如输入 `12` 后，光标先在 `2` 右边亮起，空闲时亮半秒、灭半秒。轻点两个数字之间或用方向键移动，光标在新位置立即亮起。按住或拖动时保持亮态，松手后重新计时；长草稿横拖使光标离开屏幕时会暂停闪烁换帧。TI‑Nspire CX II CAS 在草稿页输入 `12` 后按一次 ←，插入位置移到两位数字之间。要对照 TI 的闪烁频率，可在此位置停两秒观察，具体周期仍待 TI 真机验证。[TI 手持机草稿编辑](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_scratchpad/sc_editing_scratchpad_expressions.HTML)

草稿超过一屏时，用手指在草稿行向右拖，可以查看左端；向左拖可以查看右端。拖动保留原光标，松手后在目标字符旁轻点即可继续输入。在历史行起拖仍可浏览超宽的原式或答案。例如先算 `10^60`，点历史右侧的 61 位整数调回草稿，接 `+1`。向右拖到开头，点首位 `1` 左侧，输入 `0*`，再按 Enter，得到 `1`。TI‑Nspire CX II CAS 在 Calculator 页编辑同一长式时，按 `Ctrl+8` 将光标移到行首，输入 `0*` 后按 Enter，也得到 `1`。该手持机还支持用 `Ctrl+2` 跳至行末。[TI 手持机快捷键，第 13 页](https://education.ti.com/-/media/76D782E2918B468EA5A827E9CEDF097E#page=19)

每次开机最多保留最近 32 条成功的触屏求值记录。上下滑动浏览，左右滑动查看超宽历史算式。点历史原式可将副本调入空草稿修改，点历史答案可将其插入当前光标位置。空草稿调回答案时沿用答案自身的括号，例如点 `2*x` 后显示 `2*x`，光标在 `x` 右侧。插入已有算式时用括号保护组合式答案，例如在 `1/` 后点 `2*x` 得到 `1/(2*x)`。刚出答案时按乘、除、加或幂可接着算，按负号可直接输入负数。`Clear` 清空草稿。草稿上限为 128 个字符，超出此限的答案可在历史中横向查看原始文本。

点历史原式或答案可调回，公式左右各留 16 像素方便手指点选。点同行其余空白会保留草稿和光标，从空白处也可以开始拖动历史。检验时先算出 `2*x`，另起一行输入 `1/`。点答案左侧远处空白应仍显示 `1/`，点中答案应显示 `1/(2*x)`。

数字页底行的 `Undo` 位于 `Del` 与 `Enter` 之间，可撤销当前草稿最近 8 次内容修改，包括输入、删除、插入模板、调回历史和清空。没有可撤销的修改时，按键文字变暗。移动光标、切换页签、空操作和求值失败都不占用步数。成功提交后，新草稿从零步开始。要检查分式恢复，用 `Frac` 输入分子 12、点 `Next`、输入分母 345，点 `Clear → Undo`。应恢复上下分式，光标在分母 5 的右侧，再按 `Enter` 得到 4/115。

TI‑Nspire CX II CAS 在计算草稿中用 ↑ 或 ↓ 选中历史答案 `2*x`，按 Enter 将它复制到输入行。Tab5 用单点原式或答案完成调回。TI 用 Ctrl+Z 撤销最近一次操作。对于同一个上下分式 12/345，在分母末尾用 Ctrl+Del 清空，再按 Ctrl+Z，横线与光标是否一起恢复到原位，TI 行为待验证。[TI 手持机历史调回](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_scratchpad/sc_viewing_the_history.HTML) · [TI 撤销与重做](https://education.ti.com/en/customer-support/knowledge-base/ti-nspire-family/product-usage/21710)

键盘上沿的三个页签始终位于同一位置。左侧 `123  + -` 打开数字和符号，中间 `ABC` 打开字母，右侧 `Functions` 打开函数目录。高亮表示当前页。切换时保留表达式和光标。目录提供 factor、diff、sqrt、sin、cos 和 expand。输入左括号会补上右括号。模板插入后光标停在空位，只有按 `Enter` 才调用 M1 的本机 Giac 会话。

要展开多项式，点 `Functions → expand`，光标落在括号内。可以直接填公式，也可以点历史因式分解的答案。例如先算 `factor(x^2-1)`，再把右侧的乘积点进 `expand(□)`。按 `Undo` 可撤掉刚插入的乘积，光标回到空参数。再点一次乘积并按 `Enter`，得到 `x²−1`。也可以用字母页输入 `expand` 再点左括号。TI‑Nspire CX II CAS 在 Calculator 页选 `Menu → Algebra → Expand`，在括号内填入 `(x−1)·(x+1)`，按 Enter 得到相同展开式。[TI 的 Expand 示例](https://education.ti.com/en/bulletinboard/leveragecas_pt2)

数字页的幂键画作 `x□`（小方框在右上角）。点它之后，浅绿色底标出当前指数格。在格内按 `→` 移动一个字符，在格末按 `→` 退出一层。分式模板中用第一排的 `Next` 从分子跳到分母，或点屏幕直接选格。在分母、指数或根号格中按 `Next` 可直接退出该层。按 `Enter` 提交整式。

| 在 Tab5 上的操作 | 预期结果 |
|---|---|
| 点中间页签 ABC、字母 x，再点固定左页签 123 + -，输入 +2 | 键盘从字母切回数字和符号，表达式保留并变成 x+2 |
| 点 `ABC` 逐字输入 `factor`，点 `(`，切回 `123`，依次点 x、幂、2、→、−、1，按 Enter | 显示相邻的两个因子 `(x-1)(x+1)` |
| 点 Clear → Funcs → factor，填入同一组 `x^2-1` | 按 Enter 前，表达式与上一题相同，结果区为空。按 Enter 后相同 |
| 点 Clear → Frac → 2，点横线下的空位输入 5 | 上下显示 2 和 5 |
| 点分子 2 的右半边，按 Del、3。点分母 5 的右半边，按 Del、6。按 Enter | 依次看到 3/5、3/6，最后结果为上下排版的 1/2 |
| 新题点 3、幂、2、+、1、Enter | 指数中显示 2+1，结果为 27 |
| 新题点 3、幂、2、→、+、1、Enter | 指数底色在按 → 后消失，+1 出现在主行，结果为 10 |
| 新题点 sqrt、Frac、9、Next、4、→、→、+、1、Enter | 第一次 → 回到根号内，第二次 → 回到根号外，结果为 5/2 |

以求导答案 `2*x` 为例，点答案调回到空草稿后，光标在 x 右侧，此处点幂、2 得到 `2*x²`。若刚算出答案就在空行直接点幂、2，整个上一答案作为底数，得到 `(2*x)²`。TI‑Nspire CX II CAS 在空输入行按 ↑ 或 ↓ 选中历史答案，再按 Enter 将副本插入输入行。手册未说明复制乘积后的外括号细节；TI 行为待验证，可用同一答案调回后按平方键复核。[TI 手持机历史调回](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_scratchpad/sc_viewing_the_history.HTML)

直接按除号时，草稿横排显示 `9/5`。在末尾点两次 `Del`，依次显示 `9/`、`9`。按 Enter 提交 `9/12` 后，历史原式与精确结果分别排成上下分式 9/12 和 3/4。点历史原式调回可编辑的上下分式 9/12，点历史答案则插入上下分式 3/4。光标位于调回内容的右侧，可直接接 +1，也可点选分母修改。

将历史原式或答案调入空函数参数时，普通数学表达式沿用自身的括号。例如先算 `diff(x^2,x)` 得到 `2*x`，再点 `Funcs → diff`，点右侧的历史答案。第一格显示 `2*x`，光标在 `x` 右侧。点 `Next`，在第二格输入 `x`，按 `Enter` 得到 `2`。如果先在第一格输入 `1/` 再点同一答案，该格显示 `1/(2*x)`。TI‑Nspire CX II CAS 在计算行的模板内可以用 ↑ 或 ↓ 选中历史里的 `2*x`，按 Enter 复制到输入行。可在求导模板的表达式格复核，复制后是否另加一层括号，TI 行为待验证。[TI 手持机历史调回](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_scratchpad/sc_viewing_the_history.HTML)

用 `Frac` 在 Tab5 上编辑分式时，每次点 `Del` 都按当前光标位置处理。输入 `9/4` 后，光标留在分母末尾。点一次删除 4，立即填 5 并按 Enter 可得到 `9/5`。若分母留空，再点一次会回到分子 9 末尾。继续退格先删除 9，再移除整个空分式。误点 `Frac` 后可以按一次 `Del` 撤掉。指数同理，在 `3²` 的指数末尾退格，先删除 2，再撤掉空指数并保留 3。两次点按之间的间隔不限。

TI‑Nspire CX II CAS 可用 Ctrl + ÷ 建立分式，填完分子后按 Tab 到分母。退格的对照步骤是输入 9、Tab、4，在 4 后按 Del，再在空分母按 Del。手册说明 Del 删除光标前一个字符；第二次按键后的光标位置和横线状态仍待 TI 真机验证。[TI 分式示例](https://education.ti.com/en/customer-support/knowledge-base/ti-nspire-family/product-usage/34232) · [TI 手持机按键](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_hh_gs/gsc_cx_hh_keys.HTML)

### 混合除法与函数参数

| Tab5 草稿中的操作 | 屏幕反馈与结果 |
|---|---|
| 逐键输入 2、/、3、/、4，按 Enter | 草稿横排为 `2/3/4`，精确结果为 1/6 |
| 输入 2、/、Frac、3、Next、4，按 Enter，再点历史原式并按 Enter | 草稿在横排的 `2/` 后显示整个上下分式。历史中 3/4 整体位于外层分母，两次求值都是 8/3 |
| 点 sqrt、4、Del、Del | 第一次留下空根号，第二次撤掉根号。若根号写在分母内，光标留在分母 |
| 点 Funcs → diff，填 `x*sin(x)`，点第二格填 `x`，再按 Enter | 插入时光标在第一格。两格均可点选或用 Next 切换，求值得到 `sin(x)+x*cos(x)`。逐字输入同一函数也能编辑这两个参数 |
| 点 Funcs → diff，第一格填 `x^2`，直接按 Enter | 提示 `Fill the variable`，光标移至变量格。直接输入 `x` 再按 Enter 得到 `2*x`。第一次按 Enter 时草稿和历史都保留 |

第一批固件 `ada625c` 已由用户在 Tab5 点屏验收。混合除法调回后仍得 8/3，分母内撤掉空根号后可补 5 得 9/5，求导漏填变量时可直接补 x 得 2*x。随后用户在 Tab5 上复验修正版 `8e98e9c` 的两种调回方式。点历史答案 `2*x` 调入空草稿，显示 `2*x`，光标在 x 右侧。先输入 `1/` 再点同一答案，显示 `1/(2*x)`。两项均符合预期。

空分子、分母、指数、根号和函数参数各有对应提示。有多个空位时先定位最靠前的一个。在嵌套函数内按 Next 先离开内层，回到外层参数；再按 Next 进入外层的下一格。Giac 返回 `undef` 时保留原草稿和光标，供手动修正。

TI‑Nspire CX II CAS 的对应操作可以用同一道题比较。在空计算行输入 2、÷、Ctrl + ÷、3、Tab、4、Enter；Ctrl + ÷ 插入分式，Tab 从分子移到分母，数学结果应为 8/3。TI 手册也演示了从模板面板插入带方框的表达式，用方向键选格，填完后按 Enter。OpenPiCalc 增加了直接点格和漏填时定位，以适合纯触屏。空根号内按 Del 后的落点，以及求导模板漏填变量按 Enter 后的提示与落点，**TI 行为待验证**。可在空计算行分别插入空根号按 Del、插入一阶求导模板只填表达式后按 Enter，对照观察。[TI 分式按键示例](https://education.ti.com/en/customer-support/knowledge-base/ti-nspire-family/product-usage/34232) · [TI 手持机目录与模板](https://education.ti.com/html/eguides/nspire/EG_Nspire/EN/content/m_scratchpad/sc_inserting_items_from_the_catalog.HTML)

编辑器和排版在 `ui/`，串口与触屏在同一个任务中依次调用 `core/session.hpp`。板端显示和触摸驱动使用 [M5GFX 0.3.1](https://github.com/m5stack/M5GFX/releases/tag/0.3.1)。构建脚本首次获取固定版本并核对压缩包 SHA-256，已有本地源码时可离线重建。

首个点屏版本沿用 M1 的 20 MHz PSRAM，真机在刷新显示时连续报告 `lcd.dsi.dpi: can't fetch data from external memory fast enough`。M2 使用 Tab5 示例中的 200 MHz 配置。ESP-IDF 5.4.2 在此芯片上要求打开 `CONFIG_IDF_EXPERIMENTAL_FEATURES` 才能选择该频率，构建时使用独立的 `build/tab5/sdkconfig-m2`。[Tab5 官方配置](https://github.com/m5stack/M5Tab5-UserDemo/blob/main/platforms/tab5/sdkconfig)

在 VS Code 的 PowerShell 终端，下面三条命令依次运行电脑编辑测试、生成 ESP32-P4 镜像和读取已刷 M2 的设备状态。状态中的 `page` 是当前键盘页，`taps` 是本次启动后收到的触屏按下次数，`input` 和 `result` 是当前屏幕对应的原始文本。

```powershell
& C:/Espressif/tools/python/python.exe tests/m2.py
& C:/Espressif/tools/python/python.exe ports/tab5/build.py
& C:/Espressif/tools/python/v5.4.2/venv/Scripts/python.exe tests/tab5_ui_status.py COM7
```

将光标留在屏幕上并松开手，给状态命令加 `--caret-test` 可采样四次连续的亮暗切换。`caret` 记录最近一次提交画面的光标状态，`paints` 记录工作表绘制次数。两种画面准备好后，`frames` 随闪烁增加，`paints` 保持不变。

在刚启动的设备上给最后一条命令加 `--editor-test`，可复测展开模板、带空白的历史点按区域、撤销调回和分式光标恢复。诊断使用各自的临时草稿、板端键盘与工作表坐标，并在当前 Giac 会话求值。终端依次显示 `M2EDIT expand=x^2-1`、`M2EDIT fraction=4/115`、`DRAFTPAN result=1` 和 `M2EDIT PASS`。第三项检查移动长草稿的视图、按移动后的坐标点选并提交修改。手指的实际命中感受需点屏验收。

历史算式填入函数参数版 `018e0fb` 已在 COM7 的 Tab5 刷写并独立校验。镜像为 10,608,672 字节，文件 SHA-256 为 `76dc79fec6404f284efdaac13c1d844dcca032fadb2d1646fc5336890a1fb90`。板端编辑回归核对了调回后的草稿 `expand((x-1)*(x+1))` 及求值结果 `x^2-1`，分式撤销和长草稿回归均通过。板端串口另测 `diff(2*x,x)` 得到 `2`，`subst(1/(2*x),x,3)` 得到 `1/6`，M1 六题全部通过。光标连续四次亮暗切换，帧号从 108 增至 112，工作表绘制次数保持为 2。用户已点屏确认，调回后第一格显示 `2*x`，光标在 x 右侧，第二格填 x 后求导得到 2。

光标闪烁版 `45d83ad` 已在 COM7 的 Tab5 刷写并独立校验。应用为 10,608,512 字节，文件 SHA-256 为 `a6b6db8a9a93595e0025f9dc1b18ee0bd919e5f784350221511711339403a772`。空闲时连续四次亮暗切换，提交帧号从 28 增至 32，工作表绘制次数保持为 2。滚动结束后复测四次，帧号从 85 增至 89；进入新画面时绘制次数由 54 增至 55，后续三次切换都保持为 55。编辑诊断通过展开、分式撤销和长草稿修改，M1 串口回归通过 6/6。滚动测试 48 帧用时 1.316 秒，平均每秒 36.5 帧。用户已在 Tab5 上点屏验收。输入 `12` 并停下后，光标在 `2` 右侧闪烁。轻点两个数字之间，光标立即在新位置亮起并继续闪烁，两个数字保持稳定。

在 COM7 的 Tab5 上复测长草稿版 `eeba0a6`。10,607,952 字节的应用镜像写入 0x10000 后独立校验通过，文件 SHA-256 为 `663a92911062cb0d1bef6a24e3b56a3c7e8198da52978f81068cb4ef8700d786`。电脑端 236 项检查通过。板端用程序平移 61 位整数草稿，按新坐标点行首，插入 0* 后求值得 1，输出 `DRAFTPAN result=1` 和 `M2EDIT PASS`。串口计算六题通过 6/6。滚动测试提交 48 帧用时 1.336 秒，平均每秒 35.9 帧。用户已在同一台 Tab5 上点屏验收。调回 10^60 的 61 位答案，接上 +1，向右拖回行首时历史保持原位、光标停在原编辑位置。松手后轻点首位 1 左侧，光标移到行首，插入 0* 并提交得到 1。

2026-12-11 在 COM7 的 Tab5 上刷入展开模板版。电脑端 224 项检查通过。镜像为 10,606,320 字节，写入 0x10000 后独立校验匹配，文件 SHA-256 为 `862b5c70b42bf4bf1431d45086cfd64776888a2c5415686c6a7ac8d3921789db`。板端编辑回归返回 `x^2-1`、`4/115` 和 `M2EDIT PASS`，M1 串口六题全部通过。屏幕报告 1280×720、触摸驱动就绪。滚动测试提交 48 帧用时 1.306 秒，平均每秒 36.8 帧。随后用户在同一版 Tab5 上完成两项点屏验收。点历史乘积左侧的空白时，expand 的参数保持为空；点乘积、撤销、再次点乘积并提交，得到 x²−1。用 Frac 输入分子 12、分母 345，点 Clear 再点 Undo 后恢复上下分式，光标回到分母 5 的右侧，提交得到 4/115。两项均符合预期。

在最后一条命令末尾加 `--watch 60`，可在实际点屏时连续一分钟查看键盘页和表达式的变化。计算记录版还返回记录条数 `history` 和最近一题的字号状态 `latest`。例如在屏幕提交 `3/6` 后应看到 `history=1 latest=large`，再输入 `x` 后应看到 `input=[x]` 和 `history=1 latest=compact`。

当前固件由 ESP-IDF 的 DPI 驱动在 PSRAM 分配三张 1280×720 RGB565 页面，像素共占 5,529,600 字节。上一版的 1280×300 中转画布已经移除。构建脚本用 Git 将 `ports/tab5/m5gfx-dpi.patch` 应用到固定版本的 M5GFX，使它能在指定的空闲页上绘图。硬件在显示 DMA 帧边界选择已提交的整页。旧页在两次后续刷新回调之后才能复用。

纵向拖动首次需要时排版整段历史，后续移动只平移坐标。每个缓冲页保留上次绘制的范围和键盘页，拖动时只擦除该缓冲页先前的公式和分隔线。在设备状态中，`pages` 是显示缓冲数量，`refresh` 是显示 DMA 的帧完成次数，`frames` 是提交次数，`render_us` 是最近一帧绘制和提交耗时。

复测时在屏幕提交至少四题，再上下拖动历史。也可以用下面的命令运行板端定量测试。测试临时显示 32 条例题，预热三帧，统计接下来 48 次滚动提交，结束时恢复原有草稿、历史和视口。这个数字衡量的是显示路径，手指延迟和肉眼可见的撕裂另做真机观察。

```powershell
& C:/Espressif/tools/python/v5.4.2/venv/Scripts/python.exe tests/tab5_ui_status.py COM7 --scroll-test
```

### M2 屏幕开启时的内存

用包含 `:m2mem` 的诊断固件，重启到空工作表后先运行下列命令，取样期间让屏幕保持开启、松开触屏。脚本通过 USB 串口读取板端数据。下面的输出文件仅在五个阶段及结果检查均通过后生成。

```powershell
& C:/Espressif/tools/python/v5.4.2/venv/Scripts/python.exe tests/tab5_ui_status.py COM7 --memory-report build/m2-memory.json
```

| 阶段 | 取样时的状态 |
|---|---|
| `empty` | 已开启显示和触摸，空草稿、空历史 |
| `full` | 编辑器依次提交精确分数、因式分解、求导和嵌套分式，四题循环八轮；每次输入和提交都走板端排版、显示路径，每题都核对 Giac 结果 |
| `scroll` | 32 条历史按正常拖动路径生成完整排版，向前滚动一屏再回到最新位置，此时仍持有滚动排版 |
| `edited` | 调回最近的嵌套分式，将内层分母从 4 改为 5，提交得 10/3。屏幕回到普通排版，历史仍为 32 条 |
| `cleared` | 释放测试工作表记录并重画空草稿。Giac 在本次启动中已处理过这些题，可能保留会话数据，显示驱动也可能保留缓存 |

每行分别记录片内可按字节访问的内存和 PSRAM，单位均为字节。`free` 和 `largest` 分别是取样时的空闲总量和最大连续可分配块；`low` 是该阶段内各匹配堆区域最低余量的和，各区域出现最低值的时刻可能不同。最大连续块只在阶段末采样。已有草稿、触屏历史或可撤销的草稿修改时，命令会退出并保留现场；比较冷启动数据要在重启后、首次求值前运行。[ESP-IDF 堆内存指标](https://docs.espressif.com/projects/esp-idf/en/v5.4.2/esp32p4/api-reference/system/heap_debug.html)

2026-12-11 在 COM7 的 Tab5（ESP32-P4 v1.3）上实测固件 `b9fc911`。应用分区写后独立比对通过。复位后先读取屏幕就绪状态，随即做一轮冷启动测试和两轮连续热态测试，中途没有重启。15 个阶段均通过，每轮提交 32 道题并将调回的嵌套分式改算为 10/3。最后工作表为空，另跑串口六题通过 6/6。[真机完整记录（字节）](tests/results/tab5-m2-memory-20261211.json)

| 同次启动中的轮次 | 起始片内空闲 B | 满历史时片内空闲 B | 滚动时片内空闲 B | 清空后片内空闲 B | 本轮最低片内余量 B | 取样点中最小的片内最大连续块 B |
|---|---:|---:|---:|---:|---:|---:|
| 冷启动 | 487,999 | 474,891 | 416,563 | 473,935 | 412,579 | 335,872 |
| 热态第 1 轮 | 473,935 | 462,275 | 405,827 | 463,719 | 401,211 | 319,488 |
| 热态第 2 轮 | 463,719 | 453,219 | 398,679 | 456,591 | 392,323 | 311,296 |

三轮中，PSRAM 各阶段空闲总量和最低余量都是 24,751,336 B，最大连续块都是 24,641,536 B。冷启动首轮，保留全历史滚动排版时，片内空闲量相对满历史普通排版减少 58,328 B。三轮清空工作表后，片内空闲量相对各轮起点分别减少 14,064 B、10,216 B、7,128 B，累计 31,408 B。现有读数包含 Giac 会话、显示缓存和其他分配，尚未区分各自贡献。要判断长会话是否趋于稳定，可以用同一组题分别运行纯串口求值和编辑器求值，对照清空后的余量曲线。

幂键与光标导航版通过电脑端 58 项检查。ESP32-P4 镜像为 10,591,520 字节，SHA-256 为 `a9b14f362fb132df2f902768820c1e9cf1b5382c42636c5e9306a18b378cc245`。在 COM7 的 0x10000 写入并校验通过，设备启动后识别显示屏与触摸驱动。板端串口通过 M1 六题，另测指数内外加一得到 27、10，根号内外加一分别得到 `2*sqrt(13)/4`、`5/2`。

用户已在 Tab5 触屏上复核幂键操作。输入 3、幂、2 后直接接 +1 得到 27；先按 → 再接 +1 得到 10。退出指数格时，光标回到主行，指数格底色消失。

上一版滚动固件在本机 Tab5 实测返回 `SCROLL frames=48 elapsed_us=1352038 mean_render_us=10113 max_render_us=12105`，即每秒提交 35.5 帧。独立取样显示 DMA 帧完成回调约 66 次/秒。电脑回归 41 项通过，COM7 串口六题通过，应用镜像 SHA-256 为 `7266b00f097e0996f76e115f785d95dd28ce49b9502e40530793f73646329493`，备份保存在 `backups/pocketcas-m2-flip/pocketcas.bin`。

计算记录版电脑测试通过 37 项检查。ESP32-P4 镜像为 10,584,240 字节，14 MiB 应用分区余 4,095,824 字节。COM7 在 `0x10000` 写入后校验通过，重启识别 1280×720 屏幕与触摸驱动，串口回归通过 6/6。镜像 SHA-256 为 `f1dd0bc8eb914f46601203d2c673098c79a3d96fd3673c03ad1843726a017749`，升级前的固定页签版保存在 `backups/pocketcas-m2-tabs/pocketcas.bin`。

2026-12-08 的电脑测试通过 20 项检查，覆盖三个页签返回数字和符号、切页后继续输入、手输和目录两条路径、分子和分母的坐标命中，以及调用 Giac 后的精确结果。固定页签版镜像为 10,578,528 字节，14 MiB 应用分区还余 4,101,536 字节。镜像 SHA-256 为 `9d7b9b77226ee82dcff5263edb9ffc5faf2242d886e27b4e652d793792f60961`。本机 M1 测量版备份在 `backups/pocketcas-m1-memory/pocketcas.bin`。

更新后，驱动报告 ST7121、1280×720 和 `touch=attached`。屏幕开启时 `tests/serial_m1.py COM7` 通过 6/6，包含非法输入后的恢复。用户已在真机确认从字母页切回数字和符号页，并继续输入 `+2`。设备依次回报 `page=[ABC] input=[x]`、`page=[123  + -] input=[x]` 和 `input=[x+2]`。

同一次启动中，手输和目录插入后继续编辑都在按 Enter 前得到 `factor(x^2-1)`，结果区为空。第 38、56 次触摸分别得到相同的 Giac 结果 `(x-1)*(x+1)`。分式从 `(2)/(5)` 开始，单独改分子后得到 `(3)/(5)`，单独改分母后得到 `(3)/(6)`。第 73 次触摸求值得到 `1/2`。[真机触摸验收串口记录节选](tests/results/tab5-m2-touch-20261208.txt)

## M1 串口与数学内核

在 Windows x64 的工作区根目录运行以下命令。Python 3.11 用于构建与验收，表达式由生成的 C++ 程序在本机交给 Giac 求值。

```powershell
& C:/Espressif/tools/python/python.exe ports/esp32p4/build_core.py both
& C:/Espressif/tools/python/python.exe ports/tab5/build.py
```

第一条命令从固定源码构建 Windows 与 P4 两个版本。Windows 验收输出 `PASS 6/6 (Windows, source-built Giac + libbf)`。第二条调用 ESP-IDF 完成 Tab5 最终链接、生成镜像并检查应用分区。两条命令都可以断开 Tab5 执行。只需重建其中一个数学库时，将 `both` 改为 `host` 或 `p4`。

要在电脑上连续出题，启动以下程序，逐行输入，按 Enter 求值。按 Ctrl+Z 再按 Enter 结束输入。

```powershell
.\build\core-host\open-picalc.exe
```

## 已验证的配置

- 当前 Windows 源码构建使用 Zig 0.14.1，目标为 `x86_64-windows-gnu`。P4 使用 ESP-IDF v5.4.2 的 RISC-V GCC，两者共用 Giac 源文件清单、libbf、解析器和会话代码。早期的 `host/verify.py` 仍可用作外部对照，它使用 giacpy 0.7.5 附带的 Giac 2.0.0-7。[giacpy 发布页](https://pypi.org/project/giacpy/0.7.5/)
- `core/session.hpp` 提供单会话、顺序求值接口。适配代码调用 Giac 的 `caseval`，在下次调用前复制返回文本。测试中非法表达式返回 `undef`，适配代码将它作为错误呈现。这个接口尚不能细分语法错误与数学上无定义。Giac 的原生乘号是 `*`。[Giac 函数声明](https://fossies.org/linux/giac/src/gen.h)
- `tests/m1.tsv` 按执行顺序保存输入和实测输出。最后两行检验错误后能在同一会话继续求值。文本对比固定了本次桌面版本的输出顺序。

## 板端工作的起点

Windows 预编译库依赖 FLTK 和 OpenGL。P4 验证选择从独立 Giac 源码构建。KhiCAS 的 Casio 构建依赖设备专用 libc 和修改过的 USTL，Nspire 构建清单还引入屏幕、Ndless 和 MicroPython。独立源码已经提供随包的 libbf 后端，便于验证精确运算所需的基础代码。所选源码中 gen.cc 标明 GPL-3.0-or-later，libbf.c 含独立的宽松许可证声明。[Giac 项目说明](https://xcas.univ-grenoble-alpes.fr/backup/giac.html) · [KhiCAS 移植文档](https://xcas.univ-grenoble-alpes.fr/backup/casio/khicasioen.html)

### P4 源码编译检查

```powershell
& C:/Espressif/tools/python/python.exe ports/esp32p4/probe.py
```

脚本使用 ESP-IDF v5.4.2 的 P4 架构参数和 Espressif GCC 14.2。源码来自 Debian 的 `giac_2.0.0.21+dfsg2.orig.tar.xz`，SHA-256 已与 Debian 的 .dsc 记录核对并固定在脚本中。首次需要下载源码，已有缓存即可离线运行。[Debian 发布目录](https://deb.debian.org/debian/pool/main/g/giac/)

构建目录使用专用 config.h，按目标编译器设置整数与指针宽度，选择 configure.ac 中的 BF2GMP，不启用桌面线程或窗口库。在 libbf.c 的 32 位分支，用 int 临时变量接收 bf_get_int32 的输出再赋给 slimb_t，解决此平台 long* 与 int* 类型不兼容的问题，保留原返回状态。所有调整仅作用于构建副本。

WinFlexBison 2.5.25 在电脑上从 input_lexer.ll 和 input_parser.yy 生成两个 C++ 文件及配套头文件。脚本固定工具包的 SHA-256；该包与 Giac 源码包均有缓存即可离线复跑。语法文件显式添加 %lex-param，将 scanner 传给词法分析器。Bison 报告 676 个移入/归约冲突，保留上游语法和 Bison 的默认决议。[WinFlexBison 发布页](https://github.com/lexxmark/winflexbison/releases/tag/v2.5.25)

P4 构建副本将 Bison 状态栈的初始容量与上限都设为 200，避免在栈扩展时搬移 C++ 语义值。Espressif GCC 14.2 在 -Os 下给出的 giac_yyparse 静态栈帧从 40,448 降到 2,448 字节，记录见 build/p4-probe/input_parser.su。M1 题组的任务栈观测见下文，深层嵌套的边界仍待验证。

该辅助检查的成功标志为 `PASS ESP32-P4 partial link (caseval, parser, lexer defined; no firmware)`。完整源码构建另外编入 global.cc、usual.cc 等依赖，单线程求值。bf_runtime.c 在 C++ 静态构造前提供 libbf 的分配器；全局配置关闭系统账户目录查询。语法错误诊断使用调用者持有的输入文本，避免读取词法分析器局部字符串。保留间接引用的数学函数注册单元和符号绘图对象；板端未引入 Xcas 界面、FLTK、OpenGL 或网络组件来求值。上游文件帮助、进程管理等可选命令未列入板端验收。

### 真机验收

2026-12-08 在 Tab5（ESP32-P4 v1.3，COM7）实测通过。全片备份 16,777,216 字节，经 esptool 在地址 0x0 校验摘要一致后刷写。引导程序、分区表、应用分别通过写后校验。复位后，在同一串口会话运行 `tests/m1.tsv`，得到 `PASS 6/6 (COM7, one device session)`，包括非法输入后继续求值。

Tab5 工程位于 `ports/tab5`。为 16 MiB Flash 配置单一 14 MiB factory 分区。Tab5 专用的链接片段将 Giac 零初始化数据放入 PSRAM。串口使用 USB Serial/JTAG，单行最多 1024 字节。输入 `factor(x^2-1)` 实测返回 `(x-1)*(x+1)`。

首次通过真机验收的应用镜像保存在 `backups/pocketcas-m1/pocketcas.bin`，大小为 10,399,936 字节，factory 位于 0x10000，剩余 4,280,128 字节。链接映射中的 .ext_ram.bss 为 3,244,856 字节，这是静态预留量。esptool 镜像校验通过，其头部标明 ESP32-P4、ESP-IDF v5.4.2、可接受芯片修订 v0.1 至 v1.99。镜像的 SHA-256 为 `140e0361ea002692e3264ed7203f54f7e58e915049b60063364f1b4496dd5f41`。

本机原始备份和 SHA-256 清单位于 `backups/tab5-original-20261208-144701/`。要复跑验收，关闭占用 COM7 的串口监视器，执行下列命令。脚本只发送表达式并核对结果，无需重新刷写。

```powershell
& C:/Espressif/tools/python/v5.4.2/venv/Scripts/python.exe tests/serial_m1.py COM7
```

### M1 内存测量

2026-12-08 仅在 COM7 的 0x10000 更新了测量版应用，写入校验通过。镜像为 10,401,664 字节，SHA-256 为 `594280a4fb6fbcda8674d470b67a84e787c37d899fc718df93a2088fbfb19158`。复位后的首次求值即开始采样，三轮共 18/18 通过。测量后另跑普通串口模式，6/6 通过。[18 条原始设备记录](tests/results/tab5-m1-memory-20261208.json)

| 实测项 | 结果 |
|---|---:|
| 第一题开始时片内可用堆 | 506,667 B |
| 首次精确分数求值期间的片内堆降幅 | 2,368 B |
| 第二、三轮中最大的单题片内堆降幅 | 1,384 B（第三轮分解 x²−4） |
| 全部测量窗口内的最低片内堆余量 | 499,175 B |
| 各窗口的 PSRAM 可用堆（起点、低点、终点） | 均为 30,282,792 B |
| 65,536 B 主任务栈的历史最低余量 | 60,044 B，对应已触及约 5,492 B |

三轮最后一次求值后的片内可用堆依次为 503,387、501,459、499,991 B。第一题前到第十八题后共减少 6,676 B。Giac 的 `caseval` 会在会话中保留输入和输出历史，本次计数包含会话状态及系统分配，未逐项归因。上述读数覆盖本题组，不能据此确定复杂表达式的内存上限。

测量版接受串口输入 `:mem 表达式`。普通输入沿用原有输出。要得到刚启动时首次使用 Giac 的数据，先在测量版启动后、输入任何题目之前运行下列命令。脚本在同一个设备会话中执行三轮六题，逐题核对数学结果，全部通过后写出 18 条记录。已使用过的会话可按同样方法测量热态。

```powershell
& C:/Espressif/tools/python/v5.4.2/venv/Scripts/python.exe tests/serial_m1.py COM7 --memory-report build/m1-memory.json
```

原始计数单位为字节。片内与外部可按字节访问的堆分别记录求值前、窗口内最低和求值后的空闲量。窗口包含输入字符串、Giac 求值和结果文本，结束取样时仍持有结果，随后才打印串口回复。监视器的小块分配已计入起点。IDF 对匹配的多个堆区域分别跟踪最低值再求和，各区域低点未必同时发生，因此“求值前减最低”是整个系统在该窗口内额外堆需求的保守估计。任务栈读数是主任务自创建以来的历史最低剩余量，包含串口和测量代码。

后续交互参考由用户指定为 [PicoCalc Scalar](https://forum.clockworkpi.com/t/scalar-advanced-scientific-calculation-package-for-picocalc/24029/3)。

## TODO · 内存不足时的处理

- [ ] 在 Tab5 上评估适合放入 PSRAM 的大缓冲区，在创建时选择分配位置。用相同负载比较调整前后的片内堆最低余量，并复跑 M1 六题。
- [ ] 支持长会话历史归档。将旧题的输入和精确结果写入本机存储，确认写入成功后释放可回收的内存，按需读回。真机验收覆盖旧题调回、写入失败后历史仍可用，以及被变量、函数或其他历史条目引用的值仍可求值。
- [ ] 验证单题内存耗尽后的恢复。让一次求值触发分配失败，检查设备能提示“内存不足”，并在同一会话继续计算 `1/3 + 1/6` 得到 `1/2`。
