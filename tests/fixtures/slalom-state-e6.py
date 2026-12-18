import rcu
import sensor
import motor

# ---------- Настройки моторов и датчиков ----------
# RoboMost: program ports
LEFT_MOTOR = 1  # устройство подключено на порт Motor 1
RIGHT_MOTOR = 3  # устройство подключено на порт Motor 3
LEFT_LIGHT = 5  # устройство подключено на порт Sensor 5
RIGHT_LIGHT = 6  # устройство подключено на порт Sensor 6
SONAR = 8  # устройство подключено на порт Sensor 8
# --------------------------------------------------

dist = rcu.GetData(7)
kArc = rcu.GetData(8) / 10
turnTime = rcu.GetData(4)
kD = rcu.GetData(3)
kP = rcu.GetData(2) / 10
speed = rcu.GetData(1)
state = "LINE"
startTime = 0
left_speed = 0
right_speed = 0
left_light = 0
right_light = 0
lastDev = 0
currentDist = 0

def ReadLight(port):
    return sensor.GetLightSensor(port) / rcu.GetData(port)

def Line():
    global lastDev, left_speed, right_speed, left_light, right_light
    dev = left_light - right_light
    pReg = dev * kP
    dReg = (dev - lastDev) * kD
    control = pReg + dReg
    lastDev = dev
    left_speed = speed + control
    right_speed = speed - control

def task1():
    global state, startTime, left_speed, right_speed, left_light, right_light, currentDist
    while True:
        left_light = ReadLight(LEFT_LIGHT)
        right_light = ReadLight(RIGHT_LIGHT)
        currentDist = sensor.GetUltrasound(SONAR)
        time = rcu.GetSysTime()

        if state == "LINE":
            if currentDist < dist:
                state = "TURN_1"
                startTime = time
            else:
                Line()
        elif state == "TURN_1":
            if time - startTime > turnTime:
                state = "ARC"
            else:
                left_speed = speed
                right_speed = -speed
        elif state == "ARC":
            if right_light < 30:
                startTime = time
                state = "ARRIVAL"
            else:
                left_speed = speed * kArc
                right_speed = speed
        elif state == "ARRIVAL":
            if time - startTime > 150:
                state = "TURN_2"
                startTime = time
            else:
                left_speed = speed * kArc
                right_speed = speed
        elif state == "TURN_2":
            if time - startTime > turnTime:
                state = "LINE"
            else:
                left_speed = speed
                right_speed = -speed

        motor.SetMotor(LEFT_MOTOR, left_speed)
        motor.SetMotor(RIGHT_MOTOR, right_speed)
        rcu.SetWaitForTime(0.001)

task1()
