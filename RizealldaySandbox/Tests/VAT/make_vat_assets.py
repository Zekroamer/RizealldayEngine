# Writes the Soft-body VAT test set used by the VAT tests (from the prototype on branch prototype/vat), in the OpenVAT layout.
# A grid plane with a UV seam, the vertex index in UV2.x (and a marker 0.25 in UV2.y to see FlipUVs),
# a 16-bit PNG (width = vertices, height = frames, RGB = offset normalised to bounds) and bounds JSON.
# Same mesh as glTF (TEXCOORD_1) and as ASCII FBX (second LayerElementUV).
import base64, json, math, struct, zlib, os

HERE = os.path.dirname(os.path.abspath(__file__))
G = 8                     # quads per side
FRAMES = 16
SEAM = G // 2             # column whose vertices get a second copy with another UV0

# original vertices (the order a DCC exporter would bake)
orig = [((x / G) * 2 - 1, 0.0, (z / G) * 2 - 1) for z in range(G + 1) for x in range(G + 1)]
V = len(orig)

def offset(i, f):
    x, _, z = orig[i]
    t = f / FRAMES * 2 * math.pi
    return (0.05 * z, 0.3 * math.sin(t + x * 3.0), 0.1 * math.cos(t + z * 2.0))

offs = [[offset(i, f) for i in range(V)] for f in range(FRAMES)]
lo = [min(o[c] for fr in offs for o in fr) for c in range(3)]
hi = [max(o[c] for fr in offs for o in fr) for c in range(3)]

def uv2(i):
    return ((i + 0.5) / V, 0.25)

# ---- PNG16 (RGB, 16 bit) ----
def png16(path, w, h, rows):
    raw = b''.join(b'\x00' + b''.join(struct.pack('>HHH', *px) for px in row) for row in rows)
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 16, 2, 0, 0, 0)) \
        + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(data)

def q(v, c):
    return round((v - lo[c]) / (hi[c] - lo[c]) * 65535)

png16(os.path.join(HERE, 'grid_vat_pos.png'), V, FRAMES,
      [[tuple(q(offs[f][i][c], c) for c in range(3)) for i in range(V)] for f in range(FRAMES)])
json.dump({'vertexCount': V, 'frames': FRAMES, 'fps': 24, 'min': lo, 'max': hi,
           'expected': [[list(o) for o in fr] for fr in offs]},
          open(os.path.join(HERE, 'grid_vat.json'), 'w'), indent=1)

# ---- faces (quads as index lists into orig, plus the UV0 per corner) ----
quads = []
for z in range(G):
    for x in range(G):
        c = [z * (G + 1) + x, z * (G + 1) + x + 1, (z + 1) * (G + 1) + x + 1, (z + 1) * (G + 1) + x]
        quads.append(c)

def uv0(i, right_side):
    x, _, z = orig[i]
    u = (x + 1) / 2
    if right_side and abs(u - SEAM / G) < 1e-6:
        u += 0.5          # seam: the right island starts somewhere else in the atlas
    return (u, (z + 1) / 2)

def is_right(quad):
    return min(i % (G + 1) for i in quad) >= SEAM

# ---- glTF: split vertices where UV0 differs, like an exporter does ----
key_to_out, pos, nrm, t0, t1, idx = {}, [], [], [], [], []
for qd in quads:
    out = []
    for i in qd:
        u = uv0(i, is_right(qd))
        k = (i, u)
        if k not in key_to_out:
            key_to_out[k] = len(pos)
            pos.append(orig[i]); nrm.append((0, 1, 0)); t0.append(u); t1.append(uv2(i))
        out.append(key_to_out[k])
    # CCW seen from +Y
    idx += [out[0], out[2], out[1], out[0], out[3], out[2]]

def pack(fmt, items):
    return b''.join(struct.pack(fmt, *it) for it in items)

parts = [pack('<3f', pos), pack('<3f', nrm), pack('<2f', t0), pack('<2f', t1), struct.pack('<%dH' % len(idx), *idx)]
blob, views, off = b'', [], 0
for p in parts:
    views.append({'buffer': 0, 'byteOffset': off, 'byteLength': len(p)})
    blob += p; off += len(p)
    while len(blob) % 4: blob += b'\x00'; off += 1
n = len(pos)
gltf = {
    'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}], 'nodes': [{'mesh': 0, 'name': 'Grid'}],
    'meshes': [{'primitives': [{'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2, 'TEXCOORD_1': 3}, 'indices': 4}]}],
    'buffers': [{'byteLength': len(blob), 'uri': 'data:application/octet-stream;base64,' + base64.b64encode(blob).decode()}],
    'bufferViews': views,
    'accessors': [
        {'bufferView': 0, 'componentType': 5126, 'count': n, 'type': 'VEC3', 'min': [-1, 0, -1], 'max': [1, 0, 1]},
        {'bufferView': 1, 'componentType': 5126, 'count': n, 'type': 'VEC3'},
        {'bufferView': 2, 'componentType': 5126, 'count': n, 'type': 'VEC2'},
        {'bufferView': 3, 'componentType': 5126, 'count': n, 'type': 'VEC2'},
        {'bufferView': 4, 'componentType': 5123, 'count': len(idx), 'type': 'SCALAR'}],
}
json.dump(gltf, open(os.path.join(HERE, 'grid_vat.gltf'), 'w'))

# ---- ASCII FBX 7.4: control points = orig, UVs per polygon vertex ----
def fl(vals):
    return ','.join('%g' % v for v in vals)
poly = []
uv0s, uv1s, normals = [], [], []
for qd in quads:
    order = [qd[0], qd[3], qd[2], qd[1]]   # CCW from +Y
    for k, i in enumerate(order):
        poly.append(i if k < 3 else -i - 1)
        uv0s += uv0(i, is_right(qd)); uv1s += uv2(i); normals += (0, 1, 0)
pv = len(poly)
verts = [c for p in orig for c in p]
fbx = f'''; FBX 7.4.0 project file
FBXHeaderExtension:  {{
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}}
GlobalSettings:  {{
	Version: 1000
	Properties70:  {{
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",2
		P: "FrontAxisSign", "int", "Integer", "",1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}}
}}
Objects:  {{
	Geometry: 1000, "Geometry::Grid", "Mesh" {{
		Vertices: *{len(verts)} {{
			a: {fl(verts)}
		}}
		PolygonVertexIndex: *{pv} {{
			a: {','.join(map(str, poly))}
		}}
		GeometryVersion: 124
		LayerElementNormal: 0 {{
			Version: 101
			Name: ""
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			Normals: *{len(normals)} {{
				a: {fl(normals)}
			}}
		}}
		LayerElementUV: 0 {{
			Version: 101
			Name: "UVMap"
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			UV: *{len(uv0s)} {{
				a: {fl(uv0s)}
			}}
		}}
		LayerElementUV: 1 {{
			Version: 101
			Name: "VAT_UV"
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			UV: *{len(uv1s)} {{
				a: {fl(uv1s)}
			}}
		}}
		Layer: 0 {{
			Version: 100
			LayerElement:  {{
				Type: "LayerElementNormal"
				TypedIndex: 0
			}}
			LayerElement:  {{
				Type: "LayerElementUV"
				TypedIndex: 0
			}}
		}}
		Layer: 1 {{
			Version: 100
			LayerElement:  {{
				Type: "LayerElementUV"
				TypedIndex: 1
			}}
		}}
	}}
	Model: 2000, "Model::Grid", "Mesh" {{
		Version: 232
	}}
}}
Connections:  {{
	C: "OO",2000,0
	C: "OO",1000,2000
}}
'''
open(os.path.join(HERE, 'grid_vat.fbx'), 'w', newline='\n').write(fbx)
print('vertices', V, 'gltf verts', n, 'fbx polygon verts', pv, 'bounds', lo, hi)
