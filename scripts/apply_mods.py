#!/usr/bin/env python3
"""Apply STELLAR AI Touch UI V7 on top of 78/xiaozhi-esp32.

V7 keeps the V6 stability/todo fixes and applies the user-approved final home layout:
  * desktop is always the boot/default page
  * system/startup messages cannot force-open the chat page
  * chat has an explicit Return Home button and safe automatic return
  * no hard-coded fake todos
  * persistent voice-managed todos are exposed to the AI through MCP tools
  * expired todos are automatically removed
  * 3.5-inch board font is reduced from 20px to 16px for layout readability
  * desktop uses one integrated 480x320 background with three soft panels + bottom chat bar

Hardware drivers are intentionally untouched: LCD/ST7796, touch, SPI, I2C,
PMIC, audio and camera initialization stay from upstream.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
from pathlib import Path

BOARD_REL = Path("main/boards/waveshare/esp32-s3-touch-lcd-3.5")
BUILD_NAME = "esp32-s3-touch-lcd-3.5"


def copy_overlay(overlay: Path, source: Path) -> None:
    if not overlay.is_dir():
        raise SystemExit(f"Overlay directory not found: {overlay}")
    for item in overlay.rglob("*"):
        if item.is_dir():
            continue
        rel = item.relative_to(overlay)
        dst = source / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(item, dst)
        print(f"[copy] {rel}")


def patch_cmake(source: Path) -> None:
    path = source / "main/CMakeLists.txt"
    text = path.read_text(encoding="utf-8")

    additions = [
        '            "display/stellar/stellar_display.cc"',
        '            "display/stellar/stellar_todo.cc"',
        '            "display/stellar/stellar_home_bg.c"',
        '            "display/stellar/stellar_chat_avatar.c"',
    ]
    missing = [line for line in additions if line not in text]
    if missing:
        needle = '            "display/lcd_display.cc"'
        if needle not in text:
            raise SystemExit("Upstream CMake changed: display/lcd_display.cc anchor not found")
        text = text.replace(needle, needle + "\n" + "\n".join(missing), 1)
        print("[patch] main/CMakeLists.txt -> add STELLAR V7 sources")

    # Actual 3.5-inch photos showed 20px inherited text wrapping badly inside
    # 132px panels. Patch only this board's block to 16px; no other boards change.
    pattern = re.compile(
        r'(elseif\(CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_LCD_3_5\)\s*\n'
        r'\s*set\(BOARD_DIR "waveshare/esp32-s3-touch-lcd-3\.5"\)\s*\n'
        r'\s*set\(BUILTIN_TEXT_FONT )font_noto_sans_basic_20_4(\)\s*\n'
        r'\s*set\(BUILTIN_ICON_FONT )font_material_symbols_20_4(\))'
    )
    if "set(BUILTIN_TEXT_FONT font_noto_sans_basic_16_4)" not in text[
        max(0, text.find('elseif(CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_LCD_3_5)')):
        max(0, text.find('elseif(CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_LCD_3_5)')) + 500
    ]:
        text, count = pattern.subn(r'\1font_noto_sans_basic_16_4\2font_material_symbols_16_4\3', text, count=1)
        if count != 1:
            raise SystemExit("Upstream CMake changed: could not patch 3.5-inch board font 20px -> 16px")
        print("[patch] board font -> Noto Sans 16px")

    path.write_text(text, encoding="utf-8")


def find_function_close(text: str, function_signature: str) -> int:
    start = text.find(function_signature)
    if start < 0:
        raise SystemExit(f"Board source changed: function not found: {function_signature}")
    brace = text.find("{", start)
    if brace < 0:
        raise SystemExit(f"Board source changed: opening brace not found: {function_signature}")
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    raise SystemExit(f"Board source changed: closing brace not found: {function_signature}")


def patch_board(source: Path) -> None:
    board_file = source / BOARD_REL / "esp32-s3-touch-lcd-3.5.cc"
    if not board_file.exists():
        raise SystemExit(f"Expected board file not found: {board_file}")
    text = board_file.read_text(encoding="utf-8")

    display_include = '#include "display/stellar/stellar_display.h"'
    todo_include = '#include "display/stellar/stellar_todo.h"'
    anchor = '#include "display/lcd_display.h"'
    if display_include not in text:
        if anchor not in text:
            raise SystemExit("Board source changed: lcd_display include anchor not found")
        text = text.replace(anchor, anchor + "\n" + display_include + "\n" + todo_include, 1)
        print("[patch] board includes -> StellarDisplay + StellarTodoStore")
    elif todo_include not in text:
        text = text.replace(display_include, display_include + "\n" + todo_include, 1)

    if "new StellarDisplay(" not in text:
        text, count = re.subn(r'display_\s*=\s*new\s+SpiLcdDisplay\s*\(',
                              'display_ = new StellarDisplay(', text, count=1)
        if count != 1:
            raise SystemExit("Board source changed: expected one SpiLcdDisplay constructor")
        print("[patch] SpiLcdDisplay -> StellarDisplay")

    register_line = "        StellarTodoStore::RegisterMcpTools(mcp_server);"
    if register_line.strip() not in text:
        close = find_function_close(text, "void InitializeTools()")
        text = text[:close] + register_line + "\n    " + text[close:]
        print("[patch] InitializeTools -> register STELLAR todo MCP tools")

    board_file.write_text(text, encoding="utf-8")


def patch_board_config(source: Path) -> None:
    path = source / BOARD_REL / "config.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    target = next((b for b in data.get("builds", []) if b.get("name") == BUILD_NAME), None)
    if target is None:
        raise SystemExit(f"Board config no longer contains build name {BUILD_NAME}")

    options = list(target.get("sdkconfig_append", []))
    new_options = []
    seen = False
    for option in options:
        if option in ("CONFIG_USE_WECHAT_MESSAGE_STYLE=y", "CONFIG_USE_WECHAT_MESSAGE_STYLE=n"):
            if not seen:
                new_options.append("CONFIG_USE_WECHAT_MESSAGE_STYLE=n")
                seen = True
            continue
        new_options.append(option)
    if not seen:
        new_options.append("CONFIG_USE_WECHAT_MESSAGE_STYLE=n")
    target["sdkconfig_append"] = new_options
    path.write_text(json.dumps(data, ensure_ascii=False, indent=4) + "\n", encoding="utf-8")
    print("[patch] board config -> disable upstream WeChat bubble UI")


def validate_result(source: Path) -> None:
    stellar_dir = source / "main/display/stellar"
    expected = [
        stellar_dir / "stellar_display.h",
        stellar_dir / "stellar_display.cc",
        stellar_dir / "stellar_todo.h",
        stellar_dir / "stellar_todo.cc",
        stellar_dir / "stellar_home_bg.h",
        stellar_dir / "stellar_home_bg.c",
        stellar_dir / "stellar_chat_avatar.h",
        stellar_dir / "stellar_chat_avatar.c",
    ]
    missing = [str(p) for p in expected if not p.exists()]
    if missing:
        raise SystemExit("Missing V7 overlay output:\n" + "\n".join(missing))

    cmake = (source / "main/CMakeLists.txt").read_text(encoding="utf-8")
    for marker in [
        '"display/stellar/stellar_display.cc"',
        '"display/stellar/stellar_todo.cc"',
        '"display/stellar/stellar_home_bg.c"',
        '"display/stellar/stellar_chat_avatar.c"',
    ]:
        if marker not in cmake:
            raise SystemExit(f"V7 validation failed: CMake missing {marker}")

    board_block_start = cmake.find("elseif(CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_LCD_3_5)")
    board_block = cmake[board_block_start:board_block_start + 450] if board_block_start >= 0 else ""
    if "font_noto_sans_basic_16_4" not in board_block or "font_material_symbols_16_4" not in board_block:
        raise SystemExit("V7 validation failed: 3.5-inch board font is not 16px")

    board_text = (source / BOARD_REL / "esp32-s3-touch-lcd-3.5.cc").read_text(encoding="utf-8")
    for marker in ["new StellarDisplay(", "StellarTodoStore::RegisterMcpTools(mcp_server)"]:
        if marker not in board_text:
            raise SystemExit(f"V7 validation failed: board missing {marker}")

    config = json.loads((source / BOARD_REL / "config.json").read_text(encoding="utf-8"))
    target = next((b for b in config.get("builds", []) if b.get("name") == BUILD_NAME), None)
    options = target.get("sdkconfig_append", []) if target else []
    if "CONFIG_USE_WECHAT_MESSAGE_STYLE=n" not in options or "CONFIG_USE_WECHAT_MESSAGE_STYLE=y" in options:
        raise SystemExit("V7 validation failed: WeChat style must be disabled without contradictory option")

    stellar = (stellar_dir / "stellar_display.cc").read_text(encoding="utf-8")
    required = [
        'TAG = "StellarV7"',
        "Boot invariant: desktop MUST be the visible default page",
        'std::strcmp(role, "system") == 0',
        "Startup greetings/announcements",  # assistant packets cannot hijack desktop
        "HomeEventCallback",
        "Bottom: one long conversation entry",
        "lv_obj_set_pos(bottom_hit, 18, 276)",
        "StellarTodoStore::GetInstance().GetTodayDisplayText()",
        "kScrollDelayMs = 2000",
        "kScrollMsPerPixel = 120",
        "scroll_finish_deadline_us_",
        "lv_anim_start(&anim)",
        "Do NOT erase the final answer",
    ]
    for marker in required:
        if marker not in stellar:
            raise SystemExit(f"V7 validation failed: display missing {marker!r}")

    # The exact fake V5 demo entries must never return.
    forbidden_demo = ["查看邮件", "项目会议", "休息放松"]
    for text in forbidden_demo:
        if text in stellar:
            raise SystemExit(f"V7 validation failed: hard-coded fake todo remains: {text}")

    todo = (stellar_dir / "stellar_todo.cc").read_text(encoding="utf-8")
    for marker in [
        "self.stellar.todo.list",
        "self.stellar.todo.add",
        "self.stellar.todo.remove",
        "self.stellar.todo.clear",
        "entry.due <= now",
        'Settings settings(kNamespace, true)',
    ]:
        if marker not in todo:
            raise SystemExit(f"V7 validation failed: todo system missing {marker!r}")

    home_asset = (stellar_dir / "stellar_home_bg.c").read_text(encoding="utf-8")
    if ".w = 480" not in home_asset or ".h = 320" not in home_asset:
        raise SystemExit("V7 validation failed: home background must be exactly 480x320")
    avatar_asset = (stellar_dir / "stellar_chat_avatar.c").read_text(encoding="utf-8")
    if ".w = 112" not in avatar_asset or ".h = 232" not in avatar_asset:
        raise SystemExit("V7 validation failed: chat avatar must be exactly 112x232")

    invalid_opa = ["LV_OPA_15", "LV_OPA_55", "LV_OPA_76", "LV_OPA_88"]
    for token in invalid_opa:
        if token in stellar:
            raise SystemExit(f"V7 validation failed: unsupported LVGL opacity constant {token}")
    if re.search(r"(?m)^\s*lv_obj_set_style_text_font\s*\(", stellar):
        raise SystemExit("V7 safety check failed: do not pin raw runtime font pointers")

    print("[done] STELLAR AI Touch UI V7 patch validated successfully")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--overlay", required=True, type=Path)
    args = parser.parse_args()

    source = args.source.resolve()
    overlay = args.overlay.resolve()
    if not (source / "main/CMakeLists.txt").exists():
        raise SystemExit(f"Not a xiaozhi-esp32 checkout: {source}")

    copy_overlay(overlay, source)
    patch_cmake(source)
    patch_board(source)
    patch_board_config(source)
    validate_result(source)


if __name__ == "__main__":
    main()
