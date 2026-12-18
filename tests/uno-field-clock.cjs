'use strict';
// Run with a compiled ATmega328P D3 PWM sketch (.elf + .hex) and the simulator helper.
const path=require('node:path');
const {spawn}=require('node:child_process'),readline=require('node:readline'),assert=require('node:assert/strict');
const {electronics,framePacer}=require('../runtime/zmrobo3d/simulator3d/arduino-uno.cjs');
const {unoPins}=require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
async function bench(old,frames){
 const sim=spawn(path.resolve(process.argv[2]),['--elf',path.resolve(process.argv[3]),'--board','uno']);
 const io=electronics(unoPins({leftEnable:'D3'})),clock=framePacer(),ticks=[],pwm=[];
 let cycles=0,n=0,requests=0,t;
 const send=m=>sim.stdin.write(JSON.stringify(m)+'\n');
 const quantum=()=>old?256:io.nextInputCycles();
 const step=()=>send({op:'step',cycles:128000,inputs:io.inputs(),reactive:true,robotField:!old,ioQuantumCycles:quantum(),allowPartial:true});
 try {
  for await (const line of readline.createInterface({input:sim.stdout})){
    const msg=JSON.parse(line);
    if(msg.event==='ready'){t=performance.now();clock.reset();step();}
    if(msg.event==='error')assert.fail(msg.message);
    if(msg.event==='io'){
        requests++;
        cycles=msg.request.cycle;io.observe(msg.request.outputs,cycles);
        send({op:'io-reply',requestId:msg.requestId,inputs:io.inputs(),ioQuantumCycles:quantum()});
    }
    if(msg.event!=='step')continue;
    cycles+=msg.cycles;io.observe(msg.outputs,cycles);
    const frame=io.frame();ticks.push(frame.cycles);pwm.push(frame.motors[0]);n++;
    assert.equal(frame.cycles,msg.totalCycles);
    clock.complete(frame.cycles);
    if(!old && clock.delay()>0)await new Promise(r=>setTimeout(r,Math.ceil(clock.delay())));
    if(n===frames) break;
    step();
  }
 }finally{sim.kill();}
 assert.equal(n,frames);
 const ms=performance.now()-t;
 console.log(old?'original (unpaced)':'new (paced)',{frames:n,requests,ms,modelMS:cycles/16000,pwm:[pwm[18],pwm[53]]});
 return {ticks,pwm};
}
(async()=>{
  const base=await bench(true,375),opt=await bench(false,375);
  assert.ok(Math.abs(opt.pwm[18]-25)<4 && Math.abs(opt.pwm[53]-75)<4);
  const diff=opt.pwm.map((v,i)=>Math.abs(v-base.pwm[i]));
  console.log('max PWM error', Math.max(...diff), 'mean',diff.reduce((a,b)=>a+b)/diff.length, 'outliers', diff.map((v,i)=>[i,v,base.pwm[i],opt.pwm[i],base.ticks[i],opt.ticks[i]]).filter(x=>x[1]>.15).slice(0,5));
  for(let i=1;i<375;i++)assert.ok(Math.abs(base.pwm[i]-opt.pwm[i])<.15);
})().catch(err=>{console.error(err.message);process.exitCode=1;});
