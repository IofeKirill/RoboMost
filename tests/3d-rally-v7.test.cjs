'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const {fieldFrom2D,validateField,PhysicsField}=require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const generate=require('../tools/rally/course');
const flat=require('../resources/fields/rally-v7.cjs');
const presets=require('../resources/simulator3d/all-presets.json').filter(p=>p.family==='rally');
test('the offline browser and the physics worker use the same generator',()=>{
    assert.equal(presets.length,4);
    const src=fs.readFileSync(require.resolve('../tools/rally/course'),'utf8').split('if(typeof module')[0];
    for(const file of ['../resources/simulator3d/app.js','../runtime/zmrobo3d/simulator3d/media/physics.cjs','../resources/fields/rally-v7.cjs'])
        assert.ok(fs.readFileSync(require.resolve(file),'utf8').includes(src));
});
for(const p of presets) test(p.id+' – load, save, reset, drive in both directions',()=>{
    assert.equal(p.rallySource,7);
    const plain=fieldFrom2D(p);
    assert.equal(plain.rallyGeometryVersion,7);
    for(const direction of ['cw','ccw']){
        const opts={direction,stage:'final',obstacles:'all'};
        const data=fieldFrom2D({...p,rallyV7:opts,seed:2012813});
        const r=data.rally;
        assert.equal(r.sign,direction==='cw'?1:-1);
        assert.equal(data.starts.length,6);
        for(let i=0;i<6;i++) {
            const [x,z,h]=data.starts[i];
            assert.ok(Math.abs(x+r.sign*i*.5)<1e-8 && Math.sign(z)===(i%2?1:-1)*r.sign);
            assert.equal(Math.cos(h),r.sign);
        }
        assert.deepEqual(new Set(r.features.map(f=>f.kind)),new Set(['tunnel','bridge','stones','bump','brick']));
        for(const f of r.features){
            if(f.kind==='tunnel')assert.ok(f.gap>=.21 && f.gap<=.3);
            if(f.kind==='stones')assert.ok(f.width<=r.width/2 && f.length===.3);
            if(f.kind==='bridge')assert.ok(Math.atan(f.deck/f.rampLen)<20*Math.PI/180);
        }
        assert.equal(data.objects.filter(o=>o.brick).length,2);
        const scene=new PhysicsField();
        for(const o of data.objects)scene.addObject(o);
        scene.step(.005);
        assert.equal(scene.obstacles.length,data.objects.length);
        const reloaded=validateField(JSON.parse(JSON.stringify(data)));
        assert.deepEqual(JSON.parse(JSON.stringify(data)),JSON.parse(JSON.stringify(reloaded)));
        assert.deepEqual(data,fieldFrom2D({...p,rallyV7:opts,seed:2012813}));
    }
    const empty=generate(p.id,81,{obstacles:'none'});
    assert.equal(empty.objects.filter(o=>!o.rail).length,0);
    assert.equal(empty.starts.length,1);
    const dirs=new Set(),variants=new Set();
    for(let i=1;i<=Number(process.env.RALLY_SEEDS||24);i++){
        const d=generate(p.id,i,{obstacles:['none','random','all'][i%3]});
        const r=d.rally;
        assert.deepEqual(r.centerline[0],r.centerline.at(-1));
        assert.ok(r.width>=1 && r.width<=2 && r.line>=.01 && r.line<=.05);
        assert.ok(d.objects.every(o=>!o.rail||o.size[1]>=.15));
        assert.ok(d.objects.every(o=>!o.bump || o.size[1]>=.02 && o.size[1]<=.03 && o.size[0]>=.095 && o.size[0]<=.105));
        dirs.add(r.sign);variants.add(JSON.stringify(r.centerline));
    }
    assert.equal(dirs.size,2);
    assert.equal(variants.size,Number(process.env.RALLY_SEEDS||24));
    for(let i=1;i<=10;i++){
        const fixture=require('../resources/fields/'+p.id+(i===1?'':'-'+i)+'.json');
        const project=flat(p.id,i);
        assert.equal(fixture.courseRules.rallyVersion,7);
        assert.ok(!fixture.courseRules.stop && fixture.courseRules.route.length>5);
        assert.equal(fixture.courseRules.route.length,project.courseRules.route.length);
        assert.ok(Math.abs(project.startPosition[0]-fixture.robots[0].x)<1e-6);
        for(const point of project.courseRules.centerline){
            assert.ok(point[0]>0 && point[1]>0 && point[0]*10<project.width && point[1]*10<project.height);
        }
    }
});
test('a qualifying draw preserves geometry, final and manual grid stay fixed',()=>{
    for(const stage of ['qualifying','final']) {
        const d=generate('rallyEight',97,{stage,obstacles:'all'});
        const before=JSON.stringify(d.objects),sign=d.rally.sign;
        generate.attempt(d,sign===1?.9:.2);
        assert.equal(d.rally.sign,stage==='final'?sign:-sign);
        assert.equal(JSON.stringify(d.objects),before);
        const heading=d.start[2];
        d.manualStarts=[true];
        generate.attempt(d,d.rally.sign===1?.9:.2);
        assert.equal(d.start[2],heading);
    }
});
