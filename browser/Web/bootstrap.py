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
            exec(compile(req['program']['source'],'main.py','exec'),{'__name__':'__main__','__file__':'main.py'})
    elif req.get('plain'):
        with contextlib.redirect_stdout(Stdout()),contextlib.redirect_stderr(Stdout()):
            exec(compile(req['program']['source'],'main.py','exec'),{'__name__':'__main__'})
    else:
        import runner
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
