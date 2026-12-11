import zipfile
import struct
import sys
from pathlib import Path


class Reader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    def at_end(self) -> bool:
        return self.pos >= len(self.data)

    def u8(self) -> int:
        v = self.data[self.pos]
        self.pos += 1
        return v

    def i8(self) -> int:
        v = struct.unpack_from(">b", self.data, self.pos)[0]
        self.pos += 1
        return v

    def u16(self) -> int:
        v = struct.unpack_from(">H", self.data, self.pos)[0]
        self.pos += 2
        return v

    def i32(self) -> int:
        v = struct.unpack_from(">i", self.data, self.pos)[0]
        self.pos += 4
        return v

    def u32(self) -> int:
        v = struct.unpack_from(">I", self.data, self.pos)[0]
        self.pos += 4
        return v

    def mutf(self) -> str:
        length = self.u16()
        raw = self.data[self.pos : self.pos + length]
        self.pos += length
        return raw.decode("utf-8", errors="replace")

    def skip_nbt_payload(self, tag_type: int):
        if tag_type == 0:
            return
        elif tag_type == 1:
            self.pos += 1
        elif tag_type == 2:
            self.pos += 2
        elif tag_type in (3, 5):
            self.pos += 4
        elif tag_type in (4, 6):
            self.pos += 8
        elif tag_type == 7:
            n = self.i32()
            self.pos += n
        elif tag_type == 8:
            self.mutf()
        elif tag_type == 9:
            elem_type = self.u8()
            n = self.i32()
            for _ in range(n):
                self.skip_nbt_payload(elem_type)
        elif tag_type == 10:
            while True:
                t = self.u8()
                if t == 0:
                    break
                self.mutf()
                self.skip_nbt_payload(t)
        elif tag_type == 11:
            n = self.i32()
            self.pos += 4 * n
        elif tag_type == 12:
            n = self.i32()
            self.pos += 8 * n
        else:
            raise ValueError(f"Unknown NBT tag type {tag_type} at {self.pos}")

    def read_blockstate_nbt(self) -> str:
        tag_type = self.u8()
        if tag_type != 10:
            raise ValueError(f"Expected TAG_Compound (10), got {tag_type} at {self.pos - 1}")
        self.mutf()  # root name (usually empty)
        name = "unknown"
        while True:
            t = self.u8()
            if t == 0:
                break
            key = self.mutf()
            if key == "Name" and t == 8:
                name = self.mutf()
            else:
                self.skip_nbt_payload(t)
        return name


def inspect_zip(zip_path: Path):
    with zipfile.ZipFile(zip_path, "r") as zf:
        data = zf.read("region.xaero")

    r = Reader(data)
    magic = r.u8()
    assert magic == 0xFF, f"Expected 0xFF, got {magic:#x}"
    version = r.u32()
    major = version >> 16
    minor = version & 0xFFFF
    print(f"File: {zip_path}, size={len(data)}, version={major}.{minor}")

    state_palette = []
    biome_palette = []
    tile_chunks = 0
    tiles = 0
    pixels = 0
    heights = []

    while not r.at_end():
        coords = r.u8()
        tile_chunks += 1
        for t in range(16):
            first = r.i32()
            if first == -1:
                continue
            tiles += 1
            for i in range(256):
                params = first if i == 0 else r.i32()
                pixels += 1
                if params & 1:  # NOT_GRASS
                    if params & 0x200000:  # STATE_NEW
                        state_palette.append(r.read_blockstate_nbt())
                    else:
                        idx = r.i32()
                        _ = state_palette[idx]
                if params & 0x40:  # HEIGHT_AS_BYTE
                    h = r.u8()
                else:
                    h = ((params >> 12) & 0xFF) | (((params >> 25) & 0xF) << 8)
                    if h & 0x800:
                        h -= 0x1000
                heights.append(h)
                if params & 0x1000000:  # TOP_HEIGHT
                    _ = r.u8()
                if params & 2:  # HAS_OVERLAYS
                    cnt = r.u8()
                    for _ in range(cnt):
                        op = r.i32()
                        if op & 1:  # OV_NOT_WATER
                            if op & 0x400:  # OV_STATE_NEW
                                state_palette.append(r.read_blockstate_nbt())
                            else:
                                idx = r.i32()
                                _ = state_palette[idx]
                        if op & 4:  # OV_CUSTOM_COLOR
                            _ = r.i32()
                if params & 0x100000:  # HAS_BIOME
                    if params & 0x400000:  # BIOME_NEW
                        if params & 0x800000:  # BIOME_AS_INT
                            biome_palette.append(f"id:{r.i32()}")
                        else:
                            biome_palette.append(r.mutf())
                    else:
                        idx = r.i32()
                        _ = biome_palette[idx]
            interp_ver = r.u8()
            cave_start = r.i32()
            cave_depth = r.u8()

    print(f"Parsed cleanly to EOF! pos={r.pos}/{len(data)}")
    print(f"TileChunks: {tile_chunks}, Tiles: {tiles}, Pixels: {pixels}")
    print(f"State palette size: {len(state_palette)}")
    print(f"Biome palette size: {len(biome_palette)}")
    print(f"Height min/max: {min(heights)} .. {max(heights)}")
    print("Sample states:", state_palette[:20])
    print("Sample biomes:", biome_palette[:20])


if __name__ == "__main__":
    p = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("sample/0_0.zip")
    inspect_zip(p)
