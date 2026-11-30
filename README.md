# 52 周句型计划 · AI Passport 固件

把 [52 周英语句型计划](52-week-plan.html)（B1 → C1）装进 FoloToy AI Passport：
一台随时掏出来看本周骨架、变体、例句的口袋句型卡。

## 功能

- **52 周完整内容内置**：骨架、三个变体、L1/L2/L3 例句、七天节奏、三查定额，
  全部编译进固件，离线可用
- **自动定位本周**：联网后 SNTP 对时（起点 2026-11-26），显示"第 N 天"进度条；
  未对时也能手动浏览全部 52 周
- **九个板块循环**：骨架 → 变体 1/2/3 → 例句 L1/L2/L3 → 七天 → 三查
  （一屏一块，不用滚动）
- 四个阶段用四种颜色区分（P1 交易型绿 / P2 协调型蓝 / P3 论证型棕 / P4 高级紫）
- 设置：定时关机（深睡）、屏幕亮度/自动熄屏、网络管理
- 配网热点 `Week52`（屏幕三键输密码，或手机连热点开 `192.168.4.1`）；
  Wi-Fi 只用于对时，不配网也能用

## 按键

| 操作 | 功能 |
|---|---|
| 上 / 下 | 上一周 / 下一周 |
| 确定（短按） | 切换板块：骨架 → 变体 1/2/3 → 例句 L1/L2/L3 → 七天 → 三查 |
| 确定（长按 0.85s） | 进入 / 退出设置；设置内逐级返回 |

## 刷写固件（无需安装开发环境）

1. Chrome / Edge 打开 <https://tool.folotoy.com/index>，设备开机用数据线连接
2. 在本仓库 **Actions** 页下载最新构建 artifact `Week52-firmware`：
   - `Week52-full.bin` —— 首次安装，地址 `0x0`
   - `build/Week52.bin` —— 后续升级，地址 `0x10000`（保留配网与设置）
3. 写入后自动重启即可使用

> 不要使用网页工具的"抹除"功能。分区表中 `cardid`（设备身份）与
> `recovery`（救砖）保持不动。

## 内容如何进固件

`tools/plan/extract_plan.py` 从 `52-week-plan.html` 解析 WEEKS / DAYS /
PHASE_NAME 三段 JS 字面量，校验 52 周完整性后生成 `main/plan_data.c`
（约 28 KB UTF-8 文本，放 Flash）。改内容只需改 HTML 再推送，CI 自动重建。

中文字体在 CI 生成：界面词汇用 16px/4bpp，内容汉字由 GB2312 全集
16px/1bpp fallback 覆盖（`tools/fonts/generate_fonts.sh`）。

## 路线图

- 周日录音任务：用设备麦克风录 7 句并回放（BSP 已带录音驱动）
- 每日打卡持久化（NVS 记录完成度）

## 致谢

基于 leo-radio / podcast-player 的 BSP、配网门户与 UI 框架；
字体 Noto Sans SC（SIL OFL）。MIT License。
