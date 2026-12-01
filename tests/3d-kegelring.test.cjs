'use strict';

const assert = require('node:assert/strict');
const {test} = require('node:test');
const {Physics, PhysicsField, PROFILES, fieldFrom2D, sharePhysicsWorld} =
    require('../runtime/zmrobo3d/simulator3d/media/physics.cjs');
const presets = require('../resources/simulator3d/all-presets.json');
const kegelring = id => fieldFrom2D(presets.find(preset => preset.id === id));

test('both Kegelring fields instantiate eight genuinely dynamic 40 g cans', () => {
    for (const id of ['ringBeginner', 'ringMacro']) {
        const world = new PhysicsField();
        const {objects} = kegelring(id);
        assert.equal(objects.length, 8);
        for (const spec of objects) {
            const can = world.addObject(spec);
            assert.equal(spec.mass, .04);
            assert.equal(can.mass, .04);
            assert.equal(can.invMass, 25);
            assert.equal(can.userData.spec.mass, .04);
        }
    }
    const other = new PhysicsField();
    const added = other.addObject({kind:'can', x:0, z:0});
    assert.equal(added.mass, .04);
    const fixed = other.addObject({kind:'can', x:1, z:0, mass:0});
    assert.equal(fixed.invMass, 0);
    const custom = other.addObject({kind:'can', x:2, z:0, mass:.09});
    assert.equal(custom.mass, .09);
});

const impacts = [
    {id:'ringBeginner', profile:'robot1', offset:0, heading:0},
    {id:'ringBeginner', profile:'robot1', offset:-.062, heading:0},
    {id:'ringBeginner', profile:'ev3-kegelring', offset:.03, heading:0},
    {id:'ringMacro', profile:'robot2', offset:0, heading:Math.PI},
];

for (const {id, profile, offset, heading} of impacts) {
    test(id + ' · ' + profile + ' · ' + offset + ' m · 700 g robot pushes without flipping', () => {
        const robot = new Physics({...PROFILES[profile], profile, totalMass:.7, realistic:false});
        const world = sharePhysicsWorld([robot]);
        robot.setStart(0, offset, heading);
        const cans = kegelring(id).objects.map(spec => world.addObject(spec));
        world.settle();
        const target = cans[0], start = target.position.clone();
        const robotMass = [robot.chassis, ...robot.wheels, ...robot.supports]
            .reduce((sum, body) => sum + body.mass, 0);
        assert.ok(Math.abs(robotMass - .7) < 1e-8);
        for (const {motor, gain} of robot.transmission.wheels) {
            const forward = Math.sign(gain) * (robot.options.reversed[motor] ? -1 : 1);
            robot.motor(robot.options.ports[motor], 100 * forward);
        }
        let minUp = 1;
        for (let i = 0; i < 100; i++) {
            world.step(.02);
            const {x, z} = robot.chassis.quaternion;
            minUp = Math.min(minUp, 1 - 2 * (x*x + z*z));
        }
        assert.ok(target.position.distanceTo(start) > .08, 'actual can contact pushed it away');
        assert.ok(minUp > .83, 'body tilt stays below 34 degrees');
    });
}
