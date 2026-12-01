"""Optional, distance-based tyre contamination for the planar model.

Distances are metres. The same exposure curve is used in 3D: at rate 50,
twenty metres of rolling contact produce 50% contamination. Traction is an
explicit planar approximation, rather than an edit to encoder rotation.
"""
import math


def configuration(value=None):
    if value is None:
        value = {}
    if not isinstance(value, dict):
        raise ValueError('Некорректные настройки загрязнения колёс.')
    enabled, rate = value.get('enabled', False), value.get('rate', 50)
    if type(enabled) is not bool:
        raise ValueError('Режим загрязнения колёс должен быть логическим значением.')
    if type(rate) not in (int, float) or not math.isfinite(rate) or not 0 <= rate <= 100:
        raise ValueError('Скорость загрязнения колёс должна быть от 0 до 100.')
    return dict(enabled=enabled, rate=float(rate))


class WheelDirt:
    def __init__(self, count, value=None):
        self.config = configuration(value)
        self.distance = [0.] * count
        self.levels = [0.] * count

    def clean(self):
        self.distance[:] = [0.] * len(self.distance)
        self.levels[:] = [0.] * len(self.levels)

    def active(self, realistic):
        return bool(realistic and self.config['enabled'])

    def factors(self, realistic):
        return [1 - .65 * level for level in self.levels] if self.active(realistic) else [1.] * len(self.levels)

    def advance(self, distances, realistic):
        if not self.active(realistic):
            return
        decay = math.log(2) * self.config['rate'] / 1000
        for index, distance in enumerate(distances):
            self.distance[index] += distance
            self.levels[index] += (1 - self.levels[index]) * -math.expm1(-decay * distance)

    def snapshot(self, realistic):
        return dict(**self.config, active=self.active(realistic), levels=self.levels[:],
                    distance=self.distance[:], traction=self.factors(realistic))


def contact_paths(previous, current, positions):
    """Length of each grounded tyre centre's path, from a short actual pose step.

    Body lengths are centimetres. The midpoint twist keeps a pure turn's
    distance proportional to its angle, including a heading wrap at ±pi.
    A blocked chassis has no path even if its motor keeps spinning.
    """
    x, y, heading = previous
    turn = (current[2] - heading + math.pi) % (2 * math.pi) - math.pi
    mid = heading + turn / 2
    dx, dy = current[0] - x, current[1] - y
    forward = dx * math.cos(mid) + dy * math.sin(mid)
    right = -dx * math.sin(mid) + dy * math.cos(mid)
    return [math.hypot(forward - lateral * turn, right + longitudinal * turn) / 100
            for longitudinal, lateral in positions]
