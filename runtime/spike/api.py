"""SPIKE App 3 Python surface over the native, shared RoboMost world.

Public modules are installed per interpreter; no EV3 or ZMROBO module is loaded.
Awaitables issue motor commands immediately, matching the SPIKE teaching API,
then cooperate through runloop and the parent's simulation clock when awaited.
"""
import inspect
import math
import sys
import time
import types


def integer(value, minimum, maximum, name='value'):
    if type(value) is not int:
        raise TypeError(name + ' должен быть целым числом.')
    if not minimum <= value <= maximum:
        raise ValueError(name + ': допустимый диапазон ' + str(minimum) + '…' + str(maximum) + '.')
    return value


class Delay:
    def __init__(self, api, seconds):
        self.api, self.until = api, api.now() + seconds
    def __await__(self):
        while self.api.now() + 1e-9 < self.until:
            yield self.until
        return None


class MotorOperation:
    def __init__(self, api, ports, stop):
        self.api, self.ports = api, tuple(ports)
        self.serial = {p: api.call('motor.status', p).get('serial') for p in self.ports}
        self.continue_ports = self.ports if stop == 3 else ()
    def status(self):
        running = False
        for p in self.ports:
            state = self.api.call('motor.status', p)
            if state.get('serial') != self.serial[p]:
                return self.api.motor.CANCELED
            if state.get('error'):
                return self.api.motor.ERROR
            if state.get('stalled'):
                return self.api.motor.STALLED
            running |= bool(state.get('busy'))
        return self.api.motor.RUNNING if running else self.api.motor.READY
    def __await__(self):
        while True:
            status = self.status()
            if status != self.api.motor.RUNNING:
                return status
            yield self.api.now() + .01


class Condition:
    def __init__(self, api, condition, timeout):
        if not callable(condition):
            raise TypeError('runloop.until принимает функцию без аргументов.')
        self.api, self.condition = api, condition
        self.deadline = api.now() + timeout / 1000 if timeout else math.inf
    def __await__(self):
        while not self.condition():
            if self.api.now() >= self.deadline:
                return False
            yield min(self.deadline, self.api.now() + .01)
        return True


class API:
    def __init__(self, call, metadata):
        self.call, self.metadata = call, metadata
        self.pairs, self.active = {}, {}
        self.continuous = set()
        self.background = {}
        self.yaw_face = 0
        self.scheduler_running = False
        self.motor = self.module('motor')
        self.install()

    def module(self, name, **members):
        result = types.ModuleType(name)
        result.__dict__.update(members)
        sys.modules[name] = result
        return result

    def now(self):
        return float(self.call('system_time'))

    def pause(self, seconds):
        self.call('advance', min(3600., seconds))

    def port(self, p):
        return integer(p, 0, 5, 'port')

    def velocity(self, p, speed):
        maximum = self.metadata.get('motorMaxVelocity', [1050] * 6)
        limit = int(maximum[p] if p < len(maximum) else 1050)
        return integer(speed, -limit, limit, 'velocity (градусы/с)')

    def stop_mode(self, mode):
        integer(mode, 0, 5, 'stop')
        return ('coast', 'brake', 'hold', 'continue', 'smart_coast', 'smart_brake')[mode]

    def acceleration(self, value):
        return integer(value, 1, 10000, 'acceleration/deceleration')

    def register(self, *ports, stop=1):
        op = MotorOperation(self, ports, stop)
        for p in ports:
            self.active[p] = op
            self.continuous.discard(p)
        return op

    def motor_run(self, p, velocity, *, acceleration=1000):
        p = self.port(p); self.velocity(p, velocity); self.acceleration(acceleration)
        self.call('motor.run', p, velocity, acceleration)
        self.active.pop(p, None)
        if velocity: self.continuous.add(p)
        else: self.continuous.discard(p)

    def motor_stop(self, p, *, stop=1):
        p = self.port(p)
        self.call('motor.stop', p, self.stop_mode(stop))
        self.active.pop(p, None); self.continuous.discard(p)

    def motor_degrees(self, p, degrees, velocity, *, stop=1, acceleration=1000, deceleration=1000):
        p = self.port(p); integer(degrees, -2147483648, 2147483647, 'degrees')
        self.velocity(p, velocity); self.acceleration(acceleration); self.acceleration(deceleration)
        if degrees and not velocity: raise ValueError('Для движения на угол нужна ненулевая скорость.')
        self.call('motor.target', p, degrees * (-1 if velocity < 0 else 1), abs(velocity), 'relative', 0, self.stop_mode(stop), acceleration, deceleration)
        return self.register(p, stop=stop)

    def motor_time(self, p, duration, velocity, *, stop=1, acceleration=1000, deceleration=1000):
        p = self.port(p); integer(duration, 0, 3600000, 'duration (мс)')
        self.velocity(p, velocity); self.acceleration(acceleration); self.acceleration(deceleration)
        self.call('motor.run_for_time', p, duration, velocity, self.stop_mode(stop), acceleration, deceleration)
        return self.register(p, stop=stop)

    def motor_position(self, p, position, velocity, *, direction=2, stop=1, acceleration=1000, deceleration=1000, relative=False):
        p = self.port(p); integer(position, -2147483648, 2147483647, 'position')
        self.velocity(p, velocity); integer(direction, 0, 3, 'direction')
        self.acceleration(acceleration); self.acceleration(deceleration)
        if not velocity: raise ValueError('Для поворота в положение нужна ненулевая скорость.')
        # Public direction values are documented by LEGO; the wire contract uses
        # 0 shortest, 1 clockwise, 2 counter-clockwise, 3 longest.
        internal_direction = {0: 1, 1: 2, 2: 0, 3: 3}[direction]
        self.call('motor.target', p, position, abs(velocity), 'relative_position' if relative else 'absolute', internal_direction, self.stop_mode(stop), acceleration, deceleration)
        return self.register(p, stop=stop)

    def pair_ports(self, pair):
        integer(pair, 0, 2, 'pair')
        if pair not in self.pairs: raise ValueError('Сначала вызови motor_pair.pair().')
        return self.pairs[pair]

    def pair(self, pair, left_motor, right_motor):
        integer(pair, 0, 2, 'pair'); left_motor = self.port(left_motor); right_motor = self.port(right_motor)
        if left_motor == right_motor: raise ValueError('Для пары выбери два разных мотора.')
        # Validate actual connections before remembering the pair.
        self.call('motor.status', left_motor); self.call('motor.status', right_motor)
        self.pairs[pair] = (left_motor, right_motor)

    def unpair(self, pair):
        a, b = self.pair_ports(pair)
        self.motor_stop(a); self.motor_stop(b); del self.pairs[pair]

    def steering(self, steering, velocity):
        integer(steering, -100, 100, 'steering')
        left, right = (1., 1. - steering / 50.) if steering >= 0 else (1. + steering / 50., 1.)
        return round(velocity * left), round(velocity * right)

    def pair_speeds(self, pair, left, right):
        a, b = self.pair_ports(pair)
        self.velocity(a, left); self.velocity(b, right)
        signs = self.metadata.get('pairMountSigns', [1] * 6)
        signs = list(signs)
        if 'left' in self.metadata: signs[self.metadata['left']] = self.metadata.get('left_pair_sign', 1)
        if 'right' in self.metadata: signs[self.metadata['right']] = self.metadata.get('right_pair_sign', 1)
        return a, b, left * int(signs[a]), right * int(signs[b])

    def pair_tank(self, pair, left_velocity, right_velocity, *, acceleration=1000):
        a, b, left, right = self.pair_speeds(pair, left_velocity, right_velocity)
        self.motor_run(a, left, acceleration=acceleration); self.motor_run(b, right, acceleration=acceleration)

    def pair_move(self, pair, steering, *, velocity=360, acceleration=1000):
        self.pair_tank(pair, *self.steering(steering, velocity), acceleration=acceleration)

    def pair_stop(self, pair, *, stop=1):
        for p in self.pair_ports(pair): self.motor_stop(p, stop=stop)

    def pair_tank_degrees(self, pair, degrees, left_velocity, right_velocity, *, stop=1, acceleration=1000, deceleration=1000):
        integer(degrees, -2147483648, 2147483647, 'degrees')
        a, b, left, right = self.pair_speeds(pair, left_velocity, right_velocity)
        maximum = max(abs(left), abs(right))
        if degrees and not maximum: raise ValueError('Для движения на угол нужна ненулевая скорость.')
        for p, speed in ((a, left), (b, right)):
            if speed and degrees:
                distance = round(degrees * abs(speed) / maximum)
                self.motor_degrees(p, distance, speed, stop=stop, acceleration=acceleration, deceleration=deceleration)
            else: self.motor_stop(p, stop=stop)
        return self.register(a, b, stop=stop)

    def pair_degrees(self, pair, degrees, steering, *, velocity=360, stop=1, acceleration=1000, deceleration=1000):
        return self.pair_tank_degrees(pair, degrees, *self.steering(steering, velocity), stop=stop, acceleration=acceleration, deceleration=deceleration)

    def pair_tank_time(self, pair, left_velocity, right_velocity, duration, *, stop=1, acceleration=1000, deceleration=1000):
        a, b, left, right = self.pair_speeds(pair, left_velocity, right_velocity)
        for p, speed in ((a, left), (b, right)):
            self.motor_time(p, duration, speed, stop=stop, acceleration=acceleration, deceleration=deceleration)
        return self.register(a, b, stop=stop)

    def pair_time(self, pair, duration, steering, *, velocity=360, stop=1, acceleration=1000, deceleration=1000):
        left, right = self.steering(steering, velocity)
        return self.pair_tank_time(pair, left, right, duration, stop=stop, acceleration=acceleration, deceleration=deceleration)

    def run(self, *coroutines):
        if self.scheduler_running: raise RuntimeError('runloop.run вызывается один раз, вне async-функции.')
        tasks = []
        for coroutine in coroutines:
            if not inspect.isawaitable(coroutine): raise TypeError('runloop.run принимает корутины, например main().')
            tasks.append([coroutine.__await__(), self.now()])
        self.scheduler_running = True
        try:
            while tasks:
                now = self.now()
                for task in list(tasks):
                    if task[1] > now + 1e-9: continue
                    try:
                        delay = next(task[0])
                        if not isinstance(delay, (float, int)): raise TypeError('В runloop можно ожидать команды SPIKE и runloop.')
                        task[1] = float(delay)
                    except StopIteration:
                        tasks.remove(task)
                if tasks:
                    self.pause(max(.001, min(.01, min(task[1] for task in tasks) - self.now())))
        finally:
            self.scheduler_running = False
            for iterator, _ in tasks: iterator.close()

    def drain(self):
        # SPIKE finite commands also run when the caller omits await. Continuous
        # motor.run/motor_pair.move stay live until Stop, as in LEGO lessons.
        while self.active or self.continuous or self.background:
            for p, operation in list(self.active.items()):
                status = operation.status()
                if status != self.motor.RUNNING:
                    if self.active.get(p) is operation:
                        self.active.pop(p, None)
                        if status == self.motor.READY: self.continuous.update(operation.continue_ports)
            # Only an explicit API stop/replacement ends a continuous command.
            # Small valid velocities can have a duty rounded to zero percent.
            for kind, deadline in list(self.background.items()):
                if self.now() + 1e-9 >= deadline: self.background.pop(kind, None)
            if self.active or self.continuous or self.background: self.pause(.01)

    def halt(self):
        for p in self.metadata.get('motorPorts', range(6)):
            try: self.call('motor.stop', p, 'brake')
            except (ValueError, OSError): pass
        self.active.clear(); self.continuous.clear(); self.background.clear()

    def install(self):
        period = 1 << 30
        time.ticks_ms = lambda: int(round(self.now() * 1000)) % period
        time.ticks_us = lambda: int(round(self.now() * 1000000)) % period
        time.ticks_add = lambda ticks, delta: (int(ticks) + int(delta)) % period
        time.ticks_diff = lambda left, right: (int(left) - int(right) + period // 2) % period - period // 2
        time.sleep_ms = lambda ms: self.pause(integer(ms, 0, 3600000, 'duration (мс)') / 1000)
        time.sleep_us = lambda us: self.pause(integer(us, 0, 3600000000, 'duration (мкс)') / 1000000)
        def sleep(seconds):
            if type(seconds) not in (int, float) or not math.isfinite(seconds) or not 0 <= seconds <= 3600:
                raise ValueError('time.sleep: длительность от 0 до 3600 секунд.')
            self.pause(seconds)
        time.sleep = sleep
        sys.modules['utime'] = time
        motor = self.motor
        for name, value in dict(COAST=0, BRAKE=1, HOLD=2, CONTINUE=3, SMART_COAST=4, SMART_BRAKE=5,
                                CLOCKWISE=0, COUNTERCLOCKWISE=1, SHORTEST_PATH=2, LONGEST_PATH=3,
                                READY=0, RUNNING=1, STALLED=2, CANCELED=3, ERROR=4, DISCONNECTED=5).items(): setattr(motor, name, value)
        motor.run = self.motor_run; motor.stop = self.motor_stop
        motor.run_for_degrees = self.motor_degrees; motor.run_for_time = self.motor_time
        motor.run_to_absolute_position = self.motor_position
        motor.run_to_relative_position = lambda p, position, velocity, **options: self.motor_position(p, position, velocity, relative=True, **options)
        motor.absolute_position = lambda p: int(self.call('motor.position', self.port(p)))
        motor.relative_position = lambda p: int(self.call('motor.relative_position', self.port(p)))
        motor.reset_relative_position = lambda p, position=0: self.call('motor.reset_relative_position', self.port(p), integer(position, -2147483648, 2147483647, 'position'))
        motor.velocity = lambda p: int(self.call('motor.velocity', self.port(p)))
        motor.get_duty_cycle = lambda p: int(round(self.call('motor.duty_cycle', self.port(p)) * 100))
        self.module('motor_pair', PAIR_1=0, PAIR_2=1, PAIR_3=2, pair=self.pair, unpair=self.unpair,
                    move=self.pair_move, move_tank=self.pair_tank, stop=self.pair_stop,
                    move_for_degrees=self.pair_degrees, move_for_time=self.pair_time,
                    move_tank_for_degrees=self.pair_tank_degrees, move_tank_for_time=self.pair_tank_time)
        self.module('runloop', run=self.run,
                    sleep_ms=lambda ms: Delay(self, integer(ms, 0, 3600000, 'duration (мс)') / 1000),
                    until=lambda condition, timeout=0: Condition(self, condition, integer(timeout, 0, 3600000, 'timeout (мс)')))
        colors = dict(BLACK=0, MAGENTA=1, PURPLE=2, BLUE=3, AZURE=4, TURQUOISE=5, GREEN=6, YELLOW=7, ORANGE=8, RED=9, WHITE=10, UNKNOWN=-1)
        self.module('color', **colors)
        self.module('color_sensor', reflection=lambda p: int(self.call('sensor.read', self.port(p), 'color', 'reflection')),
                    color=lambda p: int(self.call('sensor.read', self.port(p), 'color', 'color')),
                    rgbi=lambda p: tuple(self.call('sensor.read', self.port(p), 'color', 'rgbi')))
        self.module('distance_sensor', distance=lambda p: int(self.call('sensor.read', self.port(p), 'distance', 'distance')),
                    clear=lambda p: self.call('sensor.output', self.port(p), 'distance', [0, 0, 0, 0]),
                    show=lambda p, pixels: self.call('sensor.output', self.port(p), 'distance', list(pixels)))
        self.module('force_sensor', pressed=lambda p: bool(self.call('sensor.read', self.port(p), 'force', 'pressed')),
                    force=lambda p: int(self.call('sensor.read', self.port(p), 'force', 'force')))
        self.module('device', id=lambda p: int(self.call('device.id', self.port(p))),
                    ready=lambda p: bool(self.call('device.id', self.port(p))))
        hub = self.module('hub'); hub.__path__ = []
        hub.port = self.module('hub.port', **{chr(65 + p): p for p in range(6)})
        hub.button = self.module('hub.button', LEFT=1, RIGHT=2, pressed=lambda b: self.call('hub.button_duration', {1: 0, 2: 1}[integer(b, 1, 2, 'button')]))
        hub.motion_sensor = self.module('hub.motion_sensor', **dict(TOP=0, FRONT=1, RIGHT=2, BOTTOM=3, BACK=4, LEFT=5),
            tilt_angles=lambda: tuple(self.call('hub.motion', 'tilt_angles')),
            angular_velocity=lambda raw=False: tuple(self.call('hub.motion', 'angular_velocity', bool(raw))),
            acceleration=lambda raw=False: tuple(self.call('hub.motion', 'acceleration', bool(raw))),
            reset_yaw=lambda angle=0: self.call('hub.motion', 'reset_yaw', integer(angle, -360000, 360000, 'yaw')),
            set_yaw_face=lambda face: self.call('hub.motion', 'set_yaw_face', integer(face, 0, 5, 'face')),
            get_yaw_face=lambda: self.yaw_face,
            up_face=lambda: self.call('hub.motion', 'up_face'),
            stable=lambda: bool(self.call('hub.motion', 'stable')))
        def set_yaw_face(face):
            self.yaw_face = integer(face, 0, 5, 'face')
            return self.call('hub.motion', 'yaw_face', face)
        hub.motion_sensor.set_yaw_face = set_yaw_face
        hub.light = self.module('hub.light', POWER=0,
            color=lambda which, color, *, brightness=100: self.call('hub.light', integer(which, 0, 0, 'light'), integer(color, -1, 10, 'color'), integer(brightness, 0, 100, 'brightness')))
        self.install_matrix(hub)
        def beep(freq=440, duration=500, volume=100):
            integer(freq, 0, 12000, 'frequency (Гц)'); integer(duration, 0, 3600000, 'duration (мс)'); integer(volume, 0, 100, 'volume')
            self.call('hub.sound', 'beep', freq, duration, volume)
            self.background['sound'] = self.now() + duration / 1000
            return Delay(self, duration / 1000)
        def stop_sound():
            self.background.pop('sound', None)
            return self.call('hub.sound', 'stop')
        hub.sound = self.module('hub.sound', DEFAULT=0, beep=beep, stop=stop_sound)
    def install_matrix(self, hub):
        patterns = {
            'HEART': ['09090', '99999', '99999', '09990', '00900'],
            'HEART_SMALL': ['00000', '09090', '09990', '00900', '00000'],
            'HAPPY': ['00000', '09090', '00000', '90009', '09990'],
            'SMILE': ['00000', '09090', '00000', '09990', '00000'],
            'SAD': ['00000', '09090', '00000', '09990', '90009'],
            'YES': ['00000', '00009', '00090', '90900', '09000'],
            'NO': ['90009', '09090', '00900', '09090', '90009'],
            'SQUARE': ['99999', '90009', '90009', '90009', '99999'],
            'SQUARE_SMALL': ['00000', '09990', '09090', '09990', '00000'],
            'DIAMOND': ['00900', '09090', '90009', '09090', '00900'],
            'DIAMOND_SMALL': ['00000', '00900', '09090', '00900', '00000'],
        }
        images = {n: [round(int(v) * 100 / 9) for row in pattern for v in row] for n, pattern in patterns.items()}
        names = list(images)
        def show(pixels):
            pixels = list(pixels)
            if len(pixels) != 25: raise ValueError('Матрица SPIKE содержит 25 пикселей.')
            for value in pixels: integer(value, 0, 100, 'pixel')
            return self.call('hub.display', 'matrix', pixels)
        def show_image(image):
            image = integer(image, 0, len(names) - 1, 'image')
            return show(images[names[image]])
        def write(text):
            text = str(text)
            self.call('hub.display', 'text', text[:500])
            self.background['matrix'] = self.now() + .5 * max(1, len(text))
            # Native console preserves all text; its display renderer can scroll.
            return Delay(self, .5 * max(1, len(text)))
        hub.light_matrix = self.module('hub.light_matrix', show=show, show_image=show_image, write=write,
            clear=lambda: self.call('hub.display', 'clear'),
            set_pixel=lambda x, y, intensity: self.call('hub.display', 'pixel', integer(x, 0, 4, 'x'), integer(y, 0, 4, 'y'), integer(intensity, 0, 100, 'intensity')),
            get_pixel=lambda x, y: self.call('hub.display', 'get_pixel', integer(x, 0, 4, 'x'), integer(y, 0, 4, 'y')),
            set_orientation=lambda orientation: self.call('hub.display', 'orientation', integer(orientation, 0, 3, 'orientation')),
            **{'IMAGE_' + name: index for index, name in enumerate(names)})
