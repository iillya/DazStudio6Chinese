"""Generate an original, self-contained DSON scene for inspecting the UI.
Format: https://docs.daz3d.com/public/dson_spec/start
No downloaded models, textures, scripts, or content-library dependencies.
"""
import json
import math
from pathlib import Path

scene = {"file_version": "0.6.0.0", "asset_info": {
    "id": "/ChineseDemo.duf", "type": "scene", "revision": "1.0",
    "contributor": {"author": "Local demo"}},
    "geometry_library": [], "node_library": [],
    "scene": {"nodes": [], "materials": [], "current_camera": "#DemoCamera"}}


def add(name, label, vertices, faces, color):
    geom = name + "Mesh"
    scene["geometry_library"].append({"id": geom, "type": "polygon_mesh",
        "vertices": {"count": len(vertices), "values": vertices},
        "polygon_groups": {"count": 1, "values": [name]},
        "polygon_material_groups": {"count": 1, "values": ["Surface"]},
        "polylist": {"count": len(faces), "values": [[0, 0] + f for f in faces]}})
    scene["node_library"].append({"id": name + "Asset", "name": name, "label": label, "type": "node"})
    scene["scene"]["nodes"].append({"id": name, "url": "#" + name + "Asset",
        "geometries": [{"id": geom + "Instance", "url": "#" + geom}]})
    scene["scene"]["materials"].append({"id": name + "Material", "geometry": "#" + geom + "Instance",
        "groups": ["Surface"], "diffuse": {"color": color, "channel": {
            "id": "diffuse", "type": "color", "label": "Diffuse Color", "value": color}},
        "diffuse_strength": {"channel": {"id": "diffuse_strength", "type": "float", "value": 1}}})


def box(name, label, center, size, color):
    x, y, z = center
    a, b, c = [n / 2 for n in size]
    vertices = [[x+dx*a, y+dy*b, z+dz*c] for dx, dy, dz in
                [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),(-1,-1,1),(1,-1,1),(1,1,1),(-1,1,1)]]
    add(name, label, vertices, [[0,3,2,1],[4,5,6,7],[0,1,5,4],[3,7,6,2],[0,4,7,3],[1,2,6,5]], color)


def sphere(name, label, center, radius, color):
    vertices, faces = [], []
    rings, segments = 16, 32
    for j in range(rings+1):
        a = math.pi * j / rings
        for i in range(segments):
            b = 2 * math.pi * i / segments
            vertices.append([center[0]+radius*math.sin(a)*math.cos(b),
                             center[1]+radius*math.cos(a), center[2]+radius*math.sin(a)*math.sin(b)])
    for j in range(rings):
        for i in range(segments):
            k = (i+1) % segments
            faces.append([j*segments+i, j*segments+k, (j+1)*segments+k, (j+1)*segments+i])
    add(name, label, vertices, faces, color)


blue, cream, dark = [0.12,0.48,0.72], [0.82,0.84,0.8], [0.06,0.09,0.12]
box("Stage", "展示底座", (0,-3,0), (180,6,120), dark)
box("Body", "机器人躯干", (0,97,0), (48,64,30), blue)
sphere("Head", "机器人头部", (0,157,0), 27, cream)
box("Visor", "面罩", (0,159,24), (36,13,5), dark)
for side, x in (("Left", -14), ("Right", 14)):
    box(side+"Leg", side+" Leg", (x,37,0), (17,57,21), cream)
    box(side+"Foot", side+" Foot", (x,8,7), (21,16,36), blue)
for side, x in (("Left", -38), ("Right", 38)):
    sphere(side+"Shoulder", side+" Shoulder", (x,117,0), 12, cream)
    box(side+"Arm", side+" Arm", (x,89,0), (15,40,18), blue)
    sphere(side+"Hand", side+" Hand", (x,61,0), 11, cream)
box("Chest", "胸前面板", (0,105,17), (28,23,4), dark)
box("Indicator", "状态灯", (0,105,20), (15,4,3), [0.95,0.52,0.1])
camera = {"id": "DemoCameraAsset", "name": "DemoCamera", "label": "示例相机", "type": "camera", "perspective": {},
    "translation": [{"id": axis, "value": value} for axis,value in zip("xyz", [270,200,500])],
    "rotation": [{"id": axis, "value": value} for axis,value in zip("xyz", [-11.5,28.37,0])]}
scene["node_library"].append(camera)
scene["scene"]["nodes"].append({"id": "DemoCamera", "url": "#DemoCameraAsset"})
path = Path(__file__).with_name("ChineseDemo.duf")
path.write_text(json.dumps(scene, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
print(path)
