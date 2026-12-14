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

    def motor(p, speed):
        p = port(p, world.count)
        speed = motor_power(speed)
        return original_motor(p, speed * direction.get(p, 1))

    world.motor = motor
    for mod in (motors, rcu):
        mod.SetMotor = motor
        mod.SetMotorConstSpeed = motor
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
        left, right = port(a, world.count), port(b, world.count)
        if left == right:
            raise ValueError('Левый и правый моторы должны быть на разных портах.')
        if reverse not in ('no_reversal', 'left_reversal', 'right_reversal', 'all_reversal', 'both_reversal'):
            raise ValueError('Неизвестный вариант реверса колёсной базы.')
        left_reverse = reverse in ('left_reversal', 'all_reversal', 'both_reversal')
        right_reverse = reverse in ('right_reversal', 'all_reversal', 'both_reversal')

    def move_speeds(a, b):
        motor(left, motor_power(a) * (-1 if left_reverse else 1))
        motor(right, motor_power(b) * (-1 if right_reverse else 1))

    def move_stop():
        motor(left, 0); motor(right, 0)

    def move_run(side, speed):
        speed = motor_power(speed)
        directions = {'forward': (speed, speed), 'backward': (-speed, -speed),
                      'left': (-speed, speed), 'right': (speed, -speed)}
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

    def four_motors(*speeds):
        if world.count == 8:
            raise NotImplementedError('Настройка предельной мощности моторов E7 доступна на реальном контроллере.')
        if len(speeds) != 4:
            raise ValueError('SetMotorPower принимает четыре скорости.')
        for p, speed in enumerate(speeds, 1): motor(p, speed)

    module('move', SetMoveInitialize=initialize, SetMoveSpeed=move_speeds,
           SetMovePower=move_speeds, SetMoveRun=move_run,
           SetMoveStop=move_stop, SetMoveSpeedSecond=speeds_time,
           SetMoveRunSecond=move_time, SetMoveRunAngle=move_angle,
           SetMotorPower=four_motors)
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
