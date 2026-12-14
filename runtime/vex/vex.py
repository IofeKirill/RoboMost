"""VEX IQ Python API subset backed by RoboMost simulation commands."""

MSEC = "msec"
SECONDS = "sec"
DEGREES = "degrees"
TURNS = "turns"
PERCENT = "percent"
RPM = "rpm"
DPS = "dps"
MM = "mm"
CM = "cm"
INCHES = "inches"
FORWARD = "forward"
REVERSE = "reverse"
LEFT = "left"
RIGHT = "right"
COAST = "coast"
BRAKE = "brake"
HOLD = "hold"
XAXIS, YAXIS, ZAXIS = range(3)
ROLL, PITCH, YAW = range(3)
CYLINDER1, CYLINDER2, CYLINDERALL = 0, 1, 255


class Ports:
    for _index in range(1, 13):
        locals()[f"PORT{_index}"] = _index


class Color:
    BLACK, RED, GREEN, BLUE = 0x000000, 0xFF0000, 0x00FF00, 0x0000FF
    WHITE, YELLOW, ORANGE, PURPLE, CYAN = 0xFFFFFF, 0xFFFF00, 0xFF8000, 0x800080, 0x00FFFF


class LedStateType:
    OFF, ON = 0, 100


class FadeType:
    OFF, SLOW, FAST = range(3)


class OrientationType:
    ROLL, PITCH, YAW = ROLL, PITCH, YAW


_events = []
_polling = False


def _when(read, callback, edge="change", arguments=()):
    _events.append([read, callback, edge, read(), arguments])


def _poll():
    global _polling
    if _polling:
        return
    _polling = True
    try:
        for event in tuple(_events):
            read, callback, edge, previous, arguments = event
            current = read()
            event[3] = current
            if current != previous and (edge == "change" or bool(current) == (edge == "rise")):
                callback(*arguments)
    finally:
        _polling = False


def _bind(request, robot):
    global _request, _robot
    _request, _robot = request, robot
    _events.clear()


def wait(duration, units=MSEC):
    _request("advance", float(duration) if units == SECONDS else float(duration) / 1000)
    _poll()


def _degrees(value, units):
    return float(value) * (360 if units == TURNS else 1)


def _percent(value, units):
    # The VEX IQ Smart Motor's unloaded top speed is 100 rpm.
    return max(-100, min(100, float(value) / (6 if units == "dps" else 1)))


class Motor:
    def __init__(self, port, reverse=False, *args):
        self.port = int(port)
        if args:
            reverse = args[-1]
        mechanically_reversed = bool(_request("vex_motor_mount_reverse", self.port))
        self._direction = -1 if bool(reverse) != mechanically_reversed else 1
        self._speed = 50
        self._stopping = COAST
        self._timeout = None
        self._offset = 0

    def installed(self):
        return _request("vex_motor_installed", self.port)

    def set_velocity(self, velocity, units=PERCENT):
        self._speed = _percent(velocity, units)

    def set_stopping(self, mode):
        self._stopping = mode

    def set_timeout(self, value, units=MSEC):
        self._timeout = float(value) * (1000 if units == SECONDS else 1)

    def spin(self, direction, velocity=None, units=PERCENT):
        speed = self._speed if velocity is None else _percent(velocity, units)
        return _request("vex_motor", self.port, speed * self._direction * (-1 if direction == REVERSE else 1))

    def stop(self, mode=None):
        _request("vex_motor_stop", self.port, mode or self._stopping)

    def spin_for(self, direction, angle, units=DEGREES, velocity=None, units_v=PERCENT, wait=True):
        speed = self._speed if velocity is None else _percent(velocity, units_v)
        if units in (MSEC, SECONDS):
            self.spin(direction, speed)
            globals()["wait"](angle, units)
            self.stop()
            return True
        distance = _degrees(angle, units) * self._direction * (-1 if direction == REVERSE else 1)
        _request("vex_motor_for", self.port, abs(speed), distance, self._stopping)
        if wait:
            return self._wait()
        return True

    def _wait(self):
        started = _request("vex_time")
        while not self.is_done():
            if self._timeout is not None and _request("vex_time") - started >= self._timeout:
                self.stop()
                return False
            wait(5)
        return True

    def position(self, units=DEGREES):
        degrees = _request("vex_encoder", self.port) * self._direction + self._offset
        return degrees / 360 if units == TURNS else degrees

    def set_position(self, value, units=DEGREES):
        self._offset += _degrees(value, units) - self.position()

    def reset_position(self):
        self.set_position(0)

    def spin_to_position(self, rotation, units=DEGREES, velocity=None, units_v=PERCENT, wait=True):
        return self.spin_for(FORWARD, _degrees(rotation, units) - self.position(), DEGREES, velocity, units_v, wait)

    def velocity(self, units=PERCENT):
        value = _request("vex_motor_velocity", self.port) * self._direction
        return value if units == "dps" else value / 6

    def is_done(self):
        return not _request("vex_motor_busy", self.port)

    def is_spinning(self):
        return abs(self.velocity()) > 1e-6

    def set_max_torque(self, value, units=PERCENT):
        _request("vex_motor_limit", self.port, float(value))

    def _measurement(self, kind):
        return _request("vex_motor_measurement",self.port,kind)

    def current(self, units=None):
        return self._measurement("current")

    def power(self, units=None):
        return self._measurement("power")

    def torque(self, units=None):
        return self._measurement("torque")

    def temperature(self, units=None):
        return self._measurement("temperature")

    def efficiency(self, units=None):
        return self._measurement("efficiency")


class MotorGroup:
    def __init__(self, *motors):
        if len(motors) < 2:
            raise ValueError("Для группы нужны два или больше моторов.")
        self.motors = motors

    def set_velocity(self, velocity, units=PERCENT):
        for motor in self.motors:
            motor.set_velocity(velocity, units)

    def spin(self, direction, velocity=None, units=PERCENT):
        for motor in self.motors:
            motor.spin(direction, velocity, units)

    def spin_for(self, direction, amount, units=DEGREES, velocity=None, units_v=PERCENT, wait=True):
        if units in (MSEC, SECONDS):
            self.spin(direction, velocity, units_v)
            globals()["wait"](amount, units)
            self.stop()
            return True
        for motor in self.motors:
            motor.spin_for(direction, amount, units, velocity, units_v, False)
        return not wait or self._wait()

    def spin_to_position(self, target, units=DEGREES, velocity=None, units_v=PERCENT, wait=True):
        for motor in self.motors:
            motor.spin_to_position(target, units, velocity, units_v, False)
        return not wait or self._wait()

    def stop(self, mode=None):
        for motor in self.motors:
            motor.stop(mode)

    def set_stopping(self, mode):
        for motor in self.motors:
            motor.set_stopping(mode)

    def set_position(self, value, units=DEGREES):
        for motor in self.motors:
            motor.set_position(value, units)

    def reset_position(self):
        self.set_position(0)

    def set_timeout(self, ms, units=MSEC):
        for motor in self.motors:
            motor.set_timeout(ms, units)

    def set_max_torque(self, value, units=PERCENT):
        for motor in self.motors:
            motor.set_max_torque(value, units)

    def position(self, units=DEGREES):
        return self.motors[0].position(units)

    def velocity(self, units=PERCENT):
        return sum(m.velocity(units) for m in self.motors) / len(self.motors)

    def current(self, units=None):
        return self.motors[0].current(units)

    def power(self, units=None):
        return self.motors[0].power(units)

    def torque(self, units=None):
        return self.motors[0].torque(units)

    def temperature(self, units=None):
        return self.motors[0].temperature(units)

    def efficiency(self, units=None):
        return self.motors[0].efficiency(units)

    def is_done(self):
        return all(m.is_done() for m in self.motors)

    def is_spinning(self):
        return any(m.is_spinning() for m in self.motors)

    def _wait(self):
        result = True
        for motor in self.motors:
            result = motor._wait() and result
        return result


class DriveTrain:
    def __init__(self, left, right, wheel_travel=200, track_width=145.3966, wheel_base=101.6,
                 units=MM, external_gear_ratio=1):
        self.left, self.right = left, right
        self.wheel_travel = wheel_travel * (25.4 if units == INCHES else 1)
        self.track = track_width * (25.4 if units == INCHES else 1)
        self.ratio = external_gear_ratio
        self.drive_speed = 50
        self.turn_speed = 50

    def set_drive_velocity(self, speed, units=PERCENT):
        self.drive_speed = _percent(speed, units)

    def set_turn_velocity(self, speed, units=PERCENT):
        self.turn_speed = _percent(speed, units)

    def set_stopping(self, mode):
        self.left.set_stopping(mode)
        self.right.set_stopping(mode)

    def stop(self, mode=None):
        self.left.stop(mode)
        self.right.stop(mode)

    def drive(self, direction):
        self.left.spin(direction, self.drive_speed)
        self.right.spin(direction, self.drive_speed)

    def turn(self, direction):
        left, right = (FORWARD, REVERSE) if direction == RIGHT else (REVERSE, FORWARD)
        self.left.spin(left, self.turn_speed)
        self.right.spin(right, self.turn_speed)

    def is_moving(self):
        return self.left.is_spinning() or self.right.is_spinning()

    def velocity(self, units=PERCENT):
        return (self.left.velocity(units)+self.right.velocity(units))/2

    def set_timeout(self, value, units=MSEC):
        self.left.set_timeout(value, units)
        self.right.set_timeout(value, units)

    def drive_for(self, direction, distance, units=MM, wait=True):
        angle = distance * (25.4 if units == INCHES else 1) * 360 * self.ratio / self.wheel_travel
        return self._move(direction, direction, angle, self.drive_speed, wait)

    def turn_for(self, direction, angle, units=DEGREES, wait=True):
        import math
        size = _degrees(angle, units) * math.pi * self.track * self.ratio / self.wheel_travel
        return self._move(FORWARD if direction == RIGHT else REVERSE,
                          REVERSE if direction == RIGHT else FORWARD, size, self.turn_speed, wait)

    def _move(self, left, right, angle, speed, blocking):
        self.left.spin_for(left, angle, DEGREES, speed, PERCENT, False)
        self.right.spin_for(right, angle, DEGREES, speed, PERCENT, False)
        return self.left._wait() and self.right._wait() if blocking else True

    def is_done(self):
        return self.left.is_done() and self.right.is_done()


class SmartDrive(DriveTrain):
    def __init__(self, left, right, inertial, *dimensions):
        super().__init__(left, right, *dimensions)
        self.inertial = inertial

    def heading(self, units=DEGREES):
        return self.inertial.heading(units)

    def rotation(self, units=DEGREES):
        return self.inertial.rotation(units)

    def turn_to_heading(self, target, units=DEGREES, wait=True):
        angle = (_degrees(target, units)-self.heading()+180)%360-180
        return self.turn_for(RIGHT if angle>=0 else LEFT, abs(angle), DEGREES, wait)

    def turn_to_rotation(self, target, units=DEGREES, wait=True):
        angle = _degrees(target, units)-self.rotation()
        return self.turn_for(RIGHT if angle>=0 else LEFT, abs(angle), DEGREES, wait)


class _Sensor:
    def __init__(self, port):
        self.port = int(port)

    def _read(self, mode):
        return _request("vex_sensor", self.port, mode)

    def _output(self, key, value):
        return _request("vex_device_output", self.port, key, value)

    def installed(self):
        return bool(_request("vex_sensor_installed", self.port))


class Distance(_Sensor):
    def object_distance(self, units=MM):
        mm = self._read("distance")
        return mm / (25.4 if units==INCHES else 10 if units==CM else 1)

    def is_object_detected(self):
        return bool(self._read("detected"))

    def object_velocity(self):
        return self._read("distanceVelocity")

    def object_size(self):
        return self._read("objectSize")


class Sonar(Distance):
    distance = Distance.object_distance


class Optical(_Sensor):
    def brightness(self):
        return self._read("brightness")

    def hue(self):
        return self._read("hue")

    def is_near_object(self):
        return bool(self._read("detected"))

    def color(self):
        rgb = int(self._read("rgb"))
        colors = (Color.RED,Color.GREEN,Color.BLUE,Color.BLACK,Color.WHITE,Color.YELLOW,Color.ORANGE,Color.PURPLE,Color.CYAN)
        def distance(c):
            return sum((((c >> bit)&255)-((rgb >> bit)&255))**2 for bit in (16,8,0))
        return min(colors,key=distance)

    def set_light_power(self, power):
        self._output("light",max(0,min(100,float(power))))

    set_light = set_light_power

    def object_detected(self, callback, args=()):
        _when(self.is_near_object, callback, "rise", args)

    def object_lost(self, callback, args=()):
        _when(self.is_near_object, callback, "fall", args)


class ColorSensor(Optical):
    pass


class Bumper(_Sensor):
    def pressing(self):
        return bool(self._read("touch"))

    def pressed(self, callback, args=()):
        _when(self.pressing, callback, "rise", args)

    def released(self, callback, args=()):
        _when(self.pressing, callback, "fall", args)


class Touchled(Bumper):
    def set_color(self, color):
        self._output("led", color)

    def off(self):
        self.set_color(Color.BLACK)

    def set_brightness(self, percent):
        self._output("brightness", max(0,min(100,float(percent))))

    def set_fade(self, mode):
        self._output("fade", mode)


class Pneumatic(_Sensor):
    def extend(self, cylinder):
        self._output("extend", cylinder)

    def retract(self, cylinder):
        self._output("retract", cylinder)

    def pump(self, enable):
        self._output("pump", bool(enable))

    def pump_on(self):
        self.pump(True)

    def pump_off(self):
        self.pump(False)


class Inertial:
    def __init__(self, smartport=None):
        self._heading_zero = 0
        self._rotation_zero = 0
        self.port = smartport

    def _angle(self):
        return _request("vex_heading") if self.port is None else _request("vex_sensor", self.port, "gyro")

    def rotation(self, units=DEGREES):
        angle = self._angle() - self._rotation_zero
        return angle / 360 if units == TURNS else angle

    def heading(self, units=DEGREES):
        angle = (self._angle() - self._heading_zero) % 360
        return angle / 360 if units == TURNS else angle

    def reset_heading(self):
        self.set_heading(0)

    def reset_rotation(self):
        self.set_rotation(0)

    def set_heading(self, angle, units=DEGREES):
        self._heading_zero = self._angle()-_degrees(angle,units)

    def set_rotation(self, angle, units=DEGREES):
        self._rotation_zero = self._angle()-_degrees(angle,units)

    def calibrate(self):
        self._heading_zero = self._rotation_zero = self._angle()

    def is_calibrating(self):
        return False

    def installed(self):
        return self.port is None or bool(_request("vex_sensor_installed",int(self.port)))

    def rate(self, units=DPS):
        rate = _request("vex_imu_rate",ZAXIS) if self.port is None else _request("vex_sensor",int(self.port),"gyroRate")
        return rate/6 if units==RPM else rate

    def gyro_rate(self, axis, units=DPS):
        rate = _request("vex_imu_rate",int(axis))
        return rate/6 if units==RPM else rate

    def orientation(self, axis, units=DEGREES):
        angle = _request("vex_imu_orientation",int(axis))
        return angle/360 if units==TURNS else angle

    def acceleration(self, axis):
        return _request("vex_imu_acceleration",int(axis))

    def changed(self, callback, args=()):
        _when(lambda:round(self.heading(),1),callback,"change",args)


class Gyro(Inertial):
    pass


class _ControllerInput:
    def __init__(self, name):
        self.name = name

    def position(self):
        return int(_request("vex_controller",self.name))

    def pressing(self):
        return bool(self.position())

    def pressed(self, callback, args=()):
        _when(self.pressing,callback,"rise",args)

    def released(self, callback, args=()):
        _when(self.pressing,callback,"fall",args)


class Controller:
    def __init__(self, *args):
        for name in ("axisA","axisB","axisC","axisD","buttonEUp","buttonEDown","buttonFUp","buttonFDown",
                     "buttonLUp","buttonLDown","buttonRUp","buttonRDown","buttonL3","buttonR3"):
            setattr(self,name,_ControllerInput(name))

    def installed(self):
        return bool(_request("vex_controller","installed"))


class _VisionObject:
    def __init__(self, value=None):
        self.exists = False
        self.id = self.centerX = self.centerY = self.width = self.height = self.originX = self.originY = 0
        if value:
            self.__dict__.update(value)


class Vision(_Sensor):
    class Signature:
        def __init__(self, signature, *thresholds):
            self.id = signature

    def __init__(self, port, *configuration):
        super().__init__(port)
        self.objects = ()

    def take_snapshot(self, signature, count=8):
        rows = _request("vex_camera_snapshot",self.port,getattr(signature,"id",signature))
        self.objects = tuple(_VisionObject(row) for row in rows[:count])
        return self.objects

    def largest_object(self):
        return self.objects[0] if self.objects else _VisionObject()

    def set_brightness(self, value):
        self._output("brightness",value)


class AiVision(Vision):
    ALL_AIOBJS = "ai"
    ALL_TAGS = "tags"
    ALL_COLORS = "colors"
    ALL_CODES = "codes"


class _Screen:
    def __init__(self):
        self._pen_width = 1

    def print(self, *values):
        print(*values, end="")
        _request("vex_screen_print"," ".join(str(value) for value in values))

    def next_row(self):
        print()
        _request("vex_screen_next")

    def clear_screen(self):
        _request("vex_screen_clear")

    def set_cursor(self, row, column):
        _request("vex_screen_cursor",row,column)

    def clear_row(self, row):
        _request("vex_screen_clear_row",row)

    def set_pen_width(self, width):
        self._pen_width = max(1,int(width))

    def draw_line(self, x, y, x2, y2):
        _request("vex_screen_line",x,y,x2,y2,self._pen_width)

    def draw_pixel(self, x, y):
        self.draw_line(x,y,x,y)

    def draw_rectangle(self, x, y, width, height):
        self.draw_line(x,y,x+width,y)
        self.draw_line(x+width,y,x+width,y+height)
        self.draw_line(x+width,y+height,x,y+height)
        self.draw_line(x,y+height,x,y)

    def draw_circle(self, x, y, radius):
        from math import cos, sin
        for i in range(45):
            self.draw_pixel(x+round(radius*cos(i*.14)),y+round(radius*sin(i*.14)))


class _Timer:
    def __init__(self):
        self._zero = 0

    def reset(self):
        self._zero = _request("vex_time")

    def time(self, units=MSEC):
        time = _request("vex_time") - self._zero
        return time / 1000 if units == SECONDS else time


class Brain:
    def __init__(self):
        self.screen = _Screen()
        self.timer = _Timer()
        self.battery = _Battery()

    def play_note(self, octave, note, duration):
        _request("vex_play_note",octave,note,duration)


class _Battery:
    def capacity(self):
        return 100
