"""Planar mecanum drive in centimetres, seconds and radians.

Wheel order is front-left, front-right, rear-left, rear-right. Positive rim
speed moves an ordinary wheel forwards. Positive chassis yaw turns towards
the robot's right (the screen's clockwise direction). Roller angles are the
unoriented roller axes measured from forwards towards the robot's left.
This is the 2D approximation; it is not the 3D contact solver.
"""
import math

DEFAULT = dict(wheelbase=14., track=18., rollerAngles=[45., -45., -45., 45.])


def _inverse(matrix):
    rows = [list(row)+[float(i == j) for j in range(3)] for i, row in enumerate(matrix)]
    for column in range(3):
        pivot = max(range(column, 3), key=lambda i: abs(rows[i][column]))
        if abs(rows[pivot][column]) < 1e-8:
            raise ValueError('Расположение роликов не позволяет управлять движением по трём осям.')
        rows[column], rows[pivot] = rows[pivot], rows[column]
        scale = rows[column][column]
        rows[column] = [v/scale for v in rows[column]]
        for i in range(3):
            if i != column:
                factor = rows[i][column]
                rows[i] = [a-factor*b for a, b in zip(rows[i], rows[column])]
    return [row[3:] for row in rows]


def configuration(value=None):
    if value is not None and not isinstance(value, dict):
        raise ValueError('Некорректные настройки меканум-привода.')
    cfg = dict(DEFAULT, **(value or {}))
    for key in ('wheelbase', 'track'):
        if type(cfg[key]) not in (int, float) or not math.isfinite(cfg[key]) or not 5 <= cfg[key] <= 60:
            raise ValueError('Колея и база меканума должны быть от 5 до 60 см.')
        cfg[key] = float(cfg[key])
    angles = cfg['rollerAngles']
    if (not isinstance(angles, (list, tuple)) or len(angles) != 4
            or any(type(v) not in (int, float) or not math.isfinite(v) or not 5 <= abs(v) <= 85 for v in angles)):
        raise ValueError('Укажи четыре угла роликов: от −85° до −5° или от 5° до 85°.')
    cfg['rollerAngles'] = list(map(float, angles))
    rows = constraints(cfg)
    # Detect rank-deficient layouts before accepting or saving a robot.
    _inverse([[sum(row[i]*row[j] for row in rows) for j in range(3)] for i in range(3)])
    return {key: cfg[key] for key in DEFAULT}


def constraints(cfg):
    a, b = cfg['wheelbase']/2, cfg['track']/2
    positions = ((a, -b), (a, b), (-a, -b), (-a, b))
    rows = []
    for (forward, right), angle in zip(positions, cfg['rollerAngles']):
        side = 1/math.tan(math.radians(angle))
        rows.append((1., side, forward*side-right))
    return rows


def chassis_speed(wheels, cfg):
    rows = constraints(cfg)
    matrix = [[sum(row[i]*row[j] for row in rows) for j in range(3)] for i in range(3)]
    rhs = [sum(row[i]*speed for row, speed in zip(rows, wheels)) for i in range(3)]
    inverse = _inverse(matrix)
    return [sum(v*r for v, r in zip(row, rhs)) for row in inverse]


def wheel_speeds(chassis, cfg):
    return [sum(a*b for a, b in zip(row, chassis)) for row in constraints(cfg)]


def dynamics(previous, wheels, cfg, dt, realistic=False, wear=0, traction=None):
    target = chassis_speed(wheels if traction is None else [v*g for v,g in zip(wheels,traction)], cfg)
    if not realistic:
        speed = target
    else:
        # Approximate finite planar grip. Motor lag and motor mismatch are
        # already applied by World; this caps acceleration of the chassis.
        strength = min(1., max(0., wear))
        forward_grip, lateral_grip = 200*(1-.25*strength), 140*(1-.4*strength)
        if traction is not None:
            grip=sum(traction)/len(traction);forward_grip*=grip;lateral_grip*=grip
        change = [target[i]-previous[i] for i in range(3)]
        load = math.hypot(change[0]/forward_grip, change[1]/lateral_grip)
        fraction = min(1., dt/load) if load else 1.
        speed = [previous[i]+change[i]*fraction for i in range(2)]
        angular_grip = lateral_grip/((cfg['wheelbase']+cfg['track'])/2)
        speed.append(previous[2]+max(-angular_grip*dt, min(angular_grip*dt, change[2])))
    ground = wheel_speeds(speed, cfg)
    return speed, [wheel-value for wheel, value in zip(wheels, ground)]
