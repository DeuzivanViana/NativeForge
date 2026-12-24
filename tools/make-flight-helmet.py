#!/usr/bin/env python3
"""Makes the model of the "Textured 3D model" example from Khronos' Flight Helmet.

The original (CC0, https://github.com/KhronosGroup/glTF-Sample-Assets, Models/FlightHelmet) is
50 MB of 2048 px images. This writes one .glb with everything inside: smaller PNG images (raylib
as bundled reads no JPEG), no tangents (the program computes them) and the same geometry.

Usage: python3 tools/make-flight-helmet.py [folder with the original files]
Needs Pillow. Downloads the original at a pinned commit when no folder is given.
"""
import io
import json
import struct
import sys
import urllib.parse
import urllib.request
from pathlib import Path

from PIL import Image

COMMIT = "6927e3f720516e33929f0361d564a2c075f4b3d2"
URL = f"https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/{COMMIT}/Models/FlightHelmet/glTF/"
OUTPUT = Path(__file__).resolve().parent.parent / (
    "core/project/src/main/resources/io/nativeforge/core/project/templates/raylib-textured-model/flight_helmet.glb")

# Longest side by the end of the file name; the leather covers most of the model.
SIZES = {"LeatherPartsMat_BaseColor.png": 1024, "LensesMat_BaseColor.png": 256, "_OcclusionRoughMetal.png": 256,
         "LensesMat_Normal.png": 16}
DEFAULT_SIZE = 512


def main():
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else None

    def read(name):
        if folder:
            return (folder / name).read_bytes()
        with urllib.request.urlopen(URL + urllib.parse.quote(name)) as response:
            return response.read()

    gltf = json.loads(read("FlightHelmet.gltf"))
    source = read(gltf["buffers"][0]["uri"])
    binary = bytearray()
    views = []

    def add_view(data, **extra):
        binary.extend(b"\0" * (-len(binary) % 4))
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), **extra})
        binary.extend(data)
        return len(views) - 1

    accessors = []

    def copy_accessor(index, target):
        accessor = dict(gltf["accessors"][index])
        view = gltf["bufferViews"][accessor["bufferView"]]
        size = {5123: 2, 5125: 4, 5126: 4}[accessor["componentType"]] * {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[accessor["type"]]
        start = view.get("byteOffset", 0) + accessor.pop("byteOffset", 0)
        stride = view.get("byteStride", size)
        data = b"".join(source[start + i * stride:start + i * stride + size] for i in range(accessor["count"]))
        accessor["bufferView"] = add_view(data, target=target)
        accessors.append(accessor)
        return len(accessors) - 1

    for mesh in gltf["meshes"]:
        for primitive in mesh["primitives"]:
            primitive["attributes"] = {
                name: copy_accessor(index, 34962) for name, index in primitive["attributes"].items() if name != "TANGENT"}
            primitive["indices"] = copy_accessor(primitive["indices"], 34963)

    for image in gltf["images"]:
        name = image.pop("uri")
        size = next((s for end, s in SIZES.items() if name.endswith(end)), DEFAULT_SIZE)
        pixels = Image.open(io.BytesIO(read(name))).convert("RGB").resize((size, size), Image.Resampling.LANCZOS)
        if not name.endswith("_Normal.png"):
            # 256 colors halve the size and are not noticeable here; normals would show steps.
            pixels = pixels.quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG)
        encoded = io.BytesIO()
        pixels.save(encoded, "PNG", optimize=True)
        image.update(name=name.removeprefix("FlightHelmet_Materials_").removesuffix(".png"), mimeType="image/png",
                     bufferView=add_view(encoded.getvalue()))

    gltf.update(buffers=[{"byteLength": len(binary)}], bufferViews=views, accessors=accessors)
    gltf["asset"]["copyright"] = "CC0 1.0. Flight Helmet, from Khronos glTF Sample Assets"
    text = json.dumps(gltf, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    binary.extend(b"\0" * (-len(binary) % 4))
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_bytes(
        struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(text) + 8 + len(binary))
        + struct.pack("<I4s", len(text), b"JSON") + text + struct.pack("<I4s", len(binary), b"BIN\0") + binary)
    print(f"{OUTPUT}: {OUTPUT.stat().st_size} bytes")


if __name__ == "__main__":
    main()
