const assert = require('node:assert/strict');
const test = require('node:test');
const Canvas = require('../resources/blocks/ev3-diagram-canvas.js');

test('new diagram connections route around block faces along the grid', () => {
    const canvas = Object.create(Canvas.prototype);
    canvas.snapToGrid = true;
    const start = { x: 120, y: 120 };
    assert.deepEqual(canvas.connectionBends(start, { x: 312, y: 240 }),
        [{ x: 216, y: 120 }, { x: 216, y: 240 }]);
    assert.deepEqual(canvas.connectionBends(start, { x: 72, y: 312 }),
        [{ x: 120, y: 216 }, { x: 72, y: 216 }]);
    assert.deepEqual(canvas.connectionBends(start, { x: 144, y: 144 }),
        [{ x: 144, y: 120 }]);
    assert.deepEqual(canvas.connectionBends(start, { x: 312, y: 120 }), []);
    assert.deepEqual(canvas.connectionBends(start, start), []);
    canvas.snapToGrid = false;
    assert.deepEqual(canvas.connectionBends(start, { x: 312, y: 240 }), []);
});

test('paste uses the pointer in world coordinates and centers the anchor block', () => {
    const canvas = Object.create(Canvas.prototype);
    canvas.root = { getBoundingClientRect: () => ({ left: 100, top: 50, right: 800, bottom: 600 }) };
    canvas.view = { x: 12, y: 30, scale: 1.5 };
    canvas.snapToGrid = true;
    canvas.pointerPosition = { x: 257, y: 209 };
    assert.deepEqual(canvas.pastePosition(), { x: 72, y: 72 });
    canvas.snapToGrid = false;
    assert.deepEqual(canvas.pastePosition(), { x: 73, y: 62 });
    canvas.pointerPosition = { x: 800, y: 209 };
    assert.equal(canvas.pastePosition(), null);
    canvas.pointerPosition = null;
    assert.equal(canvas.pastePosition(), null);
});

test('selected diagram endpoints can be grabbed inside their block at different zoom levels', () => {
    const canvas = Object.create(Canvas.prototype);
    const edge = { id: 'arrow', from: 'first', to: 'second', output: 'yes' };
    const route = { points: [{ x: 48, y: 24 }, { x: 96, y: 24 }], bends: [] };
    canvas.edges = [edge];
    canvas.wirePaths = new Map([[edge.id, route]]);
    canvas.selection = { type: 'edge', id: edge.id };
    for (const scale of [0.5, 1, 2]) {
        canvas.view = { scale };
        assert.equal(canvas.endpointAt({ x: 48 - 8 / scale, y: 24 }, null, 'first').side, 'from');
        assert.equal(canvas.endpointAt({ x: 96 + 8 / scale, y: 24 }, null, 'second').side, 'to');
        assert.equal(canvas.endpointAt({ x: 96 + 12 / scale, y: 24 }, null, 'second'), null);
    }
});

test('dropping a grabbed diagram endpoint reconnects or removes the existing arrow', () => {
    const canvas = Object.create(Canvas.prototype);
    const edge = { id: 'arrow', from: 'first', to: 'second', output: 'yes' };
    const events = [];
    canvas.root = { getBoundingClientRect: () => ({ left: 0, top: 0, right: 200, bottom: 200 }) };
    canvas.pointerMove = () => {};
    canvas.clearGesture = () => { canvas.gesture = null; };
    canvas.emit = (...event) => events.push(event);
    const drop = (side, target, clientX = 100) => {
        canvas.gesture = { pointer: 1, kind: 'reconnect', moved: true, edge, side };
        canvas.connectionTarget = () => target;
        canvas.pointerUp({ pointerId: 1, clientX, clientY: 100 });
    };
    drop('from', { id: 'third', outputs: [{ id: 'yes' }, { id: 'no' }] });
    drop('to', { id: 'fourth' });
    drop('to', null);
    drop('to', null, 220);
    assert.deepEqual(events, [
        ['onReconnectEdge', 'arrow', 'from', 'third', 'yes'],
        ['onReconnectEdge', 'arrow', 'to', 'fourth', undefined],
        ['onReconnectEdge', 'arrow', 'to', null, undefined],
    ]);
});

test('existing bend points take priority over a nearby segment even when zoomed out', () => {
    const canvas = Object.create(Canvas.prototype);
    const first = { x: 96, y: 72 };
    const second = { x: 96, y: 144 };
    const points = [{ x: 48, y: 72 }, first, second, { x: 168, y: 144 }];
    canvas.view = { scale: .5 };
    canvas.wirePaths = new Map([['bent', { points, bends: [first, second] }]]);
    canvas.selection = { type: 'edge', id: 'bent' };
    canvas.select = (type, id, index) => { canvas.selection = { type, id, index }; };
    canvas.capture = (_, gesture) => { canvas.gesture = gesture; };
    const event = { target: { closest: () => true } };

    const near = { x: 107, y: 72 };
    const existing = canvas.bendAt(near, 'crossing');
    assert.deepEqual(existing, { edge: 'bent', index: 0, gap: 11 });
    canvas.startBend(event, existing.edge, near, existing.index);
    assert.deepEqual(canvas.selection, { type: 'bend', id: 'bent', index: 0 });
    assert.deepEqual(canvas.gesture.bends, [first, second]);
    assert.equal(canvas.gesture.origin, first);

    assert.equal(canvas.bendAt({ x: 96, y: 108 }, 'bent'), null);
    canvas.startBend(event, 'bent', { x: 96, y: 108 });
    assert.deepEqual(canvas.gesture.bends, [first, { x: 96, y: 108 }, second]);
});
