'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {Physics,PROFILES,unoPins,sharePhysicsWorld}=require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const {electronics}=require('../runtime/zmrobo3d/simulator3d/arduino-uno.cjs');
const def=PROFILES['arduino-uno'];
const robot=()=>new Physics({...def,profile:'arduino-uno'});
const run=(r,steps=240)=>{for(let i=0;i<steps;i++)r.step(1/240);};

test('Uno pin selection rejects PWM on non-PWM pins and duplicate wiring',()=>{
    assert.throws(()=>unoPins({leftEnable:'D13'}),/Неподходящий/);
    assert.throws(()=>unoPins({line4:'A0'}),/нескольким/);
    assert.equal(unoPins({line4:'A5',lift:''}).line4,'A5');
    assert.equal(unoPins({line4:'A5',lift:''}).lift,'');
});

test('L298N PWM, servo pulse width and reassignable analog and digital sensor inputs',()=>{
    const io=electronics(unoPins({leftEnable:'D3',line4:'D13'}));
    io.setSensors({distance:.3,line:[30,40,45,55,85]});
    assert.equal(io.inputs().A0,1.5);
    assert.equal(io.inputs().D13,5);
    io.observe({D3:5,D2:5,D9:5,D11:5},0);
    io.observe({D3:5,D2:5,D9:5},160);
    io.observe({D3:5,D2:5,D9:5},3616);
    assert.equal(io.inputs().D12,5);
    io.observe({D3:5,D2:5},16000);
    io.observe({D3:0,D2:5},17000);
    io.observe({},34000);
    assert.equal(io.inputs().D12,0);
    const frame=io.frame();
    assert.equal(frame.cycles,34000);
    assert(Math.abs(frame.motors[0]-28.5)<1e-6);
    assert(Math.abs(frame.servos[0]-.24569)<.001);
});

test('Uno telemetry and AVR expose the same five line channels',()=>{
    const r=robot();
    const {line,distance}=r.arduinoSensors();
    assert.equal(line.length,5);
    assert.deepEqual(r.snapshot().readings[2].value,line);
    assert.equal(r.snapshot().readings[1].value/100,distance);
    assert.throws(()=>r.linePosition(2,5),/1–5/);
});

test('Uno differential drive stays level with the caster and can coexist with LEGO',()=>{
    const r=robot();
    assert(r.snapshot().tilt<.5);
    const other=new Physics({...PROFILES['ev3-universal'],profile:'ev3-universal'});
    other.setStart(1,1,0);
    sharePhysicsWorld([r,other]);
    r.motor(1,40);r.motor(3,40);run(r);
    assert(r.chassis.position.x>.20);
    assert(r.snapshot().tilt<2);
});

test('Geared jaws contact and lift a 66 mm can',()=>{
    const r=robot(),can=r.addObject({kind:'can',x:.19,z:0,radius:.033,height:.12,mass:.045});
    r.servoTargets[2]=.18;r.servoTargets[4]=0;run(r);
    assert(can.position.y<.065);
    r.servoTargets[4]=.27;run(r);
    const [lift,right,left]=r.snapshot().articulation.joints;
    assert(Math.abs(lift.angle-.27)<.01);
    assert(Math.abs(right.angle+left.angle)<.001);
    assert(can.position.y>.082);
});
