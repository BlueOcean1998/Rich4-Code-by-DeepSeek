import struct, sys

path = r"D:\MyGames\大富翁4超时空之旅\Rich4\Rich4.exe"
data = open(path, "rb").read()
pe = struct.unpack_from("<I", data, 0x3C)[0]
nsec = struct.unpack_from("<H", data, pe + 6)[0]
opt = struct.unpack_from("<H", data, pe + 20)[0]
base = struct.unpack_from("<I", data, pe + 24 + 28)[0]
sec_off = pe + 24 + opt

def off(va):
    rva = va - base
    for i in range(nsec):
        o = sec_off + i * 40
        vs, va_, rs, ptr = struct.unpack_from("<IIII", data, o + 8)
        if va_ <= rva < va_ + max(vs, rs):
            return ptr + (rva - va_)
    return None

def cstr(va):
    o = off(va)
    if o is None:
        return f"<unmapped {va:08x}>"
    e = data.index(b"\x00", o)
    return data[o:e].decode("big5", "replace")

print(f"imagebase={base:08x} nsec={nsec}")
for name, va, n in [("a54", 0x474a54, 10), ("b2c", 0x474b2c, 3), ("abc", 0x474abc, 28)]:
    o = off(va)
    if o is None:
        print(name, "unmapped")
        continue
    ptrs = struct.unpack_from("<%dI" % n, data, o)
    print(f"== {name} @ {va:08x} off={o:x}")
    for i, p in enumerate(ptrs):
        print(f"  [{i}] {p:08x}: {cstr(p)}")
print("== b38 table (10 rows x3 i16)")
o = off(0x474b38)
vals = struct.unpack_from("<30h", data, o)
for i in range(10):
    print("  row", i, vals[i * 3:i * 3 + 3])
