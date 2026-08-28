# Touch UI V7 架构

## 1. 硬件层
继续使用 xiaozhi-esp32 原版 Waveshare ESP32-S3-Touch-LCD-3.5 板级初始化。
V7 不修改 ST7796、FT5x06 兼容触摸、SPI、I2C、PMIC、音频、摄像头初始化。

## 2. UI 层
`StellarDisplay : public SpiLcdDisplay`

首页使用 `stellar_home_bg.c` 的完整 480×320 RGB565 场景图作为底图，LVGL 只叠加：
- 日期
- 时间
- AI 状态
- 天气占位/未来真实数据
- 今日待办

这种方式避免 3.5 寸实机上四块 LVGL 重卡片产生割裂感。

## 3. 页面状态机
核心原则：启动默认首页。

只有以下事件允许打开 Chat：
- 用户点击首页人物/AI 区
- 设备真实进入 `kDeviceStateListening`
- 收到 `role=user` 的真实用户文本

`role=system` 永远不能打开 Chat。
`role=assistant` 只有在 `conversation_active_ == true` 时才能打开/更新 Chat。

## 4. 待办系统
`StellarTodoStore` 使用 `Settings("stellar_todo", ...)` 保存紧凑 JSON 到 NVS。

最多 8 条，字段：
- id
- text
- due（Unix 时间戳）

任何 UI 刷新、列表查询、增删操作都会先清理 `due <= now` 的过期条目。

## 5. MCP 工具
在该板 `InitializeTools()` 中额外注册：
- `self.stellar.todo.list`
- `self.stellar.todo.add`
- `self.stellar.todo.remove`
- `self.stellar.todo.clear`

这些是普通 MCP 工具，因此可以被后端 AI 发现并调用。
