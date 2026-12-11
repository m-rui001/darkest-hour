# 至暗时刻 / The Black Dog

扮演 1940 年 5 月 10 日之后的温斯顿·丘吉尔：打赢战争，也打赢大脑里的战争。
C++20 零依赖核心 + Web 前端的大战略 × 人物叙事（galgame）游戏。

> 丘吉尔生前从未被诊断为双相障碍。本作是基于现代精神医学的推测性文学再现，不是医学诊断。

## 这是什么

- **战时首相的一天**：红盒子里的呈文要批，战区训令要下，生产线要照看，国策要推；每天的时间由作息决定。
- **不作为有代价**：压着呈文不办，政权资本一天比一天掉得快，三周左右就会被下院推翻。勤勉而克制地玩，能撑满五年。
- **剧情记得你的决定**：关键场景的选项会改变后面的回响、演说稿的措辞和结局的"回望"；选错一步可能就是终局。
- **双相障碍**：情绪、精力、睡眠会按现代精神医学模型起伏，发作期会改变你的判断。

当前规模：683 场剧本（其中 355 场是"决定的后续"回响）、约 47 万字可见文本、15 个结局、169 位人物。

![地图室：战区训令与情报余波](docs/screenshots/map-room.jpg)

![场景：1940 年 5 月 13 日，下院](docs/screenshots/scene.jpg)

## 构建与运行

需要 C++20 编译器（MinGW / GCC / Clang / MSVC）、CMake ≥ 3.20；前端需要 Node.js ≥ 20。

```bash
cmake -S core -B core/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build core/build
./core/build/core_tests.exe .                      # 无头回归测试（758 项）
./core/build/darkest_hour.exe --lint               # 剧本 lint：加载错误与问题都要是 0

cd frontend && npm install && npm run build        # 前端产物 → frontend/dist

./core/build/darkest_hour.exe --open               # 启动服务并打开浏览器（http://127.0.0.1:8787/）
./core/build/darkest_hour.exe --port 8787          # 只启动服务
```

Windows 独立窗口（Win32 + WebView2）另需 [WebView2 SDK](https://www.nuget.org/packages/Microsoft.Web.WebView2)：
解压到任意目录，配置时加 `-DWEBVIEW2_DIR=<该目录>`，再构建目标 `dh_game`（产出 `至暗时刻.exe`）。
没有 SDK 时跳过这个目标，用 `darkest_hour.exe --open` 在浏览器里玩，功能完全一样。

### 无头试玩

```bash
./core/build/darkest_hour.exe --headless --days 2000 --continue-1945                 # 只推进时间：从不下批示
./core/build/darkest_hour.exe --headless --days 2000 --continue-1945 --active        # 勤勉的自动玩家
./core/build/darkest_hour.exe --headless --days 2000 --continue-1945 --active --humble   # 勤勉且管得住自大
./core/build/darkest_hour.exe --headless --days 2000 --continue-1945 --active --lazy     # 每天只批一份
```

其他开关：`--seed N`、`--hard`、`--trace [--trace-step N]`、`--no-propose`、`--no-posture-propose`、`--mc`、`--verbose`。
诊断用环境变量：`DH_LOG_CAPITAL=1`（资本收支）、`DH_LOG_IDLE=1`（怠政判定）、`DH_LOG_SPEND=1`（批示开支）。

## 目录

```
core/        C++20 零依赖核心：mind（情绪引擎）/ war（战争）/ narrative（剧本 DSL）/ sim / net
content/     剧本 .scn（scenes/1940…1945、echo/ 回响、daily、endings）+ 数据（人物、地点、国策、内阁）
frontend/    Vite + TypeScript：地图室、国策、内阁、书房、查特韦尔、日记 + 场景层 + 音频
assets/      portraits / backgrounds / illust / music / map / fonts + 各自的授权登记
tools/       地图生成、素材管线、文风扫描、端到端冒烟、分支缺口报告（branch_gap.py）
docs/        设计文档与接口契约
```

## 玩法要点

| 机制 | 说明 |
|---|---|
| 怠政 | 红盒子里有能批的呈文、钟点也够，却整天一件公事没办：资本每天 −3 起、逐日加码到 −8。读剧情、回私信、休息、治病不算办公。 |
| 政权资本 | 批示、提案、训令、演说、外交、阁员行动都要花资本；日产出约 +2.8。资本见底连续 5 天 → 不信任案。 |
| 战区训令 | 21 天没有新训令，准备度与士气下滑；同一战区 60 天内只能重申一次。 |
| 剧情回响 | 选项写入的标记会在若干天到若干周后触发回响（`content/scenes/echo/`），也会改写结局的回望段。 |
| 时间 | 一天四段（晨 / 昼 / 暮 / 夜），每段可办公的小时数由作息决定；F 全屏，Z 专注模式，A− / A＋ 缩放界面，D 日记，S 存档，O 设置。 |
| 时段窗口 | 召见只能晨间白天，邀宴只能在傍晚，演说、视察、谍战、阁员行动、外交、治疗、竞选各有各的钟点；按钮上标着「限 晨·昼」，不在时候时写明原因。 |
| 邀约 | 召见、邀宴、同席是请人来——交情深、心情好就来，积怨深就推掉。推掉不占时间、不花资本。 |
| 科研 | 课题做到头要掷一次骰子：只给档位词（十拿九稳 / 多半能成 / 五五开 / 没把握）。失败就退回四分之一进度，过一阵才能再提；红签催办是赶工，会压低把握。 |
| 情报 | 可信度、来源可靠度、泄露风险只给档位词。采信对了或错了，会在那个战区挂十二天余波：地图上插「情」旗，期间每天继续涨跌准备度与士气。 |
| 系统联动 | 炸弹机、巨人机让情报更准；情报经费与信任决定谁递得勤、递得准；坦克、高脚柜、喷气机、蚊式直接改陆空战力。 |

## 授权

源码与剧本文本以 [MIT](LICENSE) 发布。`assets/` 下的素材各有授权，不在 MIT 之内：

- 照片（肖像、背景）：公有领域 / CC0 / CC BY-SA，登记在 `assets/ASSETS_LICENSES.md`、`assets/raw/portraits/LICENSES.tsv`
- 地图底图：Natural Earth，公有领域，见 `assets/map/LICENSES.tsv`
- 配乐：CC BY 4.0（Kevin MacLeod，incompetech.com），署名见 `assets/music/CREDITS.md`
- 字体：SIL Open Font License 1.1，见 `assets/fonts/LICENSES.tsv`
- 插画：AI 合成，登记在 `assets/illust/LICENSES.tsv`；没有照片的人物用 AI 合成肖像，登记在 `assets/raw/portraits/LICENSES.tsv`

## 文档

设计总纲、心理医学模型、技术架构与剧本 DSL 在 `docs/`；接口契约以 `docs/03_技术架构与接口契约.md` 为准，
后续修订见 `docs/20`–`docs/25`。
