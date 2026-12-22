#!/usr/bin/env python3
"""glTF 资产体检：包围盒、材质、贴图尺寸/色彩空间候选、ARM 打包情况。"""
import json
import os
import struct
import sys
from PIL import Image

Image.MAX_IMAGE_PIXELS = None


def load(path):
    if path.lower().endswith('.glb'):
        with open(path, 'rb') as f:
            data = f.read()
        off, doc = 12, None
        while off < len(data):
            clen, ctype = struct.unpack_from('<II', data, off)
            off += 8
            if ctype == 0x4E4F534A:
                doc = json.loads(data[off:off + clen].decode('utf-8'))
            off += clen
        return doc, os.path.dirname(path)
    with open(path) as f:
        return json.load(f), os.path.dirname(path)


def node_matrix(node):
    if 'matrix' in node:
        m = node['matrix']  # 列主序
        return [[m[0], m[4], m[8], m[12]], [m[1], m[5], m[9], m[13]],
                [m[2], m[6], m[10], m[14]], [m[3], m[7], m[11], m[15]]]
    t = node.get('translation', [0, 0, 0])
    r = node.get('rotation', [0, 0, 0, 1])
    s = node.get('scale', [1, 1, 1])
    x, y, z, w = r
    rm = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
          [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
          [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    m = [[rm[i][j] * s[j] for j in range(3)] + [t[i]] for i in range(3)]
    m.append([0, 0, 0, 1])
    return m


def mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def apply(m, p):
    return [sum(m[i][k] * p[k] for k in range(3)) + m[i][3] for i in range(3)]


def aabb(doc):
    lo = [1e9] * 3
    hi = [-1e9] * 3
    nodes = doc.get('nodes', [])

    def walk(idx, parent):
        n = nodes[idx]
        world = mul(parent, node_matrix(n))
        if 'mesh' in n:
            for prim in doc['meshes'][n['mesh']]['primitives']:
                acc = doc['accessors'][prim['attributes']['POSITION']]
                if 'min' not in acc:
                    continue
                mn, mx = acc['min'], acc['max']
                for cx in (mn[0], mx[0]):
                    for cy in (mn[1], mx[1]):
                        for cz in (mn[2], mx[2]):
                            p = apply(world, [cx, cy, cz])
                            for i in range(3):
                                lo[i] = min(lo[i], p[i])
                                hi[i] = max(hi[i], p[i])
        for c in n.get('children', []):
            walk(c, world)

    ident = [[1 if i == j else 0 for j in range(4)] for i in range(4)]
    scene = doc.get('scenes', [{}])[doc.get('scene', 0)]
    for root in scene.get('nodes', []):
        walk(root, ident)
    if lo[0] > hi[0]:
        return None
    return lo, hi


def report(path):
    doc, root = load(path)
    print(f'== {os.path.basename(path)}')
    bb = aabb(doc)
    if bb:
        lo, hi = bb
        print('  AABB min=(%.3f, %.3f, %.3f) max=(%.3f, %.3f, %.3f) size=(%.3f, %.3f, %.3f)' %
              (*lo, *hi, *[hi[i] - lo[i] for i in range(3)]))
    print('  nodes=%d meshes=%d materials=%d textures=%d images=%d skins=%d anims=%d' % tuple(
        len(doc.get(k, [])) for k in ('nodes', 'meshes', 'materials', 'textures', 'images', 'skins', 'animations')))
    for i, mat in enumerate(doc.get('materials', [])):
        pbr = mat.get('pbrMetallicRoughness', {})
        tex = pbr.get('baseColorTexture')
        keys = []
        for k, v in pbr.items():
            if isinstance(v, dict):
                keys.append(f'{k}->tex{v.get("index")}')
        if 'normalTexture' in mat:
            keys.append(f'normal->tex{mat["normalTexture"]["index"]}')
        if 'occlusionTexture' in mat:
            keys.append(f'occlusion->tex{mat["occlusionTexture"]["index"]}')
        if 'emissiveTexture' in mat:
            keys.append(f'emissive->tex{mat["emissiveTexture"]["index"]}')
        print(f'  mat[{i}] {mat.get("name")} baseColorFactor={pbr.get("baseColorFactor")} '
              f'metal={pbr.get("metallicFactor")} rough={pbr.get("roughnessFactor")} '
              f'alphaMode={mat.get("alphaMode")} doubleSided={mat.get("doubleSided")} {keys}')
    for i, img in enumerate(doc.get('images', [])):
        uri = img.get('uri')
        if uri:
            p = os.path.join(root, uri)
            try:
                with Image.open(p) as im:
                    print(f'  img[{i}] {uri} {im.size[0]}x{im.size[1]} {im.mode} {os.path.getsize(p)/1024:.0f}KB')
            except Exception as e:
                print(f'  img[{i}] {uri} 打不开: {e}')
        else:
            print(f'  img[{i}] 内嵌 bufferView {img.get("bufferView")} {img.get("mimeType")}')


if __name__ == '__main__':
    for p in sys.argv[1:]:
        report(p)
