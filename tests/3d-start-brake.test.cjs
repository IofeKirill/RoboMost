'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const {test}=require('node:test');
const media='../runtime/zmrobo3d/simulator3d/media/physics.cjs';
const {Physics,PROFILES,sharePhysicsWorld}=require(media);
function create(profile) {
  const r=new Physics({...PROFILES[profile],profile,realistic:false});
  r.setStart(0,0,0);
  return {r,w:sharePhysicsWorld([r])};
}
test('An embedded chassis stays in place until the start is moved',()=>{
  const {r,w}=create('robot1');
  const from=r.chassis.position.clone();
  w.addObject({kind:'cube',x:.015,z:.012,size:[.16,.19,.16],mass:0});
  w.settle({validateStart:true});
  assert.equal(w.startConflict,true);
  w.step(.5);
  assert.equal(w.time,0);
  assert(r.chassis.position.distanceTo(from)<1e-8);
  r.setStart(-.8,0,0);
  w.settle({validateStart:true});
  assert.equal(w.startConflict,false);
  w.step(.1);assert(Math.abs(w.time-.1)<1e-9);
});
test('Central drive supports align with the nominal wheel plane in all catalogues',()=>{
  const central=PROFILES.mazeCentral;
  const desc=central.geometry;
  const file=JSON.parse(fs.readFileSync(require.resolve('../resources/simulator3d/maze-central/robot.json'),'utf8'));
  const api=JSON.parse(fs.readFileSync(require.resolve('../runtime/zmrobo3d/simulator/catalog/assembly-profiles/maze-central.json'),'utf8'));
  const supports=desc.supports.map(x=>x.center[1]);
  assert.equal(supports.length,2);
  assert.deepEqual(file.supports.map(x=>x.center[1]),supports);
  const find=v=>v && typeof v==='object' ? v.supports||Object.values(v).map(find).find(Boolean) : undefined;
  assert.deepEqual(find(api).map(x=>x.center[1]),supports);
  for(const ball of desc.supports)assert(Math.abs(ball.center[1]-ball.radius+central.wheelDiameter/2000)<1e-6);
});
for(const heading of [0,Math.PI/2,Math.PI,-Math.PI/2]){
 test('Central drive tracks straight and brakes at '+heading,()=>{
   const {r,w}=create('mazeCentral');
   r.setStart(0,0,heading);w.settle({validateStart:true});
   const from=r.chassis.position.clone(), yaw=r.yawContinuous;
   const [l,h]=r.options.ports;
   r.motor(l,-42);r.motor(h,42);w.step(.5);
   const p=r.chassis.position.vsub(from);
   assert(p.x*Math.cos(heading)+p.z*Math.sin(heading)>.1);
   assert(Math.abs(r.yawContinuous-yaw)<2);
   r.motor(h,-42);w.step(.5);
   assert(Math.abs(r.yawContinuous-yaw)>15);
   w.stop();w.step(.5);
   const a=r.chassis.position.clone(),b=r.yawContinuous;
   w.step(1);
   assert(a.distanceTo(r.chassis.position)<.002);
   assert(Math.abs(r.yawContinuous-b)<1);
 });
}
