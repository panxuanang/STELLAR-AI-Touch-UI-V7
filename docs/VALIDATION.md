# Touch UI V7 验证清单

`scripts/apply_mods.py` 会在 GitHub Actions 正式编译前检查：

- board 已改为 `StellarDisplay`
- WeChat Bubble 模式已关闭
- todo MCP tools 已注册到 board `InitializeTools()`
- 首页背景资产是 480×320
- 对话人物资产是 112×232
- 3.5 寸板专用字体已从 20px 调为 16px
- 启动页保护逻辑存在
- `system` 消息 page gate 存在
- 返回首页逻辑存在
- 2000ms / 120ms每像素滚动逻辑存在
- V5 的三条假待办字符串不存在
- NVS 待办与过期清理逻辑存在
- 不存在 V5 编译失败过的非法 LVGL opacity 常量
