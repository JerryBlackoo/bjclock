#!/usr/bin/env python3
"""极简 zipalign：把 APK 中 STORED（不压缩）条目的数据偏移对齐到 4 字节。

Android 要求 resources.arsc 等不压缩条目 4 字节对齐（系统直接 mmap）。
aapt2 link 的输出本身已对齐，但任何重写 zip 的工具（如 jarsigner）都会破坏
对齐，所以签名前必须重新对齐。apksigner 原地签名、不重排数据，对齐得以保留。
"""
import struct
import sys
import zipfile
import zlib

ALIGNMENT = 4
EXTRA_PAD_ID = 0xFFFF  # 保留 ID，用作对齐填充


def pad_length(base: int) -> int:
    """返回需要追加的 extra 字段总长度（0 或 >=4，满足 mod 4 语义）。"""
    pad = (ALIGNMENT - (base % ALIGNMENT)) % ALIGNMENT
    if pad == 0:
        return 0
    # extra 字段最小 4 字节（2 ID + 2 长度），pad<4 时加 4 不影响 mod 4 结果
    return pad if pad >= 4 else pad + 4


def main() -> int:
    src, dst = sys.argv[1], sys.argv[2]

    with zipfile.ZipFile(src) as z:
        items = [(info.filename, info.compress_type, z.read(info.filename))
                 for info in z.infolist()]

    out = bytearray()
    central = bytearray()
    DOS_TIME, DOS_DATE = 0, 0x21  # 1980-01-01，固定时间戳保证可复现

    for name, method, raw in items:
        name_b = name.encode()
        crc = zlib.crc32(raw) & 0xFFFFFFFF
        if method == zipfile.ZIP_DEFLATED:
            co = zlib.compressobj(9, zlib.DEFLATED, -15)
            cdata = co.compress(raw) + co.flush()
        else:
            cdata = raw

        pad = pad_length(len(out) + 30 + len(name_b)) if method == zipfile.ZIP_STORED else 0
        extra = struct.pack('<HH', EXTRA_PAD_ID, pad - 4) + b'\x00' * (pad - 4) if pad else b''

        offset = len(out)
        out += struct.pack('<IHHHHHIIIHH', 0x04034B50, 20, 0, method,
                           DOS_TIME, DOS_DATE, crc, len(cdata), len(raw),
                           len(name_b), len(extra))
        out += name_b + extra + cdata

        central += struct.pack('<IHHHHHHIIIHHHHHII', 0x02014B50, 20, 20, 0,
                               method, DOS_TIME, DOS_DATE, crc, len(cdata),
                               len(raw), len(name_b), len(extra), 0, 0, 0,
                               0, offset)
        central += name_b + extra

    cd_offset = len(out)
    out += central
    out += struct.pack('<IHHHHIIH', 0x06054B50, 0, 0, len(items), len(items),
                       len(central), cd_offset, 0)

    with open(dst, 'wb') as f:
        f.write(out)

    # 自检：所有 STORED 条目数据偏移必须 4 字节对齐
    with zipfile.ZipFile(dst) as z:
        bad = [i.filename for i in z.infolist()
               if i.compress_type == zipfile.ZIP_STORED
               and (i.header_offset + 30 + len(i.filename.encode()) + len(i.extra)) % ALIGNMENT != 0]
    if bad:
        print(f'zipalign 自检失败: {bad}', file=sys.stderr)
        return 1
    print(f'zipalign: {len(items)} 条目已对齐 ({src} -> {dst})')
    return 0


if __name__ == '__main__':
    sys.exit(main())
