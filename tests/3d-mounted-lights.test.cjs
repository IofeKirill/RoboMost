'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const {test} = require('node:test');
const {Physics, PROFILES, FieldSurface, blankField} =
    require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const source = fs.readFileSync(require.resolve('../resources/simulator3d/app.js'), 'utf8');
// This additional catalogue assembly is registered in the desktop frontend.
const big = JSON.parse(source.match(/var big_travel_e6_robomost = (.+);/)[1]);
PROFILES['big-travel-e6'] = {...big, geometry:big};
const sandbox = {PROFILES, structuredClone, UNO: 'UNO', hardware_default:{controllers:{E6:{motorPorts:4,sensorPorts:8}}},
    DEVICE_NAMES:{light:'light',sonar:'sonar'},updateVexMount:(_,d)=>d};
vm.runInNewContext(source.slice(source.indexOf('  function mountedLightPair('),source.indexOf('  function scenePortRows(')),sandbox);
const configure = (o,sensors)=>sandbox.nativeScenePortOptions(o,{controller:'E6',sensors},false);
const opt = profile=>({...PROFILES[profile],profile,realistic:false});
const light = (port,extra={})=>({port,type:'light',x:100,y:0,height:10,direction:'down',...extra});
const pair = [light(5),light(7)];

function lineAt(z) {
    const field = new FieldSurface({...blankField(),bounds:[-1,-1,2,2],shapes:[]},{canvas:()=>({})});
    field.canvas.width=field.canvas.height=800;
    field.scale=[400,400];
    field.pixels=new Uint8ClampedArray(800*800*4).fill(255);
    const y = Math.round((1+z)*400);
    field.pixels.fill(0, (y-4)*800*4,(y+4)*800*4);
    return field;
}
for(const profile of ['slalomRobot','travel-e6','big-travel-e6','klann-e6','robot1','robotSonar','walker','car']){
    test(profile+' maps the transferred S7/S5 pair to the correct physical lights',()=>{
        const base=opt(profile), original=JSON.stringify(base);
        const slots=Object.values(base.devices).filter(d=>d.kind==='light').sort((a,b)=>a.z-b.z);
        const o=configure(base,pair);
        assert.equal(JSON.stringify(base),original);
        assert.deepEqual(Array.from(o.sensorPorts),[7,5]);
        for(const [index,p] of [7,5].entries()) {
            for(const k of ['id','x','z','angle','height','direction']) assert.equal(o.devices[p][k],slots[index][k]);
        }
        assert.equal(JSON.stringify(configure(o,pair.slice().reverse()).devices), JSON.stringify(o.devices));
        const legacy={...o,devices:{5:{kind:'light',direction:'down',x:.1,z:0,height:.01},7:{kind:'light',direction:'down',x:.1,z:0,height:.01}}};
        const restored=sandbox.mountedLightPair(JSON.parse(JSON.stringify(legacy)));
        assert.deepEqual(Array.from(restored.sensorPorts),[7,5]);
        assert.equal(restored.devices[7].id,slots[0].id);
        assert.equal(restored.devices[5].id,slots[1].id);
        assert.equal(sandbox.mountedLightPair(restored),restored);
    });
}
for(const profile of ['slalomRobot','travel-e6','big-travel-e6']){
    test(profile+' live physics, a 20 mm stripe and the monitor agree at both headings',()=>{
        const o=configure(opt(profile),pair);
        const robot = new Physics(o);
        for(const angle of [0,Math.PI]){
            robot.setStart(0,0,angle);
            for(const black of [7,5]){
                const white = black===7?5:7;
                const z = o.devices[black].z*Math.cos(angle);
                robot.surface = lineAt(z);
                const sv = robot.read(black,'light'), wv = robot.read(white,'light');
                const panel=robot.snapshot().readings;
                console.log(profile,angle===0?0:180,'black S'+black,sv,'white S'+white,wv);
                assert.ok(sv<400 && wv>2800);
                assert.equal(panel[black].value,sv);
                assert.equal(panel[white].value,wv);
            }
        }
        robot.surface=lineAt(0);
        assert.ok(robot.read(5,'light')>2800 && robot.read(7,'light')>2800);
        robot.call('set_light_led',[7,false]);
        assert.equal(robot.read(7,'light'),0);
    });
}
test('scene positions, port swaps, single lights, other sensors and custom robots',()=>{
    const base=opt('slalomRobot');
    const custom = configure(base,[light(7,{scenePort:1,x:50,y:28}),light(5,{scenePort:2,x:60,y:-27})]);
    assert.equal(custom.devices[7].x,.05);assert.equal(custom.devices[5].z,-.027);
    assert.equal(sandbox.mountedLightPair(custom),custom);
    const swapped = configure(base,[light(5,{y:-15}),light(7,{y:15}),{type:'sonar',port:3,x:95,y:2}]);
    assert.deepEqual(Array.from(swapped.sensorPorts),[5,7]);
    assert.equal(swapped.devices[3].x,.095);
    assert.equal(swapped.devices[3].z,.002);
    assert.equal(configure(swapped,pair).devices[5].id,base.devices[1].id);
    assert.equal(configure(base,[light(7)]).devices[5],undefined);
    assert.deepEqual(Object.keys(configure(base,[]).devices),[]);
    assert.equal(configure({...base,profile:'studio'},pair).devices[7].z,0);
    assert.throws(()=>configure(base,[light(5),light(5)]));
});
