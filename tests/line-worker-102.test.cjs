'use strict';
const fs=require('node:fs'),vm=require('node:vm');
const assert=require('node:assert/strict');
const {test}=require('node:test');
const {spawn}=require('node:child_process');
const readline=require('node:readline');
const path=require('node:path');
const src=fs.readFileSync(require.resolve('../resources/simulator3d/app.js'),'utf8');
const runScans=vm.runInNewContext('('+src.slice(src.indexOf('function runControlScans('),src.indexOf('function sceneClock(',src.indexOf('function runControlScans(')))+')');
const program=`import motor, sensor, rcu
FRONT = 1
BACK = 2
L = 1
R = 3
left = right = 0

def readlight():
    global left, right
    left = sensor.GetLightSensor(FRONT) / 32
    right = sensor.GetLightSensor(BACK) / 32

def _diagram_main():
    global left, right, u
    for _diagram_repeat0 in range(int(10000)):
        readlight()
        u = 2 * (left - right)
        motor.SetMotor(L, 40 + u)
        motor.SetMotor(R, 40 - u)
        rcu.SetWaitForTime(1 / 1000)

_diagram_main()
`;

test('E6 diagram worker and 3D scan interpreter: 10,000 sensor pairs, 20,000 ordered commands', {timeout:30000}, async()=>{
    const worker=spawn(process.env.ROBOMOST_TEST_PYTHON || (process.platform==='win32'?'python':'python3'),
        ['-I','-B',path.join(__dirname,'../runtime/zmrobo3d/simulator/robot_worker.py')],{stdio:['pipe','pipe','inherit']});
    const states=readline.createInterface({input:worker.stdout});
    const send=data=>worker.stdin.write(JSON.stringify(data)+'\n');
    const config={model:'E6',count:4,left:1,right:3,wheel_ports:[1,3],reversed:[false,false],left_mount_sign:1,sensors:{'1':['light'],'2':['light']}};
    let n=0,calls=0,commands=0,reads=0;
    const stopped=[];
    const light=port=>370+n*port%189;
    const robot={call(op,args){
        if(op==='read'){
            assert.equal(args[0],reads%2+1);
            reads++;
            return light(args[0]);
        }
        if(op==='motor'){
            if(n===10000){stopped.push(args);return null;}
            assert.equal(args[0],commands%2===0?1:3);
            assert.equal(args[1],40+(commands%2===0?1:-1)*2*(light(1)-light(2))/32);
            commands++;
        }
        return null;
    }};
    const advance=dt=>{assert.equal(dt,.001);assert.equal(reads,2*n+2);assert.equal(commands,2*n+2);n++};
    send({robot:config,program:{source:program,filename:'diagram.py'}});
    try{
        for await(const line of states){
            const m=JSON.parse(line);
            if(m.kind==='error')assert.fail(m.text);
            if(m.kind!=='call')continue;
            calls++;
            let result=null;
            if(m.op==='control_scan') result=runScans(robot,m.args,advance);
            else if(m.op==='advance')advance(m.args[0]);
            else result=robot.call(m.op,m.args);
            send({result});
        }
    }finally{worker.kill()}
    assert.equal(n,10000);
    assert.deepEqual(stopped,[[1,0],[2,0],[3,0],[4,0]]);
    assert.ok(calls<650);
    assert.equal(commands,20000);
    assert.equal(reads,20000);
});
