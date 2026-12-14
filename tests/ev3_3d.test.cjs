'use strict';

const {test} = require('node:test');
const assert = require('node:assert/strict');
const {Physics, PhysicsField, PROFILES, sharePhysicsWorld} = require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const fs = require('node:fs');
const path = require('node:path');

function drive(robot, power) {
    const [left, right] = robot.options.ports;
    robot.motor(left, robot.isCar ? 0 : power);
    robot.motor(right, robot.isCar ? -power : power);
}

const profiles = Object.entries(PROFILES).filter(([, def]) => def.controller === 'EV3' && !def.water);
test('An empty 3D field has physics for props and no robot bodies', () => {
    const field = new PhysicsField();
    const ball = field.addObject({kind:'ball', x:0, z:0, y:.3, bounce:0});
    field.step(.1);
    assert(ball.position.y < .3);
    field.settle();
    assert.equal(field.world.bodies.length, 2);
    assert.equal(field.world.constraints.length, 0);
    assert(ball.position.y > .02 && ball.position.y < .05);
});

test('RoboMost has nine correctly scaled LEGO EV3 profiles', () => {
    assert.equal(profiles.length, 9);
    for (const [id, def] of profiles) {
        assert.equal(def.scaleMetersPerLdu, .0004);
        assert(Math.abs(def.wheelDiameter-56)<.001, id);
        const glb = fs.readFileSync(path.join(__dirname,'../resources/simulator3d', def.asset));
        assert.equal(glb.toString('ascii', 0, 4), 'glTF', id);
        assert.equal(glb.readUInt32LE(8), glb.length, id);
        const document = JSON.parse(glb.toString('utf8',20,20+glb.readUInt32LE(12)));
        assert.equal(document.nodes.filter(node => node.mesh !== undefined).length, def.inventory.length, id);
        for (const name of ['body', ...def.wheelNames, ...def.supports.map(s => s.node)]) {
            assert(document.nodes.some(node => node.name === name && node.children.length), id + ': ' + name);
        }
    }
});

for (const [id, def] of profiles) test(id + ' drives, turns and collides', () => {
    const p = new Physics({...def, profile:id});
    const startX = p.chassis.position.x;
    assert(p.snapshot().tilt < 4);
    drive(p, 45);
    p.step(1);
    assert(p.chassis.position.x - startX > .18);
    assert(Math.abs(p.encoder(p.options.ports[1])) > 200);
    const startYaw = p.yawContinuous;
    const [left, right] = p.options.ports;
    p.motor(left, 35);
    p.motor(right, -35);
    p.step(.9);
    assert(Math.abs(p.yawContinuous-startYaw)>10);
    p.setStart(0,0);
    p.settle();
    // A stationary wall stops the body on the same physical plane as the wheels.
    p.addObject({kind:'wall',x:.32,z:0,size:[.04,.25,1]});
    drive(p,45);
    p.step(2.5);
    assert(p.chassis.position.x > .10 && p.chassis.position.x < .29);
    assert(p.snapshot().tilt < 12);
    p.stop();
    assert.deepEqual(p.options.ports.map(port => p.commands[port]), [0,0]);
});

test('EV3 differential drive eases into a turn and brakes at zero command', () => {
    const p = new Physics({...PROFILES['ev3-line'], profile:'ev3-line'});
    const [left, right] = p.options.ports;
    drive(p, 45);
    p.step(.4);
    assert(p.chassis.position.x > .08);
    const heading = p.yawContinuous;
    p.motor(left, 65);
    p.motor(right, 25);
    p.step(.05);
    assert(p.yawContinuous - heading > 1.5 && p.yawContinuous - heading < 3);
    p.step(.45);
    assert(p.yawContinuous - heading > 30 && p.yawContinuous - heading < 35);
    p.stop();
    p.step(1 / 240);
    assert(p.hinges.every(hinge => hinge.motorEquation.targetVelocity === 0));
});

test('EV3 3D accepts independent speed corrections as one native command', () => {
    const bundle = fs.readFileSync(path.join(__dirname, '../resources/simulator3d/app.js'), 'utf8');
    const browserStart = bundle.indexOf('  var $ = (id) => document.getElementById(id);');
    assert.ok(browserStart > 0);
    const loadPhysics = new Function('document', `return ${bundle.slice(0, browserStart)}
        return Physics;
    })();`);
    const BrowserPhysics = loadPhysics({createElement: () => ({getContext: () => null})});

    for (const correcting of [true, false]) {
        const robot = new BrowserPhysics({...PROFILES['ev3-line'], profile: 'ev3-line'});
        const call = (operation, ...args) => robot.call('ev3', [operation, ...args.map(String)]);
        call('motor_speed_percent', 'B', 25);
        robot.step(.25);
        call('motor_stop', 'B', 1);
        robot.step(.1);
        const before = call('encoder', 'B') - call('encoder', 'C');
        assert.ok(before > 40);
        const correction = before * .2 * (correcting ? 1 : -1);
        call('motor_speed_pair', 'B', 45 - correction, 'C', 45 + correction);
        robot.step(.1);
        const actualB = call('motor_actual_speed', 'B');
        const actualC = call('motor_actual_speed', 'C');
        const after = call('encoder', 'B') - call('encoder', 'C');
        assert.equal(Math.sign(actualC - actualB), correcting ? 1 : -1);
        assert.equal(Math.sign(before - after), correcting ? 1 : -1);

        for (const [otherPort, value] of [['B', 42], ['C', 'invalid'], ['A', 42]]) {
            assert.throws(() => call('motor_speed_pair', 'B', 0, otherPort, value));
            assert.equal(call('motor_power', 'B'), 45 - correction);
        }
    }
});

test('EV3 holds the oval line through a turn with a PD program', () => {
    const p = new Physics({...PROFILES['ev3-line'], profile:'ev3-line'});
    p.setStart(0, .003);
    p.settle();
    const [left, right] = p.options.ports;
    let previousError = 0, maxDeviation = 0;
    for (let sample = 0; sample < 900; sample++) {
        const error = Math.round(p.reflectAt(1)) - Math.round(p.reflectAt(2));
        const correction = .4 * error + .8 * (error - previousError);
        p.motor(left, 45 + correction);
        p.motor(right, 45 - correction);
        previousError = error;
        p.step(.02);
        const [a, b] = p.wheels;
        maxDeviation = Math.max(maxDeviation, p.distance((a.position.x + b.position.x) / 2, (a.position.z + b.position.z) / 2));
    }
    assert(p.yawContinuous > 150);
    assert(maxDeviation < .01, `Maximum axle deviation: ${maxDeviation} m`);
});

test('EV3 colour, sonar, gyroscope and ball contact use the physical scene', () => {
    const p = new Physics({...PROFILES['ev3-universal'], profile:'ev3-universal'});
    p.surface = {materialAt:()=>null, rgb:()=>[0,0,220], sample:()=>8, data:{bounds:[-2,-2,4,4]}};
    assert.equal(p.read(1,'color'),2);
    const head = p.devicePosition(3);
    p.addObject({kind:'wall',x:head.x+.50,z:head.z,size:[.02,.34,.30]});
    const distance = p.read(3,'sonar');
    assert(distance>=47 && distance<=51, distance);
    p.motor(2,35);p.motor(3,-35);
    p.step(.4);
    assert(Math.abs(p.read(4,'gyro')) > 15);
    const striker = new Physics({...PROFILES['ev3-football'], profile:'ev3-football'});
    assert.equal(striker.read(3,'compass'),0);
    const ball = striker.addObject({kind:'ball',ballType:'infrared',x:.25,z:0});
    assert.equal(striker.read(2,'irSeeker'),5);
    drive(striker,35);
    striker.step(3);
    assert(ball.position.x > .265);
});

test('EV3 and ZMROBO share a physics world', () => {
    const ev3 = new Physics({...PROFILES['ev3-line'],profile:'ev3-line'});
    const zmrobo = new Physics({...PROFILES.robot1,profile:'robot1'});
    ev3.setStart(0,.3);
    zmrobo.setStart(0,-.3);
    const shared = sharePhysicsWorld([ev3,zmrobo]);
    drive(ev3,40);
    zmrobo.motor(zmrobo.options.ports[0], -40);
    zmrobo.motor(zmrobo.options.ports[1], 40);
    shared.step(.6);
    assert(ev3.chassis.position.x>.07 && zmrobo.chassis.position.x>.07);
});

test('Physical left-motor mount polarity differs by ZMROBO drive', () => {
    const profiles = [
        ['relayGripper', 1],
        ['robot1', -1],
        ['camera-m6-forward', -1],
        ['camera-e7-1743-forward', -1]
    ];
    for (const [id, left] of profiles) {
        const robot = new Physics({...PROFILES[id], profile:id, reversed:[false,false]});
        assert.equal(Math.sign(robot.transmission.wheels[0].gain), left, id + ' left');
        assert.equal(Math.sign(robot.transmission.wheels[1].gain), 1, id + ' right');
        robot.setStart(0, 0);
        robot.motor(robot.options.ports[0], 40 * left);
        robot.motor(robot.options.ports[1], 40);
        robot.step(.5);
        assert(robot.chassis.position.x > .05, id + ' moves forward with the correct signs');
    }
});

test('The supplied NXT and SPIKE drive bases use their own controller and wheel geometry', () => {
    for (const [id, controller, ports] of [['nxt-standard','NXT',3],['spike-standard','SPIKE',6]]) {
        const def = PROFILES[id];
        const robot = new Physics({...def, profile:id});
        const before = robot.chassis.position.x;
        assert.equal(robot.options.controller,controller);
        assert.equal(robot.count,ports);
        assert.equal(robot.wheels.length,2);
        assert(robot.radius > .027 && robot.radius < .029);
        drive(robot,42);
        robot.step(1);
        assert(robot.chassis.position.x-before>.15);
        assert(robot.snapshot().tilt<7);
    }
});

test('Every built-in catalogue card has a rendered PNG', () => {
    for(const id of Object.keys(PROFILES)) {
        const png = fs.readFileSync(path.join(__dirname,'../resources/simulator3d/robot-previews',id+'.png'));
        assert.equal(png.toString('ascii',1,4),'PNG',id);
        assert.ok(png.readUInt32BE(16) >= 360, id);
        assert.ok(png.readUInt32BE(20) >= 216, id);
    }
});
