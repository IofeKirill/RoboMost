'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path');
const src=fs.readFileSync(path.join(__dirname,'../resources/simulator3d/app.js'),'utf8');
const start=src.indexOf('function simulationPacer(');
const end=src.indexOf('// An optional frame travels',start);
assert(start>0 && end>start);
const {steppedSceneClock,playTimedFrames,simulationPacer,nativeSceneClock}=
  Function(src.slice(start,end)+';return {steppedSceneClock,playTimedFrames,simulationPacer,nativeSceneClock};')();
test('same simulated time at all speeds despite per-message delay',async()=>{
  for(const speed of [.25,1,2,4]){
    let t=0, sim=0;
    const now=()=>t;
    const pacing=simulationPacer(now,x=>{t+=x;});
    const clock=steppedSceneClock(d=>{sim+=d;},()=>speed,pacing,()=>true,now);
    clock.tick('time');
    for(let i=0;i<10;i++){
      t+=2;clock.tick('motor_speed_percent:B');t+=3;clock.tick('motor_speed_percent:C');
      await clock.wait(50);
    }
    clock.tick('time');
    assert.ok(Math.abs(sim-.5)<1e-10);
    assert.ok(Math.abs(t-5-500/speed)<1e-7);
  }
});
test('timer polling, pure yield, long computation and legacy parallel clock',async()=>{
  let t=0, sum=0;
  const now=()=>t, step=dt=>{sum+=dt;};
  const clock=steppedSceneClock(step,()=>1,simulationPacer(now,x=>{t+=x;}),()=>true,now);
  clock.tick('time');t+=5;clock.tick('time');assert.equal(sum,.005);
  t+=10;await clock.wait(0);t+=10;await clock.wait(0);
  assert.equal(sum,.025);
  t+=80;clock.tick();const before=t;await clock.wait(20);
  assert.equal(t-before,20);
  const legacy=nativeSceneClock(step,()=>1,now);
  t+=60;legacy();legacy();assert.ok(Math.abs(sum-.185)<1e-9);
});
test('cancel a long wait during a draw, reject invalid and overlapping waits',async()=>{
  let sim=0, alive=true, clock;
  clock=steppedSceneClock(dt=>{sim+=dt;},()=>1,async()=>{
    clock.tick('time');await assert.rejects(clock.wait(1));alive=false;
  },()=>alive);
  for(const ms of [-1,.0001,NaN,Infinity,65])await assert.rejects(clock.wait(ms));
  await clock.wait(64);
  assert.equal(sim,.02);
});
test('all 16 physics steps run in order, even when delivered together',()=>{
  let speed=0, record=[];
  const robot={count:8,call(op,[port,v]){assert.equal(op,'motor');assert.equal(port,8);speed=v;}};
  const frames=Array.from({length:16},(_,i)=>[.001,[[8,i-8]]]);
  playTimedFrames(robot,[.016,[],[],frames],dt=>{record.push([dt,speed]);});
  assert.deepEqual(record,frames.map(([dt,[[,v]]])=>[dt,v]));
});
test('invalid tail aborts a batch before the first change',()=>{
  let changes=0;
  const apply=()=>changes++;
  const robot={count:4,call:apply};
  for(const bad of [[.001,[[5,1]]],[.001,[[0,10]]],[.002,[]],[.001,[[1,Infinity]]],[NaN,[]]]){
    assert.throws(()=>playTimedFrames(robot,[.002,[],[],[[.001,[[1,1]]],bad]],apply));
  }
  for(const bad of [[.001,['read'],[],[[.001,[]]]],[.017,[],[],Array(17).fill([.001,[]])]]){
    assert.throws(()=>playTimedFrames(robot,bad,apply));
  }
  assert.equal(changes,0);
});
test('a concurrent timer poll cannot move past the next sleeper',async()=>{
  let t=0,sum=0;
  const now=()=>t, clock=steppedSceneClock(dt=>sum+=dt,()=>1,simulationPacer(now,x=>{t+=x;}),()=>true,now);
  clock.tick('time:'); t+=55;
  assert.equal(clock.poll(3),3);assert.equal(sum,.003);
  t+=2;assert.equal(clock.poll(8),2);assert.equal(sum,.005);
  t+=.2;assert.equal(clock.poll(8),0);
  assert.throws(()=>clock.poll(9));
  await clock.wait(10);assert.ok(Math.abs(sum-.015)<1e-10);
  clock.tick('time:');t+=70;clock.tick('time:');assert.ok(Math.abs(sum-.023)<1e-10);
});
test('a slow draw between explicit motor commands is never charged as a wait',async()=>{
  let t=0,sum=0;
  const now=()=>t, clock=steppedSceneClock(dt=>sum+=dt,()=>1,simulationPacer(now,x=>{t+=x;}),()=>true,now);
  for(let i=0;i<10;i++){
    clock.tick('motor_speed_percent:B');
    await clock.wait(50);
    t+=87;
    clock.tick();
    t+=60;
  }
  clock.tick('time:');
  assert.ok(Math.abs(sum-.5)<1e-10);
  t+=2;clock.tick('time:');assert.ok(Math.abs(sum-.502)<1e-10);
});
