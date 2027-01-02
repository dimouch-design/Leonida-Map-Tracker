<p align="center">
  <img src="docs/images/banner.png" alt="Leonida-Map-Tracker：在游戏地图上显示收集品和你的进度" width="100%">
</p>

<p align="center">
  <b>收集品和你的进度，直接显示在游戏自己的地图上。</b>
</p>

<p align="center">
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest"><img src="https://img.shields.io/github/v/release/dimouch-design/Leonida-Map-Tracker?style=for-the-badge&logo=github&label=%E4%B8%8B%E8%BD%BD&color=8b5cf6" alt="下载"></a>
  <a href="https://github.com/dimouch-design/Leonida-Map-Tracker/releases"><img src="https://img.shields.io/github/downloads/dimouch-design/Leonida-Map-Tracker/total?style=for-the-badge&label=%E4%B8%8B%E8%BD%BD%E6%AC%A1%E6%95%B0&color=22c55e" alt="下载次数"></a>
  <a href="CHANGELOG.md"><img src="https://img.shields.io/badge/-%E6%9B%B4%E6%96%B0%E6%97%A5%E5%BF%97%EF%BC%88%E6%B3%95%E8%AF%AD%EF%BC%89-0ea5e9?style=for-the-badge&logo=bookstack&logoColor=white" alt="更新日志（法语）"></a>
</p>

<p align="center">
  <sub>模组支持 10 种语言</sub><br>
  <a href="README.md"><img src="docs/flags/gb.svg" height="14" alt="" title="English"> English</a> · <a href="README-FR.md"><img src="docs/flags/fr.svg" height="14" alt="" title="Français"> Français</a> · <a href="README-DE.md"><img src="docs/flags/de.svg" height="14" alt="" title="Deutsch"> Deutsch</a> · <a href="README-ES.md"><img src="docs/flags/es.svg" height="14" alt="" title="Español"> Español</a> · <a href="README-PT-BR.md"><img src="docs/flags/br.svg" height="14" alt="" title="Português (BR)"> Português (BR)</a> · <a href="README-IT.md"><img src="docs/flags/it.svg" height="14" alt="" title="Italiano"> Italiano</a> · <a href="README-PL.md"><img src="docs/flags/pl.svg" height="14" alt="" title="Polski"> Polski</a> · <a href="README-RU.md"><img src="docs/flags/ru.svg" height="14" alt="" title="Русский"> Русский</a> · <b><img src="docs/flags/cn.svg" height="14" alt="" title="中文"> 中文</b> · <span title="العربية">العربية</span>
</p>

<p align="center">
  <a href="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker"><img src="https://www.codefactor.io/repository/github/dimouch-design/leonida-map-tracker/badge" alt="CodeFactor"></a>
</p>

<p align="center">
  <sub>版本 1.58 · 游戏版本 <code>1794606036</code> · VODKA + ViceHook 或 VISE · 模组作者 <b>Dimouch-Mod</b><br>
  LeonidaInteractiveMap 1.0.0 的非官方衍生版本（<a href="#许可与致谢">致谢</a>）</sub>
</p>

---

一个 `.asi` 插件，把收集品和兴趣点显示在**游戏自己的地图上**，大地图和小地图都有。你找到的很多东西，它会**自动勾选**。

<p align="center">
  <img src="docs/images/menu-zh.webp" alt="菜单的四个页面：成就、首页、进度和统计" width="100%">
  <br><sub>菜单（<code>N</code>）的四个页面：成就、首页、进度和统计。由模组在游戏外绘制，数字仅为示例。</sub>
</p>

- 🗺️ **约 7,700 个点位**显示在暂停地图上，每个都有攻略卡，可用鼠标或手柄操作。
- ✅ **自动勾选**：模组会询问游戏你找到了什么。很多物品连安装模组之前找到的也能勾上。
- 🏆 **游戏的 54 个成就**：进行中、未开始、已解锁，以及每个成就的要求。**1.56 新增。**
- 💯 **你的 100% 之路**：游戏统计的内容，一个目标一个目标列出，还有你还差什么。
- 📊 **统计和徽章**：游戏自己记录的 50 项数据、你的纪录，以及 100 颗可获得的星星。你以前完成的也算。
- 🏙️ **按区域查看进度**：29 个区域，各自的完成百分比，以及该区域剩余物品的巡游路线。
- 📍 **小地图**：最近的未收集物品，用游戏标记或模组图标显示。需要在菜单中开启。
- 🔎 **筛选、搜索、自定义预设**和传送，全部在游戏内的菜单中完成。
- 🧭 **导航和巡游**：用游戏的 GPS 导航到最近的物品，或者巡游最近的 10 个，一站接一站。
- 🎮 **游戏中的手柄菜单**（R3 + ↓）：导航、巡游、传送、分类和显示，不用放下手柄。
- 🙈 **搜索范围**：不剧透，每个未收集的物品只显示在一个 25 到 150 米的圆圈里。
- 🇨🇳 **中文**：菜单、提示信息、29 个区域名称、MapGenie 全部点位与攻略卡以及游民星空（Gamersky）点位均为完整简体中文。欢迎指正。

**快速跳转**：[1.56 版新内容](#156-版新内容) · [安装](#安装) · [更新](#更新) · [切换到中文](#切换到中文) · [按键](#按键) · [菜单逐页介绍](#菜单逐页介绍) · [地图](#地图) · [小地图](#小地图) · [你的 100% 之路](#你的-100-之路) · [统计](#统计) · [Leonida 徽章](#leonida-徽章) · [游戏成就](#游戏成就) · [哪些物品会自动勾选](#哪些物品会自动勾选) · [常见问题](#常见问题) · [兼容性](#兼容性) · [隐私与安全](#隐私与安全) · [许可与致谢](#许可与致谢)

## 1.56 版新内容

**1.58** 新增 **95 张照片**（现在共有 131 个标记显示实地照片），**十二个重复显示的保险箱现在各只有一个标记**，并且**仅使用 ViceHook 时，游戏图标更容易分辨**。在 PengVIn 上，暂停地图的标记不再闪烁。**1.57** 会逐个勾选沉船宝藏；使用键鼠控制模组时，菜单中的点击不再穿透到后面的地图。以下内容均来自 1.56。

<p align="center">
  <img src="docs/images/achievement-unlocked.webp" alt="游戏中：大标题提示成就 In The Beginning… 已解锁" width="100%">
  <br><sub>刚刚解锁的成就，在 VISE 下由游戏显示（此处界面为法语）。</sub>
</p>

- **游戏的 54 个成就，都在“成就”页**：进行中的带进度条，还有未开始的和已解锁的。不需要其他模组。
- **以前解锁的成就会自动找回**，载入存档后一分钟之内完成。
- **游戏中的大标题提示**，带成就名称和提示音，在解锁几秒后出现。中文界面下标题为英文（“ACHIEVEMENT UNLOCKED”），因为游戏字体可能没有中文字。
- **“➜”带你去最近的地点**，适用于与地图有关的成就。
- **首页**显示最接近完成的两个成就。

## 安装

**前提**：游戏在 VODKA 下运行，并且已安装 **ViceHook**（`ViceHook.dll` 位于 `mods` 文件夹中）。

**推荐使用 [VISE](https://github.com/letilav0/VISE) 以获得最佳效果**，而不是只用 ViceHook。VISE 可以运行 ViceHook 模组（它自带 ViceHook），在 VISE 下，游戏标记会显示模组的彩色图标，小地图和大地图上都有，而且不会偏移。这时请把 `LeonidaNativeMap.asi` 和 `LeonidaMap` 复制到 `plugins` 而不是 `mods`。只用 ViceHook 也仍然可以：只是它暂时还不能在大地图上显示这些图标（[已报告](https://github.com/0x000NULL/vicehook/issues/86)）。推荐 VISE 1.3.0。

**其他移植版本**只要游戏版本相同（`1794606036`）并使用 ViceHook，应该也能用，但未经测试。

**没有 `ViceHook.dll`**？它是一个独立的程序，不包含在模组的压缩包里：

1. 从 [ViceHook 官方页面](https://github.com/0x000NULL/vicehook/releases/latest)（*Assets* 部分）下载 `ViceHook-<版本>-windows-x64.zip`。
2. 关闭游戏，解压压缩包，运行 `install.bat`。它会自己找到 `mods` 文件夹。

模组已用 ViceHook 0.10.0 和 0.3.3 测试。

**安装模组**：

1. **关闭游戏**。
2. 从 [Releases](https://github.com/dimouch-design/Leonida-Map-Tracker/releases/latest) 页面（*Assets* 部分）**下载** `Leonida-Map-Tracker-<版本>.zip`。
3. **解压**压缩包。
4. **打开游戏的 `mods` 文件夹**。就是放着 `ViceHook.dll` 的那个文件夹，通常是 `<VODKA 文件夹>\mods`。
5. 把压缩包中 `mods` 文件夹里的两样东西**复制**过去：`LeonidaNativeMap.asi` 和 `LeonidaMap` 文件夹。
6. **启动游戏**，载入存档，然后**打开地图**。按 `N` 打开菜单。

## 更新

关闭游戏，替换 `LeonidaNativeMap.asi` 以及 `data` 和 `icons` 文件夹。保留 `LeonidaNativeMap.ini`、`filters.txt`、`presets.txt`、`progress.json`、`stats.json` 和 `learned_items.txt`。里面保存着你的设置、筛选、预设、进度和已学到的对应关系。

<details>
<summary><b>检查、卸载、VISE</b></summary>

- **使用 VISE**（推荐）：把同样的文件复制到 `plugins` 文件夹，而不是 `mods`。日志文件是 `vodka.exe` 旁边的 `vise.log`；模组的日志行以 `[ViceHook] [LeonidaMap]` 开头。
- **检查是否在运行**：`mods\ViceHook.log` 中有一行 `Initializing LeonidaNativeMap v1.58`。
- **一次只用一个地图模组**：删除 `LeonidaMap.asi`（原版）以及本模组用其他名字保存的旧副本。否则它们也会一起被载入。
- **你的进度**保存在 `LeonidaMap\progress.json`，旁边还有一份备份（`progress.json.bak`）。想从零开始，就关闭游戏并删除这两个文件。
- **恢复进度**：每个游戏日保留一份副本，在设置中点击两次即可恢复。
- **与已加载的存档对齐**：新开一局或读取了较早的存档？设置里的一个按钮会取消该存档中没有的勾选。
- **卸载**：删除 `LeonidaNativeMap.asi` 和 `LeonidaMap` 文件夹。

</details>

## 切换到中文

打开地图，按 `N`。在设置中的“界面语言 / Language”下选择 **中文**。首次启动时，如果 Windows 的语言是模组支持的语言之一，会自动选用它。中文字体会在 Windows 中查找。

| 来源 | 中文 |
|---|---|
| 菜单和提示信息 | 完整简体中文 |
| MapGenie | 完整简体中文（含新增点位与流程攻略） |
| 游民星空（Gamersky） | 原生中文文本 |

发现翻译有错误？欢迎提交 [Issue](https://github.com/dimouch-design/Leonida-Map-Tracker/issues) 或 Pull Request。翻译文件的结构见 [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker)。

## 按键

| 按键 | 作用 |
|---|---|
| `N` | 打开或关闭菜单（筛选、搜索、设置） |
| `O` | 在地图上显示或隐藏模组图标 |
| `C`（PengVIn 为 `T`） | 把鼠标指针下的点位标记为已收集 |
| `G` | 传送到鼠标指针下的点位 |
| `U` | 导航：在游戏中导航到筛选里最近的未收集物品，在地图上导航到鼠标指针下的点位（再按一次：清除）。每找到一个，就自动导航到下一个 |
| `Shift` + `U` | 巡游：最近的 10 个物品（游戏中取自你的筛选，地图上取自该点位的分类），一站接一站 |
| R3 + ↓（手柄） | 游戏中：打开或关闭手柄菜单 |
| `Tab` | 切换数据源（MapGenie、游民星空、双源） |
| `[` / `]` | 把与地图的同步调整 5 毫秒。游戏中，小地图显示模组图标时，这对小地图生效 |

**更改按键**：在菜单中打开设置，在“按键”部分点击对应的行，然后按下新按键。按 Backspace 可以取消该按键。

移动地图时图标超前或落后？那就在设置中试试自动同步延迟。

## 菜单逐页介绍

| 页面 | 内容 |
|---|---|
| **首页** | 游戏进度、本次游玩、即将完成的内容（带“前往”按钮）、最接近的两颗星和两个成就、最近七天的物品、最新徽章 |
| **地图** | 十二大类筛选、搜索、快捷筛选和你的预设 |
| **进度** | 游戏的 35 个目标，或 29 个区域 |
| **统计** | 50 项数据，总计或本次游玩，以及你的纪录 |
| **成就** | 游戏的 54 个成就，以及 Leonida 徽章 |
| **显示设置** | 主题，然后是最常用的设置 |

<p align="center">
  <img src="docs/images/themes.webp" alt="模组菜单的四种主题：霓虹、像素、贴纸和余烬" width="100%">
  <br><sub>菜单的四种主题：霓虹（Neon）、像素（Arcade）、贴纸（Stickers）和余烬（Ember），由模组在游戏外绘制。</sub>
</p>

- **专属图标**，每类物品一个，有**四种主题**：霓虹、像素、贴纸和余烬。菜单、攻略卡和收集进度面板也会使用相同的风格。在设置最上方点一下就能切换。
- **图标可以独立于主题**：“图标”设置提供“跟随主题”、“游戏风格”（和游戏中的地点一样）、“圆点”（圆形，颜色鲜明）和“深色”。
- **第一次打开地图时的设置向导**：语言、点位、第一个筛选、小地图、提示音。可以在设置中再次打开。
- **手柄菜单**：在游戏中（不是在暂停地图上）按 R3 + 方向键下，打开一个小菜单：你的进度、最近的物品（或巡游的当前站）以及 200 米内还差几个；导航、巡游和传送到最近的物品，可针对全部筛选或某个分类；巡游长度；搜索范围；标记为已找到；还有**显示**部分（地图图标、小地图模式直到“无”、显示或隐藏已找到的物品）。上下选择，左右调整，A/✕ 确定，B/○ 退出。菜单打开时会接管游戏的按键；在车里时，驾驶仍由游戏控制。组合键可在设置中更改（按键部分）；在 `.ini` 中设置 `pad_menu=0` 可关闭它。

<p align="center">
  <img src="docs/images/icon-packs.webp" alt="三套图标：游戏风格、圆点和深色" width="720">
  <br><sub>从上到下：游戏风格、圆点、深色。</sub>
</p>

## 地图

<p align="center">
  <img src="docs/images/carte-fiche-suivi.webp" alt="游戏地图，带有模组图标和物品攻略卡" width="100%">
  <br><sub>游戏地图，带有模组图标和攻略卡（1.33 版截图，VISE 下，界面为法语）。</sub>
</p>

- **在暂停地图上**：MapGenie 数据源约 7,700 个点位（包括 645 个原本只有游民星空才有的点位，默认隐藏），也可以选择游民星空数据源。在超宽屏下位置也是正确的。**用鼠标或手柄的选择圈**悬停时，会出现攻略卡，显示标题、地点、距离和状态。使用手柄时：**按住 Y/△** 把攻略卡上的物品标记为已找到，**按住 X/□** 传送过去（不在游戏图标上时，X 还会放置一个游戏标记；短按 X 将其移除）。
- **箱子、保险箱和其他地点**：1,411 个黄色箱子、133 个 SCOOP 集装箱和 277 个 SCOOP 货箱、309 个保险箱（已知密码的会显示）、519 个街头遭遇等。默认隐藏。
- **该做什么**：攻略卡会说明这个地点要做的事（拾取、扫描、特技、比赛……）。游戏暂时关闭的抢劫地点会带有禁止通行标志。
- **十二大类筛选**，点一下即可显示或隐藏；“›”可逐个展开分类。
- **筛选和预设**：筛选会保留到下次游戏。最多可以用名字保存八个自己的组合。
- **收集进度**：一个面板，按分组显示还缺什么。菜单打开时可以用鼠标拖动它。
- **记录（默认关闭）**：打开“实地记录（点位照片与位置）”设置后，每拾取一件物品，模组都会保存几张游戏画面和你的位置。之后卡片会显示这些图片，标记也会移到物品真正所在的地方。所有内容只留在你的电脑上（`LeonidaMap\releves`），不会发送任何东西。图片需要 Windows 11。“编辑备注”可以写下你自己的备注。
- **卡片中的照片**：131 个标记会用图片显示地点，以后还会增加。“分享”会为模组准备一份你自己照片的副本，不会自动发送：见 [PHOTOS.md](PHOTOS.md#share-a-photo-for-the-marker-cards)（英文和法文）。

<p align="center">
  <img src="docs/images/map-badges-zh.webp" alt="左：地图页和筛选大类。右：Leonida 徽章。数字仅为示例。" width="720">
  <br><sub>左：地图页和筛选大类。右：Leonida 徽章。数字仅为示例。</sub>
</p>

- **导航和巡游**：`U` 把游戏的目标点和 GPS 路线设到你筛选中最近的未收集物品（在地图上：设到鼠标指针下的点位）。找到之后，目标会跳到同一分类的下一个。`Shift` + `U` 开始巡游最近的 10 个物品（5 到 20 个）；当物品被找到，或者你已经走近又离开时，目标会自动前往下一站。菜单打开时，也可以用攻略卡上的按钮完成这两项操作。使用 VISE 0.9.8 或更新版本时，导航和巡游有自己的路线，画法和任务路线一样：你的目标点仍然归你，两条路线同时显示（`.ini` 中 `route_slot=0`：和以前一样）。
- **搜索范围（不剧透）**：“搜索范围”设置（在地图部分，或在手柄菜单中）：25、50、100 或 150 米。每个还没找到的物品只显示为一个包含它的圆圈，而且圆圈始终不变；物品永远不在圆心。导航、巡游、传送和小地图都指向这个圆圈；攻略卡会隐藏攻略文字。实在找不到？在攻略卡或手柄菜单中点“显示精确位置”。

<p align="center">
  <img src="docs/images/itineraire.webp" alt="模组把游戏目标点设到 83 米外的一个水桶上" width="70%">
  <br><sub>从攻略卡开始的巡游：目标点在最近的水桶上（83 米）。使用 VISE 时，标记会显示模组的图标。</sub>
</p>

## 小地图

<p align="center">
  <img src="docs/images/mini-carte.webp" alt="VISE 下游戏小地图显示模组图标" width="460">
  <br><sub>小地图上最近的未收集物品，在 VISE 下显示模组的图标。</sub>
</p>

- **小地图上的图标**：游戏会显示 300 米内**最近的 5、10 或 20 个未收集物品**。默认是**关闭**的。
- **使用 VISE（推荐）**：游戏标记会以你的主题显示模组的图标，小地图和大地图上都有。由游戏自己绘制，不会偏移。把“小地图”设为“游戏标记（模组图标）”。游戏过程中可以更换主题；在 `.ini` 中设置 `vise_icons=0` 可保留游戏原来的图标。游戏在模组标记上显示的小卡片会写出物品的名称（`blip_names=0`：“Pick-up”，游戏原来的文字）。
- **或者使用模组图标**：把“小地图”设为“模组图标”。模组会以你的主题绘制自己的图标。还要把“游戏小地图大小”设得和游戏中一样。这是**实验功能**：如果图标偏移太多，请改回“游戏标记”。

## 你的 100% 之路

- **你的 100% 之路**：**进度**页显示游戏的总进度和它的 **35 个目标**，快完成的排在最前。点击某个目标，只显示它还剩下的内容。再点一次恢复你的筛选。有些目标没有点位，例如金钱、动物或挑战。
- **按区域**：地图上的内容分为 **29 个区域**，显示百分比和剩余数量。点击后只显示该区域还缺的，并提供**巡游**。不包括剧情和金钱。

## 统计

- **游戏自己记录的 50 项数据**：最长翘头距离、开枪次数、行驶距离、赚到的钱、甩掉的通缉星……可看整个存档或仅本次游玩。模组只读取这些数据。
- **你的纪录**：打破纪录时，打开地图会有提示。
- **每天拾取的物品数**，从 1.55 开始统计。全部保存在你的电脑上：`LeonidaMap\stats.json`。

## Leonida 徽章

**33 个三星徽章和 1 个隐藏徽章，共 100 颗星。** 你以前完成的内容从首次启动起就计入。这些是模组自己的徽章，与游戏成就分开：两者都在“成就”页，各占一半。获得新星时，打开地图会有提示；可在 显示设置 > 最常用 > “徽章提示”中关闭。

## 游戏成就

“成就”页列出**游戏的 54 个成就**：进行中的带进度条，还有未开始的和已解锁的。每个都写明要求；成就名称保留英文。

- **以前解锁的成就会自动找回**，一分钟之内完成。游戏不提供解锁时间：1.56 之前的显示对勾，之后的显示日期。
- **大标题提示**由游戏自己绘制，因此需要 VISE。没有 VISE 时你会听到提示音，文字提示则等到你打开地图或菜单时出现。
- **“➜”带你去最近的地点**：特技、射击场、比赛、无人机、冥想、WAiNK、收藏卡、帮派、大型银行……
- **五个隐藏成就**在你点击之前不会显示内容。
- **关闭提示**：显示设置 > 最常用 > “成就提示”（`achievement_notice=0`）。

**工作原理**：模组监听游戏发送的成就消息，不作任何更改，而且只在它认识的游戏版本上运行。它不会修改任何成就。编号、百分比和日期只保存在你电脑上的 `stats.json` 中。如果同时使用 Meritline 等其他成就模组，两者可以一起运行，Leonida-Map-Tracker 不会再发提示。

**已在游戏中试用**，仅限一台电脑，使用 VODKA Continued 1.1.6 beta 1 和 VISE 1.2.0，之后又使用 1.1.6 beta 2 和 VISE 1.3.0。未试用：没有 VISE 的 ViceHook。在 PengVIn（Linux）下暂时无法读取游戏成就；徽章可正常使用。

## 哪些物品会自动勾选

**与游戏同步**：游戏报告为已找到的物品会被勾选，可以选择播放一声短提示音。模组永远不会取消勾选。

根据物品种类不同，游戏会准确告诉模组你找到了哪一个，或者只告诉它找到了一个，或者什么都不说。简单来说：

- **自动勾选，包括安装模组之前找到的**：收藏卡、火烈鸟、换书、金币、独特武器、非法据点、特技、抢劫、无人机、竞速挑战、射击场、WAiNK 地点、水下发现、篮球架、几乎全部街头艺术、杂志中的风格和纹身、实验室、Moses 和 Randy 的载具。
- **自动勾选，但只从现在开始**：杂志、书籍和漫画、手表、陨石、低空跳伞、冥想、可拖走的 ATM、特色载具（扫描时）；稀有载具（上车时）。
- **手动**：普通 ATM、联系人以及其他物品。

例外情况见下表。

<details>
<summary><b>按物品种类列出的表格</b></summary>

| 种类 | 安装模组前找到的 | 之后找到的 |
|---|---|---|
| 收藏卡、火烈鸟、换书、金币、100 个篮球架中的 46 个 | ✅ 载入存档时 | ✅ 自动 |
| Kenton 的宝藏（按沉船） | ✅ 整艘沉船一起勾选：有 5 件和 7 件宝藏的两艘及 Ocio 各自单独，三艘各有 6 件的一起 | ✅ 60 米内最近的一个 |
| 非法据点（40）及其保险箱（40） | ✅ 游戏报告为已完成的地点 | ✅ 自动 |
| 独特武器变体（98） | ✅ Jason 或 Lucia 的物品栏中有这把武器时 | ✅ 获得时 |
| 杂志、书籍和漫画 | ✋ 手动 | ✅ 通过游戏的计数器，勾选 60 米内最近的一个 |
| WAiNK 地点、水下发现、篮球架、Jason 的风格；几乎全部：Ahol 的街头艺术（103/112）、Lucia 的风格（13/15）、纹身（13/17） | ✅ 载入存档时 | ✅ 自动 |
| 这些种类的其余部分、手表、陨石、无名物品 | ✋ 手动。例外：已全部找到的种类（街头艺术、手表、纹身、Lucia 的风格、四个卡牌系列），以及模组以前识别过的物品 | ✅ 60 米内最近的一个 |
| 特技：特技跳跃、桥下穿越、刀锋飞行（372） | ✅ 载入存档时 | ✅ 自动 |
| 低空跳伞（25） | ✋ 手动，除非全部完成 | ✅ 你最近两分钟路线上最近的起跳点 |
| 冥想地点 | ✋ 手动 | ✅ 60 米内最近的一个 |
| 抢劫：便利店、酒类商店、快餐店、珠宝店、当铺、银行、发薪日贷款（168 个地点） | ✅ 载入时，只要某个地点被抢过一次 | ✅ 自动 |
| Top Fun 无人机（42 条路线） | ✅ 载入时，只要某条路线已完成 | ✅ 自动 |
| 竞速挑战（13） | ✅ 载入时，铜牌及以上 | ✅ 自动 |
| 射击场（12） | ✅ 载入时，只要每个赛道至少获得铜牌 | ✅ 自动 |
| 比赛（40） | ✅ 一条赛道的比赛全部赢得后，整条赛道一起勾选 | ✅ 整条赛道一起勾选 |
| 可拖走的 ATM（127） | ✋ 手动 | ✅ 你刚刚拉走的那台 |
| 实验室（20）、Moses（7）和 Randy（9）的载具 | ✅ 读取存档时 | ✅ 自动 |
| 部分支持：支线任务、街头遭遇、健身房会员、迷你高尔夫、台球、街机、怀曼的找车目标 | ✅ 读取存档时（游戏标记为已完成的） | ✅ 自动 |
| 特色载具（237） | ✋ 手动：游戏只给出数量 | ✅ 你刚刚扫描的那辆 |
| 稀有载具（11） | ✋ 手动：游戏不保留记录 | ✅ 在其标记处上车时 |
| 黄色箱子（1,411） | ✅ 载入时，游戏仍记得的那些；✋ 最早的需手动 | ✅ 自动，两个位置不准确的标记除外 |
| SCOOP 集装箱（133）和货箱（277） | ✅ 载入时，游戏仍记得的那些 | ✅ 自动 |
| 普通 ATM、联系人、其他所有物品 | ✋ 手动 | ✋ 手动 |

</details>

找到物品后，可能需要几秒到一分钟。请在附近多待一会儿，因为模组会勾选最近的点位。

## 常见问题

- **打开地图时屏幕变黑**：有其他窗口挡在游戏前面，例如 Discord 或某个通知。点击一下或按 Alt+Tab 就能回到游戏。这不是模组的问题。
- **与 [TrueKeys](https://github.com/FiveNine/truekeys) 一起使用时，一个按键会触发两件事**：两个模组都使用 `N`、`C` 和 `Tab`。请在设置中改用其他按键，例如 `F9`、`K` 和 `J`。
- **Linux（Proton）**：从 1.26 起，地图和菜单应该能显示，但尚未得到确认。反馈请发到 [Issue 8](https://github.com/dimouch-design/Leonida-Map-Tracker/issues/8)。
- **什么都没出现**：在 `mods\ViceHook.log` 中查找 `Initializing LeonidaNativeMap`，并检查游戏版本。模组只支持 `1794606036`。
- **看不到成就**：载入存档后等待最多一分钟。游戏会在载入之后发送列表。

## 兼容性

| | |
|---|---|
| 游戏 | 仅限版本 `1794606036`（Xbox Series 1.0.2.1） |
| 环境 | VODKA 搭配 ViceHook 0.10.0 或 0.3.3，或者 **VISE 1.3.0（推荐）** |
| 操作 | 键盘和鼠标；手柄（Xbox、DualShock 4、DualSense）可用于地图、攻略卡和游戏中的菜单 |
| 其他模组 | 已与 Kerosene 和 Dispatch Life 一起使用，没有冲突。与 TrueKeys 有相同的按键，见上文 |

如果是其他游戏版本，地图显示、同步和小地图图标会自动关闭。

### 一起测试过的模组

它们与地图在同一次游戏中一起运行，VISE 日志中没有错误（2026 年 12 月 28 日，地图 1.48）。点击名称即可打开模组页面。

| 模组 | 测试版本 | 用途 |
|---|---|---|
| [Vodka Continued](https://git.gtahub.st/ClemEsBot1/vodka-continued) | 1.1.3 | 运行游戏 |
| [VISE](https://github.com/letilav0/VISE) | 1.2.0, 1.3.0 | 让其他模组运行 |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | 0.15.0-alpha, 0.15.7-alpha | 选项与修改器菜单 |
| [Vice Living](https://github.com/pictoe/vice-living) | 1.21 | 用手机购买房屋、汽车和商铺 |
| [Native First Person](https://github.com/0xAuro/NativeFirstPerson) | 0.6.0 | 用手柄切换第一人称视角 |
| [Meritline](https://github.com/iamdopamine/Meritline) | 1.8.1 | 游戏内成就 |
| [GTA VI Spotify Radio](https://github.com/c4k3ss/GTA-VI-Spotify-Radio) | 0.3.4 | 在电台轮盘中加入 Spotify 电台 |

VISE：推荐 1.3.0，并搭配 Kerosene 0.15.7-alpha：请同时更新两者。2027 年 1 月 2 日与地图 1.56 和 VODKA Continued 1.1.6 beta 2 一起试用过一小段时间；表中其他模组未与这些版本一起试用。请避开 VISE 1.2.5：它会让 `vise.log` 充满重复的错误（[问题 736](https://github.com/letilav0/VISE/issues/736)）。1.2.0 也可以使用。使用 1.0.1 时，我们每 2 到 3 秒就会卡顿一次（[问题 523](https://github.com/letilav0/VISE/issues/523)）；从 1.2.0 起卡顿消失，仅在一台电脑上测试过。部分玩家的 Windows Defender 会报告 `vise-luau.asi`（[问题 545](https://github.com/letilav0/VISE/issues/545)）；我们这里没有发现任何问题。

[避免冲突的设置（英文）](docs/MODS-COMPATIBLES.md#english)

## 隐私与安全

模组**只有在你允许新版本提醒时才会联网**（`update_check`）。这时它每次启动会访问一次自己的 GitHub 页面。它不会发送任何关于你或你游戏的信息，但 GitHub 会像任何网站一样看到你的 IP 地址。它不会下载或安装任何东西。

模组读取游戏的内存，但不会修改它。它只会放置和移除自己的地图图标，并且只写入自己的 `LeonidaMap` 文件夹。对于成就，它只监听游戏的消息，并原样放行。

## 自行编译

你需要 Visual Studio Build Tools 2022（MSVC x64）。

1. 运行 `build-fr\compile-local.cmd`。结果是 `build-fr\LeonidaNativeMap.asi`。
2. 用 `build-fr\leonida_native_verify.exe <已安装的 LeonidaMap 文件夹>` 检查它。
3. 把 `.asi` 复制到 `mods`，把 `assets` 的内容复制到 `mods\LeonidaMap`。

如何添加新语言，见 [TRADUIRE.md](TRADUIRE.md#translating-leonida-map-tracker)（英文和法文）。

## 社区

欢迎到 **[Fluxer 服务器](https://fluxer.gg/3ryuSGXq)** 和我们聊聊这个模组：公告、帮助、错误、想法、开发和翻译。错误也仍然可以在 [Issues](https://github.com/dimouch-design/Leonida-Map-Tracker/issues) 中报告。

## 许可与致谢

代码采用 [MIT 许可证](LICENSE)：原项目 © LeonidaInteractiveMap Contributors，Leonida-Map-Tracker © Dimouch-Mod。`assets/data/game_items.txt` 基于 [Save Garage](https://github.com/NotHGM/save-garage)，采用 [GPL-3.0](assets/data/game_items.LICENSE.md)。

地图数据来自 [MapGenie](https://mapgenie.io/grand-theft-auto-6/maps/leonida) 和[游民星空（Gamersky）](https://www.gamersky.com/tools/map/gta6/)。中文菜单是模组自己的翻译。扁平图标套装使用了 [Material Design Icons](https://pictogrammers.com/library/mdi/) 的图案（© Pictogrammers，[Apache-2.0](licenses/Material-Design-Icons-Apache-2.0.txt)）。完整的来源和贡献者列表见 [README](README.md#licences-and-credits)。我们能知道游戏在哪里给出成就，要感谢 [SumoNoir Achievements](https://github.com/Sumo1433/SumoNoir-Achievements)（[MIT](licenses/SumoNoir-Achievements-MIT.txt)）。谢谢！

地图数据、图标和图片归各自的所有者所有（MapGenie、游民星空、Rockstar Games）。本项目不包含任何游戏文件。它与 Rockstar Games、Take-Two Interactive、MapGenie 或游民星空没有任何关联。使用风险自负。
