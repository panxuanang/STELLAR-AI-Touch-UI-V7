# Touch UI V7 排错

## GitHub Actions 红色
优先搜索真正的 `error:`，不要只搜 `Error`，否则可能匹配到类似 `error-c.obj` 的目标文件名。

## 开机仍然进入对话页
如果 V7 正确应用，这不应该发生。先检查 Artifact 的 `BUILD_INFO.txt` 是否写着 Touch UI V7，再确认烧录的是新下载的 `merged-binary.bin`。

## AI 不会添加待办
确认服务端支持设备 MCP 工具调用，并让 AI 重新获取设备 tools list。可以先对 AI 说：
“列出我现在的待办事项。”
然后再说：
“今天晚上八点添加待办：运动。”

## 待办没有消失
设备时间必须已经联网同步。V7 在首页刷新和任何 todo MCP 操作时都会清理过期项目。
