"""Bake the revised E6 Klann Studio assembly and its reviewed 6-leg mechanism.

Run with `python tools/build-klann-walker.py /path/to/E6_Klann_Walker.io`.
The importer uses the exact supplied CAD meshes and part layout. Physics uses
compound approximate beam and foot shapes at the actual axes and pin centers.
"""

import argparse
import base64
import json
import math
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'runtime/zmrobo3d/simulator'))
import studio_import as studio

MARK = '15e9808ef77bc43284f4e962dcce3f7886f1b3038b7ec2b53a87d96eb340bdac'
# The .io uses ZMROBO's 20 LDU stud grid (10 mm).  +X is the toe side.
SCALE = 0.0005
ORIGIN = [65, -45, 0]
ROTATION = [1, 0, 0, 0, -1, 0, 0, 0, -1]
AXIS = [0, 0, 1]
RATED_TORQUE = 0.21  # Nm; BE-3570A in the RoboMost hardware catalog.
PEAK_TORQUE = 0.45  # Nm; estimated maximum during startup and under load, pending a bench measurement.
DEVICE_MASSES = {'motor': 0.120, 'light': 0.020}  # kg; importer estimates
FRAME_PARTS = {
    'bp-7638.dat', 'bp-7528a.dat', 'bp-7523a(02).dat', 'bp-7081.dat',
    'bp-7527a.dat', 'bp-8817(02).dat', 'bp-3995.dat', 'bp-7004.dat', 'bp-7024.dat',
    'be-5148.dat', 'be-3570.dat', 'be-1146.dat',
}


def to_world(point):
    return [value * SCALE for value in studio.mv(ROTATION, studio.sub(point, ORIGIN))]


def part_point(part, local):
    return to_world(studio.add(part['position'], studio.mv(part['matrix'], local)))


def extents(part):
    a, b, c = part['localBounds']
    return studio.bounds([part_point(part, [x, y, z]) for x in a for y in b for z in c])


def box_at(center, half, origin, quaternion=None):
    result = {'type': 'box', 'position': studio.sub(center, origin), 'half': half}
    if quaternion:
        result['quaternion'] = quaternion
    return result


def bar(part, origin):
    bounds = part['localBounds']
    axis = studio.mv(ROTATION, studio.mv(part['matrix'], [0, 0, 1]))
    angle = math.atan2(axis[1], axis[0])
    q = [0, 0, math.sin(angle / 2), math.cos(angle / 2)]
    half = [(bounds[i][1] - bounds[i][0]) * SCALE / 2 for i in (2, 0, 1)]
    return box_at(part_point(part, studio.center(bounds)), half, origin, q)


def foot(part, origin):
    bounds = part['localBounds']
    axis = studio.mv(ROTATION, studio.mv(part['matrix'], [1, 0, 0]))
    angle = math.atan2(axis[1], axis[0])
    q = [0, 0, math.sin(angle / 2), math.cos(angle / 2)]
    half = [(high - low) * SCALE / 2 for low, high in bounds]
    return {**box_at(part_point(part, studio.center(bounds)), half, origin, q), 'friction': 1.18}


def build_mechanism(parts):
    bodies, joints, couplings = [], [], []
    positions = {'chassis': [0, 0, 0]}
    frames = [
        {'center': studio.center(box), 'half': [(hi - lo) / 2 for lo, hi in box], 'partId': part['id']}
        for part in parts[:84] + parts[196:]
        if part['part'] in FRAME_PARTS
        for box in [extents(part)]
    ]

    def add_body(name, pos, mass, shapes, ids, friction=0.18):
        positions[name] = pos
        bodies.append({'id': name, 'position': pos, 'mass': mass, 'shapes': shapes,
                       'partIds': ids, 'friction': friction})
        return name

    def add_hinge(name, parent, child, point, motor=None):
        j = {'id': name, 'type': 'hinge', 'parent': parent, 'child': child,
             'pivotA': studio.sub(point, positions[parent]), 'pivotB': studio.sub(point, positions[child]),
             'axisA': AXIS, 'axisB': AXIS}
        if motor is not None:
            j['motor'] = motor
        joints.append(j)
        return name

    for side, motor_port, offset in (('left', 1, 98), ('right', 3, 84)):
        lane = 1 if side == 'left' else -1
        shaft_joints = []
        for index, station in enumerate((-160, -80, 0, 80, 160)):
            name = ('rear', 'rear-idler', 'middle', 'front-idler', 'front')[index]
            geared = int(index % 2 == 1)
            gear_id = offset + index * 3
            shaft_parts = list(range(gear_id, gear_id + (2 if index == 4 else 3)))
            assert parts[gear_id]['part'] == ('bp-7045.dat' if geared else 'bp-7047.dat')
            shaft = to_world([station, 0, lane * 130])
            thickness = 0.010
            shapes = [{'type': 'cylinder', 'position': [0, 0, 0],
                       'quaternion': [math.sqrt(.5), 0, 0, math.sqrt(.5)], 'height': thickness,
                       'radius': 0.0262 if geared else 0.0162, 'segments': 16}]
            if not geared:
                leg_index = index // 2
                first = 112 + (0 if lane == 1 else 42) + leg_index * 14
                shaft_parts += [first, first + 7]
                shapes.append(bar(parts[first], shaft))
            shaft_body = add_body(f'shaft-{side}-{name}', shaft, 0.028 if geared else 0.023,
                                  shapes, shaft_parts)
            motor = {'port': motor_port, 'rpm': 180, 'torque': PEAK_TORQUE,
                     'workingTorqueNm': RATED_TORQUE, 'torqueEstimated': True,
                     'model': 'be-3570', 'title': 'Большой BE-3570A'} if index == 4 else None
            j = add_hinge(shaft_body, 'chassis', shaft_body, shaft, motor)
            shaft_joints.append(j)
            if index:
                couplings.append({'id': f'gears-{side}-{index}', 'type': 'parallel',
                                  'jointA': shaft_joints[index - 1], 'jointB': j,
                                  'ratio': -(24 / 40 if geared else 40 / 24), 'maxTorque': 0.86})

            if geared:
                continue
            ids = [first + n for n in range(14)]
            expect = ['bp-7022.dat', 'bp-7523a(12).dat', 'bp-7525a.dat', 'bp-7524a.dat', 'bp-7021.dat',
                      *['bp-7015a.dat'] * 6, 'bp-7600.dat', 'bp-7013.dat', 'bp-7013.dat']
            assert [parts[i]['part'] for i in ids] == expect
            # 1M transverse connector native centre is y=-7. The six physical
            # pivot positions are taken from the actual CAD pins, not inferred
            # from AABBs. This preserves the original phase of all six cranks.
            G, H, B, D, E, J = [part_point(parts[i], [0, -7, 0]) for i in ids[5:11]]
            suffix = f'{side}-{name}'
            links = []
            for label, body_part, mass, extras in (
                ('rocker-lower', 1, 0.010, [5, 8]), ('coupler', 2, 0.018, [9]),
                ('rocker-upper', 3, 0.013, [6, 10]), ('foot', 4, 0.035, [11, 12, 13]),
            ):
                part = parts[ids[body_part]]
                origin = part_point(part, studio.center(part['localBounds']))
                shapes = [bar(part, origin)]
                if label == 'foot':
                    shapes.append(foot(parts[ids[11]], origin))
                links.append(add_body(f'{label}-{suffix}', origin, mass, shapes,
                                      [ids[body_part], *[ids[k] for k in extras]], 0.24 if label == 'foot' else 0.18))
            lower, link, upper, distal = links
            for key, parent, child, pivot in (
                ('G', 'chassis', lower, G), ('H', 'chassis', upper, H),
                ('B', shaft_body, link, B), ('D', lower, link, D),
                ('E', link, distal, E), ('J', upper, distal, J),
            ):
                add_hinge(key + '-' + suffix, parent, child, pivot)

    return frames, {'version': 1, 'closedLoops': True, 'solverIterations': 110,
                    'contactFriction': 'coulomb', 'bodies': bodies, 'joints': joints, 'couplings': couplings}


def mesh_mass(triangles, density):
    # Signed tetrahedra with one vertex at the CAD origin. The other three
    # vertices are the oriented surface triangle, including cavity surfaces.
    volume6 = 0.0
    moments = [0.0, 0.0, 0.0]
    for _, (a, b, c) in triangles:
        signed6 = (a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2])
                   + a[2] * (b[0] * c[1] - b[1] * c[0]))
        volume6 += signed6
        for axis in range(3):
            moments[axis] += signed6 * (a[axis] + b[axis] + c[axis])
    if abs(volume6) < 1e-6:
        raise ValueError('Structural CAD part has no enclosed volume.')
    return abs(volume6) * SCALE ** 3 * density / 6, [v / (4 * volume6) for v in moments]


def weighted_center(items):
    mass = sum(kg for kg, _ in items)
    return mass, [sum(kg * pt[axis] for kg, pt in items) / mass for axis in range(3)]


def apply_masses(parts, geometries, frames, mechanism):
    centers, properties = {}, {}
    for p in parts:
        name, role = p['part'], p['role']
        if role == 'controller':
            data = studio.HARDWARE['controllers'][p['controller']]['massKg'], studio.center(p['localBounds'])
        elif role in DEVICE_MASSES:
            data = DEVICE_MASSES[role], studio.center(p['localBounds'])
        else:
            if name not in properties:
                density = 1180 if name == 'bp-7600.dat' else 1060  # kg/m³
                properties[name] = mesh_mass(geometries[name], density)
            data = properties[name]
        mass, local = data
        centers[p['id']] = mass, part_point(p, local)

    moving_ids = {i for body in mechanism['bodies'] for i in body['partIds']}
    mass, center = weighted_center([entry for i, entry in centers.items() if i not in moving_ids])
    total_mass, total_center = weighted_center(list(centers.values()))
    offsets = {'chassis': center}
    for box in frames:
        box['center'] = studio.sub(box['center'], center)
    for body in mechanism['bodies']:
        body['mass'], local_center = weighted_center([centers[i] for i in body['partIds']])
        shift = offsets[body['id']] = studio.sub(local_center, body['position'])
        body['position'] = studio.sub(local_center, center)
        for shape in body['shapes']:
            shape['position'] = studio.sub(shape['position'], shift)
    for joint in mechanism['joints']:
        joint['pivotA'] = studio.sub(joint['pivotA'], offsets[joint['parent']])
        joint['pivotB'] = studio.sub(joint['pivotB'], offsets[joint['child']])

    cad_origin = studio.add(ORIGIN, studio.mv(ROTATION, [v / SCALE for v in center]))
    return mass, center, cad_origin, {
        'totalMassKg': total_mass, 'centerFromOriginalCadOrigin': total_center,
        'chassisCenterFromOriginalCadOrigin': center,
        'motorMassEstimateKg': DEVICE_MASSES['motor'],
        'lightSensorMassEstimateKg': DEVICE_MASSES['light'],
    }


def lowest_foot_surface(parts, geometries, mechanism):
    foot_ids = {i for body in mechanism['bodies'] if body['id'].startswith('foot-') for i in body['partIds']}
    return min(part_point(parts[i], local)[1] for i in foot_ids
               for _, triangle in geometries[parts[i]['part']] for local in triangle)


def build(input_path):
    instances, geometries = studio.parse(input_path.read_bytes())
    signature = studio.model_signature(instances)
    if signature != MARK:
        raise ValueError('E6 Klann Studio layout changed; verify the mechanical binding before rebuilding.')
    frames, mechanism = build_mechanism(instances)
    floor = lowest_foot_surface(instances, geometries, mechanism)
    mass, center, cad_origin, estimate = apply_masses(instances, geometries, frames, mechanism)
    controller = studio.HARDWARE['controllers']['E6']
    descriptor = {
        'title': 'E6 · шагающий Кланна', 'controller': 'E6', 'controllerMassKg': controller['massKg'],
        'mass': mass, 'baseHeight': center[1] - floor, 'rpm': 180, 'torque': RATED_TORQUE,
        'boxes': frames, 'devices': {}, 'articulation': mechanism,
        'mechanicalProvenance': {'massEstimate': estimate},
        'warnings': [
            'Сборка Studio из 233 деталей, два мотора BE-3570A и два датчика света BE-1146.',
            'Массы моторов и датчиков оценочные, масса деталей вычислена по объёму CAD. Трение и контактные формы приближены.',
            'Номинальный момент мотора 0,21 Н·м. Оценочный предел при старте под нагрузкой 0,45 Н·м.',
        ],
    }
    configured = {'signature': signature, 'cadFrame': {'origin': cad_origin, 'scale': SCALE, 'front': '+X'},
                  'allowFrontRotation': True, 'descriptor': descriptor}
    result = studio.convert_articulated(instances, geometries, configured, {}, [])
    media = ROOT / 'resources/simulator3d/klann-e6'
    catalog = ROOT / 'runtime/zmrobo3d/simulator/catalog/walker-profiles'
    media.mkdir(parents=True, exist_ok=True)
    catalog.mkdir(parents=True, exist_ok=True)
    (media / 'robot.glb').write_bytes(base64.b64decode(result['glb']))
    result['descriptor']['source'] = {'format': 'Studio IO', 'partCount': len(instances), 'name': 'E6_Klann_Walker.io'}
    (media / 'robot.json').write_text(json.dumps(result['descriptor'], ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    (catalog / 'klann-e6-v2.json').write_text(json.dumps(configured, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'{len(instances)} parts, {len(mechanism["bodies"])} rigid bodies, '
          f'{len(mechanism["joints"])} hinges, {len(mechanism["couplings"])} gear pairings')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path)
    build(parser.parse_args().input)
