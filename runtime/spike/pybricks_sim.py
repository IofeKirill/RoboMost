"""Pybricks Powered Up devices backed by the same clock and physics as SPIKE App 3."""
import colorsys
import math
import sys
from collections import namedtuple
from types import SimpleNamespace

from api import Delay, integer

HSV = namedtuple('HSV', 'h s v')
COLOR_ROWS = (
    ('BLACK', (0, 0, 10)), ('MAGENTA', (300, 100, 100)), ('VIOLET', (270, 100, 100)),
    ('BLUE', (240, 100, 100)), ('CYAN', (180, 100, 100)), ('CYAN', (180, 100, 100)),
    ('GREEN', (120, 100, 100)), ('YELLOW', (60, 100, 100)), ('ORANGE', (30, 100, 100)),
    ('RED', (0, 100, 100)), ('WHITE', (0, 0, 100)),
)
STOP = {'coast': 0, 'brake': 1, 'hold': 2, 'none': 3, 'smart_coast': 4, 'smart_brake': 5}


def install(api, essential):
    model = 'Essential' if essential else 'Prime'
    port_count = 2 if essential else 6
    lego_color = tuple(HSV(*value) for _, value in COLOR_ROWS)
    color = {name: HSV(*value) for name, value in COLOR_ROWS}
    color.update(NONE=HSV(0, 0, -1), BROWN=HSV(30, 100, 50),
                 GRAY=HSV(0, 0, 50), PURPLE=HSV(270, 100, 100))

    def checked_port(port):
        return integer(port, 0, port_count - 1, 'Порт ' + model)

    def complete(operation, wait):
        if not wait:
            return None

        async def finish():
            status = await operation
            if status == api.motor.STALLED:
                raise OSError('Мотор не может продолжить движение.')
            if status in (api.motor.ERROR, api.motor.CANCELED):
                raise OSError('Движение мотора прервано.')

        if api.scheduler_running:
            return finish()
        return api.run(finish())

    def reading(value):
        if not api.scheduler_running:
            return value

        async def result():
            return value

        return result()

    class Motor:
        def __init__(self, port, positive_direction=1, gears=None, reset_angle=True):
            self._port = checked_port(port)
            self._direction = integer(positive_direction, -1, 1, 'Direction')
            if not self._direction:
                raise ValueError('Выбери положительное направление мотора.')
            self._ratio = 1.
            if gears:
                gear_trains = gears if isinstance(gears[0], (tuple, list)) else [gears]
                for train in gear_trains:
                    if len(train) < 2 or any(not isinstance(teeth, int) or teeth < 1 for teeth in train):
                        raise ValueError('Укажи число зубьев на шестернях, например [12, 36].')
                    self._ratio *= train[-1] / train[0]
            self._offset = self._angle_raw() if reset_angle else 0
            self._speed_limit = self._speed(10**8)
            self._acceleration = 1000

        def _angle_raw(self):
            return api.call('motor.relative_position', self._port)

        def _scale(self, value):
            return round(value * self._ratio * self._direction)

        def _speed(self, speed):
            limit = api.metadata['motorMaxVelocity'][self._port]
            return min(limit, round(abs(speed) * self._ratio))

        def _signed_speed(self, speed):
            return self._speed(speed) * (self._direction if speed >= 0 else -self._direction)

        def _drive(self, angle, speed, then, acceleration=None):
            if not speed and angle:
                raise ValueError('Для движения задай ненулевую скорость.')
            if acceleration is None:
                ramp = self._acceleration, self._acceleration
            else:
                ramp = tuple(max(1, min(10000, round(value * self._ratio))) for value in acceleration)
            return api.motor_degrees(self._port, self._scale(angle),
                max(1, min(self._speed_limit, self._speed(speed))), stop=then,
                acceleration=ramp[0], deceleration=ramp[1])

        def angle(self):
            return round((self._angle_raw() - self._offset) * self._direction / self._ratio)

        def reset_angle(self, angle=0):
            self._offset = self._angle_raw() - self._scale(angle)

        def speed(self, window=100):
            del window
            return round(api.call('motor.velocity', self._port) * self._direction / self._ratio)

        def run(self, speed):
            actual = self._signed_speed(speed)
            api.motor_run(self._port, max(-self._speed_limit, min(self._speed_limit, actual)),
                          acceleration=self._acceleration)

        def dc(self, duty):
            duty = max(-100, min(100, int(duty))) * self._direction
            api.call('motor.duty_cycle_set', self._port, duty)

        def stop(self):
            api.motor_stop(self._port, stop=STOP['coast'])

        def brake(self):
            api.motor_stop(self._port, stop=STOP['brake'])

        def hold(self):
            api.motor_stop(self._port, stop=STOP['hold'])

        def done(self):
            return not api.call('motor.busy', self._port)

        def stalled(self):
            return bool(api.call('motor.status', self._port)['stalled'])

        def run_angle(self, speed, rotation_angle, then=2, wait=True):
            return complete(self._drive(rotation_angle, speed, then), wait)

        def run_target(self, speed, target_angle, then=2, wait=True):
            return self.run_angle(speed, target_angle - self.angle(), then, wait)

        def run_time(self, speed, time, then=2, wait=True):
            actual = self._signed_speed(speed)
            result = api.motor_time(self._port, time,
                max(-self._speed_limit, min(self._speed_limit, actual)),
                stop=then, acceleration=self._acceleration, deceleration=self._acceleration)
            return complete(result, wait)

    class Sensor:
        def __init__(self, port, expected_device):
            self._port = checked_port(port)
            if api.call('device.id', self._port) != expected_device:
                raise OSError('Проверь, какой датчик подключён к этому порту.')

    class ColorSensor(Sensor):
        def __init__(self, port):
            super().__init__(port, 61)
            self._colors = tuple(lego_color) + (color['NONE'],)

        def reflection(self):
            return reading(int(api.call('sensor.read', self._port, 'color', 'reflection')))

        def _hsv(self):
            r, g, b, _ = api.call('sensor.read', self._port, 'color', 'rgbi')
            h, s, v = colorsys.rgb_to_hsv(r / 1023, g / 1023, b / 1023)
            return HSV(round(h * 360) % 360, round(s * 100), round(v * 100))

        def hsv(self, surface=True):
            del surface
            return reading(self._hsv())

        def ambient(self):
            return reading(self._hsv().v)

        def detectable_colors(self, colors=None):
            if colors is not None:
                self._colors = tuple(colors)
            return self._colors

        def color(self, surface=True):
            del surface
            index = api.call('sensor.read', self._port, 'color', 'color')
            measured = color['NONE'] if index < 0 else lego_color[index]
            if measured in self._colors:
                return reading(measured)
            if not self._colors:
                return reading(color['NONE'])
            def difference(candidate):
                hue = abs(measured.h - candidate.h) % 360
                return min(hue, 360 - hue) * min(measured.s, candidate.s) / 100 + abs(measured.s - candidate.s) + abs(measured.v - candidate.v)
            return reading(min(self._colors, key=difference))

    class UltrasonicSensor(Sensor):
        def __init__(self, port):
            super().__init__(port, 62)
            self.lights = SimpleNamespace(on=self._light, off=lambda: self._light(0))

        def distance(self):
            distance = api.call('sensor.read', self._port, 'distance', 'distance')
            return reading(2000 if distance < 0 else int(distance))

        def presence(self):
            return reading(False)

        def _light(self, brightness):
            values = [brightness] * 4 if isinstance(brightness, int) else list(brightness)
            api.call('sensor.output', self._port, 'distance', values)

    class ForceSensor(Sensor):
        def __init__(self, port):
            super().__init__(port, 63)

        def _force(self):
            return api.call('sensor.read', self._port, 'force', 'force') / 10

        def force(self):
            return reading(self._force())

        def distance(self):
            return reading(self._force() * .8)

        def pressed(self, force=3):
            return reading(self._force() >= force)

        def touched(self):
            return reading(bool(api.call('sensor.read', self._port, 'force', 'pressed')))

    class DriveBase:
        def __init__(self, left_motor, right_motor, wheel_diameter, axle_track):
            if left_motor._port == right_motor._port or min(wheel_diameter, axle_track) <= 0:
                raise ValueError('Укажи два разных мотора и размеры колёсной базы.')
            self._left, self._right = left_motor, right_motor
            self._diameter, self._track = wheel_diameter, axle_track
            self._scale = 360 / (math.pi * wheel_diameter)
            self._straight_speed, self._straight_acc, self._turn_rate, self._turn_acc = 200, 500, 90, 180
            self._gyro = False
            self.reset()

        def _motor_angles(self):
            return self._left.angle(), self._right.angle()

        def settings(self, straight_speed=None, straight_acceleration=None, turn_rate=None,
                     turn_acceleration=None):
            if straight_speed is not None: self._straight_speed = abs(straight_speed)
            if straight_acceleration is not None: self._straight_acc = straight_acceleration
            if turn_rate is not None: self._turn_rate = abs(turn_rate)
            if turn_acceleration is not None: self._turn_acc = turn_acceleration
            return self._straight_speed, self._straight_acc, self._turn_rate, self._turn_acc

        def _move(self, distance, angle, speed, then, wait, acceleration, scale):
            turn_magnitude = angle * self._track / self._diameter
            angles = (distance * self._scale + turn_magnitude, distance * self._scale - turn_magnitude)
            longest = max(map(abs, angles), default=0)
            if not longest:
                return None
            motors = (self._left, self._right)
            if not isinstance(acceleration, (tuple, list)):
                acceleration = acceleration, acceleration
            if len(acceleration) != 2 or min(acceleration) <= 0:
                raise ValueError('Ускорение и замедление задаются положительными числами.')
            for motor, amount in zip(motors, angles):
                if amount:
                    ratio = abs(amount) / longest
                    ramp = tuple(value * scale * ratio for value in acceleration)
                    motor._drive(amount, max(1, speed * ratio), then, ramp)
                else:
                    api.motor_stop(motor._port, stop=then)
            return complete(api.register(*(motor._port for motor in motors), stop=then), wait)

        def straight(self, distance, then=2, wait=True):
            return self._move(distance, 0, self._straight_speed * self._scale, then, wait,
                              self._straight_acc, self._scale)

        def turn(self, angle, then=2, wait=True, absolute=False):
            scale = self._track / self._diameter
            return self._move(0, angle - self.angle() if absolute else angle,
                              self._turn_rate * scale, then, wait, self._turn_acc, scale)

        def arc(self, radius, angle=None, distance=None, then=2, wait=True):
            if not radius or (angle is None) == (distance is None):
                raise ValueError('Укажи радиус дуги и угол или расстояние.')
            if angle is None:
                angle = math.degrees(distance / abs(radius))
            if distance is None:
                distance = math.pi * abs(radius) * angle / 180
            heading = angle * (-1 if radius < 0 else 1)
            return self._move(distance, heading, self._straight_speed * self._scale, then, wait,
                              self._straight_acc, self._scale)

        def curve(self, radius, angle, then=2, wait=True):
            return self.arc(radius, angle, then=then, wait=wait)

        def drive(self, speed, turn_rate):
            turn_magnitude = turn_rate * self._track / self._diameter
            self._left.run(speed * self._scale + turn_magnitude)
            self._right.run(speed * self._scale - turn_magnitude)

        def stop(self):
            self._left.stop()
            self._right.stop()

        def brake(self):
            self._left.brake()
            self._right.brake()

        def done(self):
            return self._left.done() and self._right.done()

        def stalled(self):
            return self._left.stalled() or self._right.stalled()

        def reset(self, distance=0, angle=0):
            self._baseline = self._motor_angles()
            self._heading = api.call('hub.motion', 'heading')
            self._distance, self._angle = distance, angle

        def distance(self):
            left, right = self._motor_angles()
            return self._distance + (left + right - sum(self._baseline)) / (2 * self._scale)

        def angle(self):
            if self._gyro:
                return self._angle + api.call('hub.motion', 'heading') - self._heading
            left, right = self._motor_angles()
            return self._angle + ((left - self._baseline[0]) - (right - self._baseline[1])) * self._diameter / (2 * self._track)

        def state(self):
            left, right = self._left.speed(), self._right.speed()
            return self.distance(), (left + right) / (2 * self._scale), self.angle(), (left - right) * self._diameter / (2 * self._track)

        def use_gyro(self, use_gyro):
            distance, angle = self.distance(), self.angle()
            self._gyro = bool(use_gyro)
            self.reset(distance, angle)

    def wait(milliseconds):
        milliseconds = integer(milliseconds, 0, 3600000, 'Время, мс')
        if api.scheduler_running:
            return Delay(api, milliseconds / 1000)
        api.pause(milliseconds / 1000)

    class StopWatch:
        def __init__(self):
            self._paused = False
            self.reset()

        def time(self):
            return self._saved + (0 if self._paused else round((api.now() - self._start) * 1000))

        def reset(self):
            self._start, self._saved = api.now(), 0

        def pause(self):
            self._saved, self._paused = self.time(), True

        def resume(self):
            if self._paused:
                self._start, self._paused = api.now(), False

    async def multitask(*awaitables, race=False):
        tasks = [[item.__await__(), api.now()] for item in awaitables]
        result = [None] * len(tasks)
        try:
            while any(tasks):
                now = api.now()
                for index, task in enumerate(tasks):
                    if task is None or task[1] > now + 1e-9:
                        continue
                    try:
                        task[1] = next(task[0])
                    except StopIteration as done:
                        tasks[index], result[index] = None, done.value
                        if race:
                            return tuple(result)
                if any(tasks):
                    class At:
                        def __await__(self):
                            yield min(task[1] for task in tasks if task is not None)
                    await At()
            return tuple(result)
        finally:
            for task in tasks:
                if task is not None:
                    task[0].close()

    def light_on(value):
        if not isinstance(value, tuple) or len(value) != 3:
            raise TypeError('Укажи цвет из библиотеки Color.')
        index = min(range(len(lego_color)), key=lambda i: abs(value[0] - lego_color[i].h)
                    + abs(value[1] - lego_color[i].s) + abs(value[2] - lego_color[i].v))
        api.call('hub.light', 0, index if value[2] >= 0 else -1, max(0, min(100, value[2])))

    def display_number(number):
        api.call('hub.display', 'text', str(number))

    class Hub:
        def __init__(self, top_side=None, front_side=None):
            del top_side, front_side
            self.light = SimpleNamespace(on=light_on, off=lambda: light_on(color['NONE']))
            self.imu = SimpleNamespace(
                heading=lambda: api.call('hub.motion', 'heading'),
                reset_heading=lambda angle=0: api.call('hub.motion', 'reset_yaw', round(angle * 10)),
                ready=lambda: True, stationary=lambda: bool(api.call('hub.motion', 'stable')))
            self.battery = SimpleNamespace(voltage=lambda: 8000, current=lambda: 0)
            self.system = SimpleNamespace(set_stop_button=lambda _: None)

    class PrimeHub(Hub):
        def __init__(self, top_side=None, front_side=None, broadcast_channel=None, observe_channels=None):
            if essential:
                raise ValueError('Для Essential используй EssentialHub().')
            del broadcast_channel, observe_channels
            super().__init__(top_side, front_side)
            self.buttons = SimpleNamespace(pressed=lambda: {
                label for index, label in enumerate(('left', 'right'))
                if api.call('hub.button_duration', index)})
            self.display = SimpleNamespace(number=display_number, text=lambda text, **_: api.call('hub.display', 'text', str(text)),
                off=lambda: api.call('hub.display', 'clear'),
                pixel=lambda row, column, brightness=100: api.call('hub.display', 'pixel', column, row, brightness),
                icon=lambda matrix: api.call('hub.display', 'matrix', [value for row in matrix for value in row]))
            def beep(frequency=500, duration=100):
                api.call('hub.sound', 'beep', frequency, duration, 100)
                return wait(duration)
            self.speaker = SimpleNamespace(beep=beep)

    class EssentialHub(Hub):
        def __init__(self, top_side=None, front_side=None, broadcast_channel=None, observe_channels=None):
            if not essential:
                raise ValueError('Выбери SPIKE Essential в настройках робота.')
            del broadcast_channel, observe_channels
            super().__init__(top_side, front_side)
            self.buttons = SimpleNamespace(pressed=lambda: {'center'} if api.call('hub.button_duration', 0) else set())

    pybricks = api.module('pybricks')
    pybricks.__path__ = []
    pybricks.parameters = api.module('pybricks.parameters',
        Port=SimpleNamespace(**{chr(65 + port): port for port in range(port_count)}),
        Direction=SimpleNamespace(CLOCKWISE=1, COUNTERCLOCKWISE=-1),
        Stop=SimpleNamespace(**{key.upper(): value for key, value in STOP.items()}),
        Color=type('Color', (), {**color, '__new__': lambda cls, h=0, s=0, v=100: HSV(h, s, v)}),
        Axis=SimpleNamespace(X=1, Y=2, Z=3),
        Button=SimpleNamespace(LEFT='left', RIGHT='right', CENTER='center'))
    pybricks.pupdevices = api.module('pybricks.pupdevices', Motor=Motor, ColorSensor=ColorSensor,
                                   UltrasonicSensor=UltrasonicSensor, ForceSensor=ForceSensor)
    pybricks.hubs = api.module('pybricks.hubs', PrimeHub=PrimeHub, InventorHub=PrimeHub, EssentialHub=EssentialHub)
    pybricks.robotics = api.module('pybricks.robotics', DriveBase=DriveBase)
    pybricks.tools = api.module('pybricks.tools', wait=wait, StopWatch=StopWatch, run_task=api.run,
                               multitask=multitask)
    # The adapter uses the internal SPIKE command implementation without
    # publishing LEGO's separate student modules in a Pybricks interpreter.
    imports = ('hub', 'motor', 'motor_pair', 'runloop', 'color', 'color_sensor',
               'distance_sensor', 'force_sensor', 'device')
    for name in list(sys.modules):
        if name.split('.')[0] in imports:
            del sys.modules[name]
