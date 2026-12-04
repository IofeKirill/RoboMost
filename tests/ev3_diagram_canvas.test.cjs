const assert = require('node:assert/strict');
const test = require('node:test');
const Canvas = require('../resources/blocks/ev3-diagram-canvas.js');

test('new diagram connections remain straight with grid snapping', () => {
    const canvas = Object.create(Canvas.prototype);
    canvas.snapToGrid = true;
    const from = { id: 'from', x: 96, y: 120 };
    const to = { id: 'to', x: 288, y: 240 };
    canvas.nodes = new Map([[from.id, from], [to.id, to]]);
    canvas.gesture = { pointer: 1, kind: 'arrow', moved: true, node: from.id, output: 'next' };
    canvas.pointerMove = () => {};
    canvas.clearGesture = () => { canvas.gesture = null; };
    canvas.connectionTarget = () => to;
    const events = [];
    canvas.emit = (...event) => events.push(event);

    canvas.pointerUp({ pointerId: 1, clientX: 312, clientY: 264 });

    assert.deepEqual(events, [['onConnect', from.id, to.id, 'next']]);
    assert.deepEqual(canvas.wireGeometry({}, from, to), {
        points: [{ x: 144, y: 159 }, { x: 288, y: 249 }],
        bends: []
    });
});

test('condition and while arrows start and end at facing side centers', () => {
    const canvas = Object.create(Canvas.prototype);
    const right = { x: 288, y: 120 };
    const left = { x: 0, y: 120 };
    const below = { x: 96, y: 288 };
    for (const [kind, first, second] of [['if', 'yes', 'no'], ['while', 'body', 'exit']]) {
        const from = { x: 96, y: 120, kind, outputs: [{ id: first }, { id: second }] };
        assert.ok(canvas.outputGeometry(from, first).offset < canvas.outputGeometry(from, second).offset);
        for (const output of [first, second]) {
            assert.deepEqual(canvas.wireGeometry({ output }, from, right), {
                points: [{ x: 144, y: 144 }, { x: 288, y: 144 }], bends: []
            });
            assert.deepEqual(canvas.wireGeometry({ output }, from, left).points,
                [{ x: 96, y: 144 }, { x: 48, y: 144 }]);
            assert.deepEqual(canvas.wireGeometry({ output }, from, below).points,
                [{ x: 120, y: 168 }, { x: 120, y: 288 }]);
        }
        const bends = [{ x: 116, y: 200 }, { x: 260, y: 180 }];
        const route = canvas.wireGeometry({ output: second, bends }, from, right);
        assert.equal(route.bends, bends);
        assert.deepEqual(route.points, [{ x: 120, y: 168 }, ...bends, { x: 288, y: 144 }]);
    }
});

test('condition preview uses the same centered line when dragging and targeting', () => {
    const canvas = Object.create(Canvas.prototype);
    const from = { id: 'if', kind: 'if', x: 96, y: 120, outputs: [{ id: 'yes' }, { id: 'no' }] };
    const to = { id: 'target', x: 288, y: 120 };
    canvas.nodes = new Map([[from.id, from]]);
    canvas.nodeElements = new Map();
    canvas.preview = {
        setAttribute: (_, value) => { canvas.data = value; }, removeAttribute: () => {}, classList: { toggle: () => {} }
    };
    const gesture = { node: from.id, output: 'no', kind: 'stroke', from: { x: 120, y: 152 } };
    canvas.connectionTarget = () => null;
    canvas.updateConnection({}, gesture, { x: 264, y: 144 });
    assert.equal(canvas.data, 'M144 144 L264 144');
    canvas.connectionTarget = () => to;
    canvas.updateConnection({}, gesture, { x: 312, y: 144 });
    assert.equal(canvas.data, 'M144 144 L288 144');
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
