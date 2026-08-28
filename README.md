# 星语伴侣 / STELLAR AI — Touch UI V7

目标开发板：**Waveshare ESP32-S3-Touch-LCD-3.5（不是 3.5B）**  
显示方向：**480×320 横屏**  
上游源码：**78/xiaozhi-esp32**  
编译方式：**GitHub Actions 在线编译 → merged-binary.bin**

## 为什么做 V7

V5.1 已经能稳定联网运行，但实机暴露了三个产品级问题：

1. 开机会被启动阶段的系统消息错误切到对话页。
2. 首页在真实 3.5 寸屏上文字太大、卡片拥挤，和预览差距明显。
3. “今日待办”是演示文字，而不是用户真实说出来的待办。

V7 对这三个问题做了结构性修复。

## V7 的最终行为

### 开机

```text
上电 / 联网
→ 始终显示桌面首页
→ system/启动问候不会切到对话页
```

### 进入 AI

```text
点击中央人物 / AI 区
或按 BOOT / 唤醒进入 Listening
→ 打开星语对话页
```

### AI 长回答

```text
文字从顶部开始
→ 超出显示区域
→ 停 2000ms
→ 约 120ms/像素缓慢向下滚
→ 只滚一次
→ 滚到底停止
→ 等阅读完成后再自动回首页
```

对话页右上角还有 **返回首页**，不需要等自动返回。

## 真正的待办事项

V7 不再内置任何假待办。

设备通过 xiaozhi MCP 向 AI 提供四个工具：

- `self.stellar.todo.list`
- `self.stellar.todo.add`
- `self.stellar.todo.remove`
- `self.stellar.todo.clear`

你可以直接说：

```text
“帮我添加一个待办，今天晚上八点运动。”
“明天下午三点提醒我开会。”
“删除开会这个待办。”
“清空所有待办。”
```

待办会保存到开发板 NVS 中，重启不丢失。超过设定时间后，设备会自动清理该待办；首页只显示今天仍有效的待办。

如果用户只说“帮我记一个待办”但没有给时间，工具说明要求 AI 先询问到期时间，而不是胡乱创建一个永不过期的条目。

## 首页 UI

V7 首页不再由四块重卡片拼接，而是使用一张完整的 **480×320 浅色背景场景**。人物、房间和四个浅色信息区属于同一张图，LVGL 只叠加动态文本，因此更接近真正实机效果。

首页保留：
- 日期 / 时间
- AI 状态
- 天气（暂未接真实天气时显示“等待数据”）
- 今日待办
- 中央动漫人物

不显示：
- 网络状态
- 电量仪表盘
- 右上角 STELLAR AI 品牌块
- 假待办

## 工程结构

```text
.github/workflows/build-stellar-v7.yml
overlay/main/display/stellar/
├── stellar_display.cc
├── stellar_display.h
├── stellar_todo.cc
├── stellar_todo.h
├── stellar_home_bg.c
├── stellar_home_bg.h
├── stellar_chat_avatar.c
└── stellar_chat_avatar.h
scripts/
├── apply_mods.py
├── prepare_secret_config.py
└── image_to_lvgl_rgb565.py
preview/
docs/
```

## GitHub Actions 编译

1. 新建一个仓库，例如 `stellar-ai-touch-ui-v7`。
2. 解压本工程，把文件夹里面的内容上传到仓库根目录。
3. `.github` 如果网页不方便上传，在 GitHub 使用 `Add file → Create new file` 创建：

```text
.github/workflows/build-stellar-v7.yml
```

然后把根目录里的：

```text
build-stellar-v7.yml_COPY_THIS_TO_.github_workflows.txt
```

内容完整复制进去。
4. 打开 `Actions → Build STELLAR AI Touch UI V7 → Run workflow`。
5. 第一次 `upstream_ref` 保持 `main`。
6. 成功后下载 Artifact，里面会有：

```text
merged-binary.bin
STELLAR_AI_Touch_UI_V7_merged-binary.bin
SHA256SUMS.txt
BUILD_INFO.txt
```

直接烧录 `merged-binary.bin`。

## 维护原则

V7 继续坚持：**UI / 产品功能层与硬件底层分离**。除该板字体从 20px 改为 16px 外，不改 LCD/Touch/SPI/I2C/音频等硬件初始化。
