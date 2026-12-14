'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const {test} = require('node:test');
const {PROFILES} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const source = fs.readFileSync(require.resolve('../resources/simulator3d/app.js'), 'utf8');
const sandbox = {PROFILES, structuredClone, UNO:'UNO', hardware_default:{controllers:{
    E6:{motorPorts:4,sensorPorts:8}, EV3:{motorPorts:4,sensorPorts:4}}},
    DEVICE_NAMES:{sonar:'sonar'},updateVexMount:(_,d)=>d};
vm.runInNewContext(source.slice(source.indexOf('  function mountedLightPair('), source.indexOf('  function scenePortRows(')), sandbox);
const sensor = (port,extra={})=>({port,type:'ultrasonic',x:100,y:0,angle:0,height:50,direction:'forward',...extra});
const configure = (o,sensors)=>sandbox.nativeScenePortOptions(o,{controller:o.controller,sensors},false);
const opt = profile=>({...PROFILES[profile],profile,realistic:false});
const ids = o=>Object.values(o.devices).map(d=>d.id);
for (const profile of ['mazeSonars','ev3-maze-education','ev3-maze-big-travel','ev3-maze-cart','ev3-rally','car']) {
    test(profile+' keeps both physical sonars when a program changes port numbers',()=>{
        const base=opt(profile), original=JSON.stringify(base);
        const physical=Object.values(base.devices).filter(d=>d.kind==='sonar');
        const pair=[sensor(1,{mode:'cm',settings:{unit:'cm'}}),sensor(2)];
        const o=configure(base,pair.slice().reverse());
        for (const [i,p] of [1,2].entries()) {
            for(const k of ['id','x','z','angle','height','direction','axis'])
                assert.deepEqual(o.devices[p][k],physical[i][k]);
        }
        assert.equal(o.devices[1].mode,'cm');
        assert.equal(o.devices[1].settings.unit,'cm');
        const keys=physical.map(d=>d.id);
        assert.deepEqual(ids(configure(o,pair)),keys);
        assert.deepEqual(ids(configure(base,[sensor(1,{x:150,y:-157.5}),sensor(2,{x:150,y:-112.5})])),keys);
        const old=JSON.parse(JSON.stringify(o));
        for(const d of Object.values(old.devices)) Object.assign(d,{x:.1,z:0,angle:0,direction:'forward'});
        delete old.devices[1].id;
        old.devices[2].id=keys[0];
        const fixed=sandbox.mountedSensorPairs(old);
        assert.deepEqual(ids(fixed),keys);
        assert.equal(sandbox.mountedSensorPairs(fixed),fixed);
        assert.equal(JSON.stringify(base),original);
    });
}
test('scene port swap, custom alignment, imported robots and a disconnected sonar',()=>{
    const base=opt('mazeSonars'), simple=[sensor(1),sensor(2)];
    const swap=configure(base,[sensor(1,{scenePort:4}),sensor(2,{scenePort:2})]);
    assert.deepEqual(ids(swap),[36,33]);
    assert.deepEqual(ids(configure(swap,simple)),[36,33]);
    const reverse=configure(base,[sensor(1,{scenePort:4,x:56,y:56,angle:90}),sensor(2,{scenePort:2,x:83,y:-40})]);
    assert.deepEqual(ids(reverse),[36,33]);
    assert.equal(reverse.devices[1].angle,90);
    const custom=configure(base,[sensor(1,{scenePort:2,x:50,y:-40}),sensor(2,{scenePort:4,x:80,y:40})]);
    assert.equal(custom.devices[1].x,.05);
    assert.equal(custom.devices[2].z,.04);
    assert.equal(sandbox.mountedSensorPairs(custom),custom);
    assert.deepEqual(Object.keys(configure(base,[sensor(3)]).devices),['3']);
    assert.equal(configure({...base,robotLibraryId:'user'},simple).devices[1].x,.1);
    assert.throws(()=>configure(base,[sensor(1),sensor(1)]));
});
