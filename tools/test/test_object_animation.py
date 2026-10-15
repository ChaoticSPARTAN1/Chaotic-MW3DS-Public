"""Synthetic NIF node export and collision ownership; no game files are read."""
import os
from pathlib import Path
import struct
import sys
import tempfile

os.environ.setdefault('MW3DS_MORROWIND_DIR', tempfile.gettempdir())
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
import numpy as np
from actors import actor_mesh, write_actor_library
from meshes import collision_triangles
from object_animation import export


class Nif:
    roots = [0]

    def __init__(self):
        def node(name, children, translation=(0, 0, 0)):
            return dict(type='NiNode', name=name, children=children, translation=translation,
                        rotation=np.identity(3).ravel().tolist(), scale=1, controller=-1)
        self.blocks = [node('Object', [1]), node('Root Bone', [2], (5, 0, 0)),
                       dict(node('Triangle', []), type='NiTriShape', skin=-1, data=3),
                       dict(type='NiTriShapeData', num_vertices=3, vertices=[0, 0, 0, 1, 0, 0, 0, 1, 0],
                            normals=[], colors=[], uv_sets=[], triangles=[0, 1, 2]),
                       dict(type='NiKeyframeController', data=5, next_controller=-1),
                       dict(type='NiKeyframeData', rotations=[], scales=[],
                            translations=[(0, (5, 0, 0)), (1, (10, 0, 0))]),
                       dict(type='NiTextKeyExtraData', keys=[(0, 'Idle: Start\nIdle: Stop\nDeath1: Start'),
                                                           (1, 'Death1: Stop')])]
        self.blocks[1]['controller'] = 4
        for i, block in enumerate(self.blocks):
            block['index'] = i

    def get(self, index):
        return self.blocks[index] if 0 <= index < len(self.blocks) else None


def main():
    nif = Nif()
    original, triangles = collision_triangles(nif)
    sk, shapes, parts = export(None, nif)
    assert [g['name'] for g in sk['groups']] == ['Idle', 'Death1']
    assert sk['tracks'][0]['trans'] == [(0, (5, 0, 0)), (1, (10, 0, 0))]
    assert len(parts) == len(shapes) == 1
    bone, positions, indices = parts[0]
    assert bone == shapes[0]['bone_index'] == sk['blocks'][2]
    assert np.array_equal(positions, shapes[0]['raw']['pos'])
    assert np.array_equal(positions + [5, 0, 0], original)
    assert np.array_equal(indices.ravel(), triangles.ravel())
    mesh = actor_mesh(shapes[0], sk, -1, np.full((3, 4), 255, dtype=np.uint8))
    assert mesh['bone'] == bone and np.array_equal(mesh['pos'], positions)
    with tempfile.TemporaryDirectory() as tmp:
        library = Path(tmp) / 'object.aml'
        write_actor_library(library, [mesh], [''], parts)
        assert struct.unpack('<4sII', library.read_bytes()[:12]) == (b'MWL1', 2, 1)
        write_actor_library(library, [mesh], [''])
        assert struct.unpack('<4sII', library.read_bytes()[:12]) == (b'MWL1', 1, 1)
    print('PASS: scripted object groups, parent tracks, rigid node binding, collision source and library versions')


if __name__ == '__main__':
    main()
