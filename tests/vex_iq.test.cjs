'use strict';
const assert = require('node:assert/strict');
const {test} = require('node:test');
const fs = require('node:fs');
const path = require('node:path');
const root = path.join(__dirname, '..');
const vex = require('../resources/blocks/vex-code.js');
const diagram = require('../resources/blocks/ev3-diagram-generator.js');
const {Physics, PROFILES, validateMechanics} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');

const literal = value => ({type:'literal',value});
const command = (suffix, values) => ({type:'command',id:'vex.'+suffix,args:values.map(literal)});

test('VEX IQ language matrix and native motor declarations', () => {
    for (const controller of ['IQ1','IQ2']) {
        const ast = {controller,version:1,variables:[],functions:[],body:[
            command('motor.spin',[1,'forward',35]),
            command('motor.spin',[6,'forward',35]),
            command('wait',[1000]),
            command('drive.stop',['brake'])
        ]};
        const cpp=vex.generate(ast);
        assert.deepEqual(cpp.errors,[]);
        assert.match(cpp.code,/motor rm_motor_1\(PORT1, false\);/);
        assert.match(cpp.code,/motor rm_motor_6\(PORT6, true\);/);
        const selected=vex.generate(ast,{codeLanguage:'python'});
        assert.deepEqual(selected.errors,[]);
        assert.equal(selected.code.startsWith('from vex import *'),controller==='IQ2');
        for (const id of ['vex.inertial.heading','vex.aivision.snapshot','vex.controller.buttonL3'])
            assert.equal(vex.catalogue(controller,'cpp').some(c=>c.id===id),controller==='IQ2');
        for (const id of ['vex.pneumatic.pumpOn','vex.color.brightness','vex.vision.snapshot','vex.touchled.pressing',
                          'vex.motorGroup.stop','vex.sonar.distance','vex.distance.distance'])
            assert.ok(vex.catalogue(controller,'cpp').some(c=>c.id===id),id);
    }
    const writer=vex.makeWriter('IQ2','python');
    writer.command('vex.motor.spin',[literal(1)],e=>writer.literal(e.value));
    assert.throws(()=>writer.command('vex.optical.hue',[literal(1)],e=>writer.literal(e.value)),/два разных устройства/);
});

test('Four-wheel and motor group declarations use distinct, configured Smart Ports', () => {
    const robot={vexLeftPorts:[1,2],vexRightPorts:[6,7],vexMotorGroups:{1:[4,10]}};
    for (const language of ['cpp','python']) {
        const writer=vex.makeWriter('IQ2',language,robot);
        writer.command('vex.drive.distance',[],e=>writer.literal(e.value));
        writer.command('vex.motorGroup.spin',[],e=>writer.literal(e.value));
        writer.command('vex.inertial.acceleration',[],e=>writer.literal(e.value));
        assert.match(writer.header(),/rm_drive_right.+rm_motor_6, rm_motor_7/);
        assert.match(writer.header(),/rm_motor_group_1.+rm_motor_4, rm_motor_10/);
        assert.match(writer.header(),/rm_inertial/);
    }
    const rows=vex.smartPorts({motorTypes:{L:'large'},sensors:[{port:1,type:'touch',vexDevice:'touchled'}]});
    assert.equal(rows.length,12);
    assert.equal(rows[0].device.id,'touchled');
    assert.equal(rows[11].device.id,'motor');
});

test('A flowchart returns along a While edge and emits the chosen language', () => {
    const node=(id,kind,fields={})=>({id,kind,fields});
    const edge=(from,to,output='next')=>({id:from+output,from,to,output});
    const project={format:'robomost-diagram',version:1,controller:'IQ2',platform:'vex',language:'cpp',
        main:{nodes:[node('start','start'),node('init','text',{text:'n = 0'}),
            node('header','while',{condition:'n < 3'}),node('wait','command',{commandId:'vex.wait',args:['10']}),
            node('inc','text',{text:'n += 1'}),node('end','end')],
        edges:[edge('start','init'),edge('init','header'),edge('header','wait','body'),edge('header','end','exit'),
            edge('wait','inc'),edge('inc','header')]},functions:[],tasks:[]};
    for (const codeLanguage of ['cpp','python']) {
        const result=diagram.generate({...project,codeLanguage});
        assert.deepEqual(result.errors,[]);
        assert.match(result.code,/n < 3/);
        assert.match(result.code,codeLanguage==='cpp'?/wait\(10, msec\)/:/wait\(10, MSEC\)/);
        assert.ok(result.sourceMap.some(m=>m.nodeId==='wait'));
    }
});

test('3D VEX IQ assets match the ports and move the physical arm and jaws', () => {
    for (const key of ['vex-sprint','vex-sprint-iq1','vex-grip','vex-lift']) {
        const profile=PROFILES[key];
        assert.ok(!profile.legacy);
        assert.ok(fs.existsSync(path.join(root,'resources/simulator3d/robot-previews',key+'.png')));
        validateMechanics(profile.geometry);
        const glb=fs.readFileSync(path.join(root,'resources/simulator3d',profile.asset));
        const payload=JSON.parse(glb.toString('utf8',20,20+glb.readUInt32LE(12)));
        const find = name => payload.nodes.find(node => node.name === name);
        const mount = find('vex-cad-mount');
        const iq1 = profile.controller === 'IQ1';
        const parts = mount.children.map(index => {
            const node=payload.nodes[index];
            return node.extras?.cadPart ?? node.name;
        }).sort();
        const fixture = [...Array(6).fill('228-2500-060'), ...Array(2).fill('228-2500-134')];
        if (iq1) fixture.push('228-2500-023', ...Array(4).fill('228-2500-062'));
        assert.deepEqual(parts, fixture.sort());
        const angles = mount.children.map(index => payload.nodes[index])
            .filter(part => part.extras?.cadPart === '228-2500-134');
        assert.deepEqual(angles.map(part => part.extras.port).sort(), [2, 3]);
        for (const part of angles) {
            assert.equal(part.extras.matedTo, '228-2500-023');
            assert.ok(part.extras.pinDepthMm > 6);
            assert.deepEqual(part.matrix.slice(8, 11), [-1, 0, 0], 'snap pins point back into the beam');
        }
        if (iq1) assert.ok(profile.devices[5].height > .065 && profile.devices[5].x < .1);
        const front = payload.nodes.find(node => node.extras?.cadPart === '228-2500-023' && node.name.endsWith('2x8 Beam'));
        assert.ok(front && payload.meshes[front.mesh].primitives
            .some(part => payload.accessors[part.attributes.POSITION].count > 1656));
        for (const [port, device] of Object.entries(profile.devices)) {
            const node = find(`vex-cad-sensor-${port}`);
            assert.equal(node.extras.part, port === '5' ? (iq1 ? '228-3011' : '228-7106') : (iq1 ? '228-3012' : '228-7082'));
            assert.equal(node.extras.vexDevice, device.vexDevice);
            assert.equal(String(node.extras.vexPort), port);
            const origin = [device.x, device.height - profile.wheelDiameter / 2000, device.z];
            assert.ok(node.translation.every((value, i) => Math.abs(value - origin[i]) < 1e-7));
        }
        for (const name of [...profile.wheelNames,...profile.supports.map(s=>s.node)])
            assert.ok(payload.nodes.some(item=>item.name===name));
        const robot = new Physics(profile);
        assert.equal(robot.count,12);
        assert.equal(robot.wheels.length,2);
        assert.equal(robot.supports.length,2);
        robot.call('vex_motor',[1,35]);
        robot.call('vex_motor',[6,35]);
        robot.step(.25);
        assert.ok(Math.abs(robot.call('vex_encoder',[1]))>5);
        if (key==='vex-sprint' || key==='vex-sprint-iq1') continue;
        robot.call('vex_motor',[4,40]);
        if (key==='vex-lift') robot.call('vex_motor_for',[10,55,120,true]);
        robot.step(.3);
        const joints=Object.fromEntries(robot.articulation.snapshot().joints.map(joint=>[joint.id,joint.angle]));
        assert.ok(joints['left-jaw']>.2&&joints['right-jaw']>.2);
        if(key==='vex-lift') assert.ok(joints.lift>.12 && joints.lift<=1.05);
    }
});

test('A 3D VEX motor can run with both wheel roles unassigned', () => {
    const robot = new Physics({...PROFILES['vex-sprint'], ports:[0,0], nativeMotorTypes:{B:'large', F:'none'}});
    assert.equal(robot.call('vex_motor_installed', [2]), true);
    assert.equal(robot.call('vex_motor_installed', [6]), false);
    robot.call('vex_motor', [2,40]);
    robot.step(.25);
    assert.ok(robot.call('vex_encoder', [2]) > 50);
    assert.deepEqual(robot.snapshot().encoders, [0,0]);
    assert.deepEqual(robot.snapshot().power, [0,0]);
});

test('A remapped VEX IQ grip uses one Smart Port for both jaws', () => {
    const robot = new Physics({...PROFILES['vex-lift'], jointPorts:{'left-jaw':11, 'right-jaw':4, lift:12}});
    assert.equal(robot.call('vex_motor_installed', [11]), true);
    assert.equal(robot.call('vex_motor_installed', [4]), false);
    robot.call('vex_motor', [11,40]);
    robot.call('vex_motor_for', [12,55,120,true]);
    robot.step(.3);
    const joints = Object.fromEntries(robot.articulation.snapshot().joints.map(joint => [joint.id, joint.angle]));
    assert.ok(joints['left-jaw'] > .2 && joints['right-jaw'] > .2 && joints.lift > .12);
});

test('Athlete lifts a box between its jaws and releases it on command', () => {
    const robot = new Physics(PROFILES['vex-lift']);
    robot.step(.25);
    const jaw = id => {
        const body = robot.articulation.bodies.get(id);
        const pad = PROFILES['vex-lift'].geometry.articulation.bodies.find(part => part.id === id).shapes.find(shape => shape.friction);
        return body.pointToWorldFrame(new body.position.constructor(...pad.position));
    };
    const gripCenter = () => jaw('left-jaw').vadd(jaw('right-jaw')).scale(.5);
    const center = gripCenter();
    // The pads sweep forward as the jaws close around the box.
    center.x += .020;
    robot.addBox(center.x, center.z, {mass:0, size:[.041,.025,.06], y:center.y-.035});
    const cargo = robot.addBox(center.x, center.z, {mass:.025, size:[.036,.045,.045], y:center.y});
    robot.call('vex_motor', [4,40]);
    robot.step(.4);
    robot.call('vex_motor_for', [10,55,120,true]);
    robot.step(.55);
    assert.ok(cargo.position.y > center.y + .10);
    assert.ok(cargo.position.distanceTo(gripCenter()) < .025);
    robot.call('vex_motor', [4,-40]);
    robot.step(.4);
    assert.ok(cargo.position.y < .10);
});

function webSimulator() {
    const bundle = fs.readFileSync(path.join(root, 'resources/simulator3d/app.js'), 'utf8');
    const browserStart = bundle.indexOf('  var $ = (id) => document.getElementById(id);');
    assert.ok(browserStart > 0);
    const load = new Function('document', 'globalThis', `return ${bundle.slice(0, browserStart)}
        return {Physics, GLTFLoader, Vector3, Triangle, prepareArticulationVisual, bindFlexibleParts, sceneAtRest, updateVexMount};
    })();`);
    const browser = Object.create(globalThis);
    browser.RoboMostVexPhysics = require('../resources/simulator3d/vex-iq-support.js');
    return load({createElement:()=>({getContext:()=>null})}, browser);
}

test('Old VEX factory placements move to the CAD mounts while custom placements are preserved', () => {
    const {updateVexMount} = webSimulator();
    const profile = PROFILES['vex-sprint'];
    const old = {
        2: {kind: 'color', vexDevice: 'optical', direction: 'down', angle: 0, x: .1, z: -.0381, height: .01, mode: 'brightness'},
        3: {kind: 'color', vexDevice: 'optical', direction: 'down', x: .1, z: .045, height: .015},
        5: {kind: 'laser', vexDevice: 'distance', direction: 'forward', x: .136, z: 0, height: .049},
    };
    const updated = updateVexMount(profile, old);
    assert.deepEqual(updated[2], {...old[2], ...profile.devices[2]});
    assert.deepEqual(updated[3], old[3]);
    assert.equal(updated[5].x, profile.devices[5].x);
    assert.equal(old[2].x, .1);
    assert.deepEqual(updateVexMount(profile, {}), {});
    const iq1 = PROFILES['vex-sprint-iq1'];
    const legacySonar = {...iq1.devices[5], x: .12024946, height: .031831};
    assert.deepEqual(updateVexMount(iq1, {5:legacySonar})[5], iq1.devices[5]);
});

test('IQ1 and IQ2 stock front sensors read a line and report millimetres', () => {
    const web = webSimulator();
    const vexProfiles = Object.values(PROFILES).filter(profile => /^IQ[12]$/.test(profile.controller));
    for (const Simulation of [Physics, web.Physics]) for (const profile of vexProfiles) {
        const robot = new Simulation(profile);
        robot.step(.25);
        assert.deepEqual(Object.keys(robot.devices), ['2', '3', '5']);
        const firstGeneration = profile.controller === 'IQ1';
        robot.surface = {
            materialAt: (_x, z) => ({reflectance: z < 0 ? 8 : 92}),
            rgb: (_x, z) => z < 0 ? [20, 20, 20] : [235, 235, 235],
        };
        for (const port of [2, 3]) {
            const sensor = robot.devices[port];
            assert.equal(sensor.vexDevice, firstGeneration ? 'color' : 'optical');
            assert.equal(sensor.direction, 'down');
            assert.ok(Math.abs(robot.devicePosition(port).y - .010) < .003);
            assert.ok(robot.call('vex_sensor_installed', [port]));
        }
        assert.equal(robot.call('vex_sensor', [2, 'brightness']), 8);
        assert.equal(robot.call('vex_sensor', [3, 'brightness']), 92);
        assert.equal(robot.call('vex_sensor', [3, 'rgb']), 0xebebeb);
        assert.equal(robot.devices[5].vexDevice, firstGeneration ? 'sonar' : 'distance');
        assert.equal(robot.devices[5].direction, 'forward');
        assert.equal(robot.call('vex_sensor', [5, 'detected']), false);
        const face = robot.devicePosition(5);
        robot.addBox(face.x + .32, face.z, {mass:0, size:[.04,.10,.10], y:face.y});
        assert.equal(robot.call('vex_sensor', [5, 'detected']), true);
        assert.ok(Math.abs(robot.call('vex_sensor', [5, 'distance']) - 300) <= 10);
    }
});

test('Athlete descends under gravity in COAST, and HOLD maintains its lift angle', () => {
    const web = webSimulator();
    const { nativeCall } = require('../resources/simulator3d/vex-iq-support.js');
    const liftAngle = robot => robot.articulation.joints.get('lift').angle;
    for (const Simulation of [Physics, web.Physics]) {
        const robot = new Simulation(PROFILES['vex-lift']);
        robot.call('vex_motor_for', [10,55,120,'hold']);
        robot.step(.8);
        assert.equal(robot.call('vex_motor_busy', [10]), false);
        const raised = liftAngle(robot);
        assert.ok(raised > .5);
        robot.step(.8);
        assert.ok(Math.abs(liftAngle(robot) - raised) < .02);

        nativeCall(robot, ['vex_motor_stop', '10', 'coast']);
        nativeCall(robot, ['stop_all']);
        assert.equal(web.sceneAtRest([robot], []), false, 'a coast command wakes a settled simulation');
        robot.step(.8);
        const lowered = liftAngle(robot);
        assert.ok(lowered < raised - .5);
        const minimum = PROFILES['vex-lift'].articulation.joints.find(joint => joint.id === 'lift').limits.min;
        assert.ok(lowered > minimum - .005);

        robot.call('vex_motor', [10,55]);
        robot.step(.45);
        assert.ok(liftAngle(robot) > lowered + .5);

        for (const [speed, limit] of [[-60, minimum], [60, 1.05]]) {
            robot.call('vex_motor', [10,speed]);
            robot.step(1.5);
            assert.ok(Math.abs(liftAngle(robot) - limit) < .005);
            robot.call('vex_motor', [10,speed]);
            robot.step(.35);
            assert.ok(Math.abs(liftAngle(robot) - limit) < .005);
            for (const id of ['lift', 'lower-pivot', 'upper-wrist', 'lower-wrist']) {
                const {parent, body, constraint} = robot.articulation.joints.get(id);
                const a = parent.pointToWorldFrame(constraint.pivotA);
                const b = body.pointToWorldFrame(constraint.pivotB);
                assert.ok(a.distanceTo(b) < .0005, id);
            }
            const carrier = robot.articulation.bodies.get('claw-carrier');
            const relative = robot.chassis.quaternion.inverse().mult(carrier.quaternion);
            assert.ok(Math.hypot(relative.x, relative.y, relative.z) < .01);
        }
    }
});

test('Athlete keeps its cable secured to both plugs and the moving upper-arm guides', async () => {
    const api = webSimulator();
    const profile = PROFILES['vex-lift'];
    const model = fs.readFileSync(path.join(root, 'resources/simulator3d', profile.asset));
    const json = JSON.parse(model.toString('utf8', 20, 20 + model.readUInt32LE(12)));
    const children = json.nodes.flatMap(node => node.children ?? []);
    assert.equal(new Set(children).size, children.length, 'the source parts have one parent each');
    const chassis = json.nodes.find(node => node.name === 'body');
    const uprights = chassis.children.filter(i => json.nodes[i].name === '228-2500-028 2x16 Beam');
    assert.equal(uprights.length, 2, 'both uprights are attached to the chassis');
    const upperArm = json.nodes.find(node => node.name === 'arm #400');
    assert.equal(upperArm.children.filter(i => json.nodes[i].name.endsWith('Cable Anchor')).length, 2);
    assert.equal(upperArm.children.filter(i => json.nodes[i].name === '228-2500-060 1x1 Connector Pin').length, 4);
    const gltf = await new api.GLTFLoader().parseAsync(new Uint8Array(model).buffer, '');
    const visual = {body:gltf.scene.getObjectByName('body')};
    api.prepareArticulationVisual(visual, profile.geometry);
    api.bindFlexibleParts(visual, profile.geometry);
    const link = id => visual.articulations.find(part => part.id === id).node;
    const carrier = link('claw-carrier');
    const arm = link('arm');
    const plug = carrier.children[0].children.find(node => node.name.startsWith('Smart_Cable_Plug'));
    assert.ok(plug, 'the motor plug follows the arm');
    assert.ok(Math.abs(link('left-jaw').position.y - link('right-jaw').position.y) < .001);
    let cable;
    const cableGroup = visual.body.getObjectByName('Smart_Cable_–_Claw');
    cableGroup.traverse(node => { if (node.userData.flexiblePart) cable = node; });
    assert.ok(cable);
    const positions = cable.geometry.attributes.position;
    const progress = cable.geometry.attributes._cable_progress;
    const vertex = i => new api.Vector3().fromBufferAttribute(positions, i).applyMatrix4(cable.matrixWorld);
    const fixtureAt = t => t === 0 ? visual.body : t === 1 ? plug : t >= .38 && t <= .69 ? arm : null;
    const attached = [];
    for (let i = 0; i < positions.count; i++) {
        const fixture = fixtureAt(progress.getX(i));
        if (fixture) attached.push({i, fixture, rest: fixture.worldToLocal(vertex(i))});
    }
    assert.ok(attached.some(({fixture}) => fixture === visual.body));
    assert.ok(attached.some(({fixture}) => fixture === plug));
    assert.ok(attached.some(({fixture}) => fixture === arm));
    const robot = new api.Physics(profile);
    for (const speed of [-60, 60, -60]) {
        robot.call('vex_motor', [10, speed]);
        for (let i = 0; i < 10; i++) {
            robot.step(.15);
            for (const {id, node} of visual.articulations) {
                const body = robot.articulation.bodies.get(id);
                node.position.copy(body.position);
                node.quaternion.copy(body.quaternion);
            }
            visual.body.position.copy(robot.chassis.position);
            visual.body.quaternion.copy(robot.chassis.quaternion);
            visual.updateFlexibleParts();
            for (const {i, fixture, rest} of attached) {
                assert.ok(vertex(i).distanceTo(fixture.localToWorld(rest.clone())) < .00001);
            }
        }
    }
    visual.disposeGraphics();
});

test('An open VEX claw passes a can with clearance and touches on the visible pad', async () => {
    const api = webSimulator();
    const profile = PROFILES['vex-lift'];
    const model = fs.readFileSync(path.join(root, 'resources/simulator3d', profile.asset));
    const gltf = await new api.GLTFLoader().parseAsync(new Uint8Array(model).buffer, '');
    const visual = {body:gltf.scene.getObjectByName('body')};
    api.prepareArticulationVisual(visual, profile.geometry);
    const robot = new api.Physics(profile);
    const can = robot.addObject({kind:'can', x:.38, z:0});
    robot.step(.25);
    const start = can.position.clone();

    let impact;
    can.addEventListener('collide', ({body, contact}) => {
        const part = visual.articulations.find(item => item.id === body.userData?.articulatedBody);
        if (impact || (!part && body !== robot.chassis)) return;
        const offset = body === contact.bi ? contact.ri : contact.rj;
        const point = body.position.vadd(offset);
        impact = {part, body, point:new api.Vector3(point.x, point.y, point.z)};
    });

    robot.call('vex_motor', [10,-30]);
    robot.step(.55);
    robot.call('vex_motor_stop', [10,'hold']);
    robot.call('vex_motor', [4,-30]);
    robot.step(.3);
    robot.call('vex_motor_stop', [4,'hold']);
    for (const port of [1,6]) robot.call('vex_motor_for', [port,20,270,'brake']);
    for (let i=0; i<680 && robot.call('vex_motor_busy', [1]); i++) robot.step(1/240);
    assert.equal(impact, undefined);
    assert.ok(can.position.distanceTo(start) < .0002);

    robot.call('vex_motor', [4,40]);
    for (let i=0; i<100 && !impact; i++) robot.step(1/240);
    assert.ok(impact?.part?.id.endsWith('-jaw'));
    const {part, body, point} = impact;
    part.node.position.set(body.position.x, body.position.y, body.position.z);
    part.node.quaternion.set(body.quaternion.x, body.quaternion.y, body.quaternion.z, body.quaternion.w);
    part.node.updateMatrixWorld(true);
    let distance = Infinity;
    const triangle = new api.Triangle(), closest = new api.Vector3();
    part.node.traverse(mesh => {
        if (!mesh.isMesh) return;
        const positions = mesh.geometry.attributes.position, indices = mesh.geometry.index;
        const read = (vector, i) => vector.fromBufferAttribute(positions, indices ? indices.getX(i) : i).applyMatrix4(mesh.matrixWorld);
        for (let i=0; i<(indices?.count ?? positions.count); i+=3) {
            read(triangle.a, i);
            read(triangle.b, i+1);
            read(triangle.c, i+2);
            triangle.closestPointToPoint(point, closest);
            distance = Math.min(distance, closest.distanceTo(point));
        }
    });
    assert.ok(distance < .004, `The contact is ${distance * 1000} mm from the visible jaw`);
    visual.disposeGraphics();
});

test('The VEX lift claw carries cans through a turn and sets them down upright', () => {
    for (const Simulator of [Physics, webSimulator().Physics]) {
        for (const [radius, x] of [[.025, .36], [.033, .39]]) {
            const robot = new Simulator(PROFILES['vex-lift']);
            const can = robot.addObject({kind: 'can', x, z: 0, radius, height: .12});
            const move = (motions, speed, stopMode, check = () => {}) => {
                for (const [port, degrees] of motions) {
                    robot.call('vex_motor_for', [port, speed, degrees, stopMode]);
                }
                for (let elapsed = 0; motions.some(([port]) => robot.call('vex_motor_busy', [port])); elapsed += .005) {
                    assert.ok(elapsed < 4, 'motor motion should finish');
                    robot.step(.005);
                    check();
                }
            };
            const heldAboveField = () => assert.ok(can.position.y > .10, 'the can should stay lifted');
            robot.call('vex_motor_limit', [4, 50]);
            robot.call('vex_motor', [10, -30]);
            robot.step(.55);
            robot.call('vex_motor_stop', [10, 'hold']);
            robot.call('vex_motor', [4, -30]);
            robot.step(.30);
            robot.call('vex_motor_stop', [4, 'hold']);
            move([[1, 270], [6, 270]], 20, 'brake');
            robot.call('vex_motor', [4, 50]);
            robot.step(.4);
            move([[10, 60]], 40, 'hold');
            heldAboveField();
            const turn = 90 * Math.PI * 145.4 / 200;
            move([[1, turn], [6, -turn]], 15, 'brake', heldAboveField);
            move([[1, -180], [6, -180]], 15, 'brake', heldAboveField);

            move([[10, -60]], 40, 'hold');
            robot.call('vex_motor', [4, -30]);
            robot.step(.35);
            robot.call('vex_motor_stop', [4, 'hold']);
            move([[1, -180], [6, -180]], 15, 'brake');
            robot.step(.30);
            assert.ok(Math.hypot(can.position.x - x, can.position.z) > .10);
            assert.ok(Math.abs(can.position.y - .06) < .005);
            const up = can.vectorToWorldFrame(new can.position.constructor(0, 1, 0));
            assert.ok(up.y > .998, 'can should stand on its base');
        }
    }
});
