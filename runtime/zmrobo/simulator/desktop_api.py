"""Desktop conveniences for the original Python API, using the same shared robot.

The original runner supplies the sensor and motor primitives.  No physics or
encoder conversion is duplicated here: all readings and movement still go to
the native world through Robot's JSON proxy.
"""
import random
import sys
from engine import number, port, motor_power, TICK


def install(world, module, advance, read, set_angle, set_second, encoder,
            reset_encoder, display, get_timer, reset_timer, stop_all):
    rcu, motors = sys.modules['rcu'], sys.modules['motor']
    sensor = sys.modules['sensor']
    direction = {}
    original_motor = world.motor

    # These are firmware settings. The model's wheel encoders already report angles.
    # Record them per run, without rescaling angles or simulating a second PID loop.
    speed_settings = {}
    power_limits = {}

    def configure_speed(which, code, p, i, d):
        which = port(which, world.count)
        if code not in (360, 780, 2048):
            raise ValueError('Выбери тип мотора E6 — 360, 780 или 2048 импульсов за оборот.')
        speed_settings[which] = (code, number(p, 0, 100), number(i, 0, 100), number(d, 0, 100))

    def set_limits(*limits):
        expected = 8 if world.count == 8 else 4
        if len(limits) != expected:
            raise ValueError(f'SetMotorPower ожидает {expected} значений.')
        # Validate all inputs before changing any setting. Never start the motors here.
        power_limits.update({n: number(value, 0, 100) for n, value in enumerate(limits, 1)})

    def limited(p, speed):
        if not power_limits:
            return speed
        limit = power_limits.get(p, 100)
        return max(-limit, min(limit, motor_power(speed)))

    def motor(p, speed):
        p = port(p, world.count)
        speed = motor_power(speed)
        return original_motor(p, limited(p, speed) * direction.get(p, 1))

    world.motor = motor
    for mod in (motors, rcu):
        mod.SetMotor = motor
        mod.SetMotorConstSpeed = motor
        mod.SetMotorConstSpeedValue = configure_speed
        mod.SetMotorDirection = lambda p, value: direction.__setitem__(port(p, world.count), 1 if value == 0 else -1)
    rcu.GetRandom = lambda lo, hi: random.randint(int(lo), int(hi))
    rcu.GetInVotage = lambda: world.device('voltage')
    rcu.GetInVoltage = rcu.GetInVotage
    rcu.GetMcuID = lambda: 'RoboMost-2D'
    rcu.GetSysVersion = lambda: 'RoboMost-2D'
    rcu.GetSysLanguage = lambda: 'ru'
    rcu.GetLeftButton = lambda: (advance(.003), world.device('button', 0))[1]
    rcu.GetRightButton = lambda: (advance(.003), world.device('button', 1))[1]

    def button_wait(index, state):
        while bool(world.device('button', index)) != state:
            advance(TICK)

    rcu.WaitLeftButtonPressed = lambda: button_wait(0, True)
    rcu.WaitRightButtonPressed = lambda: button_wait(1, True)
    rcu.WaitLeftButtonReleased = lambda: button_wait(0, False)
    rcu.WaitRightButtonReleased = lambda: button_wait(1, False)

    left, right = world.left, world.right
    left_reverse, right_reverse = False, False

    def initialize(a, b, reverse='no_reversal'):
        nonlocal left, right, left_reverse, right_reverse
        first, second = port(a, world.count), port(b, world.count)
        if first == second:
            raise ValueError('Левый и правый моторы должны быть на разных портах.')
        if reverse not in ('no_reversal', 'left_reversal', 'right_reversal', 'all_reversal', 'both_reversal'):
            raise ValueError('Неизвестный вариант реверса колёсной базы.')
        left, right = first, second
        left_reverse = reverse in ('left_reversal', 'all_reversal', 'both_reversal')
        right_reverse = reverse in ('right_reversal', 'all_reversal', 'both_reversal')

    def move_speeds(a, b):
        a, b = motor_power(a), motor_power(b)
        motor(left, a * (-1 if left_reverse else 1))
        motor(right, b * (-1 if right_reverse else 1))

    def move_stop():
        motor(left, 0); motor(right, 0)

    def move_run(side, speed):
        speed = motor_power(speed)
        directions = {'forward': (speed, speed), 'backward': (-speed, -speed),
                      'left': (-speed, speed), 'right': (speed, -speed)}
        side = {'turnleft': 'left', 'turnright': 'right'}.get(side, side)
        if side not in directions:
            raise ValueError('Направление движения: forward, backward, left или right.')
        move_speeds(*directions[side])

    def move_time(side, speed, seconds):
        seconds = number(seconds, 0, 3600)
        move_run(side, speed)
        try: advance(seconds)
        finally: move_stop()

    def speeds_time(a, b, seconds):
        seconds = number(seconds, 0, 3600)
        move_speeds(a, b)
        try: advance(seconds)
        finally: move_stop()

    def move_angle(side, speed, angle):
        angle = abs(number(angle, -1e8, 1e8))
        if angle and speed == 0:
            raise ValueError('Скорость должна быть ненулевой.')
        start = encoder(left)
        move_run(side, speed)
        try:
            while abs(encoder(left) - start) < angle:
                advance(TICK)
        finally: move_stop()

    module('move', SetMoveInitialize=initialize, SetMoveSpeed=move_speeds,
           SetMovePower=move_speeds, SetMoveRun=move_run,
           SetMoveStop=move_stop, SetMoveSpeedSecond=speeds_time,
           SetMoveRunSecond=move_time, SetMoveRunAngle=move_angle,
           SetMotorPower=set_limits, Stop=move_stop)
    lcd_commands = {
        'SetDisplayString': display.text,
        'SetDisplayVar': display.number,
        'SetDisplayVarU32': lambda row, value, *colors: display.number(row, value, *colors, unsigned=True),
        'SetDisplayStringXY': display.text_xy,
        'SetDisplayVarXY': display.number_xy,
        'SetLCDClear': display.clear,
        'SetLCDDot': display.dot,
        'SetLCDLine': display.line,
        'SetFontSize': display.set_font_size,
    }
    for name, function in lcd_commands.items():
        setattr(rcu, name, function)
    module('display', **lcd_commands)

    def light(p, mode=None):
        return read(p, 'light', mode)

    sensor.GetLightSensor = light
    rcu.IsUltra = lambda p, sign, distance: {'<': lambda a: a < distance, '>': lambda a: a > distance,
                                           '=': lambda a: a == distance, '<=': lambda a: a <= distance,
                                           '>=': lambda a: a >= distance}.get(sign, lambda a: a == distance)(read(p, 'sonar'))
