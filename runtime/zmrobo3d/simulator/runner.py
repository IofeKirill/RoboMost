"""Run the selected Python file with simulated device modules."""
import contextlib
import io
import json
import sys
import time
import subprocess  # Load host process management with the real clock.
import traceback
import types
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from engine import World, motor_power, TICK, number, port
from hardware import MEMORY_CELL_COUNT
from task_rules import Judge
from error_help import explain
from display_state import DisplayState
from command_compat import install as install_compatibility

def run(request, send, world=None, remote_advance=None):
    world = world if world is not None else World(request['scene'])
    controller_model = getattr(world, 'controller', getattr(world, 'model', 'E6'))
    e7 = controller_model == 'E7'
    judge=None if remote_advance else Judge(dict(request['scene'],task=None) if request.get('training') else request['scene'],{request['scene'].get('id','robot1'):world})
    class TaskEnded(Exception):pass
    rate = number(request.get('rate',1),1,8)
    next_frame = 0.0
    timer_origin = 0.0
    sampled = set()
    wall_sleep = time.sleep
    program = request['program']
    filename = program['filename']

    def frame():
        if not remote_advance:
            send('state',task=judge.snapshot(),props=[[p.x,p.y] for p in world.props],**world.snapshot())

    def advance(duration):
        nonlocal next_frame
        if duration > 0:
            sampled.clear()
        if remote_advance:
            return remote_advance(duration)
        remaining = duration
        while remaining > 1e-9:
            dt = min(TICK,remaining)
            world.step(dt)
            world.advance_props(dt)
            remaining -= dt
            judge.tick(world.time)
            if judge.status in ('success','failed','incomplete'):raise TaskEnded()
            wall_sleep(dt/rate)
            if world.time >= next_frame:
                frame()
                next_frame = world.time+0.04*rate

    def poll(key):
        # A scan can read several devices at one simulation instant. Repeated
        # reads still yield time when a program polls without an explicit wait.
        if key in sampled:
            advance(.001)
        sampled.add(key)

    def read(p,kind,mode=None):
        p = port(p,8)
        poll(('sensor',p,kind))
        return world.read(p,kind,mode)

    def wait(seconds):
        duration = number(seconds,0,3600)
        if duration:
            advance(duration)
        else:
            poll('wait')

    def read_laser(p, mode=None):
        if not e7 and (controller_model != 'E6' or mode == 2):
            return read(p, 'laser', 1 if mode is None else mode)
        if mode not in (None, 0, 1):
            raise ValueError('Режим лазера E7 должен быть 0 или 1.' if e7 else
                             'Режим лазера должен быть 0, 1 или 2 (старый режим симулятора).')
        # A longer ray distinguishes a hit at the measuring limit from no hit.
        distance = read(p, 'laser', 1 if e7 and mode != 1 else 2)
        return distance if distance <= (2000 if mode == 1 else 1200) else 8888

    light_thresholds = {}

    def get_light_threshold(p):
        p = port(p, world.sensor_count)
        if world.sensors.get(p, ('',))[0] != 'light':
            raise ValueError(f'На S{p} не настроен датчик света.')
        return light_thresholds[p] if p in light_thresholds else int(world.light_threshold(p))

    def set_light_threshold(p, value):
        get_light_threshold(p)
        if type(value) is not int or not 0 <= value <= 4096:
            raise ValueError('Порог датчика света должен быть целым числом от 0 до 4096.')
        light_thresholds[p] = value

    def reset_timer():
        nonlocal timer_origin
        timer_origin = world.system_time()

    def get_timer():
        poll('timer')
        return round(max(0,world.system_time()-timer_origin)*1000,6)

    def get_bluetooth():
        # Yield model time so a busy polling loop lets the other program run.
        advance(.003)
        return world.get_bluetooth()

    def set_bluetooth(data):
        world.set_bluetooth(data)
        advance(.003)

    def set_angle(p,speed,angle,wait=False):
        p = port(p,world.count)
        angle = number(angle,-1e8,1e8)
        speed = motor_power(speed)
        if angle == 0:
            world.motor(p,0)
            return
        if speed == 0:
            raise ValueError('Для поворота на угол задай ненулевую скорость.')
        if angle < 0:
            speed = -abs(speed)
        world.motor(p,speed)
        world.targets[p] = world.encoders[p]+abs(angle)*(1 if speed > 0 else -1)
        if wait:
            while p in world.targets:
                advance(TICK)

    def set_second(p,speed,seconds):
        seconds = number(seconds,0,3600)
        world.motor(p,speed)
        advance(seconds)
        world.motor(p,0)

    def encoder(p):
        advance(0.003)
        return round(world.encoders[port(p,world.count)])

    def reset_encoder(p):
        p = port(p,world.count)
        if p in world.targets:
            world.targets[p] -= world.encoders[p]
        world.encoders[p] = 0.0

    display_state=DisplayState(send,filename,controller_model)
    display_state.clear()

    def controller_button(key):
        advance(.003)
        return world.device('controller_read',key)

    def wait_controller_button(key, pressed):
        # A GUI click can deliver both edges between two robot API calls.
        # Observe events after this wait began, while ordinary Get*Button keeps
        # returning the instantaneous state rather than a latched press.
        initial=world.device('controller_wait_begin',key)
        if initial['state']==pressed:
            return
        send('buttonWait',button=key,pressed=bool(pressed),active=True)
        try:
            while True:
                advance(.003)
                if world.device('controller_wait_poll',key,bool(pressed),initial['token']):
                    return
        finally:
            send('buttonWait',button=key,pressed=bool(pressed),active=False)

    def controller_touch(axis):
        advance(.003)
        return world.device('controller_touch_read',axis)

    def set_data(i,v):
        world.cells[port(i, MEMORY_CELL_COUNT)] = number(v, -1e9, 1e9)

    def stop_all():
        for p in range(1,world.count+1):
            world.motor(p,0)

    def module(name, **functions):
        mod = types.ModuleType(name)
        vars(mod).update(functions)
        sys.modules[name] = mod
        return mod

    def device_read(op,*args):
        advance(.003)
        return world.device(op,*args)

    def tone(freq,seconds):
        number(freq,0,30000);seconds=number(seconds,0,3600)
        world.device('sound','tone',seconds if freq else 0)
        advance(seconds)

    def e7_tone(freq, duration):
        tone(freq, number(duration, 0, 3_600_000) / 1000)

    def e7_mp3(filename):
        if not isinstance(filename, str):
            raise ValueError('Укажи имя файла MP3.')
        world.device('sound', 'mp3', None)

    def sound_mp3(folder,file,seconds):
        port(folder,99);port(file,255);seconds=number(seconds,0,3600)
        world.device('sound','mp3',seconds);advance(seconds)

    def sound_preset(kind):
        durations={1:.2,2:1.2,3:.5}
        if kind not in durations:raise ValueError('Тип сигнала: 1, 2 или 3.')
        world.device('sound','preset',durations[kind]);advance(durations[kind])

    trace_port=None;trace_color='black'
    def trace_init(p,color,chassis):
        nonlocal trace_port,trace_color
        if world.sensors.get(p,('',))[0]!='line':raise ValueError('На этом порту нужен модуль линии.')
        if color not in ('black','white') or chassis not in ('wheeledchassis','mecanumchassis'):raise ValueError('Проверь цвет линии и тип базы.')
        trace_port=p;trace_color=color

    def line_begin(speed):
        if trace_port is None:raise ValueError('Сначала вызови trace.LineSetInitialize().')
        chassis_ports()
        world.device('line_auto',trace_port,number(speed,-100,100),trace_color)

    def chassis_ports():
        ports = getattr(world, 'wheel_ports', None)
        if not ports:
            ports = (getattr(world, 'left', None), getattr(world, 'right', None))
        if len(ports) < 2 or None in ports[:2]:
            raise ValueError('У этой модели нет колёсного шасси. Используй команды отдельных моторов.')
        return ports

    def drive_sides(left,right):
        powers=(left,right,left,right) if getattr(world,'drive',None)=='mecanum' or world.model=='Mecanum' else (left,right)
        ports=chassis_ports()
        for i,(p,power) in enumerate(zip(ports,powers)):
            mount=world.left_mount_sign if len(powers)==2 and i==0 else 1
            world.motor(p,number(power,-100,100)*mount*(-1 if world.reversed[i] else 1))

    def line_end():
        world.device('line_off');drive_sides(0,0)

    def line_states():
        values=[device_read('line_state',trace_port,i) for i in range(1,8)]
        return values if trace_color=='black' else [1-v for v in values]

    def line_milliseconds(speed,milliseconds):
        duration=number(milliseconds,0,3_600_000)/1000
        line_begin(speed)
        try:advance(duration)
        finally:line_end()

    def line_encoder(speed,angle):
        angle=abs(number(angle,-1e8,1e8))
        if angle and not speed:raise ValueError('Скорость должна быть ненулевой.')
        wheel=chassis_ports()[0]
        line_begin(speed);start_code=world.encoders[wheel]
        try:
            while abs(world.encoders[wheel]-start_code)<angle:advance(TICK)
        finally:line_end()

    def line_intersection(speed,kind):
        if kind not in (1,7,17):raise ValueError('Тип перекрёстка: 1, 7 или 17.')
        line_begin(speed)
        try:
            while True:
                states=line_states();left=bool(states[0] or states[1]);right=bool(states[5] or states[6])
                if (right if kind==1 else left if kind==7 else left and right):break
                advance(TICK)
        finally:line_end()

    def line_turn(left,right,index):
        if trace_port is None:raise ValueError('Сначала вызови trace.LineSetInitialize().')
        port(index,7)
        drive_sides(left,right)
        try:
            while device_read('line_state',trace_port,index)!=(1 if trace_color=='black' else 0):advance(TICK)
        finally:line_end()

    def line_calibrate(p,seconds):
        duration=number(seconds,0,3600);end=world.system_time()+duration;lo,hi=100.,0.
        while world.system_time()<end:
            for i in range(1,8):
                # One simultaneous sampling frame, not seven sequential polling delays.
                value=world.device('line_read',p,i);lo=min(lo,value);hi=max(hi,value)
            advance(min(.01,max(0,end-world.system_time())))
        world.device('line_threshold',p,(lo+hi)/2 if hi-lo>1 else 50)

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

    original_motor = world.motor

    def apply_motor(p, speed):
        return original_motor(p, limited(p, speed))

    world.motor = apply_motor
    motors = module('motor',SetMotor=world.motor,SetMotorConstSpeedValue=configure_speed,SetMotorStop=lambda p: world.motor(p,0),
        SetMotorCode=reset_encoder,GetMotorCode=encoder,SetMotorConstSpeed=world.motor,
        SetMotorSecond=set_second,SetMotorAngle=set_angle,SetMotorAngleDelay=lambda p,s,a: set_angle(p,s,a,True))
    sensors = module('sensor',GetLightSensor=lambda p: read(p,'light'),
        GetLightSensorData=lambda p: int(read(p,'light') < (get_light_threshold(p) if e7 else world.light_threshold(p))),
        Set3CLed=world.set_lamp,SetLightSensorLed=world.set_light_led,GetColorSensor=lambda p,mode: read(p,'color',mode),
        GetLaserDist=read_laser,GetUltrasound=lambda p: read(p,'sonar'),
        GetTouch=lambda p: read(p,'touch'),GetShortIRDist=lambda p: read(p,'ir'),
        SetAHRS=lambda p,mode: world.device('gyro_reset',p,mode),GetAHRS=lambda p,mode,axis=0: device_read('gyro',p,mode,axis),
        SetSmartEyeMode=lambda p,mode,color: world.device('eye_mode',p,mode,color),
        SetSmartEyeAllLed=lambda p,*colors: world.device('eye_colors',p,list(colors)),
        SetSmartEyeIRcode=lambda p,code: world.device('eye_send',p,code),
        GetSmartEyeIRcode=lambda p: device_read('eye_receive',p),GetSmartEyeDist=lambda p: device_read('eye_distance',p))
    if e7:
        sensors.GetLightSensorThreshold = get_light_threshold
        sensors.SetLightSensorThreshold = set_light_threshold
    module('trace',GetTraceV2I2C=lambda p,index:device_read('line_read',p,index),
        GetTraceV2I2CState=lambda p,index:device_read('line_state',p,index),
        GetTraceV2I2CChxState=lambda p,mode:device_read('line_group',p,mode),
        SetTraceV2I2AllColor=lambda p,color:world.device('line_colors',p,[color]*7),
        SetTraceV2I2Color=lambda p,*colors:world.device('line_colors',p,list(colors)),
        SetTraceV2I2Threshold=line_calibrate,LineSetInitialize=trace_init,LineBasis=line_begin,
        LineMillisecond=line_milliseconds,LineForBmp=line_encoder,LineIntersectionStop=line_intersection,LineTurnEncounterline=line_turn)
    controller = module('rcu',GetBluetoothData=get_bluetooth,SetBluetoothData=set_bluetooth,SetSysTime=reset_timer,GetSysTime=get_timer,
        _rm_initial_cells=lambda: (MEMORY_CELL_COUNT, world.initial_cells()
                                   if hasattr(world, 'initial_cells') else dict(world.cells)),
        GetData=lambda i: world.cells.get(port(i, MEMORY_CELL_COUNT), 0),SetData=set_data,
        SetWaitForTime=wait,SetRcuStop=stop_all,
        SetDisplayString=display_state.text,SetDisplayVar=display_state.number,
        SetDisplayVarU32=lambda row,value,*colors:display_state.number(row,value,*colors,unsigned=True),
        SetDisplayStringXY=display_state.text_xy,SetDisplayVarXY=display_state.number_xy,
        SetDisplayStr=display_state.text_xy,SetLCDClear=display_state.clear,SetFontSize=display_state.font_size,
        SetLCDDot=display_state.dot,SetLCDSolidCircle=display_state.circle,SetLCDLine=display_state.line,
        SetLCDFilledRectangle2=lambda x,y,w,h,color:display_state.rectangle(x,y,w,h,color,fill=True),
        SetLCDRectangle2=lambda x,y,w,h,line_width,color:display_state.rectangle(x,y,w,h,color,line_width),
        SetDisplayPicture=display_state.picture,
        GetLeftButton=lambda:controller_button('left'),GetRightButton=lambda:controller_button('right'),
        WaitLeftButtonPressed=lambda:wait_controller_button('left',1),
        WaitLeftButtonReleased=lambda:wait_controller_button('left',0),
        WaitRightButtonPressed=lambda:wait_controller_button('right',1),
        WaitRightButtonReleased=lambda:wait_controller_button('right',0),
        GetTouchScreen=lambda:controller_touch('state'),GetTouchScreenX=lambda:controller_touch('x'),GetTouchScreenY=lambda:controller_touch('y'),
        SetInBeep=lambda state:world.device('sound','beep',None if state else 0),
        SetInSound=e7_tone if e7 else tone,SoundStartBeep=sound_preset,SoundMp3=sound_mp3,
        SetMp3Play=e7_mp3 if e7 else lambda folder,file:world.device('sound','mp3',None),
        SetMp3Suspend=lambda:world.device('sound','mp3',0),SetMp3Sound=lambda volume:world.device('volume',volume))
    for mod in (motors,sensors):
        for key,value in vars(mod).items():
            if not key.startswith('_'):
                setattr(controller,key,value)

    # These are actuator commands, never compatibility stubs. Each run owns its pair.
    motor = world.motor
    # Articulated models have motors but no implicit left/right axle.
    # An explicit SetMoveInitialize still works with a user-selected pair.
    left = right = None

    def ensure_pair():
        nonlocal left, right
        if left is None:
            left, right = chassis_ports()[:2]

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
        ensure_pair()
        a, b = motor_power(a), motor_power(b)
        motor(left, a * (-1 if left_reverse else 1))
        motor(right, b * (-1 if right_reverse else 1))

    def move_stop():
        ensure_pair()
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
        ensure_pair()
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
    base_modules = {name: sys.modules[name] for name in ('rcu', 'motor', 'sensor', 'trace', 'move')}
    if remote_advance and any(device[0] == 'camera' for device in world.sensors.values()):
        def camera_mode(family, connection, mode, parameter=None, wait=False):
            args = (mode, parameter) if family == 'legacy' else (mode,)
            world.device('vision', family + '_mode', connection, *args)
            if wait:
                for _ in range(500):
                    if world.device('vision', family + '_ready', connection):
                        return
                    advance(.02)
                raise ValueError('ИИ-камера не переключилась в выбранный режим.')

        def get_camera(p, target, field):
            return device_read('vision', 'modern_read', p, target, field, False)

        def get_camera_text(p, target, field=None):
            return device_read('vision', 'modern_text', p, target, False)

        base_modules['ai'] = module('ai',
            SetAICamData=lambda mode, parameter=0: camera_mode('legacy', None, mode, parameter),
            SetWaitForAICamData=lambda mode, parameter=0: camera_mode('legacy', None, mode, parameter, True),
            SetAICamLED=lambda enabled: world.device('vision', 'legacy_led', None, enabled),
            GetAICamData=lambda field: device_read('vision', 'legacy_read', None, field),
            GetAICamVoice=lambda command: device_read('vision', 'legacy_voice', None, command))
        base_modules['aicam'] = module('aicam',
            SetAICamCmd=lambda port, mode: camera_mode('modern', port, mode),
            SetWaitAICamCmd=lambda port, mode: camera_mode('modern', port, mode, wait=True),
            GetAICam=get_camera, GetAICamStr=get_camera_text,
            GetAICamIDData=lambda port, target_id, field: device_read('vision', 'modern_read', port, target_id, field, True),
            GetAICamIDStr=lambda port, target_id: device_read('vision', 'modern_text', port, target_id, True))
    install_compatibility(base_modules, controller_model)

    sys.modules.pop('gyro_lib',None)

    class Log(io.TextIOBase):
        budget = 16000
        def write(self, text):
            if self.budget > 0 and text:
                send('log',text=text[:self.budget])
                self.budget -= len(text)
            return len(text)

    frame()
    sys.path.insert(1, str(Path(filename).parent))
    sys.argv = [filename]
    variables = {}
    last_report = 0
    def observe(frame, event, arg):
        nonlocal variables,last_report
        if frame.f_code.co_filename != filename:
            return None
        now = time.monotonic()
        if (event == 'return' and frame.f_code.co_name == '<module>') or now-last_report >= .10:
            values = {}
            for scope in (frame.f_globals,frame.f_locals):
                for key,val in list(scope.items())[:200]:
                    if key.startswith('_'):
                        continue
                    if type(val) in (str,bool,int,float,type(None)):
                        try:
                            values[key[:80]] = repr(val)[:160]
                        except ValueError:
                            pass
                    if len(values) >= 60:
                        break
            if values != variables:
                variables = values
                send('variables',values=values)
            last_report = now
        return observe
    try:
        if judge and judge.status in ('success','failed','incomplete'):raise TaskEnded()
        with contextlib.redirect_stdout(Log()), contextlib.redirect_stderr(Log()):
            # Never change sleep on the module used by the compiler or by
            # subprocess.wait(timeout): its backoff must not move the robot.
            # Program imports (including "from time import sleep") see the
            # virtual delay, while host modules retain the original clock.
            program_time = types.ModuleType('time')
            vars(program_time).update(vars(time))
            program_time.sleep = wait
            sys.modules['time'] = program_time
            if remote_advance:
                sys.settrace(observe)
            scope={'__name__':'__main__','__file__':filename}
            source=program['source'].lstrip('\ufeff')
            # A generated Python frame has no source line in the user's C/C++ file.
            native = source.startswith('import sys as _rm_sys\n_rm_sys.path.insert(') and 'from simulator import run as _rm_c_run' in source
            code_file = '<RoboMost C/C++>' if native else filename
            compiler = None if native else request.get('_scan')
            code=compiler[0](source,code_file,scope,compiler[1],sampled.clear) if compiler else None
            if compiler and code is None:
                from state_scan import prepare as prepare_state_scan
                code = prepare_state_scan(source, code_file, scope, compiler[1], sampled.clear, world.count)
            exec(code or compile(source,code_file,'exec'),scope)
    except TaskEnded:
        pass
    finally:
        sys.modules['time'] = time
        if judge:judge.finish()
        sys.settrace(None)
        try:
            if request.get('_drain_frames'):
                request['_drain_frames']()
        finally:
            stop_all()
        frame()

def main():
    protocol = sys.stdout
    def send(kind,**payload):
        print(json.dumps(dict(kind=kind,**payload),ensure_ascii=True),file=protocol,flush=True)
    request=None
    try:
        request=json.loads(sys.stdin.readline())
        run(request,send)
    except SystemExit as exc:
        if exc.code not in (None,0):
            send('error',text=str(exc.code))
            return 1
    except Exception as exc:
        send('error',text=traceback.format_exc(limit=12),details=explain(exc,(request or {}).get('program',{}).get('filename')))
        return 1
    send('done')
    return 0

if __name__=='__main__':
    sys.exit(main())
