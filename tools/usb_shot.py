#!/usr/bin/env python3
"""Capture an RGB565 screenshot from the ESP32 over USB CDC serial and save as PNG.

## 为什么不用 pyserial（曾经踩过的两个坑）

1. **打开就复位**：`serial.Serial(...)` 打开 `/dev/cu.usbmodem*` 时会拉 DTR/RTS，
   ESP32-S3 的 USB-Serial/JTAG 会走 `rst:0x15 (USB_UART_CHIP_RESET)` 硬件复位，
   屏幕黑一下、动画归零。用 `os.open` + `termios` 直接操作，并清掉 `HUPCL`
   与拉起 `CLOCAL`，开关口都不会再惊动设备。

2. **像素流被日志污染**：复位后启动日志（`hwInit OK` 之类）会混进同一个字节流。
   如果盲读固定的 12 字节当作 `NVSH` 头，读到的其实是日志文本，`w/h/nbytes`
   全是垃圾，解出来的图就会出现现实中不存在的黄绿色 / 品红色。
   现在做法：**先排空缓冲、再发命令、然后在流里找 `NVSH` 魔数**，只取魔数之后
   的 `w*h*2` 字节，并严格校验长度。

`shot` 由固件在 UI 任务里同步执行（`sendUsbScreenshot()` 与绘制在同一循环），
读 framebuffer 时没有并发写入，所以不需要额外快照就不会撕裂。
"""

import argparse
import os
import struct
import sys
import termios
import time

try:
    from PIL import Image
except ImportError:
    print("需要 Pillow（可用项目内 .venv-shot/bin/python 运行）", file=sys.stderr)
    sys.exit(2)

MAGIC = b"NVSH"


def open_port(port: str) -> int:
    """裸开串口：不碰 DTR/RTS，关掉 HUPCL，避免 USB-UART 硬件复位。"""
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = 0                              # iflag
    attrs[1] = 0                              # oflag
    attrs[2] &= ~termios.HUPCL                # 关闭时不挂断
    attrs[2] |= termios.CLOCAL                # 忽略 modem 控制线
    attrs[4] = attrs[5] = termios.B115200     # ispeed / ospeed
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def drain(fd: int, settle_s: float = 0.4) -> int:
    """排空残留日志，返回丢弃的字节数。"""
    end = time.time() + settle_s
    dropped = 0
    while time.time() < end:
        try:
            data = os.read(fd, 65536)
        except BlockingIOError:
            time.sleep(0.02)
            continue
        except OSError:
            break
        if data:
            dropped += len(data)
        else:
            time.sleep(0.02)
    return dropped


def capture(port: str, out_path: str, timeout: float = 20.0, retries: int = 3) -> None:
    last_err = None
    for attempt in range(1, retries + 1):
        fd = open_port(port)
        try:
            dropped = drain(fd)
            if dropped:
                print(f"  （排空残留 {dropped} 字节）", file=sys.stderr)
            os.write(fd, b'{"cmd":"shot"}\n')
            deadline = time.time() + timeout
            buf = bytearray()
            header = None
            while time.time() < deadline:
                try:
                    chunk = os.read(fd, 65536)
                except BlockingIOError:
                    time.sleep(0.005)
                    continue
                except OSError as exc:
                    last_err = f"读串口失败: {exc}"
                    break
                if not chunk:
                    continue
                buf.extend(chunk)
                if header is None:
                    idx = buf.find(MAGIC)
                    if idx >= 0 and len(buf) >= idx + 12:
                        w, h, nbytes = struct.unpack_from("<HHI", buf, idx + 4)
                        header = (idx, w, h, nbytes)
                if header:
                    idx, w, h, nbytes = header
                    if len(buf) >= idx + 12 + nbytes:
                        break
        finally:
            os.close(fd)

        if header is None or len(buf) < header[0] + 12 + header[3]:
            got = len(buf) - (header[0] + 12) if header else 0
            last_err = f"第 {attempt} 次未收全帧（{got}/{header[3] if header else '?'} 字节）"
            print(f"  {last_err}，重试", file=sys.stderr)
            time.sleep(0.5)
            continue

        idx, w, h, nbytes = header
        payload = buf[idx + 12: idx + 12 + nbytes]
        rgb = bytearray(w * h * 3)
        for i in range(w * h):
            c = payload[2 * i] | (payload[2 * i + 1] << 8)
            rgb[3 * i + 0] = ((c >> 11) & 0x1F) * 255 // 31
            rgb[3 * i + 1] = ((c >> 5) & 0x3F) * 255 // 63
            rgb[3 * i + 2] = (c & 0x1F) * 255 // 31
        Image.frombytes("RGB", (w, h), bytes(rgb)).save(out_path)
        print(f"Saved {out_path} ({w}x{h}, {nbytes} bytes)")
        return

    raise RuntimeError(last_err or "截图失败")


def main() -> None:
    ap = argparse.ArgumentParser(description="从 ESP32 抓 RGB565 屏幕截图存成 PNG（不触发复位）")
    ap.add_argument("--port", default="/dev/cu.usbmodem21101")
    ap.add_argument("--out", default="tools/sim/out/device_shot.png")
    ap.add_argument("--timeout", type=float, default=20.0)
    ap.add_argument("--retries", type=int, default=3)
    args = ap.parse_args()

    out_dir = os.path.dirname(os.path.abspath(args.out))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    capture(args.port, args.out, args.timeout, args.retries)


if __name__ == "__main__":
    main()
