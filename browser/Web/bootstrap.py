import sys,json,time,traceback,js,contextlib,io
sys.path.insert(0,'/sim')
req=json.loads(requestJson)
def send(kind,**p):
    js.notify(json.dumps(dict(kind=kind,**p),ensure_ascii=False,allow_nan=False))
def rpc(op,*args):
    reply=json.loads(js.ask(json.dumps(dict(op=op,args=args),allow_nan=False)))
    if reply.get('error'): raise RuntimeError(reply['error'])
    return reply.get('result')
class Stdout(io.TextIOBase):
    def write(self,text):
        if text:send('log',text=text[:4096])
        return len(text)
try:
    time.sleep=lambda delay:js.nap(delay*1000)
    if req.get('robot',{}).get('model')=='IQ2':
        import vex
        vex._bind(rpc,req['robot'])
        with contextlib.redirect_stdout(Stdout()),contextlib.redirect_stderr(Stdout()):
            exec(_code201,{'__name__':'__main__','__file__':'main.py'})
    elif req.get('plain'):
        import types
        started=time.monotonic()
        def unavailable(name):
            raise RuntimeError(f'Команда {name} требует робота. В браузере доступна консоль Python. Для запуска на контроллере нажми «Загрузить» или F6.')
        if req.get('controller')=='SPIKE':
            import api
            def command(op,*args):
                if op=='system_time': return time.monotonic()-started
                if op=='advance': return js.nap(args[0]*1000)
                return unavailable(op)
            spike=api.API(command,{})
            if 'pybricks' in req['program']['source']:
                import pybricks_sim
                pybricks_sim.install(spike,False)
        elif req.get('controller')=='EV3':
            ev3=types.ModuleType('ev3')
            def wait(ms):
                if not 0<=ms<=3600000:raise ValueError('Ожидание от 0 до 3600000 мс')
                time.sleep(ms/1000)
            ev3.Time=lambda: int((time.monotonic()-started)*1000)
            ev3.Wait=wait
            def missing(name):
                if name.startswith('_'): raise AttributeError(name)
                return unavailable('ev3.'+name)
            ev3.__getattr__=missing
            sys.modules['ev3']=ev3
        with contextlib.redirect_stdout(Stdout()),contextlib.redirect_stderr(Stdout()):
            exec(_code201,{'__name__':'__main__'})
    else:
        import runner
        # The 3D scan compiler still owns its stateful optimisations.
        _source=req['program']['source'].lstrip(chr(65279))
        def _cached_compile(src, filename, mode, *args, **kw):
            if src==_source and mode=='exec' and not args and not kw:
                return _code201.replace(co_filename=filename)
            return compile(src,filename,mode,*args,**kw)
        runner.compile=_cached_compile
        if 'robot' in req:
            import robot_worker as rw
            from timed_frames import TimedFrames
            from scan_frames import transport
            from control_scan import prepare
            queue=TimedFrames(rpc)
            req['_drain_frames']=queue.flush
            rw.call=transport(queue)
            req['_scan']=(prepare,rw.call)
            runner.run(req,send,rw.Robot(req['robot']),lambda d:rw.call('advance',d))
        else:
            runner.run(req,send)
except SystemExit as exc:
    if exc.code:send('error',text=str(exc))
except BaseException:
    send('error',text=traceback.format_exc(limit=10))
