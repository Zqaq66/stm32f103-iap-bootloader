# -*- coding: utf-8 -*-
"""
IAP 上位机：把 app.bin 通过串口灌进 STM32 的 bootloader

用法（在 cmd 里，工作目录随意）：
    python host_uploader.py              → 默认 COM6 + ..\\app\\Objects\\app.bin
    python host_uploader.py COM5         → 换串口
    python host_uploader.py COM5 别的.bin → 换串口 + 换固件

它做的事（和 bootloader 的七步一一对应）：
    1) 反复发 'U' 敲板子，直到 bootloader 回 "SYNC"
    2) 发 'P' + len(4) + crc(4)  —— 10 字节包头，小端
    3) 等 bootloader 回 "SEND"（它要先把 6 页擦干净，约 0.1 秒）
    4) 发 len 个字节的数据
    5) 等 "[UPD] OK" 或 "FAIL"
"""
import os
import struct
import sys
import time
import zlib

try:
    import serial
except ImportError:
    sys.exit("缺少 pyserial。先在终端执行：  pip install pyserial")

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = sys.argv[1] if len(sys.argv) > 1 else "COM6"
BIN = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "app", "Objects", "app.bin")
BAUD = 9600


def read_until(ser, token, timeout):
    """读串口直到看见 token（bytes），返回 (是否看到, 收到的全部文本)"""
    t0 = time.time()
    buf = b""
    while time.time() - t0 < timeout:
        buf += ser.read(256)
        if token in buf:
            return True, buf
    return False, buf


def main():
    if not os.path.isfile(BIN):
        sys.exit("找不到固件：" + BIN + "\n先编译 app 工程（Ctrl+Shift+B），build.bat 会顺带生成 app.bin")
    data = open(BIN, "rb").read()
    crc = zlib.crc32(data) & 0xFFFFFFFF

    print("固件 : %s" % BIN)
    print("大小 : %d 字节  (%d 页整 + %d 字节)" % (len(data), len(data) // 1024, len(data) % 1024))
    print("CRC32: 0x%08X" % crc)
    print("-" * 56)

    ser = serial.Serial(PORT, BAUD, timeout=0.1)
    ser.reset_input_buffer()
    print("串口 %s 已打开（%d 8N1）。正在敲板子……" % (PORT, BAUD))

    # ---- 1) 同步：反复发 'U'，最多 8 秒 ----
    synced = False
    t0 = time.time()
    while time.time() - t0 < 8.0:
        ser.write(b"U")
        ser.flush()
        ok, buf = read_until(ser, b"SYNC", 0.3)
        if ok:
            synced = True
            sys.stdout.write(buf.decode("utf-8", "replace"))
            break
    if not synced:
        ser.close()
        sys.exit("\n板子没应答。检查：① 板子按过复位/上过电 ② 串口号对不对 ③ bootloader 烧进去了没有")

    # ---- 2) 包头：'P' + len + crc ----
    ser.write(b"P" + struct.pack("<II", len(data), crc))
    ser.flush()
    print("包头已发：len=%d crc=0x%08X" % (len(data), crc))

    # ---- 3) 等 bootloader 擦完页，它会回 SEND ----
    ok, buf = read_until(ser, b"SEND", 8.0)
    sys.stdout.write(buf.decode("utf-8", "replace"))
    if not ok:
        ser.close()
        sys.exit("\nbootloader 没回 SEND（擦页失败或包头解析失败）")
    print("收到 SEND，开始发数据……")

    # ---- 4) 发数据：512 字节一块 ----
    t0 = time.time()
    sent = 0
    while sent < len(data):
        chunk = data[sent:sent + 512]
        ser.write(chunk)
        ser.flush()
        sent += len(chunk)
        pct = sent * 100 // len(data)
        sys.stdout.write("\r  已发 %5d / %d 字节  %3d%%" % (sent, len(data), pct))
        sys.stdout.flush()
    took = time.time() - t0
    print("\n发送完成，耗时 %.1f 秒（理论值 %.1f 秒）" % (took, len(data) * 10 / BAUD))

    # ---- 5) 等结果 ----
    ok, buf = read_until(ser, b"OK", 15.0)
    text = buf.decode("utf-8", "replace")
    sys.stdout.write(text)
    ser.close()

    print("-" * 56)
    if "OK" in text:
        print("升级成功：CRC 对上了，参数页已写，已经跳进 app。")
        print("接下来应该能看到 [APP] alive 0 / 1 / 2 ……")
    else:
        print("失败。把上面 bootloader 打印的几行贴给导师，照它说的那一步查。")


if __name__ == "__main__":
    main()
