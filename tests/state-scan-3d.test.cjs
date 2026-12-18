'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {test}=require('node:test');
const {spawn}=require('node:child_process');
const readline=require('node:readline');
const ROOT=path.join(__dirname,'..'),PY=process.env.ROBOMOST_TEST_PYTHON||(process.platform==='win32'?'python':'python3');
const program=fs.readFileSync(path.join(__dirname,'fixtures/slalom-state-e6.py'),'utf8');
const src=fs.readFileSync(path.join(ROOT,'resources/simulator3d/app.js'),'utf8');
require('../resources/simulator3d/vex-iq-profiles.js');
// Load the actual desktop physics, camera, clock and plan functions without the WebGL renderer.
const {PROFILES,Physics,sharePhysicsWorld,runStateScans,simulationPacer,nativeSceneClock,beginControlFrame,sceneClock}=new Function('return '+
  src.slice(0,src.indexOf('  // Translate the native EV3 simulator protocol'))+
  src.slice(src.indexOf('const roboMostVision ='),src.indexOf('// ROBOMOST VIRTUAL CAMERA MODULE END'))+
  'return {PROFILES,Physics,sharePhysicsWorld,runStateScans,simulationPacer,nativeSceneClock,beginControlFrame,sceneClock};})();')();
const config={model:'E6',count:4,left:1,right:3,wheel_ports:[1,3],reversed:[false,false],left_mount_sign:1,sensors:{'5':['light'],'6':['light'],'8':['sonar']}};
const memory={1:40,2:4,3:1,4:130,5:40,6:40,7:15,8:5};
function scene(){
  const profile='slalomRobot', base=PROFILES[profile], d=base.devices;
  const robot=new Physics({...base,profile,controller:'E6',realistic:false,sensorPorts:[5,6],devices:{5:d[1],6:d[2],8:d[3]}});
  const field=sharePhysicsWorld([robot]);
  const onLine=z=>Math.abs(z)<.025;
  robot.surface={materialAt:(x,z)=>onLine(z)?{reflectance:8,color:'#101010'}:{reflectance:88,color:'#eeeeee'},
                 rgb:(x,z)=>Array(3).fill(onLine(z)?16:238)};
  for(let z of [0,-.7,-1.4]) for(let x of [.85,1.9]) field.addObject({kind:'can',x,z});
  robot.cells={...memory};
  field.settle();
  return {robot,field};
}
async function bench({source=program,baseline=false,n=2000,physical=false,decline=false,pace=false,failAt=-1,forever=false,frames=false,model="E6"}={}){
  const old=baseline && process.env.ROBOMOST_BASE;
  if(!forever) source=source.replace('while True:',`for _tick in range(${n}):`);
  if(baseline&&!old)source+='\n# _robomost_state_'; // force normal interpreter when installed beside patched code
  const w=spawn(PY,['-B','-I',path.join(old||ROOT,'runtime/zmrobo3d/simulator/robot_worker.py')],{stdio:['pipe','pipe','inherit']});
  const lines=readline.createInterface({input:w.stdout}), send=data=>w.stdin.write(JSON.stringify(data)+'\n');
  const {robot,field}=physical?scene():{robot:{count:4}};
  const calls={},commands=[],trace=[],batches=[],labels=new Set(),logs=[],errors=[];
  let tick=0,samples=0,steps=0,started,terminated=false;
  const period=simulationPacer();
  const raw=robot.call?.bind(robot);
  robot.call=(op,a)=>{
    if(op==='motor') commands.push(a);
    if(op==='read') samples++;
    if(physical) return raw(op,a);
    if(op==='get_default') return a[1]===6 && tick>=failAt && failAt>=0?0:memory[a[1]];
    if(op==='system_time') return tick*.001;
    if(op==='read'){
      if(a[0]===8)return tick%700===37?10:230;
      if(a[0]===6&&tick%700>190&&tick%700<220)return 700;
      return 2400+(tick*a[0])%571;
    }
  };
  const advance=dt=>{
    assert.equal(dt,.001);
    assert.equal(samples,3*(tick+1));
    assert.equal(commands.length,2*(tick+1));
    assert.equal(commands.at(-2)[0],1);assert.equal(commands.at(-1)[0],3);
    if(physical){
      field.step(dt);const {x,z}=robot.chassis.position;
      trace.push([x,z,robot.yawContinuous,robot.time,robot.commands[1],robot.commands[3]]);
    }
    tick++;
  };
  send({controllerFrames:frames&&!baseline,robot:{...config,model,count:model==="E7"?8:4},program:{source,filename:'slalom-e6.py'}});
  try{
    for await(const line of lines){
      const m=JSON.parse(line);
      if(m.kind==='log')logs.push(m.text);
      if(m.kind==='error')errors.push(m.text);
      if(m.kind!=='call')continue;
      const before=performance.now(); started??=before;
      calls[m.op]=(calls[m.op]||0)+1;
      let result=null,prev=tick;
      if(m.op==='state_scan'){
        if(!decline){
          result=runStateScans(robot,m.args,advance);
          if(result){batches.push(result[0]);result[1].filter(v=>typeof v==='string').forEach(v=>labels.add(v));}
        }
      } else if(m.op==='advance'){
        const read=beginControlFrame(robot,m.args);
        advance(m.args[0]);
        if(read)result=read();
      }
      else result=robot.call(m.op,m.args);
      if(tick>prev){
        steps++;
        if(pace) {
          const delay=period((tick-prev)*.001,before,100);
          if(delay)await delay;
        }
      }
      if(forever&&tick>=n){terminated=true;break;}
      send({result});
    }
  }finally{w.kill();}
  const ms=performance.now()-started;
  if(!errors.length){
    assert.equal(tick,n);
    if(!terminated)assert.deepEqual(commands.slice(n*2),Array.from({length:model==='E7'?8:4},(_,i)=>[i+1,0]));
  }
  return {ms,tick,calls,total:Object.values(calls).reduce((a,b)=>a+b,0),batches,commands,trace,labels:[...labels],errors,logs,steps};
}
function same(base,opt){
  assert.deepEqual(base.errors,[]);
  assert.deepEqual(opt.errors,[]);
  assert.deepEqual(opt.logs,base.logs);
  assert.deepEqual(opt.commands,base.commands);
  assert.deepEqual(opt.trace,base.trace);
}
test('all five states, every motor command and every branch boundary',async()=>{
  const base=await bench({baseline:true}),opt=await bench();
  same(base,opt);
  assert.equal(base.total,18010);assert.equal(opt.total,144);
  assert.equal(opt.batches.reduce((a,b)=>a+b),1999);
  assert.deepEqual(opt.labels.sort(),['ARC','ARRIVAL','LINE','TURN_1','TURN_2']);
  console.log({states:opt.labels,before:base.total,after:opt.total});
});
test('unmodified while True, E6 slalom, live optics and sonar, 6 cans, full trace', {timeout:90000},async()=>{
  const options={n:6001,physical:true,forever:true,frames:true};
  const base=await bench({...options,baseline:true}),opt=await bench(options);
  same(base,opt);
  assert.equal(base.total,54015);assert.equal(opt.total,390);
  assert.ok(opt.labels.includes('TURN_1'));
  console.log('E6',JSON.stringify({states:opt.labels,before:base.total,after:opt.total,ms:[base.ms,opt.ms],last:opt.trace.at(-1)}));
});
test('declined plan resumes Python once, without repeating a tick',async()=>{
  const opt=await bench({n:257,decline:true});
  assert.equal(opt.calls.state_scan,1);same(await bench({n:257,baseline:true}),opt);
});
test('zero divisor keeps Python exception and stops motors on the same tick',async()=>{
  for(const failAt of [0,36]){
    const a=await bench({failAt}),b=await bench({failAt,baseline:true});
    assert.match(a.errors.join(''),/ZeroDivisionError/);assert.equal(a.tick,failAt);
    assert.deepEqual(a.commands,b.commands);assert.equal(a.tick,b.tick);
  }
});
test('a repeated sensor, a timer reset and a write to memory stay in Python',async()=>{
  for(const s of ['sensor.GetUltrasound(SONAR)','rcu.SetSysTime()','rcu.SetData(8,3)']){
    const source=program.replace('        if state == "LINE":', '        '+s+'\n        if state == "LINE":');
    const arr=[];
    const code='from state_scan import prepare;import sys;print(prepare(sys.stdin.read(),"state.py",{},None,None,4))';
    const proc=spawn(PY,['-B','-c',code],{cwd:path.join(ROOT,'runtime/zmrobo3d/simulator')});
    proc.stdin.end(source);for await(const data of proc.stdout)arr.push(data);
    assert.equal(Buffer.concat(arr).toString().trim(),'None');
  }
});
test('malformed jumps or ports cannot execute a tick',()=>{
  let n=0; const robot={count:4,call(){n++}};
  for(const [code,ports] of [[[['jump',0]],[[1,0],[3,0]]],[[['const',1,false]],[[0,0],[1,0]]],[[['clock'],['unless',0,1]],[[1,0],[3,0]]]]){
    assert.equal(runStateScans(robot,[.001,16,code,ports,[1],[false]],()=>n++),null);assert.equal(n,0);
  }
});
if(process.env.ROBOMOST_PACED)test('paced playback, 6 seconds at 1x',async()=>{
  const t=await bench({physical:true,pace:true,forever:true,n:6001});
  assert.deepEqual(t.errors,[]);console.log('paced 6001 ms',t.ms);
});
test('general frame exchange works without an AST plan across E6, M6 and E7',async()=>{
  for(const [model,l,r,sonar] of [['E6',5,6,8],['M6',1,2,3],['E7',5,6,8]]){
    const source=`import motor, sensor, rcu
def adjusted(port,cal):
    return min(100, sensor.GetLightSensor(port) / rcu.GetData(cal))
rcu.SetSysTime()
while True:
    delta = adjusted(${l},5) - adjusted(${r},6)
    d = sensor.GetUltrasound(${sonar})
    t = rcu.GetSysTime()
    v = 12 if t%47 == 0 else 31
    motor.SetMotor(1,v+delta)
    motor.SetMotor(3,round(v-delta) if d > 22 else -12)
    rcu.SetWaitForTime(.001)
`;
    const opts={frames:true,model,source,n:401};
    const normal=await bench({...opts,baseline:true}),fast=await bench(opts);
    same(normal,fast);
    assert.ok(!fast.calls.state_scan && fast.total<normal.total/3);
    console.log(model,'no scan',normal.total,fast.total);
  }
});
test('native clock stays monotonic across slow draws, burst reads, rate changes and restart',()=>{
  let t=200,elapsed=0,rate=1;
  const advance=dt=>{assert.ok(dt<=.02);elapsed+=dt;};
  let pump=nativeSceneClock(advance,()=>rate,()=>t);
  for(let i=0;i<1000;i++){t+=.2;pump();pump();}
  assert.ok(Math.abs(elapsed-.2)<1e-8);
  t+=85;pump();pump();assert.ok(Math.abs(elapsed-.285)<1e-8);
  t-=10;pump();t+=10;pump();assert.ok(Math.abs(elapsed-.285)<1e-8);
  rate=2;t+=20;pump();assert.ok(Math.abs(elapsed-.325)<1e-8);
  t+=10000;pump();pump();assert.ok(Math.abs(elapsed-.425)<1e-8);
  t+=1000;pump=nativeSceneClock(advance,()=>rate,()=>t);pump();assert.ok(Math.abs(elapsed-.425)<1e-8);
});
test('shared 3D clock respects 1 ms and 2.5 ms deadlines without counting frame overhead twice',async()=>{
  let t=0,model=0;
  const clock=sceneClock({ids:['a','b'],step:dt=>{model+=dt;t+=.08},now:()=>t,delay:async ms=>{t+=Math.ceil(ms)}});
  async function run(id,dt,count){
    for(let i=1;i<=count;i++){
      await clock.advance(id,dt);
      assert.ok(Math.abs(model-dt*i)<1e-8);
      t+=.11;
    }
    clock.finish(id);
  }
  await Promise.all([run('a',.001,1000),run('b',.0025,400)]);
  assert.ok(Math.abs(model-1)<1e-8);assert.ok(Math.abs(t-1000)<2);
});
