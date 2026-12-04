'use strict';
const assert = require('node:assert/strict');
const {readFileSync} = require('node:fs');
const path = require('node:path');
const {test} = require('node:test');
const {runInNewContext} = require('node:vm');

const bundle = readFileSync(path.join(__dirname, '../resources/simulator3d/app.js'), 'utf8');
const start = bundle.indexOf('  // src/aqua-arena.js');
const end = bundle.indexOf('  // src/aqua-objects.js', start);
assert(start >= 0 && end > start);
const {createAquaArena, createAquaReferee} = runInNewContext(
    bundle.slice(start, end) + '\n({createAquaArena, createAquaReferee});'
);

function rectangle(x, z) {
    return [[x - 0.17, z - 0.2], [x + 0.17, z - 0.2],
            [x + 0.17, z + 0.2], [x - 0.17, z + 0.2]];
}

function attempt() {
    const arena = createAquaArena(73);
    const referee = createAquaReferee(arena);
    const gateZ = arena.gate.z;
    const gateX = (arena.gate.buoys[0].x + arena.gate.buoys[1].x) / 2;
    const finish = arena.dock.cells[arena.dock.finishIndex];
    assert(referee.start(rectangle(arena.start.x, arena.start.z), {length: 0.4, width: 0.34, height: 0.3}));
    const frame = (x, z, fields = {}) => referee.update(0.1, {corners: rectangle(x, z), ...fields});
    const enter = (fields = {}) => frame(gateX, gateZ - 0.24, fields);
    const between = (fields = {}) => frame(gateX, gateZ, fields);
    const outside = (fields = {}) => frame(gateX, gateZ + 0.24, fields);
    const dock = (fields = {}) => frame(finish.x, finish.z, fields);
    return {arena, referee, frame, gateX, gateZ, enter, between, outside, dock};
}

test('Aqua 3.0 arena uses the regulation distances and stable event geometry', () => {
    for (let seed = 0; seed < 100; ++seed) {
        const arena = createAquaArena(seed);
        const shuffled = createAquaArena(seed, {attemptSeed: 39, shuffleColors: true});
        const [left, right] = arena.gate.buoys;
        const width = right.x - left.x;
        assert(width >= 0.6 && width <= 0.8);
        assert(left.height >= 0.2 && left.radius === 0.025 && right.radius === 0.025);
        assert.deepEqual(shuffled.gate, arena.gate);
        assert.deepEqual(shuffled.dock, arena.dock);
        const dockEdge = arena.dock.rails[0].z1;
        assert(arena.gate.z - dockEdge >= 0.5);
        for (const port of arena.ports) {
            assert.equal(port.size, 0.3);
            assert.equal(port.thickness, 0.05);
            assert(port.z - port.size / 2 - dockEdge >= 1);
            assert(port.z - port.size / 2 - arena.gate.z >= 0.5);
        }
    }
});

test('a visit depends on a front-edge touch and subsequent tower and cup motion', () => {
    const {referee, enter, between, outside} = attempt();
    enter();
    between();
    outside({portContacts: [{id: 1, sides: ['near']}, {id: 3, towerDown: true}]});
    assert.equal(referee.getState().visited[1], undefined);
    assert.equal(referee.getState().score, 8);

    outside({portContacts: [{id: 1, front: true, sides: ['near']}, {id: 2, front: true, cupMoved: true}]});
    assert.equal(referee.getState().visited[1], 'failed');
    assert.equal(referee.getState().penalties.portSides, 1);
    outside({portContacts: [{id: 1, towerDown: true}, {id: 2, towerDown: true}]});
    assert.equal(referee.getState().visited[1], 'clean');
    assert.equal(referee.getState().visited[2], 'failed');
    outside({portContacts: [{id: 3, front: true, towerDown: true}]});
    assert.equal(referee.getState().visited[3], 'failed');
    assert.equal(referee.getState().portOutcomes[3].towerDownBeforeContact, true);
    outside({portContacts: [{id: 1, spilled: true}, {id: 3, fallen: true}]});
    assert.equal(referee.getState().visited[1], 'spilled');
    assert.equal(referee.getState().visited[3], 'spilled');
});

test('cargo on the red port at the finish yields exactly 15 points', () => {
    for (const presentAtFinish of [true, false]) {
        const {arena, referee, enter, between, outside, dock} = attempt();
        enter();
        between();
        outside({portContacts: arena.ports.map(({id}) => ({id, front: true, towerDown: true})),
                 cargoDelivered: true});
        assert.equal(referee.getState().score, 55);
        assert.equal(referee.getState().cargoDelivered, true);
        between({cargoDelivered: presentAtFinish});
        enter({cargoDelivered: presentAtFinish});
        const result = dock({cargoDelivered: presentAtFinish});
        assert.equal(result.status, 'finished');
        assert.equal(result.cargoDelivered, presentAtFinish);
        assert.equal(result.score, presentAtFinish ? 100 : 85);
        assert.equal(outside({cargoDelivered: !presentAtFinish}).score, result.score);
    }
});

test('both buoys can be penalized once on exit and once on return', () => {
    const {referee, enter, between, outside} = attempt();
    enter({buoyContacts: [0]});
    between({buoyContacts: [0, 1]});
    outside({buoyContacts: [0, 1], portContacts: [{id: 1, front: true, towerDown: true, sides: ['near', 'far']}]});
    between({buoyContacts: [0, 1]});
    enter({buoyContacts: [0, 1]});
    assert.equal(referee.getState().penalties.buoys, 4);
    assert.equal(referee.getState().penalties.portSides, 2);
    assert.equal(referee.getState().score, 28);
});

test('reversing mid-gate or crossing outside the buoys cannot unlock scoring', () => {
    const {referee, frame, gateX, gateZ, enter, between} = attempt();
    enter();
    between({buoyContacts: [0]});
    enter();
    frame(gateX + 0.56, gateZ - 0.24);
    frame(gateX + 0.56, gateZ + 0.24, {
        portContacts: [{id: 1, front: true, towerDown: true}],
        cargoDelivered: true
    });
    const result = referee.stop();
    assert.equal(result.exit, false);
    assert.equal(result.score, 0);
    assert.equal(result.elapsed, 300);
});
