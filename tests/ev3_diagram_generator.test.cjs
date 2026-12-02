const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const path = require('node:path');
const test = require('node:test');
const { generate, outputs } = require('../resources/blocks/ev3-diagram-generator.js');

function diagram(nodes, edges, attributes = {}) {
    return {
        ...attributes,
        nodes: nodes.map(([id, kind, fields = {}]) => ({ id, kind, fields })),
        edges: edges.map(([from, to, output = 'next'], index) => ({ id: `edge-${index}`, from, to, output }))
    };
}

function project(main, functions = [], tasks = [], portNames) {
    return { format: 'robomost-diagram', version: 1, platform: 'ev3', language: 'cpp', controller: 'EV3', main, functions, tasks, portNames };
}

function syntaxCheck(code) {
    const compiler = process.env.CXX || 'c++';
    const include = path.join(__dirname, '..', 'runtime');
    const check = spawnSync(compiler, ['-std=c++17', '-I', include, '-x', 'c++', '-fsyntax-only', '-'], { input: code, encoding: 'utf8' });
    if (check.error) throw check.error;
    assert.equal(check.status, 0, check.stderr);
}

function complete(input, options) {
    const compilation = generate(input, options);
    assert.deepEqual(compilation.errors, []);
    assert.ok(compilation.code);
    return compilation;
}

test('a return arrow to an ordinary command repeats only the downstream calculation', () => {
    const main = diagram([
        ['start', 'start'], ['initial', 'text', { text: 'speed = 70; kp = 0.7' }],
        ['calc', 'text', { text: 'dev = sensor1 - sensor2\ncorrection = kp * dev' }],
        ['motor', 'command', { commandId: 'SetMotorSpeed', args: ['B', 'speed + correction'] }],
        ['pause', 'command', { commandId: 'Wait', args: ['1'] }]
    ], [['start', 'initial'], ['initial', 'calc'], ['calc', 'motor'], ['motor', 'pause'], ['pause', 'calc']]);
    const { code, sourceMap } = complete(project(main), {
        robot: { sensors: [{port: 1, type: 'color'}, {port: 2, type: 'color'}] }
    });
    assert.match(code, /double speed = 70;[\s\S]*while \(true\) \{\n        dev = GetColorReflected\(S1\) - GetColorReflected\(S2\);\n        correction = kp \* dev;\n        SetMotorSpeed\(B, speed \+ correction\);\n        Wait\(1\);/);
    assert.doesNotMatch(code, /switch \(rm_step\)|Wait\(0\)|blocks_runtime\.h/);
    assert.ok(sourceMap.some(item => item.nodeId === 'calc' && item.sourceLine === 2 && item.diagramId === 'main'));
    const initialLine = code.split('\n').indexOf('double speed = 70;') + 1;
    assert.ok(sourceMap.some(item => item.nodeId === 'initial' && item.sourceLine === 1 && item.line === initialLine));
    syntaxCheck(code);
});

test('scope, arrays, parameters and returned values produce compilable typed C++', () => {
    const move = diagram([
        ['start', 'start'], ['calc', 'text', { text: 'target = abs(encMove)\nspeed = speed - x[1]' }],
        ['return', 'return', { value: 'target + speed' }]
    ], [['start', 'calc'], ['calc', 'return']], { id: 'move', name: 'MoveRobot', returnType: 'Number', parameters: [{name: 'encMove', type: 'Number'}] });
    const main = diagram([
        ['start', 'start'], ['text', 'text', { text: 'x[5] = {1, 4, 2, 3, 0}\nspeed = 70\nx[2] = x[2] + 1' }],
        ['move', 'call', { functionId: 'move', args: ['-500'], result: 'answer' }], ['end', 'end']
    ], [['start', 'text'], ['text', 'move'], ['move', 'end']]);
    const { code } = complete(project(main, [move]));
    assert.match(code, /double speed;[\s\S]*double MoveRobot\(double encMove\) \{\n    double target\{\};/);
    assert.match(code, /x\.at\(rm_arrayIndex\(2\.0\)\) = /);
    assert.match(code, /answer = ::MoveRobot/);
    syntaxCheck(code);
});

test('outputs and invalid connections are diagnosed on their original nodes and edges', () => {
    const main = diagram([
        ['start', 'start'], ['check', 'if', { condition: 'true' }], ['end', 'end']
    ], [['start', 'check'], ['start', 'end'], ['check', 'start', 'yes'], ['end', 'check']]);
    const { code, errors } = generate(project(main));
    assert.equal(code, '');
    assert.deepEqual(errors.filter(error => error.edgeId).map(error => [error.edgeId, error.nodeId]), [
        ['edge-1', 'start'], ['edge-2', 'start']
    ]);
    assert.ok(errors.some(error => error.nodeId === 'check' && /«Ложь»/.test(error.message)));
    assert.deepEqual(outputs({ kind: 'while' }), ['body', 'exit']);
});

test('the next diagnostic follows graph order after repairing the current node', () => {
    const main = diagram([
        ['end', 'end'], ['unreachable', 'text', {text: 'unused = 0'}],
        ['second', 'text', {text: 'distance = missingSensor'}], ['start', 'start'],
        ['first', 'text', {text: 'float speed = 70'}]
    ], [['start', 'first'], ['first', 'second']]);
    const task = diagram([['start', 'start']], [], {id: 'task', name: 'Check'});
    const document = project(main, [], [task]);
    let {firstDiagnostic} = generate(document);
    assert.equal(firstDiagnostic.severity, 'error');
    assert.equal(firstDiagnostic.nodeId, 'first');
    assert.equal(firstDiagnostic.diagramId, 'main');
    main.nodes.find(node => node.id === 'first').fields.text = 'speed = 70';

    ({firstDiagnostic} = generate(document));
    assert.equal(firstDiagnostic.nodeId, 'second');
    assert.match(firstDiagnostic.message, /Не соединён/);
    main.edges.push({id: 'to-end', from: 'second', to: 'end', output: 'next'});

    ({firstDiagnostic} = generate(document));
    assert.equal(firstDiagnostic.nodeId, 'second');
    assert.match(firstDiagnostic.message, /missingSensor/);
    main.nodes.find(node => node.id === 'second').fields.text = 'distance = speed';

    ({firstDiagnostic} = generate(document));
    assert.equal(firstDiagnostic.diagramId, 'task');
    task.nodes.push({id: 'end', kind: 'end'});
    task.edges.push({id: 'start', from: 'start', to: 'end'});

    assert.equal(complete(document).firstDiagnostic, null);
});

test('disconnected components do not affect reachable blocks or report diagnostics', () => {
    const main = diagram([
        ['start', 'start'], ['live', 'text', {text: 'speed = 40'}], ['end', 'end'],
        ['draft', 'text', {text: 'float unfinished ='}], ['call', 'call', {functionId: 'unavailable'}],
        ['draftCpp', 'text', {mode: 'native', text: 'this code is unfinished }'}], ['unknown', 'oldBlockKind'],
    ], [['draft', 'call'], ['call', 'live'], ['unknown', 'start'], ['draftCpp', 'draft'],
        ['start', 'live'], ['live', 'end']]);
    // A duplicated arrow ID in a disconnected fragment leaves the live arrow usable.
    main.edges[0].id = main.edges[4].id;
    const result = complete(project(main));
    assert.equal(result.firstDiagnostic, null);
    assert.match(result.code, /double speed = 40;/);
    assert.deepEqual(new Set(result.sourceMap.map(row => row.nodeId)), new Set(['start', 'live', 'end']));
    syntaxCheck(result.code);
});

test('branch diagnostics are stable when blocks and links are listed out of execution order', () => {
    const main = diagram([
        ['no', 'text', {text: 'bad = missingNo'}], ['loop', 'while', {condition: 'true'}],
        ['yes', 'text', {text: 'bad = missingYes'}], ['check', 'if', {condition: 'true'}],
        ['start', 'start']
    ], [['start', 'check'], ['check', 'no', 'no'], ['no', 'loop'], ['check', 'yes', 'yes'], ['yes', 'loop']]);
    const {errors, firstDiagnostic} = generate(project(main));
    assert.equal(firstDiagnostic.nodeId, 'yes');
    assert.equal(firstDiagnostic.line, 1);
    assert.deepEqual(errors.filter(item => item.nodeId === 'loop').map(item => item.message), [
        'Не соединён выход «Цикл».', 'Не соединён выход «Выход из цикла».'
    ]);
});

test('irreducible connected branches compile to deterministic block transitions', () => {
    const main = diagram([
        ['start', 'start'], ['check', 'if', { condition: 'true' }],
        ['left', 'text', { text: 'result = 1' }], ['right', 'text', { text: 'result = 2' }],
        ['again', 'if', { condition: 'result == 1' }], ['end', 'end']
    ], [['start', 'check'], ['check', 'left', 'yes'], ['check', 'right', 'no'], ['left', 'right'], ['right', 'again'], ['again', 'left', 'yes'], ['again', 'end', 'no']]);
    const { code } = complete(project(main));
    assert.match(code, /switch \(rm_step\)/);
    assert.match(code, /rm_step = .* \? \d+ : \d+;/);
    syntaxCheck(code);
});

test('a natural while loop and counted repeat remain readable', () => {
    const main = diagram([
        ['start', 'start'], ['repeat', 'repeat', { count: '3' }], ['loop', 'while', { condition: 'abs(encoderB) < 123' }],
        ['move', 'command', { commandId: 'SetMotorSpeed' }], ['stop', 'command', { commandId: 'StopMotor' }], ['end', 'end']
    ], [['start', 'repeat'], ['repeat', 'loop', 'body'], ['repeat', 'end', 'exit'], ['loop', 'move', 'body'], ['loop', 'stop', 'exit'], ['move', 'loop'], ['stop', 'repeat']]);
    const { code } = complete(project(main));
    assert.match(code, /for \(int rm_repeat\d+.*\n[\s\S]*while \(.*GetMotorEncoder\(B\)/);
    assert.doesNotMatch(code, /switch \(rm_step\)/);
    syntaxCheck(code);
});

test('EV3 motion and stop blocks accept comma-separated motor lists and legacy pairs', () => {
    const main = diagram([
        ['start', 'start'],
        ['speed', 'command', {commandId: 'SetMotorSpeed', args: ['A, B, C, D', '30']}],
        ['power', 'command', {commandId: 'SetMotorPower', args: ['A+D', '40']}],
        ['angle', 'command', {commandId: 'SetMotorDegrees', args: ['B, C,D', '50', '360', 'true', 'false']}],
        ['time', 'command', {commandId: 'SetMotorTime', timeUnit: 'seconds', args: ['A,C', '60', '0.5', 'true']}],
        ['stop', 'command', {commandId: 'StopMotor', args: ['A, LEFT, RIGHT, D', 'false']}],
        ['text', 'text', {text: 'SetMotorSpeed(LEFT, RIGHT, D, 20)\nStopMotor(B)'}],
        ['end', 'end']
    ], [['start', 'speed'], ['speed', 'power'], ['power', 'angle'], ['angle', 'time'],
        ['time', 'stop'], ['stop', 'text'], ['text', 'end']]);
    const document = project(main, [], [], {motorNames: {B: 'LEFT', C: 'RIGHT'}});
    const { code } = complete(document);
    assert.match(code, /SetMotorSpeed\(A, B, C, D, 30\.0\);/);
    assert.match(code, /SetMotorPower\(A, D, 40\.0\);/);
    assert.match(code, /SetMotorDegrees\(B, C, D, 50\.0, 360\.0, true, false\);/);
    assert.match(code, /SetMotorTime\(A, C, 60\.0, RoboMost::Milliseconds\(0\.5\), true\);/);
    assert.match(code, /StopMotor\(A, LEFT, RIGHT, D, false\);/);
    assert.match(code, /SetMotorSpeed\(LEFT, RIGHT, D, 20\.0\);/);
    assert.match(code, /StopMotor\(B, true\);/);
    syntaxCheck(code);

    main.nodes.find(node => node.id === 'text').fields.text = 'StopMotor(B, LEFT)';
    assert.match(generate(document).firstDiagnostic.message, /разные моторные порты/);
});

test('typed returns on every path and invalid constant indices are checked', () => {
    const main = diagram([
        ['start', 'start'], ['text', 'text', { text: 'x[5]\nspeed = x[5]' }], ['end', 'end']
    ], [['start', 'text'], ['text', 'end']]);
    const badReturn = diagram([['start', 'start'], ['end', 'end']], [['start', 'end']],
        {id: 'routine', name: 'Routine', returnType: 'Boolean', parameters: []});
    const { errors } = generate(project(main, [badReturn]));
    assert.ok(errors.some(error => error.diagramId === 'main' && error.nodeId === 'text' && error.line === 2 && /границ/.test(error.message)));
    assert.ok(errors.some(error => error.diagramId === 'routine' && error.nodeId === 'end' && /возвращаемого/.test(error.message)));
});

test('parallel task name and id both resolve and shared globals have synchronized access', () => {
    const task = diagram([
        ['start', 'start'], ['text', 'text', { text: 'x[2] = value' }], ['end', 'end']
    ], [['start', 'text'], ['text', 'end']], {id: 'task-1', name: 'Blink'});
    const main = diagram([
        ['start', 'start'], ['text', 'text', { text: 'value = 2; x[5]\nstartTask(Blink)' }],
        ['wait', 'command', { commandId: 'waitTask', args: ['task-1'] }], ['end', 'end']
    ], [['start', 'text'], ['text', 'wait'], ['wait', 'end']]);
    const { code } = complete(project(main, [], [task]));
    assert.match(code, /rm_Global<std::vector<double>> x;/);
    assert.match(code, /x\.setAt\(rm_arrayIndex\(2\.0\), value\.get\(\)\);/);
    assert.match(code, /startTask\(::Blink\);[\s\S]*waitTask\(::Blink\);/);
    syntaxCheck(code);
});

function runGenerated(code, helper, assertions) {
    const fs = require('node:fs');
    const os = require('node:os');
    const workspace = fs.mkdtempSync(path.join(os.tmpdir(), 'robomost-diagram-check-'));
    const exe = path.join(workspace, process.platform === 'win32' ? 'diagram.exe' : 'diagram');
    const source = `#define main diagramMain\n${code}\n#undef main\n${helper}\nint main() {\nif (diagramMain()) return 1;\n${assertions}\nreturn 0;\n}\n`;
    try {
        const compiler = process.env.CXX || 'c++';
        const include = path.join(__dirname, '..', 'runtime');
        const build = spawnSync(compiler, ['-std=c++17', '-pthread', '-I', include, '-x', 'c++', '-', '-o', exe], {
            input: source, encoding: 'utf8'
        });
        if (build.error) throw build.error;
        assert.equal(build.status, 0, build.stderr);
        const run = spawnSync(exe, [], {encoding: 'utf8', timeout: 2500});
        if (run.error) throw run.error;
        assert.equal(run.status, 0, run.stderr);
    } finally {
        fs.rmSync(workspace, {recursive: true, force: true});
    }
}

test('native text preserves indentation and runs C++ conditions, loops and diagram routine calls', () => {
    const snippet = [
        'const auto label = R"(first',
        '\tsecond',
        ')";',
        '',
        'seen = later;',
        'for (int i = 1; i <= 3; ++i) {',
        '\tif (i != 2 && label[6] == \'\\t\') {',
        '\t\ttotal += Scale(i);',
        '\t}',
        '}',
        'return;',
        'total = -1;'
    ];
    const scale = diagram([
        ['start', 'start'], ['return', 'return', {value: 'factor * 2'}]
    ], [['start', 'return']], {id: 'scale', name: 'Scale', returnType: 'Number', parameters: [{name: 'factor', type: 'Number'}]});
    const main = diagram([
        ['start', 'start'], ['init', 'text', {text: 'total = 0; seen = 99'}],
        ['native', 'text', {mode: 'native', text: snippet.join('\r\n')}],
        ['native2', 'text', {mode: 'native', text: 'const int label = 5;\ntotal += label;'}],
        ['later', 'text', {text: 'later = 7'}], ['end', 'end']
    ], [['start', 'init'], ['init', 'native'], ['native', 'native2'], ['native2', 'later'], ['later', 'end']]);
    const {code, sourceMap} = complete(project(main, [scale]));
    assert.doesNotMatch(code, /^double later = 7;/m);
    const lines = code.split('\n');
    const mapped = sourceMap.filter(row => row.nodeId === 'native' && row.sourceLine !== undefined);
    assert.deepEqual(mapped.map(row => row.sourceLine), snippet.map((_, index) => index + 1));
    assert.deepEqual(mapped.map(row => lines[row.line - 1]), snippet);
    runGenerated(code, '', 'if (total != 13 || seen != 0 || later != 7) return 2;');
});

test('bounded sensor reads still divide in double and keep arithmetic grouping', () => {
    const main = diagram([
        ['start', 'start'], ['calc', 'text', {text: [
            'difference = GetColorReflected(S1) - GetColorReflected(S2)',
            'ratio = GetColorReflected(S1) / GetColorReflected(S2)',
            'correction = 2 * (difference - 2)',
            'sample[1] = {GetColorReflected(S1) - GetColorReflected(S2)}'
        ].join('\n')}], ['end', 'end']
    ], [['start', 'calc'], ['calc', 'end']]);
    const {code} = complete(project(main));
    assert.match(code, /ratio = static_cast<double>\(GetColorReflected\(S1\)\) \/ GetColorReflected\(S2\);/);
    const helper = 'int GetColorReflected(SensorPort p) { return p == S1 ? 3 : 2; }';
    runGenerated(code, helper, 'if (ratio != 1.5 || correction != -2 || sample.at(0) != 1) return 2;');
});

test('a branch that bypasses the delay keeps the loop cancellation check', () => {
    const main = diagram([
        ['start', 'start'], ['initial', 'text', {text: 'count = 0'}],
        ['loop', 'while', {condition: 'count < 2'}], ['choose', 'if', {condition: 'count == 0'}],
        ['pause', 'command', {commandId: 'Wait', args: ['1']}],
        ['tick', 'text', {text: 'count += 1'}], ['end', 'end']
    ], [
        ['start', 'initial'], ['initial', 'loop'], ['loop', 'choose', 'body'], ['loop', 'end', 'exit'],
        ['choose', 'pause', 'yes'], ['choose', 'tick', 'no'], ['pause', 'tick'], ['tick', 'loop']
    ]);
    const {code} = complete(project(main));
    assert.match(code, /while \(count < 2\.0\) \{\n        Wait\(0\);/);
    runGenerated(code, 'int polls = 0; void Wait(int) { ++polls; }', 'if (count != 2 || polls != 3) return 2;');
});

test('boolean switch cases retain grouping when generated as comparisons', () => {
    const main = diagram([
        ['start', 'start'], ['initial', 'text', {text: 'choice = false; selected = 0'}],
        ['select', 'switch', {value: 'choice', cases: ['false || true', '2']}],
        ['first', 'text', {text: 'selected = 1'}], ['second', 'text', {text: 'selected = 2'}],
        ['otherwise', 'text', {text: 'selected = 3'}], ['end', 'end']
    ], [
        ['start', 'initial'], ['initial', 'select'], ['select', 'first', 'case:0'], ['select', 'second', 'case:1'],
        ['select', 'otherwise', 'default'], ['first', 'end'], ['second', 'end'], ['otherwise', 'end']
    ]);
    const {code} = complete(project(main));
    assert.match(code, /== \(false \|\| true\)/);
    runGenerated(code, '', 'if (selected != 3) return 2;');
});

test('counter loop dispatch remains correct after cross-branch transitions', () => {
    const main = diagram([
        ['start', 'start'], ['init', 'text', {text: 'sum = 0; pathCount = 0'}],
        ['split', 'if', {condition: 'false'}], ['left', 'text', {text: 'pathCount += 1'}],
        ['right', 'if', {condition: 'pathCount == 0'}],
        ['range', 'for', {counter: 'i', start: '1', end: '4', step: '1'}],
        ['add', 'text', {text: 'sum += i'}], ['end', 'end']
    ], [
        ['start', 'init'], ['init', 'split'], ['split', 'left', 'yes'], ['split', 'right', 'no'],
        ['left', 'right'], ['right', 'left', 'yes'], ['right', 'range', 'no'],
        ['range', 'add', 'body'], ['range', 'end', 'exit'], ['add', 'range']
    ]);
    const {code} = complete(project(main));
    assert.match(code, /switch \(rm_step\)/);
    runGenerated(code, 'void ev3studio::detail::CheckCancelled() {}', 'if (sum != 6 || pathCount != 1) return 2;');
});

test('for supports positive, negative and empty ranges, with nested body-only counters', () => {
    const main = diagram([
        ['start', 'start'], ['init', 'text', {text: 'sum = 0; emptyCount = 0'}],
        ['outer', 'for', {counter: 'i', start: '1', end: '4', step: '1'}],
        ['inner', 'for', {counter: 'j', start: 'i', end: '0', step: '-1'}],
        ['add', 'text', {text: 'sum += i * 10 + j'}], ['outerBack', 'endIf'],
        ['empty', 'for', {counter: 'i', start: '0', end: '0', step: '1'}],
        ['shouldNotRun', 'text', {text: 'emptyCount += 1'}], ['end', 'end']
    ], [
        ['start', 'init'], ['init', 'outer'], ['outer', 'inner', 'body'], ['outer', 'empty', 'exit'],
        ['inner', 'add', 'body'], ['inner', 'outerBack', 'exit'], ['add', 'inner'], ['outerBack', 'outer'],
        ['empty', 'shouldNotRun', 'body'], ['empty', 'end', 'exit'], ['shouldNotRun', 'empty']
    ]);
    const {code} = complete(project(main));
    assert.match(code, /for \(rm_ForRange/);
    assert.match(code, /\/\/ Конец условия/);
    const expected = 11 + 22 + 21 + 33 + 32 + 31;
    runGenerated(code, 'void Wait(int) {}', `if (sum != ${expected} || emptyCount != 0) return 2;`);
});

test('counter diagnostics identify references outside the body and invalid loop parameters', () => {
    const definitions = [
        ['start', 'start'], ['loop', 'for', {counter: 'i', start: '0', end: '3', step: '0'}],
        ['body', 'text', {text: 'n = i'}], ['after', 'text', {text: 'n = i'}], ['end', 'end']
    ];
    const graph = diagram(definitions, [
        ['start', 'loop'], ['loop', 'body', 'body'], ['loop', 'after', 'exit'], ['body', 'loop'], ['after', 'end']
    ]);
    const {errors} = generate(project(graph));
    assert.ok(errors.some(report => report.nodeId === 'after' && /только в теле/.test(report.message)));
    assert.ok(errors.some(report => report.nodeId === 'loop' && /отличаться от нуля/.test(report.message)));
    const illegal = diagram(definitions.map(item => item[0] === 'start' ? ['start', 'start'] : item).concat([
        ['condition', 'if', {condition: 'true'}]
    ]), [['start', 'condition'], ['condition', 'loop', 'yes'], ['condition', 'body', 'no'],
        ['loop', 'body', 'body'], ['loop', 'after', 'exit'], ['body', 'loop'], ['after', 'end']]);
    assert.ok(generate(project(illegal)).errors.some(report => report.nodeId === 'loop' && /только через/.test(report.message)));
});

test('timer uses process runtime milliseconds and can reset in both node and text forms', () => {
    const main = diagram([
        ['start', 'start'], ['init', 'text', {text: 'elapsedAtStart = time()'}],
        ['pause1', 'command', {commandId: 'Wait', args: ['100']}], ['read1', 'timerRead', {result: 'beforeReset'}],
        ['reset', 'timerReset'], ['pause2', 'command', {commandId: 'Wait', args: ['45']}],
        ['read2', 'text', {text: 'afterReset = time();\ntime(0);\nafterTextReset = time()'}], ['end', 'end']
    ], [['start', 'init'], ['init', 'pause1'], ['pause1', 'read1'], ['read1', 'reset'], ['reset', 'pause2'], ['pause2', 'read2'], ['read2', 'end']]);
    const {code} = complete(project(main));
    runGenerated(code, 'std::int64_t clockMs = 1234; std::int64_t Time() { return clockMs; } void Wait(int ms) { clockMs += ms; }',
        'if (elapsedAtStart != 0 || beforeReset != 100 || afterReset != 45 || afterTextReset != 0) return 2;');
});

test('parallel groups start nested branches and join them before continuing with shared locals', () => {
    const fn = diagram([
        ['start', 'start'], ['init', 'text', {text: 'left = 0; right = 0; inner = 0'}],
        ['fork', 'parallel', {branches: 2}], ['first', 'text', {text: 'left = n'}],
        ['innerFork', 'parallel', {branches: 2}], ['innerLeft', 'text', {text: 'right = n * 2'}],
        ['innerRight', 'text', {text: 'inner = n * 3'}], ['innerJoin', 'joinTasks'],
        ['join', 'joinTasks'], ['result', 'return', {value: 'left + right + inner'}]
    ], [
        ['start', 'init'], ['init', 'fork'], ['fork', 'first', 'task:0'], ['fork', 'innerFork', 'task:1'],
        ['first', 'join'], ['innerFork', 'innerLeft', 'task:0'], ['innerFork', 'innerRight', 'task:1'],
        ['innerLeft', 'innerJoin'], ['innerRight', 'innerJoin'], ['innerJoin', 'join'], ['join', 'result']
    ], {id: 'work', name: 'Work', returnType: 'Number', parameters: [{name: 'n', type: 'Number'}]});
    const main = diagram([
        ['start', 'start'], ['call', 'call', {functionId: 'work', args: ['10'], result: 'answer'}], ['end', 'end']
    ], [['start', 'call'], ['call', 'end']]);
    const {code, sourceMap} = complete(project(main, [fn]));
    assert.ok(sourceMap.some(report => report.diagramId === 'work' && report.nodeId === 'innerLeft'));
    assert.match(code, /auto n = std::make_shared<rm_Global<double>>\(rm_arg_n\);/);
    const runtime = `#include <future>
namespace ev3studio::detail {
struct TaskState { std::future<void> completion; };
void CheckCancelled() {}
}
Task StartTask(std::function<void()> f) {
    return Task(new ev3studio::detail::TaskState{std::async(std::launch::async, std::move(f))});
}
void WaitTask(const Task &task) {
    const std::unique_ptr<ev3studio::detail::TaskState> state(task.state_);
    state->completion.get();
}
bool TaskRunning(const Task &task) {
    return task.state_->completion.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready;
}
void StopTask(const Task &) {}`;
    runGenerated(code, runtime, 'if (answer.get() != 60) return 2;');
});

test('parallel exits that bypass a join and incoming links into another branch are errors', () => {
    const main = diagram([
        ['start', 'start'], ['fork', 'parallel', {branches: 2}], ['test', 'if', {condition: 'true'}],
        ['right', 'text', {text: 'speed = 70'}], ['join', 'joinTasks'], ['end', 'end']
    ], [
        ['start', 'fork'], ['fork', 'test', 'task:0'], ['fork', 'right', 'task:1'],
        ['test', 'join', 'yes'], ['test', 'right', 'no'], ['right', 'end'], ['join', 'end']
    ]);
    assert.ok(generate(project(main)).errors.some(report => report.nodeId === 'fork' && /Слияние задач/.test(report.message)));
});
