"""Minimal Java region fixtures. Five-bit states exercise the 1.16 packing boundary."""
import gzip
import struct
import zlib


def write_map(folder, kind):
    def string(text):
        data = text.encode()
        return struct.pack(">H", len(data)) + data

    def tag(t, name, payload):
        return bytes([t]) + string(name) + payload

    def integer(name, n):
        return tag(3, name, struct.pack(">i", n))

    def compound(name, data):
        return tag(10, name, data + bytes(1))

    version = {"legacy": 1343, "packed": 2230, "padded": 2730, "modern": 3955}[kind]
    folder.mkdir()
    (folder / "region").mkdir()
    meta = integer("DataVersion", version)
    (folder / "level.dat").write_bytes(gzip.compress(compound("", compound("Data", meta))))
    modern = kind == "modern"
    section = tag(1, "Y", bytes([255 if modern else 0]))
    if kind == "legacy":
        section += tag(7, "Blocks", struct.pack(">i", 4096) + bytes([1]) * 4096)
        section += tag(7, "Data", struct.pack(">i", 2048) + bytes([0x10]) * 2048)
    else:
        names = ["stone", "granite", "diorite", "andesite", "dirt", "grass_block", "sand", "coal_ore",
                 "cobblestone", "gravel", "oak_planks", "bedrock", "glass", "dirt_path", "iron_ore",
                 "sandstone", "short_grass" if modern else "snow_block"]
        palette = b"".join(tag(8, "Name", string("minecraft:" + name)) + bytes(1) for name in names)
        body = tag(9, "palette" if modern else "Palette", struct.pack(">Bi", 10, len(names)) + palette)
        words = [0] * (320 if kind == "packed" else 342)
        for i in range(4096):
            bit = i * 5 if kind == "packed" else i // 12 * 64 + i % 12 * 5
            j, shift = divmod(bit, 64)
            value = i % len(names)
            words[j] |= (value << shift) & (2 ** 64 - 1)
            if shift > 59:
                words[j + 1] |= value >> (64 - shift)
        body += tag(12, "data" if modern else "BlockStates",
                    struct.pack(">i" + "Q" * len(words), len(words), *words))
        section += compound("block_states", body) if modern else body
    data = integer("xPos", -1) + integer("zPos", 0)
    data += tag(9, "sections" if modern else "Sections", struct.pack(">Bi", 10, 1) + section + bytes(1))
    data = compound("", meta + (data if modern else compound("Level", data)))
    packed = zlib.compress(data)
    chunk = struct.pack(">IB", len(packed) + 1, 2) + packed
    sectors = (len(chunk) + 4095) // 4096
    index = bytearray(8192)
    struct.pack_into(">I", index, 31 * 4, 512 + sectors)
    (folder / "region/r.-1.0.mca").write_bytes(index + chunk.ljust(sectors * 4096, bytes(1)))
