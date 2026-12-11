import json
import math
import os
import urllib.request
import zipfile
from pathlib import Path
from PIL import Image
import io

PROXY = os.environ.get("HTTPS_PROXY") or os.environ.get("HTTP_PROXY") or ""
CACHE_DIR = Path("cache/mc_1.20.1")
OUT_HPP = Path("include/xaero_viewer/mc_colors_data.hpp")
OUT_TEX_BIN = Path("assets/mc_1_20_1_textures.bin")


def download(url: str, dest: Path) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size > 0:
        return dest
    print(f"Downloading {url} -> {dest}")
    handlers = [urllib.request.ProxyHandler({"http": PROXY, "https": PROXY})] if PROXY else []
    opener = urllib.request.build_opener(*handlers)
    req = urllib.request.Request(url, headers={"User-Agent": "XaeroMapViewer/1.0"})
    with opener.open(req, timeout=60) as resp, open(dest, "wb") as f:
        while chunk := resp.read(65536):
            f.write(chunk)
    return dest


def ensure_client_jar() -> Path:
    manifest_path = download(
        "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json",
        CACHE_DIR / "version_manifest_v2.json",
    )
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    v_url = next(v["url"] for v in manifest["versions"] if v["id"] == "1.20.1")
    v_path = download(v_url, CACHE_DIR / "1.20.1.json")
    v_data = json.loads(v_path.read_text(encoding="utf-8"))
    client_url = v_data["downloads"]["client"]["url"]
    return download(client_url, CACHE_DIR / "client.jar")


def average_png_rgba(png_bytes: bytes) -> tuple[int, int, int, int]:
    img = Image.open(io.BytesIO(png_bytes)).convert("RGBA")
    pixels = list(img.getdata())
    # For animated textures (height > width), use top square frame
    w, h = img.size
    if h > w:
        pixels = pixels[: w * w]
    r_sum = g_sum = b_sum = a_sum = count = 0
    for r, g, b, a in pixels:
        if a > 10:
            r_sum += r
            g_sum += g
            b_sum += b
            a_sum += a
            count += 1
    if count == 0:
        return (0, 0, 0, 0)
    return (
        r_sum // count,
        g_sum // count,
        b_sum // count,
        a_sum // len(pixels),
    )


def clamp(v: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, v))


def sample_colormap(img: Image.Image, temp: float, downfall: float) -> tuple[int, int, int]:
    adj_temp = clamp(temp, 0.0, 1.0)
    adj_down = clamp(downfall, 0.0, 1.0) * adj_temp
    x = int((1.0 - adj_temp) * 255.0)
    y = int((1.0 - adj_down) * 255.0)
    x = max(0, min(255, x))
    y = max(0, min(255, y))
    r, g, b = img.getpixel((x, y))[:3]
    return (r, g, b)


def int_to_rgb(c: int) -> tuple[int, int, int]:
    return ((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF)


def main():
    jar_path = ensure_client_jar()
    with zipfile.ZipFile(jar_path, "r") as zf:
        names = set(zf.namelist())

        def read_json(p: str):
            return json.loads(zf.read(p).decode("utf-8"))

        # Load colormaps
        grass_cmap = Image.open(io.BytesIO(zf.read("assets/minecraft/textures/colormap/grass.png"))).convert("RGB")
        foliage_cmap = Image.open(io.BytesIO(zf.read("assets/minecraft/textures/colormap/foliage.png"))).convert("RGB")

        # Cache models
        models_cache: dict[str, dict] = {}

        def resolve_model(model_ref: str, depth=0) -> dict:
            if depth > 16:
                return {}
            key = model_ref.removeprefix("minecraft:")
            if not key.startswith("block/"):
                key = "block/" + key
            if key in models_cache:
                return models_cache[key]
            p = f"assets/minecraft/models/{key}.json"
            if p not in names:
                models_cache[key] = {}
                return {}
            data = read_json(p)
            resolved = {}
            if "parent" in data:
                resolved = dict(resolve_model(data["parent"], depth + 1))
            tex = dict(resolved.get("textures", {}))
            tex.update(data.get("textures", {}))
            resolved.update(data)
            if tex:
                resolved["textures"] = tex
            models_cache[key] = resolved
            return resolved

        def resolve_texture_var(textures: dict, key: str, depth=0) -> str | None:
            if depth > 10 or key not in textures:
                return None
            val = textures[key]
            if val.startswith("#"):
                return resolve_texture_var(textures, val[1:], depth + 1)
            return val

        def pick_top_texture(model: dict) -> str | None:
            textures = model.get("textures", {})
            for k in ("up", "top", "end", "all", "side", "cross", "plant", "texture", "particle"):
                t = resolve_texture_var(textures, k)
                if t:
                    return t
            for k in textures:
                t = resolve_texture_var(textures, k)
                if t:
                    return t
            return None

        # Texture color & 16x16 RGBA cache
        tex_colors: dict[str, tuple[int, int, int, int]] = {}
        tex_rgba16: dict[str, bytes] = {}

        def get_tex_data(tex_ref: str) -> tuple[tuple[int, int, int, int], bytes | None]:
            t = tex_ref.removeprefix("minecraft:")
            if t in tex_colors:
                return tex_colors[t], tex_rgba16.get(t)
            p = f"assets/minecraft/textures/{t}.png"
            if p not in names:
                tex_colors[t] = (0, 0, 0, 0)
                return (0, 0, 0, 0), None
            raw_png = zf.read(p)
            c = average_png_rgba(raw_png)
            tex_colors[t] = c
            img = Image.open(io.BytesIO(raw_png)).convert("RGBA")
            w, h = img.size
            if h > w:
                img = img.crop((0, 0, w, w))
            if img.size != (16, 16):
                img = img.resize((16, 16), Image.Resampling.NEAREST)
            tex_rgba16[t] = img.tobytes()
            return c, tex_rgba16[t]

        # Tint classification
        GRASS_TINT_BLOCKS = {
            "grass_block", "grass", "tall_grass", "fern", "large_fern",
            "potted_fern", "sugar_cane", "pink_petals",
        }
        FOLIAGE_TINT_BLOCKS = {
            "oak_leaves", "jungle_leaves", "acacia_leaves", "dark_oak_leaves",
            "mangrove_leaves", "vine",
        }
        WATER_TINT_BLOCKS = {
            "water", "bubble_column", "kelp", "kelp_plant", "seagrass", "tall_seagrass",
        }

        block_colors: dict[str, tuple[int, int, int, int, int]] = {}
        block_tex16: dict[str, bytes] = {}
        for p in sorted(names):
            if not p.startswith("assets/minecraft/blockstates/") or not p.endswith(".json"):
                continue
            bname = Path(p).stem
            if bname in ("air", "cave_air", "void_air", "barrier", "light", "structure_void"):
                continue
            bs = read_json(p)
            model_ref = None
            if "variants" in bs:
                for v in bs["variants"].values():
                    if isinstance(v, list) and v:
                        model_ref = v[0].get("model")
                    elif isinstance(v, dict):
                        model_ref = v.get("model")
                    if model_ref:
                        break
            elif "multipart" in bs and bs["multipart"]:
                app = bs["multipart"][0].get("apply")
                if isinstance(app, list) and app:
                    model_ref = app[0].get("model")
                elif isinstance(app, dict):
                    model_ref = app.get("model")

            if not model_ref:
                continue
            model = resolve_model(model_ref)
            tex = pick_top_texture(model)
            if not tex:
                continue
            (r, g, b, a), rgba16 = get_tex_data(tex)
            if a == 0:
                continue

            if bname in GRASS_TINT_BLOCKS:
                tint = 0
            elif bname in FOLIAGE_TINT_BLOCKS:
                tint = 1
            elif bname in WATER_TINT_BLOCKS:
                tint = 4
            elif bname == "spruce_leaves":
                # Hardcoded spruce tint in MC
                r = (r * 97) // 255
                g = (g * 153) // 255
                b = (b * 97) // 255
                if rgba16:
                    arr = bytearray(rgba16)
                    for idx in range(0, len(arr), 4):
                        arr[idx] = (arr[idx] * 97) // 255
                        arr[idx + 1] = (arr[idx + 1] * 153) // 255
                        arr[idx + 2] = (arr[idx + 2] * 97) // 255
                    rgba16 = bytes(arr)
                tint = -1
            elif bname == "birch_leaves":
                r = (r * 128) // 255
                g = (g * 167) // 255
                b = (b * 85) // 255
                if rgba16:
                    arr = bytearray(rgba16)
                    for idx in range(0, len(arr), 4):
                        arr[idx] = (arr[idx] * 128) // 255
                        arr[idx + 1] = (arr[idx + 1] * 167) // 255
                        arr[idx + 2] = (arr[idx + 2] * 85) // 255
                    rgba16 = bytes(arr)
                tint = -1
            else:
                tint = -1

            # Special water override so water is crisp and slightly translucent
            if bname == "water":
                r, g, b, a = (255, 255, 255, 180)
                if rgba16:
                    # Keep subtle water wave texture luminance while tinting cleanly
                    arr = bytearray(rgba16)
                    for idx in range(0, len(arr), 4):
                        lum = max(arr[idx], arr[idx + 1], arr[idx + 2])
                        v = min(255, max(195, lum))
                        arr[idx] = v
                        arr[idx + 1] = v
                        arr[idx + 2] = v
                        arr[idx + 3] = 180
                    rgba16 = bytes(arr)
                tint = 4

            full_name = f"minecraft:{bname}"
            block_colors[full_name] = (r, g, b, a, tint)
            if rgba16:
                block_tex16[full_name] = rgba16

        # Biomes
        biome_colors: dict[str, tuple[tuple[int, int, int], tuple[int, int, int], tuple[int, int, int]]] = {}
        for p in sorted(names):
            if not p.startswith("data/minecraft/worldgen/biome/") or not p.endswith(".json"):
                continue
            bname = f"minecraft:{Path(p).stem}"
            bdata = read_json(p)
            temp = bdata.get("temperature", 0.5)
            down = bdata.get("downfall", 0.5)
            eff = bdata.get("effects", {})
            grass_rgb = int_to_rgb(eff["grass_color"]) if "grass_color" in eff else sample_colormap(grass_cmap, temp, down)
            foliage_rgb = int_to_rgb(eff["foliage_color"]) if "foliage_color" in eff else sample_colormap(foliage_cmap, temp, down)
            water_rgb = int_to_rgb(eff.get("water_color", 0x3F76E4))
            biome_colors[bname] = (grass_rgb, foliage_rgb, water_rgb)

    OUT_HPP.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#pragma once",
        "#include <cstdint>",
        "#include <string_view>",
        "#include <unordered_map>",
        "",
        "namespace xaero_viewer {",
        "",
        "enum class TintType : int8_t {",
        "    None = -1,",
        "    Grass = 0,",
        "    Foliage = 1,",
        "    Water = 4,",
        "};",
        "",
        "struct BlockColorEntry {",
        "    uint8_t r;",
        "    uint8_t g;",
        "    uint8_t b;",
        "    uint8_t a;",
        "    TintType tint;",
        "};",
        "",
        "struct Rgb {",
        "    uint8_t r;",
        "    uint8_t g;",
        "    uint8_t b;",
        "};",
        "",
        "struct BiomeColorEntry {",
        "    Rgb grass;",
        "    Rgb foliage;",
        "    Rgb water;",
        "};",
        "",
        "inline const std::unordered_map<std::string_view, BlockColorEntry>& getMinecraftBlockColors() {",
        "    static const std::unordered_map<std::string_view, BlockColorEntry> table = {",
    ]
    for k, (r, g, b, a, tint) in sorted(block_colors.items()):
        lines.append(f'        {{"{k}", {{{r}, {g}, {b}, {a}, static_cast<TintType>({tint})}}}},')
    lines += [
        "    };",
        "    return table;",
        "}",
        "",
        "inline const std::unordered_map<std::string_view, BiomeColorEntry>& getMinecraftBiomeColors() {",
        "    static const std::unordered_map<std::string_view, BiomeColorEntry> table = {",
    ]
    for k, (gr, fo, wa) in sorted(biome_colors.items()):
        lines.append(
            f'        {{"{k}", {{{{{gr[0]}, {gr[1]}, {gr[2]}}}, {{{fo[0]}, {fo[1]}, {fo[2]}}}, {{{wa[0]}, {wa[1]}, {wa[2]}}}}}}},'
        )
    lines += [
        "    };",
        "    return table;",
        "}",
        "",
        "} // namespace xaero_viewer",
        "",
    ]
    OUT_HPP.write_text("\n".join(lines), encoding="utf-8")
    print(f"Generated {OUT_HPP}: {len(block_colors)} blocks, {len(biome_colors)} biomes")

    import struct
    OUT_TEX_BIN.parent.mkdir(parents=True, exist_ok=True)
    with open(OUT_TEX_BIN, "wb") as bf:
        bf.write(b"XMT1")
        bf.write(struct.pack("<I", len(block_tex16)))
        for k, raw16 in sorted(block_tex16.items()):
            kb = k.encode("utf-8")
            bf.write(struct.pack("<H", len(kb)))
            bf.write(kb)
            bf.write(raw16)
    print(f"Generated {OUT_TEX_BIN}: {len(block_tex16)} 16x16 textures ({OUT_TEX_BIN.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
